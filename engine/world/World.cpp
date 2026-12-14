#include "World.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace forge {

World::World(uint64_t seed, int workerThreads)
    : gen_(seed), jobs_(std::max(1, workerThreads)) {}

World::~World() {
    jobs_.clearPending();
    jobs_.waitIdle();
}

void World::reset(uint64_t seed) {
    jobs_.clearPending();
    jobs_.waitIdle();
    {
        std::lock_guard<std::mutex> lk(completedMutex_);
        completedGen_.clear();
        completedMeshes_.clear();
    }
    chunks_.clear();
    pendingGen_.clear();
    savedBlocks_.clear();
    gen_.reseed(seed);
    timeOfDay_ = 0.18f;
    dayCount_ = 1;
}

Chunk* World::findChunk(int cx, int cz) {
    auto it = chunks_.find({cx, cz});
    return it == chunks_.end() ? nullptr : it->second.get();
}

const Chunk* World::findChunk(int cx, int cz) const {
    auto it = chunks_.find({cx, cz});
    return it == chunks_.end() ? nullptr : it->second.get();
}

BlockId World::getBlock(int wx, int wy, int wz) const {
    if (wy < 0) return block::BEDROCK;
    if (wy >= CHUNK_H) return block::AIR;
    int cx = floorDiv(wx, CHUNK_W), cz = floorDiv(wz, CHUNK_D);
    const Chunk* c = findChunk(cx, cz);
    if (!c) return block::AIR;
    return c->get(floorMod(wx, CHUNK_W), wy, floorMod(wz, CHUNK_D));
}

uint8_t World::getSkyLight(int wx, int wy, int wz) const {
    if (wy < 0) return 0;
    if (wy >= CHUNK_H) return 15;
    const Chunk* c = findChunk(floorDiv(wx, CHUNK_W), floorDiv(wz, CHUNK_D));
    if (!c) return 15;
    return c->skyLight(floorMod(wx, CHUNK_W), wy, floorMod(wz, CHUNK_D));
}

uint8_t World::getBlockLight(int wx, int wy, int wz) const {
    if (wy < 0 || wy >= CHUNK_H) return 0;
    const Chunk* c = findChunk(floorDiv(wx, CHUNK_W), floorDiv(wz, CHUNK_D));
    if (!c) return 0;
    return c->blockLight(floorMod(wx, CHUNK_W), wy, floorMod(wz, CHUNK_D));
}

float World::sampleBrightness(int wx, int wy, int wz) const {
    float sky = (getSkyLight(wx, wy, wz) / 15.f) * daylightFactor();
    float blk = getBlockLight(wx, wy, wz) / 15.f;
    return clampf(std::max(sky, blk), 0.08f, 1.0f);
}

void World::markChunkAndBordersDirty(int wx, int wz) {
    int cx = floorDiv(wx, CHUNK_W), cz = floorDiv(wz, CHUNK_D);
    int lx = floorMod(wx, CHUNK_W), lz = floorMod(wz, CHUNK_D);
    if (Chunk* c = findChunk(cx, cz)) c->meshDirty = true;
    if (lx == 0) { if (Chunk* c = findChunk(cx - 1, cz)) c->meshDirty = true; }
    if (lx == CHUNK_W - 1) { if (Chunk* c = findChunk(cx + 1, cz)) c->meshDirty = true; }
    if (lz == 0) { if (Chunk* c = findChunk(cx, cz - 1)) c->meshDirty = true; }
    if (lz == CHUNK_D - 1) { if (Chunk* c = findChunk(cx, cz + 1)) c->meshDirty = true; }
}

