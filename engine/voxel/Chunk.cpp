#include "Chunk.h"

#include <algorithm>
#include <cstring>
#include <queue>

namespace forge {

Chunk::Chunk(int cx_, int cz_) : cx(cx_), cz(cz_) {
    std::memset(blocks, 0, sizeof(blocks));
    std::memset(light, 0, sizeof(light));
    std::memset(heightMap, 0, sizeof(heightMap));
}

void Chunk::computeInitialLighting() {
    std::memset(light, 0, sizeof(light));
    struct Node { int8_t x; uint8_t y; int8_t z; };
    std::vector<Node> skyQ;
    std::vector<Node> blkQ;
    skyQ.reserve(4096);
    blkQ.reserve(512);

    // 1. Vertical sky raycast + collect emitters.
    for (int z = 0; z < CHUNK_D; z++) {
        for (int x = 0; x < CHUNK_W; x++) {
            int curSky = 15;
            int highest = 0;
            for (int y = CHUNK_H - 1; y >= 0; y--) {
                BlockId b = get(x, y, z);
                const BlockDef& bd = Blocks::get(b);
                if (b != block::AIR && highest == 0) highest = y;
                if (bd.lightFilter >= 15) {
                    curSky = 0;
                } else if (bd.lightFilter > 0) {
                    curSky = std::max(0, curSky - (int)bd.lightFilter);
                }
                setSkyLight(x, y, z, (uint8_t)curSky);
                if (curSky > 0) skyQ.push_back({(int8_t)x, (uint8_t)y, (int8_t)z});
                if (bd.lightEmit > 0) {
                    setBlockLight(x, y, z, bd.lightEmit);
                    blkQ.push_back({(int8_t)x, (uint8_t)y, (int8_t)z});
                }
            }
            heightMap[z * CHUNK_W + x] = (uint8_t)highest;
        }
    }

    static const int dx[6] = {1, -1, 0, 0, 0, 0};
    static const int dy[6] = {0, 0, 1, -1, 0, 0};
    static const int dz[6] = {0, 0, 0, 0, 1, -1};

    // 2. Intra-chunk sky light flood fill (lights cave mouths & overhangs).
    size_t head = 0;
    while (head < skyQ.size()) {
        Node n = skyQ[head++];
        uint8_t lv = skyLight(n.x, n.y, n.z);
        if (lv <= 1) continue;
        for (int d = 0; d < 6; d++) {
            int nx = n.x + dx[d], ny = n.y + dy[d], nz = n.z + dz[d];
            if (nx < 0 || nx >= CHUNK_W || ny < 0 || ny >= CHUNK_H || nz < 0 || nz >= CHUNK_D) continue;
            const BlockDef& nd = Blocks::get(get(nx, ny, nz));
            if (nd.lightFilter >= 15) continue;
            int step = std::max(1, (int)nd.lightFilter);
            int nlv = (int)lv - step;
            if (nlv > (int)skyLight(nx, ny, nz)) {
                setSkyLight(nx, ny, nz, (uint8_t)nlv);
                skyQ.push_back({(int8_t)nx, (uint8_t)ny, (int8_t)nz});
            }
        }
    }

    // 3. Intra-chunk block light flood fill (torches, lamps).
    head = 0;
    while (head < blkQ.size()) {
        Node n = blkQ[head++];
        uint8_t lv = blockLight(n.x, n.y, n.z);
        if (lv <= 1) continue;
        for (int d = 0; d < 6; d++) {
            int nx = n.x + dx[d], ny = n.y + dy[d], nz = n.z + dz[d];
            if (nx < 0 || nx >= CHUNK_W || ny < 0 || ny >= CHUNK_H || nz < 0 || nz >= CHUNK_D) continue;
            const BlockDef& nd = Blocks::get(get(nx, ny, nz));
            if (nd.lightFilter >= 15) continue;
            int step = std::max(1, (int)nd.lightFilter);
            int nlv = (int)lv - step;
            if (nlv > (int)blockLight(nx, ny, nz)) {
                setBlockLight(nx, ny, nz, (uint8_t)nlv);
                blkQ.push_back({(int8_t)nx, (uint8_t)ny, (int8_t)nz});
            }
        }
    }
}

static inline bool faceVisible(BlockId self, BlockId adj) {
    if (adj == block::AIR) return true;
    const BlockDef& ad = Blocks::get(adj);
    if (ad.opaque) return false;
    if (self == adj && (self == block::WATER || self == block::ICE || self == block::GLASS)) return false;
    // Water resting against solid block doesn't draw side if solid is opaque (already handled above).
    return true;
}

static void emitQuad(ChunkMeshData& out, RenderPass pass,
                     const ChunkVertex& v0, const ChunkVertex& v1,
                     const ChunkVertex& v2, const ChunkVertex& v3, bool flipDiag = false) {
    auto& vv = out.verts[(int)pass];
    auto& ii = out.indices[(int)pass];
    uint32_t base = (uint32_t)vv.size();
    vv.push_back(v0);
    vv.push_back(v1);
    vv.push_back(v2);
    vv.push_back(v3);
    if (!flipDiag) {
        ii.push_back(base + 0); ii.push_back(base + 1); ii.push_back(base + 2);
        ii.push_back(base + 0); ii.push_back(base + 2); ii.push_back(base + 3);
    } else {
        ii.push_back(base + 1); ii.push_back(base + 2); ii.push_back(base + 3);
        ii.push_back(base + 1); ii.push_back(base + 3); ii.push_back(base + 0);
    }
}

// Samples smooth vertex AO and averaged sky/block light around the air voxel (ax,ay,az)
// on a face whose tangent directions are t1 and t2, for corner signs s1,s2 in {-1, +1}.
static void sampleCornerLightAO(const PaddedChunkSlice& slice,
                                int ax, int ay, int az,
                                int t1x, int t1y, int t1z,
                                int t2x, int t2y, int t2z,
                                int s1, int s2,
                                float dirShade,
                                uint8_t& outSky, uint8_t& outBlk, uint8_t& outShade) {
    int o1x = ax + s1 * t1x, o1y = ay + s1 * t1y, o1z = az + s1 * t1z;
    int o2x = ax + s2 * t2x, o2y = ay + s2 * t2y, o2z = az + s2 * t2z;
    int ocx = o1x + s2 * t2x, ocy = o1y + s2 * t2y, ocz = o1z + s2 * t2z;

    bool b1 = Blocks::isOpaque(slice.getBlock(o1x, o1y, o1z));
    bool b2 = Blocks::isOpaque(slice.getBlock(o2x, o2y, o2z));
    bool bc = Blocks::isOpaque(slice.getBlock(ocx, ocy, ocz));

    int occ = (b1 && b2) ? 3 : ((int)b1 + (int)b2 + (int)bc);
    static const float aoLut[4] = {1.0f, 0.80f, 0.63f, 0.48f};
    float shade = dirShade * aoLut[occ];
    outShade = (uint8_t)clampf(shade * 255.f, 0.f, 255.f);

    int sumSky = (slice.getLight(ax, ay, az) >> 4) & 0xF;
    int sumBlk = slice.getLight(ax, ay, az) & 0xF;
    int cnt = 1;
    if (!b1) { uint8_t l = slice.getLight(o1x, o1y, o1z); sumSky += (l >> 4) & 0xF; sumBlk += l & 0xF; cnt++; }
    if (!b2) { uint8_t l = slice.getLight(o2x, o2y, o2z); sumSky += (l >> 4) & 0xF; sumBlk += l & 0xF; cnt++; }
    if (!(b1 && b2) && !bc) { uint8_t l = slice.getLight(ocx, ocy, ocz); sumSky += (l >> 4) & 0xF; sumBlk += l & 0xF; cnt++; }

    outSky = (uint8_t)((sumSky * 255) / (cnt * 15));
    outBlk = (uint8_t)((sumBlk * 255) / (cnt * 15));
}

namespace {

struct CellMask {
    bool present = false;
    RenderPass pass = RenderPass::Opaque;
    uint8_t tile = 0;
    bool loweredLiquid = false;
    uint8_t sky[4];
    uint8_t blk[4];
    uint8_t shd[4];

