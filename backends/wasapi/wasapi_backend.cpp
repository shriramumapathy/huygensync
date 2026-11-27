// UNTESTED: written on Linux, never compiled locally.
#include "wasapi_backend.hpp"

// Windows headers depend on each other's order; keep the formatter from sorting them.
// clang-format off
#include <windows.h>
#include <initguid.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <functiondiscoverykeys_devpkey.h>
#include <wrl/client.h>
// clang-format on

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <span>
#include <vector>

#include "wasapi_logic.hpp"

using Microsoft::WRL::ComPtr;

namespace huysync::backends::wasapi {
namespace {

Error hr_error(const char* what, HRESULT hr) {
  char buf[64];
  std::snprintf(buf, sizeof(buf), "%s failed (0x%08lx)", what, static_cast<unsigned long>(hr));
  return Error{hr == AUDCLNT_E_DEVICE_INVALIDATED ? ErrorCode::kDisconnected : ErrorCode::kIo, buf};
}

struct HandleCloser {
  void operator()(HANDLE h) const noexcept {
    if (h != nullptr) CloseHandle(h);
  }
};
using UniqueHandle = std::unique_ptr<std::remove_pointer_t<HANDLE>, HandleCloser>;

std::string prop_string(IPropertyStore* props, const PROPERTYKEY& key) {
  PROPVARIANT v;
  PropVariantInit(&v);
  std::string out;
  if (SUCCEEDED(props->GetValue(key, &v)) && v.vt == VT_LPWSTR) {
    out = utf16_to_utf8(reinterpret_cast<const char16_t*>(v.pwszVal));
  }
  PropVariantClear(&v);
  return out;
}

std::uint32_t prop_uint(IPropertyStore* props, const PROPERTYKEY& key, std::uint32_t fallback) {
  PROPVARIANT v;
  PropVariantInit(&v);
  std::uint32_t out = fallback;
  if (SUCCEEDED(props->GetValue(key, &v)) && v.vt == VT_UI4) out = v.ulVal;
  PropVariantClear(&v);
  return out;
}

Result<ComPtr<IMMDeviceEnumerator>> enumerator() {
  ComPtr<IMMDeviceEnumerator> e;
  const HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&e));
  if (FAILED(hr)) return hr_error("MMDeviceEnumerator", hr);
  return e;
}

device::DeviceInfo describe(IMMDevice* dev) {
  device::DeviceInfo d;
  LPWSTR id = nullptr;
  if (SUCCEEDED(dev->GetId(&id))) {
    d.id = DeviceId{make_device_id(utf16_to_utf8(reinterpret_cast<const char16_t*>(id)))};
    CoTaskMemFree(id);
  }
  ComPtr<IPropertyStore> props;
  if (SUCCEEDED(dev->OpenPropertyStore(STGM_READ, &props))) {
    d.name = prop_string(props.Get(), PKEY_Device_FriendlyName);
    const auto ff = static_cast<FormFactor>(prop_uint(props.Get(), PKEY_AudioEndpoint_FormFactor, 10));
    d.kind = classify(ff, prop_string(props.Get(), PKEY_Device_EnumeratorName));
  }
  d.rates = {48000};
  return d;
}

// --- render ---------------------------------------------------------------------------------------------
class WasapiOutput final : public device::OutputDevice {
 public:
  WasapiOutput(device::DeviceInfo info, std::wstring endpoint, util::Clock& clock, bool prefer_exclusive)
      : info_(std::move(info)),
        endpoint_(std::move(endpoint)),
        clock_(clock),
        prefer_exclusive_(prefer_exclusive),
        event_(CreateEventW(nullptr, FALSE, FALSE, nullptr)),
        interrupt_(CreateEventW(nullptr, FALSE, FALSE, nullptr)) {}
  ~WasapiOutput() override { close(); }

  [[nodiscard]] const device::DeviceInfo& info() const noexcept override { return info_; }

