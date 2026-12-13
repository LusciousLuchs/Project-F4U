#pragma once
// Conversions between the simulation's frame (x north, y up, z east) and Foundry's (y up, -z north), shared by the
// scene and the land renderer. The Blender models face -Z.
#include "HudKit.hpp"   // fd::Color

#include "compat/raylib.hpp"

#include <algorithm>

namespace fd {

inline foundry::compat::Vector3 G(pac::V3 v) { return {v.z, v.y, -v.x}; }

inline foundry::compat::Color toRl(const Color& c) {
    auto u = [](float v) { return (unsigned char)(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f); };
    return {u(c.r), u(c.g), u(c.b), u(c.a)};
}

// A body-frame pose (body x forward, y up, z right) at `p` (relative to the eye) as a model matrix.
inline foundry::compat::Matrix poseMatrix(const pac::Quat& q, pac::V3 p) {
    const foundry::compat::Vector3 X = G(q.rotate({0, 0, 1})), Y = G(q.rotate({0, 1, 0})), F = G(q.rotate({1, 0, 0})), T = G(p);
    foundry::compat::Matrix m{};
    m.m0 = X.x; m.m1 = X.y; m.m2 = X.z;
    m.m4 = Y.x; m.m5 = Y.y; m.m6 = Y.z;
    m.m8 = -F.x; m.m9 = -F.y; m.m10 = -F.z;
    m.m12 = T.x; m.m13 = T.y; m.m14 = T.z; m.m15 = 1;
    return m;
}

}  // namespace fd
