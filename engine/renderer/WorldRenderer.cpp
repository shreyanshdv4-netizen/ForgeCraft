#include "WorldRenderer.h"

#include <algorithm>
#include <cmath>

#include "../core/Log.h"
#include "AtlasTiles.h"

namespace forge {

static const char* kFallbackChunkVert = R"(
#version 100
precision highp float;
attribute vec3 aPos;
attribute vec2 aLocalUV;
attribute vec4 aData;
uniform mat4 uVP;
uniform vec3 uChunkOrigin;
uniform vec3 uCameraPos;
varying vec2 vLocalUV;
varying float vTile;
varying float vSky;
varying float vBlk;
varying float vShade;
varying float vFogDist;
void main() {
    vec3 worldPos = uChunkOrigin + aPos;
    gl_Position = uVP * vec4(worldPos, 1.0);
    vLocalUV = aLocalUV;
    vTile = aData.x;
    vSky = aData.y / 255.0;
    vBlk = aData.z / 255.0;
    vShade = aData.w / 255.0;
    vFogDist = length(worldPos - uCameraPos);
}
)";

static const char* kFallbackChunkFrag = R"(
#version 100
precision mediump float;
uniform sampler2D uAtlas;
uniform float uDaylight;
uniform vec3 uSkyTint;
uniform vec3 uFogColor;
uniform float uFogStart;
uniform float uFogEnd;
uniform float uAlphaCutoff;
uniform float uTime;
varying vec2 vLocalUV;
varying float vTile;
varying float vSky;
varying float vBlk;
varying float vShade;
varying float vFogDist;
void main() {
    float tileIdx = floor(vTile + 0.5);
    float col = mod(tileIdx, 16.0);
    float row = floor(tileIdx / 16.0);
    vec2 local = vLocalUV;
    if (abs(tileIdx - 6.0) < 0.25) {
        local.x += sin(uTime * 1.8 + vLocalUV.y * 3.14159) * 0.04;
        local.y += cos(uTime * 1.5 + vLocalUV.x * 3.14159) * 0.04;
    }
    vec2 cellUV = clamp(fract(local), 0.5 / 16.0, 15.5 / 16.0);
    vec2 uv = (vec2(col, row) + cellUV) / 16.0;
    vec4 tex = texture2D(uAtlas, uv);
    if (tex.a < uAlphaCutoff) discard;
    vec3 skyContrib = uSkyTint * (vSky * uDaylight);
    vec3 blkContrib = vec3(1.0, 0.86, 0.64) * vBlk;
    vec3 light = max(max(skyContrib, blkContrib), vec3(0.075, 0.08, 0.105));
    vec3 litColor = tex.rgb * light * vShade;
    float fogFactor = clamp((vFogDist - uFogStart) / max(1.0, uFogEnd - uFogStart), 0.0, 1.0);
    gl_FragColor = vec4(mix(litColor, uFogColor, fogFactor * fogFactor), tex.a);
}
)";

static const char* kFallbackEntityVert = R"(
#version 100
precision highp float;
attribute vec3 aPos;
attribute vec2 aUV;
attribute vec4 aColor;
uniform mat4 uMVP;
varying vec2 vUV;
varying vec4 vColor;
void main() {
    gl_Position = uMVP * vec4(aPos, 1.0);
    vUV = aUV;
    vColor = aColor;
}
)";

static const char* kFallbackEntityFrag = R"(
#version 100
precision mediump float;
uniform sampler2D uTex;
uniform float uUseTex;
uniform vec4 uFlashColor;
varying vec2 vUV;
varying vec4 vColor;
void main() {
    vec4 base = vColor;
    if (uUseTex > 0.5) {
        vec4 t = texture2D(uTex, vUV);
        if (t.a < 0.08) discard;
        base *= t;
    }
    gl_FragColor = vec4(mix(base.rgb, uFlashColor.rgb, uFlashColor.a), base.a);
}
)";

WorldRenderer::~WorldRenderer() { destroy(); }

bool WorldRenderer::init(Platform& platform) {
    destroy();
    caps_.detect();
    if (!chunkShader_.loadFromAssets(platform, "shaders/chunk.vert", "shaders/chunk.frag",
                                     kFallbackChunkVert, kFallbackChunkFrag)) {
        return false;
    }
    if (!entityShader_.loadFromAssets(platform, "shaders/entity.vert", "shaders/entity.frag",
                                      kFallbackEntityVert, kFallbackEntityFrag)) {
        return false;
    }
    if (!atlas_.loadFromAsset(platform, "textures/atlas.tga")) {
        return false;
    }
    glGenBuffers(1, &dynVbo_);
    glGenBuffers(1, &dynIbo_);
    dynVboCap_ = dynIboCap_ = 0;
    slots_.resize(1);  // slot 0 reserved as "none"
    dynVerts_.reserve(4096);
    dynIndices_.reserve(6144);
    return true;
}

void WorldRenderer::destroy() {
    clearAllChunkGPUMeshes();
    if (dynVbo_) { glDeleteBuffers(1, &dynVbo_); dynVbo_ = 0; }
    if (dynIbo_) { glDeleteBuffers(1, &dynIbo_); dynIbo_ = 0; }
    dynVboCap_ = dynIboCap_ = 0;
    atlas_.destroy();
    chunkShader_.destroy();
    entityShader_.destroy();
}

void WorldRenderer::clearAllChunkGPUMeshes() {
    for (size_t i = 1; i < slots_.size(); i++) {
        freeSlot((uint32_t)i);
    }
    slots_.clear();
    slots_.resize(1);
    freeSlots_.clear();
}

uint32_t WorldRenderer::allocSlot() {
    if (!freeSlots_.empty()) {
        uint32_t id = freeSlots_.back();
        freeSlots_.pop_back();
        slots_[id].inUse = true;
        return id;
    }
    uint32_t id = (uint32_t)slots_.size();
    slots_.push_back(ChunkGPUSlot{true, {}});
    return id;
}

template <typename SubVec>
static void releaseSubList(std::vector<GLuint>& toDel, SubVec& subs) {
    for (auto& sb : subs) {
        if (sb.vbo) toDel.push_back(sb.vbo);
        if (sb.ibo) toDel.push_back(sb.ibo);
    }
    subs.clear();
}

void WorldRenderer::freeSlot(uint32_t slotId) {
    if (slotId == 0 || slotId >= slots_.size() || !slots_[slotId].inUse) return;
    std::vector<GLuint> toDel;
    for (int p = 0; p < 3; p++) releaseSubList(toDel, slots_[slotId].sub[p]);
    if (!toDel.empty()) glDeleteBuffers((GLsizei)toDel.size(), toDel.data());
    slots_[slotId].inUse = false;
    freeSlots_.push_back(slotId);
}

