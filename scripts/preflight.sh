#!/usr/bin/env bash
# Preflight: inspect the machine for everything any HuygenSync phase needs.
# This script only looks. It installs nothing and changes nothing on the system.
# Exit status is non-zero if a required item is missing.
set -u

missing_required=()
missing_recommended=()
missing_optional=()
upgrades=()  # optional system changes HuygenSync offers, repeated in the summary
pkgs=()

pm=unknown
if command -v apt-get >/dev/null 2>&1; then pm=apt
elif command -v dnf >/dev/null 2>&1; then pm=dnf
elif command -v pacman >/dev/null 2>&1; then pm=pacman
fi

# pkgname <apt> <dnf> <pacman>
pkgname() {
  case "$pm" in
    apt) echo "$1" ;;
    dnf) echo "$2" ;;
    pacman) echo "$3" ;;
    *) echo "$1" ;;
  esac
}

report() { # level name ok pkg
  local level=$1 name=$2 ok=$3 pkg=$4
  if [ "$ok" = 1 ]; then
    printf 'OK                %s\n' "$name"
    return
  fi
  case "$level" in
    required) printf 'MISSING           %s\n' "$name"; missing_required+=("$name") ;;
    recommended) printf 'MISSING           %s (recommended)\n' "$name"; missing_recommended+=("$name") ;;
    optional) printf 'OPTIONAL-MISSING  %s\n' "$name"; missing_optional+=("$name") ;;
  esac
  [ -n "$pkg" ] && pkgs+=($pkg)
}

has() { command -v "$1" >/dev/null 2>&1 && echo 1 || echo 0; }
pc() { pkg-config --exists "$1" 2>/dev/null && echo 1 || echo 0; }

version_ge() { # a >= b
  [ "$(printf '%s\n%s\n' "$2" "$1" | sort -V | head -1)" = "$2" ]
}

tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

# --- Compiler -------------------------------------------------------------
cxx_ok=0
if command -v g++ >/dev/null 2>&1; then
  v=$(g++ -dumpfullversion 2>/dev/null || g++ -dumpversion)
  version_ge "$v" 11 && cxx_ok=1
fi
if [ $cxx_ok = 0 ] && command -v clang++ >/dev/null 2>&1; then
  v=$(clang++ -dumpversion)
  version_ge "$v" 14 && cxx_ok=1
fi
report required "C++20 compiler (GCC 11+ or Clang 14+)" $cxx_ok "$(pkgname build-essential gcc-c++ base-devel)"

cmake_ok=0
if command -v cmake >/dev/null 2>&1; then
  v=$(cmake --version | head -1 | awk '{print $3}')
  version_ge "$v" 3.22 && cmake_ok=1
fi
report required "CMake 3.22+" $cmake_ok cmake
report required "Ninja" "$(has ninja)" "$(pkgname ninja-build ninja-build ninja)"
report required "pkg-config" "$(has pkg-config)" "$(pkgname pkg-config pkgconf-pkg-config pkgconf)"
report required "git" "$(has git)" git

# --- Sanitizers -----------------------------------------------------------
san_check() { # flag
  local cxx=g++
  command -v g++ >/dev/null 2>&1 || cxx=clang++
  printf 'int main(){return 0;}\n' >"$tmp/s.cpp"
  if "$cxx" -fsanitize="$1" "$tmp/s.cpp" -o "$tmp/s_$1" >/dev/null 2>&1 && "$tmp/s_$1" >/dev/null 2>&1; then
    echo 1
  else
    echo 0
  fi
}
report required "AddressSanitizer runtime" "$(san_check address)" "$(pkgname '' libasan '')"
report required "UndefinedBehaviorSanitizer runtime" "$(san_check undefined)" "$(pkgname '' libubsan '')"
report required "ThreadSanitizer runtime" "$(san_check thread)" "$(pkgname '' libtsan '')"

# --- Lint tools -----------------------------------------------------------
report recommended "clang-format" "$(has clang-format)" "$(pkgname clang-format clang-tools-extra clang)"
report recommended "clang-tidy" "$(has clang-tidy)" "$(pkgname clang-tidy clang-tools-extra clang)"

# --- Phase 9 backends -----------------------------------------------------
report recommended "ALSA headers (phase 9)" "$(pc alsa)" "$(pkgname libasound2-dev alsa-lib-devel alsa-lib)"
report recommended "PipeWire headers (phase 9)" "$(pc libpipewire-0.3)" "$(pkgname libpipewire-0.3-dev pipewire-devel pipewire)"
report recommended "sd-bus headers (phase 9)" "$(pc libsystemd)" "$(pkgname libsystemd-dev systemd-devel systemd-libs)"

# --- Optional -------------------------------------------------------------
ff=1
for m in libavformat libavcodec libavutil libswresample; do [ "$(pc $m)" = 1 ] || ff=0; done
report optional "FFmpeg libraries (phase 8)" $ff "$(pkgname 'libavformat-dev libavcodec-dev libavutil-dev libswresample-dev' ffmpeg-free-devel ffmpeg)"
report optional "libsamplerate (phase 3)" "$(pc samplerate)" "$(pkgname libsamplerate0-dev libsamplerate-devel libsamplerate)"
browser=0
for b in chromium chromium-browser google-chrome firefox; do
  if command -v "$b" >/dev/null 2>&1 && "$b" --version >/dev/null 2>&1; then browser=1; fi
done
report optional "Headless browser (phase 11)" $browser "$(pkgname chromium chromium chromium)"
node_ok=0
if command -v node >/dev/null 2>&1 && command -v npm >/dev/null 2>&1; then
  version_ge "$(node --version | tr -d v)" 20 && node_ok=1
