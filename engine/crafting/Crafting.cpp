#include "Crafting.h"

#include <algorithm>

namespace forge {

std::vector<CraftingRecipe> CraftingSystem::recipes_;
std::vector<SmeltRecipe> CraftingSystem::smelts_;

static void buildIngredientsList(CraftingRecipe& r) {
    r.ingredients.clear();
    int n = r.shapeless ? 9 : (r.width * r.height);
    for (int i = 0; i < n; i++) {
        ItemId id = r.pattern[i];
        if (id == item::NONE) continue;
        bool merged = false;
        for (auto& ip : r.ingredients) {
            if (ip.id == id) { ip.count++; merged = true; break; }
        }
        if (!merged) r.ingredients.push_back({id, 1});
    }
    r.requires3x3 = (!r.shapeless && (r.width > 2 || r.height > 2)) ||
                    (r.shapeless && r.ingredients.size() > 4);
}

void CraftingSystem::init() {
    recipes_.clear();
    smelts_.clear();

    auto addShaped = [](const char* label, int w, int h, std::initializer_list<ItemId> pat, ItemId out, uint8_t cnt) {
        CraftingRecipe r;
        r.label = label;
        r.width = w;
        r.height = h;
        int i = 0;
        for (ItemId id : pat) if (i < 9) r.pattern[i++] = id;
        r.resultId = out;
        r.resultCount = cnt;
        r.shapeless = false;
        buildIngredientsList(r);
        recipes_.push_back(r);
    };

    auto addShapeless = [](const char* label, std::initializer_list<ItemId> items, ItemId out, uint8_t cnt) {
        CraftingRecipe r;
        r.label = label;
        int i = 0;
        for (ItemId id : items) if (i < 9) r.pattern[i++] = id;
        r.resultId = out;
        r.resultCount = cnt;
        r.shapeless = true;
        buildIngredientsList(r);
        recipes_.push_back(r);
    };

    // --- Core survival recipes (2x2) ---
    addShapeless("Wood Planks (Oak)",   {block::LOG},       block::PLANKS, 4);
    addShapeless("Wood Planks (Birch)", {block::BIRCH_LOG}, block::PLANKS, 4);
    addShaped("Sticks", 1, 2, {block::PLANKS, block::PLANKS}, item::STICK, 4);
    addShaped("Crafting Table", 2, 2, {block::PLANKS, block::PLANKS, block::PLANKS, block::PLANKS}, block::CRAFTING_TABLE, 1);
    addShaped("Torches", 1, 2, {item::COAL, item::STICK}, block::TORCH, 4);
    addShaped("Sandstone", 2, 2, {block::SAND, block::SAND, block::SAND, block::SAND}, block::SANDSTONE, 1);
    addShaped("Stone Bricks", 2, 2, {block::STONE, block::STONE, block::STONE, block::STONE}, block::STONE_BRICKS, 4);
    addShaped("Forge Lamp", 2, 2, {block::TORCH, block::GLASS, block::GLASS, block::TORCH}, block::LAMP, 1);
    addShapeless("Red Wool",    {block::WOOL_WHITE, block::FLOWER_RED},    block::WOOL_RED, 1);
    addShapeless("Yellow Wool", {block::WOOL_WHITE, block::FLOWER_YELLOW}, block::WOOL_YELLOW, 1);
    addShapeless("White Wool",  {item::STRING, item::STRING, item::STRING, item::STRING}, block::WOOL_WHITE, 1);

    // --- 3x3 Crafting Table recipes ---
    const ItemId C = block::COBBLESTONE, N = item::NONE, S = item::STICK;
    addShaped("Forge Furnace", 3, 3, {C, C, C, C, N, C, C, C, C}, block::FURNACE, 1);
    addShaped("Bookshelf", 3, 3, {
        block::PLANKS, block::PLANKS, block::PLANKS,
        item::STICK,   block::WOOL_WHITE, item::STICK,
        block::PLANKS, block::PLANKS, block::PLANKS
    }, block::BOOKSHELF, 1);
    addShaped("Block of Coal",    3, 3, {item::COAL, item::COAL, item::COAL, item::COAL, item::COAL, item::COAL, item::COAL, item::COAL, item::COAL}, block::COAL_BLOCK, 1);
    addShaped("Block of Iron",    3, 3, {item::IRON_INGOT, item::IRON_INGOT, item::IRON_INGOT, item::IRON_INGOT, item::IRON_INGOT, item::IRON_INGOT, item::IRON_INGOT, item::IRON_INGOT, item::IRON_INGOT}, block::IRON_BLOCK, 1);
    addShaped("Block of Gold",    3, 3, {item::GOLD_INGOT, item::GOLD_INGOT, item::GOLD_INGOT, item::GOLD_INGOT, item::GOLD_INGOT, item::GOLD_INGOT, item::GOLD_INGOT, item::GOLD_INGOT, item::GOLD_INGOT}, block::GOLD_BLOCK, 1);
    addShaped("Block of Diamond", 3, 3, {item::DIAMOND, item::DIAMOND, item::DIAMOND, item::DIAMOND, item::DIAMOND, item::DIAMOND, item::DIAMOND, item::DIAMOND, item::DIAMOND}, block::DIAMOND_BLOCK, 1);
    addShapeless("Coal from Block",     {block::COAL_BLOCK},    item::COAL, 9);
    addShapeless("Iron from Block",     {block::IRON_BLOCK},    item::IRON_INGOT, 9);
    addShapeless("Gold from Block",     {block::GOLD_BLOCK},    item::GOLD_INGOT, 9);
    addShapeless("Diamonds from Block", {block::DIAMOND_BLOCK}, item::DIAMOND, 9);

    // --- Tools & Weapons across all 5 tiers ---
    const ItemId mats[5] = {block::PLANKS, block::COBBLESTONE, item::IRON_INGOT, item::GOLD_INGOT, item::DIAMOND};
    for (int t = 0; t < 5; t++) {
        ItemId M = mats[t];
        ItemId pickId   = (ItemId)(item::PICKAXE_WOOD + t);
        ItemId axeId    = (ItemId)(item::AXE_WOOD + t);
        ItemId shovelId = (ItemId)(item::SHOVEL_WOOD + t);
        ItemId swordId  = (ItemId)(item::SWORD_WOOD + t);

        addShaped(Items::get(pickId).name,   3, 3, {M, M, M, N, S, N, N, S, N}, pickId, 1);
        addShaped(Items::get(axeId).name,    2, 3, {M, M, M, S, N, S}, axeId, 1);
        addShaped(Items::get(shovelId).name, 1, 3, {M, S, S}, shovelId, 1);
        addShaped(Items::get(swordId).name,  1, 3, {M, M, S}, swordId, 1);
    }

    // --- Furnace smelting ---
    smelts_ = {
        {block::IRON_ORE,    item::IRON_INGOT},
        {block::GOLD_ORE,    item::GOLD_INGOT},
        {block::SAND,        block::GLASS},
        {block::COBBLESTONE, block::STONE},
        {block::CLAY,        block::BRICKS},
        {block::LOG,         item::COAL},
        {block::BIRCH_LOG,   item::COAL},
        {item::RAW_MEAT,     item::COOKED_MEAT},
        {item::RAW_CHICKEN,  item::COOKED_CHICKEN},
    };
}

const CraftingRecipe* CraftingSystem::matchGrid(const ItemId grid[9], bool allow3x3) {
    // Bounding box of non-empty cells in the 3x3 grid.
    int minX = 3, minY = 3, maxX = -1, maxY = -1;
    std::vector<ItemId> nonEmpty;
    for (int y = 0; y < 3; y++) {
        for (int x = 0; x < 3; x++) {
            if (!allow3x3 && (x >= 2 || y >= 2)) {
                if (grid[y * 3 + x] != item::NONE) return nullptr;
                continue;
            }
            ItemId id = grid[y * 3 + x];
            if (id != item::NONE) {
                minX = std::min(minX, x); maxX = std::max(maxX, x);
                minY = std::min(minY, y); maxY = std::max(maxY, y);
                nonEmpty.push_back(id);
            }
        }
    }
    if (nonEmpty.empty()) return nullptr;
    int bw = maxX - minX + 1;
    int bh = maxY - minY + 1;

    std::sort(nonEmpty.begin(), nonEmpty.end());

    for (const auto& r : recipes_) {
        if (!allow3x3 && r.requires3x3) continue;
        if (r.shapeless) {
            std::vector<ItemId> expected;
            for (ItemId id : r.pattern) if (id != item::NONE) expected.push_back(id);
            std::sort(expected.begin(), expected.end());
            if (expected == nonEmpty) return &r;
        } else {
            if (r.width != bw || r.height != bh) continue;
            bool ok = true, okMirror = true;
            for (int y = 0; y < bh; y++) {
                for (int x = 0; x < bw; x++) {
                    ItemId g = grid[(minY + y) * 3 + (minX + x)];
                    if (g != r.pattern[y * bw + x]) ok = false;
                    if (g != r.pattern[y * bw + (bw - 1 - x)]) okMirror = false;
                }
            }
            if (ok || okMirror) return &r;
        }
    }
    return nullptr;
}

bool CraftingSystem::canQuickCraft(const CraftingRecipe& recipe, const Inventory& inv, bool hasTable) {
    if (!hasTable && recipe.requires3x3) return false;
    for (const auto& ing : recipe.ingredients) {
        if (inv.countOf(ing.id) < ing.count) return false;
    }
    return true;
}

bool CraftingSystem::executeQuickCraft(const CraftingRecipe& recipe, Inventory& inv, bool hasTable) {
    if (!canQuickCraft(recipe, inv, hasTable)) return false;
    for (const auto& ing : recipe.ingredients) {
        inv.consume(ing.id, ing.count);
    }
    inv.add(recipe.resultId, recipe.resultCount);
    return true;
}

ItemId CraftingSystem::matchSmelt(ItemId input) {
    for (const auto& s : smelts_) {
        if (s.input == input) return s.output;
    }
    return item::NONE;
}

void FurnaceState::update(float dt) {
    if (burnRemaining > 0.f) {
        burnRemaining = std::max(0.f, burnRemaining - dt);
    }
    ItemId outId = input.empty() ? (ItemId)item::NONE : CraftingSystem::matchSmelt(input.id);
    bool canProduce = (outId != item::NONE) &&
                      (output.empty() || (output.id == outId && output.count < Items::get(outId).maxStack));

    if (canProduce && burnRemaining <= 0.f && !fuel.empty()) {
        float fuelSec = Items::get(fuel.id).fuelSeconds;
        if (fuelSec > 0.f) {
            burnRemaining = fuelSec;
            burnMax = fuelSec;
            if (fuel.count <= 1) fuel.clear();
            else fuel.count--;
        }
    }

    if (canProduce && burnRemaining > 0.f) {
        cookProgress += dt;
        if (cookProgress >= 6.0f) {
            cookProgress -= 6.0f;
            if (output.empty()) {
                output = {outId, 1, 0};
            } else {
                output.count++;
            }
            if (input.count <= 1) input.clear();
            else input.count--;
        }
    } else {
        cookProgress = std::max(0.f, cookProgress - dt * 2.f);
    }
}

}  // namespace forge
