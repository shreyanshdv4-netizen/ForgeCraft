#include "Noise.h"

#include <cmath>

#include "Math.h"

namespace forge {

Noise::Noise(uint64_t seed) { reseed(seed); }

void Noise::reseed(uint64_t seed) {
    uint8_t p[256];
    for (int i = 0; i < 256; i++) p[i] = (uint8_t)i;
    Rng rng(seed * 6364136223846793005ull + 1442695040888963407ull);
    for (int i = 255; i > 0; i--) {
        int j = rng.nextInt(i + 1);
        uint8_t t = p[i]; p[i] = p[j]; p[j] = t;
    }
    for (int i = 0; i < 512; i++) perm_[i] = p[i & 255];
}

static inline float fade(float t) { return t * t * t * (t * (t * 6.f - 15.f) + 10.f); }

static inline float grad2(int h, float x, float y) {
    switch (h & 7) {
        case 0: return x + y;
        case 1: return -x + y;
        case 2: return x - y;
        case 3: return -x - y;
        case 4: return x;
        case 5: return -x;
        case 6: return y;
        default: return -y;
    }
}

static inline float grad3(int h, float x, float y, float z) {
    int hh = h & 15;
    float u = hh < 8 ? x : y;
    float v = hh < 4 ? y : (hh == 12 || hh == 14 ? x : z);
    return ((hh & 1) ? -u : u) + ((hh & 2) ? -v : v);
}

float Noise::noise2(float x, float y) const {
    int xi = ifloor(x), yi = ifloor(y);
    float xf = x - xi, yf = y - yi;
    int X = xi & 255, Y = yi & 255;
    float u = fade(xf), v = fade(yf);
    int aa = perm_[perm_[X] + Y], ab = perm_[perm_[X] + Y + 1];
    int ba = perm_[perm_[X + 1] + Y], bb = perm_[perm_[X + 1] + Y + 1];
    float x1 = lerpf(grad2(aa, xf, yf), grad2(ba, xf - 1, yf), u);
    float x2 = lerpf(grad2(ab, xf, yf - 1), grad2(bb, xf - 1, yf - 1), u);
    return lerpf(x1, x2, v) * 0.7071f;
}

float Noise::noise3(float x, float y, float z) const {
    int xi = ifloor(x), yi = ifloor(y), zi = ifloor(z);
    float xf = x - xi, yf = y - yi, zf = z - zi;
    int X = xi & 255, Y = yi & 255, Z = zi & 255;
    float u = fade(xf), v = fade(yf), w = fade(zf);
    int A = perm_[X] + Y, AA = perm_[A] + Z, AB = perm_[A + 1] + Z;
    int B = perm_[X + 1] + Y, BA = perm_[B] + Z, BB = perm_[B + 1] + Z;
    float r = lerpf(
        lerpf(lerpf(grad3(perm_[AA], xf, yf, zf), grad3(perm_[BA], xf - 1, yf, zf), u),
              lerpf(grad3(perm_[AB], xf, yf - 1, zf), grad3(perm_[BB], xf - 1, yf - 1, zf), u), v),
        lerpf(lerpf(grad3(perm_[AA + 1], xf, yf, zf - 1), grad3(perm_[BA + 1], xf - 1, yf, zf - 1), u),
              lerpf(grad3(perm_[AB + 1], xf, yf - 1, zf - 1), grad3(perm_[BB + 1], xf - 1, yf - 1, zf - 1), u),
              v),
        w);
    return r;
}

float Noise::fbm2(float x, float y, int octaves, float lac, float gain) const {
    float sum = 0, amp = 1, norm = 0;
    for (int i = 0; i < octaves; i++) {
        sum += noise2(x, y) * amp;
        norm += amp;
        amp *= gain;
        x *= lac; y *= lac;
    }
    return sum / norm;
}

float Noise::fbm3(float x, float y, float z, int octaves, float lac, float gain) const {
    float sum = 0, amp = 1, norm = 0;
    for (int i = 0; i < octaves; i++) {
        sum += noise3(x, y, z) * amp;
        norm += amp;
        amp *= gain;
        x *= lac; y *= lac; z *= lac;
    }
    return sum / norm;
}

float Noise::ridged2(float x, float y, int octaves) const {
    float sum = 0, amp = 0.5f, freq = 1.f, prev = 1.f, norm = 0;
    for (int i = 0; i < octaves; i++) {
        float n = 1.f - std::fabs(noise2(x * freq, y * freq));
        n *= n;
        sum += n * amp * prev;
        norm += amp;
        prev = n;
        freq *= 2.f;
        amp *= 0.5f;
    }
    return sum / norm;
}

}  // namespace forge
