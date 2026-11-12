#include "support/alloc_counter.hpp"

#include <cstdlib>
#include <new>

// Sanitizer runtimes own the allocator (Clang's TSan even defines operator new statically, so it cannot be
// replaced); there, allocations are counted through the sanitizer's malloc hook instead.
#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
#define HUYSYNC_SANITIZER_BUILD 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer)
#define HUYSYNC_SANITIZER_BUILD 1
#endif
#endif

#if defined(HUYSYNC_SANITIZER_BUILD)
// Provided by the ASan and TSan runtimes of both GCC and Clang; declared here because not every toolchain
// ships <sanitizer/allocator_interface.h>.
extern "C" int __sanitizer_install_malloc_and_free_hooks(void (*malloc_hook)(const volatile void*,
                                                                             std::size_t),
                                                         void (*free_hook)(const volatile void*));
#endif

namespace {
thread_local bool g_armed = false;     // NOLINT: test-only instrumentation
thread_local std::size_t g_count = 0;  // NOLINT: test-only instrumentation

#if defined(HUYSYNC_SANITIZER_BUILD)
void on_malloc(const volatile void*, std::size_t) {
  if (g_armed) ++g_count;
}
void on_free(const volatile void*) {}
[[maybe_unused]] const bool g_hooks_installed = [] {  // NOLINT: test-only instrumentation
  __sanitizer_install_malloc_and_free_hooks(&on_malloc, &on_free);
  return true;
}();
#else
void* counted_alloc(std::size_t n) {
  if (g_armed) ++g_count;
  void* p = std::malloc(n == 0 ? 1 : n);
  if (p == nullptr) throw std::bad_alloc();
  return p;
}
#endif
}  // namespace

namespace huysync::test {
void arm_alloc_counter() noexcept {
  g_count = 0;
  g_armed = true;
}
std::size_t disarm_alloc_counter() noexcept {
  g_armed = false;
  return g_count;
}
}  // namespace huysync::test

#if !defined(HUYSYNC_SANITIZER_BUILD)
void* operator new(std::size_t n) { return counted_alloc(n); }
void* operator new[](std::size_t n) { return counted_alloc(n); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }
#endif
