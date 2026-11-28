// UNTESTED: written on Linux, never compiled locally.
// The WaveRT render filter: one sink pin that applications (through Windows' audio engine) play into, and
// one bridge pin to the topology filter. 48 kHz stereo float only; the engine converts anything else.
//
// No hardware consumes the buffer, so the stream keeps time itself: its position advances at 48 kHz on
// the performance counter from the moment it runs. huysyncd reads what lies behind that position through
// the control device and absorbs the difference between this clock and its own, as for any live source.
//
// The delay players are told: GetHWLatency reports huysyncd's group latency as the codec delay, which
// Windows adds into IAudioClient::GetStreamLatency.
#include "common.h"

namespace {

constexpr ULONG kBlockAlign = HUYSYNC_VAD_CHANNELS * sizeof(float);
constexpr LONGLONG kMaxLatency100ns = 5LL * 10'000'000;

// --- pins and filter ------------------------------------------------------------------------------------

KSDATARANGE_AUDIO g_float_range = {
    {sizeof(KSDATARANGE_AUDIO), 0, 0, 0, STATICGUIDOF(KSDATAFORMAT_TYPE_AUDIO),
     STATICGUIDOF(KSDATAFORMAT_SUBTYPE_IEEE_FLOAT), STATICGUIDOF(KSDATAFORMAT_SPECIFIER_WAVEFORMATEX)},
    HUYSYNC_VAD_CHANNELS,
    32,
    32,
    HUYSYNC_VAD_RATE,
    HUYSYNC_VAD_RATE};
PKSDATARANGE g_sink_ranges[] = {PKSDATARANGE(&g_float_range)};

KSDATARANGE g_bridge_range = {sizeof(KSDATARANGE),
                              0,
                              0,
                              0,
                              STATICGUIDOF(KSDATAFORMAT_TYPE_AUDIO),
                              STATICGUIDOF(KSDATAFORMAT_SUBTYPE_ANALOG),
                              STATICGUIDOF(KSDATAFORMAT_SPECIFIER_NONE)};
PKSDATARANGE g_bridge_ranges[] = {&g_bridge_range};

PCPIN_DESCRIPTOR g_wave_pins[] = {
    // 0: where the audio engine writes (one stream: the engine mixes every application first).
    {1,
     1,
     0,
     nullptr,
     {0, nullptr, 0, nullptr, SIZEOF_ARRAY(g_sink_ranges), g_sink_ranges, KSPIN_DATAFLOW_IN,
      KSPIN_COMMUNICATION_SINK, &KSCATEGORY_AUDIO, nullptr, 0}},
    // 1: the bridge to the topology filter.
    {0,
     0,
     0,
     nullptr,
     {0, nullptr, 0, nullptr, SIZEOF_ARRAY(g_bridge_ranges), g_bridge_ranges, KSPIN_DATAFLOW_OUT,
      KSPIN_COMMUNICATION_NONE, &KSNODETYPE_SPEAKER, nullptr, 0}},
};

PCCONNECTION_DESCRIPTOR g_wave_connections[] = {{PCFILTER_NODE, 0, PCFILTER_NODE, 1}};

PCFILTER_DESCRIPTOR g_wave_filter = {0,
                                     nullptr,
                                     sizeof(PCPIN_DESCRIPTOR),
                                     SIZEOF_ARRAY(g_wave_pins),
                                     g_wave_pins,
                                     sizeof(PCNODE_DESCRIPTOR),
                                     0,
                                     nullptr,
                                     SIZEOF_ARRAY(g_wave_connections),
                                     g_wave_connections,
                                     0,
                                     nullptr};

LONGLONG qpc_now(LONGLONG* frequency) {
  LARGE_INTEGER f;
  const LARGE_INTEGER t = KeQueryPerformanceCounter(&f);
  if (frequency) *frequency = f.QuadPart;
  return t.QuadPart;
}

}  // namespace

// --- stream ---------------------------------------------------------------------------------------------

