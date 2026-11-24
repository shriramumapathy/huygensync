#!/usr/bin/env bash
# Builds and installs BlueALSA with every codec Debian/Ubuntu can build it with (AAC, aptX, aptX HD,
# LDAC, LC3-SWB besides SBC) and its hands-free profile, in place of the distribution's package, which
# offers SBC only. HuygenSync then lets speakers that support a better codec use it, and reads the
# charge earbuds report over their hands-free link.
#
#   sudo ./scripts/install_bluealsa.sh               build and install (again: rebuilds)
#   sudo ./scripts/install_bluealsa.sh --uninstall   remove it and put the distribution's package back
#   sudo ./scripts/install_bluealsa.sh --no-aac      without AAC (fdk-aac has its own licence)
#   sudo ./scripts/install_bluealsa.sh --service-only   rewrite only the service drop-in (no rebuild)
#
# Run by the owner, never by the daemon. Debian/Ubuntu (apt) only; elsewhere it stops and says so.
# Licences: BlueALSA is MIT. It links libfdk-aac (Fraunhofer FDK licence, approved by the owner on
# 2026-11-24), libfreeaptx (LGPL-2.1), libldacbt (Apache-2.0), liblc3 (Apache-2.0), all as system
# libraries; HuygenSync itself links none of them.
#
# What it changes, all reversed by --uninstall:
#   - removes the packages bluez-alsa-utils and libasound2-plugin-bluez;
#   - installs BlueALSA under /usr (binaries, ALSA plugin, D-Bus policy, systemd unit) from source kept
#     in /usr/local/src/huysync-bluealsa;
#   - writes /etc/systemd/system/bluealsa.service.d/zz-huysync-profiles.conf so the service runs the
#     A2DP source and hands-free (HFP-AG) profiles. "zz" sorts it after every other drop-in, so it is
#     the one that applies; a drop-in somebody else wrote is reported, never edited;
#   - leaves bluealsa.service disabled: HuygenSync starts it when it takes the speakers over.
set -euo pipefail

readonly VERSION="v4.3.1"
readonly REPO="https://github.com/arkq/bluez-alsa.git"
readonly SRC="/usr/local/src/huysync-bluealsa"
readonly DROPIN_DIR="/etc/systemd/system/bluealsa.service.d"
readonly DROPIN="$DROPIN_DIR/zz-huysync-profiles.conf"
readonly DISTRO_PKGS=(bluez-alsa-utils libasound2-plugin-bluez)
# BlueALSA 4 offers only SBC and AAC unless each other codec is named with -c (src/main.c, --codec).
readonly ARGS="-S -p a2dp-source -p hfp-ag -c aptX -c aptX-HD -c LDAC"

say() { printf 'install_bluealsa: %s\n' "$*"; }
die() { printf 'install_bluealsa: %s\n' "$*" >&2; exit 1; }

aac=1
mode=install
for arg in "$@"; do
  case "$arg" in
    --uninstall) mode=uninstall ;;
    --no-aac) aac=0 ;;
    --service-only) mode=service ;;
    -h|--help) sed -n '2,24p' "$0"; exit 0 ;;
    *) die "unknown option '$arg' (see --help)" ;;
  esac
done

[ "$(id -u)" = 0 ] || die "run it with sudo: it installs system packages"
command -v apt-get >/dev/null 2>&1 || die "this script knows Debian and Ubuntu (apt) only"

stop_service() {
  if systemctl is-active --quiet bluealsa.service; then
    say "stopping bluealsa.service (HuygenSync starts it again when it takes the speakers over)"
    systemctl stop bluealsa.service
  fi
}

