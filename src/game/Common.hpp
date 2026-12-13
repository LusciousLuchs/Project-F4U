#pragma once
// Shared bits for the Godot side: frame conversion between the simulation and Godot, small helpers.
//
// The simulation's world frame is x north, y up, z east; aircraft bodies are x forward, y up, z right. Godot is
// y up with -z "forward", so sim (x, y, z) maps to Godot (z, y, -x): north is -Z, east is +X. The same rotation
// takes a body frame to a node's local frame, which is how the Blender models are laid out (nose toward -Z).
#include "GameState.hpp"

#include <godot_cpp/variant/basis.hpp>
#include <godot_cpp/variant/color.hpp>
#include <godot_cpp/variant/transform3d.hpp>
#include <godot_cpp/variant/vector3.hpp>

namespace fd {

inline godot::Vector3 G(V3 v) { return {v.z, v.y, -v.x}; }
inline V3 S(godot::Vector3 v) { return {-v.z, v.y, v.x}; }

// Rotation (body -> world) as a Godot basis: columns are the images of the node's local axes.
inline godot::Basis GB(const pac::Quat& q) {
    const V3 f = q.rotate({1, 0, 0}), u = q.rotate({0, 1, 0}), r = q.rotate({0, 0, 1});
    return godot::Basis(G(r), G(u), -G(f));
}
// A body-frame pose at sim position p (relative to the floating origin O).
inline godot::Transform3D GT(const pac::Quat& q, V3 p, V3 O) { return godot::Transform3D(GB(q), G(p - O)); }

inline godot::Color rgba(int r, int g, int b, int a = 255) { return godot::Color(r / 255.0f, g / 255.0f, b / 255.0f, a / 255.0f); }

}  // namespace fd
