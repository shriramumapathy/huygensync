#!/usr/bin/env bash
# Proves the sanitizer presets are live: a leaking program must fail under asan, a racing one under tsan.
set -u
root=$(cd "$(dirname "$0")/.." && pwd)
status=0
leak=$root/build/asan/tests/selfcheck/selfcheck_leak
race=$root/build/tsan/tests/selfcheck/selfcheck_race
if [ -x "$leak" ]; then
  if ASAN_OPTIONS=detect_leaks=1 "$leak" >/dev/null 2>&1; then echo "check_sanitizers: ASan did NOT catch the leak"; status=1
  else echo "check_sanitizers: ASan live"; fi
else echo "check_sanitizers: asan build missing"; status=1; fi
if [ -x "$race" ]; then
  if TSAN_OPTIONS=halt_on_error=1 "$race" >/dev/null 2>&1; then echo "check_sanitizers: TSan did NOT catch the race"; status=1
  else echo "check_sanitizers: TSan live"; fi
else echo "check_sanitizers: tsan build missing"; status=1; fi
exit $status
