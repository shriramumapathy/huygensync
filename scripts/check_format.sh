#!/usr/bin/env bash
# Fails if any first-party C++ file differs from clang-format's output.
#   check_format.sh          check
#   check_format.sh --fix    reformat in place
set -u
root=$(cd "$(dirname "$0")/.." && pwd)
if ! command -v clang-format >/dev/null 2>&1; then
  echo "check_format: SKIPPED (clang-format not installed)"; exit 0
fi
mapfile -t files < <(cd "$root" && find core include backends sources apps tests \
  \( -name '*.cpp' -o -name '*.hpp' -o -name '*.h' \) -not -path '*/build/*' 2>/dev/null | sort)
[ ${#files[@]} -eq 0 ] && { echo "check_format: OK (no files)"; exit 0; }
cd "$root" || exit 1
if [ "${1:-}" = "--fix" ]; then clang-format -i "${files[@]}"; echo "check_format: reformatted ${#files[@]} files"; exit 0; fi
log=$(mktemp)
if clang-format --dry-run --Werror "${files[@]}" 2>"$log"; then
  rm -f "$log"; echo "check_format: OK (${#files[@]} files)"
else
  head -40 "$log"; rm -f "$log"; exit 1
fi
