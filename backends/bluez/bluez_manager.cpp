#include "bluez_manager.hpp"

#include <cstring>
#include <deque>
#include <map>
#include <mutex>
#include <thread>

#include <poll.h>
#include <sys/eventfd.h>
#include <systemd/sd-bus.h>
#include <unistd.h>

#include "bluez_logic.hpp"
#include "posix/unique_fd.hpp"

namespace huysync::backends::bluez {
namespace {

struct BusUnref {
  void operator()(sd_bus* b) const noexcept { sd_bus_flush_close_unref(b); }
};
struct SlotUnref {
  void operator()(sd_bus_slot* s) const noexcept { sd_bus_slot_unref(s); }
};

// Reads one complete value from `m` into a DbusValue tree.
int read_value(sd_bus_message* m, DbusValue& out);

int read_basic(sd_bus_message* m, char type, DbusValue& out) {
  union {
    int b;
    std::uint8_t y;
    std::int16_t n;
    std::uint16_t q;
    std::int32_t i;
    std::uint32_t u;
    std::int64_t x;
    std::uint64_t t;
    double d;
    const char* s;
  } u{};
  const int r = sd_bus_message_read_basic(m, type, &u);
  if (r <= 0) return r < 0 ? r : -EBADMSG;
  switch (type) {
    case 'b':
      out = DbusValue(u.b != 0);
      break;
    case 'y':
      out = DbusValue(static_cast<std::uint64_t>(u.y));
      break;
    case 'n':
      out = DbusValue(static_cast<std::int64_t>(u.n));
      break;
    case 'q':
      out = DbusValue(static_cast<std::uint64_t>(u.q));
      break;
    case 'i':
      out = DbusValue(static_cast<std::int64_t>(u.i));
      break;
    case 'u':
      out = DbusValue(static_cast<std::uint64_t>(u.u));
      break;
    case 'x':
      out = DbusValue(u.x);
      break;
    case 't':
      out = DbusValue(u.t);
      break;
    case 'd':
      out = DbusValue(u.d);
      break;
    case 'o':
      out = DbusValue(ObjectPath{u.s});
      break;
    default:
      out = DbusValue(std::string(u.s));
      break;  // s, g
  }
  return 1;
}

int read_value(sd_bus_message* m, DbusValue& out) {
  char type = 0;
  const char* contents = nullptr;
  int r = sd_bus_message_peek_type(m, &type, &contents);
  if (r <= 0) return r < 0 ? r : -EBADMSG;
  if (type == SD_BUS_TYPE_VARIANT) {
    if ((r = sd_bus_message_enter_container(m, type, contents)) < 0) return r;
    if ((r = read_value(m, out)) < 0) return r;
    return sd_bus_message_exit_container(m);
  }
  if (type == SD_BUS_TYPE_ARRAY && contents != nullptr && contents[0] == '{') {
    if ((r = sd_bus_message_enter_container(m, type, contents)) < 0) return r;
    DbusDict dict;
    const std::string entry(contents + 1, std::strlen(contents) - 2);
    while ((r = sd_bus_message_enter_container(m, SD_BUS_TYPE_DICT_ENTRY, entry.c_str())) > 0) {
      DbusValue key;
      DbusValue val;
      if ((r = read_value(m, key)) < 0 || (r = read_value(m, val)) < 0) return r;
      std::string k = key.str() ? *key.str() : key.path() ? key.path()->path : std::string();
      dict.emplace(std::move(k), std::move(val));
      if ((r = sd_bus_message_exit_container(m)) < 0) return r;
    }
    if (r < 0) return r;
    out = DbusValue(std::move(dict));
    return sd_bus_message_exit_container(m);
  }
  if (type == SD_BUS_TYPE_ARRAY || type == SD_BUS_TYPE_STRUCT) {
    if ((r = sd_bus_message_enter_container(m, type, contents)) < 0) return r;
    DbusArray arr;
    while ((r = sd_bus_message_at_end(m, 0)) == 0) {
      DbusValue v;
      if ((r = read_value(m, v)) < 0) return r;
      arr.push_back(std::move(v));
    }
    if (r < 0) return r;
    out = DbusValue(std::move(arr));
    return sd_bus_message_exit_container(m);
  }
  return read_basic(m, type, out);
}

class BluezManager final : public device::BluetoothManager {
 public:
  explicit BluezManager(sd_bus* bus) : bus_(bus), wake_(::eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK)) {}

