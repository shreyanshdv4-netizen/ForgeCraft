#include "Item.h"
#include "../renderer/AtlasTiles.h"

namespace forge {

ItemDef Items::defs_[item::MAX_ID];

void Items::init() {
    for (int i = 0; i < item::MAX_ID; i++) defs_[i] = ItemDef{};

    // Register every block as a corresponding placeable item (ID == BlockId).
    for (int b = 1; b < block::COUNT; b++) {
        const BlockDef& bd = Blocks::get((BlockId)b);
        ItemDef& d = defs_[b];
        d.name = bd.name;
        // Front face (4:+Z) gives crafting table / furnace front icon; cross/torch uses tile[0].
        d.iconTile = bd.tiles[4];
        d.isBlock = true;
        d.blockId = (BlockId)b;
        d.maxStack = 64;
        if (b == block::LOG || b == block::BIRCH_LOG || b == block::PLANKS || b == block::CRAFTING_TABLE)
            d.fuelSeconds = 15.0f;
        else if (b == block::COAL_BLOCK)
            d.fuelSeconds = 160.0f;
    }

    auto regMat = [](ItemId id, const char* name, uint8_t tileIdx, float fuel = 0.f, uint8_t food = 0) {
        ItemDef& d = defs_[id];
        d.name = name;
        d.iconTile = tileIdx;
        d.maxStack = 64;
        d.fuelSeconds = fuel;
        d.foodRestore = food;
    };

    regMat(item::STICK, "Stick", tile::STICK, 5.0f);
    regMat(item::COAL, "Coal", tile::COAL, 80.0f);
    regMat(item::IRON_INGOT, "Iron Ingot", tile::IRON_INGOT);
    regMat(item::GOLD_INGOT, "Gold Ingot", tile::GOLD_INGOT);
    regMat(item::DIAMOND, "Diamond", tile::DIAMOND);
    regMat(item::APPLE, "Apple", tile::APPLE, 0.f, 4);
    regMat(item::RAW_MEAT, "Raw Meat", tile::RAW_MEAT, 0.f, 3);
    regMat(item::COOKED_MEAT, "Cooked Steak", tile::COOKED_MEAT, 0.f, 8);
    regMat(item::BREAD, "Bread", tile::BREAD, 0.f, 5);
    regMat(item::FEATHER, "Feather", tile::FEATHER);
    regMat(item::BONE, "Bone", tile::BONE);
    regMat(item::ROTTEN_FLESH, "Rotten Flesh", tile::ROTTEN_FLESH, 0.f, 2);
    regMat(item::RAW_CHICKEN, "Raw Poultry", tile::RAW_CHICKEN, 0.f, 2);
    regMat(item::COOKED_CHICKEN, "Roast Poultry", tile::COOKED_CHICKEN, 0.f, 6);
    regMat(item::STRING, "String", tile::STRING);
    regMat(item::FLINT, "Flint", tile::FLINT);

    struct TierSpec {
        const char* prefix;
        uint8_t tier;
        float speed;
        float baseDmg;
        uint16_t dur;
        float fuel;
    };
    const TierSpec tiers[5] = {
        {"Wooden",  1, 2.2f, 2.0f,  60, 10.f},
        {"Stone",   2, 4.2f, 3.0f, 132,  0.f},
        {"Iron",    3, 6.4f, 4.0f, 251,  0.f},
        {"Golden",  4, 10.f, 2.5f,  36,  0.f},
        {"Diamond", 5, 8.5f, 5.0f, 1562, 0.f},
    };
    static const char* pickNames[5]   = {"Wooden Pickaxe", "Stone Pickaxe", "Iron Pickaxe", "Golden Pickaxe", "Diamond Pickaxe"};
    static const char* axeNames[5]    = {"Wooden Axe", "Stone Axe", "Iron Axe", "Golden Axe", "Diamond Axe"};
    static const char* shovelNames[5] = {"Wooden Shovel", "Stone Shovel", "Iron Shovel", "Golden Shovel", "Diamond Shovel"};
    static const char* swordNames[5]  = {"Wooden Sword", "Stone Sword", "Iron Sword", "Golden Sword", "Diamond Sword"};

    for (int i = 0; i < 5; i++) {
        const auto& t = tiers[i];
        auto makeTool = [&](ItemId id, const char* nm, uint8_t tileIdx, ToolType tt, float spd, float dmg) {
            ItemDef& d = defs_[id];
            d.name = nm;
            d.iconTile = tileIdx;
            d.maxStack = 1;
            d.tool = tt;
            d.tier = t.tier;
            d.miningSpeed = spd;
            d.attackDamage = dmg;
            d.maxDurability = t.dur;
            d.fuelSeconds = t.fuel;
        };
        makeTool((ItemId)(item::PICKAXE_WOOD + i), pickNames[i], (uint8_t)(tile::PICKAXE_WOOD + i), ToolType::Pickaxe, t.speed, t.baseDmg + 1.f);
        makeTool((ItemId)(item::AXE_WOOD + i), axeNames[i], (uint8_t)(tile::AXE_WOOD + i), ToolType::Axe, t.speed, t.baseDmg + 2.f);
        makeTool((ItemId)(item::SHOVEL_WOOD + i), shovelNames[i], (uint8_t)(tile::SHOVEL_WOOD + i), ToolType::Shovel, t.speed, t.baseDmg);
        makeTool((ItemId)(item::SWORD_WOOD + i), swordNames[i], (uint8_t)(tile::SWORD_WOOD + i), ToolType::Sword, 1.5f, t.baseDmg + 3.f);
    }
}

const ItemDef& Items::get(ItemId id) {
    if (id >= item::MAX_ID) return defs_[0];
    return defs_[id];
}

bool Items::isValid(ItemId id) {
    return id > 0 && id < item::MAX_ID && defs_[id].name != nullptr && defs_[id].name[0] != '\0';
}

}  // namespace forge