    bool canMerge(const CellMask& o) const {
        if (!present || !o.present) return false;
        if (pass != o.pass || tile != o.tile || loweredLiquid != o.loweredLiquid) return false;
        // Merge when all 4 corners have equal lighting & AO (uniform lit spans merge massively!).
        for (int i = 0; i < 4; i++) {
            if (sky[i] != o.sky[i] || blk[i] != o.blk[i] || shd[i] != o.shd[i]) return false;
        }
        if (sky[0] != sky[1] || sky[0] != sky[2] || sky[0] != sky[3]) return false;
        if (blk[0] != blk[1] || blk[0] != blk[2] || blk[0] != blk[3]) return false;
        if (shd[0] != shd[1] || shd[0] != shd[2] || shd[0] != shd[3]) return false;
        return true;
    }
};

// Per-face basis description so all 6 directions share one clean greedy pass.
// uAxis moves right along texture U, vAxis moves DOWN along texture V (top-left origin).
// Corners (0,1,2,3) are CCW from outside: top-left, bottom-left, bottom-right, top-right.
struct FaceBasis {
    int faceIdx;             // 0:+X 1:-X 2:+Y 3:-Y 4:+Z 5:-Z
    int n[3];                // normal
    int uAxis[3];            // +U tangent (integer step +1 or -1 along one axis)
    int vAxis[3];            // +V tangent (downward on texture)
    int sliceLen, uLen, vLen;
    float dirShade;
};

static const FaceBasis kFaces[6] = {
    // 0: +X (normal +1,0,0): looking from +X, right(+U) is -Z, down(+V) is -Y
    {0, { 1, 0, 0}, { 0, 0,-1}, { 0,-1, 0}, CHUNK_W, CHUNK_D, CHUNK_H, 0.84f},
    // 1: -X (normal -1,0,0): looking from -X, right(+U) is +Z, down(+V) is -Y
    {1, {-1, 0, 0}, { 0, 0, 1}, { 0,-1, 0}, CHUNK_W, CHUNK_D, CHUNK_H, 0.84f},
    // 2: +Y (normal 0,+1,0): top face, +U is +X, +V is +Z
    {2, { 0, 1, 0}, { 1, 0, 0}, { 0, 0, 1}, CHUNK_H, CHUNK_W, CHUNK_D, 1.00f},
    // 3: -Y (normal 0,-1,0): bottom face, +U is +X, +V is -Z
    {3, { 0,-1, 0}, { 1, 0, 0}, { 0, 0,-1}, CHUNK_H, CHUNK_W, CHUNK_D, 0.56f},
    // 4: +Z (normal 0,0,+1): looking from +Z, right(+U) is +X, down(+V) is -Y
    {4, { 0, 0, 1}, { 1, 0, 0}, { 0,-1, 0}, CHUNK_D, CHUNK_W, CHUNK_H, 0.74f},
    // 5: -Z (normal 0,0,-1): looking from -Z, right(+U) is -X, down(+V) is -Y
    {5, { 0, 0,-1}, {-1, 0, 0}, { 0,-1, 0}, CHUNK_D, CHUNK_W, CHUNK_H, 0.74f},
};

inline void mapCoords(const FaceBasis& fb, int s, int iu, int iv, int& x, int& y, int& z) {
    // Map (s, iu, iv) in [0..sliceLen) x [0..uLen) x [0..vLen) to block (x,y,z).
    switch (fb.faceIdx) {
        case 0: x = s; z = CHUNK_D - 1 - iu; y = CHUNK_H - 1 - iv; break;
        case 1: x = s; z = iu;               y = CHUNK_H - 1 - iv; break;
        case 2: y = s; x = iu;               z = iv;               break;
        case 3: y = s; x = iu;               z = CHUNK_D - 1 - iv; break;
        case 4: z = s; x = iu;               y = CHUNK_H - 1 - iv; break;
        default:z = s; x = CHUNK_W - 1 - iu; y = CHUNK_H - 1 - iv; break;
    }
}

inline Vec3 blockFaceOrigin(const FaceBasis& fb, int x, int y, int z) {
    // Top-left corner (u=0, v=0) of the face on voxel (x,y,z).
    Vec3 p((float)x + 0.5f + 0.5f * fb.n[0],
           (float)y + 0.5f + 0.5f * fb.n[1],
           (float)z + 0.5f + 0.5f * fb.n[2]);
    p.x -= 0.5f * fb.uAxis[0] + 0.5f * fb.vAxis[0];
    p.y -= 0.5f * fb.uAxis[1] + 0.5f * fb.vAxis[1];
    p.z -= 0.5f * fb.uAxis[2] + 0.5f * fb.vAxis[2];
    return p;
}

}  // namespace

static void emitCrossPlant(ChunkMeshData& out, int x, int y, int z, uint8_t tileIdx, uint8_t lightByte) {
    uint8_t sky = (uint8_t)(((lightByte >> 4) & 0xF) * 17);
    uint8_t blk = (uint8_t)((lightByte & 0xF) * 17);
    uint8_t shd = 230;
    const float eps = 0.001f;
    const float x0 = x + 0.15f, x1 = x + 0.85f;
    const float z0 = z + 0.15f, z1 = z + 0.85f;
    const float y0 = (float)y, y1 = y + 1.0f;

    auto quad2Sided = [&](Vec3 tl, Vec3 bl, Vec3 br, Vec3 tr) {
        ChunkVertex a{tl.x, tl.y, tl.z, eps, eps, tileIdx, sky, blk, shd};
        ChunkVertex b{bl.x, bl.y, bl.z, eps, 1.f - eps, tileIdx, sky, blk, shd};
        ChunkVertex c{br.x, br.y, br.z, 1.f - eps, 1.f - eps, tileIdx, sky, blk, shd};
        ChunkVertex d{tr.x, tr.y, tr.z, 1.f - eps, eps, tileIdx, sky, blk, shd};
        emitQuad(out, RenderPass::Cutout, a, b, c, d, false);
        emitQuad(out, RenderPass::Cutout, d, c, b, a, false);
    };
    quad2Sided({x0, y1, z0}, {x0, y0, z0}, {x1, y0, z1}, {x1, y1, z1});
    quad2Sided({x0, y1, z1}, {x0, y0, z1}, {x1, y0, z0}, {x1, y1, z0});
}

static void emitTorch(ChunkMeshData& out, int x, int y, int z, uint8_t tileIdx, uint8_t lightByte) {
    uint8_t sky = (uint8_t)(((lightByte >> 4) & 0xF) * 17);
    uint8_t blk = 255;
    uint8_t shd = 255;
    // Crossed torch planes centered in the block so the pixel-art torch sprite looks 3D from every angle.
    const float eps = 0.001f;
    auto plane = [&](Vec3 tl, Vec3 bl, Vec3 br, Vec3 tr) {
        ChunkVertex a{tl.x, tl.y, tl.z, eps, eps, tileIdx, sky, blk, shd};
        ChunkVertex b{bl.x, bl.y, bl.z, eps, 1.f - eps, tileIdx, sky, blk, shd};
        ChunkVertex c{br.x, br.y, br.z, 1.f - eps, 1.f - eps, tileIdx, sky, blk, shd};
        ChunkVertex d{tr.x, tr.y, tr.z, 1.f - eps, eps, tileIdx, sky, blk, shd};
        emitQuad(out, RenderPass::Cutout, a, b, c, d, false);
        emitQuad(out, RenderPass::Cutout, d, c, b, a, false);
    };
    plane({(float)x, y + 1.f, z + 0.5f}, {(float)x, (float)y, z + 0.5f}, {x + 1.f, (float)y, z + 0.5f}, {x + 1.f, y + 1.f, z + 0.5f});
    plane({x + 0.5f, y + 1.f, (float)z}, {x + 0.5f, (float)y, (float)z}, {x + 0.5f, (float)y, z + 1.f}, {x + 0.5f, y + 1.f, z + 1.f});
}

void Chunk::buildGreedyMesh(const PaddedChunkSlice& slice, ChunkMeshData& out, int* outMinY, int* outMaxY) {
    out.clear();
    for (int i = 0; i < 3; i++) {
        out.verts[i].reserve(2048);
        out.indices[i].reserve(3072);
    }

    int minY = CHUNK_H, maxY = 0;

    // 1. Emit special non-cube shapes (cross plants, torches) & find vertical bounds.
    for (int y = 0; y < CHUNK_H; y++) {
        for (int z = 0; z < CHUNK_D; z++) {
            for (int x = 0; x < CHUNK_W; x++) {
                BlockId b = slice.getBlock(x, y, z);
                if (b == block::AIR) continue;
                if (y < minY) minY = y;
                if (y > maxY) maxY = y;
                const BlockDef& bd = Blocks::get(b);
                if (bd.shape == BlockShape::Cross) {
                    emitCrossPlant(out, x, y, z, bd.tiles[0], slice.getLight(x, y, z));
                } else if (bd.shape == BlockShape::Torch) {
                    emitTorch(out, x, y, z, bd.tiles[0], slice.getLight(x, y, z));
                }
            }
        }
    }

    if (minY > maxY) {
        if (outMinY) *outMinY = 0;
        if (outMaxY) *outMaxY = 1;
        return;
    }
    if (outMinY) *outMinY = minY;
    if (outMaxY) *outMaxY = maxY;

    std::vector<CellMask> mask(CHUNK_W * CHUNK_H);

    // 2. Greedy meshing across all 6 cube/liquid face directions.
    for (int f = 0; f < 6; f++) {
        const FaceBasis& fb = kFaces[f];
        const int U = fb.uLen, V = fb.vLen;
        if ((int)mask.size() < U * V) mask.resize(U * V);

        int sStart = 0, sEnd = fb.sliceLen;
        if (f == 2 || f == 3) {
            sStart = std::max(0, minY);
            sEnd = std::min(CHUNK_H, maxY + 1);
        }

        for (int s = sStart; s < sEnd; s++) {
            int activeCount = 0;
            for (int iv = 0; iv < V; iv++) {
                for (int iu = 0; iu < U; iu++) {
                    CellMask& cm = mask[iv * U + iu];
                    cm.present = false;
                    int x, y, z;
                    mapCoords(fb, s, iu, iv, x, y, z);
                    if (y < minY || y > maxY) continue;
                    BlockId b = slice.getBlock(x, y, z);
                    if (b == block::AIR) continue;
                    const BlockDef& bd = Blocks::get(b);
                    if (bd.shape != BlockShape::Cube && bd.shape != BlockShape::Liquid) continue;

                    int ax = x + fb.n[0], ay = y + fb.n[1], az = z + fb.n[2];
                    BlockId adj = slice.getBlock(ax, ay, az);
                    if (!faceVisible(b, adj)) continue;

                    cm.present = true;
                    cm.pass = bd.pass;
                    cm.tile = bd.tiles[f];
                    cm.loweredLiquid = (bd.shape == BlockShape::Liquid &&
                                        slice.getBlock(x, y + 1, z) != block::WATER);

                    // 4 corners: 0=(-u,-v) top-left, 1=(-u,+v) bottom-left, 2=(+u,+v) bottom-right, 3=(+u,-v) top-right
                    static const int cs1[4] = {-1, -1, +1, +1};
                    static const int cs2[4] = {-1, +1, +1, -1};
                    for (int c = 0; c < 4; c++) {
                        sampleCornerLightAO(slice, ax, ay, az,
                                            fb.uAxis[0], fb.uAxis[1], fb.uAxis[2],
                                            fb.vAxis[0], fb.vAxis[1], fb.vAxis[2],
                                            cs1[c], cs2[c], fb.dirShade,
                                            cm.sky[c], cm.blk[c], cm.shd[c]);
                        if (bd.lightEmit > 0) {
                            uint8_t em = (uint8_t)(bd.lightEmit * 17);
                            if (em > cm.blk[c]) cm.blk[c] = em;
                        }
                    }
                    activeCount++;
                }
            }

            if (activeCount == 0) continue;

            for (int iv = 0; iv < V; iv++) {
                for (int iu = 0; iu < U;) {
                    const CellMask& c0 = mask[iv * U + iu];
                    if (!c0.present) { iu++; continue; }

                    int w = 1;
                    while (iu + w < U && c0.canMerge(mask[iv * U + iu + w])) w++;

                    int h = 1;
                    if (w > 1 || c0.canMerge(c0)) {
                        for (; iv + h < V; h++) {
                            bool rowOk = true;
                            for (int k = 0; k < w; k++) {
                                if (!c0.canMerge(mask[(iv + h) * U + iu + k])) { rowOk = false; break; }
                            }
                            if (!rowOk) break;
                        }
                    }

                    int x, y, z;
                    mapCoords(fb, s, iu, iv, x, y, z);
                    Vec3 p0 = blockFaceOrigin(fb, x, y, z);
                    Vec3 du((float)(fb.uAxis[0] * w), (float)(fb.uAxis[1] * w), (float)(fb.uAxis[2] * w));
                    Vec3 dv((float)(fb.vAxis[0] * h), (float)(fb.vAxis[1] * h), (float)(fb.vAxis[2] * h));

                    Vec3 q0 = p0;
                    Vec3 q1 = p0 + dv;
                    Vec3 q2 = p0 + du + dv;
                    Vec3 q3 = p0 + du;

                    if (c0.loweredLiquid) {
                        if (f == 2) {
                            q0.y -= 0.12f; q1.y -= 0.12f; q2.y -= 0.12f; q3.y -= 0.12f;
                        } else if (f != 3 && iv == 0) {
                            // Lower top edge of side water faces exposed to air above
                            q0.y -= 0.12f; q3.y -= 0.12f;
                        }
                    }

                    const float eps = 0.001f;
                    const float uMax = (float)w - eps;
                    const float vMax = (float)h - eps;

                    ChunkVertex vtx0{q0.x, q0.y, q0.z, eps,  eps,  c0.tile, c0.sky[0], c0.blk[0], c0.shd[0]};
                    ChunkVertex vtx1{q1.x, q1.y, q1.z, eps,  vMax, c0.tile, c0.sky[1], c0.blk[1], c0.shd[1]};
                    ChunkVertex vtx2{q2.x, q2.y, q2.z, uMax, vMax, c0.tile, c0.sky[2], c0.blk[2], c0.shd[2]};
                    ChunkVertex vtx3{q3.x, q3.y, q3.z, uMax, eps,  c0.tile, c0.sky[3], c0.blk[3], c0.shd[3]};

                    bool flip = ((int)c0.shd[0] + (int)c0.shd[2]) < ((int)c0.shd[1] + (int)c0.shd[3]);
                    emitQuad(out, c0.pass, vtx0, vtx1, vtx2, vtx3, flip);
                    // Render water surface two-sided so underwater player sees surface above.
                    if (c0.loweredLiquid && f == 2) {
                        emitQuad(out, c0.pass, vtx3, vtx2, vtx1, vtx0, false);
                    }

                    for (int dy = 0; dy < h; dy++)
                        for (int dx = 0; dx < w; dx++)
                            mask[(iv + dy) * U + (iu + dx)].present = false;

                    iu += w;
                }
            }
        }
    }
}

}  // namespace forge
