// Forge Engine - object-pooled 3D particle system (block debris, explosions, sparks, splashes).
#pragma once
#include <cstdint>
#include <vector>

#include "../core/Jobs.h"
#include "../core/Math.h"
#include "../voxel/Block.h"
#include "../world/World.h"
#include "Camera.h"
#include "Shader.h"

namespace forge {

struct Particle {
    Vec3 pos;
    Vec3 vel;
    float u0 = 0, v0 = 0, u1 = 1, v1 = 1;
    float r = 1, g = 1, b = 1, a = 1;
    float size = 0.12f;
    float life = 0.f;
    float maxLife = 1.f;
    float gravity = 18.f;
};

struct LitVert3D {
    float x, y, z;
    float u, v;
    uint8_t r, g, b, a;
};

class ParticleSystem {
public:
    static constexpr size_t kMaxParticles = 512;

    ParticleSystem();
    ~ParticleSystem();

    void initGL();
    void destroyGL();
    void clear();

    void spawnBlockBreak(const World& world, const IVec3& blockPos, BlockId blk);
    void spawnBlockHit(const World& world, const IVec3& blockPos, const IVec3& normal, BlockId blk);
    void spawnExplosion(const Vec3& center, float radius);

    void update(const World& world, float dt);
    void render(const ShaderProgram& entityShader, const Camera& cam, const Mat4& vp);

    size_t aliveCount() const { return pool_.aliveCount(); }

private:
    ObjectPool<Particle> pool_;
    Rng rng_{0x9182736455ULL};
    std::vector<LitVert3D> verts_;
    std::vector<uint16_t> indices_;
    GLuint vbo_ = 0;
    GLuint ibo_ = 0;
    size_t vboCap_ = 0;
    size_t iboCap_ = 0;
};

}  // namespace forge