  Status start() {
    sd_bus_slot* s = nullptr;
    for (const char* member : {"InterfacesAdded", "InterfacesRemoved"}) {
      if (sd_bus_match_signal(bus_.get(), &s, "org.bluez", nullptr, "org.freedesktop.DBus.ObjectManager",
                              member, &BluezManager::on_signal, this) < 0) {
        return Error{ErrorCode::kUnavailable, "cannot subscribe to BlueZ signals"};
      }
      slots_.emplace_back(s);
    }
    if (sd_bus_match_signal(bus_.get(), &s, "org.bluez", nullptr, "org.freedesktop.DBus.Properties",
                            "PropertiesChanged", &BluezManager::on_signal, this) >= 0) {
      slots_.emplace_back(s);
    }
    // BlueALSA: its speakers' PCMs and codecs. It may start after us (the takeover starts it), so its name
    // appearing is watched too. None of this is required: without BlueALSA there is just no codec choice.
    // BlueALSA 4 announces PCMs through the standard ObjectManager; 3.x had its own PCMAdded/PCMRemoved.
    for (const char* member : {"PCMAdded", "PCMRemoved"}) {
      if (sd_bus_match_signal(bus_.get(), &s, kBlueAlsa, nullptr, "org.bluealsa.Manager1", member,
                              &BluezManager::on_alsa_signal, this) >= 0)
        slots_.emplace_back(s);
    }
    for (const char* member : {"InterfacesAdded", "InterfacesRemoved"}) {
      if (sd_bus_match_signal(bus_.get(), &s, kBlueAlsa, nullptr, "org.freedesktop.DBus.ObjectManager",
                              member, &BluezManager::on_alsa_signal, this) >= 0)
        slots_.emplace_back(s);
    }
    if (sd_bus_match_signal(bus_.get(), &s, kBlueAlsa, nullptr, "org.freedesktop.DBus.Properties",
                            "PropertiesChanged", &BluezManager::on_alsa_props, this) >= 0)
      slots_.emplace_back(s);
    if (sd_bus_add_match(bus_.get(), &s,
                         "type='signal',sender='org.freedesktop.DBus',interface='org.freedesktop.DBus',"
                         "member='NameOwnerChanged',arg0='org.bluealsa'",
                         &BluezManager::on_alsa_signal, this) >= 0)
      slots_.emplace_back(s);
    if (auto st = refresh_sync(); !st) return st;
    refresh_alsa();
    thread_ = std::jthread([this](const std::stop_token& st) { loop(st); });
    return ok_status();
  }

  ~BluezManager() override {
    if (thread_.joinable()) {
      thread_.request_stop();
      wake();
      thread_.join();
    }
  }

  std::vector<device::BluetoothDevice> devices() override {
    const std::lock_guard lock(mutex_);
    return devices_;
  }

  Result<std::uint64_t> request(device::BluetoothOp op, const DeviceId& address,
                                device::BluetoothCallback cb) override {
    const bool scan = op == device::BluetoothOp::kScanStart || op == device::BluetoothOp::kScanStop;
    if (!scan && !device::is_valid_bluetooth_address(address.str())) {
      return Error{ErrorCode::kInvalidArgument, "malformed Bluetooth address"};
    }
    std::uint64_t id = 0;
    {
      const std::lock_guard lock(mutex_);
      if (adapter_.empty()) return Error{ErrorCode::kUnavailable, "no Bluetooth adapter"};
      id = next_job_++;
      queue_.push_back(Job{id, op, address, std::move(cb)});
    }
    wake();
    return id;
  }

  Result<std::uint64_t> select_codec(const DeviceId& address, device::Codec codec,
                                     device::BluetoothCallback cb) override {
    if (!device::is_valid_bluetooth_address(address.str())) {
      return Error{ErrorCode::kInvalidArgument, "malformed Bluetooth address"};
    }
    std::uint64_t id = 0;
    {
      const std::lock_guard lock(mutex_);
      const auto pcm = pcms_.find(address.str());
      if (pcm == pcms_.end())
        return Error{ErrorCode::kUnavailable, "this speaker is not playing through BlueALSA"};
      const auto names = codec_names_.find(address.str());
      const auto name = names == codec_names_.end() ? std::nullopt : bluealsa_name_for(codec, names->second);
      if (!name) return Error{ErrorCode::kInvalidArgument, "this speaker does not offer that codec"};
      id = next_job_++;
      queue_.push_back(
          Job{id, device::BluetoothOp::kSelectCodec, address, std::move(cb), *name, pcm->second.path});
    }
    wake();
    return id;
  }

