#include "Entity.h"

#include <algorithm>
#include <cmath>

#include "../physics/Physics.h"
#include "../player/Player.h"

namespace forge {

EntityManager::EntityManager() : pool_(kMaxEntities) {}

void EntityManager::clear() {
    pool_.clear();
}

static void configureMobStats(Entity& e) {
    switch (e.kind) {
        case EntityKind::Pig:
            e.halfWidth = 0.40f; e.height = 0.90f; e.maxHealth = 10.f; break;
        case EntityKind::Cow:
            e.halfWidth = 0.42f; e.height = 1.35f; e.maxHealth = 12.f; break;
        case EntityKind::Chicken:
            e.halfWidth = 0.24f; e.height = 0.70f; e.maxHealth = 4.f;  break;
        case EntityKind::Ghoul:
            e.halfWidth = 0.32f; e.height = 1.85f; e.maxHealth = 20.f; break;
        case EntityKind::Crawler:
            e.halfWidth = 0.52f; e.height = 0.85f; e.maxHealth = 16.f; break;
        case EntityKind::Blaster:
            e.halfWidth = 0.32f; e.height = 1.70f; e.maxHealth = 20.f; break;
        case EntityKind::Skeleton:
            e.halfWidth = 0.30f; e.height = 1.85f; e.maxHealth = 18.f; break;
        case EntityKind::DroppedItem:
            e.halfWidth = 0.16f; e.height = 0.32f; e.maxHealth = 5.f;  break;
    }
    e.health = e.maxHealth;
}

Entity* EntityManager::spawnMob(EntityKind kind, const Vec3& pos) {
    Entity* e = pool_.acquire();
    if (!e) return nullptr;
    e->id = nextId_++;
    e->kind = kind;
    e->alive = true;
    e->pos = pos;
    e->vel = Vec3(0, 0, 0);
    e->yaw = rng_.range(-PI, PI);
    e->targetYaw = e->yaw;
    e->aiTimer = rng_.range(0.5f, 2.5f);
    e->soundTimer = rng_.range(4.f, 11.f);
    configureMobStats(*e);
    return e;
}

Entity* EntityManager::spawnDrop(const Vec3& pos, const ItemStack& stack, const Vec3& initialVel) {
    if (stack.empty()) return nullptr;
    Entity* e = pool_.acquire();
    if (!e) return nullptr;
    e->id = nextId_++;
    e->kind = EntityKind::DroppedItem;
    e->alive = true;
    e->pos = pos;
    e->vel = initialVel;
    e->item = stack;
    e->pickupDelay = 0.38f;
    configureMobStats(*e);
    return e;
}

void EntityManager::tryNaturalSpawning(World& world, const Player& player) {
    int animalCount = 0, hostileCount = 0;
    pool_.forEach([&](const Entity& e) {
        if (!e.alive) return;
        if (e.isAnimal()) animalCount++;
        else if (e.isHostile()) hostileCount++;
    });

    const bool night = world.isNight();
    // Try 1 animal or 1 hostile spawn candidate around the player [16..38]m away.
    for (int attempt = 0; attempt < 3; attempt++) {
        float ang = rng_.range(0.f, 2.f * PI);
        float dist = rng_.range(16.f, 38.f);
        int wx = ifloor(player.pos.x + std::cos(ang) * dist);
        int wz = ifloor(player.pos.z + std::sin(ang) * dist);
        if (!world.findChunk(floorDiv(wx, CHUNK_W), floorDiv(wz, CHUNK_D))) continue;

        int sy = world.surfaceHeight(wx, wz);
        if (sy <= SEA_LEVEL || sy >= CHUNK_H - 4) continue;
        BlockId ground = world.getBlock(wx, sy, wz);
        if (!Blocks::isSolid(ground) || ground == block::CACTUS || ground == block::LEAVES) continue;
        if (Blocks::isSolid(world.getBlock(wx, sy + 1, wz)) ||
            Blocks::isSolid(world.getBlock(wx, sy + 2, wz))) continue;

        Vec3 sp(wx + 0.5f, (float)(sy + 1), wz + 0.5f);
        if (!night && animalCount < 14 && (ground == block::GRASS || ground == block::SNOWY_GRASS)) {
            int r = rng_.nextInt(3);
            EntityKind k = (r == 0) ? EntityKind::Pig : ((r == 1) ? EntityKind::Cow : EntityKind::Chicken);
            spawnMob(k, sp);
            break;
        } else if (night && hostileCount < 16 && world.getBlockLight(wx, sy + 1, wz) < 7) {
            int r = rng_.nextInt(4);
            EntityKind k = (r == 0) ? EntityKind::Ghoul
                         : ((r == 1) ? EntityKind::Crawler
                         : ((r == 2) ? EntityKind::Blaster : EntityKind::Skeleton));
            spawnMob(k, sp);
            break;
        }
    }
}

void EntityManager::updateDroppedItem(Entity& e, World& world, Player& player, AudioEngine* audio, float dt) {
    e.age += dt;
    if (e.age > 180.f) { e.alive = false; return; }
    if (e.pickupDelay > 0.f) e.pickupDelay = std::max(0.f, e.pickupDelay - dt);

    e.vel.y -= 20.f * dt;
    auto mv = Physics::moveEntity(world, e.pos, e.vel, e.halfWidth, e.height, 0.2f, dt, false, false);
    e.onGround = mv.onGround;
    if (mv.onGround) {
        e.vel.x *= std::max(0.f, 1.f - 10.f * dt);
        e.vel.z *= std::max(0.f, 1.f - 10.f * dt);
    }
    if (mv.inWater) {
        e.vel.y += 26.f * dt;
        e.vel.y = std::min(e.vel.y, 1.8f);
    }
    e.yaw += 1.8f * dt;

    // Magnetic pickup toward living player.
    if (!player.dead && e.pickupDelay <= 0.f) {
        Vec3 target = player.pos + Vec3(0.f, 0.85f, 0.f);
        Vec3 diff = target - (e.pos + Vec3(0.f, 0.16f, 0.f));
        float d2 = diff.lengthSq();
        if (d2 < 3.6f) {
            e.pos += diff.normalized() * (7.5f * dt);
        }
        if (d2 < 1.35f) {
            int rem = player.inventory.add(e.item.id, e.item.count, e.item.damage);
            if (rem < e.item.count) {
                if (audio) audio->play(SoundId::Pop, 0.6f, rng_.range(0.95f, 1.25f));
                if (rem <= 0) e.alive = false;
                else e.item.count = (uint8_t)rem;
            }
        }
    }
}

void EntityManager::updateMob(Entity& e, World& world, Player& player, AudioEngine* audio, float dt,
                              const ExplosionCallback& onExplosion) {
    e.age += dt;
    if (e.hurtTimer > 0.f) e.hurtTimer = std::max(0.f, e.hurtTimer - dt);
    if (e.attackCooldown > 0.f) e.attackCooldown = std::max(0.f, e.attackCooldown - dt);

    Vec3 toPlayer = player.pos - e.pos;
    float distSq = toPlayer.lengthSq();
    if (distSq > 72.f * 72.f) {
        e.alive = false;  // Despawn far mobs to keep pool fresh around player.
        return;
    }

    // Undead burn in bright daylight unless standing in water or shade.
    if ((e.kind == EntityKind::Ghoul || e.kind == EntityKind::Skeleton) &&
        !world.isNight() && !e.inWater &&
        world.getSkyLight(ifloor(e.pos.x), ifloor(e.pos.y + 1.f), ifloor(e.pos.z)) >= 13) {
        if (((int)(e.age * 2.f)) != ((int)((e.age - dt) * 2.f)) && e.hurtTimer <= 0.f) {
            damageEntity(e, 2.f, Vec3(0, 0, 0), world, audio);
            if (!e.alive) return;
        }
    }

    float moveSpeed = 0.f;
    bool chase = false;
    if (e.isHostile() && player.mode == GameMode::Survival && !player.dead && distSq < 22.f * 22.f) {
        chase = true;
    }

    if (chase) {
        float dist = std::sqrt(std::max(1e-5f, distSq));
        e.targetYaw = std::atan2(toPlayer.x, -toPlayer.z);
        moveSpeed = (e.kind == EntityKind::Crawler) ? 3.9f : 2.9f;

        if (e.kind == EntityKind::Blaster) {
            if (dist < 2.8f) {
                if (e.fuseTimer <= 0.f && audio) {
                    Vec3 r = player.camera.right();
                    audio->play3D(SoundId::Fuse, e.pos.x, e.pos.y, e.pos.z,
                                  player.camera.position.x, player.camera.position.y, player.camera.position.z,
                                  r.x, r.z, 0.9f, 1.0f);
                }
                e.fuseTimer += dt;
                moveSpeed = 0.6f;
                if (e.fuseTimer >= 1.35f) {
                    // BOOM! Carve a small crater & damage nearby player.
                    Vec3 c = e.pos + Vec3(0.f, 0.8f, 0.f);
                    for (int dy = -2; dy <= 2; dy++) {
                        for (int dz = -2; dz <= 2; dz++) {
                            for (int dx = -2; dx <= 2; dx++) {
                                if (dx * dx + dy * dy + dz * dz <= 5) {
                                    int bx = ifloor(c.x) + dx, by = ifloor(c.y) + dy, bz = ifloor(c.z) + dz;
                                    BlockId b = world.getBlock(bx, by, bz);
                                    if (b != block::AIR && b != block::BEDROCK && b != block::OBSIDIAN && b != block::WATER) {
                                        world.setBlock(bx, by, bz, block::AIR, true);
                                    }
                                }
                            }
                        }
                    }
                    if (dist < 5.2f) {
                        float dmg = std::max(1.f, (1.f - dist / 5.2f) * 14.f);
                        player.applyDamage(dmg, toPlayer.normalized(), audio);
                    }
                    if (audio) {
                        Vec3 r = player.camera.right();
                        audio->play3D(SoundId::Explode, c.x, c.y, c.z,
                                      player.camera.position.x, player.camera.position.y, player.camera.position.z,
                                      r.x, r.z, 1.0f, 1.0f);
                    }
                    if (onExplosion) onExplosion(c, 2.8f);
                    e.alive = false;
                    return;
                }
            } else {
                e.fuseTimer = std::max(0.f, e.fuseTimer - dt * 1.5f);
            }
        } else {
            // Melee contact attack (Ghoul, Crawler, Skeleton).
            float reach = e.halfWidth + Player::kHalfWidth + 0.45f;
            if (dist < reach && std::fabs(toPlayer.y) < 1.8f && e.attackCooldown <= 0.f) {
                float dmg = (e.kind == EntityKind::Ghoul) ? 3.f : 2.f;
                player.applyDamage(dmg, toPlayer.normalized(), audio);
                e.attackCooldown = 1.0f;
            }
        }
    } else {
        e.fuseTimer = std::max(0.f, e.fuseTimer - dt * 2.f);
        e.aiTimer -= dt;
        if (e.aiTimer <= 0.f) {
            e.fleeing = false;
            if (rng_.nextFloat() < 0.62f) {
                e.targetYaw = rng_.range(-PI, PI);
                e.aiTimer = rng_.range(1.4f, 3.6f);
            } else {
                e.aiTimer = rng_.range(1.0f, 2.5f);
                e.vel.x = 0.f; e.vel.z = 0.f;
            }
        }
        if (e.fleeing) {
            moveSpeed = 3.8f;
        } else if (e.aiTimer > 0.8f) {
            moveSpeed = (e.kind == EntityKind::Chicken) ? 1.5f : 1.7f;
        }
    }

    // Smooth yaw turn.
    float dyaw = e.targetYaw - e.yaw;
    while (dyaw > PI) dyaw -= 2.f * PI;
    while (dyaw < -PI) dyaw += 2.f * PI;
    e.yaw += clampf(dyaw, -6.f * dt, 6.f * dt);

    Vec3 fwd(std::sin(e.yaw), 0.f, -std::cos(e.yaw));
    e.vel.x = lerpf(e.vel.x, fwd.x * moveSpeed, clampf(dt * 8.f, 0.f, 1.f));
    e.vel.z = lerpf(e.vel.z, fwd.z * moveSpeed, clampf(dt * 8.f, 0.f, 1.f));

    float grav = (e.kind == EntityKind::Chicken && e.vel.y < 0.f) ? 10.f : 25.f;
    e.vel.y -= grav * dt;

    auto mv = Physics::moveEntity(world, e.pos, e.vel, e.halfWidth, e.height, e.height * 0.8f, dt, false, true);
    e.onGround = mv.onGround;
    e.inWater = mv.inWater;

    if (mv.inWater) {
        e.vel.y += 30.f * dt;
        e.vel.y = std::min(e.vel.y, 2.4f);
    } else if (mv.hitHoriz && mv.onGround && moveSpeed > 0.2f) {
        e.vel.y = 7.6f;  // hop over 1-block ledges
    }
    if (mv.touchingCactus && e.hurtTimer <= 0.f) {
        damageEntity(e, 1.f, Vec3(0, 0.2f, 0), world, audio);
    }

    float hspd = std::hypot(e.vel.x, e.vel.z);
    if (hspd > 0.15f) e.walkPhase += hspd * dt * 3.4f;
    else e.walkPhase *= std::max(0.f, 1.f - 6.f * dt);

    // Ambient animal/ghoul vocalizations.
    e.soundTimer -= dt;
    if (e.soundTimer <= 0.f) {
        e.soundTimer = rng_.range(6.f, 15.f);
        if (audio && distSq < 22.f * 22.f) {
            SoundId sid = SoundId::Count;
            if (e.kind == EntityKind::Pig) sid = SoundId::Oink;
            else if (e.kind == EntityKind::Cow) sid = SoundId::Moo;
            else if (e.kind == EntityKind::Chicken) sid = SoundId::Cluck;
            else if (e.kind == EntityKind::Ghoul) sid = SoundId::GhoulGroan;
            if (sid != SoundId::Count) {
                Vec3 r = player.camera.right();
                audio->play3D(sid, e.pos.x, e.pos.y, e.pos.z,
                              player.camera.position.x, player.camera.position.y, player.camera.position.z,
                              r.x, r.z, 0.65f, rng_.range(0.92f, 1.08f));
            }
        }
    }
}

void EntityManager::update(World& world, Player& player, AudioEngine* audio, float dt,
                           const ExplosionCallback& onExplosion) {
    spawnTick_ -= dt;
    if (spawnTick_ <= 0.f) {
        spawnTick_ = 2.0f;
        tryNaturalSpawning(world, player);
    }

    pool_.forEach([&](Entity& e) {
        if (!e.alive) return;
        if (e.kind == EntityKind::DroppedItem) {
            updateDroppedItem(e, world, player, audio, dt);
        } else {
            updateMob(e, world, player, audio, dt, onExplosion);
        }
    });

    pool_.releaseIf([](const Entity& e) { return !e.alive; });
}

Entity* EntityManager::raycastMob(const Vec3& origin, const Vec3& dir, float maxDist, float* outDist) {
    Vec3 d = dir.normalized();
    Entity* best = nullptr;
    float bestT = maxDist;

    pool_.forEach([&](Entity& e) {
        if (!e.alive || e.kind == EntityKind::DroppedItem) return;
        AABB b = e.bounds();
        // Expand hitbox slightly for comfortable touchscreen melee aiming.
        b.min -= Vec3(0.12f, 0.05f, 0.12f);
        b.max += Vec3(0.12f, 0.10f, 0.12f);

        float tmin = 0.f, tmax = bestT;
        for (int a = 0; a < 3; a++) {
            if (std::fabs(d[a]) < 1e-6f) {
                if (origin[a] < b.min[a] || origin[a] > b.max[a]) return;
            } else {
                float inv = 1.f / d[a];
                float t1 = (b.min[a] - origin[a]) * inv;
                float t2 = (b.max[a] - origin[a]) * inv;
                if (t1 > t2) std::swap(t1, t2);
                tmin = std::max(tmin, t1);
                tmax = std::min(tmax, t2);
                if (tmin > tmax) return;
            }
        }
        if (tmin >= 0.f && tmin < bestT) {
            bestT = tmin;
            best = &e;
        }
    });

    if (best && outDist) *outDist = bestT;
    return best;
}

void EntityManager::dropMobLoot(const Entity& e, World& world) {
    (void)world;
    Vec3 p = e.pos + Vec3(0.f, 0.35f, 0.f);
    auto toss = [&](ItemId id, int cnt) {
        if (cnt <= 0) return;
        spawnDrop(p, {id, (uint8_t)cnt, 0}, Vec3(rng_.range(-1.5f, 1.5f), 3.4f, rng_.range(-1.5f, 1.5f)));
    };
    switch (e.kind) {
        case EntityKind::Pig:
            toss(item::RAW_MEAT, 1 + rng_.nextInt(2));
            break;
        case EntityKind::Cow:
            toss(item::RAW_MEAT, 1 + rng_.nextInt(3));
            break;
        case EntityKind::Chicken:
            toss(item::RAW_CHICKEN, 1);
            toss(item::FEATHER, 1 + rng_.nextInt(2));
            break;
        case EntityKind::Ghoul:
            toss(item::ROTTEN_FLESH, 1 + rng_.nextInt(2));
            if (rng_.nextInt(4) == 0) toss(item::IRON_INGOT, 1);
            break;
        case EntityKind::Crawler:
            toss(item::STRING, 1 + rng_.nextInt(2));
            break;
        case EntityKind::Blaster:
            toss(item::COAL, 1 + rng_.nextInt(2));
            break;
        case EntityKind::Skeleton:
            toss(item::BONE, 1 + rng_.nextInt(2));
            break;
        default:
            break;
    }
}

bool EntityManager::damageEntity(Entity& e, float amount, const Vec3& knockDir, World& world, AudioEngine* audio) {
    if (!e.alive || e.kind == EntityKind::DroppedItem || e.hurtTimer > 0.15f) return false;
    e.health -= amount;
    e.hurtTimer = 0.42f;
    Vec3 kd(knockDir.x, 0.f, knockDir.z);
    if (kd.lengthSq() > 1e-5f) kd = kd.normalized();
    e.vel.x += kd.x * 5.2f;
    e.vel.z += kd.z * 5.2f;
    e.vel.y = std::max(e.vel.y, 3.6f);

    if (e.isAnimal()) {
        e.fleeing = true;
        e.targetYaw = std::atan2(kd.x, -kd.z);
        e.aiTimer = 2.8f;
    }
    if (audio) audio->play(SoundId::MobHurt, 0.75f, rng_.range(0.9f, 1.15f));

    if (e.health <= 0.f) {
        e.alive = false;
        dropMobLoot(e, world);
    }
    return true;
}

std::vector<const Entity*> EntityManager::activeList() const {
    std::vector<const Entity*> out;
    out.reserve(pool_.aliveCount());
    pool_.forEach([&](const Entity& e) {
        if (e.alive) out.push_back(&e);
    });
    return out;
}

}  // namespace forge