void World::updateLocalLighting(int wx, int wy, int wz) {
    const int R = 14;
    const int x0 = wx - R, x1 = wx + R;
    const int z0 = wz - R, z1 = wz + R;
    const int y0 = std::max(0, wy - R), y1 = std::min(CHUNK_H - 1, wy + R);

    auto setLightAt = [&](int x, int y, int z, uint8_t sky, uint8_t blk) {
        Chunk* c = findChunk(floorDiv(x, CHUNK_W), floorDiv(z, CHUNK_D));
        if (!c) return;
        int lx = floorMod(x, CHUNK_W), lz = floorMod(z, CHUNK_D);
        c->setSkyLight(lx, y, lz, sky);
        c->setBlockLight(lx, y, lz, blk);
    };

    // 1. Recompute vertical sky column in the affected XZ box (near wx,wz) and zero interior block light.
    for (int z = z0; z <= z1; z++) {
        for (int x = x0; x <= x1; x++) {
            Chunk* c = findChunk(floorDiv(x, CHUNK_W), floorDiv(z, CHUNK_D));
            if (!c) continue;
            int lx = floorMod(x, CHUNK_W), lz = floorMod(z, CHUNK_D);
            int curSky = 15;
            for (int y = CHUNK_H - 1; y >= y0; y--) {
                const BlockDef& bd = Blocks::get(c->get(lx, y, lz));
                if (bd.lightFilter >= 15) curSky = 0;
                else if (bd.lightFilter > 0) curSky = std::max(0, curSky - (int)bd.lightFilter);
                if (y <= y1) {
                    bool onBorder = (x == x0 || x == x1 || z == z0 || z == z1 || y == y0 || y == y1);
                    uint8_t prevBlk = c->blockLight(lx, y, lz);
                    uint8_t newBlk = bd.lightEmit;
                    if (onBorder && prevBlk > newBlk) newBlk = prevBlk;
                    uint8_t prevSky = c->skyLight(lx, y, lz);
                    uint8_t newSky = (uint8_t)curSky;
                    if (onBorder && prevSky > newSky) newSky = prevSky;
                    c->setSkyLight(lx, y, lz, newSky);
                    c->setBlockLight(lx, y, lz, newBlk);
                }
            }
        }
    }

    // 2. BFS flood sky & block light across the [x0..x1]x[y0..y1]x[z0..z1] box.
    std::vector<IVec3> qSky, qBlk;
    qSky.reserve(2048);
    qBlk.reserve(1024);
    for (int y = y0; y <= y1; y++) {
        for (int z = z0; z <= z1; z++) {
            for (int x = x0; x <= x1; x++) {
                if (getSkyLight(x, y, z) > 1) qSky.push_back({x, y, z});
                if (getBlockLight(x, y, z) > 1) qBlk.push_back({x, y, z});
            }
        }
    }

    static const int dx[6] = {1, -1, 0, 0, 0, 0};
    static const int dy[6] = {0, 0, 1, -1, 0, 0};
    static const int dz[6] = {0, 0, 0, 0, 1, -1};

    size_t head = 0;
    while (head < qSky.size()) {
        IVec3 p = qSky[head++];
        int lv = getSkyLight(p.x, p.y, p.z);
        if (lv <= 1) continue;
        for (int d = 0; d < 6; d++) {
            int nx = p.x + dx[d], ny = p.y + dy[d], nz = p.z + dz[d];
            if (nx < x0 || nx > x1 || ny < y0 || ny > y1 || nz < z0 || nz > z1) continue;
            Chunk* nc = findChunk(floorDiv(nx, CHUNK_W), floorDiv(nz, CHUNK_D));
            if (!nc) continue;
            int lx = floorMod(nx, CHUNK_W), lz = floorMod(nz, CHUNK_D);
            const BlockDef& nd = Blocks::get(nc->get(lx, ny, lz));
            if (nd.lightFilter >= 15) continue;
            int nlv = lv - std::max(1, (int)nd.lightFilter);
            if (nlv > (int)nc->skyLight(lx, ny, lz)) {
                nc->setSkyLight(lx, ny, lz, (uint8_t)nlv);
                nc->meshDirty = true;
                qSky.push_back({nx, ny, nz});
            }
        }
    }

    head = 0;
    while (head < qBlk.size()) {
        IVec3 p = qBlk[head++];
        int lv = getBlockLight(p.x, p.y, p.z);
        if (lv <= 1) continue;
        for (int d = 0; d < 6; d++) {
            int nx = p.x + dx[d], ny = p.y + dy[d], nz = p.z + dz[d];
            if (nx < x0 || nx > x1 || ny < y0 || ny > y1 || nz < z0 || nz > z1) continue;
            Chunk* nc = findChunk(floorDiv(nx, CHUNK_W), floorDiv(nz, CHUNK_D));
            if (!nc) continue;
            int lx = floorMod(nx, CHUNK_W), lz = floorMod(nz, CHUNK_D);
            const BlockDef& nd = Blocks::get(nc->get(lx, ny, lz));
            if (nd.lightFilter >= 15) continue;
            int nlv = lv - std::max(1, (int)nd.lightFilter);
            if (nlv > (int)nc->blockLight(lx, ny, lz)) {
                nc->setBlockLight(lx, ny, lz, (uint8_t)nlv);
                nc->meshDirty = true;
                qBlk.push_back({nx, ny, nz});
            }
        }
    }
    (void)setLightAt;
}

