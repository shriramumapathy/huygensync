#!/usr/bin/env bash
# The full gate from CLAUDE.md. Every preset builds and runs every non-hardware test.
#   gate.sh            all presets (the four from CLAUDE.md plus a Clang debug build)
#   gate.sh debug asan only the named presets (static checks always run)
# HUYSYNC_TEST_JOBS=N runs N tests at once instead of the preset's 4: sanitizer builds take a lot of memory
# each, and four at once beside a desktop can exhaust a 10 GB machine (the OOM killer took the terminal).
set -u
root=$(cd "$(dirname "$0")/.." && pwd)
cd "$root" || exit 1
presets=("$@")
[ ${#presets[@]} -eq 0 ] && presets=(debug asan tsan release clang)
failed=()
for p in "${presets[@]}"; do
  echo "=== preset $p ==="
  if cmake --preset "$p" >/dev/null && cmake --build --preset "$p" && ctest --preset "$p" -LE hardware ${HUYSYNC_TEST_JOBS:+-j "$HUYSYNC_TEST_JOBS"}; then
    echo "=== preset $p: PASS ==="
  else
    echo "=== preset $p: FAIL ==="; failed+=("$p")
  fi
done
for s in "check_layering.sh --self-test" check_layering.sh check_forbidden.sh check_format.sh check_parity.py; do
  echo "=== $s ==="
  # shellcheck disable=SC2086
  ./scripts/$s || failed+=("$s")
done
if [[ " ${presets[*]} " == *" release "* ]]; then
  echo "=== check_packaging.sh ==="
  ./scripts/check_packaging.sh || failed+=(check_packaging)
fi
if [[ " ${presets[*]} " == *" asan "* && " ${presets[*]} " == *" tsan "* ]]; then
  ./scripts/check_sanitizers.sh || failed+=(check_sanitizers)
fi
echo "=== check_webui.sh ==="
./scripts/check_webui.sh || failed+=(check_webui)
if [ ${#failed[@]} -eq 0 ]; then echo "GATE: PASS (${presets[*]})"; else echo "GATE: FAIL: ${failed[*]}"; exit 1; fi
