#include "support/alloc_counter.hpp"

#include <cstdlib>
#include <new>

namespace {
thread_local bool g_armed = false;     // NOLINT: test-only instrumentation
thread_local std::size_t g_count = 0;  // NOLINT: test-only instrumentation

void* counted_alloc(std::size_t n) {
  if (g_armed) ++g_count;
  void* p = std::malloc(n == 0 ? 1 : n);
  if (p == nullptr) throw std::bad_alloc();
  return p;
}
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

void* operator new(std::size_t n) { return counted_alloc(n); }
void* operator new[](std::size_t n) { return counted_alloc(n); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }
