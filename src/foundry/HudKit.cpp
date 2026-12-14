// The HUD drawing kit on the Foundry compat layer.
#include "HudKit.hpp"

#include "compat/raylib.hpp"

#include <algorithm>

namespace rl = foundry::compat;

namespace fd {

namespace {
rl::Font gFont{};
bool gHaveFont = false;
rl::Color C(const Color& c) {
    auto u = [](float v) { return (unsigned char)(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f); };
    return {u(c.r), u(c.g), u(c.b), u(c.a)};
}
rl::Vector2 V(Vector2 v) { return {v.x, v.y}; }
}  // namespace

void FdHud::loadFont() {
    // Windows' UI fonts (Wine and Proton prefixes carry some of them too); the bitmap font when none is there.
    const char* fonts[] = {"C:/Windows/Fonts/segoeui.ttf", "C:/Windows/Fonts/tahoma.ttf", "C:/Windows/Fonts/arial.ttf",
                           "C:/Windows/Fonts/verdana.ttf"};
    for (const char* f : fonts) {
        if (!::FileExists(f)) continue;
        gFont = rl::LoadFontEx(f, 40, nullptr, 0);
        if (rl::IsFontReady(gFont)) {
            rl::SetTextureFilter(gFont.texture, rl::TEXTURE_FILTER_BILINEAR);
            gHaveFont = true;
            font_ = 0;
            return;
        }
    }
}
void FdHud::unloadFont() {
    if (gHaveFont) rl::UnloadFont(gFont);
    gHaveFont = false; font_ = -1;
}

void FdHud::text(const char* s, float x, float y, int size, Color c) {
    if (!s || !*s) return;
    size += 2;   // the same allowance the Godot HUD makes over raylib's bitmap font sizes
    if (gHaveFont) rl::DrawTextEx(gFont, s, {std::round(x), std::round(y)}, float(size), 0.0f, C(c));
    else rl::DrawText(s, int(x), int(y), size, C(c));
}
float FdHud::measure(const char* s, int size) {
    if (!s || !*s) return 0;
    size += 2;
    return gHaveFont ? rl::MeasureTextEx(gFont, s, float(size), 0.0f).x : float(rl::MeasureText(s, size));
}
void FdHud::line(Vector2 a, Vector2 b, float w, Color c) { rl::DrawLineEx(V(a), V(b), w, C(c)); }
void FdHud::disc(Vector2 c, float r, Color k) { rl::DrawCircleV(V(c), r, C(k)); }
void FdHud::circleLines(Vector2 c, float r, Color k, float w) {
    if (w <= 1.0f) rl::DrawCircleLinesV(V(c), r, C(k));
    else rl::DrawRing(V(c), r - w * 0.5f, r + w * 0.5f, 0, 360, 48, C(k));
}
void FdHud::ring(Vector2 c, float r0, float r1, Color k) { rl::DrawRing(V(c), r0, r1, 0, 360, 64, C(k)); }
void FdHud::rect(float x, float y, float w, float h, Color c) { rl::DrawRectangleRec({x, y, w, h}, C(c)); }
void FdHud::rectLines(float x, float y, float w, float h, float t, Color c) { rl::DrawRectangleLinesEx({x, y, w, h}, t, C(c)); }
void FdHud::roundRect(float x, float y, float w, float h, float radius, Color c) {
    const float m = std::min(w, h);
    rl::DrawRectangleRounded({x, y, w, h}, m > 0 ? std::min(1.0f, 2.0f * radius / m) : 0.0f, 8, C(c));
}
void FdHud::triangle(Vector2 a, Vector2 b, Vector2 c, Color k) {
    const float area = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
    if (std::fabs(area) < 0.01f) return;
    if (area > 0) rl::DrawTriangle(V(a), V(b), V(c), C(k));
    else rl::DrawTriangle(V(a), V(c), V(b), C(k));   // the same winding as the rectangles
}

namespace {
struct EdTex { rl::Texture2D t{}; uint32_t version = 0; bool ok = false; };
EdTex gEdTex[2];
}
void FdHud::image(int slot, const EdImage& img, float x, float y, float w, float h, float u0, float v0, float u1, float v1) {
    if (img.w <= 0 || img.h <= 0 || img.rgba.empty()) return;
    EdTex& t = gEdTex[slot & 1];
    if (!t.ok || t.version != img.version) {
        if (t.ok) rl::UnloadTexture(t.t);
        rl::Image im{const_cast<uint8_t*>(img.rgba.data()), img.w, img.h, 1, rl::PIXELFORMAT_UNCOMPRESSED_R8G8B8A8};
        t.t = rl::LoadTextureFromImage(im);
        rl::SetTextureFilter(t.t, rl::TEXTURE_FILTER_BILINEAR);
        t.version = img.version; t.ok = true;
    }
    const float iw = float(img.w), ih = float(img.h);
    rl::DrawTexturePro(t.t, {u0 * iw, v0 * ih, (u1 - u0) * iw, (v1 - v0) * ih}, {x, y, w, h}, {0, 0}, 0.0f, rl::Color{255, 255, 255, 255});
}
void FdHud::gradientV(float x, float y, float w, float h, Color top, Color bottom) {
    rl::DrawRectangleGradientV(int(x), int(y), int(w), int(h), C(top), C(bottom));
}
void FdHud::draw_arc(Vector2 c, float r, float a0, float a1, int segments, Color k, float width) {
    // raylib's ring angles are in degrees, clockwise from +x on screen: the same orientation as Godot's arcs
    rl::DrawRing(V(c), r - width * 0.5f, r + width * 0.5f, a0 / 0.0174532925f, a1 / 0.0174532925f, std::max(segments, 4), C(k));
}

void FdHud::draw(float screenW, float screenH) {
    w_ = screenW; h_ = screenH;
    if (game_) drawOverlay();
}

}  // namespace fd
