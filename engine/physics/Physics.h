// Forge Engine - voxel physics, swept AABB collision, sneak edge clamping, and fluid detection.
#pragma once
#include "../core/Math.h"
#include "../world/World.h"

namespace forge {

struct PhysicsMoveResult {
    bool onGround = false;
    bool hitHoriz = false;
    bool hitCeiling = false;
    bool inWater = false;
    bool headInWater = false;
    bool touchingCactus = false;
};

class Physics {
public:
    static AABB makeEntityBox(const Vec3& feetPos, float halfWidth, float height) {
        return AABB(Vec3(feetPos.x - halfWidth, feetPos.y, feetPos.z - halfWidth),
                    Vec3(feetPos.x + halfWidth, feetPos.y + height, feetPos.z + halfWidth));
    }

    static bool overlapsSolidWorld(const World& world, const AABB& box);

    // Resolves `delta` motion for an entity with feet at `pos`, updating `pos` and `vel`.
    // When `sneakOnGround` is true, prevents walking off block ledges > 0.55m high.
    static PhysicsMoveResult moveEntity(const World& world,
                                        Vec3& pos,
                                        Vec3& vel,
                                        float halfWidth,
                                        float height,
                                        float eyeHeight,
                                        float dt,
                                        bool sneakOnGround = false,
                                        bool autoStep = false);
};

}  // namespace forge
