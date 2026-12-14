#pragma once
// Islands and what is on them. An island is a heightfield with a surface type per cell (reef, beach, kunai grass,
// jungle, the coral runway, roads, rock, camp), an airfield with its revetments, and the ground units: Marine and
// Japanese Army infantry, trucks, tanks, AA emplacements and buildings.
#include "Aircraft.hpp"

namespace pac {

enum class Surface : uint8_t { Water, Reef, Sand, Grass, Jungle, Runway, Road, Rock, Camp,
                               Ash,     // volcanic ash and black sand (Iwo Jima)
                               Farm };  // cane, pineapple and rice fields (Oahu, Leyte)

// A runway: from `a` (the take-off end, into the wind) to `b`. Coral, rolled hard, at elevation `elev`.
struct Runway { V3 a{}, b{}; float halfWidth = 30; float heading = 0; float elev = 4; };
// A parking spot in a revetment (the earth or coconut-log U that keeps blast and fragments off a parked aircraft).
struct Revetment { V3 pos{}; float heading = 0; };

struct Island {
    int id = 0; std::string name; Nation owner = Nation::IJN;
    V3 center{}; float half = 4000; int n = 0; float cell = 25;
    int style = 0;                           // 0 volcanic (a ridge, jungle), 1 low coral island (flat, palms),
                                             // 2 volcanic ash (bare, scrub), 3 high island with farmland on the plains
    bool detail = false;                     // a fine-grained window into a bigger island (drawn instead of its cells)
    std::vector<uint8_t> hidden;             // per grid point (empty: none): covered by a detail window, not drawn
    std::vector<float> h;                    // n*n, metres above sea level (negative: the reef flat and lagoon)
    std::vector<uint8_t> surf;               // Surface
    std::vector<uint8_t> canopy;             // tree height, metres (0: open)
    std::vector<Runway> runways;
    std::vector<Revetment> revetments;
    std::vector<std::vector<V3>> roads;      // polylines, world x/z (y: ground)
    V3 beach{}; float beachHeading = 0;      // the invasion beach and the direction inland from it
    V3 camp{};                               // the garrison area

