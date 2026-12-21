#!/usr/bin/env bash
# Build the hub firmware with plain CMake + Ninja, using PlatformIO's copy of
# ESP-IDF 6.1.1, and merge it into one .bin for address 0x0.
#
# Why not `pio run -e hub`? PlatformIO's builder stops on LVGL 9.5, because
# LVGL has several source files with the same name. The IDF build does not
# care. Needs: `pio pkg install -e hub` done once, and the LVGL and LittleFS
# components in a folder (default firmware/.local_components) if the
# component manager cannot download them.
#
# Usage: scripts/build_hub_cmake.sh [build_dir] [out.bin]
set -euo pipefail
here=$(cd "$(dirname "$0")/.." && pwd)
B=${1:-/tmp/nexusaid_hub_build}
OUT=${2:-$here/release/nexusaid_hub_waveshare.bin}
LOCAL=${NEXUS_LOCAL_COMPONENTS:-$here/firmware/.local_components}
P=~/.platformio/packages
export IDF_PATH=$P/framework-espidf
export IDF_PYTHON_ENV_PATH=$(ls -d ~/.platformio/penv/.espidf-6.1.* | head -1)
export PATH=$P/toolchain-xtensa-esp-elf/bin:$P/tool-cmake/bin:$P/tool-ninja:$IDF_PYTHON_ENV_PATH/bin:$PATH
export IDF_COMPONENT_MANAGER=${IDF_COMPONENT_MANAGER:-0}
# The bootloader step calls `python -m esptool`.
python -c "import esptool" 2>/dev/null || python -m pip install -q esptool
mkdir -p "$B"
cmake -G Ninja -S "$here/firmware" -B "$B" -DIDF_TARGET=esp32s3 -DNEXUS_APP=hub \
  -DNEXUS_LOCAL_COMPONENTS="$LOCAL" -DSDKCONFIG="$B/sdkconfig" -DPYTHON_DEPS_CHECKED=1
ninja -C "$B"
(cd "$B" && python -m esptool --chip esp32s3 merge-bin -o "$OUT" @flash_args)
echo "Flash with: esptool --chip esp32s3 --port /dev/ttyACM0 --baud 921600 write-flash 0x0 $OUT"
