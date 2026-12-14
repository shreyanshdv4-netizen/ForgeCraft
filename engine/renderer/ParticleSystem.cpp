#include "ParticleSystem.h"

#include <algorithm>
#include <cmath>

#include "AtlasTiles.h"

namespace forge {

ParticleSystem::ParticleSystem() : pool_(kMaxParticles) {}

ParticleSystem::~ParticleSystem() { destroyGL(); }

void ParticleSystem::initGL() {
    destroyGL();
    glGenBuffers(1, &vbo_);
    glGenBuffers(1, &ibo_);
}

void ParticleSystem::destroyGL() {
    if (vbo_) { glDeleteBuffers(1, &vbo_); vbo_ = 0; }
    if (ibo_) { glDeleteBuffers(1, &ibo_); ibo_ = 0; }
    vboCap_ = iboCap_ = 0;
}

void ParticleSystem::clear() { pool_.clear(); }

static void subTileUV(uint8_t tileIdx, Rng& rng, float& u0, float& v0, float& u1, float& v1) {
    float tx = (float)(tileIdx % ATLAS_TILES_PER_ROW);
    float ty = (float)(tileIdx / ATLAS_TILES_PER_ROW);
    float sx = rng.range(0.05f, 0.70f);
    float sy = rng.range(0.05f, 0.70f);
    u0 = (tx + sx) / 16.0f;
    v0 = (ty + sy) / 16.0f;
    u1 = (tx + sx + 0.25f) / 16.0f;
    v1 = (ty + sy + 0.25f) / 16.0f;
}

void ParticleSystem::spawnBlockBreak(const World& world, const IVec3& bp, BlockId blk) {
    if (blk == block::AIR) return;
    uint8_t t = Blocks::get(blk).tiles[0];
    float br = world.sampleBrightness(bp.x, bp.y, bp.z);
    for (int i = 0; i < 22; i++) {
        Particle* p = pool_.acquire();
        if (!p) break;
        Vec3 off(rng_.range(0.15f, 0.85f), rng_.range(0.15f, 0.85f), rng_.range(0.15f, 0.85f));
        p->pos = Vec3((float)bp.x, (float)bp.y, (float)bp.z) + off;
        Vec3 d = (off - Vec3(0.5f, 0.5f, 0.5f)) * 4.5f;
        p->vel = Vec3(d.x + rng_.range(-1.2f, 1.2f), d.y + rng_.range(1.2f, 3.6f), d.z + rng_.range(-1.2f, 1.2f));
        subTileUV(t, rng_, p->u0, p->v0, p->u1, p->v1);
        p->r = p->g = p->b = br;
        p->a = 1.f;
        p->size = rng_.range(0.07f, 0.14f);
        p->maxLife = rng_.range(0.35f, 0.78f);
        p->life = 0.f;
        p->gravity = 19.f;
    }
}

void ParticleSystem::spawnBlockHit(const World& world, const IVec3& bp, const IVec3& normal, BlockId blk) {
    if (blk == block::AIR) return;
    uint8_t t = Blocks::get(blk).tiles[2];
    float br = world.sampleBrightness(bp.x + normal.x, bp.y + normal.y, bp.z + normal.z);
    for (int i = 0; i < 3; i++) {
        Particle* p = pool_.acquire();
        if (!p) break;
        p->pos = Vec3(bp.x + 0.5f + normal.x * 0.54f + rng_.range(-0.3f, 0.3f) * (1 - std::abs(normal.x)),
                      bp.y + 0.5f + normal.y * 0.54f + rng_.range(-0.3f, 0.3f) * (1 - std::abs(normal.y)),
                      bp.z + 0.5f + normal.z * 0.54f + rng_.range(-0.3f, 0.3f) * (1 - std::abs(normal.z)));
        p->vel = Vec3(normal.x * 1.8f + rng_.range(-0.9f, 0.9f),
                      normal.y * 1.8f + rng_.range(0.5f, 2.0f),
                      normal.z * 1.8f + rng_.range(-0.9f, 0.9f));
        subTileUV(t, rng_, p->u0, p->v0, p->u1, p->v1);
        p->r = p->g = p->b = br;
        p->a = 1.f;
        p->size = rng_.range(0.05f, 0.10f);
        p->maxLife = rng_.range(0.22f, 0.45f);
        p->life = 0.f;
        p->gravity = 18.f;
    }
}

void ParticleSystem::spawnExplosion(const Vec3& center, float radius) {
    for (int i = 0; i < 48; i++) {
        Particle* p = pool_.acquire();
        if (!p) break;
        bool spark = (i % 3 == 0);
        uint8_t tl = spark ? tile::PARTICLE_SPARK : tile::PARTICLE_SMOKE;
        float tx = (float)(tl % 16), ty = (float)(tl / 16);
        p->u0 = tx / 16.f; p->v0 = ty / 16.f;
        p->u1 = (tx + 1.f) / 16.f; p->v1 = (ty + 1.f) / 16.f;
        Vec3 dir(rng_.range(-1.f, 1.f), rng_.range(-0.4f, 1.1f), rng_.range(-1.f, 1.f));
        if (dir.lengthSq() > 1e-4f) dir = dir.normalized();
        p->pos = center + dir * rng_.range(0.1f, radius * 0.45f);
        p->vel = dir * rng_.range(2.5f, 8.5f);
        p->r = 1.f; p->g = spark ? 0.9f : 0.85f; p->b = spark ? 0.5f : 0.85f; p->a = 0.95f;
        p->size = spark ? rng_.range(0.12f, 0.22f) : rng_.range(0.26f, 0.48f);
        p->maxLife = rng_.range(0.5f, 1.25f);
        p->life = 0.f;
        p->gravity = spark ? 12.f : -1.8f;
    }
}

void ParticleSystem::update(const World& world, float dt) {
    pool_.forEach([&](Particle& p) {
        p.life += dt;
        p.vel.y -= p.gravity * dt;
        Vec3 next = p.pos + p.vel * dt;
        if (Blocks::isSolid(world.getBlock(ifloor(next.x), ifloor(next.y), ifloor(next.z)))) {
            p.vel.y = 0.f;
            p.vel.x *= 0.65f;
            p.vel.z *= 0.65f;
        } else {
            p.pos = next;
        }
    });
    pool_.releaseIf([](const Particle& p) { return p.life >= p.maxLife; });
}

void ParticleSystem::render(const ShaderProgram& sh, const Camera& cam, const Mat4& vp) {
    if (pool_.aliveCount() == 0 || !vbo_ || !ibo_) return;

    verts_.clear();
    indices_.clear();
    Vec3 right = cam.right();
    Vec3 up = cam.up();

    pool_.forEach([&](const Particle& p) {
        if (verts_.size() + 4 >= 65500) return;
        float fade = clampf(1.f - (p.life / p.maxLife) * 0.5f, 0.f, 1.f);
        uint8_t r = (uint8_t)clampf(p.r * 255.f, 0.f, 255.f);
        uint8_t g = (uint8_t)clampf(p.g * 255.f, 0.f, 255.f);
        uint8_t b = (uint8_t)clampf(p.b * 255.f, 0.f, 255.f);
        uint8_t a = (uint8_t)clampf(p.a * fade * 255.f, 0.f, 255.f);

        Vec3 rx = right * p.size;
        Vec3 uy = up * p.size;
        Vec3 p0 = p.pos - rx + uy;
        Vec3 p1 = p.pos - rx - uy;
        Vec3 p2 = p.pos + rx - uy;
        Vec3 p3 = p.pos + rx + uy;

        uint16_t base = (uint16_t)verts_.size();
        verts_.push_back({p0.x, p0.y, p0.z, p.u0, p.v0, r, g, b, a});
        verts_.push_back({p1.x, p1.y, p1.z, p.u0, p.v1, r, g, b, a});
        verts_.push_back({p2.x, p2.y, p2.z, p.u1, p.v1, r, g, b, a});
        verts_.push_back({p3.x, p3.y, p3.z, p.u1, p.v0, r, g, b, a});
        indices_.push_back(base + 0); indices_.push_back(base + 1); indices_.push_back(base + 2);
        indices_.push_back(base + 0); indices_.push_back(base + 2); indices_.push_back(base + 3);
    });

    if (indices_.empty()) return;

    sh.use();
    sh.setMat4(sh.uniform("uMVP"), vp);
    sh.setFloat(sh.uniform("uUseTex"), 1.0f);
    sh.setVec4(sh.uniform("uFlashColor"), 1.f, 1.f, 1.f, 0.f);

    size_t vBytes = verts_.size() * sizeof(LitVert3D);
    size_t iBytes = indices_.size() * sizeof(uint16_t);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    if (vBytes > vboCap_) {
        vboCap_ = std::max(vBytes * 2, (size_t)65536);
        glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)vboCap_, nullptr, GL_DYNAMIC_DRAW);
    }
    glBufferSubData(GL_ARRAY_BUFFER, 0, (GLsizeiptr)vBytes, verts_.data());

    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibo_);
    if (iBytes > iboCap_) {
        iboCap_ = std::max(iBytes * 2, (size_t)32768);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)iboCap_, nullptr, GL_DYNAMIC_DRAW);
    }
    glBufferSubData(GL_ELEMENT_ARRAY_BUFFER, 0, (GLsizeiptr)iBytes, indices_.data());

    GLint aPos = sh.attrib("aPos");
    GLint aUV  = sh.attrib("aUV");
    GLint aCol = sh.attrib("aColor");
    if (aPos >= 0) { glEnableVertexAttribArray(aPos); glVertexAttribPointer(aPos, 3, GL_FLOAT, GL_FALSE, sizeof(LitVert3D), (const void*)0); }
    if (aUV >= 0)  { glEnableVertexAttribArray(aUV);  glVertexAttribPointer(aUV,  2, GL_FLOAT, GL_FALSE, sizeof(LitVert3D), (const void*)12); }
    if (aCol >= 0) { glEnableVertexAttribArray(aCol); glVertexAttribPointer(aCol, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(LitVert3D), (const void*)20); }

    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDisable(GL_CULL_FACE);
    glDepthMask(GL_FALSE);
    glDrawElements(GL_TRIANGLES, (GLsizei)indices_.size(), GL_UNSIGNED_SHORT, nullptr);
    glDepthMask(GL_TRUE);

    if (aPos >= 0) glDisableVertexAttribArray(aPos);
    if (aUV >= 0)  glDisableVertexAttribArray(aUV);
    if (aCol >= 0) glDisableVertexAttribArray(aCol);
}

}  // namespace forge