  device::Subscription on_change(std::function<void()> cb) override {
    const std::lock_guard lock(mutex_);
    const int key = next_cb_++;
    callbacks_[key] = std::move(cb);
    return device::Subscription([this, key] {
      const std::lock_guard l(mutex_);
      callbacks_.erase(key);
    });
  }

 private:
  struct Job {
    std::uint64_t id;
    device::BluetoothOp op;
    DeviceId address;
    device::BluetoothCallback cb;
    std::string codec{};   // kSelectCodec: BlueALSA's name for it
    std::string target{};  // kSelectCodec: the PCM object
  };

  static constexpr const char* kBlueAlsa = "org.bluealsa";

  void wake() noexcept {
    const std::uint64_t one = 1;
    [[maybe_unused]] const auto n = ::write(wake_.get(), &one, sizeof(one));
  }

  Status refresh_sync() {
    sd_bus_error err{};  // the same as SD_BUS_ERROR_NULL, without a C compound literal
    sd_bus_message* reply = nullptr;
    const int r = sd_bus_call_method(bus_.get(), "org.bluez", "/", "org.freedesktop.DBus.ObjectManager",
                                     "GetManagedObjects", &err, &reply, "");
    sd_bus_error_free(&err);
    if (r < 0) return Error{ErrorCode::kUnavailable, "BlueZ is not running"};
    apply_objects(reply);
    sd_bus_message_unref(reply);
    return ok_status();
  }

  void apply_objects(sd_bus_message* reply) {
    DbusValue tree;
    if (read_value(reply, tree) < 0 || tree.dict() == nullptr) return;
    auto list = parse_devices(*tree.dict());
    const auto adapter = find_adapter(*tree.dict());
    std::vector<std::function<void()>> cbs;
    {
      const std::lock_guard lock(mutex_);
      bluez_devices_ = std::move(list);
      adapter_ = adapter.value_or("");
      merge_locked();
      for (const auto& [k, cb] : callbacks_) cbs.push_back(cb);
    }
    for (auto& cb : cbs) cb();
  }

  void merge_locked() {
    devices_ = bluez_devices_;
    apply_codecs(devices_, pcms_, codec_names_);
    apply_batteries(devices_, alsa_batteries_);
  }

  void notify() {
    std::vector<std::function<void()>> cbs;
    {
      const std::lock_guard lock(mutex_);
      merge_locked();
      for (const auto& [k, cb] : callbacks_) cbs.push_back(cb);
    }
    for (auto& cb : cbs) cb();
  }

  // Asks BlueALSA for its PCMs; each playback PCM's codecs follow in a second call. BlueALSA 4 lists them
  // through ObjectManager; if that is refused (3.x), its own GetPCMs is asked. Event thread, or start()
  // before it runs.
  void refresh_alsa() {
    sd_bus_call_method_async(bus_.get(), nullptr, kBlueAlsa, "/org/bluealsa",
                             "org.freedesktop.DBus.ObjectManager", "GetManagedObjects",
                             &BluezManager::on_alsa_objects, this, "");
  }

  static int on_alsa_objects(sd_bus_message* reply, void* self, sd_bus_error*) {
    auto* me = static_cast<BluezManager*>(self);
    if (sd_bus_message_is_method_error(reply, nullptr)) {
      sd_bus_call_method_async(me->bus_.get(), nullptr, kBlueAlsa, "/org/bluealsa", "org.bluealsa.Manager1",
                               "GetPCMs", &BluezManager::on_pcms, me, "");
      return 0;
    }
    DbusValue tree;
    std::map<std::string, BlueAlsaPcm> pcms;
    std::map<std::string, std::uint8_t> batteries;
    if (read_value(reply, tree) >= 0 && tree.dict()) {
      pcms = parse_bluealsa_objects(*tree.dict());
      batteries = parse_bluealsa_batteries(*tree.dict());
    }
    {
      const std::lock_guard lock(me->mutex_);
      me->alsa_batteries_ = std::move(batteries);
    }
    me->take_pcms(std::move(pcms));
    return 0;
  }

  static int on_alsa_signal(sd_bus_message*, void* self, sd_bus_error*) {
    static_cast<BluezManager*>(self)->refresh_alsa();
    return 0;
  }

  // BlueALSA changes Delay and Volume often; only a codec or a battery change is worth asking again.
  static int on_alsa_props(sd_bus_message* m, void* self, sd_bus_error*) {
    DbusValue iface;
    DbusValue changed;
    if (read_value(m, iface) < 0 || read_value(m, changed) < 0 || !changed.dict()) return 0;
    if (changed.dict()->contains("Codec") || changed.dict()->contains("Battery"))
      static_cast<BluezManager*>(self)->refresh_alsa();
    return 0;
  }

