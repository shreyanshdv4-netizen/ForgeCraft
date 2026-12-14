#include "TerrainGen.h"

#include <algorithm>
#include <cmath>

#include "../core/Math.h"

namespace forge {

TerrainGenerator::TerrainGenerator(uint64_t seed) { reseed(seed); }

void TerrainGenerator::reseed(uint64_t seed) {
    seed_ = seed;
    contNoise_.reseed(seed ^ 0xA1B2C3D4E5F60718ull);
    detailNoise_.reseed(seed ^ 0x1122334455667788ull);
    ridgeNoise_.reseed(seed ^ 0x99AABBCCDDEEFF00ull);
    tempNoise_.reseed(seed ^ 0x3141592653589793ull);
    humidNoise_.reseed(seed ^ 0x2718281828459045ull);
    caveNoiseA_.reseed(seed ^ 0xCAFEBABEDEADBEEFull);
    caveNoiseB_.reseed(seed ^ 0x0F1E2D3C4B5A6978ull);
}

void TerrainGenerator::sampleColumnParams(int wx, int wz, float& cont, float& temp, float& humid, float& ridge) const {
    cont  = contNoise_.fbm2(wx * 0.0042f, wz * 0.0042f, 4);
    temp  = tempNoise_.fbm2(wx * 0.0031f + 37.f, wz * 0.0031f - 91.f, 3);
    humid = humidNoise_.fbm2(wx * 0.0034f - 113.f, wz * 0.0034f + 53.f, 3);
    ridge = ridgeNoise_.ridged2(wx * 0.0065f, wz * 0.0065f, 4);
}

Biome TerrainGenerator::sampleBiome(int wx, int wz) const {
    Biome b;
    sampleSurfaceHeight(wx, wz, &b);
    return b;
}

int TerrainGenerator::sampleSurfaceHeight(int wx, int wz, Biome* outBiome) const {
    float cont, temp, humid, ridge;
    sampleColumnParams(wx, wz, cont, temp, humid, ridge);
    float detail = detailNoise_.fbm2(wx * 0.018f, wz * 0.018f, 3);

    // Base elevation around sea level (42).
    float h = (float)SEA_LEVEL + 6.0f + cont * 22.0f + detail * 6.5f;

    // Mountain uplift where continentality and ridged noise are both elevated.
    float mMask = clampf((cont + 0.12f) * 1.6f, 0.f, 1.f);
    float mPeak = std::pow(clampf(ridge, 0.f, 1.f), 1.65f) * 44.0f * mMask;
    h += mPeak;

    int hi = (int)std::round(clampf(h, 8.f, (float)(CHUNK_H - 12)));

    Biome bio = Biome::Plains;
    if (hi < SEA_LEVEL - 1) {
        bio = Biome::Ocean;
    } else if (hi <= SEA_LEVEL + 2 && temp > -0.25f) {
        bio = Biome::Beach;
    } else if (mPeak > 16.5f || hi >= 72) {
        bio = Biome::Mountains;
    } else if (temp > 0.22f && humid < -0.05f) {
        bio = Biome::Desert;
    } else if (humid > 0.05f) {
        bio = Biome::Forest;
    } else {
        bio = Biome::Plains;
    }

    if (outBiome) *outBiome = bio;
    return hi;
}

void TerrainGenerator::generateChunk(Chunk& chunk) const {
    const int baseX = chunk.cx * CHUNK_W;
    const int baseZ = chunk.cz * CHUNK_D;

    Biome colBiome[CHUNK_W][CHUNK_D];
    int colHeight[CHUNK_W][CHUNK_D];

    // 1. Base strata + water + caves.
    for (int z = 0; z < CHUNK_D; z++) {
        for (int x = 0; x < CHUNK_W; x++) {
            int wx = baseX + x;
            int wz = baseZ + z;
            Biome bio;
            int surfY = sampleSurfaceHeight(wx, wz, &bio);
            colBiome[x][z] = bio;
            colHeight[x][z] = surfY;

            uint64_t colHash = hash64(wx, 0, wz, seed_);
            int bedrockTop = (int)(colHash & 1);

            for (int y = 0; y < CHUNK_H; y++) {
                if (y == 0 || y <= bedrockTop) {
                    chunk.set(x, y, z, block::BEDROCK);
                    continue;
                }
                if (y > surfY) {
                    if (y <= SEA_LEVEL) {
                        chunk.set(x, y, z, block::WATER);
                    } else {
                        chunk.set(x, y, z, block::AIR);
                    }
                    continue;
                }

                // Cave carving (spaghetti intersection of two 3D fields + deeper caverns).
                bool carved = false;
                if (y > 4 && (y < surfY - 3 || (bio == Biome::Mountains && y > SEA_LEVEL + 4))) {
                    float ca = caveNoiseA_.noise3(wx * 0.045f, y * 0.055f, wz * 0.045f);
                    float cb = caveNoiseB_.noise3(wx * 0.045f + 19.f, y * 0.055f - 7.f, wz * 0.045f + 31.f);
                    if (ca * ca + cb * cb < 0.022f) {
                        // Avoid flooding ocean floor directly into caves right under ocean water.
                        if (!(surfY <= SEA_LEVEL + 1 && y >= surfY - 5)) carved = true;
                    } else if (y < 34) {
                        float cavern = caveNoiseA_.fbm3(wx * 0.03f, y * 0.04f, wz * 0.03f, 2);
                        if (cavern > 0.56f) carved = true;
                    }
                }
                if (carved) {
                    chunk.set(x, y, z, block::AIR);
                    continue;
                }

                BlockId blk = block::STONE;
                int depth = surfY - y;
                switch (bio) {
                    case Biome::Ocean:
                        if (depth <= 2) {
                            blk = ((colHash >> 4) % 5 == 0) ? block::CLAY
                                : (((colHash >> 8) % 3 == 0) ? block::GRAVEL : block::SAND);
                        }
                        break;
                    case Biome::Beach:
                        if (depth <= 2) blk = block::SAND;
                        else if (depth <= 5) blk = block::SANDSTONE;
                        break;
                    case Biome::Desert:
                        if (depth <= 3) blk = block::SAND;
                        else if (depth <= 7) blk = block::SANDSTONE;
                        break;
                    case Biome::Mountains:
                        if (surfY >= 80) {
                            if (depth == 0) blk = block::SNOW;
                            else if (depth <= 2) blk = block::STONE;
                        } else if (surfY >= 72) {
                            if (depth == 0) blk = block::SNOWY_GRASS;
                            else if (depth <= 2) blk = block::DIRT;
                        } else {
                            if (depth == 0) blk = ((colHash & 3) == 0) ? block::STONE : block::GRASS;
                            else if (depth <= 2) blk = block::DIRT;
                        }
                        break;
                    case Biome::Forest:
                    case Biome::Plains:
                    default:
                        if (depth == 0) blk = (surfY < SEA_LEVEL) ? block::DIRT : block::GRASS;
                        else if (depth <= 3) blk = block::DIRT;
                        break;
                }
                chunk.set(x, y, z, blk);
            }
        }
    }

    // 2. Underground ore veins (deterministic per-chunk RNG).
    auto placeOrePass = [&](BlockId ore, int attempts, int minY, int maxY, int veinLen, uint64_t salt) {
        Rng rng(hash64(chunk.cx, chunk.cz, (int64_t)salt, seed_));
        for (int a = 0; a < attempts; a++) {
            float vx = rng.range(1.f, (float)(CHUNK_W - 2));
            float vy = rng.range((float)minY, (float)maxY);
            float vz = rng.range(1.f, (float)(CHUNK_D - 2));
            float yaw = rng.range(0.f, 2.f * PI);
            float dx = std::cos(yaw) * 0.7f, dz = std::sin(yaw) * 0.7f;
            float dy = rng.range(-0.35f, 0.35f);
            for (int step = 0; step < veinLen; step++) {
                int ix = (int)vx, iy = (int)vy, iz = (int)vz;
                for (int ox = -1; ox <= 0; ox++)
                    for (int oy = -1; oy <= 0; oy++)
                        for (int oz = -1; oz <= 0; oz++) {
                            int px = ix + ox, py = iy + oy, pz = iz + oz;
                            if (px >= 0 && px < CHUNK_W && py >= 2 && py < CHUNK_H - 2 && pz >= 0 && pz < CHUNK_D) {
                                if (chunk.get(px, py, pz) == block::STONE && rng.nextFloat() < 0.65f) {
                                    chunk.set(px, py, pz, ore);
                                }
                            }
                        }
                vx += dx; vy += dy; vz += dz;
            }
        }
    };

    placeOrePass(block::COAL_ORE,    20,  6, 92, 6, 101);
    placeOrePass(block::IRON_ORE,    15,  6, 64, 5, 202);
    placeOrePass(block::GOLD_ORE,     6,  5, 32, 4, 303);
    placeOrePass(block::DIAMOND_ORE,  3,  4, 16, 3, 404);
    placeOrePass(block::GRAVEL,       8,  8, 60, 7, 505);

    // 3. Flora & trees (sample a padded grid of tree anchors around the chunk so
    //    canopies crossing chunk borders are seamlessly deterministic!).
    auto tryStampTree = [&](int twx, int twz) {
        uint64_t h = hash64(twx, 777, twz, seed_);
        // Enforce spacing: candidate cell is 4x4, pick 1 anchor inside each cell.
        int cellX = floorDiv(twx, 4), cellZ = floorDiv(twz, 4);
        uint64_t ch = hash64(cellX, 991, cellZ, seed_);
        int anchorX = cellX * 4 + (int)(ch & 3);
        int anchorZ = cellZ * 4 + (int)((ch >> 2) & 3);
        if (twx != anchorX || twz != anchorZ) return;

        Biome bio;
        int sy = sampleSurfaceHeight(twx, twz, &bio);
        if (sy <= SEA_LEVEL + 1 || sy >= 74) return;

        int chancePermil = 0;
        if (bio == Biome::Forest) chancePermil = 230;
        else if (bio == Biome::Plains) chancePermil = 22;
        else if (bio == Biome::Mountains && sy < 68) chancePermil = 35;
        if ((int)((h >> 8) % 1000) >= chancePermil) return;

        bool birch = (bio == Biome::Forest) && (((h >> 20) & 3) == 0);
        BlockId logBlk  = birch ? block::BIRCH_LOG : block::LOG;
        BlockId leafBlk = birch ? block::BIRCH_LEAVES : block::LEAVES;
        int trunkH = 4 + (int)((h >> 24) % 3);

        // Stamp leaves in [sy + trunkH - 2 .. sy + trunkH + 1]
        for (int ly = sy + trunkH - 2; ly <= sy + trunkH + 1; ly++) {
            int rel = ly - (sy + trunkH);
            int rad = (rel >= 1) ? 1 : 2;
            for (int lz = twz - rad; lz <= twz + rad; lz++) {
                for (int lx = twx - rad; lx <= twx + rad; lx++) {
                    int cxLocal = lx - baseX, czLocal = lz - baseZ;
                    if (cxLocal < 0 || cxLocal >= CHUNK_W || czLocal < 0 || czLocal >= CHUNK_D) continue;
                    if (ly < 1 || ly >= CHUNK_H) continue;
                    int adx = std::abs(lx - twx), adz = std::abs(lz - twz);
                    if (adx == rad && adz == rad && (rel >= 0 || ((lx + lz + ly) & 1))) continue;
                    if (chunk.get(cxLocal, ly, czLocal) == block::AIR) {
                        chunk.set(cxLocal, ly, czLocal, leafBlk);
                    }
                }
            }
        }
        // Stamp trunk if inside this chunk.
        int txLocal = twx - baseX, tzLocal = twz - baseZ;
        if (txLocal >= 0 && txLocal < CHUNK_W && tzLocal >= 0 && tzLocal < CHUNK_D) {
            BlockId ground = chunk.get(txLocal, sy, tzLocal);
            if (ground == block::GRASS || ground == block::DIRT) {
                chunk.set(txLocal, sy, tzLocal, block::DIRT);
                for (int ty = 1; ty <= trunkH && sy + ty < CHUNK_H; ty++) {
                    chunk.set(txLocal, sy + ty, tzLocal, logBlk);
                }
            }
        }
    };

    for (int wz = baseZ - 3; wz < baseZ + CHUNK_D + 3; wz++) {
        for (int wx = baseX - 3; wx < baseX + CHUNK_W + 3; wx++) {
            tryStampTree(wx, wz);
        }
    }

    // 4. Surface plants: tall grass, flowers, desert cacti & dead shrubs.
    for (int z = 0; z < CHUNK_D; z++) {
        for (int x = 0; x < CHUNK_W; x++) {
            int wx = baseX + x, wz = baseZ + z;
            int sy = colHeight[x][z];
            if (sy <= SEA_LEVEL || sy + 1 >= CHUNK_H) continue;
            if (chunk.get(x, sy + 1, z) != block::AIR) continue;

            BlockId ground = chunk.get(x, sy, z);
            Biome bio = colBiome[x][z];
            uint64_t h = hash64(wx, 333, wz, seed_);
            int r = (int)(h % 1000);

            if (bio == Biome::Desert && ground == block::SAND) {
                if (r < 14 && x > 0 && x < CHUNK_W - 1 && z > 0 && z < CHUNK_D - 1) {
                    // Ensure no horizontal neighbor blocks cactus.
                    if (chunk.get(x - 1, sy + 1, z) == block::AIR && chunk.get(x + 1, sy + 1, z) == block::AIR &&
                        chunk.get(x, sy + 1, z - 1) == block::AIR && chunk.get(x, sy + 1, z + 1) == block::AIR) {
                        int ch = 2 + (int)((h >> 12) % 2);
                        for (int cy = 1; cy <= ch && sy + cy < CHUNK_H; cy++)
                            chunk.set(x, sy + cy, z, block::CACTUS);
                    }
                } else if (r >= 14 && r < 28) {
                    chunk.set(x, sy + 1, z, block::DEAD_BUSH);
                }
            } else if (ground == block::GRASS) {
                if (r < 120) {
                    chunk.set(x, sy + 1, z, block::TALL_GRASS);
                } else if (r < 134) {
                    chunk.set(x, sy + 1, z, block::FLOWER_RED);
                } else if (r < 148) {
                    chunk.set(x, sy + 1, z, block::FLOWER_YELLOW);
                }
            }
        }
    }

    chunk.computeInitialLighting();
}

}  // namespace forge
