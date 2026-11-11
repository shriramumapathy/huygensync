// Deliberately leaks. Under the asan preset LeakSanitizer must report it and exit non-zero.
#include <cstdio>

int main() {
  int* leaked = new int[64];  // NOLINT: intentional leak for the sanitizer self-check
  leaked[0] = 1;
  std::printf("%d\n", leaked[0]);
  leaked = nullptr;
  return 0;
}