bool World::setBlock(int wx, int wy, int wz, BlockId id, bool userEdit) {
    if (wy <= 0 || wy >= CHUNK_H) return false;
    int cx = floorDiv(wx, CHUNK_W), cz = floorDiv(wz, CHUNK_D);
    Chunk* c = findChunk(cx, cz);
    if (!c) return false;
    int lx = floorMod(wx, CHUNK_W), lz = floorMod(wz, CHUNK_D);
    BlockId prev = c->get(lx, wy, lz);
    if (prev == id) return false;

    c->set(lx, wy, lz, id);
    if (userEdit) {
        c->modified = true;
        // Pop unsupported blocks stacked directly above (e.g. flowers, torches, tall cactus).
        for (int uy = wy + 1; uy < CHUNK_H; uy++) {
            BlockId above = c->get(lx, uy, lz);
            if (above == block::AIR) break;
            if (Blocks::get(above).needsSupport && !Blocks::isSolid(c->get(lx, uy - 1, lz)) &&
                c->get(lx, uy - 1, lz) != block::CACTUS) {
                c->set(lx, uy, lz, block::AIR);
            } else {
                break;
            }
        }
        // Simple water inflow when digging adjacent to water at/below surface.
        if (id == block::AIR) {
            static const int ndx[5] = {1, -1, 0, 0, 0};
            static const int ndy[5] = {0, 0, 1, 0, 0};
            static const int ndz[5] = {0, 0, 0, 1, -1};
            for (int d = 0; d < 5; d++) {
                if (getBlock(wx + ndx[d], wy + ndy[d], wz + ndz[d]) == block::WATER) {
                    c->set(lx, wy, lz, block::WATER);
                    break;
                }
            }
        }
        updateLocalLighting(wx, wy, wz);
    }
    markChunkAndBordersDirty(wx, wz);
    return true;
}

PaddedChunkSlice World::buildPaddedSlice(int cx, int cz) const {
    PaddedChunkSlice s;
    for (int dz = -1; dz <= 1; dz++) {
        for (int dx = -1; dx <= 1; dx++) {
            const Chunk* c = findChunk(cx + dx, cz + dz);
            if (!c) continue;
            int xStart = (dx == -1) ? (CHUNK_W - 1) : 0;
            int xEnd   = (dx ==  1) ? 1 : CHUNK_W;
            int zStart = (dz == -1) ? (CHUNK_D - 1) : 0;
            int zEnd   = (dz ==  1) ? 1 : CHUNK_D;

            for (int y = 0; y < CHUNK_H; y++) {
                for (int lz = zStart; lz < zEnd; lz++) {
                    int sz = dz * CHUNK_D + lz;
                    for (int lx = xStart; lx < xEnd; lx++) {
                        int sx = dx * CHUNK_W + lx;
                        int dst = PaddedChunkSlice::idx(sx, y, sz);
                        int src = Chunk::index(lx, y, lz);
                        s.blocks[dst] = c->blocks[src];
                        s.light[dst]  = c->light[src];
                    }
                }
            }
        }
    }
    return s;
}

