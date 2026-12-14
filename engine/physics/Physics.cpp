#include "Physics.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace forge {

static void collectSolidBoxes(const World& world, const AABB& region, std::vector<AABB>& out) {
    out.clear();
    int x0 = ifloor(region.min.x - 0.05f), x1 = ifloor(region.max.x + 0.05f);
    int y0 = ifloor(region.min.y - 0.05f), y1 = ifloor(region.max.y + 0.05f);
    int z0 = ifloor(region.min.z - 0.05f), z1 = ifloor(region.max.z + 0.05f);
    for (int y = y0; y <= y1; y++) {
        for (int z = z0; z <= z1; z++) {
            for (int x = x0; x <= x1; x++) {
                BlockId b = world.getBlock(x, y, z);
                if (Blocks::isSolid(b)) {
                    out.emplace_back(Vec3((float)x, (float)y, (float)z),
                                     Vec3((float)(x + 1), (float)(y + 1), (float)(z + 1)));
                }
            }
        }
    }
}

bool Physics::overlapsSolidWorld(const World& world, const AABB& box) {
    AABB shrunk(box.min + Vec3(0.001f, 0.001f, 0.001f), box.max - Vec3(0.001f, 0.001f, 0.001f));
    int x0 = ifloor(shrunk.min.x), x1 = ifloor(shrunk.max.x);
    int y0 = ifloor(shrunk.min.y), y1 = ifloor(shrunk.max.y);
    int z0 = ifloor(shrunk.min.z), z1 = ifloor(shrunk.max.z);
    for (int y = y0; y <= y1; y++)
        for (int z = z0; z <= z1; z++)
            for (int x = x0; x <= x1; x++)
                if (Blocks::isSolid(world.getBlock(x, y, z))) return true;
    return false;
}

static float sweepAxis(int axis, float delta, AABB& box, const std::vector<AABB>& solids) {
    const float eps = 1e-4f;
    for (const AABB& s : solids) {
        int a1 = (axis + 1) % 3, a2 = (axis + 2) % 3;
        if (box.max[a1] <= s.min[a1] + eps || box.min[a1] >= s.max[a1] - eps) continue;
        if (box.max[a2] <= s.min[a2] + eps || box.min[a2] >= s.max[a2] - eps) continue;
        if (delta > 0.f && box.max[axis] <= s.min[axis] + eps) {
            float allowed = s.min[axis] - box.max[axis];
            if (allowed < delta) delta = std::max(0.f, allowed);
        } else if (delta < 0.f && box.min[axis] >= s.max[axis] - eps) {
            float allowed = s.max[axis] - box.min[axis];
            if (allowed > delta) delta = std::min(0.f, allowed);
        }
    }
    box.min[axis] += delta;
    box.max[axis] += delta;
    return delta;
}