fi
report optional "Node 20 or newer with npm (part 2, P7: web UI)" $node_ok "$(pkgname 'nodejs npm' 'nodejs npm' 'nodejs npm')"
report optional "dpkg-dev (phase 12)" "$(has dpkg-buildpackage)" "$(pkgname dpkg-dev dpkg dpkg)"
report optional "rpm (phase 12)" "$(has rpmbuild)" "$(pkgname rpm rpm-build rpm-tools)"

# --- Running on real speakers (not needed to build or to pass the gate) -----
ba=0
for b in bluealsad bluealsa; do command -v "$b" >/dev/null 2>&1 && ba=1; done
for b in /usr/bin/bluealsad /usr/bin/bluealsa /usr/sbin/bluealsad /usr/sbin/bluealsa; do [ -x "$b" ] && ba=1; done
report optional "BlueALSA daemon (Bluetooth speakers as owned outputs)" $ba "$(pkgname bluez-alsa-utils bluez-alsa bluez-alsa)"
plug=0
for d in /usr/lib/*/alsa-lib /usr/lib/alsa-lib /usr/lib64/alsa-lib; do
  [ -e "$d/libasound_module_pcm_bluealsa.so" ] && plug=1
done
report optional "BlueALSA ALSA plugin" $plug "$(pkgname libasound2-plugin-bluez bluez-alsa bluez-alsa)"
# What the running BlueALSA offers (read from D-Bus; nothing is started): beyond SBC needs a build with
# more codecs (scripts/install_bluealsa.sh); hfp-ag lets earbuds report their charge.
if command -v busctl >/dev/null 2>&1 && \
   codecs=$(busctl --system get-property org.bluealsa /org/bluealsa org.bluealsa.Manager1 Codecs 2>/dev/null); then
  a2dp=$(printf '%s\n' "$codecs" | tr ' ' '\n' | sed -n 's/^"A2DP-source:\(.*\)"$/\1/p' | tr '\n' ' ')
  echo "INFO              BlueALSA codecs for speakers: ${a2dp:-none}"
  case "$a2dp" in *AAC*|*aptX*|*LDAC*) ;; *) echo "INFO              only SBC: sudo ./scripts/install_bluealsa.sh builds BlueALSA with AAC, aptX, aptX HD, LDAC"
    upgrades+=("sudo ./scripts/install_bluealsa.sh   (BlueALSA offers SBC only and no earbud battery)") ;; esac
  profiles=$(busctl --system get-property org.bluealsa /org/bluealsa org.bluealsa.Manager1 Profiles 2>/dev/null || true)
  case "$profiles" in *HFP-AG*) echo "OK                BlueALSA hands-free profile (earbuds report their charge)" ;;
    *) echo "INFO              BlueALSA runs without its hands-free profile: earbuds cannot report their charge" ;; esac
else
  echo "INFO              BlueALSA is not running now: its codecs are read when HuygenSync has started it"
fi
if id -nG 2>/dev/null | tr ' ' '\n' | grep -qx audio; then echo "OK                user is in the 'audio' group"
else echo "INFO              user is not in the 'audio' group (BlueALSA's D-Bus policy usually needs it: sudo usermod -aG audio \$USER, then log in again)"; fi
if ls /etc/polkit-1/rules.d/50-huysync-bluealsa.rules >/dev/null 2>&1; then echo "OK                polkit rule for starting BlueALSA"
else echo "INFO              polkit rule for starting BlueALSA not seen (packaging/polkit/50-huysync-bluealsa.rules; the directory may be unreadable)"; fi

# --- Environment facts ----------------------------------------------------
echo
here=$(cd "$(dirname "$0")/.." && pwd)
free_kb=$(df -Pk "$here" | awk 'NR==2{print $4}')
free_gb=$((free_kb / 1024 / 1024))
if [ "$free_gb" -ge 5 ]; then echo "OK                disk space: ${free_gb} GB free"
else echo "MISSING           disk space: ${free_gb} GB free (need 5)"; missing_required+=("disk space"); fi
echo "INFO              CPU cores: $(nproc 2>/dev/null || echo unknown)"
echo "INFO              package manager: $pm"
if git -C "$here" rev-parse >/dev/null 2>&1; then
  remote=$(git -C "$here" remote 2>/dev/null | head -1)
  echo "INFO              git remote: ${remote:-none configured}"
else
  echo "INFO              git remote: not a repository yet"
fi
name=$(git config user.name 2>/dev/null || true)
email=$(git config user.email 2>/dev/null || true)
if [ -n "$name" ] && [ -n "$email" ]; then echo "OK                git identity: $name <$email>"
else echo "MISSING           git identity (git config user.name / user.email)"; missing_required+=("git identity"); fi

# --- Summary --------------------------------------------------------------
echo
echo "Summary: ${#missing_required[@]} required, ${#missing_recommended[@]} recommended, ${#missing_optional[@]} optional missing."
for u in "${upgrades[@]:-}"; do [ -n "$u" ] && echo "Optional upgrade: $u"; done
# drop empties and duplicates
uniq_pkgs=$(printf '%s\n' "${pkgs[@]:-}" | tr ' ' '\n' | awk 'NF && !seen[$0]++' | tr '\n' ' ')
if [ -n "${uniq_pkgs// /}" ]; then
  case "$pm" in
    apt) echo "Install command: sudo apt-get install -y $uniq_pkgs" ;;
    dnf) echo "Install command: sudo dnf install -y $uniq_pkgs" ;;
    pacman) echo "Install command: sudo pacman -S --needed $uniq_pkgs" ;;
    *) echo "Packages needed: $uniq_pkgs" ;;
  esac
fi

[ ${#missing_required[@]} -eq 0 ]
