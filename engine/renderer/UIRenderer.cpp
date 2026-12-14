#include "UIRenderer.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "AtlasTiles.h"

namespace forge {

static const char* kFallbackUIVert = R"(
#version 100
precision highp float;
attribute vec2 aPos;
attribute vec2 aUV;
attribute vec4 aColor;
uniform mat4 uOrtho;
varying vec2 vUV;
varying vec4 vColor;
void main() {
    gl_Position = uOrtho * vec4(aPos, 0.0, 1.0);
    vUV = aUV;
    vColor = aColor;
}
)";

static const char* kFallbackUIFrag = R"(
#version 100
precision mediump float;
uniform sampler2D uTex;
uniform float uUseTex;
varying vec2 vUV;
varying vec4 vColor;
void main() {
    vec4 c = vColor;
    if (uUseTex > 0.5) c *= texture2D(uTex, vUV);
    if (c.a < 0.02) discard;
    gl_FragColor = c;
}
)";

UIRenderer::~UIRenderer() { destroy(); }

bool UIRenderer::init(Platform& platform, Texture2D* atlasTex) {
    destroy();
    atlasTex_ = atlasTex;
    if (!shader_.loadFromAssets(platform, "shaders/ui.vert", "shaders/ui.frag",
                                kFallbackUIVert, kFallbackUIFrag)) {
        return false;
    }
    ImageRGBA fontImg;
    if (!fontTex_.loadFromAsset(platform, "fonts/font.tga", &fontImg)) {
        return false;
    }
    fontMetrics_.computeFromImage(fontImg);
    glGenBuffers(1, &vbo_);
    glGenBuffers(1, &ibo_);
    vboCap_ = 0;
    iboCap_ = 0;
    verts_.reserve(4096);
    indices_.reserve(6144);
    return true;
}

void UIRenderer::destroy() {
    if (vbo_) { glDeleteBuffers(1, &vbo_); vbo_ = 0; }
    if (ibo_) { glDeleteBuffers(1, &ibo_); ibo_ = 0; }
    vboCap_ = iboCap_ = 0;
    fontTex_.destroy();
    shader_.destroy();
}

void UIRenderer::begin(int screenW, int screenH, float uiScaleSetting) {
    screenW_ = std::max(1, screenW);
    screenH_ = std::max(1, screenH);
    float aspect = (float)screenW_ / (float)screenH_;
    float baseShort = 380.f / clampf(uiScaleSetting, 0.75f, 1.35f);
    if (aspect >= 1.0f) {
        uiH_ = baseShort;
        uiW_ = baseShort * aspect;
    } else {
        uiW_ = baseShort;
        uiH_ = baseShort / aspect;
    }
    ortho_ = Mat4::ortho(0.f, uiW_, uiH_, 0.f, -1.f, 1.f);
    verts_.clear();
    indices_.clear();
    mode_ = BatchMode::Solid;

    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
}

void UIRenderer::end() {
    flush();
}

void UIRenderer::setMode(BatchMode m) {
    if (m != mode_) {
        flush();
        mode_ = m;
    } else if (verts_.size() > 60000) {
        flush();
    }
}