PhysicsMoveResult Physics::moveEntity(const World& world,
                                      Vec3& pos,
                                      Vec3& vel,
                                      float halfWidth,
                                      float height,
                                      float eyeHeight,
                                      float dt,
                                      bool sneakOnGround,
                                      bool autoStep) {
    PhysicsMoveResult res;
    Vec3 delta = vel * dt;
    // Clamp absurd single-frame displacement on lag spikes so player never tunnels through thin floors.
    delta.x = clampf(delta.x, -2.5f, 2.5f);
    delta.y = clampf(delta.y, -3.5f, 2.5f);
    delta.z = clampf(delta.z, -2.5f, 2.5f);

    // Sneak edge protection: prevent stepping off ledges while grounded.
    if (sneakOnGround) {
        auto hasSupport = [&](float nx, float nz) {
            AABB test(Vec3(nx - halfWidth, pos.y - 0.55f, nz - halfWidth),
                      Vec3(nx + halfWidth, pos.y - 0.02f, nz + halfWidth));
            return overlapsSolidWorld(world, test);
        };
        while (std::fabs(delta.x) > 0.001f && !hasSupport(pos.x + delta.x, pos.z)) {
            if (std::fabs(delta.x) < 0.03f) { delta.x = 0.f; vel.x = 0.f; }
            else delta.x += (delta.x > 0 ? -0.03f : 0.03f);
        }
        while (std::fabs(delta.z) > 0.001f && !hasSupport(pos.x + delta.x, pos.z + delta.z)) {
            if (std::fabs(delta.z) < 0.03f) { delta.z = 0.f; vel.z = 0.f; }
            else delta.z += (delta.z > 0 ? -0.03f : 0.03f);
        }
    }

    AABB box = makeEntityBox(pos, halfWidth, height);
    AABB query(Vec3(std::min(box.min.x, box.min.x + delta.x) - 0.5f,
                    std::min(box.min.y, box.min.y + delta.y) - 0.5f,
                    std::min(box.min.z, box.min.z + delta.z) - 0.5f),
               Vec3(std::max(box.max.x, box.max.x + delta.x) + 0.5f,
                    std::max(box.max.y, box.max.y + delta.y) + 1.2f,
                    std::max(box.max.z, box.max.z + delta.z) + 0.5f));

    std::vector<AABB> solids;
    solids.reserve(64);
    collectSolidBoxes(world, query, solids);

    float origDx = delta.x, origDy = delta.y, origDz = delta.z;
    AABB startBox = box;

    float dy = sweepAxis(1, origDy, box, solids);
    float dx = sweepAxis(0, origDx, box, solids);
    float dz = sweepAxis(2, origDz, box, solids);

    if (origDy < 0.f && std::fabs(dy - origDy) > 1e-5f) {
        res.onGround = true;
        vel.y = 0.f;
    } else if (origDy > 0.f && std::fabs(dy - origDy) > 1e-5f) {
        res.hitCeiling = true;
        vel.y = 0.f;
    }

    bool blockedX = std::fabs(dx - origDx) > 1e-5f;
    bool blockedZ = std::fabs(dz - origDz) > 1e-5f;

    // Optional 1-block auto-step for mobs (or smooth slab traversal).
    if (autoStep && res.onGround && (blockedX || blockedZ)) {
        AABB stepBox = startBox;
        float up = sweepAxis(1, 1.05f, stepBox, solids);
        if (up > 0.5f) {
            float sdx = sweepAxis(0, origDx, stepBox, solids);
            float sdz = sweepAxis(2, origDz, stepBox, solids);
            sweepAxis(1, -up, stepBox, solids);
            if (sdx * sdx + sdz * sdz > dx * dx + dz * dz + 1e-4f) {
                box = stepBox;
                blockedX = std::fabs(sdx - origDx) > 1e-5f;
                blockedZ = std::fabs(sdz - origDz) > 1e-5f;
            }
        }
    }

    if (blockedX) { vel.x = 0.f; res.hitHoriz = true; }
    if (blockedZ) { vel.z = 0.f; res.hitHoriz = true; }

    pos.x = (box.min.x + box.max.x) * 0.5f;
    pos.y = box.min.y;
    pos.z = (box.min.z + box.max.z) * 0.5f;

    // Water & cactus sensors.
    int x0 = ifloor(box.min.x - 0.04f), x1 = ifloor(box.max.x + 0.04f);
    int y0 = ifloor(box.min.y + 0.05f), y1 = ifloor(box.max.y - 0.05f);
    int z0 = ifloor(box.min.z - 0.04f), z1 = ifloor(box.max.z + 0.04f);
    for (int y = y0; y <= y1; y++) {
        for (int z = z0; z <= z1; z++) {
            for (int x = x0; x <= x1; x++) {
                BlockId b = world.getBlock(x, y, z);
                if (b == block::WATER) {
                    if (x >= ifloor(box.min.x + 0.05f) && x <= ifloor(box.max.x - 0.05f) &&
                        z >= ifloor(box.min.z + 0.05f) && z <= ifloor(box.max.z - 0.05f)) {
                        res.inWater = true;
                    }
                } else if (b == block::CACTUS) {
                    res.touchingCactus = true;
                }
            }
        }
    }

    float eyeY = pos.y + eyeHeight;
    BlockId headBlk = world.getBlock(ifloor(pos.x), ifloor(eyeY), ifloor(pos.z));
    if (headBlk == block::WATER) {
        // Water top surface is at y + 0.88 if air above
        float surf = ifloor(eyeY) + ((world.getBlock(ifloor(pos.x), ifloor(eyeY) + 1, ifloor(pos.z)) == block::WATER) ? 1.0f : 0.88f);
        res.headInWater = (eyeY < surf);
    }

    return res;
}

}  // namespace forge
