#!/usr/bin/env bash
# Packaging check (phase 12): install the release build into a temporary prefix, check the tree, build an
# external project against the installed CMake package and run it, and build the .deb and .rpm. Nothing is
# installed on the system.
set -u
root=$(cd "$(dirname "$0")/.." && pwd)
build=$root/build/release
[ -d "$build" ] || { echo "check_packaging: release build missing"; exit 1; }
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
status=0
fail() { echo "check_packaging: $*"; status=1; }

cmake --install "$build" --prefix "$tmp/prefix" >/dev/null || fail "install failed"
for f in bin/huysyncd bin/huysyncctl include/huysync/engine/engine.hpp include/huysync/api/api_server.hpp \
         lib/cmake/huysync/huysyncConfig.cmake lib/cmake/huysync/huysyncTargets.cmake lib/libhuysync_engine.a \
         share/huysync/webui/index.html share/huysync/webui/app.js share/huysync/webui/style.css \
         share/huysync/webui/favicon.svg share/huysync/webui/fonts-LICENSE.txt share/huysync/webui/favicon-ok.svg lib/systemd/user/huysyncd.service \
         share/man/man1/huysyncd.1 share/man/man1/huysyncctl.1 share/man/man7/huysync.7 share/icons/hicolor/scalable/apps/huysync.svg share/doc/huysync/README.md \
         share/doc/huysync/50-huysync-bluealsa.rules share/doc/huysync/receivers/README.md \
         share/doc/huysync/receivers/shairport-sync.conf share/doc/huysync/receivers/librespot.service \
         share/doc/huysync/receivers/spotifyd.conf; do
  [ -e "$tmp/prefix/$f" ] || fail "missing from the install tree: $f"
done
# The tray comes with its autostart entry, when it was built (it needs sd-bus).
if [ -e "$tmp/prefix/bin/huysync-tray" ]; then
  [ -e "$tmp/prefix/etc/xdg/autostart/huysync-tray.desktop" ] || fail "huysync-tray has no autostart entry"
fi
# The installed page is the built bundle, not the sources.
grep -q 'src="./app.js"' "$tmp/prefix/share/huysync/webui/index.html" 2>/dev/null ||
  fail "the installed web UI is not the built bundle (apps/webui/dist)"
for f in include/catch2 bin/unit_util share/huysync/webui/src share/huysync/webui/node_modules; do
  [ -e "$tmp/prefix/$f" ] && fail "test material installed: $f"
done

# An external project consuming the installed package.
mkdir -p "$tmp/consumer"
cat > "$tmp/consumer/CMakeLists.txt" <<'CM'
cmake_minimum_required(VERSION 3.22)
project(consumer CXX)
set(CMAKE_CXX_STANDARD 20)
find_package(huysync 0.1 REQUIRED)
add_executable(consumer main.cpp)
target_link_libraries(consumer PRIVATE huysync::huysync)
CM
cat > "$tmp/consumer/main.cpp" <<'CPP'
#include <cstdio>
#include "huysync/engine/engine.hpp"
#include "huysync/util/fake_clock.hpp"
#include "huysync/util/version.hpp"
int main() {
  huysync::util::FakeClock clock;
  huysync::engine::EngineConfig cfg;
  cfg.deterministic = true;
  huysync::engine::Engine engine(cfg, clock);
  engine.start();
  engine.step();
  std::printf("huysync %s running=%d\n", std::string(huysync::util::version()).c_str(), engine.status().running ? 1 : 0);
  return engine.status().running ? 0 : 1;
}
CPP
if cmake -S "$tmp/consumer" -B "$tmp/consumer/build" -G Ninja -DCMAKE_PREFIX_PATH="$tmp/prefix" >/dev/null &&
   cmake --build "$tmp/consumer/build" >/dev/null; then
  out=$(env -u LD_LIBRARY_PATH "$tmp/consumer/build/consumer")
  [ "$out" = "huysync 0.1.0 running=1" ] || fail "consumer printed '$out'"
else
  fail "the installed package could not be consumed"
fi

# Packages: built, inspected, never installed.
if (cd "$build" && cpack -G DEB -B "$tmp/pkg" >/dev/null 2>&1); then
  deb=$(ls "$tmp"/pkg/*.deb 2>/dev/null | head -1)
  [ -n "$deb" ] || fail "no .deb produced"
  [ -n "$deb" ] && { dpkg-deb -c "$deb" > "$tmp/deb.txt"; grep -q "usr/bin/huysyncd" "$tmp/deb.txt" || fail ".deb lacks huysyncd"; }
else
  fail "cpack DEB failed"
fi
if command -v rpmbuild >/dev/null 2>&1; then
  if (cd "$build" && cpack -G RPM -B "$tmp/pkg" >/dev/null 2>&1); then
    ls "$tmp"/pkg/*.rpm >/dev/null 2>&1 || fail "no .rpm produced"
  else
    fail "cpack RPM failed"
  fi
else
  echo "check_packaging: rpmbuild not installed, .rpm SKIPPED"
fi
[ $status -eq 0 ] && echo "check_packaging: OK"
exit $status
