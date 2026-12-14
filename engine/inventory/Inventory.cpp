#include "Inventory.h"

#include <algorithm>

namespace forge {

Inventory::Inventory() { clear(); }

void Inventory::clear() {
    for (auto& s : slots_) s.clear();
    selected_ = 0;
}

void Inventory::populateCreativeDefaults() {
    clear();
    const ItemId starter[kHotbarSlots] = {
        block::GRASS, block::STONE_BRICKS, block::PLANKS, block::BRICKS,
        block::GLASS, block::LAMP, block::TORCH, block::CRAFTING_TABLE, block::WOOL_RED};
    for (int i = 0; i < kHotbarSlots; i++) {
        slots_[i] = {starter[i], 64, 0};
    }
}

void Inventory::selectHotbar(int idx) {
    if (idx >= 0 && idx < kHotbarSlots) selected_ = idx;
}

int Inventory::add(ItemId id, int count, uint16_t damage) {
    if (!Items::isValid(id) || count <= 0) return 0;
    const ItemDef& def = Items::get(id);
    int rem = count;

    // 1. Merge into matching non-full stacks (only for stackable items with 0 damage).
    if (def.maxStack > 1 && damage == 0) {
        for (int i = 0; i < kTotalSlots && rem > 0; i++) {
            if (slots_[i].id == id && slots_[i].count < def.maxStack) {
                int space = (int)def.maxStack - (int)slots_[i].count;
                int take = std::min(space, rem);
                slots_[i].count = (uint8_t)(slots_[i].count + take);
                rem -= take;
            }
        }
    }

    // 2. Fill empty slots (hotbar first so newly picked items appear immediately).
    for (int i = 0; i < kTotalSlots && rem > 0; i++) {
        if (slots_[i].empty()) {
            int take = std::min((int)def.maxStack, rem);
            slots_[i].id = id;
            slots_[i].count = (uint8_t)take;
            slots_[i].damage = damage;
            rem -= take;
        }
    }
    return rem;
}

int Inventory::countOf(ItemId id) const {
    int total = 0;
    for (const auto& s : slots_) {
        if (!s.empty() && s.id == id) total += s.count;
    }
    return total;
}

bool Inventory::consume(ItemId id, int count) {
    if (count <= 0) return true;
    if (countOf(id) < count) return false;
    int rem = count;
    for (int i = kTotalSlots - 1; i >= 0 && rem > 0; i--) {
        if (!slots_[i].empty() && slots_[i].id == id) {
            int take = std::min((int)slots_[i].count, rem);
            slots_[i].count = (uint8_t)(slots_[i].count - take);
            if (slots_[i].count == 0) slots_[i].clear();
            rem -= take;
        }
    }
    return true;
}

void Inventory::consumeFromSlot(int slotIdx, int count) {
    if (slotIdx < 0 || slotIdx >= kTotalSlots || count <= 0) return;
    ItemStack& s = slots_[slotIdx];
    if (s.empty()) return;
    if (s.count <= count) s.clear();
    else s.count = (uint8_t)(s.count - count);
}

bool Inventory::damageHeldTool(int amount) {
    ItemStack& s = slots_[selected_];
    if (s.empty()) return false;
    const ItemDef& def = Items::get(s.id);
    if (def.maxDurability == 0) return false;
    s.damage = (uint16_t)(s.damage + amount);
    if (s.damage >= def.maxDurability) {
        s.clear();
        return true;
    }
    return false;
}

void Inventory::swapSlots(int a, int b) {
    if (a < 0 || a >= kTotalSlots || b < 0 || b >= kTotalSlots || a == b) return;
    ItemStack& sa = slots_[a];
    ItemStack& sb = slots_[b];
    if (!sa.empty() && !sb.empty() && sa.id == sb.id && Items::get(sa.id).maxStack > 1) {
        int mx = Items::get(sa.id).maxStack;
        int take = std::min(mx - (int)sb.count, (int)sa.count);
        if (take > 0) {
            sb.count = (uint8_t)(sb.count + take);
            sa.count = (uint8_t)(sa.count - take);
            if (sa.count == 0) sa.clear();
            return;
        }
    }
    std::swap(sa, sb);
}

const std::vector<ItemId>& Inventory::creativeCatalog() {
    static std::vector<ItemId> cat;
    if (cat.empty()) {
        const ItemId blocksOrder[] = {
            block::GRASS, block::DIRT, block::STONE, block::COBBLESTONE, block::MOSSY_COBBLE,
            block::STONE_BRICKS, block::BRICKS, block::SAND, block::SANDSTONE, block::GRAVEL,
            block::CLAY, block::SNOW, block::SNOWY_GRASS, block::ICE, block::LOG,
            block::BIRCH_LOG, block::PLANKS, block::LEAVES, block::BIRCH_LEAVES, block::GLASS,
            block::CRAFTING_TABLE, block::FURNACE, block::TORCH, block::LAMP, block::BOOKSHELF,
            block::COAL_ORE, block::IRON_ORE, block::GOLD_ORE, block::DIAMOND_ORE,
            block::COAL_BLOCK, block::IRON_BLOCK, block::GOLD_BLOCK, block::DIAMOND_BLOCK, block::OBSIDIAN,
            block::WOOL_WHITE, block::WOOL_RED, block::WOOL_BLUE, block::WOOL_GREEN,
            block::WOOL_YELLOW, block::WOOL_BLACK, block::FLOWER_RED, block::FLOWER_YELLOW,
            block::TALL_GRASS, block::CACTUS, block::WATER
        };
        for (ItemId id : blocksOrder) cat.push_back(id);
        for (int id = item::STICK; id < item::MAX_ID; id++) {
            if (Items::isValid((ItemId)id)) cat.push_back((ItemId)id);
        }
    }
    return cat;
}

}  // namespace forge