void WorldRenderer::uploadPass(std::vector<SubBuffer>& dst,
                               const std::vector<ChunkVertex>& verts,
                               const std::vector<uint32_t>& indices) {
    std::vector<GLuint> oldBufs;
    releaseSubList(oldBufs, dst);
    if (!oldBufs.empty()) glDeleteBuffers((GLsizei)oldBufs.size(), oldBufs.data());

    if (verts.empty() || indices.empty()) return;

    if (verts.size() <= 65535) {
        std::vector<uint16_t> idx16(indices.size());
        for (size_t i = 0; i < indices.size(); i++) idx16[i] = (uint16_t)indices[i];
        SubBuffer sb;
        glGenBuffers(1, &sb.vbo);
        glGenBuffers(1, &sb.ibo);
        glBindBuffer(GL_ARRAY_BUFFER, sb.vbo);
        glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(verts.size() * sizeof(ChunkVertex)), verts.data(), GL_STATIC_DRAW);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, sb.ibo);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)(idx16.size() * sizeof(uint16_t)), idx16.data(), GL_STATIC_DRAW);
        sb.indexCount = (GLsizei)idx16.size();
        sb.indexType = GL_UNSIGNED_SHORT;
        dst.push_back(sb);
    } else if (caps_.uint32Indices) {
        SubBuffer sb;
        glGenBuffers(1, &sb.vbo);
        glGenBuffers(1, &sb.ibo);
        glBindBuffer(GL_ARRAY_BUFFER, sb.vbo);
        glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(verts.size() * sizeof(ChunkVertex)), verts.data(), GL_STATIC_DRAW);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, sb.ibo);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)(indices.size() * sizeof(uint32_t)), indices.data(), GL_STATIC_DRAW);
        sb.indexCount = (GLsizei)indices.size();
        sb.indexType = GL_UNSIGNED_INT;
        dst.push_back(sb);
    } else {
        // Strict ES 2.0 fallback: split triangles into <=60000-vertex 16-bit sub-buffers.
        std::vector<ChunkVertex> subV;
        std::vector<uint16_t> subI;
        subV.reserve(60000);
        subI.reserve(90000);
        auto flushSub = [&]() {
            if (subI.empty()) return;
            SubBuffer sb;
            glGenBuffers(1, &sb.vbo);
            glGenBuffers(1, &sb.ibo);
            glBindBuffer(GL_ARRAY_BUFFER, sb.vbo);
            glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(subV.size() * sizeof(ChunkVertex)), subV.data(), GL_STATIC_DRAW);
            glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, sb.ibo);
            glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)(subI.size() * sizeof(uint16_t)), subI.data(), GL_STATIC_DRAW);
            sb.indexCount = (GLsizei)subI.size();
            sb.indexType = GL_UNSIGNED_SHORT;
            dst.push_back(sb);
            subV.clear();
            subI.clear();
        };
        for (size_t i = 0; i + 2 < indices.size(); i += 3) {
            if (subV.size() + 3 > 60000) flushSub();
            uint16_t b = (uint16_t)subV.size();
            subV.push_back(verts[indices[i + 0]]);
            subV.push_back(verts[indices[i + 1]]);
            subV.push_back(verts[indices[i + 2]]);
            subI.push_back(b); subI.push_back(b + 1); subI.push_back(b + 2);
        }
        flushSub();
    }
}

void WorldRenderer::onChunkMeshReady(Chunk& chunk, const ChunkMeshData& mesh) {
    if (mesh.empty()) {
        if (chunk.gpuSlot != 0) {
            freeSlot(chunk.gpuSlot);
            chunk.gpuSlot = 0;
        }
        return;
    }
    if (chunk.gpuSlot == 0) chunk.gpuSlot = allocSlot();
    ChunkGPUSlot& slot = slots_[chunk.gpuSlot];
    for (int p = 0; p < 3; p++) {
        uploadPass(slot.sub[p], mesh.verts[p], mesh.indices[p]);
    }
}

void WorldRenderer::onChunkUnloaded(Chunk& chunk) {
    if (chunk.gpuSlot != 0) {
        freeSlot(chunk.gpuSlot);
        chunk.gpuSlot = 0;
    }
}

static void tileUV(int tileIdx, float& u0, float& v0, float& u1, float& v1) {
    float c = (float)(tileIdx % 16);
    float r = (float)(tileIdx / 16);
    float eps = 0.08f / 16.f;
    u0 = c / 16.f + eps; v0 = r / 16.f + eps;
    u1 = (c + 1.f) / 16.f - eps; v1 = (r + 1.f) / 16.f - eps;
}

static void pushDynQuad(std::vector<LitVert3D>& vv, std::vector<uint16_t>& ii,
                        const Vec3& p0, const Vec3& p1, const Vec3& p2, const Vec3& p3,
                        float u0, float v0, float u1, float v1,
                        uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    if (vv.size() + 4 >= 65000) return;
    uint16_t base = (uint16_t)vv.size();
    vv.push_back({p0.x, p0.y, p0.z, u0, v0, r, g, b, a});
    vv.push_back({p1.x, p1.y, p1.z, u0, v1, r, g, b, a});
    vv.push_back({p2.x, p2.y, p2.z, u1, v1, r, g, b, a});
    vv.push_back({p3.x, p3.y, p3.z, u1, v0, r, g, b, a});
    ii.push_back(base + 0); ii.push_back(base + 1); ii.push_back(base + 2);
    ii.push_back(base + 0); ii.push_back(base + 2); ii.push_back(base + 3);
}

