#!/usr/bin/env bash
# Forbidden constructs anywhere in first-party code: shelling out, volatile for threads, detached threads.
set -u
root=$(cd "$(dirname "$0")/.." && pwd)
cd "$root" || exit 1
dirs=$(ls -d core include backends sources apps 2>/dev/null)
[ -z "$dirs" ] && { echo "check_forbidden: OK"; exit 0; }
status=0
pattern='(^|[^_a-zA-Z0-9.>])(system|popen|execl|execlp|execv|execvp)[[:space:]]*\(|\bvolatile\b|\.detach\(\)|bluetoothctl'
hits=$(grep -rnE --include='*.cpp' --include='*.hpp' --include='*.h' "$pattern" $dirs |
  awk '{ l=$0; sub(/^[^:]*:[0-9]+:/, "", l); sub(/\/\/.*/, "", l); if (l ~ /(^|[^_a-zA-Z0-9.>])(system|popen|execl|execlp|execv|execvp)[[:space:]]*\(|volatile|\.detach\(\)|bluetoothctl/) print $0 }')
if [ -n "$hits" ]; then echo "check_forbidden: forbidden construct found:"; echo "$hits"; status=1; fi
[ $status -eq 0 ] && echo "check_forbidden: OK"
exit $status