  static int on_pcms(sd_bus_message* reply, void* self, sd_bus_error*) {
    auto* me = static_cast<BluezManager*>(self);
    std::map<std::string, BlueAlsaPcm> pcms;
    if (!sd_bus_message_is_method_error(reply, nullptr)) {
      DbusValue tree;
      if (read_value(reply, tree) >= 0 && tree.dict()) pcms = parse_bluealsa_pcms(*tree.dict());
    }  // an error: BlueALSA is not running, so no speaker has a codec to choose
    me->take_pcms(std::move(pcms));
    return 0;
  }

  // Event thread: the PCMs BlueALSA has now; then asks each for its codecs.
  void take_pcms(std::map<std::string, BlueAlsaPcm> pcms) {
    BluezManager* me = this;
    std::uint64_t generation = 0;
    {
      const std::lock_guard lock(me->mutex_);
      generation = ++me->alsa_generation_;
      me->pcms_ = pcms;
      std::erase_if(me->codec_names_, [&](const auto& kv) { return !pcms.contains(kv.first); });
    }
    for (const auto& [address, pcm] : pcms) {
      auto q = std::make_unique<CodecQuery>(CodecQuery{me, address, generation});
      if (sd_bus_call_method_async(me->bus_.get(), nullptr, kBlueAlsa, pcm.path.c_str(), "org.bluealsa.PCM1",
                                   "GetCodecs", &BluezManager::on_codecs, q.get(), "") >= 0)
        (void)q.release();  // owned by the pending call now
    }
    me->notify();
  }

  struct CodecQuery {
    BluezManager* self;
    std::string address;
    std::uint64_t generation;
  };

  static int on_codecs(sd_bus_message* reply, void* user, sd_bus_error*) {
    std::unique_ptr<CodecQuery> q(static_cast<CodecQuery*>(user));
    if (sd_bus_message_is_method_error(reply, nullptr)) return 0;  // an older BlueALSA: no choice offered
    DbusValue tree;
    if (read_value(reply, tree) < 0) return 0;
    auto names = parse_bluealsa_codecs(tree);
    {
      const std::lock_guard lock(q->self->mutex_);
      if (q->generation != q->self->alsa_generation_ || !q->self->pcms_.contains(q->address)) return 0;
      q->self->codec_names_[q->address] = std::move(names);
    }
    q->self->notify();
    return 0;
  }

  static int on_signal(sd_bus_message*, void* self, sd_bus_error*) {
    auto* me = static_cast<BluezManager*>(self);
    sd_bus_call_method_async(me->bus_.get(), nullptr, "org.bluez", "/", "org.freedesktop.DBus.ObjectManager",
                             "GetManagedObjects", &BluezManager::on_objects, me, "");
    return 0;
  }

  static int on_objects(sd_bus_message* reply, void* self, sd_bus_error*) {
    if (!sd_bus_message_is_method_error(reply, nullptr))
      static_cast<BluezManager*>(self)->apply_objects(reply);
    return 0;
  }

  struct Pending {
    BluezManager* self;
    Job job;
  };

  static int on_reply(sd_bus_message* reply, void* user, sd_bus_error*) {
    std::unique_ptr<Pending> p(static_cast<Pending*>(user));
    device::BluetoothEvent ev{p->job.id, p->job.op, p->job.address, device::BluetoothEvent::Phase::kDone, {}};
    if (sd_bus_message_is_method_error(reply, nullptr)) {
      ev.phase = device::BluetoothEvent::Phase::kFailed;
      const sd_bus_error* e = sd_bus_message_get_error(reply);
      ev.message = e && e->message ? e->message : "BlueZ refused the request";
    }
    if (p->job.op == device::BluetoothOp::kSelectCodec) p->self->refresh_alsa();
    if (p->job.cb) p->job.cb(ev);
    return 0;
  }