static void pushTexturedBox(std::vector<LitVert3D>& vv, std::vector<uint16_t>& ii,
                            const Mat4& xf, const Vec3& halfExt,
                            const int faceTiles[6], float brightness) {
    // Local box corners [-hx..hx] x [-hy..hy] x [-hz..hz]
    const float hx = halfExt.x, hy = halfExt.y, hz = halfExt.z;
    const Vec3 c[8] = {
        xf.transformPoint({-hx, -hy, -hz}), xf.transformPoint({ hx, -hy, -hz}),
        xf.transformPoint({ hx,  hy, -hz}), xf.transformPoint({-hx,  hy, -hz}),
        xf.transformPoint({-hx, -hy,  hz}), xf.transformPoint({ hx, -hy,  hz}),
        xf.transformPoint({ hx,  hy,  hz}), xf.transformPoint({-hx,  hy,  hz}),
    };
    struct F { int a, b, cc, d; float sh; };
    // 0:+X 1:-X 2:+Y 3:-Y 4:+Z(back) 5:-Z(front in -Z forward local frame)
    static const F faces[6] = {
        {6, 5, 1, 2, 0.84f}, // +X
        {3, 0, 4, 7, 0.84f}, // -X
        {3, 7, 6, 2, 1.00f}, // +Y
        {4, 0, 1, 5, 0.58f}, // -Y
        {7, 4, 5, 6, 0.76f}, // +Z
        {2, 1, 0, 3, 0.92f}, // -Z (front face)
    };
    for (int f = 0; f < 6; f++) {
        float u0, v0, u1, v1;
        tileUV(faceTiles[f], u0, v0, u1, v1);
        uint8_t lv = (uint8_t)clampf(brightness * faces[f].sh * 255.f, 18.f, 255.f);
        pushDynQuad(vv, ii, c[faces[f].a], c[faces[f].b], c[faces[f].cc], c[faces[f].d],
                    u0, v0, u1, v1, lv, lv, lv, 255);
    }
}

void WorldRenderer::flushDynamicBatch(const Mat4& mvp, bool textured, Vec4 flash) {
    if (dynIndices_.empty() || !dynVbo_ || !dynIbo_) {
        dynVerts_.clear();
        dynIndices_.clear();
        return;
    }
    entityShader_.use();
    entityShader_.setMat4(entityShader_.uniform("uMVP"), mvp);
    entityShader_.setInt(entityShader_.uniform("uTex"), 0);
    entityShader_.setFloat(entityShader_.uniform("uUseTex"), textured ? 1.0f : 0.0f);
    entityShader_.setVec4(entityShader_.uniform("uFlashColor"), flash.x, flash.y, flash.z, flash.w);
    if (textured) atlas_.bind(0);

    size_t vBytes = dynVerts_.size() * sizeof(LitVert3D);
    size_t iBytes = dynIndices_.size() * sizeof(uint16_t);
    glBindBuffer(GL_ARRAY_BUFFER, dynVbo_);
    if (vBytes > dynVboCap_) {
        dynVboCap_ = std::max(vBytes * 2, (size_t)131072);
        glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)dynVboCap_, nullptr, GL_DYNAMIC_DRAW);
    }
    glBufferSubData(GL_ARRAY_BUFFER, 0, (GLsizeiptr)vBytes, dynVerts_.data());

    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, dynIbo_);
    if (iBytes > dynIboCap_) {
        dynIboCap_ = std::max(iBytes * 2, (size_t)65536);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)dynIboCap_, nullptr, GL_DYNAMIC_DRAW);
    }
    glBufferSubData(GL_ELEMENT_ARRAY_BUFFER, 0, (GLsizeiptr)iBytes, dynIndices_.data());

    GLint aPos = entityShader_.attrib("aPos");
    GLint aUV  = entityShader_.attrib("aUV");
    GLint aCol = entityShader_.attrib("aColor");
    if (aPos >= 0) { glEnableVertexAttribArray(aPos); glVertexAttribPointer(aPos, 3, GL_FLOAT, GL_FALSE, sizeof(LitVert3D), (const void*)0); }
    if (aUV >= 0)  { glEnableVertexAttribArray(aUV);  glVertexAttribPointer(aUV,  2, GL_FLOAT, GL_FALSE, sizeof(LitVert3D), (const void*)12); }
    if (aCol >= 0) { glEnableVertexAttribArray(aCol); glVertexAttribPointer(aCol, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(LitVert3D), (const void*)20); }

    glDrawElements(GL_TRIANGLES, (GLsizei)dynIndices_.size(), GL_UNSIGNED_SHORT, nullptr);
    stats_.drawCalls++;
    stats_.triangles += (int)dynIndices_.size() / 3;

    if (aPos >= 0) glDisableVertexAttribArray(aPos);
    if (aUV >= 0)  glDisableVertexAttribArray(aUV);
    if (aCol >= 0) glDisableVertexAttribArray(aCol);

    dynVerts_.clear();
    dynIndices_.clear();
}

