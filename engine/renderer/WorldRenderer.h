// Forge Engine - 3D world, sky, sun/moon, clouds, entity, block crack, particle & hand renderer.
#pragma once
#include <cstdint>
#include <vector>

#include "../core/Platform.h"
#include "../entities/Entity.h"
#include "../player/Player.h"
#include "../world/World.h"
#include "ParticleSystem.h"
#include "Shader.h"
#include "Texture.h"

namespace forge {

struct RenderStats {
    int visibleChunks = 0;
    int culledChunks = 0;
    int drawCalls = 0;
    int triangles = 0;
};

class WorldRenderer : public ChunkRenderSink {
public:
    WorldRenderer() = default;
    ~WorldRenderer() override;

    bool init(Platform& platform);
    void destroy();

    // ChunkRenderSink callbacks invoked by World on the GL thread:
    void onChunkMeshReady(Chunk& chunk, const ChunkMeshData& mesh) override;
    void onChunkUnloaded(Chunk& chunk) override;
    void clearAllChunkGPUMeshes();

    void renderWorld(const World& world,
                     const Player& player,
                     const EntityManager& entities,
                     ParticleSystem& particles,
                     int viewportW,
                     int viewportH,
                     int renderDistChunks,
                     bool drawFirstPersonHand = true);

    Texture2D& atlasTexture() { return atlas_; }
    const GLCaps& glCaps() const { return caps_; }
    const RenderStats& stats() const { return stats_; }

private:
    struct SubBuffer {
        GLuint vbo = 0;
        GLuint ibo = 0;
        GLsizei indexCount = 0;
        GLenum indexType = GL_UNSIGNED_SHORT;
    };
    struct ChunkGPUSlot {
        bool inUse = false;
        std::vector<SubBuffer> sub[3];  // per RenderPass
    };

    uint32_t allocSlot();
    void freeSlot(uint32_t slotId);
    void uploadPass(std::vector<SubBuffer>& dst,
                    const std::vector<ChunkVertex>& verts,
                    const std::vector<uint32_t>& indices);

    void renderSky(const World& world, const Camera& cam, const Mat4& proj);
    void renderClouds(const World& world, const Camera& cam, const Mat4& vp);
    void renderEntities(const World& world, const Camera& cam, const Mat4& vp, const EntityManager& entities);
    void renderSelectionAndCracks(const World& world, const Player& player, const Mat4& vp);
    void renderFirstPersonHand(const World& world, const Player& player, float aspect);

    void flushDynamicBatch(const Mat4& mvp, bool textured, Vec4 flash = {1, 1, 1, 0});

    GLCaps caps_;
    ShaderProgram chunkShader_;
    ShaderProgram entityShader_;
    Texture2D atlas_;
    GLuint dynVbo_ = 0;
    GLuint dynIbo_ = 0;
    size_t dynVboCap_ = 0;
    size_t dynIboCap_ = 0;

    std::vector<ChunkGPUSlot> slots_;
    std::vector<uint32_t> freeSlots_;

    std::vector<LitVert3D> dynVerts_;
    std::vector<uint16_t> dynIndices_;

    float elapsedTime_ = 0.f;
    RenderStats stats_;
};

}  // namespace forge