  Result<device::StreamFormat> open(const device::StreamRequest& req) override {
    close();
    auto e = enumerator();
    if (!e) return e.error();
    ComPtr<IMMDevice> dev;
    HRESULT hr = (*e)->GetDevice(endpoint_.c_str(), &dev);
    if (FAILED(hr)) return hr_error("GetDevice", hr);
    hr = dev->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, &client_);
    if (FAILED(hr)) return hr_error("Activate", hr);
    WAVEFORMATEX* mix = nullptr;
    hr = client_->GetMixFormat(&mix);
    if (FAILED(hr)) return hr_error("GetMixFormat", hr);
    rate_ = mix->nSamplesPerSec;
    CoTaskMemFree(mix);
    exclusive_ = false;
    // Exclusive mode (W4, opt-in): Windows' mixer out of the way, as ALSA's hw: is on Linux. Any failure
    // falls back to shared mode below.
    if (prefer_exclusive_) {
      if (auto f = open_exclusive(dev.Get(), req)) return *f;
      client_.Reset();
      hr = dev->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, &client_);
      if (FAILED(hr)) return hr_error("Activate", hr);
    }
    // Float32 stereo at the mix rate; the engine resamples to it, so nothing converts behind our back.
    WAVEFORMATEXTENSIBLE fmt{};
    fmt.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
    fmt.Format.nChannels = 2;
    fmt.Format.nSamplesPerSec = rate_;
    fmt.Format.wBitsPerSample = 32;
    fmt.Format.nBlockAlign = 8;
    fmt.Format.nAvgBytesPerSec = rate_ * 8;
    fmt.Format.cbSize = sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX);
    fmt.Samples.wValidBitsPerSample = 32;
    fmt.dwChannelMask = SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT;
    fmt.SubFormat = KSDATAFORMAT_SUBTYPE_IEEE_FLOAT;
    const REFERENCE_TIME buffer = to_reference_time(4 * req.buffer_target);
    hr = client_->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_EVENTCALLBACK, buffer, 0,
                             reinterpret_cast<WAVEFORMATEX*>(&fmt), nullptr);
    if (FAILED(hr)) return hr_error("Initialize", hr);
    client_->SetEventHandle(event_.get());
    UINT32 frames = 0;
    client_->GetBufferSize(&frames);
    buffer_frames_ = frames;
    if (FAILED(hr = client_->GetService(IID_PPV_ARGS(&render_)))) return hr_error("render client", hr);
    if (FAILED(hr = client_->GetService(IID_PPV_ARGS(&clock_svc_)))) return hr_error("audio clock", hr);
    clock_svc_->GetFrequency(&frequency_);
    target_ = static_cast<std::int64_t>(to_seconds(req.buffer_target) * rate_);
    written_ = 0;
    started_ = false;
    write_as_ = timeline::SampleFormat::kF32;
    device::StreamFormat f;
    f.rate = SampleRate{rate_};
    f.channels = 2;
    f.sample = timeline::SampleFormat::kF32;
    f.buffer_size = Frames{static_cast<std::int64_t>(buffer_frames_)};
    f.period_size = Frames{static_cast<std::int64_t>(to_seconds(req.period) * rate_)};
    return f;
  }

  device::WaitResult wait_writable(Duration timeout) override {
    if (!client_) return device::WaitResult::kError;
    UINT32 padding = 0;
    if (FAILED(client_->GetCurrentPadding(&padding))) return device::WaitResult::kError;
    if (static_cast<std::int64_t>(padding) < target_) return device::WaitResult::kReady;
    if (exclusive_) return wait_exclusive(timeout);
    HANDLE handles[2] = {event_.get(), interrupt_.get()};
    const auto ms =
        static_cast<DWORD>(std::chrono::duration_cast<std::chrono::milliseconds>(timeout).count());
    switch (WaitForMultipleObjects(2, handles, FALSE, ms)) {
      case WAIT_OBJECT_0:
        return device::WaitResult::kReady;
      case WAIT_OBJECT_0 + 1:
        return device::WaitResult::kInterrupted;
      case WAIT_TIMEOUT:
        return device::WaitResult::kTimeout;
      default:
        return device::WaitResult::kError;
    }
  }

  device::TimingSnapshot timing() override {
    device::TimingSnapshot t;
    if (!clock_svc_) return t;
    UINT64 pos = 0;
    UINT64 qpc = 0;
    if (FAILED(clock_svc_->GetPosition(&pos, &qpc))) return t;
    const std::int64_t consumed = position_to_frames(pos, frequency_, rate_);
    t.valid = true;
    t.frames_written = written_;
    t.frames_queued = std::clamp<std::int64_t>(written_ - consumed, 0, written_);
    t.timestamp = started_ ? qpc100ns_to_time(qpc) : clock_.now();
    t.xruns = xruns_;
    return t;
  }

  Result<std::size_t> write(std::span<const float> frames) override {
    if (!render_) return Error{ErrorCode::kDisconnected};
    UINT32 padding = 0;
    HRESULT hr = client_->GetCurrentPadding(&padding);
    if (FAILED(hr)) return hr_error("GetCurrentPadding", hr);
    if (started_ && padding == 0) ++xruns_;  // the device ran dry since the last write
    const auto n = static_cast<UINT32>(std::min<std::size_t>(frames.size() / 2, buffer_frames_ - padding));
    if (n == 0) return std::size_t{0};
    BYTE* data = nullptr;
    if (FAILED(hr = render_->GetBuffer(n, &data))) return hr_error("GetBuffer", hr);
    if (write_as_ == timeline::SampleFormat::kF32) {
      std::memcpy(data, frames.data(), static_cast<std::size_t>(n) * 8);
    } else {  // exclusive mode in an integer format: the tested converter, straight into Windows' buffer
      const std::size_t samples = static_cast<std::size_t>(n) * 2;
      timeline::from_float(frames.first(samples), write_as_,
                           std::span<std::byte>(reinterpret_cast<std::byte*>(data),
                                                samples * timeline::bytes_per_sample(write_as_)));
    }
    render_->ReleaseBuffer(n, 0);
    written_ += n;
    if (!started_) {
      client_->Start();
      started_ = true;
    }
    return static_cast<std::size_t>(n);
  }

  void close() override {
    if (client_ && started_) client_->Stop();
    render_.Reset();
    clock_svc_.Reset();
    client_.Reset();
    started_ = false;
  }

  void interrupt() noexcept override { SetEvent(interrupt_.get()); }

 private:
  static WAVEFORMATEXTENSIBLE stereo_format(std::uint32_t rate, const ExclusiveFormat& ef) {
    WAVEFORMATEXTENSIBLE fmt{};
    fmt.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
    fmt.Format.nChannels = 2;
    fmt.Format.nSamplesPerSec = rate;
    fmt.Format.wBitsPerSample = ef.container_bits;
    fmt.Format.nBlockAlign = static_cast<WORD>(2 * ef.container_bits / 8);
    fmt.Format.nAvgBytesPerSec = rate * fmt.Format.nBlockAlign;
    fmt.Format.cbSize = sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX);
    fmt.Samples.wValidBitsPerSample = ef.valid_bits;
    fmt.dwChannelMask = SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT;
    fmt.SubFormat = ef.is_float ? KSDATAFORMAT_SUBTYPE_IEEE_FLOAT : KSDATAFORMAT_SUBTYPE_PCM;
    return fmt;
  }

  // Exclusive mode, polled (no event): GetCurrentPadding then says how much is queued, as in shared mode,
  // which is what the engine's fill level needs. The first format the device takes, best first; a buffer
  // size the device cannot align is asked for again at its aligned size, as Windows' documentation says.
  std::optional<device::StreamFormat> open_exclusive(IMMDevice* dev, const device::StreamRequest& req) {
    for (const auto& ef : exclusive_formats()) {
      ComPtr<IAudioClient> c;
      if (FAILED(dev->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, &c))) return std::nullopt;
      WAVEFORMATEXTENSIBLE fmt = stereo_format(rate_, ef);
      if (c->IsFormatSupported(AUDCLNT_SHAREMODE_EXCLUSIVE, reinterpret_cast<WAVEFORMATEX*>(&fmt), nullptr) !=
          S_OK)
        continue;
      REFERENCE_TIME duration = to_reference_time(4 * req.buffer_target);
      HRESULT hr = c->Initialize(AUDCLNT_SHAREMODE_EXCLUSIVE, 0, duration, 0,
                                 reinterpret_cast<WAVEFORMATEX*>(&fmt), nullptr);
      if (hr == AUDCLNT_E_BUFFER_SIZE_NOT_ALIGNED) {
        UINT32 frames = 0;
        c->GetBufferSize(&frames);
        duration = static_cast<REFERENCE_TIME>(10'000'000.0 * frames / rate_ + 0.5);
        c.Reset();
        if (FAILED(dev->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, &c))) return std::nullopt;
        hr = c->Initialize(AUDCLNT_SHAREMODE_EXCLUSIVE, 0, duration, 0, reinterpret_cast<WAVEFORMATEX*>(&fmt),
                           nullptr);
      }
      if (FAILED(hr)) continue;
      ComPtr<IAudioRenderClient> render;
      ComPtr<IAudioClock> clock;
      if (FAILED(c->GetService(IID_PPV_ARGS(&render))) || FAILED(c->GetService(IID_PPV_ARGS(&clock))))
        continue;
      UINT32 frames = 0;
      c->GetBufferSize(&frames);
      REFERENCE_TIME period = 0;
      c->GetDevicePeriod(nullptr, &period);
      client_ = c;
      render_ = render;
      clock_svc_ = clock;
      clock_svc_->GetFrequency(&frequency_);
      buffer_frames_ = frames;
      target_ =
          std::min<std::int64_t>(static_cast<std::int64_t>(to_seconds(req.buffer_target) * rate_), frames);
      poll_ms_ = std::max<DWORD>(1, static_cast<DWORD>(period / 20'000));  // half the device period
      written_ = 0;
      started_ = false;
      exclusive_ = true;
      write_as_ = ef.write_as;
      device::StreamFormat f;
      f.rate = SampleRate{rate_};
      f.channels = 2;
      f.sample = write_as_;
      f.buffer_size = Frames{static_cast<std::int64_t>(frames)};
      f.period_size = Frames{static_cast<std::int64_t>(to_seconds(req.period) * rate_)};
      return f;
    }
    return std::nullopt;
  }

  // No event in polled exclusive mode: look again every half device period, waking at once to an
  // interrupt (the engine stopping the output), until the queue is below the target or `timeout` passes.
  device::WaitResult wait_exclusive(Duration timeout) {
    const auto limit = std::chrono::duration_cast<std::chrono::milliseconds>(timeout).count();
    for (std::int64_t waited = 0;; waited += poll_ms_) {
      if (waited >= limit) return device::WaitResult::kTimeout;
      if (WaitForSingleObject(interrupt_.get(), poll_ms_) == WAIT_OBJECT_0)
        return device::WaitResult::kInterrupted;
      UINT32 padding = 0;
      if (FAILED(client_->GetCurrentPadding(&padding))) return device::WaitResult::kError;
      if (static_cast<std::int64_t>(padding) < target_) return device::WaitResult::kReady;
    }
  }

  device::DeviceInfo info_;
  std::wstring endpoint_;
  util::Clock& clock_;
  bool prefer_exclusive_ = false;
  bool exclusive_ = false;
  timeline::SampleFormat write_as_ = timeline::SampleFormat::kF32;
  DWORD poll_ms_ = 5;
  UniqueHandle event_;
  UniqueHandle interrupt_;
  ComPtr<IAudioClient> client_;
  ComPtr<IAudioRenderClient> render_;
  ComPtr<IAudioClock> clock_svc_;
  UINT64 frequency_ = 0;
  std::uint32_t rate_ = 48000;
  UINT32 buffer_frames_ = 0;
  std::int64_t target_ = 0;
  std::int64_t written_ = 0;
  std::uint64_t xruns_ = 0;
  bool started_ = false;
};

