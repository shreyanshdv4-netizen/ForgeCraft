#include "Texture.h"

#include <algorithm>
#include <cstring>

#include "../core/Log.h"

namespace forge {

Texture2D::~Texture2D() { destroy(); }

void Texture2D::destroy() {
    if (tex_ != 0) {
        glDeleteTextures(1, &tex_);
        tex_ = 0;
    }
}

bool Texture2D::decodeTGA(const std::vector<uint8_t>& bytes, ImageRGBA& out) {
    if (bytes.size() < 18) return false;
    uint8_t idLen = bytes[0];
    uint8_t colorMapType = bytes[1];
    uint8_t imgType = bytes[2];
    int w = (int)bytes[12] | ((int)bytes[13] << 8);
    int h = (int)bytes[14] | ((int)bytes[15] << 8);
    uint8_t bpp = bytes[16];
    uint8_t desc = bytes[17];

    if (colorMapType != 0 || imgType != 2 || (bpp != 32 && bpp != 24) || w <= 0 || h <= 0) {
        return false;
    }
    int bytesPerPx = bpp / 8;
    size_t offset = 18 + (size_t)idLen;
    size_t needed = offset + (size_t)w * (size_t)h * (size_t)bytesPerPx;
    if (bytes.size() < needed) return false;

    bool topOrigin = (desc & 0x20) != 0;
    out.width = w;
    out.height = h;
    out.pixels.resize((size_t)w * (size_t)h * 4);

    for (int y = 0; y < h; y++) {
        int srcY = topOrigin ? y : (h - 1 - y);
        const uint8_t* srcRow = bytes.data() + offset + (size_t)srcY * (size_t)w * (size_t)bytesPerPx;
        uint8_t* dstRow = out.pixels.data() + (size_t)y * (size_t)w * 4;
        for (int x = 0; x < w; x++) {
            dstRow[x * 4 + 0] = srcRow[x * bytesPerPx + 2];  // R
            dstRow[x * 4 + 1] = srcRow[x * bytesPerPx + 1];  // G
            dstRow[x * 4 + 2] = srcRow[x * bytesPerPx + 0];  // B
            dstRow[x * 4 + 3] = (bytesPerPx == 4) ? srcRow[x * 4 + 3] : 255;
        }
    }
    return true;
}

bool Texture2D::uploadRGBA(int w, int h, const uint8_t* rgba, bool nearest) {
    destroy();
    glGenTextures(1, &tex_);
    glBindTexture(GL_TEXTURE_2D, tex_);
    GLint filt = nearest ? GL_NEAREST : GL_LINEAR;
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filt);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filt);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    width_ = w;
    height_ = h;
    return tex_ != 0;
}

bool Texture2D::loadFromAsset(Platform& platform, const char* assetPath, ImageRGBA* outCpuCopy) {
    std::vector<uint8_t> raw;
    if (!platform.readAsset(assetPath, raw)) {
        FLOGE("Failed to read texture asset: %s", assetPath);
        return false;
    }
    ImageRGBA img;
    if (!decodeTGA(raw, img)) {
        FLOGE("Invalid TGA texture: %s", assetPath);
        return false;
    }
    bool ok = uploadRGBA(img.width, img.height, img.pixels.data(), true);
    if (ok && outCpuCopy) *outCpuCopy = std::move(img);
    return ok;
}

void Texture2D::bind(int unit) const {
    glActiveTexture(GL_TEXTURE0 + unit);
    glBindTexture(GL_TEXTURE_2D, tex_);
}

void BitmapFontMetrics::computeFromImage(const ImageRGBA& img) {
    for (int i = 0; i < 128; i++) advance[i] = 5;
    advance[(int)' '] = 4;
    if (img.width < 128 || img.height < 64) return;

    for (int c = 33; c < 127; c++) {
        int gx = (c % 16) * 8;
        int gy = (c / 16) * 8;
        int maxCol = -1;
        for (int y = 0; y < 8; y++) {
            for (int x = 0; x < 8; x++) {
                uint8_t a = img.pixels[((gy + y) * img.width + (gx + x)) * 4 + 3];
                if (a > 16 && x > maxCol) maxCol = x;
            }
        }
        advance[c] = (maxCol >= 0) ? (uint8_t)(maxCol + 2) : 4;
    }
}

float BitmapFontMetrics::measureWidth(const char* text, float scale) const {
    if (!text) return 0.f;
    float w = 0.f, maxW = 0.f;
    for (const char* p = text; *p; ++p) {
        unsigned char ch = (unsigned char)*p;
        if (ch == '\n') {
            maxW = std::max(maxW, w);
            w = 0.f;
        } else if (ch < 128) {
            w += advance[ch] * scale;
        }
    }
    return std::max(maxW, w);
}

}  // namespace forge