    bool inside(float x, float z) const { return std::fabs(x - center.x) < half && std::fabs(z - center.z) < half; }
    float heightAt(float x, float z) const;  // bilinear; -50 outside the grid
    Surface surfaceAt(float x, float z) const;
    float canopyAt(float x, float z) const;
    V3 normalAt(float x, float z) const;
    int index(float x, float z) const;       // the nearest cell, -1 outside
    // A grid square (ix..ix+1, iz..iz+1) that a detail window draws instead.
    bool hiddenQuad(int ix, int iz) const {
        if (hidden.empty()) return false;
        const size_t i = size_t(iz * n + ix);
        return hidden[i] && hidden[i + 1] && hidden[i + size_t(n)] && hidden[i + size_t(n) + 1];
    }
    float x0() const { return center.x - half; }
    float z0() const { return center.z - half; }
};
void generateIsland(Island& isl, uint64_t seed, bool airfield);

// ---------------- shaped islands (the historical maps) ----------------
// An island described by its outline: polygons, strips (a polyline with a half-width: an atoll's islets, a reef, a
// mountain range) and ellipses. Land shapes make the coast, Water shapes cut harbours and lagoons into it, Reef shapes
// lay coral just under the surface, Hill and Cone shapes raise the ground.
enum class ShapeRole : uint8_t { Land, Water, Reef, Hill, Cone };
struct LandShape {
    ShapeRole role = ShapeRole::Land;
    std::vector<V3> pts;            // polygon (width 0, closed) or polyline (width > 0); world x/z, metres
    float width = 0;                // polyline: half-width
    V3 c{}; float rx = 0, rz = 0, rot = 0;   // ellipse (no pts): centre, semi-axes (rx along heading `rot`)
    float h = 0;                    // Hill/Cone: peak height; Water: depth (default 14 m)
    float scale = 0;                // Hill on a polygon: how far inside it reaches its peak (default 2 km)
    bool top = false;               // Land: stands in the harbour or lagoon that Water shapes cut (Ford Island, an atoll's islets)
};
// An airfield: a runway along `heading` (take-off toward it), the camp to one side (+1 right, -1 left), revetments.
struct FieldSpec { V3 c{}; float heading = 0, length = 1300, elev = 0; int campSide = 1; bool main = true; };
struct IslandSpec {
    std::string name; Nation owner = Nation::IJN; int style = 0;
    V3 center{}; float half = 4000, cell = 25;
    std::vector<LandShape> shapes;
    std::vector<FieldSpec> fields;
    float rough = 1;                // coastline wobble (1: a few hundred metres)
    float fringe = -1;              // fringing reef width (-1: by style)
    float trees = 1;                // how much of a coral island is under palms and scrub (the rest open sand and grass)
    bool hasBeach = false; V3 beach{}; float beachHeading = 0;   // the invasion beach and the way inland
    bool hasCamp = false; V3 camp{};
    struct Window { V3 center; float half, cell; };
    std::vector<Window> detail;     // fine 25 m windows (airfields, beaches) in a coarse grid
};
// Builds the grids of a shaped island: the detail windows first, then the whole island (so that the detail answers
// height queries where it exists). Every grid carries the spec's name, owner and style.
std::vector<Island> generateShaped(const IslandSpec& spec, uint64_t seed);

// ---------------- ground units ----------------
enum class UnitType : uint8_t {
    Marine, IJASoldier,                               // infantry: USMC (M1 Garand, BAR), IJA (Type 99 Arisaka, Type 96 LMG)
    TruckCCKW, TruckType94,                           // GMC CCKW-353 2½-ton 6x6; Isuzu Type 94 6x4
    TankM4A2, TankHaGo,                               // M4A2 Sherman (the Marine Corps' diesel Sherman); Type 95 Ha-Go light tank
    AABofors, AAM45, AA90mm, AAType96, AAType89,      // 40 mm M1 Bofors, M45 quad .50, 90 mm M1; 25 mm Type 96 triple, 12.7 cm Type 89 twin
    Quonset, Tent, TowerUS, HangarIJN, BarracksIJN, BunkerIJN, FuelDump,
    COUNT
};
struct UnitDef {
    UnitType type; Nation side; const char* key; const char* name;
    float halfL, halfW, height;     // hit box
    float armorMm;                  // what a bullet must penetrate to hurt it (0: soft)
    float hp;                       // 1 = an ordinary truck
    float speed;                    // road speed, m/s
    int weapon; float weaponRange, rof;   // ground weapon (ammo kind, -1 none), rounds per second
    int aaKind, aaBarrels;          // AA mount (-1 none), see AAMount::kind
    bool infantry, vehicle, structure;
};
const UnitDef& unitDef(UnitType t);

enum class UnitState : uint8_t { Idle, Move, Prone, Fire, Dead };
struct GroundUnit {
    int id = 0; UnitType type{}; Nation side{}; int island = -1;
    V3 pos{}; float heading = 0, speed = 0, turret = 0;
    float health = 1; bool dead = false; float burn = 0, deadTime = 0;
    UnitState state = UnitState::Idle; float stateTimer = 0, cooldown = 0, suppressed = 0, anim = 0;
    std::vector<V3> path; int pathIdx = 0; bool loop = false;
    int leader = -1; V3 formation{};     // infantry: follow the squad leader at this offset (leader frame: x fwd, z right)
    int target = -1; float retarget = 0; // ground target of its weapon, looked for once a second
    bool hasAA = false; int aaIndex = -1; // index into World::unitAA
    int lastAttacker = -1;
    const UnitDef& def() const { return unitDef(type); }
    bool alive() const { return !dead; }
};

} // namespace pac
