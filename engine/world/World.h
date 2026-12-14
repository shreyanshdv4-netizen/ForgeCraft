// Forge Engine - voxel world manager (chunk streaming, background generation & meshing,
// lighting updates, raycasting, day/night cycle, and modified-chunk delta persistence).
#pragma once
#include <cstdint>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "../core/Jobs.h"
#include "../core/Math.h"
#include "../voxel/Chunk.h"
#include "TerrainGen.h"

namespace forge {

struct ChunkCoord {
    int cx = 0, cz = 0;
    bool operator==(const ChunkCoord& o) const { return cx == o.cx && cz == o.cz; }
};

struct ChunkCoordHash {
    size_t operator()(const ChunkCoord& c) const {
        uint64_t a = (uint32_t)c.cx;
        uint64_t b = (uint32_t)c.cz;
        uint64_t k = (a << 32) | b;
        k ^= k >> 33; k *= 0xff51afd7ed558ccdULL; k ^= k >> 33;
        return (size_t)k;
    }
};

struct RaycastHit {
    bool hit = false;
    IVec3 blockPos{0, 0, 0};
    IVec3 prevPos{0, 0, 0};  // adjacent air/replaceable cell for block placement
    IVec3 normal{0, 0, 0};
    BlockId block = block::AIR;
    float distance = 0.f;
};

struct CompletedMeshJob {
    ChunkCoord coord;
    ChunkMeshData mesh;
    int minY = 0, maxY = CHUNK_H - 1;
};

// Listener notified when a chunk's GPU mesh needs uploading or releasing.
class ChunkRenderSink {
public:
    virtual ~ChunkRenderSink() = default;
    virtual void onChunkMeshReady(Chunk& chunk, const ChunkMeshData& mesh) = 0;
    virtual void onChunkUnloaded(Chunk& chunk) = 0;
};

class World {
public:
    explicit World(uint64_t seed = 1337, int workerThreads = 2);
    ~World();

    void reset(uint64_t seed);
    uint64_t seed() const { return gen_.seed(); }
    const TerrainGenerator& generator() const { return gen_; }

    // Streams chunks around (centerPos.x, centerPos.z), integrates completed background
    // chunks & meshes with a per-frame budget so the render thread never stalls.
    void update(const Vec3& centerPos, float dt, int renderDistance, ChunkRenderSink* sink = nullptr);

    // Synchronously ensures chunks within `radius` around `centerPos` are generated & meshed
    // (used for spawn setup and deterministic headless tests).
    void ensureReadyAround(const Vec3& centerPos, int radius, ChunkRenderSink* sink = nullptr);

    BlockId getBlock(int wx, int wy, int wz) const;
    // Sets block; when `userEdit` is true, records chunk modification, updates lighting,
    // checks support of blocks above, and marks affected chunks dirty.
    bool setBlock(int wx, int wy, int wz, BlockId id, bool userEdit = true);

    uint8_t getSkyLight(int wx, int wy, int wz) const;
    uint8_t getBlockLight(int wx, int wy, int wz) const;
    float sampleBrightness(int wx, int wy, int wz) const;

    int surfaceHeight(int wx, int wz) const;
    Vec3 findSafeSpawn() const;

    RaycastHit raycast(const Vec3& origin, const Vec3& dir, float maxDist) const;

    // Day/night cycle (1 full day = 600s = 10 minutes; 0.0=sunrise, 0.25=noon, 0.5=sunset, 0.75=midnight).
    float timeOfDay() const { return timeOfDay_; }
    void setTimeOfDay(float t) { timeOfDay_ = t - std::floor(t); }
    int dayCount() const { return dayCount_; }
    void setDayCount(int d) { dayCount_ = d; }
    float daylightFactor() const;   // 0.16 (midnight) .. 1.0 (noon)
    bool isNight() const { return daylightFactor() < 0.45f; }
    Vec3 sunDirection() const;
    Vec3 skyTopColor() const;
    Vec3 skyHorizonColor() const;

    const std::unordered_map<ChunkCoord, std::unique_ptr<Chunk>, ChunkCoordHash>& chunks() const { return chunks_; }
    Chunk* findChunk(int cx, int cz);
    const Chunk* findChunk(int cx, int cz) const;

    // Saved chunk persistence accessors (keeps unloaded modified chunks in savedBlocks_ too).
    const std::unordered_map<ChunkCoord, std::vector<BlockId>, ChunkCoordHash>& savedModifiedChunks() const {
        return savedBlocks_;
    }
    void injectSavedChunkBlocks(int cx, int cz, const std::vector<BlockId>& rawBlocks);
    void flushActiveModifiedToSaved();

private:
    void markChunkAndBordersDirty(int wx, int wz);
    void updateLocalLighting(int wx, int wy, int wz);
    PaddedChunkSlice buildPaddedSlice(int cx, int cz) const;

    TerrainGenerator gen_;
    JobSystem jobs_;

    std::unordered_map<ChunkCoord, std::unique_ptr<Chunk>, ChunkCoordHash> chunks_;
    std::unordered_set<ChunkCoord, ChunkCoordHash> pendingGen_;
    std::unordered_map<ChunkCoord, std::vector<BlockId>, ChunkCoordHash> savedBlocks_;

    std::mutex completedMutex_;
    std::vector<std::unique_ptr<Chunk>> completedGen_;
    std::vector<CompletedMeshJob> completedMeshes_;

    float timeOfDay_ = 0.18f;  // bright morning
    int dayCount_ = 1;
};

}  // namespace forge