void WorldRenderer::renderSky(const World& world, const Camera& cam, const Mat4& proj) {
    // Rotation-only view matrix centered at origin for sky dome, stars, sun & moon.
    Mat4 rotView = Mat4::lookDir(Vec3(0, 0, 0), cam.forward(), Vec3(0, 1, 0));
    Mat4 skyVP = proj * rotView;

    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    glDisable(GL_BLEND);

    Vec3 topC = world.skyTopColor();
    Vec3 horC = world.skyHorizonColor();
    Vec3 botC = horC * 0.65f;

    uint8_t tr = (uint8_t)(topC.x * 255), tg = (uint8_t)(topC.y * 255), tb = (uint8_t)(topC.z * 255);
    uint8_t hr = (uint8_t)(horC.x * 255), hg = (uint8_t)(horC.y * 255), hb = (uint8_t)(horC.z * 255);
    uint8_t br = (uint8_t)(botC.x * 255), bg = (uint8_t)(botC.y * 255), bb = (uint8_t)(botC.z * 255);

    dynVerts_.clear();
    dynIndices_.clear();
    const int segs = 16;
    const float R = 90.f;
    for (int i = 0; i < segs; i++) {
        float a0 = (2.f * PI * i) / segs;
        float a1 = (2.f * PI * (i + 1)) / segs;
        Vec3 h0(std::cos(a0) * R, 0.f, std::sin(a0) * R);
        Vec3 h1(std::cos(a1) * R, 0.f, std::sin(a1) * R);
        Vec3 upTop(0.f, R * 0.88f, 0.f);
        Vec3 dnBot(0.f, -R * 0.88f, 0.f);

        uint16_t b = (uint16_t)dynVerts_.size();
        dynVerts_.push_back({upTop.x, upTop.y, upTop.z, 0, 0, tr, tg, tb, 255});
        dynVerts_.push_back({h0.x, h0.y, h0.z, 0, 0, hr, hg, hb, 255});
        dynVerts_.push_back({h1.x, h1.y, h1.z, 0, 0, hr, hg, hb, 255});
        dynIndices_.push_back(b); dynIndices_.push_back(b + 1); dynIndices_.push_back(b + 2);

        uint16_t b2 = (uint16_t)dynVerts_.size();
        dynVerts_.push_back({dnBot.x, dnBot.y, dnBot.z, 0, 0, br, bg, bb, 255});
        dynVerts_.push_back({h1.x, h1.y, h1.z, 0, 0, hr, hg, hb, 255});
        dynVerts_.push_back({h0.x, h0.y, h0.z, 0, 0, hr, hg, hb, 255});
        dynIndices_.push_back(b2); dynIndices_.push_back(b2 + 1); dynIndices_.push_back(b2 + 2);
    }
    flushDynamicBatch(skyVP, false);

    // Stars at night + Sun & Moon billboards.
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    float nightAlpha = clampf((0.62f - world.daylightFactor()) * 2.2f, 0.f, 1.f);
    if (nightAlpha > 0.02f) {
        Rng srng(0x57A25EEDULL);
        float u0, v0, u1, v1;
        tileUV(tile::STAR, u0, v0, u1, v1);
        for (int i = 0; i < 90; i++) {
            float theta = srng.range(0.f, 2.f * PI);
            float phi = srng.range(0.08f, 1.35f);
            Vec3 dir(std::cos(phi) * std::cos(theta), std::sin(phi), std::cos(phi) * std::sin(theta));
            Vec3 center = dir * 80.f;
            Vec3 t1 = cross(dir, Vec3(0, 1, 0)).normalized() * 0.75f;
            Vec3 t2 = cross(t1, dir).normalized() * 0.75f;
            float tw = 0.65f + 0.35f * std::sin(elapsedTime_ * 2.4f + i * 1.7f);
            uint8_t sa = (uint8_t)clampf(nightAlpha * tw * 255.f, 0.f, 255.f);
            pushDynQuad(dynVerts_, dynIndices_,
                        center - t1 + t2, center - t1 - t2, center + t1 - t2, center + t1 + t2,
                        u0, v0, u1, v1, 255, 252, 235, sa);
        }
    }

    auto emitCelestial = [&](const Vec3& dir, int tl, float halfSize) {
        Vec3 c = dir * 72.f;
        Vec3 upRef = (std::fabs(dir.y) > 0.92f) ? Vec3(1, 0, 0) : Vec3(0, 1, 0);
        Vec3 r = cross(dir, upRef).normalized() * halfSize;
        Vec3 u = cross(r, dir).normalized() * halfSize;
        float u0, v0, u1, v1;
        tileUV(tl, u0, v0, u1, v1);
        pushDynQuad(dynVerts_, dynIndices_, c - r + u, c - r - u, c + r - u, c + r + u,
                    u0, v0, u1, v1, 255, 255, 255, 255);
    };
    Vec3 sunDir = world.sunDirection();
    emitCelestial(sunDir, tile::SUN, 9.5f);
    emitCelestial(-sunDir, tile::MOON, 7.8f);
    flushDynamicBatch(skyVP, true);

    glDepthMask(GL_TRUE);
    glEnable(GL_DEPTH_TEST);
}

void WorldRenderer::renderClouds(const World& world, const Camera& cam, const Mat4& vp) {
    Noise cloudNoise(world.seed() ^ 0xC100D55ULL);
    const float cloudY = 108.f;
    const float cell = 12.f;
    float drift = elapsedTime_ * 1.15f;
    int baseGX = ifloor((cam.position.x + drift) / cell);
    int baseGZ = ifloor(cam.position.z / cell);

    float dl = world.daylightFactor();
    uint8_t topL = (uint8_t)clampf(dl * 252.f, 48.f, 255.f);
    uint8_t botL = (uint8_t)clampf(dl * 212.f, 36.f, 224.f);
    uint8_t sidL = (uint8_t)clampf(dl * 232.f, 42.f, 240.f);
    float u0, v0, u1, v1;
    tileUV(tile::CLOUD, u0, v0, u1, v1);

    dynVerts_.clear();
    dynIndices_.clear();

    for (int gz = baseGZ - 8; gz <= baseGZ + 8; gz++) {
        for (int gx = baseGX - 8; gx <= baseGX + 8; gx++) {
            float n = cloudNoise.fbm2(gx * 0.22f, gz * 0.22f, 2);
            if (n < 0.16f) continue;
            float x0 = gx * cell - drift;
            float z0 = gz * cell;
            float x1 = x0 + cell, z1 = z0 + cell;
            float y0 = cloudY, y1 = cloudY + 2.8f;

            pushDynQuad(dynVerts_, dynIndices_, {x0, y1, z0}, {x0, y1, z1}, {x1, y1, z1}, {x1, y1, z0}, u0, v0, u1, v1, topL, topL, topL, 215);
            pushDynQuad(dynVerts_, dynIndices_, {x0, y0, z1}, {x0, y0, z0}, {x1, y0, z0}, {x1, y0, z1}, u0, v0, u1, v1, botL, botL, botL, 215);
            pushDynQuad(dynVerts_, dynIndices_, {x0, y1, z1}, {x0, y0, z1}, {x1, y0, z1}, {x1, y1, z1}, u0, v0, u1, v1, sidL, sidL, sidL, 215);
            pushDynQuad(dynVerts_, dynIndices_, {x1, y1, z0}, {x1, y0, z0}, {x0, y0, z0}, {x0, y1, z0}, u0, v0, u1, v1, sidL, sidL, sidL, 215);
        }
    }

    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDisable(GL_CULL_FACE);
    flushDynamicBatch(vp, true);
}

static void fillUniformTiles(int out[6], int t) {
    for (int i = 0; i < 6; i++) out[i] = t;
}