// --- capture (microphone or loopback) -------------------------------------------------------------------
class WasapiCapture final : public device::CaptureDevice {
 public:
  WasapiCapture(ComPtr<IMMDevice> dev, bool loopback, util::Clock& clock)
      : dev_(std::move(dev)), loopback_(loopback), clock_(clock) {
    info_ = describe(dev_.Get());
    if (loopback_) info_.kind = device::DeviceKind::kVirtual;
  }
  ~WasapiCapture() override { close(); }
  [[nodiscard]] const device::DeviceInfo& info() const noexcept override { return info_; }

  Result<device::StreamFormat> open(const device::StreamRequest&) override {
    HRESULT hr = dev_->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, &client_);
    if (FAILED(hr)) return hr_error("Activate", hr);
    WAVEFORMATEX* mix = nullptr;
    if (FAILED(hr = client_->GetMixFormat(&mix))) return hr_error("GetMixFormat", hr);
    rate_ = mix->nSamplesPerSec;
    channels_ = mix->nChannels;
    float_ = mix->wFormatTag == WAVE_FORMAT_IEEE_FLOAT ||
             (mix->wFormatTag == WAVE_FORMAT_EXTENSIBLE &&
              reinterpret_cast<WAVEFORMATEXTENSIBLE*>(mix)->SubFormat == KSDATAFORMAT_SUBTYPE_IEEE_FLOAT);
    const DWORD flags = loopback_ ? AUDCLNT_STREAMFLAGS_LOOPBACK : 0;
    hr = client_->Initialize(AUDCLNT_SHAREMODE_SHARED, flags, 1'000'000 /* 100 ms */, 0, mix, nullptr);
    CoTaskMemFree(mix);
    if (FAILED(hr)) return hr_error("Initialize", hr);
    if (!float_) return Error{ErrorCode::kUnsupported, "capture mix format is not float"};
    if (FAILED(hr = client_->GetService(IID_PPV_ARGS(&capture_)))) return hr_error("capture client", hr);
    client_->Start();
    device::StreamFormat f;
    f.rate = SampleRate{rate_};
    f.channels = channels_;
    f.sample = timeline::SampleFormat::kF32;
    f.buffer_size = Frames{static_cast<std::int64_t>(rate_ / 10)};
    f.period_size = Frames{static_cast<std::int64_t>(rate_ / 100)};
    return f;
  }

  Result<device::CaptureChunk> read(std::span<float> out, Duration) override {
    device::CaptureChunk c;
    if (!capture_) return Error{ErrorCode::kUnavailable};
    BYTE* data = nullptr;
    UINT32 frames = 0;
    DWORD flags = 0;
    UINT64 qpc = 0;
    const HRESULT hr = capture_->GetBuffer(&data, &frames, &flags, nullptr, &qpc);
    if (hr == AUDCLNT_S_BUFFER_EMPTY) return c;
    if (FAILED(hr)) return hr_error("GetBuffer", hr);
    const std::size_t n = std::min<std::size_t>(frames, out.size() / channels_);
    if ((flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0) {
      std::fill_n(out.begin(), n * channels_, 0.0F);
    } else {
      std::memcpy(out.data(), data, n * channels_ * 4);
    }
    capture_->ReleaseBuffer(frames);
    c.frames = n;
    c.first_frame_time = qpc != 0 ? qpc100ns_to_time(qpc) : clock_.now();
    return c;
  }

  void close() override {
    if (client_) client_->Stop();
    capture_.Reset();
    client_.Reset();
  }

 private:
  ComPtr<IMMDevice> dev_;
  bool loopback_;
  util::Clock& clock_;
  device::DeviceInfo info_;
  ComPtr<IAudioClient> client_;
  ComPtr<IAudioCaptureClient> capture_;
  std::uint32_t rate_ = 48000;
  std::uint32_t channels_ = 2;
  bool float_ = true;
};

