// Forge Engine - 2x2 & 3x3 crafting recipe system and furnace smelting system.
#pragma once
#include <cstdint>
#include <vector>

#include "../inventory/Inventory.h"

namespace forge {

struct IngredientPair {
    ItemId id = item::NONE;
    uint8_t count = 0;
};

struct CraftingRecipe {
    const char* label = "";
    int width = 0;             // 1..3 (0 for shapeless)
    int height = 0;            // 1..3
    ItemId pattern[9] = {};    // row-major width*height (or list for shapeless)
    ItemId resultId = item::NONE;
    uint8_t resultCount = 1;
    bool shapeless = false;
    bool requires3x3 = false;

    // Aggregated ingredient counts for quick crafting UI & inventory checks.
    std::vector<IngredientPair> ingredients;
};

struct SmeltRecipe {
    ItemId input = item::NONE;
    ItemId output = item::NONE;
};

struct FurnaceState {
    ItemStack input;
    ItemStack fuel;
    ItemStack output;
    float burnRemaining = 0.f;
    float burnMax = 1.f;
    float cookProgress = 0.f;  // 0..8 seconds per item

    void update(float dt);
};

class CraftingSystem {
public:
    static void init();

    static const std::vector<CraftingRecipe>& recipes() { return recipes_; }
    static const std::vector<SmeltRecipe>& smeltRecipes() { return smelts_; }

    // Matches a 3x3 grid (row-major 9 items; for 2x2 pass items in (0,1, 3,4) with rest NONE).
    static const CraftingRecipe* matchGrid(const ItemId grid[9], bool allow3x3);

    // Checks whether `inv` holds all ingredients to craft `recipe` right now.
    static bool canQuickCraft(const CraftingRecipe& recipe, const Inventory& inv, bool hasTable);

    // Consumes ingredients from `inv` and adds crafted output. Returns true on success.
    static bool executeQuickCraft(const CraftingRecipe& recipe, Inventory& inv, bool hasTable);

    static ItemId matchSmelt(ItemId input);

private:
    static std::vector<CraftingRecipe> recipes_;
    static std::vector<SmeltRecipe> smelts_;
};

}  // namespace forge
