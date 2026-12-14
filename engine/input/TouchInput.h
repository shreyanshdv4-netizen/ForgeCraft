// Forge Engine - multitouch touchscreen input & customizable HUD controls.
#pragma once
#include <cstdint>
#include <vector>

#include "../core/Math.h"
#include "../player/Player.h"
#include "../renderer/UIRenderer.h"
#include "../storage/WorldSave.h"

namespace forge {

enum class TouchAction : uint8_t {
    Down = 0,
    Move = 1,
    Up = 2,
    Cancel = 3
};

struct UITouchEvent {
    TouchAction action = TouchAction::Down;
    int pointerId = 0;
    float x = 0.f;  // virtual UI coordinates
    float y = 0.f;
};

struct HUDButtonActions {
    bool openInventory = false;
    bool openPause = false;
    int selectHotbar = -1;
};

class TouchControls {
public:
    static constexpr int kMaxPointers = 10;

    TouchControls() = default;

    void resetState();

    // Processes a touch event during active gameplay (returns true if consumed by HUD button/bar).
    void onTouchGameplay(const UITouchEvent& ev,
                         float uiW,
                         float uiH,
                         const GameSettings& settings,
                         GameMode mode,
                         bool playerFlying,
                         HUDButtonActions& outHud);

    // Produces per-frame PlayerInputState and clears one-shot pulse flags.
    PlayerInputState consumeFrameInput(const GameSettings& settings, float dt);

    // Draws virtual joystick, right-side action buttons, hotbar, pause & inventory buttons.
    void renderHUDControls(UIRenderer& ui,
                           const Player& player,
                           const GameSettings& settings,
                           bool layoutPreviewOnly = false) const;

    // Interactive drag handler for Settings -> Customize Control Layout screen.
    bool onTouchCustomizeLayout(const UITouchEvent& ev, float uiW, float uiH, ControlLayoutConfig& cfg);

    bool sneakToggled() const { return sneakToggled_; }
    bool sprintToggled() const { return sprintToggled_; }

private:
    struct ComputedLayout {
        Vec2 joyCenter;
        float joyRadius = 42.f;
        UIRect btnJump, btnSneak, btnSprint, btnFly;
        UIRect btnMine, btnPlace;
        UIRect btnPause, btnInv;
        UIRect hotbarSlots[Inventory::kHotbarSlots];
        UIRect hotbarFrame;
    };
    ComputedLayout computeLayout(float uiW, float uiH, const ControlLayoutConfig& cfg, GameMode mode) const;

    enum class Role : uint8_t {
        None = 0, Joystick, CameraLook, JumpBtn, SneakBtn, SprintBtn, MineBtn, PlaceBtn
    };
    struct PointerSlot {
        bool active = false;
        int id = -1;
        Role role = Role::None;
        Vec2 startPos{0, 0};
        Vec2 curPos{0, 0};
        Vec2 prevPos{0, 0};
        float holdTime = 0.f;
        float totalDrag = 0.f;
    };

    PointerSlot* findPointer(int id);
    PointerSlot* allocPointer(int id);

    PointerSlot pointers_[kMaxPointers];
    Vec2 joyVec_{0, 0};
    float accumYaw_ = 0.f;
    float accumPitch_ = 0.f;
    bool jumpPulse_ = false;
    bool flyTogglePulse_ = false;
    bool attackPulse_ = false;
    bool placePulse_ = false;
    bool sneakToggled_ = false;
    bool sprintToggled_ = false;

    // Layout editor drag state
    int dragTarget_ = 0;  // 0=none, 1=joystick, 2=action cluster, 3=mine/place cluster
    int dragPointerId_ = -1;
};

}  // namespace forge
