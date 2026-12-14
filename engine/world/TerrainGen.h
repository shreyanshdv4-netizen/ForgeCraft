// Forge Engine - seeded procedural terrain generator (biomes, caves, ores, flora).
#pragma once
#include <cstdint>
#include "../core/Noise.h"
#include "../voxel/Chunk.h"

namespace forge {

enum class Biome : uint8_t {
    Ocean = 0,
    Beach,
    Plains,
    Forest,
    Desert,
    Mountains
};

class TerrainGenerator {
public:
    explicit TerrainGenerator(uint64_t seed = 1337);
    void reseed(uint64_t seed);
    uint64_t seed() const { return seed_; }

    Biome sampleBiome(int wx, int wz) const;
    int sampleSurfaceHeight(int wx, int wz, Biome* outBiome = nullptr) const;

    // Populates all blocks and initial lighting of `chunk`. Thread-safe (read-only on generator).
    void generateChunk(Chunk& chunk) const;

private:
    void sampleColumnParams(int wx, int wz, float& cont, float& temp, float& humid, float& ridge) const;

    uint64_t seed_ = 1337;
    Noise contNoise_;
    Noise detailNoise_;
    Noise ridgeNoise_;
    Noise tempNoise_;
    Noise humidNoise_;
    Noise caveNoiseA_;
    Noise caveNoiseB_;
};

}  // namespace forge
