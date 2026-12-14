# Forge Engine — Architecture & Technical Design

**FORGE CRAFT** runs on **Forge Engine**, a modular 3D voxel game engine written from scratch in modern C++17 for Android NDK + OpenGL ES 2.0/3.0, with zero third-party game engines or frameworks.

---

## 1. Engine Module Map

| Module | Directory | Responsibility |
|---|---|---|
| **Core & Jobs** | `engine/core/` | Math (`Vec2/3/4`, `Mat4`, `AABB`, Gribb-Hartmann `Frustum`, `Rng`), Perlin/fBm/Ridged `Noise`, priority `JobSystem` worker pool, generic `ObjectPool<T>`, OS `Platform` abstraction, `Game` state machine |
| **Voxel & Meshing** | `engine/voxel/` | 48-block `Blocks` registry, `16x128x16` `Chunk` storage, skylight + block-light BFS flood fill, 6-face **Greedy Mesher** with smooth 4-corner ambient occlusion and `Opaque` / `Cutout` / `Translucent` render passes |
| **World & Biomes** | `engine/world/` | Seeded `TerrainGenerator` (Ocean, Beach, Plains, Forest, Desert, Mountains, 3D spaghetti/cavern caves, Coal/Iron/Gold/Diamond veins, oak/birch trees, cacti, flowers), background streaming `World`, 3D DDA voxel raycaster, 10-minute day/night cycle |
| **Physics** | `engine/physics/` | Swept AABB voxel collision solver, sneak-ledge protection, mob auto-step, fluid buoyancy & head-submersion sensors, cactus contact detection |
| **Player** | `engine/player/` | Survival & Creative controller, walking/sprinting/sneaking/swimming/flying, tool-tier & hardness mining, block placement with actor-AABB rejection, vitals (health, hunger, saturation, oxygen, fall damage, regen), melee combat, respawn |
| **Entities** | `engine/entities/` | `ObjectPool`-backed `EntityManager` (`kMaxEntities = 128`): Pig, Cow, Chicken, Ghoul, Crawler, Blaster (fuse + crater explosion), Skeleton, and magnetic 3D `DroppedItem` pickups |
| **Inventory & Items** | `engine/inventory/` | Unified `ItemId` registry (47 placeable block items + 36 materials, food, 5-tier pickaxes, axes, shovels, swords), 36-slot `Inventory` (9 hotbar + 27 backpack), durability wear, Creative catalog |
| **Crafting & Smelting** | `engine/crafting/` | Shaped & mirrored 2x2 / 3x3 grid matcher, shapeless recipes, 1-tap Quick Forge inventory crafting, and timed `FurnaceState` ore/food smelting |
| **Renderer** | `engine/renderer/` | Native OpenGL ES 2.0 baseline renderer with runtime ES 3.0 detection (`GLCaps`), `ShaderProgram`, custom 32-bit `Texture2D` TGA decoder, `WorldRenderer` VBO/IBO slot pool, sky dome/sun/moon/stars/3D clouds, articulated 3D entity box models + ground drop shadows, 10-stage mining cracks, object-pooled `ParticleSystem`, batched 2D `UIRenderer` & proportional bitmap font |
| **Shaders** | `engine/shaders/` | GLSL ES 1.00 shaders (`chunk.vert/frag`, `entity.vert/frag`, `ui.vert/frag`) supporting greedy-quad atlas tiling (`fract()` with half-texel inset), day/night + torch lighting, animated water ripples, and quadratic distance fog |
| **Audio** | `engine/audio/` | Lock-minimized 24-voice software mixer (linear-interpolated pitch resampling, equal-power stereo panning, 3D distance attenuation, voice stealing), RIFF/WAVE decoder, Android **OpenSL ES** buffer-queue backend |
| **Storage** | `engine/storage/` | RLE-compressed modified chunk serialization, player/inventory/furnace state persistence, 64-bit FNV-1a integrity checksum, atomic `.tmp` + `fsync` + `rename` safe writes, autosave |
| **Touch Input** | `engine/input/` | 10-pointer multitouch tracker: left virtual analog joystick, right camera look + tap/hold world interaction, Jump/Sneak/Run/Fly/Mine/Use buttons, hotbar, interactive drag-and-drop control layout editor |
| **Android Bridge** | `android/` | Kotlin `MainActivity`, `ForgeGLSurfaceView` (GLES 3.0 -> 2.0 context negotiation, multitouch dispatch), `NativeBridge`, and C++ `JniBridge.cpp` |

---

## 2. Multithreading & Non-Blocking World Streaming

To guarantee smooth frame pacing on mobile CPUs without ever freezing the OpenGL ES render thread:

1. **Chunk Generation Jobs**: Missing chunks within `renderDistance + 1` are queued on `JobSystem` worker threads ordered by squared distance from the player.
2. **Lock-Free Background Greedy Meshing**: When a chunk and its 4 cardinal neighbors are present and marked `meshDirty`, the main thread copies a compact `18 x 128 x 18` `PaddedChunkSlice` (blocks + packed light nibbles) and submits `Chunk::buildGreedyMesh` to `JobSystem`.
3. **Budgeted GPU Upload**: Each frame integrates at most a small fixed budget of newly generated chunks and completed `ChunkMeshData` buffers into `WorldRenderer`'s recycled `ChunkGPUSlot` VBO/IBO pool.

---

## 3. Greedy Meshing + Texture Atlas Tiling Without Bleeding

Naive voxel renderers emit 4 vertices per visible block face, causing high vertex counts or requiring one draw call per block. Forge Engine merges coplanar adjacent faces sharing `(BlockTile, RenderPass, CornerLightingAndAO)` into large `W x H` quads:

- Vertex attributes store chunk-local `aPos` (`12B`), greedy quad dimensions `aLocalUV` in `[0.001 .. W-0.001] x [0.001 .. H-0.001]` (`8B`), and packed `(tile, skyLight, blockLight, aoShade)` (`4B`) = **24 bytes/vertex**.
- In `chunk.frag`, `clamp(fract(vLocalUV), 0.5/16.0, 15.5/16.0)` tiles the 16x16 pixel cell seamlessly across merged spans while keeping sampling strictly inside texel centers so neighboring atlas tiles never bleed.
