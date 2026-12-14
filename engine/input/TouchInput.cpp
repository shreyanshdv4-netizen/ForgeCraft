#include "TouchInput.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "../renderer/AtlasTiles.h"

namespace forge {

void TouchControls::resetState() {
    for (auto& p : pointers_) p = PointerSlot{};
    joyVec_ = {0.f, 0.f};
    accumYaw_ = accumPitch_ = 0.f;
    jumpPulse_ = flyTogglePulse_ = attackPulse_ = placePulse_ = false;
    dragTarget_ = 0;
    dragPointerId_ = -1;
}

TouchControls::PointerSlot* TouchControls::findPointer(int id) {
    for (auto& p : pointers_) if (p.active && p.id == id) return &p;
    return nullptr;
}

TouchControls::PointerSlot* TouchControls::allocPointer(int id) {
    if (auto* e = findPointer(id)) return e;
    for (auto& p : pointers_) {
        if (!p.active) {
            p = PointerSlot{};
            p.active = true;
            p.id = id;
            return &p;
        }
    }
    return nullptr;
}

TouchControls::ComputedLayout TouchControls::computeLayout(float uiW, float uiH,
                                                           const ControlLayoutConfig& cfg,
                                                           GameMode mode) const {
    ComputedLayout L;
    float sc = clampf(cfg.buttonScale, 0.75f, 1.35f);

    L.joyCenter = {cfg.joyNormX * uiW, cfg.joyNormY * uiH};
    L.joyRadius = 42.f * sc;

    float bsz = 34.f * sc;
    float ax = cfg.actionNormX * uiW;
    float ay = cfg.actionNormY * uiH;
    L.btnJump   = {ax - bsz * 0.5f, ay - bsz - 4.f, bsz, bsz};
    L.btnSneak  = {ax - bsz * 0.5f, ay + 4.f,       bsz, bsz};
    L.btnSprint = {L.joyCenter.x - bsz * 0.5f, L.joyCenter.y - L.joyRadius - bsz - 10.f, bsz * 1.15f, bsz * 0.78f};
    if (mode == GameMode::Creative) {
        L.btnFly = {ax - bsz * 0.5f, L.btnJump.y - bsz * 0.85f - 6.f, bsz, bsz * 0.82f};
    }

    float msz = 38.f * sc;
    float mx = cfg.mineNormX * uiW;
    float my = cfg.mineNormY * uiH;
    L.btnMine  = {mx - msz - 4.f, my - msz * 0.5f, msz, msz};
    L.btnPlace = {mx - msz * 0.5f, my - msz * 1.55f, msz, msz * 0.92f};

    // Hotbar centered at bottom.
    float slotSz = 26.f;
    float totalBarW = slotSz * Inventory::kHotbarSlots + 28.f;  // +1 "[...]" button on right end
    float barX = (uiW - totalBarW) * 0.5f;
    float barY = uiH - slotSz - 6.f;
    L.hotbarFrame = {barX - 2.f, barY - 2.f, slotSz * Inventory::kHotbarSlots + 4.f, slotSz + 4.f};
    for (int i = 0; i < Inventory::kHotbarSlots; i++) {
        L.hotbarSlots[i] = {barX + i * slotSz, barY, slotSz, slotSz};
    }
    L.btnInv   = {barX + Inventory::kHotbarSlots * slotSz + 4.f, barY, 26.f, slotSz};
    L.btnPause = {uiW - 34.f, 6.f, 28.f, 24.f};
    return L;
}

void TouchControls::onTouchGameplay(const UITouchEvent& ev,
                                    float uiW,
                                    float uiH,
                                    const GameSettings& settings,
                                    GameMode mode,
                                    bool playerFlying,
                                    HUDButtonActions& outHud) {
    ComputedLayout L = computeLayout(uiW, uiH, settings.controls, mode);

    if (ev.action == TouchAction::Down) {
        if (L.btnPause.contains(ev.x, ev.y)) { outHud.openPause = true; return; }
        if (L.btnInv.contains(ev.x, ev.y))   { outHud.openInventory = true; return; }
        for (int i = 0; i < Inventory::kHotbarSlots; i++) {
            if (L.hotbarSlots[i].contains(ev.x, ev.y)) {
                outHud.selectHotbar = i;
                return;
            }
        }
        if (mode == GameMode::Creative && L.btnFly.contains(ev.x, ev.y)) {
            flyTogglePulse_ = true;
            return;
        }

        PointerSlot* p = allocPointer(ev.pointerId);
        if (!p) return;
        p->startPos = p->curPos = p->prevPos = {ev.x, ev.y};
        p->holdTime = 0.f;
        p->totalDrag = 0.f;

        if (L.btnJump.contains(ev.x, ev.y)) {
            p->role = Role::JumpBtn;
            jumpPulse_ = true;
        } else if (L.btnSneak.contains(ev.x, ev.y)) {
            p->role = Role::SneakBtn;
            if (!playerFlying) sneakToggled_ = !sneakToggled_;
        } else if (L.btnSprint.contains(ev.x, ev.y)) {
            p->role = Role::SprintBtn;
            sprintToggled_ = !sprintToggled_;
        } else if (L.btnMine.contains(ev.x, ev.y)) {
            p->role = Role::MineBtn;
            attackPulse_ = true;
        } else if (L.btnPlace.contains(ev.x, ev.y)) {
            p->role = Role::PlaceBtn;
            placePulse_ = true;
        } else if ((Vec2(ev.x, ev.y) - L.joyCenter).length() <= L.joyRadius * 1.45f ||
                   (ev.x < uiW * 0.36f && ev.y > uiH * 0.42f)) {
            p->role = Role::Joystick;
            Vec2 d = Vec2(ev.x, ev.y) - L.joyCenter;
            float len = d.length();
            if (len > 1e-4f) {
                float cl = std::min(len, L.joyRadius) / L.joyRadius;
                joyVec_ = (d * (1.f / len)) * cl;
            }
        } else {
            p->role = Role::CameraLook;
        }
    } else if (ev.action == TouchAction::Move) {
        PointerSlot* p = findPointer(ev.pointerId);
        if (!p) return;
        Vec2 next{ev.x, ev.y};
        Vec2 step = next - p->curPos;
        p->totalDrag += step.length();
        p->prevPos = p->curPos;
        p->curPos = next;

        if (p->role == Role::Joystick) {
            Vec2 d = next - L.joyCenter;
            float len = d.length();
            if (len > 1e-4f) {
                float cl = std::min(len, L.joyRadius) / L.joyRadius;
                joyVec_ = (d * (1.f / len)) * cl;
            } else {
                joyVec_ = {0.f, 0.f};
            }
        } else if (p->role == Role::CameraLook) {
            const float radPerUnit = 0.0056f * settings.sensitivity;
            accumYaw_   += step.x * radPerUnit;
            accumPitch_ -= step.y * radPerUnit;
        }
    } else {
        PointerSlot* p = findPointer(ev.pointerId);
        if (!p) return;
        if (p->role == Role::Joystick) {
            joyVec_ = {0.f, 0.f};
        } else if (p->role == Role::CameraLook && settings.tapWorldActions) {
            // Quick stationary tap in 3D viewport attacks mob or places held block!
            if (p->totalDrag < 8.f && p->holdTime < 0.24f) {
                attackPulse_ = true;
                placePulse_ = true;
            }
        }
        p->active = false;
    }
}

PlayerInputState TouchControls::consumeFrameInput(const GameSettings& settings, float dt) {
    PlayerInputState out;
    out.moveStrafe  = joyVec_.x;
    out.moveForward = -joyVec_.y;
    if (out.moveForward < 0.2f) sprintToggled_ = false;

    out.lookYawDelta = accumYaw_;
    out.lookPitchDelta = accumPitch_;
    accumYaw_ = 0.f;
    accumPitch_ = 0.f;

    bool jumpHeld = false;
    bool sneakHeld = sneakToggled_;
    bool mineHeld = false;

    for (auto& p : pointers_) {
        if (!p.active) continue;
        p.holdTime += dt;
        if (p.role == Role::JumpBtn) jumpHeld = true;
        if (p.role == Role::SneakBtn) sneakHeld = true;
        if (p.role == Role::MineBtn) mineHeld = true;
        if (p.role == Role::CameraLook && settings.tapWorldActions &&
            p.totalDrag < 10.f && p.holdTime >= 0.26f) {
            // Press-and-hold on 3D view mines target block!
            mineHeld = true;
        }
    }

    out.jumpHeld = jumpHeld;
    out.jumpPressed = jumpPulse_;
    out.sneakHeld = sneakHeld;
    out.sprintHeld = sprintToggled_ || (out.moveForward > 0.92f && !sneakHeld);
    out.flyTogglePressed = flyTogglePulse_;
    out.mineHeld = mineHeld;
    out.attackPressed = attackPulse_;
    out.placePressed = placePulse_;

    jumpPulse_ = false;
    flyTogglePulse_ = false;
    attackPulse_ = false;
    placePulse_ = false;
    return out;
}

void TouchControls::renderHUDControls(UIRenderer& ui,
                                      const Player& player,
                                      const GameSettings& settings,
                                      bool layoutPreviewOnly) const {
    ComputedLayout L = computeLayout(ui.width(), ui.height(), settings.controls, player.mode);

    // 1. Left Virtual Joystick
    ui.drawCircleApprox(L.joyCenter.x, L.joyCenter.y, L.joyRadius, {18, 22, 30, 110}, 24);
    ui.drawRingApprox(L.joyCenter.x, L.joyCenter.y, L.joyRadius - 2.f, L.joyRadius, {210, 218, 236, 155}, 24);
    Vec2 knob = L.joyCenter + joyVec_ * (L.joyRadius * 0.72f);
    ui.drawCircleApprox(knob.x, knob.y, L.joyRadius * 0.40f, {236, 154, 62, 210}, 18);
    ui.drawRingApprox(knob.x, knob.y, L.joyRadius * 0.36f, L.joyRadius * 0.40f, {255, 232, 178, 235}, 18);

    // 2. Action Buttons
    auto drawTouchBtn = [&](const UIRect& r, const char* txt, bool active, bool accent = false) {
        Color4 bg = active ? Color4{218, 122, 38, 215}
                  : (accent ? Color4{72, 108, 156, 178} : Color4{30, 34, 44, 165});
        Color4 hi = active ? Color4{255, 212, 128, 240} : Color4{142, 152, 174, 195};
        Color4 lo = {14, 16, 22, 210};
        ui.drawPanel(r.x, r.y, r.w, r.h, bg, hi, lo);
        float sc = (r.w >= 34.f) ? 1.15f : 1.0f;
        ui.drawTextCentered(txt, r.x + r.w * 0.5f, r.y + (r.h - 7.f * sc) * 0.5f, sc, {248, 250, 255, 240}, true);
    };

    bool jumpHeld = false, mineHeld = false, placeHeld = false;
    for (const auto& p : pointers_) {
        if (!p.active) continue;
        if (p.role == Role::JumpBtn) jumpHeld = true;
        if (p.role == Role::MineBtn) mineHeld = true;
        if (p.role == Role::PlaceBtn) placeHeld = true;
    }

    drawTouchBtn(L.btnSprint, "RUN", sprintToggled_ || player.sprinting);
    drawTouchBtn(L.btnJump, player.flying ? "UP" : "JMP", jumpHeld);
    drawTouchBtn(L.btnSneak, player.flying ? "DN" : "SNK", sneakToggled_ || player.sneaking);
    if (player.mode == GameMode::Creative) {
        drawTouchBtn(L.btnFly, "FLY", player.flying, true);
    }
    drawTouchBtn(L.btnMine, "MINE", mineHeld, true);
    drawTouchBtn(L.btnPlace, (!player.inventory.heldItem().empty() && Items::isFood(player.inventory.heldItem().id)) ? "EAT" : "USE", placeHeld);

    if (layoutPreviewOnly) return;

    // 3. Pause button top-right
    drawTouchBtn(L.btnPause, "||", false);

    // 4. Hotbar + "[...]" inventory button
    ui.drawPanel(L.hotbarFrame.x, L.hotbarFrame.y, L.hotbarFrame.w, L.hotbarFrame.h,
                 {22, 24, 30, 215}, {96, 102, 118, 235}, {10, 12, 16, 235});
    for (int i = 0; i < Inventory::kHotbarSlots; i++) {
        const UIRect& sr = L.hotbarSlots[i];
        ui.drawAtlasTile(tile::SLOT, sr.x + 1.f, sr.y + 1.f, sr.w - 2.f, sr.h - 2.f);
        ui.drawItemStack(player.inventory.slot(i), sr.x + 1.f, sr.y + 1.f, sr.w - 2.f);
        if (i == player.inventory.selectedHotbar()) {
            ui.drawAtlasTile(tile::SLOT_SELECTED, sr.x - 1.f, sr.y - 1.f, sr.w + 2.f, sr.h + 2.f);
        }
    }
    drawTouchBtn(L.btnInv, "BAG", false, true);

    // 5. Survival Hearts, Hunger & Underwater Air Bubbles above hotbar
    if (player.mode == GameMode::Survival) {
        float hx = L.hotbarFrame.x;
        float hy = L.hotbarFrame.y - 13.f;
        int hp = (int)std::ceil(player.health);
        for (int i = 0; i < 10; i++) {
            int tl = tile::HEART_EMPTY;
            if (hp >= (i + 1) * 2) tl = tile::HEART_FULL;
            else if (hp == i * 2 + 1) tl = tile::HEART_HALF;
            ui.drawAtlasTile(tl, hx + i * 10.5f, hy, 10.f, 10.f);
        }

        int food = (int)std::ceil(player.hunger);
        float fx = L.hotbarFrame.x + L.hotbarFrame.w - 10.f * 10.5f;
        for (int i = 0; i < 10; i++) {
            int idx = 9 - i;
            int tl = tile::FOOD_EMPTY;
            if (food >= (idx + 1) * 2) tl = tile::FOOD_FULL;
            else if (food == idx * 2 + 1) tl = tile::FOOD_HALF;
            ui.drawAtlasTile(tl, fx + i * 10.5f, hy, 10.f, 10.f);
        }

        if (player.headInWater || player.airSupply < 9.9f) {
            int bubbles = (int)std::ceil(player.airSupply);
            for (int i = 0; i < bubbles; i++) {
                ui.drawAtlasTile(tile::BUBBLE_FULL, fx + (9 - i) * 10.5f, hy - 11.f, 9.5f, 9.5f);
            }
        }
    }
}

bool TouchControls::onTouchCustomizeLayout(const UITouchEvent& ev, float uiW, float uiH, ControlLayoutConfig& cfg) {
    ComputedLayout L = computeLayout(uiW, uiH, cfg, GameMode::Creative);
    if (ev.action == TouchAction::Down) {
        if ((Vec2(ev.x, ev.y) - L.joyCenter).length() <= L.joyRadius * 1.3f) {
            dragTarget_ = 1; dragPointerId_ = ev.pointerId; return true;
        }
        if (L.btnJump.contains(ev.x, ev.y) || L.btnSneak.contains(ev.x, ev.y) || L.btnFly.contains(ev.x, ev.y)) {
            dragTarget_ = 2; dragPointerId_ = ev.pointerId; return true;
        }
        if (L.btnMine.contains(ev.x, ev.y) || L.btnPlace.contains(ev.x, ev.y)) {
            dragTarget_ = 3; dragPointerId_ = ev.pointerId; return true;
        }
    } else if (ev.action == TouchAction::Move && ev.pointerId == dragPointerId_ && dragTarget_ != 0) {
        float nx = ev.x / std::max(1.f, uiW);
        float ny = ev.y / std::max(1.f, uiH);
        if (dragTarget_ == 1) {
            cfg.joyNormX = clampf(nx, 0.08f, 0.42f);
            cfg.joyNormY = clampf(ny, 0.40f, 0.88f);
        } else if (dragTarget_ == 2) {
            cfg.actionNormX = clampf(nx, 0.58f, 0.94f);
            cfg.actionNormY = clampf(ny, 0.35f, 0.88f);
        } else if (dragTarget_ == 3) {
            cfg.mineNormX = clampf(nx, 0.52f, 0.92f);
            cfg.mineNormY = clampf(ny, 0.38f, 0.90f);
        }
        return true;
    } else if ((ev.action == TouchAction::Up || ev.action == TouchAction::Cancel) && ev.pointerId == dragPointerId_) {
        dragTarget_ = 0;
        dragPointerId_ = -1;
        return true;
    }
    return false;
}

}  // namespace forge
