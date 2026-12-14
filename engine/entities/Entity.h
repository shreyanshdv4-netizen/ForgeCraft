// Forge Engine - entity management (animals, hostile mobs, and dropped 3D items).
#pragma once
#include <cstdint>
#include <functional>
#include <vector>

#include "../audio/Audio.h"
#include "../core/Jobs.h"
#include "../core/Math.h"
#include "../inventory/Item.h"
#include "../world/World.h"

namespace forge {

class Player;

enum class EntityKind : uint8_t {
    DroppedItem = 0,
    // Passive animals
    Pig,
    Cow,
    Chicken,
    // Hostile mobs
    Ghoul,
    Crawler,
    Blaster,
    Skeleton
};

struct Entity {
    uint32_t id = 0;
    EntityKind kind = EntityKind::Pig;
    bool alive = false;

    Vec3 pos{0, 0, 0};     // feet center
    Vec3 vel{0, 0, 0};
    float yaw = 0.f;
    float targetYaw = 0.f;
    float pitch = 0.f;
    float halfWidth = 0.35f;
    float height = 1.4f;

    float health = 10.f;
    float maxHealth = 10.f;
    float hurtTimer = 0.f;      // red flash & invulnerability window
    float attackCooldown = 0.f;
    float aiTimer = 0.f;
    float soundTimer = 4.f;
    float walkPhase = 0.f;
    float age = 0.f;
    float fuseTimer = 0.f;      // Blaster pre-explosion hiss countdown (0 = inactive)
    bool onGround = false;
    bool inWater = false;
    bool fleeing = false;

    // For DroppedItem
    ItemStack item;
    float pickupDelay = 0.45f;

    AABB bounds() const {
        return AABB(Vec3(pos.x - halfWidth, pos.y, pos.z - halfWidth),
                    Vec3(pos.x + halfWidth, pos.y + height, pos.z + halfWidth));
    }
    bool isHostile() const {
        return kind == EntityKind::Ghoul || kind == EntityKind::Crawler ||
               kind == EntityKind::Blaster || kind == EntityKind::Skeleton;
    }
    bool isAnimal() const {
        return kind == EntityKind::Pig || kind == EntityKind::Cow || kind == EntityKind::Chicken;
    }
};

struct ExplosionEvent {
    Vec3 center;
    float radius = 3.0f;
};

class EntityManager {
public:
    static constexpr size_t kMaxEntities = 128;
    using ExplosionCallback = std::function<void(const Vec3&, float)>;

    EntityManager();

    void clear();

    Entity* spawnMob(EntityKind kind, const Vec3& pos);
    Entity* spawnDrop(const Vec3& pos, const ItemStack& stack, const Vec3& initialVel = Vec3(0, 3.2f, 0));

    void update(World& world, Player& player, AudioEngine* audio, float dt,
                const ExplosionCallback& onExplosion = nullptr);

    // Ray-AABB hit test against living mobs (ignores DroppedItem), returning closest hit within `maxDist`.
    Entity* raycastMob(const Vec3& origin, const Vec3& dir, float maxDist, float* outDist = nullptr);

    bool damageEntity(Entity& e, float amount, const Vec3& knockDir, World& world, AudioEngine* audio);

    template <typename F>
    void forEach(F&& fn) { pool_.forEach(fn); }

    std::vector<const Entity*> activeList() const;
    size_t aliveCount() const { return pool_.aliveCount(); }

private:
    void tryNaturalSpawning(World& world, const Player& player);
    void updateDroppedItem(Entity& e, World& world, Player& player, AudioEngine* audio, float dt);
    void updateMob(Entity& e, World& world, Player& player, AudioEngine* audio, float dt,
                   const ExplosionCallback& onExplosion);
    void dropMobLoot(const Entity& e, World& world);

    mutable ObjectPool<Entity> pool_;
    uint32_t nextId_ = 1;
    Rng rng_{0xF026EC2AF7ULL};
    float spawnTick_ = 1.5f;
};

}  // namespace forge