void WorldRenderer::renderEntities(const World& world, const Camera& cam, const Mat4& vp, const EntityManager& entities) {
    auto list = entities.activeList();
    if (list.empty()) return;

    Frustum fr;
    fr.extract(vp);

    // 1. Projected ground drop shadows beneath entities.
    dynVerts_.clear();
    dynIndices_.clear();
    for (const Entity* ep : list) {
        const Entity& e = *ep;
        if ((e.pos - cam.position).lengthSq() > 48.f * 48.f) continue;
        int bx = ifloor(e.pos.x), bz = ifloor(e.pos.z);
        int gy = ifloor(e.pos.y);
        int groundY = -1;
        for (int y = gy; y >= std::max(0, gy - 4); y--) {
            if (Blocks::isSolid(world.getBlock(bx, y, bz))) { groundY = y + 1; break; }
        }
        if (groundY < 0) continue;
        float dist = e.pos.y - (float)groundY;
        float alpha = clampf((1.f - dist / 4.f) * 0.42f, 0.f, 0.42f);
        if (alpha <= 0.02f) continue;
        float r = e.halfWidth * 0.92f;
        float sy = (float)groundY + 0.025f;
        uint8_t a8 = (uint8_t)(alpha * 255.f);
        pushDynQuad(dynVerts_, dynIndices_,
                    {e.pos.x - r, sy, e.pos.z - r},
                    {e.pos.x - r, sy, e.pos.z + r},
                    {e.pos.x + r, sy, e.pos.z + r},
                    {e.pos.x + r, sy, e.pos.z - r},
                    0, 0, 1, 1, 10, 12, 16, a8);
    }
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDisable(GL_CULL_FACE);
    glDepthMask(GL_FALSE);
    flushDynamicBatch(vp, false);
    glDepthMask(GL_TRUE);

    // 2. Articulated 3D box models for each entity.
    glEnable(GL_CULL_FACE);
    glDisable(GL_BLEND);

    for (const Entity* ep : list) {
        const Entity& e = *ep;
        AABB eb = e.bounds();
        if (!fr.boxVisible(eb.min - Vec3(0.5f, 0.5f, 0.5f), eb.max + Vec3(0.5f, 0.5f, 0.5f))) continue;

        float br = world.sampleBrightness(ifloor(e.pos.x), ifloor(e.pos.y + 0.6f), ifloor(e.pos.z));
        dynVerts_.clear();
        dynIndices_.clear();

        if (e.kind == EntityKind::DroppedItem) {
            float bob = std::sin(e.age * 3.2f) * 0.08f + 0.22f;
            Mat4 xf = Mat4::translate(e.pos + Vec3(0.f, bob, 0.f)) * Mat4::rotateY(e.yaw);
            const ItemDef& idef = Items::get(e.item.id);
            int tiles[6];
            if (idef.isBlock && Blocks::get(idef.blockId).shape == BlockShape::Cube) {
                const BlockDef& bd = Blocks::get(idef.blockId);
                // Map BlockDef (+X,-X,+Y,-Y,+Z,-Z) to entity box (+X,-X,+Y,-Y,+Z,-Z)
                for (int i = 0; i < 6; i++) tiles[i] = bd.tiles[i];
                pushTexturedBox(dynVerts_, dynIndices_, xf, Vec3(0.16f, 0.16f, 0.16f), tiles, br);
            } else {
                fillUniformTiles(tiles, idef.iconTile);
                pushTexturedBox(dynVerts_, dynIndices_, xf, Vec3(0.17f, 0.17f, 0.04f), tiles, br);
            }
            flushDynamicBatch(vp, true);
            continue;
        }

        // Mob base transform (entity yaw 0 faces -Z).
        Mat4 root = Mat4::translate(e.pos) * Mat4::rotateY(-e.yaw);
        float swing = std::sin(e.walkPhase) * 0.65f;

        int bodyTiles[6], headTiles[6], limbTiles[6];

        if (e.kind == EntityKind::Pig || e.kind == EntityKind::Cow) {
            bool cow = (e.kind == EntityKind::Cow);
            int skin = cow ? tile::COW_SKIN : tile::PIG_SKIN;
            int face = cow ? tile::COW_FACE : tile::PIG_FACE;
            fillUniformTiles(bodyTiles, skin);
            fillUniformTiles(headTiles, skin); headTiles[5] = face;
            fillUniformTiles(limbTiles, skin);

            float bodyY = cow ? 0.78f : 0.52f;
            Vec3 bodyHalf = cow ? Vec3(0.32f, 0.28f, 0.46f) : Vec3(0.28f, 0.22f, 0.40f);
            float legH = cow ? 0.25f : 0.16f;
            pushTexturedBox(dynVerts_, dynIndices_, root * Mat4::translate({0.f, bodyY, 0.f}), bodyHalf, bodyTiles, br);
            pushTexturedBox(dynVerts_, dynIndices_, root * Mat4::translate({0.f, bodyY + 0.16f, -bodyHalf.z - 0.18f}),
                            Vec3(0.22f, 0.22f, 0.22f), headTiles, br);
            const float lx[4] = {-bodyHalf.x + 0.09f, bodyHalf.x - 0.09f, -bodyHalf.x + 0.09f, bodyHalf.x - 0.09f};
            const float lz[4] = {-bodyHalf.z + 0.12f, -bodyHalf.z + 0.12f, bodyHalf.z - 0.12f, bodyHalf.z - 0.12f};
            const float sgn[4] = {1.f, -1.f, -1.f, 1.f};
            for (int l = 0; l < 4; l++) {
                Mat4 lxf = root * Mat4::translate({lx[l], legH * 2.f, lz[l]}) *
                           Mat4::rotateX(swing * sgn[l]) * Mat4::translate({0.f, -legH, 0.f});
                pushTexturedBox(dynVerts_, dynIndices_, lxf, Vec3(0.09f, legH, 0.09f), limbTiles, br);
            }
        } else if (e.kind == EntityKind::Chicken) {
            fillUniformTiles(bodyTiles, tile::CHICKEN_SKIN);
            fillUniformTiles(headTiles, tile::CHICKEN_SKIN); headTiles[5] = tile::CHICKEN_FACE;
            fillUniformTiles(limbTiles, tile::CHICKEN_BEAK);
            pushTexturedBox(dynVerts_, dynIndices_, root * Mat4::translate({0.f, 0.34f, 0.f}), Vec3(0.18f, 0.15f, 0.22f), bodyTiles, br);
            pushTexturedBox(dynVerts_, dynIndices_, root * Mat4::translate({0.f, 0.56f, -0.18f}), Vec3(0.12f, 0.14f, 0.12f), headTiles, br);
            for (int l = 0; l < 2; l++) {
                float sx = (l == 0) ? -0.08f : 0.08f;
                Mat4 lxf = root * Mat4::translate({sx, 0.20f, 0.f}) *
                           Mat4::rotateX(swing * (l == 0 ? 1.f : -1.f)) * Mat4::translate({0.f, -0.10f, 0.f});
                pushTexturedBox(dynVerts_, dynIndices_, lxf, Vec3(0.035f, 0.10f, 0.035f), limbTiles, br);
            }
        } else if (e.kind == EntityKind::Crawler) {
            fillUniformTiles(bodyTiles, tile::CRAWLER_BODY);
            fillUniformTiles(headTiles, tile::CRAWLER_BODY); headTiles[5] = tile::CRAWLER_FACE;
            pushTexturedBox(dynVerts_, dynIndices_, root * Mat4::translate({0.f, 0.36f, 0.14f}), Vec3(0.28f, 0.20f, 0.32f), bodyTiles, br);
            pushTexturedBox(dynVerts_, dynIndices_, root * Mat4::translate({0.f, 0.38f, -0.28f}), Vec3(0.20f, 0.18f, 0.18f), headTiles, br);
            for (int side = -1; side <= 1; side += 2) {
                for (int k = 0; k < 3; k++) {
                    float zOff = -0.15f + k * 0.18f;
                    Mat4 lxf = root * Mat4::translate({side * 0.28f, 0.30f, zOff}) *
                               Mat4::rotateZ(side * (-0.55f + 0.25f * std::sin(e.walkPhase + k))) *
                               Mat4::translate({side * 0.18f, 0.f, 0.f});
                    pushTexturedBox(dynVerts_, dynIndices_, lxf, Vec3(0.18f, 0.045f, 0.045f), bodyTiles, br);
                }
            }
        } else if (e.kind == EntityKind::Blaster) {
            float swell = (e.fuseTimer > 0.f) ? (1.f + 0.16f * std::sin(e.fuseTimer * 18.f) + e.fuseTimer * 0.10f) : 1.f;
            Mat4 sroot = root * Mat4::scale({swell, swell, swell});
            fillUniformTiles(bodyTiles, tile::BLASTER_SKIN);
            fillUniformTiles(headTiles, tile::BLASTER_SKIN); headTiles[5] = tile::BLASTER_FACE;
            pushTexturedBox(dynVerts_, dynIndices_, sroot * Mat4::translate({0.f, 0.84f, 0.f}), Vec3(0.22f, 0.36f, 0.14f), bodyTiles, br);
            pushTexturedBox(dynVerts_, dynIndices_, sroot * Mat4::translate({0.f, 1.44f, 0.f}), Vec3(0.23f, 0.23f, 0.23f), headTiles, br);
            const float lx[4] = {-0.14f, 0.14f, -0.14f, 0.14f};
            const float lz[4] = {-0.16f, -0.16f, 0.16f, 0.16f};
            for (int l = 0; l < 4; l++) {
                Mat4 lxf = sroot * Mat4::translate({lx[l], 0.46f, lz[l]}) *
                           Mat4::rotateX(swing * ((l & 1) ? 1.f : -1.f)) * Mat4::translate({0.f, -0.23f, 0.f});
                pushTexturedBox(dynVerts_, dynIndices_, lxf, Vec3(0.10f, 0.23f, 0.10f), bodyTiles, br);
            }
        } else {
            // Humanoid mobs: Ghoul & Skeleton
            bool skel = (e.kind == EntityKind::Skeleton);
            int skin = skel ? tile::SKELETON_BONE : tile::GHOUL_SKIN;
            int face = skel ? tile::SKELETON_FACE : tile::GHOUL_FACE;
            int shirt = skel ? tile::SKELETON_BONE : tile::GHOUL_SHIRT;
            int pants = skel ? tile::SKELETON_BONE : tile::GHOUL_PANTS;

            fillUniformTiles(headTiles, skin); headTiles[5] = face;
            fillUniformTiles(bodyTiles, shirt);
            fillUniformTiles(limbTiles, pants);
            int armTiles[6]; fillUniformTiles(armTiles, skin);

            float limbW = skel ? 0.07f : 0.11f;
            pushTexturedBox(dynVerts_, dynIndices_, root * Mat4::translate({0.f, 1.05f, 0.f}), Vec3(0.23f, 0.34f, 0.12f), bodyTiles, br);
            pushTexturedBox(dynVerts_, dynIndices_, root * Mat4::translate({0.f, 1.62f, 0.f}), Vec3(0.22f, 0.22f, 0.22f), headTiles, br);

            for (int side = -1; side <= 1; side += 2) {
                Mat4 legXf = root * Mat4::translate({side * 0.12f, 0.70f, 0.f}) *
                             Mat4::rotateX(swing * (float)side) * Mat4::translate({0.f, -0.35f, 0.f});
                pushTexturedBox(dynVerts_, dynIndices_, legXf, Vec3(limbW, 0.35f, limbW), limbTiles, br);

                // Ghoul holds arms forward menacingly!
                float armPitch = skel ? (-swing * (float)side) : (1.35f + 0.1f * std::sin(e.age * 3.f));
                Mat4 armXf = root * Mat4::translate({side * 0.34f, 1.34f, 0.f}) *
                             Mat4::rotateX(armPitch) * Mat4::translate({0.f, -0.32f, 0.f});
                pushTexturedBox(dynVerts_, dynIndices_, armXf, Vec3(limbW, 0.33f, limbW), armTiles, br);
            }
        }

        Vec4 flash{1.f, 1.f, 1.f, 0.f};
        if (e.hurtTimer > 0.f) {
            flash = {1.f, 0.22f, 0.18f, 0.58f};
        } else if (e.kind == EntityKind::Blaster && e.fuseTimer > 0.f) {
            float pulse = (std::sin(e.fuseTimer * 24.f) > 0.f) ? 0.72f : 0.15f;
            flash = {1.f, 1.f, 1.f, pulse};
        }
        flushDynamicBatch(vp, true, flash);
    }
}