// --- provider with change notifications -----------------------------------------------------------------
class Notifier final : public IMMNotificationClient {
 public:
  explicit Notifier(std::function<void()> changed) : changed_(std::move(changed)) {}
  ULONG STDMETHODCALLTYPE AddRef() override { return ++refs_; }
  ULONG STDMETHODCALLTYPE Release() override {
    const ULONG r = --refs_;
    if (r == 0)
      delete this;  // COM reference counting owns this object  // NOLINT(cppcoreguidelines-owning-memory)
    return r;
  }
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override {
    if (iid == __uuidof(IUnknown) || iid == __uuidof(IMMNotificationClient)) {
      *out = static_cast<IMMNotificationClient*>(this);
      AddRef();
      return S_OK;
    }
    *out = nullptr;
    return E_NOINTERFACE;
  }
  HRESULT STDMETHODCALLTYPE OnDeviceStateChanged(LPCWSTR, DWORD) override { return changed(); }
  HRESULT STDMETHODCALLTYPE OnDeviceAdded(LPCWSTR) override { return changed(); }
  HRESULT STDMETHODCALLTYPE OnDeviceRemoved(LPCWSTR) override { return changed(); }
  HRESULT STDMETHODCALLTYPE OnDefaultDeviceChanged(EDataFlow, ERole, LPCWSTR) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE OnPropertyValueChanged(LPCWSTR, const PROPERTYKEY) override { return S_OK; }

