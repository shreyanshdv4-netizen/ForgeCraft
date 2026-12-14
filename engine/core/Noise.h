// Forge Engine - seeded gradient (Perlin) noise and fractal helpers.
#pragma once
#include <cstdint>

namespace forge {

class Noise {
public:
    explicit Noise(uint64_t seed = 0);
    void reseed(uint64_t seed);
    // Classic improved Perlin noise, output roughly in [-1, 1].
    float noise2(float x, float y) const;
    float noise3(float x, float y, float z) const;
    // Fractal Brownian motion.
    float fbm2(float x, float y, int octaves, float lacunarity = 2.f, float gain = 0.5f) const;
    float fbm3(float x, float y, float z, int octaves, float lacunarity = 2.f, float gain = 0.5f) const;
    // Ridged multifractal (sharp mountain ridges), output ~[0, 1].
    float ridged2(float x, float y, int octaves) const;

private:
    uint8_t perm_[512];
};

}  // namespace forge