other_dropins() {
  [ -d "$DROPIN_DIR" ] || return 0
  local f
  for f in "$DROPIN_DIR"/*.conf; do
    [ -e "$f" ] && [ "$f" != "$DROPIN" ] && grep -q '^ExecStart=' "$f" && \
      say "note: $f also sets ExecStart; $DROPIN comes after it and is the one that applies"
  done
  return 0
}

write_service() {
  mkdir -p "$DROPIN_DIR"
  cat >"$DROPIN" <<EOF
# Written by HuygenSync's scripts/install_bluealsa.sh; removed by its --uninstall.
# A2DP source for speakers with every codec built in, and the hands-free profile only so earbuds
# can report their charge (HuygenSync never opens a call link). "zz-" sorts it after other drop-ins.
[Service]
ExecStart=
ExecStart=/usr/bin/bluealsa $ARGS
EOF
  other_dropins
  systemctl daemon-reload
  systemctl disable bluealsa.service >/dev/null 2>&1 || true
}

if [ "$mode" = service ]; then
  stop_service
  write_service
  say "wrote $DROPIN: bluealsa $ARGS"
  say "restart huysyncd (or: huysyncctl release; huysyncctl takeover) to use it"
  exit 0
fi

if [ "$mode" = uninstall ]; then
  stop_service
  if [ -f "$SRC/Makefile" ]; then
    say "removing the BlueALSA built here"
    make -C "$SRC" uninstall >/dev/null
  fi
  rm -f "$DROPIN"
  rmdir --ignore-fail-on-non-empty "$DROPIN_DIR" 2>/dev/null || true
  say "putting the distribution's package back: ${DISTRO_PKGS[*]}"
  apt-get install -y "${DISTRO_PKGS[@]}"
  systemctl daemon-reload
  systemctl disable bluealsa.service >/dev/null 2>&1 || true
  say "done; the source in $SRC is kept (delete it if you like)"
  exit 0
fi

deps=(build-essential git autoconf automake libtool pkg-config libasound2-dev libbluetooth-dev
      libdbus-1-dev libglib2.0-dev libsbc-dev libsystemd-dev systemd-dev libfreeaptx-dev libldacbt-enc-dev
      libldacbt-abr-dev liblc3-dev)
[ "$aac" = 1 ] && deps+=(libfdk-aac-dev)
say "installing what the build needs: ${deps[*]}"
# Read the whole answer first: under pipefail, "apt-cache ... | grep -q" fails when grep stops reading early.
fdk_policy=$(apt-cache policy libfdk-aac-dev 2>/dev/null || true)
if [ "$aac" = 1 ] && ! grep -q 'Candidate: [0-9]' <<<"$fdk_policy"; then
  die "libfdk-aac-dev is not available: enable the 'multiverse' (Ubuntu) or 'non-free' (Debian) \
component, run 'sudo apt update', and try again; or pass --no-aac"
fi
apt-get install -y "${deps[@]}"

if [ -d "$SRC/.git" ]; then
  say "updating $SRC to $VERSION"
  git -C "$SRC" fetch --tags --quiet origin
else
  say "fetching BlueALSA $VERSION into $SRC"
  git clone --quiet "$REPO" "$SRC"
fi
git -C "$SRC" -c advice.detachedHead=false checkout --quiet "refs/tags/$VERSION"
say "building commit $(git -C "$SRC" rev-parse --short HEAD) ($VERSION)"

conf=(--prefix=/usr --sysconfdir=/etc --localstatedir=/var
      --enable-aptx --enable-aptx-hd --with-libfreeaptx --enable-ldac --enable-lc3-swb
      --enable-cli --enable-systemd
      "--with-systemdbluealsaargs=$ARGS")
[ "$aac" = 1 ] && conf+=(--enable-aac)
(cd "$SRC" && autoreconf --install --force >/dev/null && ./configure "${conf[@]}" >/dev/null)
make -C "$SRC" -j"$(nproc)" >/dev/null

stop_service
installed=()
for p in "${DISTRO_PKGS[@]}"; do dpkg -s "$p" >/dev/null 2>&1 && installed+=("$p"); done
if [ ${#installed[@]} -gt 0 ]; then
  say "removing the distribution's package: ${installed[*]}"
  apt-get remove -y "${installed[@]}"
fi
make -C "$SRC" install >/dev/null

write_service

codecs=$(/usr/bin/bluealsa --version 2>/dev/null || true)
say "installed BlueALSA ${codecs:-$VERSION}"
say "codecs built in: SBC aptX aptX-HD LDAC LC3-SWB$( [ "$aac" = 1 ] && printf ' AAC')"
say "restart huysyncd (or: huysyncctl release; huysyncctl takeover) to use it"
