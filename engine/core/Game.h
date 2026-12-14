// Forge Engine - top-level Game orchestrator, state machine, menus, and lifecycle manager.
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "../audio/Audio.h"
#include "../crafting/Crafting.h"
#include "../entities/Entity.h"
#include "../input/TouchInput.h"
#include "../player/Player.h"
#include "../renderer/ParticleSystem.h"
#include "../renderer/UIRenderer.h"
#include "../renderer/WorldRenderer.h"
#include "../storage/WorldSave.h"
#include "../world/World.h"
#include "Platform.h"

namespace forge {

enum class GameScreen : uint8_t {
    MainMenu = 0,
    WorldSelect,
    WorldCreate,
    Playing,
    InventoryScreen,
    Paused,
    Settings,
    ControlEditor,
    About,
    DeathScreen
};

class Game {
public:
    explicit Game(Platform& platform);
    ~Game();

    // Graphics context lifecycle (called on GL thread)
    bool onSurfaceCreated();
    void onSurfaceChanged(int width, int height);
    void stepFrame(float dt);

    // App lifecycle
    void onPause();
    void onResume();
    bool onBackPressed();  // returns true if consumed by in-game navigation

    // Input delivery (screen pixel coordinates)
    void onTouch(TouchAction action, int pointerId, float pixelX, float pixelY);
    void onTextInput(int requestId, const std::string& text);

    // Accessors for automated tests & diagnostics
    GameScreen screen() const { return screen_; }
    void setScreenForTest(GameScreen s) { screen_ = s; }
    World& world() { return world_; }
    const World& world() const { return world_; }
    Player& player() { return player_; }
    const Player& player() const { return player_; }
    EntityManager& entities() { return entities_; }
    GameSettings& settings() { return settings_; }
    const WorldRenderer& worldRenderer() const { return worldRenderer_; }

    void startNewWorld(const std::string& name, uint64_t seed, GameMode mode, bool syncPreload = false);
    bool loadExistingWorld(const std::string& worldId, bool syncPreload = false);
    bool saveActiveWorld();

private:
    enum class InvTab : uint8_t { Craft = 0, Furnace = 1, Creative = 2 };

    void initPanoramaWorld();
    void refreshWorldList();
    bool isBlockNearby(BlockId target, int radius) const;
    void returnCraftGridToInventory();

    void handleMenuTouch(const UITouchEvent& ev);
    void handleInventoryTouch(const UITouchEvent& ev);

    void renderMainMenuOverlay();
    void renderWorldSelectOverlay();
    void renderWorldCreateOverlay();
    void renderGameplayHUD();
    void renderInventoryOverlay();
    void renderPauseOverlay();
    void renderSettingsOverlay();
    void renderControlEditorOverlay();
    void renderAboutOverlay();
    void renderDeathOverlay();

    Platform& platform_;
    AudioEngine audio_;
    World world_;
    Player player_;
    EntityManager entities_;
    FurnaceState furnace_;
    ParticleSystem particles_;
    WorldRenderer worldRenderer_;
    UIRenderer ui_;
    TouchControls touch_;
    GameSettings settings_;

    bool engineInitialized_ = false;
    bool glReady_ = false;
    int screenW_ = 1280;
    int screenH_ = 720;

    GameScreen screen_ = GameScreen::MainMenu;
    GameScreen settingsReturnScreen_ = GameScreen::MainMenu;

    // Active world session info
    bool inWorldSession_ = false;
    std::string activeWorldId_;
    std::string activeWorldName_ = "Forge Realm";
    float autosaveTimer_ = 0.f;

    // Main menu animated panorama state
    float menuAnimTime_ = 0.f;
    Vec3 panoramaCenter_{0.5f, 68.f, 0.5f};

    // World select & creation UI state
    std::vector<WorldSummary> worldList_;
    int selectedWorldIdx_ = 0;
    int worldListScroll_ = 0;
    std::string createName_ = "New Forge World";
    std::string createSeedStr_ = "20261214";
    GameMode createMode_ = GameMode::Survival;

    // Inventory / Crafting / Creative UI state
    InvTab invTab_ = InvTab::Craft;
    int selectedInvSlot_ = 0;
    ItemStack craftGrid_[9];
    int recipeScroll_ = 0;
    int creativePage_ = 0;
    bool nearCraftingTable_ = false;
    bool nearFurnace_ = false;

    // HUD notifications & FPS counter
    std::string toastText_;
    float toastTimer_ = 0.f;
    float fpsSmoothed_ = 60.f;
    Rng uiRng_{0xF026EC2AF7123ULL};
};

}  // namespace forge
