#!/usr/bin/env bash
# Build the hub screen for the browser (release/web): the same app/ and ui/
# code as the hub, compiled to WebAssembly with Emscripten.
#   source /path/to/emsdk/emsdk_env.sh && scripts/build_web.sh
# Then: cd release/web && python3 -m http.server 8000, open http://localhost:8000
set -euo pipefail
cd "$(dirname "$0")/.."
B=${BUILD_DIR:-build/web}
emcmake cmake -S firmware/host -B "$B" -G Ninja -DCMAKE_BUILD_TYPE=Release -DNEXUS_SANITIZE=OFF ${LVGL_DIR:+-DLVGL_DIR=$LVGL_DIR}
cmake --build "$B" --target nexus_sim
mkdir -p release/web
cp firmware/web/index.html "$B/nexus_sim.js" "$B/nexus_sim.wasm" release/web/
echo "release/web is ready"
