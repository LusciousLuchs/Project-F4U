#pragma once
// The camera rig: cockpit (free look), chase, orbit, padlock, tower / LSO platform, fly-by and other aircraft.
// Works in the simulation's frame; each front end turns the result into its own camera.
#include "GameState.hpp"

namespace fd {

void updateCamera(CameraState& cam, const pac::World& w, float dt, const PointerState& ptr);
// Screen position (pixels, origin top left) of a world point; false when it is behind the eye.
bool projectPoint(const CameraState& cam, float screenW, float screenH, V3 world, float& x, float& y);

}  // namespace fd
