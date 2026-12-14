// Forge Engine - player controller (Survival & Creative modes, movement, mining, building, combat).
#pragma once
#include <cstdint>

#include "../audio/Audio.h"
#include "../core/Math.h"
#include "../inventory/Inventory.h"
#include "../renderer/Camera.h"
#include "../world/World.h"

namespace forge {

class EntityManager;

enum class GameMode : uint8_t {
    Survival = 0,
    Creative = 1
};

struct PlayerInputState {
    float moveForward = 0.f;   // -1..+1
    float moveStrafe = 0.f;    // -1..+1
    float lookYawDelta = 0.f;  // radians this frame
    float lookPitchDelta = 0.f;
    bool jumpHeld = false;
    bool jumpPressed = false;
    bool sneakHeld = false;
    bool sprintHeld = false;
    bool flyTogglePressed = false;
    bool mineHeld = false;
    bool attackPressed = false;
    bool placePressed = false;
};

struct BlockBreakEvent {
    bool occurred = false;
    IVec3 pos{0, 0, 0};
    BlockId block = block::AIR;
};

class Player {
public:
    static constexpr float kHalfWidth = 0.30f;
    static constexpr float kStandHeight = 1.80f;
    static constexpr float kSneakHeight = 1.50f;
    static constexpr float kStandEye = 1.62f;
    static constexpr float kSneakEye = 1.34f;
    static constexpr float kReach = 5.2f;

    Vec3 pos{0.5f, 70.f, 0.5f};   // feet position
    Vec3 vel{0.f, 0.f, 0.f};
    Vec3 spawnPos{0.5f, 70.f, 0.5f};
    Camera camera;
    Inventory inventory;
    GameMode mode = GameMode::Survival;

    // Survival vitals
    float health = 20.f;          // 0..20
    float maxHealth = 20.f;
    float hunger = 20.f;          // 0..20
    float saturation = 5.f;
    float airSupply = 10.f;       // 0..10 seconds underwater
    float hurtTimer = 0.f;
    bool dead = false;

    // Movement state
    bool onGround = false;
    bool inWater = false;
    bool headInWater = false;
    bool flying = false;
    bool sneaking = false;
    bool sprinting = false;

    // Mining & target block state
    RaycastHit targetHit;
    IVec3 miningBlock{0, -999, 0};
    float miningProgress = 0.f;   // 0..1
    float creativeDigCooldown = 0.f;
    float placeCooldown = 0.f;
    float swingTimer = 0.f;       // 0..1 first-person arm/tool swing
    float walkBobPhase = 0.f;
    float walkBobAmount = 0.f;

    Player();

    void resetForNewWorld(const Vec3& spawn, GameMode gm);
    void setGameMode(GameMode gm);
    void respawn(const World& world);

    AABB bounds() const;
    float currentEyeHeight() const { return sneaking ? kSneakEye : kStandEye; }

    // Advances physics, vitals, mining, placement, eating, and melee combat.
    BlockBreakEvent update(World& world,
                           EntityManager& entities,
                           AudioEngine* audio,
                           const PlayerInputState& in,
                           float dt);

    bool applyDamage(float amount, const Vec3& knockDir, AudioEngine* audio);
    bool tryEatHeldFood(AudioEngine* audio);
    float computeBreakTime(BlockId blk) const;

private:
    void playBlockSound(SoundType st, bool step, AudioEngine* audio, const Vec3& at);

    float fallStartY_ = 0.f;
    bool trackingFall_ = false;
    float stepDistAccum_ = 0.f;
    float regenTimer_ = 0.f;
    float starveTimer_ = 0.f;
    float drownTimer_ = 0.f;
    float cactusTimer_ = 0.f;
    float exhaustAccum_ = 0.f;
    Rng rng_{0x51A7E299ULL};
};

}  // namespace forge
