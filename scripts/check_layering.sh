#!/usr/bin/env bash
# Layering check: nothing under core/ or include/ may include a platform header or name a backend.
#   check_layering.sh [root]      check the tree at root (default: the repository)
#   check_layering.sh --self-test prove the check fails when a platform header is added to core/
set -u

platform_headers='(alsa/|pipewire/|spa/|systemd/|dbus|windows\.h|winrt/|mmdeviceapi|audioclient|sys/|unistd\.h|pthread\.h|poll\.h|fcntl\.h|netinet/|arpa/|netdb\.h|signal\.h|dlfcn\.h|libav|samplerate\.h)'
backend_names='\b(alsa|pipewire|bluez|bluealsa|wasapi|winrt|snd_pcm|sd_bus|pw_stream)\b'

check() {
  local root=$1 status=0 dirs=()
  for d in core include; do [ -d "$root/$d" ] && dirs+=("$root/$d"); done
  [ ${#dirs[@]} -eq 0 ] && return 0
  local hits
  hits=$(grep -rnE --include='*.hpp' --include='*.cpp' --include='*.h' \
    "^[[:space:]]*#[[:space:]]*include[[:space:]]*[<\"]$platform_headers" "${dirs[@]}")
  if [ -n "$hits" ]; then
    echo "check_layering: platform header included from core:"; echo "$hits"; status=1
  fi
  # Names in code, ignoring // comments.
  hits=$(grep -rnE --include='*.hpp' --include='*.cpp' --include='*.h' -i "$backend_names" "${dirs[@]}" |
    sed -E 's#^([^:]*:[0-9]+:)(.*)$#\1\2#' |
    awk -F: '{ line=$0; sub(/^[^:]*:[0-9]+:/, "", line); sub(/\/\/.*/, "", line);
               if (tolower(line) ~ /(^|[^a-z_])(alsa|pipewire|bluez|bluealsa|wasapi|winrt|snd_pcm|sd_bus|pw_stream)([^a-z_]|$)/) print $0 }')
  if [ -n "$hits" ]; then
    echo "check_layering: backend named in core:"; echo "$hits"; status=1
  fi
  # Core CMake must not link a backend target.
  hits=$(grep -rnE 'huysync_backend_' "$root/core" --include=CMakeLists.txt 2>/dev/null)
  if [ -n "$hits" ]; then
    echo "check_layering: core links a backend:"; echo "$hits"; status=1
  fi
  return $status
}

if [ "${1:-}" = "--self-test" ]; then
  tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
  mkdir -p "$tmp/core/x"
  echo 'int ok();' >"$tmp/core/x/clean.cpp"
  check "$tmp" >/dev/null || { echo "self-test FAILED: clean tree rejected"; exit 1; }
  echo '#include <alsa/asoundlib.h>' >"$tmp/core/x/bad.cpp"
  if check "$tmp" >/dev/null; then echo "self-test FAILED: platform header not detected"; exit 1; fi
  rm "$tmp/core/x/bad.cpp"
  echo 'void f() { open_pipewire_stream(); } int alsa = 0;' >"$tmp/core/x/bad2.cpp"
  if check "$tmp" >/dev/null; then echo "self-test FAILED: backend name not detected"; exit 1; fi
  rm "$tmp/core/x/bad2.cpp"
  echo '// mentions ALSA only in a comment' >"$tmp/core/x/comment.cpp"
  check "$tmp" >/dev/null || { echo "self-test FAILED: comment rejected"; exit 1; }
  echo "check_layering self-test: OK"
  exit 0
fi

root=${1:-$(cd "$(dirname "$0")/.." && pwd)}
if check "$root"; then echo "check_layering: OK"; else exit 1; fi