  void issue(Job job) {
    const std::string adapter = [&] {
      const std::lock_guard lock(mutex_);
      return adapter_;
    }();
    auto fail = [&](const char* why) {
      if (job.cb) job.cb({job.id, job.op, job.address, device::BluetoothEvent::Phase::kFailed, why});
    };
    const auto dev = device_path(adapter, job.address.str());
    // Ownership passes to on_reply (which re-wraps it) only once the call has been sent.
    auto owned = std::make_unique<Pending>(Pending{this, std::move(job)});
    Pending* pending = owned.get();
    const auto& j = pending->job;
    int r = -EINVAL;
    using Op = device::BluetoothOp;
    switch (j.op) {
      case Op::kScanStart:
      case Op::kScanStop:
        r = sd_bus_call_method_async(bus_.get(), nullptr, "org.bluez", adapter.c_str(), "org.bluez.Adapter1",
                                     j.op == Op::kScanStart ? "StartDiscovery" : "StopDiscovery", &on_reply,
                                     pending, "");
        break;
      case Op::kPair:
      case Op::kConnect:
      case Op::kDisconnect:
        if (dev) {
          const char* m = j.op == Op::kPair ? "Pair" : j.op == Op::kConnect ? "Connect" : "Disconnect";
          r = sd_bus_call_method_async(bus_.get(), nullptr, "org.bluez", dev->c_str(), "org.bluez.Device1", m,
                                       &on_reply, pending, "");
        }
        break;
      case Op::kTrust:
        if (dev) {
          r = sd_bus_call_method_async(bus_.get(), nullptr, "org.bluez", dev->c_str(),
                                       "org.freedesktop.DBus.Properties", "Set", &on_reply, pending, "ssv",
                                       "org.bluez.Device1", "Trusted", "b", 1);
        }
        break;
      case Op::kRemove:
        if (dev) {
          r = sd_bus_call_method_async(bus_.get(), nullptr, "org.bluez", adapter.c_str(),
                                       "org.bluez.Adapter1", "RemoveDevice", &on_reply, pending, "o",
                                       dev->c_str());
        }
        break;
      case Op::kSelectCodec:
        // No properties: BlueALSA picks the best configuration both sides support for that codec.
        r = sd_bus_call_method_async(bus_.get(), nullptr, kBlueAlsa, j.target.c_str(), "org.bluealsa.PCM1",
                                     "SelectCodec", &on_reply, pending, "sa{sv}", j.codec.c_str(), 0);
        break;
    }
    if (r < 0) {
      job = std::move(owned->job);
      fail("could not send the request to BlueZ");
      return;
    }
    (void)owned.release();  // now owned by the pending sd-bus call
  }

  void loop(const std::stop_token& st) {
    while (!st.stop_requested()) {
      std::deque<Job> jobs;
      {
        const std::lock_guard lock(mutex_);
        jobs.swap(queue_);
      }
      for (auto& j : jobs) issue(std::move(j));
      while (sd_bus_process(bus_.get(), nullptr) > 0) {
      }
      pollfd fds[2] = {{sd_bus_get_fd(bus_.get()), static_cast<short>(sd_bus_get_events(bus_.get())), 0},
                       {wake_.get(), POLLIN, 0}};
      ::poll(fds, 2, 1000);
      if ((fds[1].revents & POLLIN) != 0) {
        std::uint64_t v = 0;
        [[maybe_unused]] const auto n = ::read(wake_.get(), &v, sizeof(v));
      }
    }
  }

  std::unique_ptr<sd_bus, BusUnref> bus_;
  posix::UniqueFd wake_;
  std::vector<std::unique_ptr<sd_bus_slot, SlotUnref>> slots_;
  std::mutex mutex_;
  std::vector<device::BluetoothDevice> bluez_devices_;  // as BlueZ reports them
  std::vector<device::BluetoothDevice> devices_;        // the same, with BlueALSA's codec state
  std::map<std::string, BlueAlsaPcm> pcms_;             // by address
  std::map<std::string, std::vector<std::string>> codec_names_;
  std::map<std::string, std::uint8_t> alsa_batteries_;  // from BlueALSA's hands-free link
  std::uint64_t alsa_generation_ = 0;
  std::string adapter_;
  std::deque<Job> queue_;
  std::map<int, std::function<void()>> callbacks_;
  int next_cb_ = 0;
  std::uint64_t next_job_ = 1;
  std::jthread thread_;
};

}  // namespace

Result<std::unique_ptr<device::BluetoothManager>> connect_bluez() {
  sd_bus* bus = nullptr;
  if (sd_bus_open_system(&bus) < 0) return Error{ErrorCode::kUnavailable, "no system D-Bus"};
  auto m = std::make_unique<BluezManager>(bus);
  if (auto s = m->start(); !s) return s.error();
  return std::unique_ptr<device::BluetoothManager>(std::move(m));
}

}  // namespace huysync::backends::bluez
