#pragma once
// Missions: carrier operations first. Every mission is flown in any of the four aircraft, off (and back onto)
// that aircraft's own navy's carrier. Both task groups are always at sea.
#include "AI.hpp"
#include "Maps.hpp"

namespace pac {

enum class MissionType : uint8_t { DeckLaunch, Qualification, Recovery, DamagedRecovery, Sortie, AirfieldStrike, CloseSupport, AntiShipping, FreeFlight, COUNT };

struct MissionInfo { MissionType type; const char* key; const char* title; const char* briefing; };
const MissionInfo& missionInfo(MissionType t);
const char* sortieTitle(Type t);
const char* sortieBriefing(Type t);
std::string missionTitle(MissionType m, Type t, MapId map);
std::string missionBriefing(MissionType m, Type t, MapId map);
// A map the mission can be flown on by that aircraft's side (the given one if it can, else the first that can).
MapId mapForMission(MissionType m, Type t, MapId wanted);
Type typeFromKey(const char* key, bool* ok = nullptr);   // "f4u", "sbd", "a6m", "b5n"
const char* typeKey(Type t);

// A scenario's goals (all must be met; Land: and then land, on a carrier or a friendly strip).
enum class GoalKind : uint8_t { SinkShips, AirKills, GroundKills, Defend, Survive, Land, COUNT };
struct ScGoal { GoalKind kind = GoalKind::SinkShips; int count = 1; };

struct Mission {
    MissionType type = MissionType::DeckLaunch;
    Type aircraft = Type::F4U;
    std::string title, briefing;
    float time = 0, nextVector = 20, endTimer = -1;
    bool over = false, success = false, raidDone = false, landed = false, objective = false, airborne = false;
    std::string result, objectiveText;
    std::vector<int> raid, friends;
    int homeShip = -1, targetShip = -1;
    int targetIsland = -1, homeIsland = -1;   // the island being attacked / the side's own island
    int needKills = 0;                       // ground missions: what counts as the job done
    MapId map = MapId::PacificOcean;
    // a scenario from the editor: judged by its goals
    bool custom = false;
    std::vector<ScGoal> goals; std::vector<bool> goalMet;
    float timeLimit = 0;        // seconds (0: none)
    int enemyShips0 = 0;        // enemy ships afloat at the start
};

// Sets up the mission on a map (when the map has nothing for it to do, such as an airfield strike with no enemy
// airfield, on mapForMission's choice instead).
void setupMission(World& w, Mission& m, MissionType t, Type playerType, uint64_t seed, MapId map = MapId::Guadalcanal);
void updateMission(World& w, Mission& m, float dt);
std::string debrief(const World& w, const Mission& m);
// Bearing (deg, from north) and range (nm) from a to b, as a fighter director would give it.
void bearingRange(V3 from, V3 to, float& bearingDeg, float& rangeNm);

} // namespace pac