 private:
  HRESULT changed() {
    changed_();
    return S_OK;
  }
  std::atomic<ULONG> refs_{1};
  std::function<void()> changed_;
};

class WasapiProvider final : public device::DeviceProvider {
 public:
  WasapiProvider(util::Clock& clock, std::shared_ptr<Redirect> redirect, bool prefer_exclusive)
      : clock_(clock), redirect_(std::move(redirect)), prefer_exclusive_(prefer_exclusive) {}
  ~WasapiProvider() override {
    if (enumerator_ && notifier_) enumerator_->UnregisterEndpointNotificationCallback(notifier_);
    if (notifier_) notifier_->Release();
  }
  [[nodiscard]] std::string_view name() const noexcept override { return "wasapi"; }

  std::vector<device::DeviceInfo> enumerate() override {
    std::vector<device::DeviceInfo> out;
    auto e = enumerator();
    if (!e) return out;
    ComPtr<IMMDeviceCollection> col;
    if (FAILED((*e)->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &col))) return out;
    UINT count = 0;
    col->GetCount(&count);
    const std::string spare = redirect_ ? redirect_->spare() : std::string();
    for (UINT i = 0; i < count; ++i) {
      ComPtr<IMMDevice> dev;
      if (FAILED(col->Item(i, &dev))) continue;
      device::DeviceInfo d = describe(dev.Get());
      // The spare the desktop's sound goes to while HuygenSync holds the outputs: never one of them.
      if (!spare.empty() && endpoint_from_id(d.id.str()) == std::optional<std::string>(spare)) continue;
      out.push_back(std::move(d));
    }
    return out;
  }

  device::Subscription on_change(device::DeviceCallback cb) override {
    {
      const std::lock_guard lock(mutex_);
      callbacks_[next_] = std::move(cb);
    }
    if (!notifier_) {
      auto e = enumerator();
      if (e) {
        enumerator_ = *e;
        notifier_ =
            new Notifier([this] { fire(); });  // NOLINT(cppcoreguidelines-owning-memory): COM refcounted
        enumerator_->RegisterEndpointNotificationCallback(notifier_);
      }
    }
    const int key = next_++;
    return device::Subscription([this, key] {
      const std::lock_guard lock(mutex_);
      callbacks_.erase(key);
    });
  }

  std::unique_ptr<device::OutputDevice> create(const DeviceId& id) override {
    const auto ep = endpoint_from_id(id.str());
    if (!ep) return nullptr;
    for (auto& d : enumerate()) {
      if (d.id == id) {
        const auto w = utf8_to_utf16(*ep);
        return std::make_unique<WasapiOutput>(std::move(d), std::wstring(w.begin(), w.end()), clock_,
                                              prefer_exclusive_);
      }
    }
    return nullptr;
  }

 private:
  void fire() {
    std::vector<device::DeviceCallback> cbs;
    {
      const std::lock_guard lock(mutex_);
      for (const auto& [k, cb] : callbacks_) cbs.push_back(cb);
    }
    device::DeviceInfo any;
    for (auto& cb : cbs) cb(device::DeviceChange::kChanged, any);  // listeners re-enumerate
  }

  util::Clock& clock_;
  std::shared_ptr<Redirect> redirect_;
  bool prefer_exclusive_ = false;
  ComPtr<IMMDeviceEnumerator> enumerator_;
  Notifier* notifier_ = nullptr;
  std::mutex mutex_;
  std::map<int, device::DeviceCallback> callbacks_;
  int next_ = 0;
};

