#pragma once
// The HUD's drawing kit on Foundry: the same calls the Godot HUD makes (top-left text positions, pixel units), so
// Hud.cpp is shared in substance with the Godot front end. Color and Vector2 here are small value types with the
// few members the HUD uses (they are not the engine's: those live in foundry::compat).
#include "GameState.hpp"
#include "Editor.hpp"

#include <cmath>
#include <vector>

namespace fd {

struct Color {
    float r = 0, g = 0, b = 0, a = 1;
    constexpr Color() = default;
    constexpr Color(float r_, float g_, float b_, float a_ = 1) : r(r_), g(g_), b(b_), a(a_) {}
    Color lerp(const Color& o, float t) const { return {r + (o.r - r) * t, g + (o.g - g) * t, b + (o.b - b) * t, a + (o.a - a) * t}; }
};
constexpr Color rgba(int r, int g, int b, int a = 255) { return Color(float(r) / 255.0f, float(g) / 255.0f, float(b) / 255.0f, float(a) / 255.0f); }

struct Vector2 {
    float x = 0, y = 0;
    constexpr Vector2() = default;
    constexpr Vector2(float x_, float y_) : x(x_), y(y_) {}
    Vector2 operator+(Vector2 o) const { return {x + o.x, y + o.y}; }
    Vector2 operator-(Vector2 o) const { return {x - o.x, y - o.y}; }
    Vector2 operator*(float k) const { return {x * k, y * k}; }
    Vector2 operator/(float k) const { return {x / k, y / k}; }
    Vector2& operator+=(Vector2 o) { x += o.x; y += o.y; return *this; }
    Vector2& operator-=(Vector2 o) { x -= o.x; y -= o.y; return *this; }
    Vector2& operator*=(float k) { x *= k; y *= k; return *this; }
    Vector2& operator/=(float k) { x /= k; y /= k; return *this; }
    float length() const { return std::sqrt(x * x + y * y); }
    Vector2 normalized() const { const float l = length(); return l > 0 ? Vector2(x / l, y / l) : Vector2(); }
};
using PackedVector2Array = std::vector<Vector2>;

class FdHud {
public:
    void setGame(const Game* g) { game_ = g; }
    void loadFont();                       // a system TTF if there is one, else the built-in bitmap font
    void unloadFont();
    void draw(float screenW, float screenH);   // the whole overlay for the current mode (Hud.cpp)

    void text(const char* s, float x, float y, int size, Color c);
    void textC(const char* s, float x, float y, int size, Color c) { text(s, x - measure(s, size) * 0.5f, y, size, c); }
    void shadowText(const char* s, float x, float y, int size, Color c) { text(s, x + 1, y + 1, size, Color(0, 0, 0, c.a * 0.8f)); text(s, x, y, size, c); }
    float measure(const char* s, int size);
    void line(Vector2 a, Vector2 b, float w, Color c);
    void disc(Vector2 c, float r, Color k);
    void circleLines(Vector2 c, float r, Color k, float w = 1.0f);
    void ring(Vector2 c, float r0, float r1, Color k);
    void rect(float x, float y, float w, float h, Color c);
    void rectLines(float x, float y, float w, float h, float t, Color c);
    void roundRect(float x, float y, float w, float h, float radius, Color c);
    void triangle(Vector2 a, Vector2 b, Vector2 c, Color k);
    void gradientV(float x, float y, float w, float h, Color top, Color bottom);
    // An editor image (uploaded again when its version changes): the part u0..u1, v0..v1 of it into the box.
    void image(int slot, const EdImage& img, float x, float y, float w, float h, float u0, float v0, float u1, float v1);
    // Godot's draw_arc: angles in radians (0 = +x, clockwise on screen), `width` pixels wide.
    void draw_arc(Vector2 c, float r, float a0, float a1, int segments, Color k, float width);
    Vector2 screen() const { return {w_, h_}; }

private:
    void drawOverlay();                    // Hud.cpp
    const Game* game_ = nullptr;
    float w_ = 1280, h_ = 720;
    int font_ = -1;                        // index into the kit's font table, -1 = bitmap font
};

}  // namespace fd
