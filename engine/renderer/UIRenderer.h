// Forge Engine - batched 2D UI, icon, item stack, and proportional pixel-font renderer.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "../core/Math.h"
#include "../core/Platform.h"
#include "../inventory/Item.h"
#include "Shader.h"
#include "Texture.h"

namespace forge {

struct Color4 {
    uint8_t r = 255, g = 255, b = 255, a = 255;
    static Color4 rgba(uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255) { return {r, g, b, a}; }
};

struct UIVertex {
    float x, y;
    float u, v;
    uint8_t r, g, b, a;
};

struct UIRect {
    float x = 0, y = 0, w = 0, h = 0;
    bool contains(float px, float py) const {
        return px >= x && px <= x + w && py >= y && py <= y + h;
    }
};

class UIRenderer {
public:
    UIRenderer() = default;
    ~UIRenderer();

    bool init(Platform& platform, Texture2D* atlasTex);
    void destroy();

    // Virtual UI space: fixed ~380px virtual height on landscape (or scaled on portrait)
    // so controls and fonts remain sharp and ergonomic on any Android resolution.
    void begin(int screenW, int screenH, float uiScaleSetting = 1.0f);
    void end();

    float width() const { return uiW_; }
    float height() const { return uiH_; }
    Vec2 screenToUI(float sx, float sy) const {
        return {sx * (uiW_ / std::max(1, screenW_)), sy * (uiH_ / std::max(1, screenH_))};
    }

    void drawRect(float x, float y, float w, float h, Color4 col);
    void drawCircleApprox(float cx, float cy, float radius, Color4 col, int segments = 20);
    void drawRingApprox(float cx, float cy, float innerR, float outerR, Color4 col, int segments = 24);
    void drawPanel(float x, float y, float w, float h,
                   Color4 bg = {26, 28, 36, 232},
                   Color4 borderHi = {112, 118, 136, 255},
                   Color4 borderLo = {12, 14, 18, 255});
    void drawButton(const UIRect& r, const char* label, bool pressed = false, bool accent = false, bool enabled = true);

    void drawAtlasTile(int tileIdx, float x, float y, float w, float h, Color4 tint = {255, 255, 255, 255});
    void drawAtlasSubTile(int tileIdx, float su0, float sv0, float su1, float sv1,
                          float x, float y, float w, float h, Color4 tint = {255, 255, 255, 255});
    void drawItemStack(const ItemStack& stack, float x, float y, float size);

    float measureText(const char* text, float scale = 1.5f) const {
        return fontMetrics_.measureWidth(text, scale);
    }
    void drawText(const char* text, float x, float y, float scale = 1.5f,
                  Color4 col = {255, 255, 255, 255}, bool shadow = true);
    void drawTextCentered(const char* text, float cx, float y, float scale = 1.5f,
                          Color4 col = {255, 255, 255, 255}, bool shadow = true);

private:
    enum class BatchMode : uint8_t { Solid = 0, Atlas = 1, Font = 2 };
    void setMode(BatchMode m);
    void flush();
    void pushQuad(float x0, float y0, float x1, float y1,
                  float u0, float v0, float u1, float v1, Color4 col);

    ShaderProgram shader_;
    Texture2D fontTex_;
    BitmapFontMetrics fontMetrics_;
    Texture2D* atlasTex_ = nullptr;

    GLuint vbo_ = 0;
    GLuint ibo_ = 0;
    size_t vboCap_ = 0;
    size_t iboCap_ = 0;
    BatchMode mode_ = BatchMode::Solid;
    std::vector<UIVertex> verts_;
    std::vector<uint16_t> indices_;

    int screenW_ = 1280, screenH_ = 720;
    float uiW_ = 675.f, uiH_ = 380.f;
    Mat4 ortho_;
};

}  // namespace forge