class WasapiLoopback final : public source::LoopbackProvider {
 public:
  explicit WasapiLoopback(util::Clock& clock) : clock_(clock) {}
  // The label names nothing here: WASAPI loopback reads the default endpoint, which Windows names.
  Result<std::unique_ptr<device::CaptureDevice>> open_loopback(const std::string& /*label*/) override {
    auto e = enumerator();
    if (!e) return e.error();
    ComPtr<IMMDevice> dev;
    const HRESULT hr = (*e)->GetDefaultAudioEndpoint(eRender, eConsole, &dev);
    if (FAILED(hr)) return hr_error("default render endpoint", hr);
    return std::unique_ptr<device::CaptureDevice>(std::make_unique<WasapiCapture>(dev, true, clock_));
  }

 private:
  util::Clock& clock_;
};

// --- takeover (W4) -------------------------------------------------------------------------------------
// IPolicyConfig: undocumented, unchanged since Windows 7, used by EarTrumpet and SoundSwitch to choose the
// default endpoint. Only the method order matters: SetDefaultEndpoint is the eleventh.
MIDL_INTERFACE("f8679f50-850a-41cf-9c72-430f290290c8")
IPolicyConfig : public IUnknown {
 public:
  virtual HRESULT STDMETHODCALLTYPE GetMixFormat(PCWSTR, WAVEFORMATEX**) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetDeviceFormat(PCWSTR, INT, WAVEFORMATEX**) = 0;
  virtual HRESULT STDMETHODCALLTYPE ResetDeviceFormat(PCWSTR) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetDeviceFormat(PCWSTR, WAVEFORMATEX*, WAVEFORMATEX*) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetProcessingPeriod(PCWSTR, INT, PINT64, PINT64) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetProcessingPeriod(PCWSTR, PINT64) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetShareMode(PCWSTR, void*) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetShareMode(PCWSTR, void*) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetPropertyValue(PCWSTR, const PROPERTYKEY&, PROPVARIANT*) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetPropertyValue(PCWSTR, const PROPERTYKEY&, PROPVARIANT*) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetDefaultEndpoint(PCWSTR, ERole) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetEndpointVisibility(PCWSTR, INT) = 0;
};
class DECLSPEC_UUID("870af99c-171d-4f9e-af0d-e63df40c2bc9") CPolicyConfigClient;

