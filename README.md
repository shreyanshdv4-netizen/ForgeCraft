# FORGE CRAFT — Custom C++ 3D Voxel Sandbox Game for Android

**FORGE CRAFT** is a complete 3D voxel sandbox Android game built **entirely from scratch** on **Forge Engine** — an original C++17 game engine using Android NDK, JNI, Kotlin, OpenGL ES 2.0 (with automatic OpenGL ES 3.0 negotiation), and OpenSL ES audio.

> **Zero Third-Party Game Engines**: No Unity, Godot, Unreal, LibGDX, jMonkeyEngine, or third-party game frameworks are used anywhere in this codebase. Every subsystem — math, noise, greedy meshing, lighting, physics, rendering, UI, audio mixing, crafting, AI, and world persistence — is implemented directly in `engine/`.

---

## Built APK Artifacts

| Build Variant | Output Path | Size | SHA-256 |
|---|---|---|---|
| **Debug APK** | `android/app/build/outputs/apk/debug/app-debug.apk` | **4.5 MB** | `deb21db96b684115c76c7412a061f993eb117a4e55b340cebae057300425a3ce` |
| **Release APK (Signed)** | `android/app/build/outputs/apk/release/app-release.apk` | **2.9 MB** | `115df997d130f1d2e9abcb25b9bb79920b0d408486b7660b57772034d1a35531` |

Bundled native ABIs: **`arm64-v8a`**, **`armeabi-v7a`**, **`x86_64`** (Android 7.0 / API 24 through Android 15 / API 35, with 16 KB ELF page alignment).

---

## Custom Forge Engine Systems (18 Modules)

1. **3D OpenGL ES Renderer (`engine/renderer/`, `engine/shaders/`)**: OpenGL ES 2.0 baseline with ES 3.0 context & 32-bit index detection, recycled chunk VBO/IBO slot pool, dynamic `glBufferSubData` batching, depth & back-face culling, Gribb-Hartmann frustum culling, distance fog, animated water ripples, sky dome, stars, orbiting Sun/Moon, drifting 3D voxel clouds, projected entity drop shadows, 10-stage mining cracks, and first-person arm/tool/block rendering.
2. **Voxel Block Engine (`engine/voxel/Block.*`)**: 48 block types across terrain, ores, liquids, transparent glass/ice, cross flora, light-emitting torches & Forge lamps, crafting tables, and furnaces.
3. **Chunk Management & Greedy Meshing (`engine/voxel/Chunk.*`)**: `16x128x16` chunks meshed via 6-face greedy quad merging (`~49%` quad reduction vs exposed faces) with smooth 4-corner ambient occlusion across `Opaque`, `Cutout`, and back-to-front `Translucent` passes.
4. **Procedural Terrain Generator (`engine/world/TerrainGen.*`)**: Deterministic 64-bit seeded Perlin/fBm/Ridged multifractal biomes (**Mountains**, **Forests**, **Plains**, **Deserts**, **Beaches**, **Oceans**), 3D underground caves, Coal/Iron/Gold/Diamond veins, oak & birch trees, cacti, and wildflowers.
5. **Non-Blocking World Streaming (`engine/world/World.*`, `engine/core/Jobs.*`)**: Priority worker thread pool generates chunks and builds greedy meshes asynchronously so the OpenGL ES render thread never stalls.
6. **Camera System (`engine/renderer/Camera.h`)**: Perspective camera, walk bobbing, sprint/flight dynamic FOV, and frustum extraction.
7. **Collision & Physics (`engine/physics/Physics.*`)**: Swept AABB voxel collision, sneak-ledge fall prevention, mob auto-step, water buoyancy & oxygen submersion sensors, and cactus contact detection.
8. **Player Controller (`engine/player/Player.*`)**: Complete **Survival** (health, hunger, saturation, oxygen bubbles, fall/drown/starve/cactus/mob damage, natural regeneration, tool-tier mining speed, respawn) and **Creative** (invulnerability, free flight, instant mining, unlimited building, full block catalog) modes.
9. **Lighting System (`engine/voxel/Chunk.cpp`, `engine/world/World.cpp`)**: Dual-channel 4-bit skylight + 4-bit block-light 3D BFS flood fill with dynamic updates when placing/breaking blocks or torches and smooth day/night transitions.
10. **Texture Atlas & Font System (`engine/renderer/AtlasTiles.h`, `Texture.*`, `tools/assetgen/`)**: Reproducible Python procedural generators producing 100% original 16x16 pixel-art `atlas.tga` (`256x256`) and proportional `font.tga` (`128x64`).
11. **Entity Management (`engine/entities/Entity.*`)**: `ObjectPool`-backed animals (**Pig**, **Cow**, **Chicken**), night hostile mobs (**Ghoul**, **Crawler**, **Blaster** with fuse & crater explosion, **Skeleton**), and magnetic 3D item drops.
12. **Inventory System (`engine/inventory/`)**: 36-slot inventory (9 hotbar + 27 backpack), 64-item stacking, tool durability bars, and Creative catalog.
13. **Crafting & Furnace Smelting (`engine/crafting/`)**: 2x2 inventory & 3x3 Crafting Table shaped/mirrored/shapeless pattern matching, 1-tap **Quick Forge** touch recipe list, and timed Furnace ore/food smelting.
14. **Audio Engine (`engine/audio/`)**: Custom 24-voice stereo software mixer (linear-interpolated pitch resampling, equal-power 3D panning, distance attenuation, voice stealing) feeding Android **OpenSL ES** + 24 procedurally synthesized WAV effects.
15. **Persistent World Save System (`engine/storage/WorldSave.*`)**: RLE-compressed modified chunk deltas, player/inventory/furnace serialization, 64-bit FNV-1a checksum verification, atomic `.tmp` + `fsync` + `rename` safe writes, and 45-second autosave.
16. **Multitouch Controls (`engine/input/TouchInput.*`)**: 10-pointer multitouch virtual joystick, right-thumb camera look, `JMP`/`SNK`/`RUN`/`FLY`/`MINE`/`USE` buttons, hotbar, adjustable sensitivity, and an interactive drag-and-drop **Control Layout Editor**.
17. **Menus & UI (`engine/core/Game.*`, `engine/renderer/UIRenderer.*`)**: Live 3D orbiting panorama Main Menu, World Selection, World Creation (with native Android keyboard input for name & seed), Pause Menu, Inventory/Workbench/Furnace/Creative UI, Settings, Control Editor, Death/Respawn, and About screen.
18. **Memory Management (`engine/core/Jobs.h`, `WorldRenderer.*`)**: Free-list `ObjectPool<T>` for entities and particles, recycled GPU VBO/IBO slots, and capacity-reused dynamic `glBufferSubData` streams (~14.6 MB pure engine RSS with 89 loaded chunks).