void UIRenderer::flush() {
    if (indices_.empty() || !vbo_ || !ibo_) {
        verts_.clear();
        indices_.clear();
        return;
    }

    shader_.use();
    shader_.setMat4(shader_.uniform("uOrtho"), ortho_);
    shader_.setInt(shader_.uniform("uTex"), 0);
    if (mode_ == BatchMode::Solid) {
        shader_.setFloat(shader_.uniform("uUseTex"), 0.0f);
    } else if (mode_ == BatchMode::Atlas && atlasTex_) {
        atlasTex_->bind(0);
        shader_.setFloat(shader_.uniform("uUseTex"), 1.0f);
    } else {
        fontTex_.bind(0);
        shader_.setFloat(shader_.uniform("uUseTex"), 1.0f);
    }

    size_t vBytes = verts_.size() * sizeof(UIVertex);
    size_t iBytes = indices_.size() * sizeof(uint16_t);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    if (vBytes > vboCap_) {
        vboCap_ = std::max(vBytes * 2, (size_t)65536);
        glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)vboCap_, nullptr, GL_DYNAMIC_DRAW);
    }
    glBufferSubData(GL_ARRAY_BUFFER, 0, (GLsizeiptr)vBytes, verts_.data());

    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibo_);
    if (iBytes > iboCap_) {
        iboCap_ = std::max(iBytes * 2, (size_t)32768);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)iboCap_, nullptr, GL_DYNAMIC_DRAW);
    }
    glBufferSubData(GL_ELEMENT_ARRAY_BUFFER, 0, (GLsizeiptr)iBytes, indices_.data());

    GLint aPos = shader_.attrib("aPos");
    GLint aUV  = shader_.attrib("aUV");
    GLint aCol = shader_.attrib("aColor");
    if (aPos >= 0) { glEnableVertexAttribArray(aPos); glVertexAttribPointer(aPos, 2, GL_FLOAT, GL_FALSE, sizeof(UIVertex), (const void*)0); }
    if (aUV >= 0)  { glEnableVertexAttribArray(aUV);  glVertexAttribPointer(aUV,  2, GL_FLOAT, GL_FALSE, sizeof(UIVertex), (const void*)8); }
    if (aCol >= 0) { glEnableVertexAttribArray(aCol); glVertexAttribPointer(aCol, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(UIVertex), (const void*)16); }

    glDrawElements(GL_TRIANGLES, (GLsizei)indices_.size(), GL_UNSIGNED_SHORT, nullptr);

    if (aPos >= 0) glDisableVertexAttribArray(aPos);
    if (aUV >= 0)  glDisableVertexAttribArray(aUV);
    if (aCol >= 0) glDisableVertexAttribArray(aCol);

    verts_.clear();
    indices_.clear();
}

void UIRenderer::pushQuad(float x0, float y0, float x1, float y1,
                          float u0, float v0, float u1, float v1, Color4 col) {
    if (verts_.size() + 4 >= 65000) flush();
    uint16_t b = (uint16_t)verts_.size();
    verts_.push_back({x0, y0, u0, v0, col.r, col.g, col.b, col.a});
    verts_.push_back({x0, y1, u0, v1, col.r, col.g, col.b, col.a});
    verts_.push_back({x1, y1, u1, v1, col.r, col.g, col.b, col.a});
    verts_.push_back({x1, y0, u1, v0, col.r, col.g, col.b, col.a});
    indices_.push_back(b + 0); indices_.push_back(b + 1); indices_.push_back(b + 2);
    indices_.push_back(b + 0); indices_.push_back(b + 2); indices_.push_back(b + 3);
}

void UIRenderer::drawRect(float x, float y, float w, float h, Color4 col) {
    setMode(BatchMode::Solid);
    pushQuad(x, y, x + w, y + h, 0.f, 0.f, 1.f, 1.f, col);
}

void UIRenderer::drawCircleApprox(float cx, float cy, float radius, Color4 col, int segments) {
    setMode(BatchMode::Solid);
    if (verts_.size() + (size_t)segments + 2 >= 65000) flush();
    uint16_t centerIdx = (uint16_t)verts_.size();
    verts_.push_back({cx, cy, 0.f, 0.f, col.r, col.g, col.b, col.a});
    for (int i = 0; i <= segments; i++) {
        float a = (2.f * PI * i) / (float)segments;
        verts_.push_back({cx + std::cos(a) * radius, cy + std::sin(a) * radius, 0.f, 0.f, col.r, col.g, col.b, col.a});
        if (i > 0) {
            indices_.push_back(centerIdx);
            indices_.push_back((uint16_t)(centerIdx + i));
            indices_.push_back((uint16_t)(centerIdx + i + 1));
        }
    }
}