Status set_default_output(const std::string& endpoint_utf8) {
  ComPtr<IPolicyConfig> policy;
  HRESULT hr = CoCreateInstance(__uuidof(CPolicyConfigClient), nullptr, CLSCTX_ALL, __uuidof(IPolicyConfig),
                                reinterpret_cast<void**>(policy.GetAddressOf()));
  if (FAILED(hr)) return hr_error("PolicyConfig", hr);
  const auto w = utf8_to_utf16(endpoint_utf8);
  const std::wstring id(w.begin(), w.end());
  for (const ERole role : {eConsole, eMultimedia, eCommunications}) {
    if (FAILED(hr = policy->SetDefaultEndpoint(id.c_str(), role))) return hr_error("SetDefaultEndpoint", hr);
  }
  return ok_status();
}

std::optional<std::string> default_output_id() {
  auto e = enumerator();
  if (!e) return std::nullopt;
  ComPtr<IMMDevice> dev;
  if (FAILED((*e)->GetDefaultAudioEndpoint(eRender, eConsole, &dev))) return std::nullopt;
  LPWSTR id = nullptr;
  if (FAILED(dev->GetId(&id))) return std::nullopt;
  std::string out = utf16_to_utf8(reinterpret_cast<const char16_t*>(id));
  CoTaskMemFree(id);
  return out;
}

