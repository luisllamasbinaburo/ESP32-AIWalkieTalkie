#!/usr/bin/env bash
# Builds the simulator and regenerates docs/images. Needs CMake, a C++17 compiler and,
# optionally, ImageMagick (`magick`) to shrink the GIF and the PNG files.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
SIM="$ROOT/tools/simulator"
OUT="$ROOT/docs/images"

cmake -S "$SIM" -B "$SIM/build" > /dev/null
cmake --build "$SIM/build" --config Release > /dev/null

EXE="$SIM/build/walkie_sim"
[ -f "$SIM/build/Release/walkie_sim.exe" ] && EXE="$SIM/build/Release/walkie_sim.exe"
mkdir -p "$OUT"
"$EXE" "$OUT"

# Store only the pixels that change between frames, and recompress the PNG files
if command -v magick > /dev/null; then
  magick "$OUT/demo.gif" -layers Optimize "$OUT/demo.gif"
  for png in "$OUT/states.png" "$OUT/core2.png"; do magick "$png" -define png:compression-level=9 "$png"; done
fi
ls -la "$OUT"
