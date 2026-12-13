#!/bin/bash
# Build the device .deb natively for arm64 inside Debian trixie, the Cardputer
# Zero's own release. On Apple Silicon, Docker/Colima runs arm64 Linux, so no
# cross toolchain or BSP sysroot is involved. The host tests run in the
# container too, on the device's own architecture, before anything is packed.
#
# LVGL_SRC may point at an existing checkout of LVGL v9.5.0 to skip the download.
set -euo pipefail
cd "$(dirname "$0")"
mounts=(-v "$PWD:/src")
defs=()
if [ -n "${LVGL_SRC:-}" ]; then
  mounts+=(-v "$(cd "$LVGL_SRC" && pwd):/deps/lvgl:ro"); defs+=(-DFETCHCONTENT_SOURCE_DIR_LVGL=/deps/lvgl)
fi
docker run --rm --platform linux/arm64 "${mounts[@]}" -w /src debian:trixie-slim bash -euc "
  apt-get update -qq
  apt-get install -y -qq --no-install-recommends \
      build-essential cmake ninja-build pkg-config git ca-certificates \
      libpng-dev libjpeg62-turbo-dev libfreetype-dev zlib1g-dev libfmt-dev \
      dpkg-dev file >/dev/null
  rm -rf app/build/cm0-native
  cmake -S app -B app/build/cm0-native -G Ninja -DCMAKE_BUILD_TYPE=Release \
      -DUSE_DESKTOP=OFF -DUSB_QUARANTINE_TESTS=ON -DCM0_ALLOW_FETCH_DEPS=OFF ${defs[*]:-}
  cmake --build app/build/cm0-native -j\$(nproc)
  (cd app/build/cm0-native && ctest --output-on-failure)
  (cd app/build/cm0-native && cpack -G DEB)
"
ls -l dist/*.deb
