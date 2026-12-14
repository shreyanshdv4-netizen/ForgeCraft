// Forge Engine - sound identifiers (contract between asset generator and audio engine).
// Each id maps to assets/sounds/<name>.wav  (PCM 16-bit, mono, 22050 Hz).
#pragma once

namespace forge {

enum class SoundId : int {
    DigGrass = 0, DigStone, DigWood, DigSand, DigGlass, Place, StepGrass, StepStone,
    StepWood, StepSand, Hurt, MobHurt, Pop, Eat, Click, Explode, Splash, GhoulGroan,
    Oink, Moo, Cluck, Death, Fuse, LevelUp, Count
};

inline const char* soundFileName(SoundId id) {
    static const char* names[] = {
        "dig_grass", "dig_stone", "dig_wood", "dig_sand", "dig_glass", "place", "step_grass",
        "step_stone", "step_wood", "step_sand", "hurt", "mob_hurt", "pop", "eat", "click",
        "explode", "splash", "ghoul_groan", "oink", "moo", "cluck", "death", "fuse", "levelup"};
    return names[static_cast<int>(id)];
}

}  // namespace forge