class WasapiTakeover final : public ownership::TakeoverPlatform {
 public:
  explicit WasapiTakeover(std::shared_ptr<Redirect> redirect) : redirect_(std::move(redirect)) {}

  Result<ownership::Survey> survey() override {
    ownership::Survey s;
    s.manages_bluetooth = false;  // Windows keeps its own Bluetooth stack
    const auto current = default_output_id();
    auto e = enumerator();
    if (!current || !e) return s;
    ComPtr<IMMDeviceCollection> col;
    if (FAILED((*e)->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &col))) return s;
    UINT count = 0;
    col->GetCount(&count);
    std::vector<Endpoint> endpoints;
    for (UINT i = 0; i < count; ++i) {
      ComPtr<IMMDevice> dev;
      LPWSTR id = nullptr;
      if (FAILED(col->Item(i, &dev)) || FAILED(dev->GetId(&id))) continue;
      Endpoint ep;
      ep.id = utf16_to_utf8(reinterpret_cast<const char16_t*>(id));
      CoTaskMemFree(id);
      ComPtr<IPropertyStore> props;
      if (SUCCEEDED(dev->OpenPropertyStore(STGM_READ, &props))) {
        ep.name = prop_string(props.Get(), PKEY_Device_FriendlyName);
        ep.form = static_cast<FormFactor>(prop_uint(props.Get(), PKEY_AudioEndpoint_FormFactor, 10));
        const std::string en = prop_string(props.Get(), PKEY_Device_EnumeratorName);
        ep.bluetooth = en == "BTHENUM" || en == "BTHLEDEVICE";
      }
      endpoints.push_back(std::move(ep));
    }
    if (const auto spare = choose_spare(endpoints, *current))
      s.default_output = std::make_pair(*current, *spare);
    return s;
  }

  Status apply(const ownership::Action& a) override {
    if (a.kind != ownership::ActionKind::kRedirectDefaultOutput)
      return Error{ErrorCode::kUnsupported, "not a Windows takeover action"};
    redirect_->set(a.target);  // before the move: the provider must never offer the spare once it is used
    if (auto s = set_default_output(a.target); !s) {
      redirect_->set({});
      return s;
    }
    return ok_status();
  }

  Status undo(const ownership::Action& a) override {
    if (a.kind != ownership::ActionKind::kRedirectDefaultOutput) return ok_status();
    // Back only while the default is still the spare: a default the person chose since stays theirs.
    if (default_output_id() == std::optional<std::string>(a.target)) {
      if (auto s = set_default_output(a.detail); !s) return s;
    }
    redirect_->set({});
    return ok_status();
  }

  Status route_jack(const std::string&, device::JackRoute) override { return ok_status(); }

 private:
  std::shared_ptr<Redirect> redirect_;
};

}  // namespace

std::unique_ptr<device::DeviceProvider> make_provider(util::Clock& clock, std::shared_ptr<Redirect> redirect,
                                                      bool prefer_exclusive) {
  return std::make_unique<WasapiProvider>(clock, std::move(redirect), prefer_exclusive);
}

Result<std::unique_ptr<device::CaptureDevice>> open_default_capture(util::Clock& clock) {
  auto e = enumerator();
  if (!e) return e.error();
  ComPtr<IMMDevice> dev;
  const HRESULT hr = (*e)->GetDefaultAudioEndpoint(eCapture, eConsole, &dev);
  if (FAILED(hr)) return hr_error("default capture endpoint", hr);
  return std::unique_ptr<device::CaptureDevice>(std::make_unique<WasapiCapture>(dev, false, clock));
}

std::unique_ptr<source::LoopbackProvider> make_loopback(util::Clock& clock) {
  return std::make_unique<WasapiLoopback>(clock);
}

std::unique_ptr<ownership::TakeoverPlatform> make_takeover(std::shared_ptr<Redirect> redirect) {
  return std::make_unique<WasapiTakeover>(redirect ? std::move(redirect) : std::make_shared<Redirect>());
}

}  // namespace huysync::backends::wasapi