class CMiniportWaveRTStream : public IMiniportWaveRTStream, public CUnknown {
 public:
  DECLARE_STD_UNKNOWN();
  CMiniportWaveRTStream(PUNKNOWN outer, Shared* shared, PPORTWAVERTSTREAM port)
      : CUnknown(outer), shared_(shared), port_(port) {
    port_->AddRef();
    KIRQL irql;
    KeAcquireSpinLock(&shared_->lock, &irql);
    if (shared_->stream == nullptr) shared_->stream = this;
    KeReleaseSpinLock(&shared_->lock, irql);
  }
  ~CMiniportWaveRTStream() {
    KIRQL irql;
    KeAcquireSpinLock(&shared_->lock, &irql);
    if (shared_->stream == this) shared_->stream = nullptr;
    KeReleaseSpinLock(&shared_->lock, irql);
    port_->Release();
  }

  IMP_IMiniportWaveRTStream;

  // Frames the "device" has played by now: the performance-counter clock while running. Lock held.
  ULONG64 played_locked(LONGLONG now, LONGLONG frequency) const {
    if (!running_ || frequency <= 0) return played_before_run_;
    const ULONGLONG ticks = static_cast<ULONGLONG>(now - run_qpc_);
    return played_before_run_ + ticks * HUYSYNC_VAD_RATE / static_cast<ULONGLONG>(frequency);
  }

  ReadResult read_locked(float* out, ULONG max_frames) {
    ReadResult r = {};
    LONGLONG frequency = 0;
    const LONGLONG now = qpc_now(&frequency);
    r.running = running_;
    if (buffer_ == nullptr || buffer_frames_ == 0) return r;
    const ULONG64 played = played_locked(now, frequency);
    if (read_pos_ > played) read_pos_ = played;  // the stream was stopped and started again
    // Too far behind: what the buffer no longer holds is reported as dropped, not read as noise.
    if (played - read_pos_ > buffer_frames_) {
      const ULONG64 keep = buffer_frames_ / 2;
      r.dropped = played - keep - read_pos_;
      read_pos_ = played - keep;
    }
    ULONG64 n = played - read_pos_;
    if (n > max_frames) n = max_frames;
    r.first_frame = read_pos_;
    for (ULONG64 i = 0; i < n; ++i) {
      const ULONG at = static_cast<ULONG>((read_pos_ + i) % buffer_frames_);
      out[2 * i] = buffer_[2 * at];
      out[2 * i + 1] = buffer_[2 * at + 1];
    }
    read_pos_ += n;
    r.frames = static_cast<ULONG>(n);
    // The frame after the last one read plays when the clock reaches it.
    const ULONG64 ahead = read_pos_ > played ? read_pos_ - played : 0;
    r.qpc_of_next = now + static_cast<LONGLONG>(ahead * static_cast<ULONGLONG>(frequency) / HUYSYNC_VAD_RATE);
    return r;
  }

  BOOLEAN running() const { return running_; }

 private:
  Shared* shared_;
  PPORTWAVERTSTREAM port_;
  PMDL mdl_ = nullptr;
  float* buffer_ = nullptr;  // the cyclic buffer the engine writes into, mapped for the kernel
  ULONG buffer_frames_ = 0;
  BOOLEAN running_ = FALSE;
  LONGLONG run_qpc_ = 0;
  ULONG64 played_before_run_ = 0;  // frames played before the last start
  ULONG64 read_pos_ = 0;           // the next frame huysyncd reads
};

ReadResult StreamRead(CMiniportWaveRTStream* stream, float* out, ULONG max_frames) {
  return stream->read_locked(out, max_frames);
}
BOOLEAN StreamRunning(CMiniportWaveRTStream* stream) { return stream->running(); }

STDMETHODIMP_(NTSTATUS) CMiniportWaveRTStream::NonDelegatingQueryInterface(REFIID iid, PVOID* out) {
  if (IsEqualGUIDAligned(iid, IID_IUnknown) || IsEqualGUIDAligned(iid, IID_IMiniportWaveRTStream)) {
    *out = PVOID(PMINIPORTWAVERTSTREAM(this));
    PUNKNOWN(*out)->AddRef();
    return STATUS_SUCCESS;
  }
  *out = nullptr;
  return STATUS_INVALID_PARAMETER;
}

STDMETHODIMP_(NTSTATUS) CMiniportWaveRTStream::SetFormat(PKSDATAFORMAT) {
  return STATUS_NOT_SUPPORTED;  // one format, fixed at creation
}