void World::update(const Vec3& centerPos, float dt, int renderDistance, ChunkRenderSink* sink) {
    // Advance day/night cycle (10 minutes per full in-game day).
    timeOfDay_ += dt / 600.0f;
    while (timeOfDay_ >= 1.0f) {
        timeOfDay_ -= 1.0f;
        dayCount_++;
    }

    renderDistance = std::clamp(renderDistance, 2, 12);
    int pcx = floorDiv(ifloor(centerPos.x), CHUNK_W);
    int pcz = floorDiv(ifloor(centerPos.z), CHUNK_D);

    // 1. Unload distant chunks beyond renderDistance + 2 (persisting modified blocks first).
    int unloadR = renderDistance + 2;
    for (auto it = chunks_.begin(); it != chunks_.end();) {
        Chunk& ch = *it->second;
        int dcx = std::abs(ch.cx - pcx), dcz = std::abs(ch.cz - pcz);
        if (std::max(dcx, dcz) > unloadR && !ch.meshing.load()) {
            if (ch.modified) {
                savedBlocks_[{ch.cx, ch.cz}].assign(ch.blocks, ch.blocks + CHUNK_VOLUME);
            }
            if (sink) sink->onChunkUnloaded(ch);
            it = chunks_.erase(it);
        } else {
            ++it;
        }
    }

    // 2. Integrate newly generated chunks from worker threads.
    {
        std::vector<std::unique_ptr<Chunk>> readyGen;
        {
            std::lock_guard<std::mutex> lk(completedMutex_);
            int take = std::min((int)completedGen_.size(), 8);
            for (int i = 0; i < take; i++) {
                readyGen.push_back(std::move(completedGen_.back()));
                completedGen_.pop_back();
            }
        }
        for (auto& ch : readyGen) {
            ChunkCoord cc{ch->cx, ch->cz};
            pendingGen_.erase(cc);
            auto savedIt = savedBlocks_.find(cc);
            if (savedIt != savedBlocks_.end() && savedIt->second.size() == CHUNK_VOLUME) {
                std::memcpy(ch->blocks, savedIt->second.data(), CHUNK_VOLUME * sizeof(BlockId));
                ch->modified = true;
                ch->computeInitialLighting();
            }
            ch->meshDirty = true;
            chunks_[cc] = std::move(ch);
            // Neighbor chunks now have border data -> refresh their border AO/culling!
            if (Chunk* n = findChunk(cc.cx - 1, cc.cz)) n->meshDirty = true;
            if (Chunk* n = findChunk(cc.cx + 1, cc.cz)) n->meshDirty = true;
            if (Chunk* n = findChunk(cc.cx, cc.cz - 1)) n->meshDirty = true;
            if (Chunk* n = findChunk(cc.cx, cc.cz + 1)) n->meshDirty = true;
        }
    }

    // 3. Upload completed meshes (budgeted per frame so frame pacing stays smooth).
    {
        std::vector<CompletedMeshJob> readyMesh;
        {
            std::lock_guard<std::mutex> lk(completedMutex_);
            int take = std::min((int)completedMeshes_.size(), 6);
            for (int i = 0; i < take; i++) {
                readyMesh.push_back(std::move(completedMeshes_.back()));
                completedMeshes_.pop_back();
            }
        }
        for (auto& mj : readyMesh) {
            Chunk* ch = findChunk(mj.coord.cx, mj.coord.cz);
            if (!ch) continue;
            ch->minSolidY = mj.minY;
            ch->maxSolidY = mj.maxY;
            ch->meshing.store(false);
            if (sink) sink->onChunkMeshReady(*ch, mj.mesh);
        }
    }

    // 4. Schedule missing chunk generation jobs within renderDistance + 1 (1-chunk border for meshing).
    int genR = renderDistance + 1;
    for (int dz = -genR; dz <= genR; dz++) {
        for (int dx = -genR; dx <= genR; dx++) {
            if (dx * dx + dz * dz > genR * genR + 2) continue;
            ChunkCoord cc{pcx + dx, pcz + dz};
            if (chunks_.find(cc) != chunks_.end() || pendingGen_.find(cc) != pendingGen_.end()) continue;
            if ((int)pendingGen_.size() >= 24) break;
            pendingGen_.insert(cc);
            float prio = (float)(dx * dx + dz * dz);
            jobs_.submit([this, cc]() {
                auto ch = std::make_unique<Chunk>(cc.cx, cc.cz);
                gen_.generateChunk(*ch);
                std::lock_guard<std::mutex> lk(completedMutex_);
                completedGen_.push_back(std::move(ch));
            }, prio);
        }
    }

    // 5. Schedule background greedy meshing for dirty chunks inside renderDistance.
    struct DirtyCandidate { Chunk* ch; float dist2; };
    std::vector<DirtyCandidate> dirty;
    dirty.reserve(32);
    for (auto& kv : chunks_) {
        Chunk* ch = kv.second.get();
        if (!ch->meshDirty || ch->meshing.load()) continue;
        int dx = ch->cx - pcx, dz = ch->cz - pcz;
        if (dx * dx + dz * dz > renderDistance * renderDistance + 1) continue;
        // Wait until 4 cardinal neighbors exist so chunk borders have zero internal wall seams.
        if (!findChunk(ch->cx - 1, ch->cz) || !findChunk(ch->cx + 1, ch->cz) ||
            !findChunk(ch->cx, ch->cz - 1) || !findChunk(ch->cx, ch->cz + 1)) {
            continue;
        }
        dirty.push_back({ch, (float)(dx * dx + dz * dz)});
    }
    std::sort(dirty.begin(), dirty.end(), [](const DirtyCandidate& a, const DirtyCandidate& b) {
        return a.dist2 < b.dist2;
    });

    int scheduled = 0;
    for (const auto& dc : dirty) {
        if (scheduled >= 6) break;
        Chunk* ch = dc.ch;
        ch->meshDirty = false;
        ch->meshing.store(true);
        ChunkCoord cc{ch->cx, ch->cz};
        auto slice = std::make_shared<PaddedChunkSlice>(buildPaddedSlice(cc.cx, cc.cz));
        jobs_.submit([this, cc, slice]() {
            CompletedMeshJob mj;
            mj.coord = cc;
            Chunk::buildGreedyMesh(*slice, mj.mesh, &mj.minY, &mj.maxY);
            std::lock_guard<std::mutex> lk(completedMutex_);
            completedMeshes_.push_back(std::move(mj));
        }, dc.dist2);
        scheduled++;
    }
}

