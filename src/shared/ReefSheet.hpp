#pragma once
// The pale water over a reef flat or a shallow lagoon: a translucent sheet just above the sea, its opacity taken from
// the depth. The depth comes from the island's grid, which on the big maps is 100 m: taken as it is, the edge of the
// sheet follows the grid in steps. So the depth is smoothed a little, given a little noise so that the edge wanders,
// and the squares where the edge runs are cut finer. No engine types: each front end turns the triangles into a mesh.
#include "Ground.hpp"
#include <vector>

namespace fd {

// One corner of a triangle: x/z in metres from the island's centre (simulation axes), opacity 0..0.75.
struct ReefVert { float x, z, a; };

// Triangles, three corners each, wound like the terrain's squares: (ix,iz) (ix+1,iz) (ix+1,iz+1), then
// (ix,iz) (ix+1,iz+1) (ix,iz+1).
std::vector<ReefVert> reefSheet(const pac::Island& isl);

}  // namespace fd
