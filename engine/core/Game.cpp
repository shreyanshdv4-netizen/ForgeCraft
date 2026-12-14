#include "Game.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "../renderer/AtlasTiles.h"
#include "Log.h"

namespace forge {

static uint64_t parseSeedString(const std::string& s) {
    if (s.empty()) return 20261214ULL;
    bool allDigits = true;
    for (char c : s) {
        if (!((c >= '0' && c <= '9') || c == '-')) { allDigits = false; break; }
    }
    if (allDigits) {
        long long v = std::atoll(s.c_str());
        if (v != 0) return (uint64_t)v;
    }
    // String hash seed (like classic voxel seeds).
    uint64_t h = 14695981039346656037ULL;
    for (unsigned char c : s) {
        h ^= c;
        h *= 1099511628211ULL;
    }
    return h ? h : 1337ULL;
}

static const char* biomeLabel(Biome b) {
    switch (b) {
        case Biome::Ocean:     return "Ocean";
        case Biome::Beach:     return "Shore";
        case Biome::Plains:    return "Plains";
        case Biome::Forest:    return "Forest";
        case Biome::Desert:    return "Desert";
        case Biome::Mountains: return "Peaks";
    }
    return "Wilds";
}

Game::Game(Platform& platform)
    : platform_(platform), world_(7772026ULL, 2) {
    Blocks::init();
    Items::init();
    CraftingSystem::init();
    WorldSave::loadSettings(platform_.storageDir(), settings_);
    audio_.init(platform_);
    audio_.setMasterVolume(settings_.masterVolume);
    engineInitialized_ = true;
}

Game::~Game() {
    if (inWorldSession_) saveActiveWorld();
    WorldSave::saveSettings(platform_.storageDir(), settings_);
    audio_.shutdown();
}

bool Game::onSurfaceCreated() {
    if (!worldRenderer_.init(platform_)) {
        FLOGE("WorldRenderer::init failed");
        return false;
    }
    if (!ui_.init(platform_, &worldRenderer_.atlasTexture())) {
        FLOGE("UIRenderer::init failed");
        return false;
    }
    particles_.initGL();
    glReady_ = true;

    // Mark all currently loaded chunks dirty so their VBOs are re-uploaded on this new EGL context.
    for (auto& kv : world_.chunks()) {
        kv.second->gpuSlot = 0;
        kv.second->meshDirty = true;
    }

    if (!inWorldSession_ && screen_ == GameScreen::MainMenu && world_.chunks().empty()) {
        initPanoramaWorld();
    }
    return true;
}

void Game::onSurfaceChanged(int width, int height) {
    screenW_ = std::max(1, width);
    screenH_ = std::max(1, height);
}

void Game::initPanoramaWorld() {
    inWorldSession_ = false;
    entities_.clear();
    particles_.clear();
    if (glReady_) worldRenderer_.clearAllChunkGPUMeshes();
    world_.reset(7772026ULL);
    world_.setTimeOfDay(0.16f);
    panoramaCenter_ = world_.findSafeSpawn();
    player_.resetForNewWorld(panoramaCenter_, GameMode::Creative);
    player_.flying = true;
}

void Game::refreshWorldList() {
    worldList_ = WorldSave::listWorlds(platform_.storageDir());
    if (selectedWorldIdx_ >= (int)worldList_.size()) {
        selectedWorldIdx_ = std::max(0, (int)worldList_.size() - 1);
    }
}

void Game::startNewWorld(const std::string& name, uint64_t seed, GameMode mode, bool syncPreload) {
    returnCraftGridToInventory();
    if (glReady_) worldRenderer_.clearAllChunkGPUMeshes();
    entities_.clear();
    particles_.clear();
    furnace_ = FurnaceState{};
    touch_.resetState();

    activeWorldId_ = WorldSave::makeUniqueWorldId(platform_.storageDir());
    activeWorldName_ = name.empty() ? "Forge World" : name;

    world_.reset(seed);
    Vec3 sp = world_.findSafeSpawn();
    world_.ensureReadyAround(sp, syncPreload ? std::min(settings_.renderDistance, 4) : 2,
                             glReady_ ? &worldRenderer_ : nullptr);
    int sy = world_.surfaceHeight(ifloor(sp.x), ifloor(sp.z));
    sp.y = (float)std::max(sy + 1, SEA_LEVEL + 1) + 0.05f;

    player_.resetForNewWorld(sp, mode);
    if (mode == GameMode::Survival) {
        // Give new Forge Craft adventurers a wooden pickaxe, torches & apples to start exploring!
        player_.inventory.add(item::PICKAXE_WOOD, 1);
        player_.inventory.add(block::TORCH, 8);
        player_.inventory.add(item::APPLE, 4);
    }

    // Spawn a couple of friendly animals near spawn on dry land.
    for (int i = 0; i < 3; i++) {
        int ax = ifloor(sp.x) + (i - 1) * 5 + 4;
        int az = ifloor(sp.z) + ((i & 1) ? 5 : -5);
        int ay = world_.surfaceHeight(ax, az);
        if (ay > SEA_LEVEL && world_.getBlock(ax, ay, az) == block::GRASS) {
            EntityKind k = (i == 0) ? EntityKind::Pig : ((i == 1) ? EntityKind::Cow : EntityKind::Chicken);
            entities_.spawnMob(k, Vec3(ax + 0.5f, (float)(ay + 1), az + 0.5f));
        }
    }

    inWorldSession_ = true;
    autosaveTimer_ = 0.f;
    screen_ = GameScreen::Playing;
    saveActiveWorld();
    toastText_ = activeWorldName_ + (mode == GameMode::Creative ? " [Creative]" : " [Survival]");
    toastTimer_ = 3.0f;
}

bool Game::loadExistingWorld(const std::string& worldId, bool syncPreload) {
    returnCraftGridToInventory();
    if (glReady_) worldRenderer_.clearAllChunkGPUMeshes();
    entities_.clear();
    particles_.clear();
    furnace_ = FurnaceState{};
    touch_.resetState();

    std::string loadedName;
    if (!WorldSave::loadWorld(platform_.storageDir(), worldId, loadedName, world_, player_, furnace_)) {
        return false;
    }
    activeWorldId_ = worldId;
    activeWorldName_ = loadedName;
    world_.ensureReadyAround(player_.pos, syncPreload ? std::min(settings_.renderDistance, 4) : 2,
                             glReady_ ? &worldRenderer_ : nullptr);
    inWorldSession_ = true;
    autosaveTimer_ = 0.f;
    screen_ = GameScreen::Playing;
    toastText_ = "Loaded " + activeWorldName_;
    toastTimer_ = 2.5f;
    return true;
}

bool Game::saveActiveWorld() {
    if (!inWorldSession_ || activeWorldId_.empty()) return false;
    return WorldSave::saveWorld(platform_.storageDir(), activeWorldId_, activeWorldName_, world_, player_, furnace_);
}

void Game::onPause() {
    returnCraftGridToInventory();
    if (inWorldSession_) saveActiveWorld();
    WorldSave::saveSettings(platform_.storageDir(), settings_);
    audio_.pause();
    if (screen_ == GameScreen::Playing) screen_ = GameScreen::Paused;
}

void Game::onResume() {
    audio_.resume();
}

bool Game::onBackPressed() {
    switch (screen_) {
        case GameScreen::MainMenu:
            return false;
        case GameScreen::WorldSelect:
        case GameScreen::About:
            screen_ = GameScreen::MainMenu;
            return true;
        case GameScreen::WorldCreate:
            screen_ = GameScreen::WorldSelect;
            return true;
        case GameScreen::Playing:
            touch_.resetState();
            saveActiveWorld();
            screen_ = GameScreen::Paused;
            return true;
        case GameScreen::InventoryScreen:
            returnCraftGridToInventory();
            screen_ = GameScreen::Playing;
            return true;
        case GameScreen::Paused:
            screen_ = GameScreen::Playing;
            return true;
        case GameScreen::Settings:
            WorldSave::saveSettings(platform_.storageDir(), settings_);
            screen_ = settingsReturnScreen_;
            return true;
        case GameScreen::ControlEditor:
            WorldSave::saveSettings(platform_.storageDir(), settings_);
            screen_ = GameScreen::Settings;
            return true;
        case GameScreen::DeathScreen:
            player_.respawn(world_);
            screen_ = GameScreen::Playing;
            return true;
    }
    return false;
}

void Game::onTextInput(int requestId, const std::string& text) {
    if (requestId == 1 && !text.empty()) {
        createName_ = text.substr(0, 28);
    } else if (requestId == 2 && !text.empty()) {
        createSeedStr_ = text.substr(0, 24);
    }
}

bool Game::isBlockNearby(BlockId target, int radius) const {
    int px = ifloor(player_.pos.x), py = ifloor(player_.pos.y + 0.8f), pz = ifloor(player_.pos.z);
    for (int dy = -radius; dy <= radius; dy++)
        for (int dz = -radius; dz <= radius; dz++)
            for (int dx = -radius; dx <= radius; dx++)
                if (world_.getBlock(px + dx, py + dy, pz + dz) == target) return true;
    return false;
}

void Game::returnCraftGridToInventory() {
    for (auto& s : craftGrid_) {
        if (!s.empty()) {
            int rem = player_.inventory.add(s.id, s.count, s.damage);
            if (rem > 0 && inWorldSession_) {
                entities_.spawnDrop(player_.pos + Vec3(0, 1.f, 0), {s.id, (uint8_t)rem, s.damage});
            }
            s.clear();
        }
    }
}

void Game::onTouch(TouchAction action, int pointerId, float pixelX, float pixelY) {
    Vec2 up = ui_.screenToUI(pixelX, pixelY);
    UITouchEvent ev{action, pointerId, up.x, up.y};

    if (screen_ == GameScreen::Playing) {
        HUDButtonActions hud;
        touch_.onTouchGameplay(ev, ui_.width(), ui_.height(), settings_, player_.mode, player_.flying, hud);
        if (hud.selectHotbar >= 0) {
            player_.inventory.selectHotbar(hud.selectHotbar);
            const auto& st = player_.inventory.heldItem();
            if (!st.empty()) {
                toastText_ = Items::get(st.id).name;
                toastTimer_ = 1.8f;
            }
            audio_.play(SoundId::Click, 0.45f, 1.1f);
        }
        if (hud.openPause) {
            touch_.resetState();
            saveActiveWorld();
            audio_.play(SoundId::Click, 0.6f, 1.0f);
            screen_ = GameScreen::Paused;
        } else if (hud.openInventory) {
            touch_.resetState();
            nearCraftingTable_ = (player_.mode == GameMode::Creative) || isBlockNearby(block::CRAFTING_TABLE, 5);
            nearFurnace_       = (player_.mode == GameMode::Creative) || isBlockNearby(block::FURNACE, 5);
            invTab_ = (player_.mode == GameMode::Creative) ? InvTab::Creative : InvTab::Craft;
            selectedInvSlot_ = player_.inventory.selectedHotbar();
            audio_.play(SoundId::Click, 0.6f, 1.0f);
            screen_ = GameScreen::InventoryScreen;
        }
        return;
    }

    if (screen_ == GameScreen::ControlEditor) {
        if (touch_.onTouchCustomizeLayout(ev, ui_.width(), ui_.height(), settings_.controls)) return;
    }

    if (ev.action == TouchAction::Down) {
        if (screen_ == GameScreen::InventoryScreen) {
            handleInventoryTouch(ev);
        } else {
            handleMenuTouch(ev);
        }
    }
}

void Game::stepFrame(float dt) {
    dt = clampf(dt, 0.001f, 0.1f);
    fpsSmoothed_ = lerpf(fpsSmoothed_, 1.f / dt, 0.08f);
    if (toastTimer_ > 0.f) toastTimer_ = std::max(0.f, toastTimer_ - dt);

    ChunkRenderSink* sink = glReady_ ? &worldRenderer_ : nullptr;

    if (!inWorldSession_) {
        // Animated 3D Main Menu / title panorama!
        menuAnimTime_ += dt;
        float r = 22.f;
        float ang = menuAnimTime_ * 0.12f;
        Vec3 eye(panoramaCenter_.x + std::cos(ang) * r,
                 panoramaCenter_.y + 14.f + std::sin(menuAnimTime_ * 0.25f) * 2.5f,
                 panoramaCenter_.z + std::sin(ang) * r);
        player_.pos = eye;
        player_.camera.position = eye;
        player_.camera.yaw = ang - PI * 0.5f;
        player_.camera.pitch = -0.24f;
        world_.update(panoramaCenter_, dt * 2.5f, 3, sink);
    } else if (screen_ == GameScreen::Playing || screen_ == GameScreen::InventoryScreen) {
        furnace_.update(dt);
        if (screen_ == GameScreen::Playing) {
            PlayerInputState pin = touch_.consumeFrameInput(settings_, dt);

            // Tapping USE directly on a placed Crafting Table or Furnace (when not sneaking) opens it!
            if (pin.placePressed && !player_.sneaking && player_.targetHit.hit) {
                BlockId tb = player_.targetHit.block;
                if (tb == block::CRAFTING_TABLE || tb == block::FURNACE) {
                    pin.placePressed = false;
                    touch_.resetState();
                    nearCraftingTable_ = true;
                    nearFurnace_ = (tb == block::FURNACE) || isBlockNearby(block::FURNACE, 5);
                    invTab_ = (tb == block::FURNACE) ? InvTab::Furnace : InvTab::Craft;
                    selectedInvSlot_ = player_.inventory.selectedHotbar();
                    audio_.play(SoundId::Click, 0.6f, 1.0f);
                    screen_ = GameScreen::InventoryScreen;
                }
            }

            BlockBreakEvent brk = player_.update(world_, entities_, &audio_, pin, dt);
            if (brk.occurred) {
                particles_.spawnBlockBreak(world_, brk.pos, brk.block);
                platform_.vibrate(18);
            } else if (player_.miningProgress > 0.02f && player_.targetHit.hit &&
                       ((int)(player_.miningProgress * 12.f) != (int)((player_.miningProgress - dt) * 12.f))) {
                particles_.spawnBlockHit(world_, player_.targetHit.blockPos,
                                         player_.targetHit.normal, player_.targetHit.block);
            }

            entities_.update(world_, player_, &audio_, dt,
                             [this](const Vec3& c, float rad) {
                                 particles_.spawnExplosion(c, rad);
                                 platform_.vibrate(60);
                             });
            particles_.update(world_, dt);

            if (player_.dead) {
                touch_.resetState();
                screen_ = GameScreen::DeathScreen;
            }

            autosaveTimer_ += dt;
            if (autosaveTimer_ >= 45.f) {
                autosaveTimer_ = 0.f;
                saveActiveWorld();
            }
        }
        world_.update(player_.pos, (screen_ == GameScreen::Playing) ? dt : 0.f, settings_.renderDistance, sink);
    }

    if (!glReady_) return;

    // 1. Render 3D world (live gameplay or animated menu backdrop).
    bool drawHand = inWorldSession_ && (screen_ == GameScreen::Playing || screen_ == GameScreen::Paused ||
                                        screen_ == GameScreen::InventoryScreen);
    int rdist = inWorldSession_ ? settings_.renderDistance : 3;
    worldRenderer_.renderWorld(world_, player_, entities_, particles_, screenW_, screenH_, rdist, drawHand);

    // 2. Render 2D UI overlay for active screen.
    ui_.begin(screenW_, screenH_, settings_.uiScale);
    switch (screen_) {
        case GameScreen::MainMenu:        renderMainMenuOverlay(); break;
        case GameScreen::WorldSelect:     renderWorldSelectOverlay(); break;
        case GameScreen::WorldCreate:     renderWorldCreateOverlay(); break;
        case GameScreen::Playing:         renderGameplayHUD(); break;
        case GameScreen::InventoryScreen: renderInventoryOverlay(); break;
        case GameScreen::Paused:          renderPauseOverlay(); break;
        case GameScreen::Settings:        renderSettingsOverlay(); break;
        case GameScreen::ControlEditor:   renderControlEditorOverlay(); break;
        case GameScreen::About:           renderAboutOverlay(); break;
        case GameScreen::DeathScreen:     renderDeathOverlay(); break;
    }
    ui_.end();
}

// ============================================================================
// UI Rendering & Touch Handling for All Menus, Inventory, Crafting & Settings
// ============================================================================

void Game::renderMainMenuOverlay() {
    float W = ui_.width(), H = ui_.height();
    ui_.drawRect(0, 0, W, H, {12, 16, 26, 78});

    // Forge Craft Logo Header + Glowing Anvil Crest
    float cx = W * 0.5f;
    float anvilSz = 42.f;
    ui_.drawAtlasTile(tile::LOGO_ANVIL, cx - anvilSz * 0.5f, H * 0.08f, anvilSz, anvilSz);
    ui_.drawTextCentered("FORGE CRAFT", cx, H * 0.21f, 3.2f, {255, 206, 86, 255}, true);

    float pulse = 1.35f + 0.08f * std::sin(menuAnimTime_ * 3.4f);
    ui_.drawTextCentered("CUSTOM C++ FORGE ENGINE", cx, H * 0.31f, pulse, {236, 242, 255, 245}, true);

    float bw = 186.f, bh = 30.f, bx = cx - bw * 0.5f, by = H * 0.42f;
    ui_.drawButton({bx, by, bw, bh}, "PLAY", false, true);
    ui_.drawButton({bx, by + 36.f, bw, bh}, "SETTINGS");
    ui_.drawButton({bx, by + 72.f, (bw - 6.f) * 0.5f, bh}, "ABOUT");
    ui_.drawButton({bx + (bw + 6.f) * 0.5f, by + 72.f, (bw - 6.f) * 0.5f, bh}, "QUIT");

    ui_.drawText("Forge Engine v1.0 | OpenGL ES Native", 8.f, H - 14.f, 1.0f, {210, 218, 234, 210}, true);
}

void Game::renderWorldSelectOverlay() {
    float W = ui_.width(), H = ui_.height();
    ui_.drawRect(0, 0, W, H, {14, 18, 28, 178});

    float pw = std::min(W - 36.f, 440.f), ph = H - 28.f;
    float px = (W - pw) * 0.5f, py = 14.f;
    ui_.drawPanel(px, py, pw, ph);
    ui_.drawTextCentered("SELECT FORGE WORLD", W * 0.5f, py + 10.f, 1.9f, {255, 212, 98, 255});

    float listX = px + 14.f, listY = py + 34.f, listW = pw - 28.f, rowH = 38.f;
    int maxRows = std::max(1, (int)((ph - 88.f) / (rowH + 4.f)));

    if (worldList_.empty()) {
        ui_.drawTextCentered("No saved worlds yet. Tap NEW WORLD to begin!", W * 0.5f, py + ph * 0.42f, 1.3f, {196, 204, 220, 240});
    } else {
        for (int r = 0; r < maxRows; r++) {
            int idx = worldListScroll_ + r;
            if (idx >= (int)worldList_.size()) break;
            const auto& ws = worldList_[idx];
            bool sel = (idx == selectedWorldIdx_);
            float ry = listY + r * (rowH + 4.f);
            ui_.drawPanel(listX, ry, listW, rowH,
                          sel ? Color4{56, 68, 94, 242} : Color4{36, 40, 52, 232},
                          sel ? Color4{255, 196, 78, 255} : Color4{88, 94, 112, 235},
                          {16, 18, 24, 255});
            ui_.drawAtlasTile(tile::LOGO_ANVIL, listX + 6.f, ry + 5.f, 28.f, 28.f);
            ui_.drawText(ws.name.c_str(), listX + 40.f, ry + 6.f, 1.45f, {255, 250, 236, 255});

            char meta[96];
            std::snprintf(meta, sizeof(meta), "%s  |  Day %d  |  Seed %llu",
                          ws.mode == GameMode::Creative ? "CREATIVE" : "SURVIVAL",
                          ws.dayCount, (unsigned long long)ws.seed);
            ui_.drawText(meta, listX + 40.f, ry + 22.f, 1.05f,
                         ws.mode == GameMode::Creative ? Color4{124, 224, 255, 240} : Color4{164, 232, 136, 240});
        }
    }

    float by = py + ph - 36.f;
    float bw = (pw - 40.f) / 4.f;
    ui_.drawButton({px + 10.f, by, bw, 26.f}, "PLAY", false, true, !worldList_.empty());
    ui_.drawButton({px + 16.f + bw, by, bw, 26.f}, "NEW WORLD", false, worldList_.empty());
    ui_.drawButton({px + 22.f + bw * 2.f, by, bw, 26.f}, "DELETE", false, false, !worldList_.empty());
    ui_.drawButton({px + 28.f + bw * 3.f, by, bw, 26.f}, "BACK");
}

void Game::renderWorldCreateOverlay() {
    float W = ui_.width(), H = ui_.height();
    ui_.drawRect(0, 0, W, H, {14, 18, 28, 186});

    float pw = std::min(W - 44.f, 410.f), ph = H - 32.f;
    float px = (W - pw) * 0.5f, py = 16.f;
    ui_.drawPanel(px, py, pw, ph);
    ui_.drawTextCentered("CREATE NEW WORLD", W * 0.5f, py + 10.f, 1.9f, {255, 212, 98, 255});

    float fx = px + 18.f, fw = pw - 36.f;

    ui_.drawText("World Name (tap box to edit):", fx, py + 36.f, 1.15f, {202, 210, 228, 255});
    ui_.drawPanel(fx, py + 50.f, fw - 62.f, 26.f, {18, 20, 28, 250}, {102, 110, 132, 255}, {36, 40, 52, 255});
    ui_.drawText(createName_.c_str(), fx + 8.f, py + 57.f, 1.35f, {255, 255, 255, 255});
    ui_.drawButton({fx + fw - 56.f, py + 50.f, 56.f, 26.f}, "RAND");

    ui_.drawText("World Seed (numbers or words):", fx, py + 86.f, 1.15f, {202, 210, 228, 255});
    ui_.drawPanel(fx, py + 100.f, fw - 62.f, 26.f, {18, 20, 28, 250}, {102, 110, 132, 255}, {36, 40, 52, 255});
    ui_.drawText(createSeedStr_.c_str(), fx + 8.f, py + 107.f, 1.35f, {178, 236, 255, 255});
    ui_.drawButton({fx + fw - 56.f, py + 100.f, 56.f, 26.f}, "SEED");

    ui_.drawText("Game Mode:", fx, py + 136.f, 1.15f, {202, 210, 228, 255});
    float mw = (fw - 8.f) * 0.5f;
    ui_.drawButton({fx, py + 150.f, mw, 28.f}, "SURVIVAL", false, createMode_ == GameMode::Survival);
    ui_.drawButton({fx + mw + 8.f, py + 150.f, mw, 28.f}, "CREATIVE", false, createMode_ == GameMode::Creative);

    const char* desc = (createMode_ == GameMode::Survival)
        ? "Mine ores, craft tools, manage health & hunger, battle night mobs."
        : "Unlimited blocks, instant mining, free flight & full block catalog.";
    ui_.drawTextCentered(desc, W * 0.5f, py + 188.f, 1.05f, {214, 222, 238, 240});

    float by = py + ph - 38.f;
    ui_.drawButton({fx, by, fw * 0.62f, 28.f}, "CREATE & PLAY", false, true);
    ui_.drawButton({fx + fw * 0.65f, by, fw * 0.35f, 28.f}, "BACK");
}

void Game::renderGameplayHUD() {
    float W = ui_.width(), H = ui_.height();

    // Underwater & hurt screen tints
    if (player_.headInWater) {
        ui_.drawRect(0, 0, W, H, {18, 86, 172, 82});
    }
    if (player_.hurtTimer > 0.f) {
        uint8_t a = (uint8_t)clampf(player_.hurtTimer * 180.f, 0.f, 110.f);
        ui_.drawRect(0, 0, W, H, {210, 24, 24, a});
    }

    // Center Crosshair
    ui_.drawAtlasTile(tile::CROSSHAIR, W * 0.5f - 7.f, H * 0.5f - 7.f, 14.f, 14.f, {255, 255, 255, 225});

    // Stats / Biome / Coords HUD top-left
    if (settings_.showStats) {
        int px = ifloor(player_.pos.x), py = ifloor(player_.pos.y), pz = ifloor(player_.pos.z);
        Biome bio = world_.generator().sampleBiome(px, pz);
        const auto& st = worldRenderer_.stats();
        char line1[112], line2[112];
        std::snprintf(line1, sizeof(line1), "FORGE CRAFT | %.0f FPS | %s | Day %d %s",
                      fpsSmoothed_,
                      player_.mode == GameMode::Creative ? (player_.flying ? "CREATIVE (FLY)" : "CREATIVE") : "SURVIVAL",
                      world_.dayCount(),
                      world_.isNight() ? "(Night)" : "(Day)");
        std::snprintf(line2, sizeof(line2), "XYZ: %d, %d, %d | Biome: %s | Chunks: %d | Draws: %d",
                      px, py, pz, biomeLabel(bio), st.visibleChunks, st.drawCalls);
        ui_.drawRect(4.f, 4.f, ui_.measureText(line2, 1.0f) + 10.f, 24.f, {14, 16, 22, 138});
        ui_.drawText(line1, 8.f, 7.f, 1.05f, {255, 226, 132, 245});
        ui_.drawText(line2, 8.f, 17.f, 1.0f, {224, 232, 246, 235});
    }

    // Target block name chip at top center when looking at a block
    if (player_.targetHit.hit) {
        const char* bname = Blocks::get(player_.targetHit.block).name;
        float tw = ui_.measureText(bname, 1.1f) + 12.f;
        ui_.drawRect(W * 0.5f - tw * 0.5f, 6.f, tw, 14.f, {16, 18, 24, 148});
        ui_.drawTextCentered(bname, W * 0.5f, 9.f, 1.1f, {236, 240, 250, 240});
    }

    // Toast notification above hearts/hotbar
    if (toastTimer_ > 0.f && !toastText_.empty()) {
        uint8_t a = (uint8_t)clampf(toastTimer_ * 255.f, 0.f, 255.f);
        ui_.drawTextCentered(toastText_.c_str(), W * 0.5f, H - 56.f, 1.25f, {255, 244, 196, a});
    }

    // Touch controls, joystick, buttons, hearts, hunger & hotbar
    touch_.renderHUDControls(ui_, player_, settings_, false);
}

void Game::renderInventoryOverlay() {
    float W = ui_.width(), H = ui_.height();
    ui_.drawRect(0, 0, W, H, {12, 14, 22, 188});

    float pw = std::min(W - 24.f, 470.f), ph = std::min(H - 16.f, 344.f);
    float px = (W - pw) * 0.5f, py = (H - ph) * 0.5f;
    ui_.drawPanel(px, py, pw, ph);

    // Top tabs + Close [X]
    ui_.drawButton({px + 10.f, py + 7.f, 112.f, 22.f},
                   nearCraftingTable_ ? "3x3 WORKBENCH" : "2x2 CRAFTING",
                   false, invTab_ == InvTab::Craft);
    ui_.drawButton({px + 126.f, py + 7.f, 98.f, 22.f}, "FURNACE",
                   false, invTab_ == InvTab::Furnace, nearFurnace_);
    if (player_.mode == GameMode::Creative) {
        ui_.drawButton({px + 228.f, py + 7.f, 106.f, 22.f}, "ALL BLOCKS",
                       false, invTab_ == InvTab::Creative);
    }
    ui_.drawButton({px + pw - 58.f, py + 7.f, 48.f, 22.f}, "CLOSE");

    const float slotSz = 26.f;
    const float invX = px + 12.f;
    const float invBottomY = py + ph - 34.f;  // Hotbar row (slots 0..8)
    const float bagTopY = invBottomY - 3.f * (slotSz + 2.f) - 5.f;  // Backpack rows (slots 9..35)

    // Upper area depends on active tab:
    float topAreaY = py + 34.f;

    if (invTab_ == InvTab::Craft) {
        int gDim = nearCraftingTable_ ? 3 : 2;
        float gx = invX + 6.f, gy = topAreaY + (gDim == 3 ? 4.f : 16.f);
        ui_.drawText(nearCraftingTable_ ? "Grid (tap slot):" : "2x2 Grid:", gx, topAreaY - 2.f, 1.0f, {198, 206, 224, 240});
        for (int r = 0; r < gDim; r++) {
            for (int c = 0; c < gDim; c++) {
                float sx = gx + c * (slotSz + 2.f), sy = gy + r * (slotSz + 2.f);
                ui_.drawAtlasTile(tile::SLOT, sx, sy, slotSz, slotSz);
                ui_.drawItemStack(craftGrid_[r * 3 + c], sx, sy, slotSz);
            }
        }

        ItemId gIds[9];
        for (int i = 0; i < 9; i++) gIds[i] = craftGrid_[i].empty() ? (ItemId)item::NONE : craftGrid_[i].id;
        const CraftingRecipe* matched = CraftingSystem::matchGrid(gIds, nearCraftingTable_);

        float outX = gx + 3 * (slotSz + 2.f) + 18.f;
        float outY = topAreaY + 28.f;
        ui_.drawText("->", outX - 15.f, outY + 8.f, 1.4f, {255, 212, 98, 255});
        ui_.drawPanel(outX - 2.f, outY - 2.f, slotSz + 6.f, slotSz + 6.f, {48, 54, 68, 240}, {255, 204, 82, 255}, {22, 24, 32, 255});
        if (matched) {
            ui_.drawItemStack({matched->resultId, matched->resultCount, 0}, outX + 1.f, outY + 1.f, slotSz);
        }
        ui_.drawButton({gx, topAreaY + 88.f, 84.f, 18.f}, "CLEAR GRID");

        // Right-hand Quick Craft Recipe List (1-tap touch crafting!)
        float rx = px + 178.f, ry = topAreaY + 2.f, rw = pw - 190.f, rh = 104.f;
        ui_.drawPanel(rx, ry, rw, rh, {20, 22, 30, 240});
        ui_.drawText("QUICK FORGE RECIPES", rx + 6.f, ry + 4.f, 1.05f, {255, 212, 98, 255});
        ui_.drawButton({rx + rw - 46.f, ry + 2.f, 20.f, 15.f}, "^");
        ui_.drawButton({rx + rw - 23.f, ry + 2.f, 20.f, 15.f}, "v");

        const auto& allRec = CraftingSystem::recipes();
        std::vector<const CraftingRecipe*> avail;
        for (const auto& r : allRec) {
            if (!nearCraftingTable_ && r.requires3x3) continue;
            avail.push_back(&r);
        }
        // Sort craftable recipes first!
        std::stable_sort(avail.begin(), avail.end(), [&](const CraftingRecipe* a, const CraftingRecipe* b) {
            bool ca = CraftingSystem::canQuickCraft(*a, player_.inventory, nearCraftingTable_);
            bool cb = CraftingSystem::canQuickCraft(*b, player_.inventory, nearCraftingTable_);
            return ca && !cb;
        });

        int maxVis = 3;
        recipeScroll_ = std::clamp(recipeScroll_, 0, std::max(0, (int)avail.size() - maxVis));
        for (int i = 0; i < maxVis && (recipeScroll_ + i) < (int)avail.size(); i++) {
            const CraftingRecipe* r = avail[recipeScroll_ + i];
            bool can = (player_.mode == GameMode::Creative) ||
                       CraftingSystem::canQuickCraft(*r, player_.inventory, nearCraftingTable_);
            float iy = ry + 20.f + i * 27.f;
            ui_.drawPanel(rx + 4.f, iy, rw - 8.f, 25.f,
                          can ? Color4{44, 62, 50, 235} : Color4{34, 36, 46, 220},
                          can ? Color4{118, 204, 126, 245} : Color4{68, 72, 86, 220},
                          {14, 16, 20, 240});
            ui_.drawItemStack({r->resultId, r->resultCount, 0}, rx + 6.f, iy + 1.f, 23.f);
            ui_.drawText(r->label, rx + 32.f, iy + 4.f, 1.05f,
                         can ? Color4{248, 255, 244, 255} : Color4{154, 158, 170, 235});

            // Ingredient summary on second tiny line
            std::string ingStr;
            for (size_t k = 0; k < r->ingredients.size(); k++) {
                if (k > 0) ingStr += " + ";
                char ib[48];
                std::snprintf(ib, sizeof(ib), "%dx %s", (int)r->ingredients[k].count, Items::get(r->ingredients[k].id).name);
                ingStr += ib;
            }
            if (ingStr.size() > 34) ingStr.resize(34);
            ui_.drawText(ingStr.c_str(), rx + 32.f, iy + 14.f, 0.85f, {194, 202, 218, 220});
        }
    } else if (invTab_ == InvTab::Furnace) {
        float fx = px + 36.f, fy = topAreaY + 10.f;
        ui_.drawText("Input Ore / Raw Food:", fx, fy, 1.05f, {212, 220, 236, 255});
        ui_.drawAtlasTile(tile::SLOT, fx, fy + 13.f, 30.f, 30.f);
        ui_.drawItemStack(furnace_.input, fx, fy + 13.f, 30.f);

        ui_.drawText("Fuel (Coal / Wood):", fx, fy + 50.f, 1.05f, {212, 220, 236, 255});
        ui_.drawAtlasTile(tile::SLOT, fx, fy + 63.f, 30.f, 30.f);
        ui_.drawItemStack(furnace_.fuel, fx, fy + 63.f, 30.f);

        // Burn & Cook bars
        float burnRatio = (furnace_.burnRemaining > 0.f) ? clampf(furnace_.burnRemaining / furnace_.burnMax, 0.f, 1.f) : 0.f;
        float cookRatio = clampf(furnace_.cookProgress / 6.0f, 0.f, 1.f);
        ui_.drawPanel(fx + 138.f, fy + 24.f, 76.f, 14.f, {20, 22, 28, 240});
        ui_.drawRect(fx + 140.f, fy + 26.f, 72.f * cookRatio, 10.f, {255, 168, 42, 255});
        ui_.drawText(burnRatio > 0.f ? "SMELTING..." : "IDLE", fx + 140.f, fy + 46.f, 1.1f,
                     burnRatio > 0.f ? Color4{255, 186, 68, 255} : Color4{158, 164, 178, 240});

        float ox = fx + 236.f, oy = fy + 26.f;
        ui_.drawText("Output:", ox, oy - 13.f, 1.05f, {255, 214, 102, 255});
        ui_.drawPanel(ox - 2.f, oy - 2.f, 36.f, 36.f, {48, 54, 68, 245}, {255, 204, 82, 255}, {18, 20, 26, 255});
        ui_.drawItemStack(furnace_.output, ox + 1.f, oy + 1.f, 32.f);

        ui_.drawText("Tap a backpack item below, then tap Input or Fuel!", fx + 138.f, fy + 68.f, 0.95f, {196, 206, 224, 235});
    } else {
        // Creative catalog: 12 cols x 3 rows per page (36 items/page)
        const auto& cat = Inventory::creativeCatalog();
        int perPage = 36;
        int totalPages = ((int)cat.size() + perPage - 1) / perPage;
        creativePage_ = std::clamp(creativePage_, 0, std::max(0, totalPages - 1));

        char hdr[96];
        std::snprintf(hdr, sizeof(hdr), "Creative Blocks & Tools (Page %d/%d) - Tap to equip:", creativePage_ + 1, totalPages);
        ui_.drawText(hdr, invX, topAreaY - 1.f, 1.0f, {218, 228, 246, 255});
        ui_.drawButton({px + pw - 96.f, topAreaY - 3.f, 40.f, 16.f}, "< PREV");
        ui_.drawButton({px + pw - 52.f, topAreaY - 3.f, 40.f, 16.f}, "NEXT >");

        for (int i = 0; i < perPage; i++) {
            int idx = creativePage_ * perPage + i;
            if (idx >= (int)cat.size()) break;
            int col = i % 12, row = i / 12;
            float sx = invX + col * (slotSz + 2.f);
            float sy = topAreaY + 15.f + row * (slotSz + 2.f);
            ui_.drawAtlasTile(tile::SLOT, sx, sy, slotSz, slotSz);
            ItemId id = cat[idx];
            uint8_t cnt = Items::get(id).maxStack;
            ui_.drawItemStack({id, cnt, 0}, sx, sy, slotSz);
        }
    }

    // Player 27-slot backpack + 9-slot hotbar at bottom of modal (9 columns, centered or left-aligned)
    float bagX = px + (pw - (9 * slotSz + 8 * 2.f)) * 0.5f;
    for (int r = 0; r < 3; r++) {
        for (int c = 0; c < 9; c++) {
            int slotIdx = 9 + r * 9 + c;
            float sx = bagX + c * (slotSz + 2.f);
            float sy = bagTopY + r * (slotSz + 2.f);
            ui_.drawAtlasTile(tile::SLOT, sx, sy, slotSz, slotSz);
            ui_.drawItemStack(player_.inventory.slot(slotIdx), sx, sy, slotSz);
            if (slotIdx == selectedInvSlot_) {
                ui_.drawAtlasTile(tile::SLOT_SELECTED, sx - 1.f, sy - 1.f, slotSz + 2.f, slotSz + 2.f);
            }
        }
    }
    for (int c = 0; c < 9; c++) {
        float sx = bagX + c * (slotSz + 2.f);
        ui_.drawAtlasTile(tile::SLOT, sx, invBottomY, slotSz, slotSz);
        ui_.drawItemStack(player_.inventory.slot(c), sx, invBottomY, slotSz);
        if (c == selectedInvSlot_) {
            ui_.drawAtlasTile(tile::SLOT_SELECTED, sx - 1.f, invBottomY - 1.f, slotSz + 2.f, slotSz + 2.f);
        }
    }

    // Selected slot label
    const ItemStack& selSt = player_.inventory.slot(selectedInvSlot_);
    if (!selSt.empty()) {
        ui_.drawText(Items::get(selSt.id).name, bagX + 260.f, bagTopY - 12.f, 1.05f, {255, 224, 128, 255});
    }
}

void Game::renderPauseOverlay() {
    float W = ui_.width(), H = ui_.height();
    ui_.drawRect(0, 0, W, H, {12, 16, 26, 168});

    float pw = 224.f, ph = 204.f;
    float px = (W - pw) * 0.5f, py = (H - ph) * 0.5f;
    ui_.drawPanel(px, py, pw, ph);
    ui_.drawTextCentered("GAME PAUSED", W * 0.5f, py + 12.f, 1.85f, {255, 212, 98, 255});

    float bx = px + 20.f, bw = pw - 40.f;
    ui_.drawButton({bx, py + 38.f, bw, 28.f}, "RESUME GAME", false, true);
    ui_.drawButton({bx, py + 72.f, bw, 28.f},
                   player_.mode == GameMode::Survival ? "MODE: SURVIVAL (TAP)" : "MODE: CREATIVE (TAP)");
    ui_.drawButton({bx, py + 106.f, bw, 28.f}, "SETTINGS");
    ui_.drawButton({bx, py + 140.f, bw, 28.f}, "SAVE & TITLE");

    if (toastTimer_ > 0.f && !toastText_.empty()) {
        ui_.drawTextCentered(toastText_.c_str(), W * 0.5f, py + 178.f, 1.05f, {168, 240, 158, 255});
    }
}

void Game::renderSettingsOverlay() {
    float W = ui_.width(), H = ui_.height();
    ui_.drawRect(0, 0, W, H, {14, 18, 28, 188});

    float pw = std::min(W - 36.f, 420.f), ph = H - 24.f;
    float px = (W - pw) * 0.5f, py = 12.f;
    ui_.drawPanel(px, py, pw, ph);
    ui_.drawTextCentered("FORGE SETTINGS", W * 0.5f, py + 10.f, 1.85f, {255, 212, 98, 255});

    float lx = px + 18.f, rx = px + pw - 134.f;
    auto rowStepper = [&](float y, const char* label, const char* val) {
        ui_.drawText(label, lx, y + 6.f, 1.2f, {226, 232, 246, 255});
        ui_.drawButton({rx, y, 28.f, 22.f}, "-");
        ui_.drawTextCentered(val, rx + 58.f, y + 6.f, 1.2f, {255, 220, 122, 255});
        ui_.drawButton({rx + 88.f, y, 28.f, 22.f}, "+");
    };

    char buf[48];
    std::snprintf(buf, sizeof(buf), "%d Chunks", settings_.renderDistance);
    rowStepper(py + 36.f, "Render Distance", buf);

    std::snprintf(buf, sizeof(buf), "%.0f%%", settings_.sensitivity * 100.f);
    rowStepper(py + 66.f, "Touch Sensitivity", buf);

    std::snprintf(buf, sizeof(buf), "%.0f%%", settings_.masterVolume * 100.f);
    rowStepper(py + 96.f, "Master Volume", buf);

    std::snprintf(buf, sizeof(buf), "%.0f%%", settings_.controls.buttonScale * 100.f);
    rowStepper(py + 126.f, "Touch Button Size", buf);

    float hw = (pw - 44.f) * 0.5f;
    ui_.drawButton({lx, py + 158.f, hw, 24.f},
                   settings_.showStats ? "STATS HUD: ON" : "STATS HUD: OFF", false, settings_.showStats);
    ui_.drawButton({lx + hw + 8.f, py + 158.f, hw, 24.f},
                   settings_.tapWorldActions ? "TAP WORLD: ON" : "TAP WORLD: OFF", false, settings_.tapWorldActions);

    ui_.drawButton({lx, py + 190.f, pw - 36.f, 26.f}, "CUSTOMIZE CONTROL LAYOUT", false, true);
    ui_.drawButton({px + pw * 0.5f - 64.f, py + ph - 34.f, 128.f, 26.f}, "SAVE & BACK");
}

void Game::renderControlEditorOverlay() {
    float W = ui_.width(), H = ui_.height();
    ui_.drawRect(0, 0, W, H, {12, 16, 24, 150});

    ui_.drawPanel(W * 0.5f - 148.f, 10.f, 296.f, 58.f);
    ui_.drawTextCentered("DRAG CONTROLS TO REPOSITION", W * 0.5f, 16.f, 1.2f, {255, 214, 98, 255});
    ui_.drawButton({W * 0.5f - 134.f, 36.f, 126.f, 24.f}, "RESET DEFAULT");
    ui_.drawButton({W * 0.5f + 8.f, 36.f, 126.f, 24.f}, "DONE", false, true);

    touch_.renderHUDControls(ui_, player_, settings_, true);
}

void Game::renderAboutOverlay() {
    float W = ui_.width(), H = ui_.height();
    ui_.drawRect(0, 0, W, H, {14, 18, 28, 192});

    float pw = std::min(W - 36.f, 430.f), ph = H - 28.f;
    float px = (W - pw) * 0.5f, py = 14.f;
    ui_.drawPanel(px, py, pw, ph);

    ui_.drawAtlasTile(tile::LOGO_ANVIL, px + 14.f, py + 10.f, 28.f, 28.f);
    ui_.drawText("FORGE CRAFT v1.0", px + 48.f, py + 14.f, 1.85f, {255, 210, 92, 255});
    ui_.drawText("Powered by Custom C++17 Forge Engine (Zero Third-Party Game Engines)", px + 48.f, py + 30.f, 0.95f, {178, 232, 255, 255});

    char glLine[96];
    std::snprintf(glLine, sizeof(glLine), "Renderer: Native OpenGL ES %s | Greedy Meshing + Smooth AO + Frustum Culling",
                  worldRenderer_.glCaps().isGLES3 ? "3.0 (ES 2.0 Baseline)" : "2.0");
    ui_.drawText(glLine, px + 18.f, py + 54.f, 1.0f, {222, 230, 246, 255});
    ui_.drawText("World: Seeded Perlin/Ridged Biomes (Peaks, Forest, Desert, Ocean, Caves, Ores)", px + 18.f, py + 72.f, 1.0f, {222, 230, 246, 255});
    ui_.drawText("Gameplay: Survival & Creative, 2x2/3x3 Crafting, Furnace Smelting, Mobs & Drops", px + 18.f, py + 90.f, 1.0f, {222, 230, 246, 255});
    ui_.drawText("Audio & Assets: 100% Original Procedural Pixel Art & OpenSL ES Software Mixer", px + 18.f, py + 108.f, 1.0f, {222, 230, 246, 255});
    ui_.drawText("Controls: Left Joystick + Right Touch Look, MINE/USE/JMP/SNK/RUN & Custom Layout", px + 18.f, py + 126.f, 1.0f, {222, 230, 246, 255});

    ui_.drawButton({W * 0.5f - 64.f, py + ph - 36.f, 128.f, 26.f}, "BACK", false, true);
}

void Game::renderDeathOverlay() {
    float W = ui_.width(), H = ui_.height();
    ui_.drawRect(0, 0, W, H, {124, 14, 16, 172});
    ui_.drawTextCentered("YOU FELL IN THE FORGE!", W * 0.5f, H * 0.28f, 2.4f, {255, 236, 224, 255});
    float bw = 172.f, bx = (W - bw) * 0.5f;
    ui_.drawButton({bx, H * 0.48f, bw, 30.f}, "RESPAWN", false, true);
    ui_.drawButton({bx, H * 0.48f + 38.f, bw, 30.f}, "SAVE & TITLE");
}

void Game::handleMenuTouch(const UITouchEvent& ev) {
    float W = ui_.width(), H = ui_.height();
    auto clickSnd = [&]() { audio_.play(SoundId::Click, 0.6f, 1.0f); };

    if (screen_ == GameScreen::MainMenu) {
        float bw = 186.f, bh = 30.f, bx = W * 0.5f - bw * 0.5f, by = H * 0.42f;
        if (UIRect{bx, by, bw, bh}.contains(ev.x, ev.y)) {
            clickSnd();
            refreshWorldList();
            screen_ = GameScreen::WorldSelect;
        } else if (UIRect{bx, by + 36.f, bw, bh}.contains(ev.x, ev.y)) {
            clickSnd();
            settingsReturnScreen_ = GameScreen::MainMenu;
            screen_ = GameScreen::Settings;
        } else if (UIRect{bx, by + 72.f, (bw - 6.f) * 0.5f, bh}.contains(ev.x, ev.y)) {
            clickSnd();
            screen_ = GameScreen::About;
        } else if (UIRect{bx + (bw + 6.f) * 0.5f, by + 72.f, (bw - 6.f) * 0.5f, bh}.contains(ev.x, ev.y)) {
            clickSnd();
            platform_.quit();
        }
        return;
    }

    if (screen_ == GameScreen::WorldSelect) {
        float pw = std::min(W - 36.f, 440.f), ph = H - 28.f;
        float px = (W - pw) * 0.5f, py = 14.f;
        float listX = px + 14.f, listY = py + 34.f, listW = pw - 28.f, rowH = 38.f;
        int maxRows = std::max(1, (int)((ph - 88.f) / (rowH + 4.f)));

        for (int r = 0; r < maxRows; r++) {
            int idx = worldListScroll_ + r;
            if (idx >= (int)worldList_.size()) break;
            if (UIRect{listX, listY + r * (rowH + 4.f), listW, rowH}.contains(ev.x, ev.y)) {
                clickSnd();
                if (selectedWorldIdx_ == idx) {
                    loadExistingWorld(worldList_[idx].id);
                } else {
                    selectedWorldIdx_ = idx;
                }
                return;
            }
        }

        float by = py + ph - 36.f;
        float bw = (pw - 40.f) / 4.f;
        if (!worldList_.empty() && UIRect{px + 10.f, by, bw, 26.f}.contains(ev.x, ev.y)) {
            clickSnd();
            loadExistingWorld(worldList_[selectedWorldIdx_].id);
        } else if (UIRect{px + 16.f + bw, by, bw, 26.f}.contains(ev.x, ev.y)) {
            clickSnd();
            char sbuf[32];
            std::snprintf(sbuf, sizeof(sbuf), "%u", (unsigned)(100000 + uiRng_.nextInt(899999)));
            createSeedStr_ = sbuf;
            char nbuf[32];
            std::snprintf(nbuf, sizeof(nbuf), "Forge World %d", (int)worldList_.size() + 1);
            createName_ = nbuf;
            screen_ = GameScreen::WorldCreate;
        } else if (!worldList_.empty() && UIRect{px + 22.f + bw * 2.f, by, bw, 26.f}.contains(ev.x, ev.y)) {
            clickSnd();
            WorldSave::deleteWorld(platform_.storageDir(), worldList_[selectedWorldIdx_].id);
            refreshWorldList();
        } else if (UIRect{px + 28.f + bw * 3.f, by, bw, 26.f}.contains(ev.x, ev.y)) {
            clickSnd();
            screen_ = GameScreen::MainMenu;
        }
        return;
    }

    if (screen_ == GameScreen::WorldCreate) {
        float pw = std::min(W - 44.f, 410.f), ph = H - 32.f;
        float px = (W - pw) * 0.5f, py = 16.f;
        float fx = px + 18.f, fw = pw - 36.f;
        float mw = (fw - 8.f) * 0.5f;

        if (UIRect{fx, py + 50.f, fw - 62.f, 26.f}.contains(ev.x, ev.y)) {
            clickSnd();
            platform_.requestTextInput(1, "Enter World Name", createName_);
        } else if (UIRect{fx + fw - 56.f, py + 50.f, 56.f, 26.f}.contains(ev.x, ev.y)) {
            clickSnd();
            static const char* kNames[] = {"Ironpeak Valley", "Emberfall Wilds", "Cinderholm", "Obsidian Reach", "Sunforge Isles", "Starlight Basin"};
            createName_ = kNames[uiRng_.nextInt(6)];
        } else if (UIRect{fx, py + 100.f, fw - 62.f, 26.f}.contains(ev.x, ev.y)) {
            clickSnd();
            platform_.requestTextInput(2, "Enter World Seed", createSeedStr_);
        } else if (UIRect{fx + fw - 56.f, py + 100.f, 56.f, 26.f}.contains(ev.x, ev.y)) {
            clickSnd();
            char sb[32];
            std::snprintf(sb, sizeof(sb), "%u", (unsigned)(100000 + uiRng_.nextInt(8999999)));
            createSeedStr_ = sb;
        } else if (UIRect{fx, py + 150.f, mw, 28.f}.contains(ev.x, ev.y)) {
            clickSnd();
            createMode_ = GameMode::Survival;
        } else if (UIRect{fx + mw + 8.f, py + 150.f, mw, 28.f}.contains(ev.x, ev.y)) {
            clickSnd();
            createMode_ = GameMode::Creative;
        } else if (UIRect{fx, py + ph - 38.f, fw * 0.62f, 28.f}.contains(ev.x, ev.y)) {
            clickSnd();
            startNewWorld(createName_, parseSeedString(createSeedStr_), createMode_);
        } else if (UIRect{fx + fw * 0.65f, py + ph - 38.f, fw * 0.35f, 28.f}.contains(ev.x, ev.y)) {
            clickSnd();
            screen_ = GameScreen::WorldSelect;
        }
        return;
    }

    if (screen_ == GameScreen::Paused) {
        float pw = 224.f, ph = 204.f;
        float px = (W - pw) * 0.5f, py = (H - ph) * 0.5f;
        float bx = px + 20.f, bw = pw - 40.f;
        if (UIRect{bx, py + 38.f, bw, 28.f}.contains(ev.x, ev.y)) {
            clickSnd();
            screen_ = GameScreen::Playing;
        } else if (UIRect{bx, py + 72.f, bw, 28.f}.contains(ev.x, ev.y)) {
            clickSnd();
            player_.setGameMode(player_.mode == GameMode::Survival ? GameMode::Creative : GameMode::Survival);
            saveActiveWorld();
            toastText_ = (player_.mode == GameMode::Creative) ? "Switched to Creative" : "Switched to Survival";
            toastTimer_ = 2.0f;
        } else if (UIRect{bx, py + 106.f, bw, 28.f}.contains(ev.x, ev.y)) {
            clickSnd();
            settingsReturnScreen_ = GameScreen::Paused;
            screen_ = GameScreen::Settings;
        } else if (UIRect{bx, py + 140.f, bw, 28.f}.contains(ev.x, ev.y)) {
            clickSnd();
            saveActiveWorld();
            initPanoramaWorld();
            screen_ = GameScreen::MainMenu;
        }
        return;
    }

    if (screen_ == GameScreen::Settings) {
        float pw = std::min(W - 36.f, 420.f), ph = H - 24.f;
        float px = (W - pw) * 0.5f, py = 12.f;
        float lx = px + 18.f, rx = px + pw - 134.f;

        if (UIRect{rx, py + 36.f, 28.f, 22.f}.contains(ev.x, ev.y)) { clickSnd(); settings_.renderDistance = std::max(3, settings_.renderDistance - 1); }
        if (UIRect{rx + 88.f, py + 36.f, 28.f, 22.f}.contains(ev.x, ev.y)) { clickSnd(); settings_.renderDistance = std::min(8, settings_.renderDistance + 1); }

        if (UIRect{rx, py + 66.f, 28.f, 22.f}.contains(ev.x, ev.y)) { clickSnd(); settings_.sensitivity = clampf(settings_.sensitivity - 0.15f, 0.4f, 2.2f); }
        if (UIRect{rx + 88.f, py + 66.f, 28.f, 22.f}.contains(ev.x, ev.y)) { clickSnd(); settings_.sensitivity = clampf(settings_.sensitivity + 0.15f, 0.4f, 2.2f); }

        if (UIRect{rx, py + 96.f, 28.f, 22.f}.contains(ev.x, ev.y)) {
            clickSnd();
            settings_.masterVolume = clampf(settings_.masterVolume - 0.1f, 0.f, 1.f);
            audio_.setMasterVolume(settings_.masterVolume);
        }
        if (UIRect{rx + 88.f, py + 96.f, 28.f, 22.f}.contains(ev.x, ev.y)) {
            clickSnd();
            settings_.masterVolume = clampf(settings_.masterVolume + 0.1f, 0.f, 1.f);
            audio_.setMasterVolume(settings_.masterVolume);
        }

        if (UIRect{rx, py + 126.f, 28.f, 22.f}.contains(ev.x, ev.y)) { clickSnd(); settings_.controls.buttonScale = clampf(settings_.controls.buttonScale - 0.1f, 0.75f, 1.35f); }
        if (UIRect{rx + 88.f, py + 126.f, 28.f, 22.f}.contains(ev.x, ev.y)) { clickSnd(); settings_.controls.buttonScale = clampf(settings_.controls.buttonScale + 0.1f, 0.75f, 1.35f); }

        float hw = (pw - 44.f) * 0.5f;
        if (UIRect{lx, py + 158.f, hw, 24.f}.contains(ev.x, ev.y)) { clickSnd(); settings_.showStats = !settings_.showStats; }
        if (UIRect{lx + hw + 8.f, py + 158.f, hw, 24.f}.contains(ev.x, ev.y)) { clickSnd(); settings_.tapWorldActions = !settings_.tapWorldActions; }

        if (UIRect{lx, py + 190.f, pw - 36.f, 26.f}.contains(ev.x, ev.y)) {
            clickSnd();
            screen_ = GameScreen::ControlEditor;
        } else if (UIRect{px + pw * 0.5f - 64.f, py + ph - 34.f, 128.f, 26.f}.contains(ev.x, ev.y)) {
            clickSnd();
            WorldSave::saveSettings(platform_.storageDir(), settings_);
            screen_ = settingsReturnScreen_;
        }
        return;
    }

    if (screen_ == GameScreen::ControlEditor) {
        if (UIRect{W * 0.5f - 134.f, 36.f, 126.f, 24.f}.contains(ev.x, ev.y)) {
            clickSnd();
            settings_.controls.resetDefaults();
        } else if (UIRect{W * 0.5f + 8.f, 36.f, 126.f, 24.f}.contains(ev.x, ev.y)) {
            clickSnd();
            WorldSave::saveSettings(platform_.storageDir(), settings_);
            screen_ = GameScreen::Settings;
        }
        return;
    }

    if (screen_ == GameScreen::About) {
        float ph = H - 28.f, py = 14.f;
        if (UIRect{W * 0.5f - 64.f, py + ph - 36.f, 128.f, 26.f}.contains(ev.x, ev.y)) {
            clickSnd();
            screen_ = GameScreen::MainMenu;
        }
        return;
    }

    if (screen_ == GameScreen::DeathScreen) {
        float bw = 172.f, bx = (W - bw) * 0.5f;
        if (UIRect{bx, H * 0.48f, bw, 30.f}.contains(ev.x, ev.y)) {
            clickSnd();
            player_.respawn(world_);
            screen_ = GameScreen::Playing;
        } else if (UIRect{bx, H * 0.48f + 38.f, bw, 30.f}.contains(ev.x, ev.y)) {
            clickSnd();
            player_.respawn(world_);
            saveActiveWorld();
            initPanoramaWorld();
            screen_ = GameScreen::MainMenu;
        }
    }
}

void Game::handleInventoryTouch(const UITouchEvent& ev) {
    float W = ui_.width(), H = ui_.height();
    float pw = std::min(W - 24.f, 470.f), ph = std::min(H - 16.f, 344.f);
    float px = (W - pw) * 0.5f, py = (H - ph) * 0.5f;
    auto clickSnd = [&]() { audio_.play(SoundId::Click, 0.55f, 1.05f); };

    // Close button or tap outside panel
    if (UIRect{px + pw - 58.f, py + 7.f, 48.f, 22.f}.contains(ev.x, ev.y) ||
        !UIRect{px, py, pw, ph}.contains(ev.x, ev.y)) {
        clickSnd();
        returnCraftGridToInventory();
        screen_ = GameScreen::Playing;
        return;
    }

    // Tabs
    if (UIRect{px + 10.f, py + 7.f, 112.f, 22.f}.contains(ev.x, ev.y)) {
        clickSnd(); invTab_ = InvTab::Craft; return;
    }
    if (nearFurnace_ && UIRect{px + 126.f, py + 7.f, 98.f, 22.f}.contains(ev.x, ev.y)) {
        clickSnd(); invTab_ = InvTab::Furnace; return;
    }
    if (player_.mode == GameMode::Creative && UIRect{px + 228.f, py + 7.f, 106.f, 22.f}.contains(ev.x, ev.y)) {
        clickSnd(); invTab_ = InvTab::Creative; return;
    }

    const float slotSz = 26.f;
    const float invX = px + 12.f;
    const float invBottomY = py + ph - 34.f;
    const float bagTopY = invBottomY - 3.f * (slotSz + 2.f) - 5.f;
    const float bagX = px + (pw - (9 * slotSz + 8 * 2.f)) * 0.5f;
    const float topAreaY = py + 34.f;

    // 1. Check 36 inventory slots (select or swap!)
    auto checkInvSlot = [&](int idx, float sx, float sy) -> bool {
        if (!UIRect{sx, sy, slotSz, slotSz}.contains(ev.x, ev.y)) return false;
        clickSnd();
        if (selectedInvSlot_ == idx) return true;
        if (!player_.inventory.slot(selectedInvSlot_).empty() && invTab_ != InvTab::Creative) {
            player_.inventory.swapSlots(selectedInvSlot_, idx);
            selectedInvSlot_ = idx;
        } else {
            selectedInvSlot_ = idx;
        }
        if (selectedInvSlot_ < Inventory::kHotbarSlots) {
            player_.inventory.selectHotbar(selectedInvSlot_);
        }
        return true;
    };

    for (int r = 0; r < 3; r++)
        for (int c = 0; c < 9; c++)
            if (checkInvSlot(9 + r * 9 + c, bagX + c * (slotSz + 2.f), bagTopY + r * (slotSz + 2.f))) return;
    for (int c = 0; c < 9; c++)
        if (checkInvSlot(c, bagX + c * (slotSz + 2.f), invBottomY)) return;

    // 2. Tab-specific upper area interactions
    if (invTab_ == InvTab::Craft) {
        int gDim = nearCraftingTable_ ? 3 : 2;
        float gx = invX + 6.f, gy = topAreaY + (gDim == 3 ? 4.f : 16.f);
        for (int r = 0; r < gDim; r++) {
            for (int c = 0; c < gDim; c++) {
                float sx = gx + c * (slotSz + 2.f), sy = gy + r * (slotSz + 2.f);
                if (UIRect{sx, sy, slotSz, slotSz}.contains(ev.x, ev.y)) {
                    clickSnd();
                    ItemStack& cell = craftGrid_[r * 3 + c];
                    ItemStack& src = player_.inventory.slot(selectedInvSlot_);
                    if (!src.empty() && (cell.empty() || (cell.id == src.id && cell.count < Items::get(cell.id).maxStack))) {
                        if (cell.empty()) cell = {src.id, 1, src.damage};
                        else cell.count++;
                        if (player_.mode == GameMode::Survival) {
                            player_.inventory.consumeFromSlot(selectedInvSlot_, 1);
                        }
                    } else if (!cell.empty()) {
                        player_.inventory.add(cell.id, cell.count, cell.damage);
                        cell.clear();
                    }
                    return;
                }
            }
        }

        // Output slot tap -> craft!
        float outX = gx + 3 * (slotSz + 2.f) + 18.f, outY = topAreaY + 28.f;
        if (UIRect{outX - 2.f, outY - 2.f, slotSz + 6.f, slotSz + 6.f}.contains(ev.x, ev.y)) {
            ItemId gIds[9];
            for (int i = 0; i < 9; i++) gIds[i] = craftGrid_[i].empty() ? (ItemId)item::NONE : craftGrid_[i].id;
            if (const CraftingRecipe* matched = CraftingSystem::matchGrid(gIds, nearCraftingTable_)) {
                int rem = player_.inventory.add(matched->resultId, matched->resultCount);
                if (rem == 0) {
                    for (auto& cell : craftGrid_) {
                        if (!cell.empty()) {
                            if (cell.count <= 1) cell.clear();
                            else cell.count--;
                        }
                    }
                    audio_.play(SoundId::Pop, 0.7f, 1.15f);
                }
            }
            return;
        }

        if (UIRect{gx, topAreaY + 88.f, 84.f, 18.f}.contains(ev.x, ev.y)) {
            clickSnd();
            returnCraftGridToInventory();
            return;
        }

        // Quick Forge Recipe List scroll & 1-tap craft
        float rx = px + 178.f, ry = topAreaY + 2.f, rw = pw - 190.f;
        if (UIRect{rx + rw - 46.f, ry + 2.f, 20.f, 15.f}.contains(ev.x, ev.y)) {
            clickSnd(); recipeScroll_ = std::max(0, recipeScroll_ - 1); return;
        }
        if (UIRect{rx + rw - 23.f, ry + 2.f, 20.f, 15.f}.contains(ev.x, ev.y)) {
            clickSnd(); recipeScroll_++; return;
        }

        const auto& allRec = CraftingSystem::recipes();
        std::vector<const CraftingRecipe*> avail;
        for (const auto& r : allRec) {
            if (!nearCraftingTable_ && r.requires3x3) continue;
            avail.push_back(&r);
        }
        std::stable_sort(avail.begin(), avail.end(), [&](const CraftingRecipe* a, const CraftingRecipe* b) {
            bool ca = CraftingSystem::canQuickCraft(*a, player_.inventory, nearCraftingTable_);
            bool cb = CraftingSystem::canQuickCraft(*b, player_.inventory, nearCraftingTable_);
            return ca && !cb;
        });
        for (int i = 0; i < 3 && (recipeScroll_ + i) < (int)avail.size(); i++) {
            float iy = ry + 20.f + i * 27.f;
            if (UIRect{rx + 4.f, iy, rw - 8.f, 25.f}.contains(ev.x, ev.y)) {
                const CraftingRecipe* r = avail[recipeScroll_ + i];
                if (player_.mode == GameMode::Creative) {
                    player_.inventory.add(r->resultId, r->resultCount);
                    audio_.play(SoundId::Pop, 0.7f, 1.15f);
                } else if (CraftingSystem::executeQuickCraft(*r, player_.inventory, nearCraftingTable_)) {
                    audio_.play(SoundId::Pop, 0.7f, 1.15f);
                } else {
                    clickSnd();
                }
                return;
            }
        }
    } else if (invTab_ == InvTab::Furnace) {
        float fx = px + 36.f, fy = topAreaY + 10.f;
        auto transferSlot = [&](ItemStack& fslot) {
            ItemStack& src = player_.inventory.slot(selectedInvSlot_);
            if (!src.empty() && (fslot.empty() || fslot.id == src.id)) {
                int mx = Items::get(src.id).maxStack;
                int cur = fslot.empty() ? 0 : fslot.count;
                int take = std::min(mx - cur, (int)src.count);
                if (take > 0) {
                    if (fslot.empty()) fslot = {src.id, (uint8_t)take, src.damage};
                    else fslot.count = (uint8_t)(fslot.count + take);
                    if (player_.mode == GameMode::Survival) player_.inventory.consumeFromSlot(selectedInvSlot_, take);
                }
            } else if (!fslot.empty()) {
                int rem = player_.inventory.add(fslot.id, fslot.count, fslot.damage);
                if (rem <= 0) fslot.clear();
                else fslot.count = (uint8_t)rem;
            }
        };
        if (UIRect{fx, fy + 13.f, 30.f, 30.f}.contains(ev.x, ev.y)) {
            clickSnd(); transferSlot(furnace_.input); return;
        }
        if (UIRect{fx, fy + 63.f, 30.f, 30.f}.contains(ev.x, ev.y)) {
            clickSnd(); transferSlot(furnace_.fuel); return;
        }
        float ox = fx + 236.f, oy = fy + 26.f;
        if (UIRect{ox - 2.f, oy - 2.f, 36.f, 36.f}.contains(ev.x, ev.y) && !furnace_.output.empty()) {
            int rem = player_.inventory.add(furnace_.output.id, furnace_.output.count);
            if (rem <= 0) furnace_.output.clear();
            else furnace_.output.count = (uint8_t)rem;
            audio_.play(SoundId::LevelUp, 0.55f, 1.1f);
            return;
        }
    } else {
        // Creative catalog interactions
        if (UIRect{px + pw - 96.f, topAreaY - 3.f, 40.f, 16.f}.contains(ev.x, ev.y)) {
            clickSnd(); creativePage_ = std::max(0, creativePage_ - 1); return;
        }
        if (UIRect{px + pw - 52.f, topAreaY - 3.f, 40.f, 16.f}.contains(ev.x, ev.y)) {
            clickSnd(); creativePage_++; return;
        }
        const auto& cat = Inventory::creativeCatalog();
        for (int i = 0; i < 36; i++) {
            int idx = creativePage_ * 36 + i;
            if (idx >= (int)cat.size()) break;
            float sx = invX + (i % 12) * (slotSz + 2.f);
            float sy = topAreaY + 15.f + (i / 12) * (slotSz + 2.f);
            if (UIRect{sx, sy, slotSz, slotSz}.contains(ev.x, ev.y)) {
                ItemId id = cat[idx];
                player_.inventory.slot(selectedInvSlot_) = {id, Items::get(id).maxStack, 0};
                audio_.play(SoundId::Pop, 0.65f, 1.15f);
                return;
            }
        }
    }
}

}  // namespace forge
