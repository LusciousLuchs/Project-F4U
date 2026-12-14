#pragma once
// Value noise for the terrain generators (Ground.cpp, Terrain.cpp).
#include "Math.hpp"
#include <cmath>
#include <cstdint>

namespace pac {

// ---------------- noise ----------------
namespace noise {
inline uint32_t hash3(int x, int z, uint32_t seed) {
    uint32_t h = uint32_t(x) * 374761393u + uint32_t(z) * 668265263u + seed * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}
inline float vnoise(float x, float z, uint32_t seed) {
    const int xi = int(std::floor(x)), zi = int(std::floor(z));
    const float fx = x - float(xi), fz = z - float(zi);
    auto v = [&](int a, int b) { return float(hash3(xi + a, zi + b, seed) & 0xFFFFFF) / float(0xFFFFFF); };
    const float u = fx * fx * (3 - 2 * fx), w = fz * fz * (3 - 2 * fz);
    return lerpf(lerpf(v(0, 0), v(1, 0), u), lerpf(v(0, 1), v(1, 1), u), w);
}
inline float fbm(float x, float z, uint32_t seed, int oct = 4) {
    float a = 0, amp = 0.5f, tot = 0;
    for (int i = 0; i < oct; ++i) { a += amp * vnoise(x, z, seed + uint32_t(i) * 101u); tot += amp; x *= 2.03f; z *= 2.03f; amp *= 0.5f; }
    return a / tot;
}
}  // namespace noise

} // namespace pac