void World::ensureReadyAround(const Vec3& centerPos, int radius, ChunkRenderSink* sink) {
    for (int iter = 0; iter < 32; iter++) {
        update(centerPos, 0.f, radius, sink);
        jobs_.waitIdle();
        update(centerPos, 0.f, radius, sink);
        int pcx = floorDiv(ifloor(centerPos.x), CHUNK_W);
        int pcz = floorDiv(ifloor(centerPos.z), CHUNK_D);
        bool allReady = true;
        for (int dz = -radius; dz <= radius && allReady; dz++) {
            for (int dx = -radius; dx <= radius && allReady; dx++) {
                if (dx * dx + dz * dz > radius * radius) continue;
                Chunk* c = findChunk(pcx + dx, pcz + dz);
                if (!c || c->meshDirty || c->meshing.load()) allReady = false;
            }
        }
        if (allReady) break;
    }
}

int World::surfaceHeight(int wx, int wz) const {
    const Chunk* c = findChunk(floorDiv(wx, CHUNK_W), floorDiv(wz, CHUNK_D));
    if (c) {
        int lx = floorMod(wx, CHUNK_W), lz = floorMod(wz, CHUNK_D);
        for (int y = CHUNK_H - 1; y >= 1; y--) {
            BlockId b = c->get(lx, y, lz);
            if (b != block::AIR && !Blocks::get(b).replaceable) return y;
        }
    }
    return gen_.sampleSurfaceHeight(wx, wz);
}

Vec3 World::findSafeSpawn() const {
    // Spiral search outward from (0,0) for dry land above sea level.
    for (int r = 0; r <= 96; r += 4) {
        for (int a = 0; a < 16; a++) {
            float ang = a * (2.f * PI / 16.f);
            int wx = (int)std::round(std::cos(ang) * r);
            int wz = (int)std::round(std::sin(ang) * r);
            Biome bio;
            int sy = gen_.sampleSurfaceHeight(wx, wz, &bio);
            if (bio != Biome::Ocean && sy >= SEA_LEVEL + 1 && sy < 76) {
                return Vec3(wx + 0.5f, (float)sy + 2.5f, wz + 0.5f);
            }
        }
    }
    int sy = std::max(SEA_LEVEL + 1, gen_.sampleSurfaceHeight(0, 0));
    return Vec3(0.5f, (float)sy + 2.5f, 0.5f);
}