---

## Project Structure

```text
ForgeCraft/
  android/                  # Gradle + Kotlin Activity/GLSurfaceView + JNI CMake build
    app/
      src/main/cpp/         # JniBridge.cpp + CMakeLists.txt
      src/main/java/        # MainActivity.kt, ForgeGLSurfaceView.kt, NativeBridge.kt
      src/main/res/         # Adaptive Forge Craft anvil icon & fullscreen theme
      build.gradle
    build.gradle
    settings.gradle
  engine/                   # Custom C++17 Forge Engine (zero game-engine dependencies)
    core/                   # Math, Noise, Jobs/ObjectPool, Platform, Log, Game
    renderer/               # GLHeaders, Shader, Texture, WorldRenderer, UIRenderer, ParticleSystem
    voxel/                  # Block registry, Chunk lighting & 6-face Greedy Mesher
    world/                  # TerrainGen (biomes, caves, ores, trees), World streaming & raycast
    physics/                # Swept AABB voxel physics & fluid collision
    player/                 # Survival & Creative player controller
    entities/               # Animals, hostile mobs & 3D dropped items
    inventory/              # Item registry & 36-slot Inventory
    crafting/               # 2x2 / 3x3 recipes, Quick Forge & Furnace smelting
    audio/                  # 24-voice software mixer & OpenSL ES backend
    storage/                # Atomic checksummed RLE world & settings persistence
    input/                  # Multitouch controls & interactive layout editor
    shaders/                # GLSL ES 1.00 vertex & fragment shaders
  assets/
    textures/atlas.tga      # Original 256x256 procedural pixel-art atlas
    fonts/font.tga          # Original 128x64 bitmap font
    sounds/*.wav            # 24 synthesized PCM16 sound effects
    shaders/*               # Bundled GLSL ES shaders
  tools/assetgen/           # Reproducible Python procedural texture, font & sound generators
  tests/                    # 81-assertion C++ unit, gameplay & headless OpenGL ES render tests
  docs/                     # ARCHITECTURE.md, TROUBLESHOOTING.md, atlas/font previews & screenshots
  README.md
```

---

## Building from Source

### 1. Required Dependencies
- **JDK 17 or 21**
- **Android SDK** (`platforms;android-35`, `build-tools;35.0.0`)
- **Android NDK** `27.2.12479018` and **CMake** `3.22.1`
- **Python 3 + Pillow** *(optional, only to re-run `tools/assetgen/generate_all.sh`)*

### 2. Build Debug & Signed Release APKs
```bash
cd ForgeCraft/android
export ANDROID_HOME=/opt/android-sdk   # or set sdk.dir in android/local.properties
./gradlew assembleDebug assembleRelease
```

Outputs:
- Debug APK: `ForgeCraft/android/app/build/outputs/apk/debug/app-debug.apk`
- Signed Release APK: `ForgeCraft/android/app/build/outputs/apk/release/app-release.apk`

### 3. Install on a Real Android Device
Enable **USB Debugging** in Developer Options on your Android phone/tablet, connect via USB, and run:
```bash
adb install -r ForgeCraft/android/app/build/outputs/apk/release/app-release.apk
adb shell am start -n com.forgecraft.game/.MainActivity
```
*(Or copy `app-release.apk` directly to your phone and tap it in your Files app to sideload.)*

### 4. Run Automated Engine & Headless OpenGL ES Tests
```bash
cd ForgeCraft
./tests/run_tests.sh
```
Runs **35 audio mixer/WAV tests** + **46 voxel/biome/greedy-mesh/crafting/furnace/physics/mining/lighting/save-load/headless-EGL-GLES render tests** and exports live 1280x720 rendered screenshots to `docs/screenshots/`.

---

## Documentation
- [Forge Engine Architecture](docs/ARCHITECTURE.md)
- [Build, Installation & Troubleshooting Guide](docs/TROUBLESHOOTING.md)
