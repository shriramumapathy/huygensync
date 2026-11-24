#!/usr/bin/env bash
# Lets a sound card play its headphone jack as an output of its own, beside its speakers, on any machine
# whose HDA codec wires the jack to a DAC of its own (many laptops and desktops; `huysyncd --headphones`
# says which). The kernel's generic HDA driver does this when the codec is given the "indep_hp" hint at
# boot; this script writes that hint. HuygenSync then lists "Speakers" and "Headphones" as two outputs.
#
#   sudo ./scripts/setup_independent_headphones.sh           write the hint, then restart the computer
#   sudo ./scripts/setup_independent_headphones.sh --undo    remove it, then restart the computer
#   options: --daemon PATH   the huysyncd binary to ask (default: on PATH, else this repository's build)
#
# Run by the owner, never by the daemon. It writes two files, both marked as HuygenSync's, and nothing else:
#   /lib/firmware/huysync-hda.fw          a "[codec]" block and "[hint] indep_hp = yes" per capable codec
#   /etc/modprobe.d/huysync-hda.conf      "options snd-hda-intel patch=huysync-hda.fw,..."
# If another file already sets snd-hda-intel's "patch=", it stops and says so instead of overriding it.
# On some models a vendor fixup in the kernel ignores the hint: nothing breaks, the card keeps one
# output, and HuygenSync's health check says the headphones are still not separate.
set -euo pipefail

readonly FW_NAME="huysync-hda.fw"
readonly FW="/lib/firmware/$FW_NAME"
readonly CONF="/etc/modprobe.d/huysync-hda.conf"
readonly MARK="# Written by HuygenSync's scripts/setup_independent_headphones.sh; removed by its --undo."

say() { printf 'setup_independent_headphones: %s\n' "$*"; }
die() { printf 'setup_independent_headphones: %s\n' "$*" >&2; exit 1; }

here=$(cd "$(dirname "$0")/.." && pwd)
daemon=""
mode=setup
while [ $# -gt 0 ]; do
  case "$1" in
    --undo) mode=undo ;;
    --daemon) shift; daemon=${1:-} ;;
    -h|--help) sed -n '2,19p' "$0"; exit 0 ;;
    *) die "unknown option '$1' (see --help)" ;;
  esac
  shift
done

[ "$(id -u)" = 0 ] || die "run it with sudo: it writes under /lib/firmware and /etc/modprobe.d"

ours() { [ -f "$1" ] && head -n 1 "$1" | grep -qF "$MARK"; }

if [ "$mode" = undo ]; then
  for f in "$FW" "$CONF"; do
    if ours "$f"; then rm -f "$f"; say "removed $f"
    elif [ -e "$f" ]; then say "left $f alone: HuygenSync did not write it"; fi
  done
  say "restart the computer for the sound card to go back to one output"
  exit 0
fi

if [ -z "$daemon" ]; then
  daemon=$(command -v huysyncd || true)
  for b in "$here/build/release/apps/huysyncd/huysyncd" "$here/build/debug/apps/huysyncd/huysyncd"; do
    [ -z "$daemon" ] && [ -x "$b" ] && daemon=$b
  done
fi
[ -n "$daemon" ] && [ -x "$daemon" ] || die "huysyncd not found: build it, or pass --daemon PATH"
report=$(env -u LD_LIBRARY_PATH "$daemon" --headphones) || die "'$daemon --headphones' failed"

# "codec CARD ADDRESS can_split": the vendor and subsystem ids are read from the kernel's view of it.
blocks=""
while read -r kind card addr verdict; do
  [ "$kind" = codec ] && [ "$verdict" = can_split ] || continue
  dir="/sys/class/sound/hwC${card}D${addr}"
  [ -r "$dir/vendor_id" ] && [ -r "$dir/subsystem_id" ] || { say "card $card codec $addr: no $dir, skipped"; continue; }
  vendor=$(cat "$dir/vendor_id"); subsystem=$(cat "$dir/subsystem_id")
  name=$(cat "$dir/chip_name" 2>/dev/null || echo codec)
  say "card $card: $name ($vendor, $subsystem) can play headphones separately"
  blocks+=$'\n'"[codec]"$'\n'"$vendor $subsystem $addr"$'\n'$'\n'"[hint]"$'\n'"indep_hp = yes"$'\n'
done <<<"$report"

if [ -z "$blocks" ]; then
  say "no sound card here can play headphones separately (each headphone jack shares the speakers' DAC);"
  say "nothing was changed. The jack route (Settings > Outputs) still switches between them."
  exit 0
fi

# Another patch file for snd-hda-intel would be overridden by ours (the option takes one per card).
others=$(grep -rlsE '^[[:space:]]*options[[:space:]]+snd[-_]hda[-_]intel.*patch=' /etc/modprobe.d /lib/modprobe.d \
  2>/dev/null | grep -vxF "$CONF" || true)
if [ -n "$others" ]; then
  die "another modprobe file already gives snd-hda-intel a patch= file; add '$FW_NAME' to it by hand \
(see 'grep -r patch= /etc/modprobe.d'), or remove it, then run this again"
fi
for f in "$FW" "$CONF"; do
  [ -e "$f" ] && ! ours "$f" && die "$f exists and HuygenSync did not write it; nothing was changed"
done

# One patch file per HDA controller (the option is a list by controller); the [codec] lines only match
# the codecs named, so the others are untouched.
controllers=$(grep -cE '^ *[0-9]+ \[.*\]: HDA-Intel' /proc/asound/cards || true)
[ "$controllers" -ge 1 ] || controllers=1
patches=$(printf "$FW_NAME,%.0s" $(seq "$controllers")); patches=${patches%,}

printf '%s\n%s' "$MARK" "$blocks" >"$FW"
printf '%s\noptions snd-hda-intel patch=%s\n' "$MARK" "$patches" >"$CONF"
say "wrote $FW and $CONF"
say "restart the computer; HuygenSync then shows the card's Speakers and Headphones as two outputs."
say "to undo: sudo $0 --undo, then restart"
