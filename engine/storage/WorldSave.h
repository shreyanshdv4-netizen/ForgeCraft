// Forge Engine - persistent world save/load & settings storage with atomic writes and RLE compression.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "../crafting/Crafting.h"
#include "../player/Player.h"
#include "../world/World.h"

namespace forge {

struct ControlLayoutConfig {
    float joyNormX = 0.13f;     // normalized [0.06 .. 0.45] of UI width
    float joyNormY = 0.75f;     // normalized [0.35 .. 0.90] of UI height
    float actionNormX = 0.88f;  // Jump / Sneak / Fly cluster X
    float actionNormY = 0.72f;
    float mineNormX = 0.75f;    // Mine / Place cluster X
    float mineNormY = 0.76f;
    float buttonScale = 1.0f;   // 0.75 .. 1.35

    void resetDefaults() { *this = ControlLayoutConfig{}; }
};

struct GameSettings {
    int renderDistance = 4;     // 3..8 chunks
    float sensitivity = 1.0f;   // 0.35..2.4
    float masterVolume = 0.85f; // 0..1
    float uiScale = 1.0f;       // 0.80..1.25
    bool showStats = true;
    bool tapWorldActions = true;
    ControlLayoutConfig controls;
};

struct WorldSummary {
    std::string id;       // file stem (e.g. "world_1")
    std::string name;     // display name
    uint64_t seed = 0;
    GameMode mode = GameMode::Survival;
    int dayCount = 1;
};

class WorldSave {
public:
    static bool saveWorld(const std::string& storageRoot,
                          const std::string& worldId,
                          const std::string& worldName,
                          World& world,
                          const Player& player,
                          const FurnaceState& furnace);

    static bool loadWorld(const std::string& storageRoot,
                          const std::string& worldId,
                          std::string& outWorldName,
                          World& world,
                          Player& player,
                          FurnaceState& furnace);

    static std::vector<WorldSummary> listWorlds(const std::string& storageRoot);
    static bool deleteWorld(const std::string& storageRoot, const std::string& worldId);
    static std::string makeUniqueWorldId(const std::string& storageRoot);

    static bool saveSettings(const std::string& storageRoot, const GameSettings& settings);
    static bool loadSettings(const std::string& storageRoot, GameSettings& settings);

    // Exposed for unit testing RLE chunk codec.
    static void encodeRLE(const BlockId* blocks, size_t len, std::vector<uint8_t>& out);
    static bool decodeRLE(const uint8_t* data, size_t dataLen, std::vector<BlockId>& out, size_t expectedLen);
};

}  // namespace forge
