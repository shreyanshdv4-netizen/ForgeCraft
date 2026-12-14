// Forge Engine - unified item & block-item definitions.
// IDs 1..block::COUNT-1 correspond 1:1 with placeable BlockIds.
// IDs >= 100 are materials, food, tools, and weapons.
#pragma once
#include <cstdint>
#include "../voxel/Block.h"

namespace forge {

using ItemId = uint16_t;

namespace item {
enum : ItemId {
    NONE = 0,
    // 1..block::COUNT-1 are BlockIds directly.

    STICK = 100,
    COAL = 101,
    IRON_INGOT = 102,
    GOLD_INGOT = 103,
    DIAMOND = 104,
    APPLE = 105,
    RAW_MEAT = 106,
    COOKED_MEAT = 107,
    BREAD = 108,
    FEATHER = 109,
    BONE = 110,
    ROTTEN_FLESH = 111,
    RAW_CHICKEN = 112,
    COOKED_CHICKEN = 113,
    STRING = 114,
    FLINT = 115,

    PICKAXE_WOOD = 120, PICKAXE_STONE = 121, PICKAXE_IRON = 122, PICKAXE_GOLD = 123, PICKAXE_DIAMOND = 124,
    AXE_WOOD = 125,     AXE_STONE = 126,     AXE_IRON = 127,     AXE_GOLD = 128,     AXE_DIAMOND = 129,
    SHOVEL_WOOD = 130,  SHOVEL_STONE = 131,  SHOVEL_IRON = 132,  SHOVEL_GOLD = 133,  SHOVEL_DIAMOND = 134,
    SWORD_WOOD = 135,   SWORD_STONE = 136,   SWORD_IRON = 137,   SWORD_GOLD = 138,   SWORD_DIAMOND = 139,

    MAX_ID = 160
};
}  // namespace item

struct ItemDef {
    const char* name = "";
    uint8_t iconTile = 0;      // tile in atlas.tga
    bool isBlock = false;
    BlockId blockId = 0;
    uint8_t maxStack = 64;
    ToolType tool = ToolType::None;
    uint8_t tier = 0;          // 1=wood, 2=stone, 3=iron, 4=gold, 5=diamond
    float miningSpeed = 1.0f;
    float attackDamage = 1.0f; // half-hearts (player base fist = 1.0)
    uint16_t maxDurability = 0;
    uint8_t foodRestore = 0;   // half-shanks restored when eaten
    float fuelSeconds = 0.0f;  // furnace burn duration
};

struct ItemStack {
    ItemId id = item::NONE;
    uint8_t count = 0;
    uint16_t damage = 0;  // tool wear (0 = fresh, >= maxDurability breaks)

    bool empty() const { return id == item::NONE || count == 0; }
    void clear() { id = item::NONE; count = 0; damage = 0; }
};

class Items {
public:
    static void init();
    static const ItemDef& get(ItemId id);
    static bool isValid(ItemId id);
    static bool isTool(ItemId id) { return get(id).maxDurability > 0; }
    static bool isFood(ItemId id) { return get(id).foodRestore > 0; }
    static bool isPlaceable(ItemId id) { return get(id).isBlock && get(id).blockId != block::AIR; }

private:
    static ItemDef defs_[item::MAX_ID];
};

}  // namespace forge