void UIRenderer::drawRingApprox(float cx, float cy, float innerR, float outerR, Color4 col, int segments) {
    setMode(BatchMode::Solid);
    if (verts_.size() + (size_t)(segments + 1) * 2 >= 65000) flush();
    uint16_t base = (uint16_t)verts_.size();
    for (int i = 0; i <= segments; i++) {
        float a = (2.f * PI * i) / (float)segments;
        float cs = std::cos(a), sn = std::sin(a);
        verts_.push_back({cx + cs * innerR, cy + sn * innerR, 0.f, 0.f, col.r, col.g, col.b, col.a});
        verts_.push_back({cx + cs * outerR, cy + sn * outerR, 0.f, 0.f, col.r, col.g, col.b, col.a});
        if (i > 0) {
            uint16_t i0 = (uint16_t)(base + (i - 1) * 2);
            indices_.push_back(i0); indices_.push_back(i0 + 1); indices_.push_back(i0 + 3);
            indices_.push_back(i0); indices_.push_back(i0 + 3); indices_.push_back(i0 + 2);
        }
    }
}

void UIRenderer::drawPanel(float x, float y, float w, float h, Color4 bg, Color4 borderHi, Color4 borderLo) {
    const float b = 2.f;
    drawRect(x, y, w, h, bg);
    drawRect(x, y, w, b, borderHi);
    drawRect(x, y, b, h, borderHi);
    drawRect(x, y + h - b, w, b, borderLo);
    drawRect(x + w - b, y, b, h, borderLo);
}

void UIRenderer::drawButton(const UIRect& r, const char* label, bool pressed, bool accent, bool enabled) {
    Color4 bg, hi, lo, txt;
    if (!enabled) {
        bg = {46, 48, 56, 210}; hi = {66, 68, 76, 210}; lo = {26, 28, 34, 210}; txt = {138, 140, 148, 230};
    } else if (accent) {
        bg = pressed ? Color4{176, 88, 28, 245} : Color4{212, 112, 36, 245};
        hi = {255, 174, 88, 255}; lo = {108, 48, 12, 255}; txt = {255, 252, 240, 255};
    } else {
        bg = pressed ? Color4{56, 62, 76, 242} : Color4{74, 80, 96, 240};
        hi = {134, 142, 164, 255}; lo = {30, 34, 44, 255}; txt = {244, 246, 252, 255};
    }
    drawPanel(r.x, r.y, r.w, r.h, bg, pressed ? lo : hi, pressed ? hi : lo);
    if (label && label[0]) {
        float sc = (r.h >= 30.f) ? 1.55f : 1.25f;
        float ty = r.y + (r.h - 7.f * sc) * 0.5f + (pressed ? 1.f : 0.f);
        drawTextCentered(label, r.x + r.w * 0.5f, ty, sc, txt, true);
    }
}

void UIRenderer::drawAtlasTile(int tileIdx, float x, float y, float w, float h, Color4 tint) {
    drawAtlasSubTile(tileIdx, 0.f, 0.f, 1.f, 1.f, x, y, w, h, tint);
}

void UIRenderer::drawAtlasSubTile(int tileIdx, float su0, float sv0, float su1, float sv1,
                                  float x, float y, float w, float h, Color4 tint) {
    if (tileIdx < 0 || tileIdx >= 256) return;
    setMode(BatchMode::Atlas);
    float col = (float)(tileIdx % 16);
    float row = (float)(tileIdx / 16);
    float eps = 0.08f / 16.f;
    float u0 = (col + su0) / 16.f + eps;
    float v0 = (row + sv0) / 16.f + eps;
    float u1 = (col + su1) / 16.f - eps;
    float v1 = (row + sv1) / 16.f - eps;
    pushQuad(x, y, x + w, y + h, u0, v0, u1, v1, tint);
}

