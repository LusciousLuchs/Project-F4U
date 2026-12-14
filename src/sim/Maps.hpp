#pragma once
// The maps: eight places in the Pacific war, with their islands (real coastlines, mountains, reefs, harbours and
// airfields, as near as a few dozen points can draw them), where each navy's carriers stand, the wind, the fleet at
// anchor, and who is landing where.
#include "World.hpp"

namespace pac {

enum class MapId : uint8_t { PacificOcean, Philippines, Micronesia, Midway, PearlHarbor, Makin, Guadalcanal, IwoJima, COUNT };

struct AnchoredShip { ShipClass cls; const char* name; V3 pos; float heading; };

struct MapIsland {
    IslandSpec spec;
    int infantry = 0, trucks = 0, tanks = 0, parked = 0; bool aa = false;   // the garrison (0 infantry: none)
    const char* field = nullptr;   // the main airfield's name ("Hickam Field")
};

struct MapDef {
    MapId id;
    const char* key;          // "pearl", ...
    const char* name;         // "Pearl Harbor"
    const char* when;         // "7 December 1941"
    const char* blurb;
    std::vector<MapIsland> islands;
    V3 station[2]{};          // where each navy's carrier task group starts (index: Nation)
    float windFrom = 0;       // radians, the way the wind comes from (the carriers steam into it)
    float windKts = 8;
    int invasion = -1;        // the island being invaded (the side that does not own it lands), -1 none
    std::vector<AnchoredShip> anchored[2];   // ships at anchor or moored, by side
    V3 surface[2]{};          // where each navy's surface force works (anti-shipping at sea)
    float half = 150000;      // the map's extent from the origin (the editor's view), metres
    const char* landers = "Marines";            // who comes ashore at the invasion beach
    const char* anchorage[2] = {"", ""};        // where each side's ships lie at anchor ("Battleship Row")
};

// What a side can be sent to do on a map: an enemy airfield to strike, an invasion to support or attack.
bool missionOnMap(MapId map, int missionType, Nation side);
int enemyAirfieldIsland(const MapDef& m, Nation side);   // index into m.islands, -1 none
int ownAirfieldIsland(const MapDef& m, Nation side);

const MapDef& mapDef(MapId id);
const char* mapKey(MapId id);
MapId mapFromKey(const char* key, bool* ok = nullptr);

// Puts the map's islands (and their garrisons, when `garrisons`) into the world; `home[i]` gets the grid that holds
// island i's airfield and camp. The terrain is generated once per map and kept.
void buildMap(World& w, MapId id, std::vector<int>& home, bool garrisons, uint64_t seed);

}  // namespace pac
