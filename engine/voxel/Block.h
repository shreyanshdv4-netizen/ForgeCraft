// Forge Engine - block definitions and registry.
#pragma once
#include <cstdint>

namespace forge {

using BlockId = uint8_t;

namespace block {
enum : BlockId {
    AIR = 0, GRASS, DIRT, STONE, COBBLESTONE, SAND, WATER, LOG, LEAVES, COAL_ORE, IRON_ORE,
    GOLD_ORE, DIAMOND_ORE, GLASS, PLANKS, BRICKS, STONE_BRICKS, GRAVEL, BEDROCK, SNOW, CACTUS,
    SANDSTONE, CRAFTING_TABLE, FURNACE, TORCH, LAMP, WOOL_WHITE, WOOL_RED, WOOL_BLUE, WOOL_GREEN,
    WOOL_YELLOW, WOOL_BLACK, TALL_GRASS, FLOWER_RED, FLOWER_YELLOW, IRON_BLOCK, GOLD_BLOCK,
    DIAMOND_BLOCK, BOOKSHELF, ICE, BIRCH_LOG, BIRCH_LEAVES, CLAY, OBSIDIAN, COAL_BLOCK,
    MOSSY_COBBLE, DEAD_BUSH, SNOWY_GRASS,
    COUNT
};
}

enum class BlockShape : uint8_t { None, Cube, Cross, Torch, Liquid };
enum class RenderPass : uint8_t { Opaque = 0, Cutout = 1, Translucent = 2 };
enum class ToolType : uint8_t { None, Pickaxe, Axe, Shovel, Sword };
enum class SoundType : uint8_t { Grass, Stone, Wood, Sand, Glass };

// Face order used everywhere: 0:+X 1:-X 2:+Y(top) 3:-Y(bottom) 4:+Z 5:-Z
struct BlockDef {
    const char* name = "?";
    uint8_t tiles[6] = {0, 0, 0, 0, 0, 0};
    BlockShape shape = BlockShape::Cube;
    RenderPass pass = RenderPass::Opaque;
    bool solid = true;        // collides with entities
    bool opaque = true;       // hides neighbour faces, blocks light fully
    bool replaceable = false; // can be overwritten when placing (air, water, plants)
    uint8_t lightEmit = 0;    // 0..15
    uint8_t lightFilter = 15; // light lost when passing through (opaque = 15)
    float hardness = 1.0f;    // seconds to break by hand with right tool = hardness*1.5
    ToolType tool = ToolType::None;
    uint8_t minTier = 0;      // required tool tier (0 = hand ok)
    uint16_t dropItem = 0;    // item id dropped (0 = self)
    uint8_t dropCount = 1;
    SoundType sound = SoundType::Stone;
    bool needsSupport = false; // plants/torches pop off without a block below
};

class Blocks {
public:
    static void init();
    static const BlockDef& get(BlockId id) { return defs_[id]; }
    static bool isOpaque(BlockId id) { return defs_[id].opaque; }
    static bool isSolid(BlockId id) { return defs_[id].solid; }
    static bool isLiquid(BlockId id) { return defs_[id].shape == BlockShape::Liquid; }
    static bool isValid(int id) { return id > 0 && id < block::COUNT; }

private:
    static BlockDef defs_[256];
};

}  // namespace forge
