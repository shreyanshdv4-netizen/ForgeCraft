#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"

echo "=== [1/2] Building & Running Forge Audio Engine Tests ==="
g++ -std=c++17 -O2 -Wall -Wextra -I engine \
    tests/test_audio.cpp engine/audio/*.cpp \
    -lpthread -o /tmp/forge_test_audio
/tmp/forge_test_audio

echo ""
echo "=== [2/2] Building & Running Forge Engine + Headless OpenGL ES Render Tests ==="
g++ -std=c++17 -O2 -Wall -Wextra -I engine \
    tests/test_engine_and_render.cpp \
    engine/core/*.cpp engine/voxel/*.cpp engine/world/*.cpp \
    engine/physics/*.cpp engine/player/*.cpp engine/entities/*.cpp \
    engine/inventory/*.cpp engine/crafting/*.cpp engine/audio/*.cpp \
    engine/storage/*.cpp engine/input/*.cpp engine/renderer/*.cpp \
    -lEGL -lGLESv2 -lpthread -o /tmp/forge_test_engine_and_render
/tmp/forge_test_engine_and_render

python3 - <<'PY'
import glob, os
from PIL import Image
for p in sorted(glob.glob("docs/screenshots/*.tga")):
    im = Image.open(p)
    out = p[:-4] + ".png"
    im.save(out)
    os.remove(p)
    print("Exported screenshot:", out, im.size)
PY

echo ""
echo "ALL FORGE CRAFT TESTS PASSED."
