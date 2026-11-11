// Deliberately races. Under the tsan preset ThreadSanitizer must report it and exit non-zero.
#include <cstdio>
#include <thread>

namespace {
int counter = 0;  // NOLINT: intentional unsynchronised shared state for the sanitizer self-check
}

int main() {
  std::thread a([] {
    for (int i = 0; i < 100000; ++i) ++counter;
  });
  std::thread b([] {
    for (int i = 0; i < 100000; ++i) ++counter;
  });
  a.join();
  b.join();
  std::printf("%d\n", counter);
  return 0;
}