void WorldRenderer::renderSelectionAndCracks(const World& world, const Player& player, const Mat4& vp) {
    (void)world;
    if (!player.targetHit.hit) return;
    IVec3 bp = player.targetHit.blockPos;
    const float pad = 0.004f;
    Vec3 mn((float)bp.x - pad, (float)bp.y - pad, (float)bp.z - pad);
    Vec3 mx((float)(bp.x + 1) + pad, (float)(bp.y + 1) + pad, (float)(bp.z + 1) + pad);

    // Thin dark wireframe edges built as 12 slim quads so glLineWidth limits (>1.0 unsupported on many Android GPUs) never fail!
    dynVerts_.clear();
    dynIndices_.clear();
    const float t = 0.012f;
    auto bar = [&](Vec3 a, Vec3 b) {
        int tiles[6] = {0, 0, 0, 0, 0, 0};
        Vec3 c = (a + b) * 0.5f;
        Vec3 he = Vec3(std::max(t, std::fabs(b.x - a.x) * 0.5f),
                       std::max(t, std::fabs(b.y - a.y) * 0.5f),
                       std::max(t, std::fabs(b.z - a.z) * 0.5f));
        pushTexturedBox(dynVerts_, dynIndices_, Mat4::translate(c), he, tiles, 0.08f);
    };
    bar({mn.x, mn.y, mn.z}, {mx.x, mn.y, mn.z});
    bar({mn.x, mx.y, mn.z}, {mx.x, mx.y, mn.z});
    bar({mn.x, mn.y, mx.z}, {mx.x, mn.y, mx.z});
    bar({mn.x, mx.y, mx.z}, {mx.x, mx.y, mx.z});
    bar({mn.x, mn.y, mn.z}, {mn.x, mx.y, mn.z});
    bar({mx.x, mn.y, mn.z}, {mx.x, mx.y, mn.z});
    bar({mn.x, mn.y, mx.z}, {mn.x, mx.y, mx.z});
    bar({mx.x, mn.y, mx.z}, {mx.x, mx.y, mx.z});
    bar({mn.x, mn.y, mn.z}, {mn.x, mn.y, mx.z});
    bar({mx.x, mn.y, mn.z}, {mx.x, mn.y, mx.z});
    bar({mn.x, mx.y, mn.z}, {mn.x, mx.y, mx.z});
    bar({mx.x, mx.y, mn.z}, {mx.x, mx.y, mx.z});
    for (auto& v : dynVerts_) { v.r = 18; v.g = 20; v.b = 24; v.a = 195; }

    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glEnable(GL_CULL_FACE);
    flushDynamicBatch(vp, false);

    // 10-stage mining crack overlay!
    if (player.miningProgress > 0.01f && player.miningBlock == bp) {
        int stage = std::clamp((int)(player.miningProgress * 10.f), 0, 9);
        int crackTiles[6];
        fillUniformTiles(crackTiles, tile::DESTROY_0 + stage);
        dynVerts_.clear();
        dynIndices_.clear();
        pushTexturedBox(dynVerts_, dynIndices_,
                        Mat4::translate({bp.x + 0.5f, bp.y + 0.5f, bp.z + 0.5f}),
                        Vec3(0.503f, 0.503f, 0.503f), crackTiles, 1.0f);
        flushDynamicBatch(vp, true);
    }
}

