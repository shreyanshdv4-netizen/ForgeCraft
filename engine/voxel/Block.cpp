#include "Block.h"
#include "../inventory/Item.h"
#include "../renderer/AtlasTiles.h"

namespace forge {

BlockDef Blocks::defs_[256];

static void setAllTiles(BlockDef& d, uint8_t t) {
    for (int i = 0; i < 6; i++) d.tiles[i] = t;
}

static void setTopBottomSide(BlockDef& d, uint8_t top, uint8_t bot, uint8_t side) {
    d.tiles[0] = d.tiles[1] = d.tiles[4] = d.tiles[5] = side;
    d.tiles[2] = top;
    d.tiles[3] = bot;
}

void Blocks::init() {
    for (int i = 0; i < 256; i++) {
        defs_[i] = BlockDef{};
        defs_[i].name = "Air";
        defs_[i].shape = BlockShape::None;
        defs_[i].solid = false;
        defs_[i].opaque = false;
        defs_[i].replaceable = true;
        defs_[i].lightFilter = 0;
        defs_[i].hardness = 0.f;
    }

    auto cube = [&](BlockId id, const char* name, uint8_t t, float hard, ToolType tool, SoundType snd, uint8_t minTier = 0) -> BlockDef& {
        BlockDef& d = defs_[id];
        d = BlockDef{};
        d.name = name;
        setAllTiles(d, t);
        d.shape = BlockShape::Cube;
        d.pass = RenderPass::Opaque;
        d.solid = true;
        d.opaque = true;
        d.replaceable = false;
        d.lightFilter = 15;
        d.hardness = hard;
        d.tool = tool;
        d.minTier = minTier;
        d.dropItem = id;
        d.dropCount = 1;
        d.sound = snd;
        return d;
    };

    {
        auto& d = cube(block::GRASS, "Grass Block", tile::GRASS_SIDE, 0.6f, ToolType::Shovel, SoundType::Grass);
        setTopBottomSide(d, tile::GRASS_TOP, tile::DIRT, tile::GRASS_SIDE);
        d.dropItem = block::DIRT;
    }
    {
        auto& d = cube(block::SNOWY_GRASS, "Snowy Grass", tile::GRASS_SIDE_SNOW, 0.6f, ToolType::Shovel, SoundType::Grass);
        setTopBottomSide(d, tile::SNOW, tile::DIRT, tile::GRASS_SIDE_SNOW);
        d.dropItem = block::DIRT;
    }
    cube(block::DIRT, "Dirt", tile::DIRT, 0.5f, ToolType::Shovel, SoundType::Grass);
    {
        auto& d = cube(block::STONE, "Stone", tile::STONE, 1.5f, ToolType::Pickaxe, SoundType::Stone, 1);
        d.dropItem = block::COBBLESTONE;
    }
    cube(block::COBBLESTONE, "Cobblestone", tile::COBBLESTONE, 2.0f, ToolType::Pickaxe, SoundType::Stone, 1);
    cube(block::MOSSY_COBBLE, "Mossy Cobble", tile::MOSSY_COBBLE, 2.0f, ToolType::Pickaxe, SoundType::Stone, 1);
    cube(block::SAND, "Sand", tile::SAND, 0.5f, ToolType::Shovel, SoundType::Sand);
    cube(block::GRAVEL, "Gravel", tile::GRAVEL, 0.6f, ToolType::Shovel, SoundType::Sand);
    cube(block::CLAY, "Clay", tile::CLAY, 0.6f, ToolType::Shovel, SoundType::Sand);
    cube(block::SNOW, "Snow Block", tile::SNOW, 0.3f, ToolType::Shovel, SoundType::Sand);

    {
        BlockDef& d = defs_[block::WATER];
        d = BlockDef{};
        d.name = "Water";
        setAllTiles(d, tile::WATER);
        d.shape = BlockShape::Liquid;
        d.pass = RenderPass::Translucent;
        d.solid = false;
        d.opaque = false;
        d.replaceable = true;
        d.lightFilter = 2;
        d.hardness = -1.f;
        d.dropCount = 0;
        d.sound = SoundType::Grass;
    }

    {
        auto& d = cube(block::LOG, "Oak Log", tile::LOG_SIDE, 2.0f, ToolType::Axe, SoundType::Wood);
        setTopBottomSide(d, tile::LOG_TOP, tile::LOG_TOP, tile::LOG_SIDE);
    }
    {
        auto& d = cube(block::BIRCH_LOG, "Birch Log", tile::BIRCH_LOG_SIDE, 2.0f, ToolType::Axe, SoundType::Wood);
        setTopBottomSide(d, tile::LOG_TOP, tile::LOG_TOP, tile::BIRCH_LOG_SIDE);
    }
    struct LeafSpec { BlockId bid; const char* nm; uint8_t tl; };
    const LeafSpec leaves[2] = {
        {block::LEAVES, "Oak Leaves", tile::LEAVES},
        {block::BIRCH_LEAVES, "Birch Leaves", tile::BIRCH_LEAVES},
    };
    for (const auto& lf : leaves) {
        auto& d = cube(lf.bid, lf.nm, lf.tl, 0.25f, ToolType::None, SoundType::Grass);
        d.pass = RenderPass::Cutout;
        d.opaque = false;
        d.lightFilter = 1;
        d.dropCount = 0;  // chance of apple/stick handled on break
    }

    {
        auto& d = cube(block::COAL_ORE, "Coal Ore", tile::COAL_ORE, 3.0f, ToolType::Pickaxe, SoundType::Stone, 1);
        d.dropItem = item::COAL;
    }
    cube(block::IRON_ORE, "Iron Ore", tile::IRON_ORE, 3.0f, ToolType::Pickaxe, SoundType::Stone, 2);
    cube(block::GOLD_ORE, "Gold Ore", tile::GOLD_ORE, 3.0f, ToolType::Pickaxe, SoundType::Stone, 3);
    {
        auto& d = cube(block::DIAMOND_ORE, "Diamond Ore", tile::DIAMOND_ORE, 3.5f, ToolType::Pickaxe, SoundType::Stone, 3);
        d.dropItem = item::DIAMOND;
    }

    {
        auto& d = cube(block::GLASS, "Glass", tile::GLASS, 0.35f, ToolType::None, SoundType::Glass);
        d.pass = RenderPass::Cutout;
        d.opaque = false;
        d.lightFilter = 0;
        d.dropCount = 0;
    }
    {
        auto& d = cube(block::ICE, "Ice", tile::ICE, 0.5f, ToolType::Pickaxe, SoundType::Glass);
        d.pass = RenderPass::Translucent;
        d.opaque = false;
        d.lightFilter = 1;
        d.dropCount = 0;
    }

    cube(block::PLANKS, "Wood Planks", tile::PLANKS, 2.0f, ToolType::Axe, SoundType::Wood);
    cube(block::BRICKS, "Brick Block", tile::BRICKS, 2.0f, ToolType::Pickaxe, SoundType::Stone, 1);
    cube(block::STONE_BRICKS, "Stone Bricks", tile::STONE_BRICKS, 1.8f, ToolType::Pickaxe, SoundType::Stone, 1);
    {
        auto& d = cube(block::BEDROCK, "Bedrock", tile::BEDROCK, -1.f, ToolType::None, SoundType::Stone);
        d.dropCount = 0;
    }
    {
        auto& d = cube(block::CACTUS, "Cactus", tile::CACTUS_SIDE, 0.4f, ToolType::None, SoundType::Grass);
        setTopBottomSide(d, tile::CACTUS_TOP, tile::CACTUS_TOP, tile::CACTUS_SIDE);
        d.needsSupport = true;
    }
    {
        auto& d = cube(block::SANDSTONE, "Sandstone", tile::SANDSTONE_SIDE, 0.9f, ToolType::Pickaxe, SoundType::Stone, 1);
        setTopBottomSide(d, tile::SANDSTONE_TOP, tile::SANDSTONE_TOP, tile::SANDSTONE_SIDE);
    }
    {
        auto& d = cube(block::CRAFTING_TABLE, "Crafting Table", tile::CRAFTING_SIDE, 2.2f, ToolType::Axe, SoundType::Wood);
        setTopBottomSide(d, tile::CRAFTING_TOP, tile::PLANKS, tile::CRAFTING_SIDE);
        d.tiles[4] = tile::CRAFTING_FRONT;
        d.tiles[5] = tile::CRAFTING_FRONT;
    }
    {
        auto& d = cube(block::FURNACE, "Forge Furnace", tile::FURNACE_SIDE, 3.0f, ToolType::Pickaxe, SoundType::Stone, 1);
        setTopBottomSide(d, tile::FURNACE_TOP, tile::FURNACE_TOP, tile::FURNACE_SIDE);
        d.tiles[4] = tile::FURNACE_FRONT;
    }
    {
        BlockDef& d = defs_[block::TORCH];
        d = BlockDef{};
        d.name = "Torch";
        setAllTiles(d, tile::TORCH);
        d.shape = BlockShape::Torch;
        d.pass = RenderPass::Cutout;
        d.solid = false;
        d.opaque = false;
        d.lightEmit = 14;
        d.lightFilter = 0;
        d.hardness = 0.05f;
        d.dropItem = block::TORCH;
        d.dropCount = 1;
        d.sound = SoundType::Wood;
        d.needsSupport = true;
    }
    {
        auto& d = cube(block::LAMP, "Forge Lamp", tile::LAMP, 0.5f, ToolType::None, SoundType::Glass);
        d.lightEmit = 15;
    }

    cube(block::WOOL_WHITE, "White Wool", tile::WOOL_WHITE, 0.8f, ToolType::None, SoundType::Grass);
    cube(block::WOOL_RED, "Red Wool", tile::WOOL_RED, 0.8f, ToolType::None, SoundType::Grass);
    cube(block::WOOL_BLUE, "Blue Wool", tile::WOOL_BLUE, 0.8f, ToolType::None, SoundType::Grass);
    cube(block::WOOL_GREEN, "Green Wool", tile::WOOL_GREEN, 0.8f, ToolType::None, SoundType::Grass);
    cube(block::WOOL_YELLOW, "Yellow Wool", tile::WOOL_YELLOW, 0.8f, ToolType::None, SoundType::Grass);
    cube(block::WOOL_BLACK, "Black Wool", tile::WOOL_BLACK, 0.8f, ToolType::None, SoundType::Grass);

    auto crossPlant = [&](BlockId id, const char* nm, uint8_t tl, bool repl, uint16_t drop) {
        BlockDef& d = defs_[id];
        d = BlockDef{};
        d.name = nm;
        setAllTiles(d, tl);
        d.shape = BlockShape::Cross;
        d.pass = RenderPass::Cutout;
        d.solid = false;
        d.opaque = false;
        d.replaceable = repl;
        d.lightFilter = 0;
        d.hardness = 0.02f;
        d.dropItem = drop;
        d.dropCount = drop ? 1 : 0;
        d.sound = SoundType::Grass;
        d.needsSupport = true;
    };
    crossPlant(block::TALL_GRASS, "Tall Grass", tile::TALL_GRASS, true, 0);
    crossPlant(block::FLOWER_RED, "Crimson Flower", tile::FLOWER_RED, false, block::FLOWER_RED);
    crossPlant(block::FLOWER_YELLOW, "Sun Flower", tile::FLOWER_YELLOW, false, block::FLOWER_YELLOW);
    crossPlant(block::DEAD_BUSH, "Dead Shrub", tile::DEAD_BUSH, true, item::STICK);

    cube(block::IRON_BLOCK, "Block of Iron", tile::IRON_BLOCK, 5.0f, ToolType::Pickaxe, SoundType::Stone, 2);
    cube(block::GOLD_BLOCK, "Block of Gold", tile::GOLD_BLOCK, 3.5f, ToolType::Pickaxe, SoundType::Stone, 3);
    cube(block::DIAMOND_BLOCK, "Block of Diamond", tile::DIAMOND_BLOCK, 5.0f, ToolType::Pickaxe, SoundType::Stone, 3);
    cube(block::COAL_BLOCK, "Block of Coal", tile::COAL_BLOCK, 4.0f, ToolType::Pickaxe, SoundType::Stone, 1);
    {
        auto& d = cube(block::BOOKSHELF, "Bookshelf", tile::BOOKSHELF, 1.5f, ToolType::Axe, SoundType::Wood);
        setTopBottomSide(d, tile::PLANKS, tile::PLANKS, tile::BOOKSHELF);
    }
    cube(block::OBSIDIAN, "Obsidian", tile::OBSIDIAN, 12.0f, ToolType::Pickaxe, SoundType::Stone, 5);
}

}  // namespace forge
