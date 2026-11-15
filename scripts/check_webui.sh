#!/usr/bin/env bash
# The web UI's part of the gate: the generated API client is current, types, lint and unit tests pass, the
# bundle the daemon serves builds from the sources, and (when a debug daemon and a Chrome are present) a
# headless browser works every tab against the simulated daemon with no network.
# Skips with a note, never a pass, when Node or the installed packages are missing.
set -u
root=$(cd "$(dirname "$0")/.." && pwd)
web="$root/apps/webui"
if ! command -v npm >/dev/null 2>&1; then
  echo "check_webui: SKIPPED: Node is not installed"
  exit 0
fi
if [ ! -d "$web/node_modules" ]; then
  echo "check_webui: SKIPPED: run 'npm ci' in apps/webui first"
  exit 0
fi
cd "$web" || exit 1
npm run --silent check || { echo "check_webui: check failed"; exit 1; }
npx --no-install tsc --noEmit && npx --no-install vite build --logLevel warn || { echo "check_webui: build failed"; exit 1; }
daemon="$root/build/debug/apps/huysyncd/huysyncd"
chrome=""
for c in google-chrome chromium chromium-browser; do
  command -v "$c" >/dev/null 2>&1 && { chrome=$(command -v "$c"); break; }
done
if [ -x "$daemon" ] && [ -n "$chrome" ]; then
  node e2e/run.mjs --daemon "$daemon" --chrome "$chrome" || { echo "check_webui: browser run failed"; exit 1; }
else
  echo "check_webui: browser run SKIPPED (needs build/debug huysyncd and Chrome or Chromium)"
fi
echo "check_webui: OK"