void WorldRenderer::renderFirstPersonHand(const World& world, const Player& player, float aspect) {
    if (player.dead) return;
    glClear(GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_CULL_FACE);
    glDisable(GL_BLEND);

    Mat4 proj = Mat4::perspective(56.f * (PI / 180.f), std::max(0.2f, aspect), 0.04f, 6.f);
    float sw = std::sin(std::sqrt(1.f - player.swingTimer) * PI);
    if (player.swingTimer <= 0.f) sw = 0.f;
    float bobX = std::cos(player.walkBobPhase) * 0.025f * player.walkBobAmount;
    float bobY = -std::fabs(std::sin(player.walkBobPhase)) * 0.025f * player.walkBobAmount;

    float br = world.sampleBrightness(ifloor(player.camera.position.x),
                                      ifloor(player.camera.position.y),
                                      ifloor(player.camera.position.z));

    dynVerts_.clear();
    dynIndices_.clear();
    const ItemStack& held = player.inventory.heldItem();

    if (held.empty()) {
        // Bare smith forearm.
        int armTiles[6];
        fillUniformTiles(armTiles, tile::PLAYER_SKIN);
        armTiles[2] = tile::PLAYER_SHIRT;
        Mat4 xf = Mat4::translate({0.48f + bobX - sw * 0.16f, -0.44f + bobY + sw * 0.10f, -0.68f - sw * 0.12f}) *
                  Mat4::rotateY(-0.45f + sw * 0.35f) *
                  Mat4::rotateX(0.65f - sw * 0.85f);
        pushTexturedBox(dynVerts_, dynIndices_, xf, Vec3(0.11f, 0.30f, 0.11f), armTiles, br);
    } else {
        const ItemDef& def = Items::get(held.id);
        int tiles[6];
        if (def.isBlock && Blocks::get(def.blockId).shape == BlockShape::Cube) {
            const BlockDef& bd = Blocks::get(def.blockId);
            for (int i = 0; i < 6; i++) tiles[i] = bd.tiles[i];
            Mat4 xf = Mat4::translate({0.46f + bobX - sw * 0.14f, -0.38f + bobY + sw * 0.08f, -0.74f - sw * 0.10f}) *
                      Mat4::rotateY(0.68f + sw * 0.3f) *
                      Mat4::rotateX(0.18f - sw * 0.7f);
            pushTexturedBox(dynVerts_, dynIndices_, xf, Vec3(0.18f, 0.18f, 0.18f), tiles, br);
        } else {
            fillUniformTiles(tiles, def.iconTile);
            Mat4 xf = Mat4::translate({0.45f + bobX - sw * 0.18f, -0.36f + bobY + sw * 0.08f, -0.68f - sw * 0.12f}) *
                      Mat4::rotateY(-1.35f + sw * 0.4f) *
                      Mat4::rotateZ(-0.25f - sw * 0.9f);
            pushTexturedBox(dynVerts_, dynIndices_, xf, Vec3(0.22f, 0.22f, 0.025f), tiles, br);
        }
    }
    flushDynamicBatch(proj, true);
}

