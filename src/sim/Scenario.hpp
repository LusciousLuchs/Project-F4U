#pragma once
// Scenarios: battles people make in the editor and save. A scenario is a map, the player's aircraft and where they
// start, and what is in the battle: carrier task groups, surface forces, single ships (at sea or at anchor), PT boats,
// flights of aircraft with their jobs, ground units, extra islands, and the goals that make it a win. Saved as text,
// one thing per line, `key=value` pairs (see scenarioToText), so a file can be read and fixed by hand.
#include "Mission.hpp"

namespace pac {

enum class ScKind : uint8_t { Carrier, Surface, Ship, PtBoats, Flight, Ground, Island, COUNT };
enum class FlightJob : uint8_t { Cap, Strike, Ground, Escort, Sweep, COUNT };
enum class StartKind : uint8_t { Deck, Air, Runway, COUNT };

const char* scKindName(ScKind k);          // "Carrier task group", ...
const char* scKindKey(ScKind k);           // "carrier", ...
const char* flightJobName(FlightJob j);    // "Combat air patrol", ...
const char* flightJobKey(FlightJob j);
const char* startKindName(StartKind s);
const char* goalName(GoalKind g);          // "Sink ships", ...
const char* goalKey(GoalKind g);

struct ScItem {
    ScKind kind = ScKind::Flight;
    Nation side = Nation::USN;
    V3 pos{};                    // world x/z; y: altitude (flights)
    float heading = 0;           // radians
    float kts = 0;               // ships: speed (0 for a ship: at anchor)
    int count = 1;               // aircraft in a flight, PT boats, ground units (infantry: squads of eight)
    ShipClass cls = ShipClass::Fletcher;
    Type type = Type::F4U;       // a flight's aircraft
    FlightJob job = FlightJob::Cap;
    UnitType unit = UnitType::Marine;
    bool battleship = false, cruisers = true;   // carrier task groups and surface forces
    float skill = 0.6f;          // a flight's pilots, 0..1
    V3 target{}; bool hasTarget = false;        // strike and ground-attack flights: where they go
    std::string name;            // a ship's or flight's name ("" : chosen for it)
    float size = 3000;           // islands: half the side of the square they stand in
    int style = 0;               // islands: 0 volcanic, 1 coral
    bool airfield = true;        // islands
    int garrison = 24;           // islands: infantry
};

struct Scenario {
    std::string name = "New scenario";
    std::string description;
    MapId map = MapId::PacificOcean;
    bool garrisons = true;       // the map's own garrisons, AA and parked aircraft
    bool anchored = true;        // the map's own ships at anchor (Battleship Row, Truk)
    Type player = Type::F4U;
    StartKind start = StartKind::Deck;
    V3 startPos{0, 1500, -8000}; float startHeading = 0;   // in the air (y: altitude), or the runway nearest it
    float windFrom = 0, windKts = 8;   // radians, knots
    float timeLimit = 0;         // minutes (0: none)
    std::vector<ScItem> items;
    std::vector<ScGoal> goals;

    Nation side() const { return aircraftDef(player).nation; }
};

// A scenario's starting point for the editor: the map's own carrier groups at their stations, the wind, a goal.
Scenario newScenario(MapId map, Type player);

std::string scenarioToText(const Scenario& sc);
bool scenarioFromText(Scenario& sc, const std::string& text, std::string* err = nullptr);
bool saveScenario(const Scenario& sc, const std::string& path, std::string* err = nullptr);
bool loadScenario(Scenario& sc, const std::string& path, std::string* err = nullptr);

// Built-in example scenarios (shown in the menu's list with the player's own).
const std::vector<Scenario>& exampleScenarios();

// The world as the scenario describes it, and the Mission that judges it (m.custom).
void setupScenario(World& w, Mission& m, const Scenario& sc, uint64_t seed);
// Where a scenario's islands are (the map's and its own), without the units: the editor's chart.
void scenarioTerrain(World& w, const Scenario& sc);

}  // namespace pac
