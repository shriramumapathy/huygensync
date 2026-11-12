#include "support/lock_counter.hpp"

#if !defined(HUYSYNC_NO_LOCK_COUNTER)
#include <atomic>

#include <dlfcn.h>
#include <pthread.h>
#endif

namespace {
thread_local bool g_armed = false;     // NOLINT: test-only instrumentation
thread_local std::size_t g_count = 0;  // NOLINT: test-only instrumentation
}  // namespace

namespace huysync::test {
#if defined(HUYSYNC_NO_LOCK_COUNTER)
bool lock_counter_available() noexcept { return false; }
#else
bool lock_counter_available() noexcept { return true; }
#endif
void arm_lock_counter() noexcept {
  g_count = 0;
  g_armed = true;
}
std::size_t disarm_lock_counter() noexcept {
  g_armed = false;
  return g_count;
}
}  // namespace huysync::test

#if !defined(HUYSYNC_NO_LOCK_COUNTER)
extern "C" int pthread_mutex_lock(pthread_mutex_t* m) {
  using Fn = int (*)(pthread_mutex_t*);
  static std::atomic<Fn> real{nullptr};
  Fn f = real.load(std::memory_order_acquire);
  if (f == nullptr) {
    f = reinterpret_cast<Fn>(dlsym(RTLD_NEXT, "pthread_mutex_lock"));
    real.store(f, std::memory_order_release);
  }
  if (g_armed) ++g_count;
  return f(m);
}
#endif
