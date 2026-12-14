// Forge Engine - player inventory (9 hotbar slots + 27 backpack slots) and creative catalog.
#pragma once
#include <cstdint>
#include <vector>

#include "Item.h"

namespace forge {

class Inventory {
public:
    static constexpr int kHotbarSlots = 9;
    static constexpr int kTotalSlots = 36;

    Inventory();

    void clear();
    void populateCreativeDefaults();

    ItemStack& slot(int idx) { return slots_[idx]; }
    const ItemStack& slot(int idx) const { return slots_[idx]; }

    int selectedHotbar() const { return selected_; }
    void selectHotbar(int idx);
    ItemStack& heldItem() { return slots_[selected_]; }
    const ItemStack& heldItem() const { return slots_[selected_]; }

    // Attempts to insert `stack`, merging into existing stacks first.
    // Returns remaining count that did not fit (0 if everything fit).
    int add(ItemId id, int count, uint16_t damage = 0);

    // Counts total quantity of `id` across all 36 slots.
    int countOf(ItemId id) const;

    // Consumes up to `count` of `id`. Returns true if full `count` was available and removed.
    bool consume(ItemId id, int count);

    //Consumes 1 item from `slotIdx`.
    void consumeFromSlot(int slotIdx, int count = 1);

    // Applies durability wear to held tool; returns true if the tool broke.
    bool damageHeldTool(int amount = 1);

    void swapSlots(int a, int b);

    // Ordered catalog of all creative-mode blocks and tools/items.
    static const std::vector<ItemId>& creativeCatalog();

private:
    ItemStack slots_[kTotalSlots];
    int selected_ = 0;
};

}  // namespace forge
