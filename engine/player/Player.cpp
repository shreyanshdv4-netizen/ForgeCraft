#include "Player.h"

#include <algorithm>
#include <cmath>

#include "../entities/Entity.h"
#include "../physics/Physics.h"

namespace forge {

Player::Player() {
    camera.fovDeg = 72.f;
}

void Player::resetForNewWorld(const Vec3& spawn, GameMode gm) {
    spawnPos = spawn;
    pos = spawn;
    vel = Vec3(0, 0, 0);
    mode = gm;
    health = maxHealth = 20.f;
    hunger = 20.f;
    saturation = 5.f;
    airSupply = 10.f;
    hurtTimer = 0.f;
    dead = false;
    flying = false;
    sneaking = false;
    sprinting = false;
    miningProgress = 0.f;
    trackingFall_ = false;
    camera.yaw = 0.f;
    camera.pitch = -0.12f;
    camera.position = pos + Vec3(0.f, kStandEye, 0.f);
    inventory.clear();
    if (gm == GameMode::Creative) {
        inventory.populateCreativeDefaults();
    }
}

void Player::setGameMode(GameMode gm) {
    mode = gm;
    if (gm == GameMode::Creative) {
        dead = false;
        health = maxHealth;
        hunger = 20.f;
        airSupply = 10.f;
        if (inventory.heldItem().empty() && inventory.countOf(block::GRASS) == 0) {
            bool any = false;
            for (int i = 0; i < Inventory::kTotalSlots; i++) if (!inventory.slot(i).empty()) any = true;
            if (!any) inventory.populateCreativeDefaults();
        }
    } else {
        flying = false;
    }
}

void Player::respawn(const World& world) {
    int sy = world.surfaceHeight(ifloor(spawnPos.x), ifloor(spawnPos.z));
    pos = Vec3(ifloor(spawnPos.x) + 0.5f, (float)std::max(sy + 2, SEA_LEVEL + 2), ifloor(spawnPos.z) + 0.5f);
    vel = Vec3(0, 0, 0);
    health = maxHealth;
    hunger = 20.f;
    saturation = 5.f;
    airSupply = 10.f;
    hurtTimer = 0.f;
    dead = false;
    trackingFall_ = false;
    miningProgress = 0.f;
}

AABB Player::bounds() const {
    float h = sneaking ? kSneakHeight : kStandHeight;
    return Physics::makeEntityBox(pos, kHalfWidth, h);
}

void Player::playBlockSound(SoundType st, bool step, AudioEngine* audio, const Vec3& at) {
    if (!audio) return;
    SoundId sid = SoundId::DigStone;
    if (step) {
        switch (st) {
            case SoundType::Grass: sid = SoundId::StepGrass; break;
            case SoundType::Wood:  sid = SoundId::StepWood;  break;
            case SoundType::Sand:  sid = SoundId::StepSand;  break;
            default:               sid = SoundId::StepStone; break;
        }
        audio->play(sid, 0.30f, rng_.range(0.92f, 1.08f));
    } else {
        switch (st) {
            case SoundType::Grass: sid = SoundId::DigGrass; break;
            case SoundType::Wood:  sid = SoundId::DigWood;  break;
            case SoundType::Sand:  sid = SoundId::DigSand;  break;
            case SoundType::Glass: sid = SoundId::DigGlass; break;
            default:               sid = SoundId::DigStone; break;
        }
        Vec3 r = camera.right();
        audio->play3D(sid, at.x, at.y, at.z,
                      camera.position.x, camera.position.y, camera.position.z,
                      r.x, r.z, 0.85f, rng_.range(0.92f, 1.08f));
    }
}

float Player::computeBreakTime(BlockId blk) const {
    if (mode == GameMode::Creative) return 0.01f;
    const BlockDef& bd = Blocks::get(blk);
    if (bd.hardness < 0.f) return 1e9f;  // unbreakable (bedrock/water)
    if (bd.hardness <= 0.06f) return 0.05f;

    const ItemStack& held = inventory.heldItem();
    const ItemDef& idef = Items::get(held.id);
    bool matchingTool = (!held.empty() && idef.tool != ToolType::None && idef.tool == bd.tool);
    bool canHarvest = (bd.minTier == 0) || (matchingTool && idef.tier >= bd.minTier);

    float speedMult = matchingTool ? idef.miningSpeed : 1.0f;
    if (headInWater && !flying) speedMult *= 0.35f;
    if (!onGround && !flying) speedMult *= 0.45f;

    float baseTime = bd.hardness * (canHarvest ? 1.45f : 4.2f);
    return std::max(0.06f, baseTime / speedMult);
}

bool Player::applyDamage(float amount, const Vec3& knockDir, AudioEngine* audio) {
    if (dead || mode == GameMode::Creative || amount <= 0.f || hurtTimer > 0.2f) return false;
    health = std::max(0.f, health - amount);
    hurtTimer = 0.50f;
    Vec3 kd(knockDir.x, 0.f, knockDir.z);
    if (kd.lengthSq() > 1e-5f) {
        kd = kd.normalized();
        vel.x += kd.x * 5.0f;
        vel.z += kd.z * 5.0f;
        vel.y = std::max(vel.y, 3.4f);
    }
    if (health <= 0.f) {
        dead = true;
        if (audio) audio->play(SoundId::Death, 0.9f, 1.0f);
    } else {
        if (audio) audio->play(SoundId::Hurt, 0.85f, rng_.range(0.94f, 1.06f));
    }
    return true;
}

bool Player::tryEatHeldFood(AudioEngine* audio) {
    if (mode == GameMode::Creative || dead) return false;
    ItemStack& held = inventory.heldItem();
    if (held.empty()) return false;
    const ItemDef& def = Items::get(held.id);
    if (def.foodRestore == 0 || hunger >= 19.9f) return false;

    hunger = std::min(20.f, hunger + (float)def.foodRestore);
    saturation = std::min(hunger, saturation + (float)def.foodRestore * 0.6f);
    inventory.consumeFromSlot(inventory.selectedHotbar(), 1);
    swingTimer = 1.0f;
    if (audio) audio->play(SoundId::Eat, 0.85f, rng_.range(0.95f, 1.08f));
    return true;
}

BlockBreakEvent Player::update(World& world,
                               EntityManager& entities,
                               AudioEngine* audio,
                               const PlayerInputState& in,
                               float dt) {
    BlockBreakEvent brokeEvt;
    camera.rotate(in.lookYawDelta, in.lookPitchDelta);

    if (hurtTimer > 0.f) hurtTimer = std::max(0.f, hurtTimer - dt);
    if (creativeDigCooldown > 0.f) creativeDigCooldown = std::max(0.f, creativeDigCooldown - dt);
    if (placeCooldown > 0.f) placeCooldown = std::max(0.f, placeCooldown - dt);
    if (swingTimer > 0.f) swingTimer = std::max(0.f, swingTimer - dt * 3.8f);

    if (dead) {
        camera.position = pos + Vec3(0.f, 0.5f, 0.f);
        return brokeEvt;
    }

    // Creative flight toggle.
    if (mode == GameMode::Creative && in.flyTogglePressed) {
        flying = !flying;
        vel.y = 0.f;
        trackingFall_ = false;
    }
    if (mode != GameMode::Creative) flying = false;

    sneaking = in.sneakHeld && !flying;
    sprinting = in.sprintHeld && !sneaking && (in.moveForward > 0.25f) && (mode == GameMode::Creative || hunger > 6.f);
    camera.fovDeg = lerpf(camera.fovDeg, sprinting ? 80.f : (flying ? 76.f : 72.f), clampf(dt * 10.f, 0.f, 1.f));

    // Horizontal wish velocity.
    Vec3 fwd = camera.flatForward();
    Vec3 rgt = camera.right();
    Vec3 wish = fwd * in.moveForward + rgt * in.moveStrafe;
    if (wish.lengthSq() > 1.f) wish = wish.normalized();

    float baseSpeed = 4.35f;
    if (sneaking) baseSpeed = 1.65f;
    else if (sprinting) baseSpeed = 6.15f;
    if (flying) baseSpeed = sprinting ? 14.0f : 8.8f;
    else if (inWater) baseSpeed *= 0.62f;

    Vec3 prevPos = pos;

    if (flying) {
        vel.x = lerpf(vel.x, wish.x * baseSpeed, clampf(dt * 10.f, 0.f, 1.f));
        vel.z = lerpf(vel.z, wish.z * baseSpeed, clampf(dt * 10.f, 0.f, 1.f));
        float vy = 0.f;
        if (in.jumpHeld) vy += 6.8f;
        if (in.sneakHeld) vy -= 6.8f;
        vel.y = lerpf(vel.y, vy, clampf(dt * 12.f, 0.f, 1.f));
    } else if (inWater) {
        vel.x = lerpf(vel.x, wish.x * baseSpeed, clampf(dt * 6.f, 0.f, 1.f));
        vel.z = lerpf(vel.z, wish.z * baseSpeed, clampf(dt * 6.f, 0.f, 1.f));
        vel.y -= 7.5f * dt;
        vel.y *= std::max(0.f, 1.f - 3.5f * dt);
        if (in.jumpHeld) vel.y = 3.6f;
        else if (in.sneakHeld) vel.y = -3.0f;
    } else {
        float accel = onGround ? 14.f : 4.5f;
        vel.x = lerpf(vel.x, wish.x * baseSpeed, clampf(dt * accel, 0.f, 1.f));
        vel.z = lerpf(vel.z, wish.z * baseSpeed, clampf(dt * accel, 0.f, 1.f));
        vel.y -= 26.5f * dt;
        if (vel.y < -52.f) vel.y = -52.f;
        if (onGround && (in.jumpHeld || in.jumpPressed)) {
            vel.y = 8.45f;
            onGround = false;
            exhaustAccum_ += 0.2f;
        }
    }

    float curHeight = sneaking ? kSneakHeight : kStandHeight;
    // Do not stand up inside a 1.5-block ceiling if uncrouching under an overhang.
    if (!sneaking && Physics::overlapsSolidWorld(world, Physics::makeEntityBox(pos, kHalfWidth, kStandHeight))) {
        sneaking = true;
        curHeight = kSneakHeight;
    }

    bool wasInWater = inWater;
    bool wasOnGround = onGround;
    auto mv = Physics::moveEntity(world, pos, vel, kHalfWidth, curHeight, currentEyeHeight(), dt,
                                  sneaking && onGround && !flying, false);
    onGround = mv.onGround;
    inWater = mv.inWater;
    headInWater = mv.headInWater;

    if (onGround && flying && in.sneakHeld) {
        flying = false;  // landing while descending disables flight smoothly
    }

    if (!wasInWater && inWater && audio && std::fabs(vel.y) > 3.f) {
        audio->play(SoundId::Splash, 0.7f, 1.0f);
    }

    // Fall damage tracking (Survival).
    if (flying || inWater) {
        trackingFall_ = false;
        fallStartY_ = pos.y;
    } else if (!onGround) {
        if (!trackingFall_ || pos.y > fallStartY_) {
            trackingFall_ = true;
            fallStartY_ = pos.y;
        }
    } else if (trackingFall_ && !wasOnGround && onGround) {
        float fallen = fallStartY_ - pos.y;
        trackingFall_ = false;
        if (mode == GameMode::Survival && fallen > 3.4f) {
            float dmg = std::floor(fallen - 3.0f);
            applyDamage(dmg, Vec3(0, 0, 0), audio);
        }
    }

    // Footstep sound & walk bobbing.
    float horizMoved = std::hypot(pos.x - prevPos.x, pos.z - prevPos.z);
    if (onGround && !flying && horizMoved > 1e-4f) {
        stepDistAccum_ += horizMoved;
        exhaustAccum_ += horizMoved * (sprinting ? 0.08f : 0.015f);
        walkBobPhase += horizMoved * 3.2f;
        walkBobAmount = lerpf(walkBobAmount, std::min(1.f, horizMoved / std::max(1e-4f, dt * 4.5f)), clampf(dt * 10.f, 0.f, 1.f));
        if (stepDistAccum_ >= 1.85f) {
            stepDistAccum_ = 0.f;
            BlockId under = world.getBlock(ifloor(pos.x), ifloor(pos.y - 0.1f), ifloor(pos.z));
            if (under != block::AIR) playBlockSound(Blocks::get(under).sound, true, audio, pos);
        }
    } else {
        walkBobAmount = lerpf(walkBobAmount, 0.f, clampf(dt * 8.f, 0.f, 1.f));
    }

    // Survival vitals: hunger, regeneration, drowning, cactus, void.
    if (mode == GameMode::Survival) {
        if (exhaustAccum_ >= 4.0f) {
            exhaustAccum_ -= 4.0f;
            if (saturation > 0.f) saturation = std::max(0.f, saturation - 1.f);
            else hunger = std::max(0.f, hunger - 1.f);
        }
        if (hunger >= 17.f && health < maxHealth) {
            regenTimer_ += dt;
            if (regenTimer_ >= 3.5f) {
                regenTimer_ = 0.f;
                health = std::min(maxHealth, health + 1.f);
                exhaustAccum_ += 1.5f;
            }
        } else {
            regenTimer_ = 0.f;
        }
        if (hunger <= 0.f) {
            starveTimer_ += dt;
            if (starveTimer_ >= 4.0f) {
                starveTimer_ = 0.f;
                if (health > 2.f) applyDamage(1.f, Vec3(0, 0, 0), audio);
            }
        } else {
            starveTimer_ = 0.f;
        }
        if (headInWater) {
            airSupply = std::max(0.f, airSupply - dt);
            if (airSupply <= 0.f) {
                drownTimer_ += dt;
                if (drownTimer_ >= 1.2f) {
                    drownTimer_ = 0.f;
                    applyDamage(2.f, Vec3(0, 0, 0), audio);
                }
            }
        } else {
            airSupply = std::min(10.f, airSupply + dt * 3.5f);
            drownTimer_ = 0.f;
        }
        if (mv.touchingCactus) {
            cactusTimer_ += dt;
            if (cactusTimer_ >= 0.55f) {
                cactusTimer_ = 0.f;
                applyDamage(1.f, Vec3(0, 0, 0), audio);
            }
        } else {
            cactusTimer_ = 0.55f;
        }
        if (pos.y < -10.f) {
            applyDamage(25.f, Vec3(0, 0, 0), audio);
        }
    }

    // Update camera position with subtle walk bob.
    float bobY = std::sin(walkBobPhase * 2.f) * 0.045f * walkBobAmount;
    float bobX = std::cos(walkBobPhase) * 0.03f * walkBobAmount;
    camera.position = pos + Vec3(0.f, currentEyeHeight() + bobY, 0.f) + camera.right() * bobX;

    // Raycast target block & target mob.
    targetHit = world.raycast(camera.position, camera.forward(), kReach);
    float mobDist = 1e9f;
    Entity* hitMob = entities.raycastMob(camera.position, camera.forward(), 4.2f, &mobDist);
    if (hitMob && targetHit.hit && targetHit.distance < mobDist) {
        hitMob = nullptr;  // occluded by closer solid block
    }

    // Melee attack on tap/mine start when aiming at a mob.
    if ((in.attackPressed || (in.mineHeld && swingTimer <= 0.05f)) && hitMob) {
        swingTimer = 1.0f;
        const ItemStack& held = inventory.heldItem();
        float dmg = held.empty() ? 1.5f : Items::get(held.id).attackDamage;
        if (!onGround && vel.y < -0.5f) dmg *= 1.35f;  // falling crit!
        if (entities.damageEntity(*hitMob, dmg, camera.flatForward(), world, audio)) {
            if (mode == GameMode::Survival && !held.empty() && Items::isTool(held.id)) {
                inventory.damageHeldTool(1);
            }
            exhaustAccum_ += 0.3f;
        }
        miningProgress = 0.f;
        return brokeEvt;
    }

    // Mining block while holding Mine.
    if (in.mineHeld && targetHit.hit && !hitMob) {
        if (swingTimer <= 0.1f) swingTimer = 1.0f;
        if (mode == GameMode::Creative) {
            if (creativeDigCooldown <= 0.f) {
                BlockId b = targetHit.block;
                if (b != block::AIR) {
                    Vec3 center(targetHit.blockPos.x + 0.5f, targetHit.blockPos.y + 0.5f, targetHit.blockPos.z + 0.5f);
                    playBlockSound(Blocks::get(b).sound, false, audio, center);
                    world.setBlock(targetHit.blockPos.x, targetHit.blockPos.y, targetHit.blockPos.z, block::AIR, true);
                    brokeEvt = {true, targetHit.blockPos, b};
                    creativeDigCooldown = 0.16f;
                    targetHit = world.raycast(camera.position, camera.forward(), kReach);
                }
            }
        } else {
            if (targetHit.blockPos != miningBlock) {
                miningBlock = targetHit.blockPos;
                miningProgress = 0.f;
            }
            BlockId b = targetHit.block;
            float breakSec = computeBreakTime(b);
            if (breakSec < 1e8f) {
                float prevStep = std::floor(miningProgress * 4.f);
                miningProgress += dt / breakSec;
                if (std::floor(miningProgress * 4.f) > prevStep) {
                    Vec3 center(miningBlock.x + 0.5f, miningBlock.y + 0.5f, miningBlock.z + 0.5f);
                    playBlockSound(Blocks::get(b).sound, false, audio, center);
                }
                if (miningProgress >= 1.0f) {
                    const BlockDef& bd = Blocks::get(b);
                    Vec3 center(miningBlock.x + 0.5f, miningBlock.y + 0.5f, miningBlock.z + 0.5f);
                    playBlockSound(bd.sound, false, audio, center);

                    // Harvest check.
                    const ItemStack& held = inventory.heldItem();
                    const ItemDef& idef = Items::get(held.id);
                    bool canHarvest = (bd.minTier == 0) ||
                                      (!held.empty() && idef.tool == bd.tool && idef.tier >= bd.minTier);

                    world.setBlock(miningBlock.x, miningBlock.y, miningBlock.z, block::AIR, true);
                    brokeEvt = {true, miningBlock, b};

                    if (canHarvest) {
                        if (b == block::LEAVES || b == block::BIRCH_LEAVES) {
                            int r = rng_.nextInt(12);
                            if (r == 0) entities.spawnDrop(center, {item::APPLE, 1, 0});
                            else if (r <= 2) entities.spawnDrop(center, {item::STICK, 1, 0});
                        } else if (b == block::GRAVEL && rng_.nextInt(6) == 0) {
                            entities.spawnDrop(center, {item::FLINT, 1, 0});
                        } else if (bd.dropCount > 0) {
                            ItemId dropId = bd.dropItem ? (ItemId)bd.dropItem : (ItemId)b;
                            entities.spawnDrop(center, {dropId, bd.dropCount, 0});
                        }
                    }

                    if (!held.empty() && Items::isTool(held.id)) {
                        inventory.damageHeldTool(1);
                    }
                    exhaustAccum_ += 0.08f;
                    miningProgress = 0.f;
                    targetHit = world.raycast(camera.position, camera.forward(), kReach);
                }
            }
        }
    } else {
        miningProgress = 0.f;
    }

    // Place block (or eat held food if holding food!).
    if (in.placePressed && placeCooldown <= 0.f) {
        ItemStack& held = inventory.heldItem();
        if (!held.empty() && Items::isFood(held.id) && tryEatHeldFood(audio)) {
            placeCooldown = 0.25f;
        } else if (!held.empty() && Items::isPlaceable(held.id) && targetHit.hit) {
            IVec3 dst = targetHit.prevPos;
            // If clicking directly on tall grass / dead bush, replace it in-place.
            if (Blocks::get(targetHit.block).replaceable && targetHit.block != block::WATER) {
                dst = targetHit.blockPos;
            }
            if (dst.y >= 1 && dst.y < CHUNK_H - 1) {
                BlockId existing = world.getBlock(dst.x, dst.y, dst.z);
                BlockId placeBlk = Items::get(held.id).blockId;
                const BlockDef& pdef = Blocks::get(placeBlk);

                bool supportOk = !pdef.needsSupport ||
                                 Blocks::isSolid(world.getBlock(dst.x, dst.y - 1, dst.z)) ||
                                 (placeBlk == block::CACTUS && world.getBlock(dst.x, dst.y - 1, dst.z) == block::CACTUS);

                AABB blockBox(Vec3((float)dst.x + 0.02f, (float)dst.y + 0.02f, (float)dst.z + 0.02f),
                              Vec3((float)(dst.x + 1) - 0.02f, (float)(dst.y + 1) - 0.02f, (float)(dst.z + 1) - 0.02f));
                bool overlapsActor = pdef.solid && blockBox.intersects(bounds());
                if (!overlapsActor && pdef.solid) {
                    entities.forEach([&](const Entity& e) {
                        if (e.alive && e.kind != EntityKind::DroppedItem && blockBox.intersects(e.bounds())) {
                            overlapsActor = true;
                        }
                    });
                }

                if (Blocks::get(existing).replaceable && supportOk && !overlapsActor) {
                    if (world.setBlock(dst.x, dst.y, dst.z, placeBlk, true)) {
                        swingTimer = 1.0f;
                        placeCooldown = 0.16f;
                        if (audio) {
                            Vec3 r = camera.right();
                            audio->play3D(SoundId::Place, dst.x + 0.5f, dst.y + 0.5f, dst.z + 0.5f,
                                          camera.position.x, camera.position.y, camera.position.z,
                                          r.x, r.z, 0.8f, rng_.range(0.95f, 1.06f));
                        }
                        if (mode == GameMode::Survival) {
                            inventory.consumeFromSlot(inventory.selectedHotbar(), 1);
                        }
                        targetHit = world.raycast(camera.position, camera.forward(), kReach);
                    }
                }
            }
        }
    }

    return brokeEvt;
}

}  // namespace forge
