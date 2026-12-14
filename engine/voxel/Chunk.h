// Forge Engine - chunk data structure and greedy mesher.
#pragma once
#include <atomic>
#include <cstdint>
#include <vector>

#include "../core/Math.h"
#include "Block.h"

namespace forge {

constexpr int CHUNK_W = 16;
constexpr int CHUNK_H = 128;
constexpr int CHUNK_D = 16;
constexpr int SEA_LEVEL = 42;
constexpr int CHUNK_VOLUME = CHUNK_W * CHUNK_H * CHUNK_D;

// Compact 24-byte vertex used by all chunk render passes.
struct ChunkVertex {
    float x, y, z;       // chunk-local position
    float u, v;          // greedy-tiled UV (0..W, 0..H)
    uint8_t tile;        // atlas tile index 0..255
    uint8_t skyLight;    // 0..255
    uint8_t blkLight;    // 0..255
    uint8_t shade;       // 0..255 (directional * ambient occlusion)
};

struct ChunkMeshData {
    std::vector<ChunkVertex> verts[3];  // indexed by RenderPass (Opaque, Cutout, Translucent)
    std::vector<uint32_t> indices[3];

    void clear() {
        for (int i = 0; i < 3; i++) {
            verts[i].clear();
            indices[i].clear();
        }
    }
    bool empty() const {
        return indices[0].empty() && indices[1].empty() && indices[2].empty();
    }
};

// Lightweight read-only padded neighborhood (18 x 128 x 18) copied before meshing
// so greedy meshing + smooth AO can run completely lock-free on worker threads.
struct PaddedChunkSlice {
    static constexpr int PW = CHUNK_W + 2;
    static constexpr int PD = CHUNK_D + 2;
    std::vector<BlockId> blocks;
    std::vector<uint8_t> light;

    PaddedChunkSlice() : blocks(PW * CHUNK_H * PD, block::AIR), light(PW * CHUNK_H * PD, 0xF0) {}

    static inline int idx(int x, int y, int z) {
        return (y * PD + (z + 1)) * PW + (x + 1);
    }
    BlockId getBlock(int x, int y, int z) const {
        if (y < 0) return block::BEDROCK;
        if (y >= CHUNK_H) return block::AIR;
        return blocks[idx(x, y, z)];
    }
    uint8_t getLight(int x, int y, int z) const {
        if (y < 0) return 0;
        if (y >= CHUNK_H) return 0xF0;
        return light[idx(x, y, z)];
    }
};

class Chunk {
public:
    int cx = 0, cz = 0;
    BlockId blocks[CHUNK_VOLUME];
    uint8_t light[CHUNK_VOLUME];   // high nibble: sky (0..15), low nibble: block (0..15)
    uint8_t heightMap[CHUNK_W * CHUNK_D];

    bool modified = false;         // edited by player or world logic -> needs saving
    bool meshDirty = true;         // needs remeshing
    std::atomic<bool> meshing{false};
    int minSolidY = 0;
    int maxSolidY = CHUNK_H - 1;

    // GPU handle slots managed by WorldRenderer (0 = none)
    uint32_t gpuSlot = 0;

    Chunk(int cx_, int cz_);

    static inline int index(int x, int y, int z) {
        return (y * CHUNK_D + z) * CHUNK_W + x;
    }

    BlockId get(int x, int y, int z) const {
        return blocks[index(x, y, z)];
    }
    void set(int x, int y, int z, BlockId b) {
        blocks[index(x, y, z)] = b;
    }
    uint8_t skyLight(int x, int y, int z) const { return (light[index(x, y, z)] >> 4) & 0xF; }
    uint8_t blockLight(int x, int y, int z) const { return light[index(x, y, z)] & 0xF; }
    void setSkyLight(int x, int y, int z, uint8_t v) {
        int i = index(x, y, z);
        light[i] = (uint8_t)((light[i] & 0x0F) | ((v & 0xF) << 4));
    }
    void setBlockLight(int x, int y, int z, uint8_t v) {
        int i = index(x, y, z);
        light[i] = (uint8_t)((light[i] & 0xF0) | (v & 0xF));
    }

    void computeInitialLighting();

    // Greedy-meshes a padded slice into `out`. Thread-safe pure function.
    static void buildGreedyMesh(const PaddedChunkSlice& slice, ChunkMeshData& out, int* outMinY = nullptr, int* outMaxY = nullptr);
};

}  // namespace forge