void UIRenderer::drawItemStack(const ItemStack& stack, float x, float y, float size) {
    if (stack.empty() || !Items::isValid(stack.id)) return;
    const ItemDef& def = Items::get(stack.id);
    float pad = size * 0.14f;
    if (def.isBlock && Blocks::get(def.blockId).shape == BlockShape::Cube) {
        // Draw miniature isometric-tinted block preview (top + left + right shading) for extra depth!
        const BlockDef& bd = Blocks::get(def.blockId);
        float ix = x + pad, iy = y + pad, iw = size - pad * 2.f;
        drawAtlasTile(bd.tiles[2], ix + iw * 0.12f, iy, iw * 0.76f, iw * 0.36f, {255, 255, 255, 255});
        drawAtlasTile(bd.tiles[4], ix + iw * 0.06f, iy + iw * 0.32f, iw * 0.44f, iw * 0.64f, {226, 226, 232, 255});
        drawAtlasTile(bd.tiles[0], ix + iw * 0.50f, iy + iw * 0.32f, iw * 0.44f, iw * 0.64f, {184, 186, 194, 255});
    } else {
        drawAtlasTile(def.iconTile, x + pad, y + pad, size - pad * 2.f, size - pad * 2.f);
    }

    // Tool durability bar.
    if (def.maxDurability > 0 && stack.damage > 0) {
        float ratio = clampf(1.f - (float)stack.damage / (float)def.maxDurability, 0.f, 1.f);
        float bx = x + 3.f, by = y + size - 5.f, bw = size - 6.f;
        drawRect(bx, by, bw, 3.f, {18, 18, 22, 240});
        uint8_t r = (uint8_t)clampf((1.f - ratio) * 510.f, 0.f, 255.f);
        uint8_t g = (uint8_t)clampf(ratio * 510.f, 0.f, 255.f);
        drawRect(bx, by, bw * ratio, 2.f, {r, g, 36, 255});
    }

    // Stack count badge.
    if (stack.count > 1) {
        char buf[12];
        std::snprintf(buf, sizeof(buf), "%u", (unsigned)stack.count);
        float sc = (size >= 30.f) ? 1.15f : 1.0f;
        float tw = measureText(buf, sc);
        drawText(buf, x + size - tw - 2.f, y + size - 8.f * sc - 1.f, sc, {255, 255, 255, 255}, true);
    }
}

void UIRenderer::drawText(const char* text, float x, float y, float scale, Color4 col, bool shadow) {
    if (!text || !text[0]) return;
    setMode(BatchMode::Font);

    auto emitPass = [&](float ox, float oy, Color4 c) {
        float cx = x + ox, cy = y + oy;
        for (const char* p = text; *p; ++p) {
            unsigned char ch = (unsigned char)*p;
            if (ch == '\n') {
                cx = x + ox;
                cy += 9.f * scale;
                continue;
            }
            if (ch >= 128) continue;
            if (ch > 32) {
                float gx = (float)(ch % 16);
                float gy = (float)(ch / 16);
                float u0 = gx / 16.f;
                float v0 = gy / 8.f;
                float u1 = (gx + 1.f) / 16.f;
                float v1 = (gy + 1.f) / 8.f;
                pushQuad(cx, cy, cx + 8.f * scale, cy + 8.f * scale, u0, v0, u1, v1, c);
            }
            cx += fontMetrics_.advance[ch] * scale;
        }
    };

    if (shadow) {
        uint8_t sa = (uint8_t)((col.a * 195) / 255);
        emitPass(scale * 0.85f, scale * 0.85f, {16, 16, 22, sa});
    }
    emitPass(0.f, 0.f, col);
}

void UIRenderer::drawTextCentered(const char* text, float cx, float y, float scale, Color4 col, bool shadow) {
    float w = measureText(text, scale);
    drawText(text, std::floor(cx - w * 0.5f), y, scale, col, shadow);
}

}  // namespace forge