STDMETHODIMP_(NTSTATUS) CMiniportWaveRTStream::SetState(KSSTATE state) {
  KIRQL irql;
  KeAcquireSpinLock(&shared_->lock, &irql);
  LONGLONG frequency = 0;
  const LONGLONG now = qpc_now(&frequency);
  if (state == KSSTATE_RUN && !running_) {
    run_qpc_ = now;
    running_ = TRUE;
  } else if (state != KSSTATE_RUN && running_) {
    played_before_run_ = played_locked(now, frequency);
    running_ = FALSE;
  }
  if (state == KSSTATE_STOP) {
    played_before_run_ = 0;
    read_pos_ = 0;
  }
  KeReleaseSpinLock(&shared_->lock, irql);
  return STATUS_SUCCESS;
}

STDMETHODIMP_(NTSTATUS) CMiniportWaveRTStream::GetPosition(PKSAUDIO_POSITION position) {
  KIRQL irql;
  KeAcquireSpinLock(&shared_->lock, &irql);
  LONGLONG frequency = 0;
  const LONGLONG now = qpc_now(&frequency);
  const ULONG64 played = played_locked(now, frequency);
  const ULONG bytes = buffer_frames_ * kBlockAlign;
  const ULONGLONG offset = bytes ? (played * kBlockAlign) % bytes : 0;
  KeReleaseSpinLock(&shared_->lock, irql);
  position->PlayOffset = offset;
  position->WriteOffset = offset;
  return STATUS_SUCCESS;
}

STDMETHODIMP_(NTSTATUS)
CMiniportWaveRTStream::AllocateAudioBuffer(ULONG requested, PMDL* mdl, ULONG* actual, ULONG* offset,
                                           MEMORY_CACHING_TYPE* caching) {
  // At least 1 s, so huysyncd may fall behind by that much before frames are lost.
  ULONG size = requested < HUYSYNC_VAD_RATE * kBlockAlign ? HUYSYNC_VAD_RATE * kBlockAlign : requested;
  size -= size % kBlockAlign;
  PHYSICAL_ADDRESS high;
  high.QuadPart = MAXULONG64;
  PMDL m = port_->AllocatePagesForMdl(high, size);
  if (m == nullptr) return STATUS_INSUFFICIENT_RESOURCES;
  void* va = port_->MapAllocatedPages(m, MmCached);
  if (va == nullptr) {
    port_->FreePagesFromMdl(m);
    return STATUS_INSUFFICIENT_RESOURCES;
  }
  RtlZeroMemory(va, size);
  KIRQL irql;
  KeAcquireSpinLock(&shared_->lock, &irql);
  mdl_ = m;
  buffer_ = static_cast<float*>(va);
  buffer_frames_ = size / kBlockAlign;
  KeReleaseSpinLock(&shared_->lock, irql);
  *mdl = m;
  *actual = size;
  *offset = 0;
  *caching = MmCached;
  return STATUS_SUCCESS;
}

STDMETHODIMP_(VOID) CMiniportWaveRTStream::FreeAudioBuffer(PMDL mdl, ULONG) {
  KIRQL irql;
  KeAcquireSpinLock(&shared_->lock, &irql);
  float* va = buffer_;
  buffer_ = nullptr;
  buffer_frames_ = 0;
  mdl_ = nullptr;
  KeReleaseSpinLock(&shared_->lock, irql);
  if (va) port_->UnmapAllocatedPages(va, mdl);
  port_->FreePagesFromMdl(mdl);
}

STDMETHODIMP_(VOID) CMiniportWaveRTStream::GetHWLatency(PKSRTAUDIO_HWLATENCY latency) {
  LONGLONG l = InterlockedCompareExchange64(&shared_->latency_100ns, 0, 0);
  if (l < 0) l = 0;
  if (l > kMaxLatency100ns) l = kMaxLatency100ns;
  latency->FifoSize = 0;
  latency->ChipsetDelay = 0;
  latency->CodecDelay = static_cast<ULONG>(l);  // 100 ns units: the speakers' delay behind this output
}

STDMETHODIMP_(NTSTATUS) CMiniportWaveRTStream::GetPositionRegister(PKSRTAUDIO_HWREGISTER) {
  return STATUS_NOT_SUPPORTED;  // no hardware register: PortCls calls GetPosition
}

