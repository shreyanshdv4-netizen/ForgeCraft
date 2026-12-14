// Forge Engine - TGA image loader, OpenGL ES texture wrapper, and bitmap font metrics.
#pragma once
#include <cstdint>
#include <vector>

#include "../core/Platform.h"
#include "GLHeaders.h"

namespace forge {

struct ImageRGBA {
    int width = 0;
    int height = 0;
    std::vector<uint8_t> pixels;  // RGBA8, top-left origin
};

class Texture2D {
public:
    Texture2D() = default;
    ~Texture2D();

    Texture2D(const Texture2D&) = delete;
    Texture2D& operator=(const Texture2D&) = delete;

    static bool decodeTGA(const std::vector<uint8_t>& bytes, ImageRGBA& out);

    bool loadFromAsset(Platform& platform, const char* assetPath, ImageRGBA* outCpuCopy = nullptr);
    bool uploadRGBA(int w, int h, const uint8_t* rgba, bool nearest = true);
    void destroy();

    void bind(int unit = 0) const;
    GLuint id() const { return tex_; }
    int width() const { return width_; }
    int height() const { return height_; }

private:
    GLuint tex_ = 0;
    int width_ = 0;
    int height_ = 0;
};

struct BitmapFontMetrics {
    uint8_t advance[128] = {};  // glyph width + 1px spacing in 8x8 font pixels

    void computeFromImage(const ImageRGBA& img);
    float measureWidth(const char* text, float scale) const;
};

}  // namespace forge