void WorldRenderer::renderWorld(const World& world,
                                const Player& player,
                                const EntityManager& entities,
                                ParticleSystem& particles,
                                int viewportW,
                                int viewportH,
                                int renderDistChunks,
                                bool drawFirstPersonHand) {
    elapsedTime_ += 1.f / 60.f;
    stats_ = RenderStats{};

    glViewport(0, 0, std::max(1, viewportW), std::max(1, viewportH));
    float aspect = (float)std::max(1, viewportW) / (float)std::max(1, viewportH);

    Camera cam = player.camera;
    cam.farPlane = std::max(96.f, (renderDistChunks + 1.5f) * CHUNK_W * 1.45f);
    Mat4 proj = cam.projMatrix(aspect);
    Mat4 view = cam.viewMatrix();
    Mat4 vp = proj * view;
    Frustum frustum;
    frustum.extract(vp);

    Vec3 fogCol = world.skyHorizonColor();
    float fogStart = std::max(24.f, (renderDistChunks - 1.2f) * CHUNK_W);
    float fogEnd   = std::max(44.f, (renderDistChunks + 0.6f) * CHUNK_W);
    if (player.headInWater) {
        fogCol = Vec3(0.06f, 0.24f, 0.46f) * std::max(0.35f, world.daylightFactor());
        fogStart = 2.0f;
        fogEnd = 22.0f;
    }

    glClearColor(fogCol.x, fogCol.y, fogCol.z, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    // 1. Sky dome, stars, sun & moon (skipped if deep underwater).
    if (!player.headInWater) {
        renderSky(world, cam, proj);
    }

    // 2. Collect visible chunks via view frustum + distance culling.
    struct VisibleChunk {
        const Chunk* ch;
        float distSq;
    };
    std::vector<VisibleChunk> visible;
    visible.reserve(world.chunks().size());
    float maxDistSq = ((renderDistChunks + 0.75f) * CHUNK_W) * ((renderDistChunks + 0.75f) * CHUNK_W);

    for (const auto& kv : world.chunks()) {
        const Chunk& ch = *kv.second;
        if (ch.gpuSlot == 0 || ch.gpuSlot >= slots_.size() || !slots_[ch.gpuSlot].inUse) continue;
        Vec3 mn((float)(ch.cx * CHUNK_W), (float)ch.minSolidY, (float)(ch.cz * CHUNK_D));
        Vec3 mx(mn.x + CHUNK_W, (float)(ch.maxSolidY + 1), mn.z + CHUNK_D);
        float cxMid = mn.x + CHUNK_W * 0.5f - cam.position.x;
        float czMid = mn.z + CHUNK_D * 0.5f - cam.position.z;
        float d2 = cxMid * cxMid + czMid * czMid;
        if (d2 > maxDistSq) { stats_.culledChunks++; continue; }
        if (!frustum.boxVisible(mn, mx)) { stats_.culledChunks++; continue; }
        visible.push_back({&ch, d2});
    }
    stats_.visibleChunks = (int)visible.size();

    // Sort front-to-back for opaque early-Z efficiency.
    std::sort(visible.begin(), visible.end(), [](const VisibleChunk& a, const VisibleChunk& b) {
        return a.distSq < b.distSq;
    });

    // Common chunk shader setup.
    chunkShader_.use();
    atlas_.bind(0);
    chunkShader_.setInt(chunkShader_.uniform("uAtlas"), 0);
    chunkShader_.setMat4(chunkShader_.uniform("uVP"), vp);
    chunkShader_.setVec3(chunkShader_.uniform("uCameraPos"), cam.position);
    chunkShader_.setFloat(chunkShader_.uniform("uDaylight"), world.daylightFactor());
    float dl = world.daylightFactor();
    Vec3 skyTint = lerp(Vec3(0.58f, 0.68f, 1.0f), Vec3(1.0f, 0.99f, 0.96f), (dl - 0.16f) / 0.84f);
    chunkShader_.setVec3(chunkShader_.uniform("uSkyTint"), skyTint);
    chunkShader_.setVec3(chunkShader_.uniform("uFogColor"), fogCol);
    chunkShader_.setFloat(chunkShader_.uniform("uFogStart"), fogStart);
    chunkShader_.setFloat(chunkShader_.uniform("uFogEnd"), fogEnd);
    chunkShader_.setFloat(chunkShader_.uniform("uTime"), elapsedTime_);

    GLint uOrigin = chunkShader_.uniform("uChunkOrigin");
    GLint uCutoff = chunkShader_.uniform("uAlphaCutoff");
    GLint aPos    = chunkShader_.attrib("aPos");
    GLint aUV     = chunkShader_.attrib("aLocalUV");
    GLint aData   = chunkShader_.attrib("aData");

    auto drawChunkPass = [&](int passIdx, bool backToFront) {
        if (aPos >= 0)  glEnableVertexAttribArray(aPos);
        if (aUV >= 0)   glEnableVertexAttribArray(aUV);
        if (aData >= 0) glEnableVertexAttribArray(aData);

        size_t n = visible.size();
        for (size_t idx = 0; idx < n; idx++) {
            const Chunk& ch = *visible[backToFront ? (n - 1 - idx) : idx].ch;
            const auto& subs = slots_[ch.gpuSlot].sub[passIdx];
            if (subs.empty()) continue;
            chunkShader_.setVec3(uOrigin, Vec3((float)(ch.cx * CHUNK_W), 0.f, (float)(ch.cz * CHUNK_D)));
            for (const SubBuffer& sb : subs) {
                glBindBuffer(GL_ARRAY_BUFFER, sb.vbo);
                glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, sb.ibo);
                if (aPos >= 0)  glVertexAttribPointer(aPos,  3, GL_FLOAT, GL_FALSE, sizeof(ChunkVertex), (const void*)0);
                if (aUV >= 0)   glVertexAttribPointer(aUV,   2, GL_FLOAT, GL_FALSE, sizeof(ChunkVertex), (const void*)12);
                if (aData >= 0) glVertexAttribPointer(aData, 4, GL_UNSIGNED_BYTE, GL_FALSE, sizeof(ChunkVertex), (const void*)20);
                // Note: aData.x is tile (0..255 unnormalized!); sky/blk/shade need 0..1 -> let's normalize y,z,w or divide in shader!
                glDrawElements(GL_TRIANGLES, sb.indexCount, sb.indexType, nullptr);
                stats_.drawCalls++;
                stats_.triangles += sb.indexCount / 3;
            }
        }

        if (aPos >= 0)  glDisableVertexAttribArray(aPos);
        if (aUV >= 0)   glDisableVertexAttribArray(aUV);
        if (aData >= 0) glDisableVertexAttribArray(aData);
    };

    // 3. Opaque terrain pass.
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glDisable(GL_BLEND);
    chunkShader_.setFloat(uCutoff, -0.1f);
    drawChunkPass((int)RenderPass::Opaque, false);

    // 4. Cutout pass (leaves, flowers, tall grass, torches, glass).
    glDisable(GL_CULL_FACE);
    chunkShader_.setFloat(uCutoff, 0.45f);
    drawChunkPass((int)RenderPass::Cutout, false);

    // 5. Drifting 3D clouds.
    if (!player.headInWater) {
        renderClouds(world, cam, vp);
    }

    // 6. Entities & shadows + target block wireframe & breaking cracks.
    renderEntities(world, cam, vp, entities);
    renderSelectionAndCracks(world, player, vp);

    // 7. Translucent pass (water & ice), sorted back-to-front!
    chunkShader_.use();
    atlas_.bind(0);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDisable(GL_CULL_FACE);
    glDepthMask(GL_FALSE);
    chunkShader_.setFloat(uCutoff, 0.05f);
    drawChunkPass((int)RenderPass::Translucent, true);
    glDepthMask(GL_TRUE);

    // 8. 3D Particles.
    atlas_.bind(0);
    particles.render(entityShader_, cam, vp);
    if (particles.aliveCount() > 0) stats_.drawCalls++;

    // 9. First-person arm / held block / tool.
    if (drawFirstPersonHand) {
        renderFirstPersonHand(world, player, aspect);
    }
}

}  // namespace forge