STDMETHODIMP_(NTSTATUS) CMiniportWaveRTStream::GetClockRegister(PKSRTAUDIO_HWREGISTER) {
  return STATUS_NOT_SUPPORTED;
}

// --- miniport -------------------------------------------------------------------------------------------

namespace {

class CMiniportWaveRT : public IMiniportWaveRT, public CUnknown {
 public:
  DECLARE_STD_UNKNOWN();
  CMiniportWaveRT(PUNKNOWN outer, Shared* shared) : CUnknown(outer), shared_(shared) {}
  IMP_IMiniportWaveRT;

 private:
  Shared* shared_;
};

STDMETHODIMP_(NTSTATUS) CMiniportWaveRT::NonDelegatingQueryInterface(REFIID iid, PVOID* out) {
  if (IsEqualGUIDAligned(iid, IID_IUnknown) || IsEqualGUIDAligned(iid, IID_IMiniport) ||
      IsEqualGUIDAligned(iid, IID_IMiniportWaveRT)) {
    *out = PVOID(PMINIPORTWAVERT(this));
    PUNKNOWN(*out)->AddRef();
    return STATUS_SUCCESS;
  }
  *out = nullptr;
  return STATUS_INVALID_PARAMETER;
}

STDMETHODIMP_(NTSTATUS) CMiniportWaveRT::GetDescription(PPCFILTER_DESCRIPTOR* description) {
  *description = &g_wave_filter;
  return STATUS_SUCCESS;
}

STDMETHODIMP_(NTSTATUS)
CMiniportWaveRT::DataRangeIntersection(ULONG, PKSDATARANGE, PKSDATARANGE, ULONG, PVOID, PULONG) {
  return STATUS_NOT_IMPLEMENTED;  // PortCls's own intersection of the fixed range
}

STDMETHODIMP_(NTSTATUS) CMiniportWaveRT::Init(PUNKNOWN, PRESOURCELIST, PPORTWAVERT) { return STATUS_SUCCESS; }

STDMETHODIMP_(NTSTATUS)
CMiniportWaveRT::NewStream(PMINIPORTWAVERTSTREAM* stream, PPORTWAVERTSTREAM port, ULONG pin, BOOLEAN capture,
                           PKSDATAFORMAT format) {
  if (pin != 0 || capture) return STATUS_INVALID_PARAMETER;
  auto* wf = reinterpret_cast<PKSDATAFORMAT_WAVEFORMATEX>(format);
  if (format->FormatSize < sizeof(KSDATAFORMAT_WAVEFORMATEX) ||
      wf->WaveFormatEx.nSamplesPerSec != HUYSYNC_VAD_RATE ||
      wf->WaveFormatEx.nChannels != HUYSYNC_VAD_CHANNELS || wf->WaveFormatEx.wBitsPerSample != 32)
    return STATUS_NO_MATCH;
  auto* s = new (POOL_FLAG_NON_PAGED, HUYSYNC_POOL_TAG) CMiniportWaveRTStream(nullptr, shared_, port);
  if (s == nullptr) return STATUS_INSUFFICIENT_RESOURCES;
  s->AddRef();
  *stream = s;
  return STATUS_SUCCESS;
}

STDMETHODIMP_(NTSTATUS) CMiniportWaveRT::GetDeviceDescription(PDEVICE_DESCRIPTION description) {
  RtlZeroMemory(description, sizeof(DEVICE_DESCRIPTION));
  description->Version = DEVICE_DESCRIPTION_VERSION;
  description->Master = TRUE;
  description->ScatterGather = TRUE;
  description->Dma32BitAddresses = TRUE;
  description->InterfaceType = PNPBus;
  description->MaximumLength = 0xFFFFFFFF;
  return STATUS_SUCCESS;
}

}  // namespace

NTSTATUS CreateMiniportWaveRT(PUNKNOWN* out, Shared* shared) {
  auto* m = new (POOL_FLAG_NON_PAGED, HUYSYNC_POOL_TAG) CMiniportWaveRT(nullptr, shared);
  if (m == nullptr) return STATUS_INSUFFICIENT_RESOURCES;
  *out = PUNKNOWN(PMINIPORTWAVERT(m));
  (*out)->AddRef();
  return STATUS_SUCCESS;
}