RaycastHit World::raycast(const Vec3& origin, const Vec3& dir, float maxDist) const {
    RaycastHit res;
    Vec3 d = dir.normalized();
    if (d.lengthSq() < 1e-6f) return res;

    int x = ifloor(origin.x);
    int y = ifloor(origin.y);
    int z = ifloor(origin.z);

    int stepX = (d.x >= 0) ? 1 : -1;
    int stepY = (d.y >= 0) ? 1 : -1;
    int stepZ = (d.z >= 0) ? 1 : -1;

    float tDeltaX = (std::fabs(d.x) > 1e-6f) ? std::fabs(1.f / d.x) : 1e30f;
    float tDeltaY = (std::fabs(d.y) > 1e-6f) ? std::fabs(1.f / d.y) : 1e30f;
    float tDeltaZ = (std::fabs(d.z) > 1e-6f) ? std::fabs(1.f / d.z) : 1e30f;

    float nextX = (stepX > 0) ? (x + 1.f - origin.x) : (origin.x - x);
    float nextY = (stepY > 0) ? (y + 1.f - origin.y) : (origin.y - y);
    float nextZ = (stepZ > 0) ? (z + 1.f - origin.z) : (origin.z - z);

    float tMaxX = (std::fabs(d.x) > 1e-6f) ? nextX * tDeltaX : 1e30f;
    float tMaxY = (std::fabs(d.y) > 1e-6f) ? nextY * tDeltaY : 1e30f;
    float tMaxZ = (std::fabs(d.z) > 1e-6f) ? nextZ * tDeltaZ : 1e30f;

    IVec3 prev{x, y, z};
    IVec3 norm{0, 0, 0};
    float dist = 0.f;

    for (int i = 0; i < 128 && dist <= maxDist; i++) {
        BlockId b = getBlock(x, y, z);
        if (b != block::AIR && b != block::WATER) {
            res.hit = true;
            res.blockPos = {x, y, z};
            res.prevPos = prev;
            res.normal = norm;
            res.block = b;
            res.distance = dist;
            return res;
        }
        prev = {x, y, z};
        if (tMaxX < tMaxY) {
            if (tMaxX < tMaxZ) {
                dist = tMaxX; tMaxX += tDeltaX; x += stepX; norm = {-stepX, 0, 0};
            } else {
                dist = tMaxZ; tMaxZ += tDeltaZ; z += stepZ; norm = {0, 0, -stepZ};
            }
        } else {
            if (tMaxY < tMaxZ) {
                dist = tMaxY; tMaxY += tDeltaY; y += stepY; norm = {0, -stepY, 0};
            } else {
                dist = tMaxZ; tMaxZ += tDeltaZ; z += stepZ; norm = {0, 0, -stepZ};
            }
        }
    }
    return res;
}

float World::daylightFactor() const {
    // timeOfDay_: 0.0=sunrise, 0.25=noon, 0.5=sunset, 0.75=midnight
    float s = std::sin(timeOfDay_ * 2.f * PI);
    float f = clampf(s * 1.35f + 0.5f, 0.f, 1.f);
    return 0.16f + 0.84f * smoothstepf(f);
}

Vec3 World::sunDirection() const {
    float ang = timeOfDay_ * 2.f * PI;
    return Vec3(std::cos(ang), std::sin(ang), 0.24f).normalized();
}

Vec3 World::skyTopColor() const {
    float d = (daylightFactor() - 0.16f) / 0.84f;
    Vec3 night(0.03f, 0.04f, 0.10f);
    Vec3 day(0.33f, 0.61f, 0.96f);
    return lerp(night, day, d);
}

Vec3 World::skyHorizonColor() const {
    float s = std::sin(timeOfDay_ * 2.f * PI);
    float d = (daylightFactor() - 0.16f) / 0.84f;
    float twilight = std::exp(-s * s * 18.f);  // orange glow around sunrise & sunset
    Vec3 base = lerp(Vec3(0.06f, 0.08f, 0.16f), Vec3(0.68f, 0.83f, 0.99f), d);
    Vec3 dusk(0.96f, 0.52f, 0.26f);
    return lerp(base, dusk, twilight * 0.65f);
}

void World::injectSavedChunkBlocks(int cx, int cz, const std::vector<BlockId>& rawBlocks) {
    if (rawBlocks.size() != CHUNK_VOLUME) return;
    savedBlocks_[{cx, cz}] = rawBlocks;
    if (Chunk* ch = findChunk(cx, cz)) {
        std::memcpy(ch->blocks, rawBlocks.data(), CHUNK_VOLUME * sizeof(BlockId));
        ch->modified = true;
        ch->computeInitialLighting();
        ch->meshDirty = true;
    }
}

void World::flushActiveModifiedToSaved() {
    for (const auto& kv : chunks_) {
        const Chunk& ch = *kv.second;
        if (ch.modified) {
            savedBlocks_[{ch.cx, ch.cz}].assign(ch.blocks, ch.blocks + CHUNK_VOLUME);
        }
    }
}

}  // namespace forge
