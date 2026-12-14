#include "Mission.hpp"
#include "Scenario.hpp"
#include <cstdio>
#include <cstring>

namespace pac {

const MissionInfo& missionInfo(MissionType t) {
    static const MissionInfo info[] = {
        {MissionType::DeckLaunch, "launch", "Deck launch",
         "You are spotted at the after end of the flight deck with a full load, the ship steaming into the wind. "
         "Run the engine up against the brakes, half flaps, then brakes off and full power. Keep her straight with "
         "the rudder as the tail comes up and fly her off the bow. Gear up, flaps up, climb to 3,000 feet."},
        {MissionType::Qualification, "qual", "Carrier qualification",
         "One launch and one arrested landing, graded. Take off, climb to the pattern, then come back aboard: "
         "line up well astern, gear, hook and flaps down, a flat approach at the approach speed. On the US deck, "
         "follow the paddles and chop the throttle on the CUT. On the Japanese deck, keep the red lamp level with "
         "the green one and chop the throttle over the round-down yourself."},
        {MissionType::Recovery, "recovery", "Recovery",
         "You are on a long final behind your carrier with the deck ready. Fly the approach, catch a wire."},
        {MissionType::DamagedRecovery, "damaged", "Shot-up recovery",
         "Flak over the target: oil streaming from the cooler, the hydraulics gone (the emergency system will blow "
         "the gear down once), the right wing holed. Keep the power low to save the engine and get aboard before it "
         "seizes. Without flaps you will come in faster."},
        {MissionType::Sortie, "sortie", "Combat sortie",
         "The sortie depends on the aircraft: fighters defend their carrier from a strike, the Dauntless dive-bombs "
         "the Japanese carrier and the Kate torpedoes the American one. Then fly home and land."},
        {MissionType::AirfieldStrike, "airfield", "Airfield strike",
         "Fighters strafe the enemy island airfield, the Dauntless dive-bombs it, the Kate bombs it level from 10,000 "
         "feet with an 800 kg bomb. Parked aircraft, fuel, flak and hangars. Their fighters will scramble."},
        {MissionType::CloseSupport, "cas", "Close air support",
         "Troops are coming ashore. Support your own side's against the bunkers, tanks and troops in front of them, or "
         "attack the other side's beachhead. Look before you shoot: the two lines are close."},
        {MissionType::AntiShipping, "shipping", "Anti-shipping strike",
         "A cruiser and destroyer force at sea or ships at anchor, PT boats about. Bomb or torpedo the biggest ship you can "
         "reach; fighters strafe the PT boats and the destroyers' AA."},
        {MissionType::FreeFlight, "free", "Free flight",
         "Your carrier, a clear sky, nobody shooting. Take off, fly, land, as often as you like."},
    };
    return info[int(t) < int(MissionType::COUNT) ? int(t) : 0];
}

const char* sortieTitle(Type t) {
    switch (t) {
    case Type::F4U: return "CAP: torpedo planes inbound";
    case Type::A6M: return "CAP: dive bombers inbound";
    case Type::SBD: return "Strike: dive-bomb the carrier";
    default: return "Strike: torpedo attack";
    }
}
const char* sortieBriefing(Type t) {
    switch (t) {
    case Type::F4U:
        return "Radar has Kates coming in low with a Zero escort. Launch, climb and get between them and the ship. "
               "Go for the torpedo planes before they reach their drop point; leave the Zekes to the rest of the CAP. "
               "Don't turn with a Zero: dive, extend, come back with speed. Then land aboard.";
    case Type::A6M:
        return "Dauntlesses are coming in high with Corsairs over them. Launch from Amagumo and climb hard: the dive "
               "bombers push over at 14,000 feet. Catch them before the dive or in it. Don't dive with a Corsair, "
               "turn with it. Then land aboard.";
    case Type::SBD:
        return "You lead six Dauntlesses at 14,000 feet, Corsairs above. The Japanese carrier is ahead. Get directly "
               "over her, open the dive flaps and roll into a 70-degree dive; release at about 2,000 feet and pull out "
               "low. Then fly home to Coral Strait and land.";
    default:
        return "You lead six Kates with Zeros as escort against the American carrier. Let down to wave-top height well "
               "out, slow to 150 knots or less, close to 1,000 yards on a course that meets her and drop (no faster than "
               "about 180 knots, no higher than about 300 feet). She will turn toward you. Then fly home to Amagumo and land.";
    }
}

namespace {
std::string subst(std::string s, const char* key, const std::string& v) {
    for (size_t at = s.find(key); at != std::string::npos; at = s.find(key, at + v.size())) s.replace(at, std::strlen(key), v);
    return s;
}
// The names a mission's text needs on a map: the enemy field, the invasion island, who lands, the anchorage.
struct MissionNames { std::string field, island, landers, anchorage; bool weLand = false, anchored = false; };
MissionNames namesFor(Type t, MapId map) {
    const MapDef& md = mapDef(map);
    const Nation side = aircraftDef(t).nation, enemy = side == Nation::USN ? Nation::IJN : Nation::USN;
    MissionNames n;
    const int ei = enemyAirfieldIsland(md, side);
    if (ei >= 0) n.field = md.islands[size_t(ei)].field ? md.islands[size_t(ei)].field : md.islands[size_t(ei)].spec.name + " airfield";
    if (md.invasion >= 0) {
        n.island = md.islands[size_t(md.invasion)].spec.name;
        n.weLand = md.islands[size_t(md.invasion)].spec.owner != side;
    }
    n.landers = md.landers;
    n.anchored = !md.anchored[int(enemy)].empty();
    n.anchorage = md.anchorage[int(enemy)];
    return n;
}
}  // namespace

MapId mapForMission(MissionType m, Type t, MapId wanted) {
    const Nation side = aircraftDef(t).nation;
    if (missionOnMap(wanted, int(m), side)) return wanted;
    const MapId order[] = {MapId::Guadalcanal, MapId::Midway, MapId::IwoJima, MapId::Philippines, MapId::Micronesia, MapId::Makin, MapId::PearlHarbor, MapId::PacificOcean};
    for (MapId id : order) if (missionOnMap(id, int(m), side)) return id;
    return MapId::PacificOcean;
}

std::string missionTitle(MissionType m, Type t, MapId map) {
    const bool us = aircraftDef(t).nation == Nation::USN;
    const MissionNames n = namesFor(t, map);
    switch (m) {
    case MissionType::Sortie: return sortieTitle(t);
    case MissionType::AirfieldStrike:
        if (n.field.empty()) return "Airfield strike (no enemy airfield here)";
        return subst(t == Type::F4U ? "Fighter sweep: strafe {F}" : t == Type::SBD ? "Strike: dive-bomb {F}" : t == Type::A6M ? "Strafe {F}" : "Level-bomb {F}", "{F}", n.field);
    case MissionType::CloseSupport:
        if (n.island.empty()) return "Close support (no landing here)";
        return subst(n.weLand ? (us ? "Close support: the landing on {I}" : "Support our landing on {I}")
                             : (us ? "Hit the Japanese landing on {I}" : "Attack the American beachhead on {I}"), "{I}", n.island);
    case MissionType::AntiShipping:
        if (n.anchored) return subst(us ? "Strike: the ships at {A}" : "Attack {A}", "{A}", n.anchorage);
        return us ? (t == Type::SBD ? "Strike: Japanese cruiser force" : "Strafe: Japanese destroyers and PT boats")
                  : (t == Type::B5N ? "Torpedo the American cruisers" : "Strafe: American PT boats");
    default: return missionInfo(m).title;
    }
}
std::string missionBriefing(MissionType m, Type t, MapId map) {
    const bool us = aircraftDef(t).nation == Nation::USN;
    const MissionNames n = namesFor(t, map);
    std::string s;
    switch (m) {
    case MissionType::Sortie: return sortieBriefing(t);
    case MissionType::AirfieldStrike:
        if (n.field.empty()) return "There is no enemy airfield on this map. Choose another map for an airfield strike.";
        switch (t) {
        case Type::F4U: s = "Four Corsairs, low and fast across {F}. Take out the 25 mm triples around the runway first, then the Zeros "
                            "in their revetments and the fuel. Short bursts, pull out by 300 feet: the trees are taller than they look. "
                            "Zeros will be scrambling. Then home to Coral Strait."; break;
        case Type::SBD: s = "Six Dauntlesses at 14,000 feet over {F}, Corsairs above. Pick a hangar, the fuel dump or the aircraft in "
                            "the revetments, dive at 70 degrees, release at 2,000 feet. Expect 25 mm and 12.7 cm flak and Zeros off the runway."; break;
        case Type::A6M: s = "Four Zeros against {F}. Strafe the parked aircraft and the Bofors and quad .50s round the strip. American "
                            "flak is heavy and accurate; go in fast and low and don't make a second pass from the same direction. "
                            "Fighters will be scrambling."; break;
        default:        s = "Six Kates, each with an 800 kg bomb, in a tight vee at 10,000 feet over {F}: the lead aimer drops and the rest "
                            "drop on him. Hold the run straight and level whatever the flak does. Zeros escort."; break;
        }
        return subst(s, "{F}", n.field);
    case MissionType::CloseSupport:
        if (n.island.empty()) return "Nobody is landing anywhere on this map. Choose another map for close support.";
        if (n.weLand && us)
            s = "{L} landed on {I} at dawn and are held up a few hundred yards inland by bunkers, tanks and 25 mm guns. Help them "
                "through: the Japanese positions are on the inland side. Our troops and tanks are on the beach side, and the "
                "destroyers offshore are ours too.";
        else if (n.weLand)
            s = "{L} is ashore on {I}. Hit the American positions inland of the beach: the guns, the tanks and the Marines dug in "
                "behind them. Our troops are on the beach side, our destroyers offshore.";
        else if (us)
            s = "{L} is coming ashore on {I}. Attack the beachhead: the troops, the tanks and the supplies on the beach. Our "
                "Marines hold the inland side. Their destroyers offshore have good AA.";
        else
            s = "The Americans have landed on {I}: {L}, tanks and trucks on the beach and pushing inland. Attack the beachhead, "
                "the tanks and the trucks bringing up supplies. Our troops hold the inland side, with the bunkers. Corsairs patrol "
                "over the beach and the destroyers offshore have good AA.";
        return subst(subst(s, "{I}", n.island), "{L}", n.landers);
    case MissionType::AntiShipping:
        if (n.anchored)
            return subst(us ? "Ships of the Combined Fleet lie at {A}, cruisers and destroyers at anchor inside the island flak. "
                             "Dauntlesses: the biggest ship you can reach. Corsairs: the destroyers' AA and the gun positions. Zeros "
                             "will be up from the fields."
                           : "The American battleships lie moored in pairs at {A}. Kates: the outboard ships, low and slow across "
                             "the harbour (the water is shallow: drop below 100 feet). Zeros: the AA and any fighter that gets off the "
                             "ground.", "{A}", n.anchorage);
        return us ? "A Japanese force (an Agano-class cruiser and Kagero-class destroyers, perhaps more) is at sea, and their "
                    "gyoraitei are out. Our PT boats are going in too. Dauntlesses: the biggest ship. Corsairs: the destroyers' AA "
                    "and the torpedo boats."
                  : "An American cruiser force (a Cleveland, Fletcher-class destroyers, perhaps a heavy cruiser) is at sea with PT "
                    "boats about. Kates: torpedo the cruiser, low and slow. Zeros: strafe the PT boats, they are plywood and petrol.";
    default: return missionInfo(m).briefing;
    }
}

Type typeFromKey(const char* key, bool* ok) {
    static const char* keys[] = {"f4u", "sbd", "a6m", "b5n"};
    for (int i = 0; i < int(Type::COUNT); ++i) if (key && !std::strcmp(key, keys[i])) { if (ok) *ok = true; return Type(i); }
    if (ok) *ok = false;
    return Type::F4U;
}
const char* typeKey(Type t) { static const char* keys[] = {"f4u", "sbd", "a6m", "b5n"}; return keys[int(t) % int(Type::COUNT)]; }

void bearingRange(V3 from, V3 to, float& b, float& r) {
    const V3 d = to - from;
    b = std::atan2(d.z, d.x) / kDeg; if (b < 0) b += 360;
    r = std::sqrt(d.x * d.x + d.z * d.z) / 1852.0f;
}

static std::unique_ptr<AIPilot> pilotFor(int id, Role role, float skill) {
    auto p = std::make_unique<AIPilot>();
    p->id = id; p->role = role; p->skill = skill;
    return p;
}

static Nation enemyOf(Nation n) { return n == Nation::USN ? Nation::IJN : Nation::USN; }

// A strike: bombers in vics of three with an escort above and behind, all heading for `target`.
static void spawnStrike(World& w, Mission& m, Nation side, Type bomber, int bombers, int escorts, V3 center, float heading,
                        int targetShip, float bomberSkill, float escortSkill, int leaderOverride, std::vector<int>& out) {
    (void)m;
    const V3 fwd{std::cos(heading), 0, std::sin(heading)}, right{-std::sin(heading), 0, std::cos(heading)};
    const bool torp = bomber == Type::B5N;
    const Type fighter = side == Nation::USN ? Type::F4U : Type::A6M;
    const char* bname = torp ? "Kate" : "Dauntless";
    const char* fname = side == Nation::USN ? "Corsair" : "Zeke";
    const int home = w.carrierOf(side);
    int lead = leaderOverride;
    for (int i = 0; i < bombers; ++i) {
        char nm[32]; std::snprintf(nm, sizeof nm, "%s %d", bname, i + 1 + (leaderOverride >= 0 ? 1 : 0));
        const int id = w.spawn(bomber, side, nm);
        const int k = i + (leaderOverride >= 0 ? 1 : 0);
        const int v = k % 3, row = k / 3;
        const V3 off = fwd * (-50.0f * float(v != 0) - 150.0f * float(row)) + right * (v == 1 ? -40.0f : v == 2 ? 40.0f : 0.0f) + V3{0, -12.0f * float(row), 0};
        w.ac(id).placeFlying(center + off, heading, (torp ? 140 : 150) * kKnot, 0.8f);
        w.ac(id).homeShip = home;
        auto p = pilotFor(id, torp ? Role::TorpedoBomber : Role::DiveBomber, bomberSkill);
        p->cruiseAlt = center.y; p->targetShip = targetShip; p->home = w.ships[size_t(home)].pos; p->joinSide = (i % 2) ? 1.0f : -1.0f;
        p->aimJitter = V3{w.rng.normal(), 0, w.rng.normal()} * (1.0f - bomberSkill) * 0.05f;
        if (lead < 0) lead = id; else { p->leader = lead; p->slot = w.ac(lead).rot.unrotate(off); }
        w.ai[size_t(id)] = std::move(p);
        out.push_back(id);
    }
    for (int i = 0; i < escorts; ++i) {
        char nm[32]; std::snprintf(nm, sizeof nm, "%s %d", fname, i + 1);
        const int id = w.spawn(fighter, side, nm);
        const V3 off = fwd * (100.0f - 80.0f * float(i)) + right * (i % 2 ? 300.0f : -300.0f) + V3{0, 550.0f + 40.0f * float(i), 0};
        w.ac(id).placeFlying(center + off, heading, 165 * kKnot, 0.75f);
        w.ac(id).homeShip = home;
        auto p = pilotFor(id, Role::Escort, escortSkill);
        p->cruiseAlt = center.y + 550; p->cruiseIas = 165 * kKnot; p->maxG = 6.5f;
        p->home = w.ships[size_t(home)].pos; p->patrolCenter = center; p->joinSide = (i % 2) ? 1.0f : -1.0f;
        if (lead >= 0) { p->leader = lead; p->slot = w.ac(lead).rot.unrotate(off); }
        w.ai[size_t(id)] = std::move(p);
        out.push_back(id);
    }
}

static int spawnCap(World& w, Nation side, const char* name, V3 pos, float heading, float alt, float skill) {
    const Type t = side == Nation::USN ? Type::F4U : Type::A6M;
    const int id = w.spawn(t, side, name);
    pos.y = alt;
    w.ac(id).placeFlying(pos, heading, 180 * kKnot, 0.75f);
    const int home = w.carrierOf(side);
    w.ac(id).homeShip = home;
    auto p = pilotFor(id, Role::Patrol, skill);
    p->cruiseAlt = alt; p->cruiseIas = 175 * kKnot; p->patrolCenter = w.ships[size_t(home)].pos; p->maxG = 6.5f;
    p->home = w.ships[size_t(home)].pos; p->patrolRadius = 4000;
    w.ai[size_t(id)] = std::move(p);
    return id;
}

// Fighters scrambling off an island strip: lined up on the runway behind each other, rolling a few seconds apart.
static void scramble(World& w, int island, Nation side, int n, float delay, std::vector<int>& out) {
    const Island& isl = w.islands[size_t(island)];
    if (isl.runways.empty()) return;
    const Runway& rw = isl.runways[0];
    const V3 f = norm(V3{rw.b.x - rw.a.x, 0, rw.b.z - rw.a.z}), r{-f.z, 0, f.x};
    const Type t = side == Nation::USN ? Type::F4U : Type::A6M;
    for (int i = 0; i < n; ++i) {
        char nm[24]; std::snprintf(nm, sizeof nm, "%s %d", side == Nation::USN ? "Blue" : "Chutai", i + 1);
        const int id = w.spawn(t, side, nm);
        V3 pos = rw.a + f * (40.0f + 45.0f * float(i)) + r * ((i % 2) ? 9.0f : -9.0f);
        pos.y = std::max(0.0f, w.groundHeight(pos.x, pos.z));
        Aircraft& a = w.ac(id);
        a.placeOnDeck(pos, rw.heading, {});
        a.ctl.flaps = 0.5f; a.flapPos = 0.5f;
        auto p = pilotFor(id, Role::Patrol, 0.55f);
        p->launchAt = delay + 14.0f * float(n - 1 - i);   // the one in front goes first
        p->recover = false; p->cruiseAlt = 2400; p->cruiseIas = 175 * kKnot; p->maxG = 6.5f;
        p->patrolCenter = isl.center; p->patrolRadius = 5000; p->home = isl.center;
        w.ai[size_t(id)] = std::move(p);
        out.push_back(id);
    }
}

// The player's flight: wingmen in vics of three behind the player, an escort above. Every one goes for the same
// area (or ship) but picks its own target there.
static void strikeFlight(World& w, Mission& m, Nation side, Type type, V3 center, float heading, int wingmen, int escorts, Role role,
                         bool groundAttack, V3 groundPoint, int targetShip, bool bombLoad) {
    const V3 fwd{std::cos(heading), 0, std::sin(heading)}, right{-std::sin(heading), 0, std::cos(heading)};
    const int home = w.carrierOf(side);
    const bool fighter = type == Type::F4U || type == Type::A6M;
    const char* wname = fighter ? (side == Nation::USN ? "Corsair" : "Zeke") : type == Type::SBD ? "Dauntless" : "Kate";
    const float ias = fighter ? 190 * kKnot : (type == Type::B5N ? 140 : 150) * kKnot;
    for (int i = 0; i < wingmen; ++i) {
        char nm[32]; std::snprintf(nm, sizeof nm, "%s %d", wname, i + 2);
        const int id = w.spawn(type, side, nm);
        const int k = i + 1, v = k % 3, row = k / 3;
        const float spread = bombLoad ? 25.0f : 40.0f;   // level bombers fly a tight vee and drop together
        const V3 off = fwd * (-50.0f * float(v != 0) - 150.0f * float(row)) + right * (v == 1 ? -spread : v == 2 ? spread : 0.0f) + V3{0, -12.0f * float(row), 0};
        Aircraft& a = w.ac(id);
        if (bombLoad) { a.torpedoLoad = false; a.storeKg = 800; }
        a.placeFlying(center + off, heading, ias, 0.8f);
        a.homeShip = home;
        auto p = pilotFor(id, role, 0.6f);
        p->cruiseAlt = center.y; p->cruiseIas = ias; p->targetShip = targetShip; p->home = home >= 0 ? w.ships[size_t(home)].pos : center;
        p->groundAttack = groundAttack; p->groundPoint = groundPoint; p->joinSide = (i % 2) ? 1.0f : -1.0f;
        p->leader = w.player; p->slot = w.ac(w.player).rot.unrotate(off); p->state = AIState::Approach;
        p->aimJitter = V3{w.rng.normal(), 0, w.rng.normal()} * 0.4f * 0.05f;
        w.ai[size_t(id)] = std::move(p);
        m.friends.push_back(id);
    }
    const Type ft = side == Nation::USN ? Type::F4U : Type::A6M;
    for (int i = 0; i < escorts; ++i) {
        char nm[32]; std::snprintf(nm, sizeof nm, "%s %d", side == Nation::USN ? "Corsair" : "Zeke", i + 1);
        const int id = w.spawn(ft, side, nm);
        const V3 off = fwd * (100.0f - 80.0f * float(i)) + right * (i % 2 ? 300.0f : -300.0f) + V3{0, 550.0f + 40.0f * float(i), 0};
        w.ac(id).placeFlying(center + off, heading, 165 * kKnot, 0.75f);
        w.ac(id).homeShip = home;
        auto p = pilotFor(id, Role::Escort, 0.6f);
        p->cruiseAlt = center.y + 550; p->cruiseIas = 165 * kKnot; p->maxG = 6.5f;
        p->home = home >= 0 ? w.ships[size_t(home)].pos : center; p->patrolCenter = groundPoint; p->joinSide = (i % 2) ? 1.0f : -1.0f;
        p->leader = w.player; p->slot = w.ac(w.player).rot.unrotate(off);
        w.ai[size_t(id)] = std::move(p);
        m.friends.push_back(id);
    }
}

// A spot in open water near `p` (moved on along `dir` until no land is within `clear` metres).
static V3 openWater(const World& w, V3 p, V3 dir, float clear) {
    auto landNear = [&](V3 q) {
        for (int k = 0; k < 16; ++k) {
            const float a = float(k) * kPi / 8;
            for (float r : {0.0f, clear * 0.5f, clear}) {
                if (w.groundHeight(q.x + std::cos(a) * r, q.z + std::sin(a) * r) > -12.0f) return true;
                if (r == 0) break;
            }
        }
        return false;
    };
    for (int i = 0; i < 40 && landNear(p); ++i) p += dir * 2500.0f;
    return p;
}

void setupMission(World& w, Mission& m, MissionType t, Type playerType, uint64_t seed, MapId mapWanted) {
    w = World{};
    w.rng = Rng(seed);
    m = Mission{};
    const MapId map = mapForMission(t, playerType, mapWanted);
    const MapDef& md = mapDef(map);
    m.type = t; m.aircraft = playerType; m.map = map;
    m.title = missionTitle(t, playerType, map);
    m.briefing = missionBriefing(t, playerType, map);
    const Nation side = aircraftDef(playerType).nation, enemy = enemyOf(side);
    // both task groups steam into the wind at 22 knots
    const V3 into{std::cos(md.windFrom), 0, std::sin(md.windFrom)};
    w.wind = into * (-md.windKts * kKnot);
    const bool ground = t == MissionType::AirfieldStrike || t == MissionType::CloseSupport || t == MissionType::AntiShipping;
    // the islands first (the ships keep off them)
    std::vector<int> home;
    buildMap(w, map, home, true, seed);
    const bool cas = t == MissionType::CloseSupport;
    Nation lander = side;
    if (cas && md.invasion >= 0) {
        const int inv = home[size_t(md.invasion)];
        lander = enemyOf(md.islands[size_t(md.invasion)].spec.owner);
        w.landingForce(inv, lander, seed + 13, 64, 4, 4);
    }
    // composition: now and then a battleship in the screen; a torpedo strike meets a destroyer screen only
    Rng comp(seed * 7 + 3);
    const bool usBB = comp.chance(0.2f), ijnBB = comp.chance(0.2f);
    const bool lightUS = t == MissionType::Sortie && playerType == Type::B5N;
    V3 st[2] = {md.station[0], md.station[1]};
    V3 apart = st[int(enemy)] - st[int(side)]; apart.y = 0;
    if (len(apart) < 1) apart = V3{std::cos(300 * kDeg), 0, std::sin(300 * kDeg)};
    const V3 toEnemy = norm(apart);
    if (t == MissionType::Sortie) st[int(enemy)] = st[int(side)] + toEnemy * 52000.0f;   // within strike range
    st[int(side)] = openWater(w, st[int(side)], toEnemy * -1.0f, 4000);
    st[int(enemy)] = openWater(w, st[int(enemy)], toEnemy, 4000);
    const int usCv = w.addCarrierGroup(Nation::USN, st[int(Nation::USN)], md.windFrom, 22, usBB && !lightUS, !lightUS);
    const int ijnCv = w.addCarrierGroup(Nation::IJN, st[int(Nation::IJN)], md.windFrom, 22, ijnBB);
    // ships at anchor
    for (int sd = 0; sd < 2; ++sd)
        for (const AnchoredShip& a : md.anchored[sd]) {
            const int id = w.addShip(a.cls, a.name, a.pos, a.heading, 0);
            Ship& sh = w.ships[size_t(id)];
            sh.order = ShipOrder::Steady; sh.speed = 0; sh.targetSpeed = 0;
        }
    (void)ground;
    const int homeCv = side == Nation::USN ? usCv : ijnCv, enemyCv = side == Nation::USN ? ijnCv : usCv;
    m.homeShip = homeCv; m.targetShip = enemyCv;
    w.carrier = homeCv;
    Ship& cv = w.ships[size_t(homeCv)];
    Ship& foe = w.ships[size_t(enemyCv)];
    w.player = w.spawn(playerType, side, "You");
    Aircraft& pl = w.ac(w.player);
    pl.homeShip = homeCv;
    const char* cvShort = side == Nation::USN ? "Coral Strait" : "Amagumo";
    // the player always gets an AI brain too, so the autopilot can fly the aircraft
    auto brain = [&](Role role) {
        auto p = pilotFor(w.player, role, 0.8f);
        p->patrolCenter = cv.pos; p->cruiseAlt = 1500; p->cruiseIas = 170 * kKnot; p->maxG = 6.0f; p->home = cv.pos;
        p->targetShip = enemyCv; p->launchAt = 2.0f;
        w.ai[size_t(w.player)] = std::move(p);
        return w.ai[size_t(w.player)].get();
    };
    auto onDeck = [&](float x) {
        pl.placeOnDeck(cv.toWorld({x, cv.deckY, 0}), cv.heading, cv.velocity());
        pl.ctl.flaps = 0.5f; pl.flapPos = 0.5f;
    };
    switch (t) {
    case MissionType::DeckLaunch: {
        onDeck(cv.deckAft + 22);
        AIPilot* b = brain(Role::Patrol); b->recover = false;
        m.objectiveText = "Airborne, gear and flaps up, 3,000 ft";
        w.say(std::string(cvShort) + ": Launch aircraft. Wind is 30 knots down the deck.", Msg::Radio);
        break;
    }
    case MissionType::Qualification: case MissionType::FreeFlight: {
        onDeck(cv.deckAft + 22);
        AIPilot* b = brain(Role::Ferry);
        if (t == MissionType::FreeFlight) { b->role = Role::Patrol; b->recover = false; b->cruiseAlt = 1500; }
        m.objectiveText = t == MissionType::Qualification ? "One launch, one arrested landing" : "";
        w.say(std::string(cvShort) + ": Launch aircraft. Wind is 30 knots down the deck.", Msg::Radio);
        break;
    }
    case MissionType::Recovery: case MissionType::DamagedRecovery: {
        cv.barrierUp = true;
        const bool dmg = t == MissionType::DamagedRecovery;
        const float v = pl.approachSpeed() * (dmg ? 1.45f : 1.35f);
        pl.placeFlying(cv.toWorld({cv.deckAft - 1500, 0, 0}) + V3{0, cv.deckY + 4 + 1500 * std::tan(3 * kDeg) + 2, 0}, cv.heading, v, 0.45f);
        pl.ctl.gearDown = !dmg; pl.gearPos = dmg ? 0.0f : 1.0f; pl.ctl.hookDown = true; pl.hookPos = 1;
        pl.ctl.flaps = dmg ? 0.0f : 0.5f; pl.flapPos = pl.ctl.flaps;
        pl.autoTrim();
        for (Tank& tk : pl.tanks) tk.fuel *= 0.35f;
        pl.bombAboard = false;
        if (dmg) {
            pl.eng.oilLeakCm2 = 0.45f; pl.eng.coolerDamage = 0.4f; pl.hydraulics = false;
            pl.parts[P_WING_OUT_R].holes = 0.12f; pl.parts[P_WING_OUT_R].spar = 0.55f; pl.parts[P_AIL_R].health = 0.6f;
            pl.marks.push_back({{-0.5f, pl.def->shape.wingYAt(4.2f), 4.2f}, 0.4f, P_WING_OUT_R, true});
            pl.marks.push_back({{0.1f, pl.def->shape.wingYAt(3.6f), 3.6f}, 0.25f, P_WING_OUT_R, false});
            pl.windscreenOil = true; pl.eng.oil = pl.def->engine.oilL * 0.55f;
        }
        AIPilot* b = brain(Role::Ferry); b->state = AIState::Join;
        m.airborne = true;
        w.say(dmg ? std::string(cvShort) + ": We have you. Ready deck, bring it aboard. Gear and hook down."
                  : std::string(cvShort) + ": Ready deck. Wind 30 knots down the deck. Gear, hook, flaps.", Msg::Radio);
        break;
    }
    case MissionType::Sortie: {
        if (playerType == Type::F4U || playerType == Type::A6M) {
            // defend the carrier: scramble from the deck, the CAP is already up, the strike is inbound
            onDeck(cv.deckAft + 22);
            AIPilot* b = brain(Role::Fighter); b->cruiseAlt = 3500;
            for (int i = 0; i < 3; ++i) {
                char nm[24]; std::snprintf(nm, sizeof nm, "%s %d", side == Nation::USN ? "Red" : "Shotai", i + 2);
                const float ang = float(i) * 2.1f;
                m.friends.push_back(spawnCap(w, side, nm, cv.pos + V3{std::cos(ang) * 3500, 0, std::sin(ang) * 3500}, ang + kPi / 2, side == Nation::USN ? 1800.0f : 3600.0f, 0.6f));
            }
            const V3 from = norm(foe.pos - cv.pos);
            const float hdg = std::atan2(-from.z, -from.x);
            float brg = std::atan2(from.z, from.x) / kDeg; if (brg < 0) brg += 360;
            char msg[200];
            if (side == Nation::USN) {
                spawnStrike(w, m, Nation::IJN, Type::B5N, 6, 4, cv.pos + from * 30000.0f + V3{0, 2800, 0}, hdg, homeCv, 0.55f, 0.6f, -1, m.raid);
                std::snprintf(msg, sizeof msg, "Fighter Direction: Raid bearing %03.0f, 16 miles, angels 9: Japanese torpedo planes and Zekes. Scramble the ready fighter!", brg);
            } else {
                spawnStrike(w, m, Nation::USN, Type::SBD, 6, 4, cv.pos + from * 26000.0f + V3{0, 4300, 0}, hdg, homeCv, 0.6f, 0.6f, -1, m.raid);
                std::snprintf(msg, sizeof msg, "Amagumo: American carrier bombers, bearing %03.0f, 14 miles, high. All fighters launch!", brg);
            }
            w.say(msg, Msg::Radio);
            m.objectiveText = "Protect the carrier, then land aboard";
        } else {
            // strike: the player leads the bombers in, the escort above, the enemy CAP waiting
            const V3 toFoe = norm(foe.pos - cv.pos);
            const float hdg = std::atan2(toFoe.z, toFoe.x);
            const bool torp = playerType == Type::B5N;
            const V3 start = foe.pos - toFoe * (torp ? 22000.0f : 19000.0f) + V3{0, torp ? 2800.0f : 4300.0f, 0};
            pl.placeFlying(start, hdg, (torp ? 140 : 150) * kKnot, 0.8f);
            AIPilot* b = brain(torp ? Role::TorpedoBomber : Role::DiveBomber); b->cruiseAlt = start.y; b->state = AIState::Approach;
            spawnStrike(w, m, side, playerType, 5, 4, start, hdg, enemyCv, 0.6f, 0.6f, w.player, m.friends);
            for (int i = 0; i < 4; ++i) {
                char nm[24]; std::snprintf(nm, sizeof nm, "%s %d", enemy == Nation::USN ? "Red" : "Shotai", i + 1);
                const float ang = float(i) * 1.6f;
                m.raid.push_back(spawnCap(w, enemy, nm, foe.pos + V3{std::cos(ang) * 4000, 0, std::sin(ang) * 4000}, ang + kPi / 2, torp ? 2000.0f + 500 * float(i) : 3200.0f + 300 * float(i), 0.6f));
            }
            m.objectiveText = torp ? "Torpedo the American carrier, then land aboard Amagumo" : "Hit the Japanese carrier, then land aboard Coral Strait";
            w.say(torp ? "Amagumo strike leader: American carrier ahead, 12 miles. Attack in sequence. Let down now." : "Strike leader: Japanese carrier 10 miles ahead. Bombers, stand by to push over.", Msg::Radio);
        }
        break;
    }
    case MissionType::AirfieldStrike: case MissionType::CloseSupport: case MissionType::AntiShipping: {
        const bool shipping = t == MissionType::AntiShipping;
        const int ea = enemyAirfieldIsland(md, side), oa = ownAirfieldIsland(md, side);
        const int enemyField = ea >= 0 ? home[size_t(ea)] : -1;
        m.homeIsland = oa >= 0 ? home[size_t(oa)] : -1;
        V3 point = foe.pos;
        int tgtShip = -1;
        if (t == MissionType::AirfieldStrike && enemyField >= 0) {
            m.targetIsland = enemyField;
            const Island& isl = w.islands[size_t(enemyField)];
            point = isl.runways.empty() ? isl.camp : (isl.runways[0].a + isl.runways[0].b) * 0.5f;
        }
        if (cas && md.invasion >= 0) {
            const int tIsl = home[size_t(md.invasion)];
            m.targetIsland = tIsl;
            const Island& isl = w.islands[size_t(tIsl)];
            const V3 inland{std::cos(isl.beachHeading), 0, std::sin(isl.beachHeading)};
            point = side == lander ? isl.beach + inland * 260.0f : isl.beach + inland * 60.0f;
            // two of the landing side's destroyers off the beach, on call
            for (int i = 0; i < 2; ++i) {
                const V3 perp{-inland.z, 0, inland.x};
                const V3 at = openWater(w, isl.beach - inland * (5200.0f + 900.0f * float(i)) + perp * (i ? 1500.0f : -1500.0f), inland * -1.0f, 1200);
                const bool us = lander == Nation::USN;
                const int d = w.addShip(us ? ShipClass::Fletcher : ShipClass::Kagero, us ? (i ? "USS Parrish (DD)" : "USS Kearsley (DD)") : (i ? "IJN Hagikaze" : "IJN Arashi"),
                                        at, isl.beachHeading + kPi / 2, 12);
                Ship& s = w.ships[size_t(d)]; s.order = ShipOrder::Patrol; s.patrolCenter = at; s.patrolRadius = 1200;
            }
        }
        if (shipping) {
            if (!md.anchored[int(enemy)].empty()) {
                // the ships at anchor: the biggest is the target
                int best = -1;
                for (const Ship& s : w.ships)
                    if (s.side == enemy && !s.carrier && s.speed == 0 && (best < 0 || int(s.hull) > int(w.ships[size_t(best)].hull))) best = s.id;
                tgtShip = best;
                point = w.ships[size_t(best)].pos;
                w.addPtBoats(enemy, 3, point + toEnemy * 2500.0f, 1200);
            } else {
                // a force at sea, steaming toward our carrier; its torpedo boats ahead of it, ours going in
                const V3 gpos = openWater(w, md.surface[int(enemy)], toEnemy, 6000);
                const V3 toUs = norm(V3{cv.pos.x - gpos.x, 0, cv.pos.z - gpos.z});
                const int guide = w.addSurfaceGroup(enemy, gpos, std::atan2(toUs.z, toUs.x), 16, comp.chance(0.6f), comp.chance(0.12f));
                int best = guide;
                for (const Ship& s : w.ships) if (s.id >= guide && s.side == enemy && int(s.hull) > int(w.ships[size_t(best)].hull)) best = s.id;
                tgtShip = best;
                w.addPtBoats(enemy, 3, openWater(w, gpos + toUs * 5000.0f, toUs, 1500), 1200);
                w.addPtBoats(side, 3, openWater(w, gpos + toUs * 9000.0f, toUs, 2000), 2000);
                point = gpos;
            }
            m.targetShip = tgtShip;
        }
        const bool fighter = playerType == Type::F4U || playerType == Type::A6M;
        const bool level = playerType == Type::B5N && !shipping;
        float alt = playerType == Type::SBD ? 4300.0f : playerType == Type::B5N ? (level ? 3000.0f : 2800.0f) : 3000.0f;
        const V3 toT = norm(V3{point.x - cv.pos.x, 0, point.z - cv.pos.z});
        const float hdg = std::atan2(toT.z, toT.x);
        // the run in starts 15 km out, high enough to clear whatever mountains lie under it
        float terrain = 0;
        for (float d = 0; d <= 25000; d += 250) { const V3 q = point - toT * d; terrain = std::max(terrain, w.surfaceY(q.x, q.z)); }
        alt = std::max(alt, terrain + 600.0f);
        const V3 start = V3{point.x, alt, point.z} - toT * 15000.0f;
        const Role role = fighter ? Role::Strafer : playerType == Type::SBD ? Role::DiveBomber : level ? Role::LevelBomber : Role::TorpedoBomber;
        if (level) { pl.torpedoLoad = false; pl.storeKg = 800; }
        pl.placeFlying(start, hdg, (fighter ? 190 : playerType == Type::B5N ? 140 : 150) * kKnot, 0.8f);
        AIPilot* b = brain(role);
        b->cruiseAlt = alt; b->state = AIState::Approach; b->targetShip = tgtShip;
        b->groundAttack = !shipping; b->groundPoint = point; b->cruiseIas = (fighter ? 190 : 150) * kKnot;
        strikeFlight(w, m, side, playerType, start, hdg, fighter ? 3 : 5, fighter ? 2 : 4, role, !shipping, point, tgtShip, level);
        // the defence: a standing patrol over the target and fighters scrambling off the enemy's strip (or a bigger
        // patrol where there is none)
        const int cap = enemyField >= 0 ? 2 : 4;
        for (int i = 0; i < cap; ++i) {
            char nm[24]; std::snprintf(nm, sizeof nm, "%s %d", enemy == Nation::USN ? "Red" : "Shotai", i + 1);
            const float ang = float(i) * 1.7f;
            const float capAlt = std::max(2200.0f + 500.0f * float(i % 2), terrain + 700.0f);
            const int id = spawnCap(w, enemy, nm, point + V3{std::cos(ang) * 3000, 0, std::sin(ang) * 3000}, ang + kPi / 2, capAlt, 0.55f);
            if (AIPilot* p = w.ai[size_t(id)].get()) { p->patrolCenter = point; p->patrolRadius = 3500; p->recover = false; }
            m.raid.push_back(id);
        }
        if (enemyField >= 0) scramble(w, enemyField, enemy, 4, 150.0f, m.raid);
        m.needKills = t == MissionType::AirfieldStrike ? 6 : cas ? 5 : 3;
        const bool weLand = side == lander;
        m.objectiveText = shipping ? (fighter ? "Strafe the destroyers and torpedo boats, then land" : "Hit the biggest ship you can reach, then land")
                        : cas ? (weLand ? "Break the line in front of our troops, then land" : "Hit the beachhead, then land")
                              : "Destroy aircraft, fuel and guns on the airfield, then land";
        char buf[200];
        float br, rg; bearingRange(pl.pos, point, br, rg);
        std::snprintf(buf, sizeof buf, "%s: target bearing %03.0f, %.0f miles. %s", side == Nation::USN ? "Strike leader" : "Chutai leader", br, rg,
                      shipping ? (tgtShip >= 0 && w.ships[size_t(tgtShip)].speed == 0 ? "They are at anchor." : "Look for the cruiser.")
                               : cas ? "Watch the smoke for the front line." : "Flak will be heavy over the strip.");
        w.say(buf, Msg::Radio);
        break;
    }
    default: break;
    }
}

static void updateCustom(World& w, Mission& m, float dt);

void updateMission(World& w, Mission& m, float dt) {
    if (m.custom) { updateCustom(w, m, dt); return; }
    m.time += dt;
    if (m.over) return;
    Aircraft& pl = w.ac(w.player);
    Ship& cv = w.ships[size_t(m.homeShip)];
    const Nation side = pl.side;
    // fighter direction: vectors to the raid while it is alive
    bool anyRaid = false; V3 raidC{}; int n = 0;
    for (int id : m.raid) {
        const Aircraft& a = w.ac(id);
        if (!a.alive() || w.doomed(a) || a.status != Status::Flying) continue;
        anyRaid = true; raidC += a.pos; ++n;
    }
    if (n) raidC = raidC / float(n);
    const bool defending = m.type == MissionType::Sortie && (m.aircraft == Type::F4U || m.aircraft == Type::A6M);
    if (anyRaid && defending) {
        m.nextVector -= dt;
        if (m.nextVector <= 0) {
            m.nextVector = 45;
            float b, r; bearingRange(pl.pos, raidC, b, r);
            char buf[160];
            std::snprintf(buf, sizeof buf, "%s: bandits bearing %03.0f from you, %.0f miles, angels %.0f", side == Nation::USN ? "Fighter Direction" : "Amagumo",
                          b, std::max(r, 1.0f), raidC.y / kFoot / 1000.0f);
            if (r > 2.5f) w.say(buf, Msg::Radio);
        }
    }
    // raid broken up: no enemy bomber still carrying its store
    bool storesLeft = false;
    for (int id : m.raid) { const Aircraft& a = w.ac(id); if (a.alive() && !w.doomed(a) && a.bombAboard && a.status == Status::Flying) storesLeft = true; }
    if (defending && !m.raidDone && !storesLeft && m.time > 30) {
        m.raidDone = true; cv.barrierUp = true;
        w.say(side == Nation::USN ? "Fighter Direction: Raid is retiring. All Red planes, return to base and land." : "Amagumo: The American planes are retiring. All aircraft, return and land.", Msg::Radio);
    }
    // strike: our stores delivered
    if (m.type == MissionType::Sortie && !defending && !m.raidDone && !pl.bombAboard) {
        m.raidDone = true;
        w.say(m.aircraft == Type::B5N ? "Strike leader: all aircraft, rendezvous and return to Amagumo." : "Strike leader: rendezvous east of the target, return to base.", Msg::Radio);
    }
    // milestones
    if (!m.airborne && pl.status == Status::Flying && pl.altitude > 20) { m.airborne = true; w.say("Airborne.", Msg::Info); }
    if (m.type == MissionType::DeckLaunch && !m.objective && pl.status == Status::Flying && pl.altitude > 3000 * kFoot && pl.gearPos < 0.05f && pl.flapPos < 0.05f) {
        m.objective = true; m.success = true; m.endTimer = 8;
        w.say("Launch complete. Nicely done.", Msg::Good);
    }
    if (pl.trappedWire >= 0 && pl.status == Status::Trapped && len(pl.vel - cv.velocity()) < 2.0f && !m.landed && pl.homeShip == cv.id) {
        m.landed = true;
        w.say(side == Nation::USN ? "Coral Strait: Welcome aboard." : "Amagumo: Landing confirmed. Well done.", Msg::Good);
        if (m.type != MissionType::FreeFlight) m.endTimer = 6;
    }
    const bool groundMission = m.type == MissionType::AirfieldStrike || m.type == MissionType::CloseSupport || m.type == MissionType::AntiShipping;
    if (groundMission) {
        if (!m.objective) {
            const int enemy = 1 - int(side);
            int score = w.stats.airGround[int(side)];
            if (m.type == MissionType::CloseSupport) score += w.stats.airTroops[int(side)] / 3;
            (void)enemy;
            bool done = score >= m.needKills;
            if (m.type == MissionType::AntiShipping) {
                const Ship& ts = w.ships[size_t(m.targetShip)];
                int hits = 0;
                for (const Ship& s : w.ships) if (s.side != side && !s.carrier) hits += s.bombHits + s.torpedoHits + (s.sinking ? 2 : 0);
                done = ts.bombHits + ts.torpedoHits > 0 || ts.sinking || hits >= 3;
            }
            if (done) {
                m.objective = true;
                w.say(side == Nation::USN ? "Strike leader: Good work, target's hit. Rendezvous and head for home." : "Chutai leader: Target hit. Re-form and return.", Msg::Good);
            }
        }
        // home to the carrier, or down on one of our own strips
        int isl = -1;
        if (!m.landed && pl.status == Status::OnDeck && pl.carrierId < 0 && m.airborne && w.isRunway(pl.pos.x, pl.pos.z, &isl) &&
            w.islands[size_t(isl)].owner == side && len(pl.vel) < 3.0f) {
            m.landed = true; m.endTimer = 6;
            w.say(std::string(w.islands[size_t(isl)].name) + " tower: Down and safe. Taxi clear.", Msg::Good);
        }
    }
    if (m.type == MissionType::FreeFlight && m.landed && pl.status == Status::Trapped && m.endTimer < 0) m.landed = false;   // land as often as you like
    // outcome
    if (!pl.alive() || pl.pilot.bailedOut || pl.pilot.dead) { if (m.endTimer < 0) m.endTimer = 6; }
    if (m.endTimer >= 0) {
        m.endTimer -= dt;
        if (m.endTimer <= 0) {
            m.over = true;
            const bool shipOk = !cv.sinking && cv.integrity > 0.5f;
            switch (m.type) {
            case MissionType::DeckLaunch: m.success = m.objective; break;
            case MissionType::Sortie: m.success = m.landed && (defending ? shipOk : w.ships[size_t(m.targetShip)].bombHits + w.ships[size_t(m.targetShip)].torpedoHits > 0); break;
            case MissionType::AirfieldStrike: case MissionType::CloseSupport: case MissionType::AntiShipping: m.success = m.landed && m.objective; break;
            default: m.success = m.landed; break;
            }
            if (pl.pilot.dead) m.result = "Killed in action.";
            else if (pl.status == Status::Ditched) m.result = "Ditched. Picked up by a destroyer.";
            else if (pl.pilot.bailedOut) m.result = "Bailed out.";
            else if (pl.status == Status::Crashed) m.result = "Crashed.";
            else if (m.landed && pl.carrierId < 0 && pl.trappedWire < 0) m.result = "Landed ashore.";
            else if (m.landed) m.result = shipOk ? "Recovered aboard." : "Recovered aboard a burning ship.";
            else if (m.objective) m.result = "Launch complete.";
            else m.result = "Mission over.";
        }
    }
}

static std::string debriefCustom(const World& w, const Mission& m);

std::string debrief(const World& w, const Mission& m) {
    if (m.custom) return debriefCustom(w, m);
    const Aircraft& pl = w.ac(w.player);
    const Ship& home = w.ships[size_t(m.homeShip)];
    const Ship& foe = w.ships[size_t(m.targetShip)];
    auto shipState = [](const Ship& s) {
        return s.sinking ? "sinking" : s.integrity > 0.85f ? "fully operational" : s.integrity > 0.5f ? "damaged" : "badly damaged";
    };
    const int us = int(pl.side), them = 1 - us;
    char buf[1800];
    std::snprintf(buf, sizeof buf,
                  "%s\n\nAircraft: %s\nYour kills: %d\n%s aircraft destroyed: %d   %s aircraft lost: %d\n"
                  "Bombs dropped: %d (hits on ships %d)   Torpedoes dropped: %d (hits %d)\n"
                  "%s: %d bomb hits, %d torpedo hits, %s\n%s: %d bomb hits, %d torpedo hits, %s\n"
                  "Ground targets destroyed: %d by us (%d from the air, %d yours), %d of ours lost\nTroops lost: %d American, %d Japanese (%d to our aircraft)\n"
                  "Landing: %s\nYour aircraft: %s\nFlight time %d:%02d",
                  m.result.c_str(), pl.def->name, pl.kills, them == int(Nation::USN) ? "American" : "Japanese", w.stats.losses[them],
                  us == int(Nation::USN) ? "American" : "Japanese", w.stats.losses[us],
                  w.stats.bombsDropped, w.stats.bombsHit, w.stats.torpedoesDropped, w.stats.torpedoHits,
                  home.name.c_str(), home.bombHits, home.torpedoHits, shipState(home), foe.name.c_str(), foe.bombHits, foe.torpedoHits, shipState(foe),
                  w.stats.groundKills[us], w.stats.airGround[us], w.stats.playerGround, w.stats.groundKills[them], w.stats.troopLosses[int(Nation::USN)], w.stats.troopLosses[int(Nation::IJN)], w.stats.airTroops[us],
                  w.lso.lastGrade.empty() ? (m.landed ? "trapped" : "none") : w.lso.lastGrade.c_str(), pl.statusLine().c_str(), int(m.time) / 60, int(m.time) % 60);
    return buf;
}

// ---------------- scenarios from the editor ----------------
void scenarioTerrain(World& w, const Scenario& sc) {
    std::vector<int> home;
    buildMap(w, sc.map, home, false, 1);
    for (size_t i = 0; i < sc.items.size(); ++i) {
        const ScItem& it = sc.items[i];
        if (it.kind != ScKind::Island) continue;
        char nm[32]; std::snprintf(nm, sizeof nm, "Island %zu", i + 1);
        w.addIsland(it.name.empty() ? nm : it.name, it.side, it.pos, it.size, 4242 + uint64_t(i) * 31, it.airfield, it.style);
    }
}

namespace {
// the ship nearest a point (enemy of `side`), carriers first if one is within 6 km of it
int shipNear(const World& w, Nation side, V3 p) {
    int best = -1, bestCv = -1; float bd = 1e30f, bc = 6000;
    for (const Ship& s : w.ships) {
        if (s.side == side || s.sinking) continue;
        const float d = len(V3{s.pos.x - p.x, 0, s.pos.z - p.z});
        if (d < bd) { bd = d; best = s.id; }
        if (s.carrier && d < bc) { bc = d; bestCv = s.id; }
    }
    return bestCv >= 0 ? bestCv : best;
}
// the middle of the nearest enemy camp or airfield (ground attacks without a target)
V3 groundNear(const World& w, Nation side, V3 p) {
    V3 best = p; float bd = 1e30f;
    for (const GroundUnit& u : w.units) {
        if (u.side == side || u.dead) continue;
        const float d = len(V3{u.pos.x - p.x, 0, u.pos.z - p.z});
        if (d < bd) { bd = d; best = u.pos; }
    }
    return best;
}
const char* typeWord(Type t, Nation side) {
    switch (t) { case Type::F4U: return "Corsair"; case Type::SBD: return "Dauntless"; case Type::A6M: return side == Nation::IJN ? "Zeke" : "Zero"; default: return "Kate"; }
}
}  // namespace

void setupScenario(World& w, Mission& m, const Scenario& sc, uint64_t seed) {
    w = World{};
    w.rng = Rng(seed);
    m = Mission{};
    m.custom = true; m.type = MissionType::FreeFlight; m.map = sc.map; m.aircraft = sc.player;
    m.title = sc.name; m.briefing = sc.description;
    m.goals = sc.goals; m.goalMet.assign(sc.goals.size(), false);
    m.timeLimit = sc.timeLimit * 60.0f;
    const MapDef& md = mapDef(sc.map);
    const Nation side = sc.side(), enemy = enemyOf(side);
    const V3 into{std::cos(sc.windFrom), 0, std::sin(sc.windFrom)};
    w.wind = into * (-sc.windKts * kKnot);
    // the land: the map's islands and garrisons, the scenario's own islands
    std::vector<int> home;
    buildMap(w, sc.map, home, sc.garrisons, seed);
    for (size_t i = 0; i < sc.items.size(); ++i) {
        const ScItem& it = sc.items[i];
        if (it.kind != ScKind::Island) continue;
        char nm[32]; std::snprintf(nm, sizeof nm, "Island %zu", i + 1);
        const int il = w.addIsland(it.name.empty() ? nm : it.name, it.side, it.pos, it.size, 4242 + uint64_t(i) * 31, it.airfield, it.style);
        if (it.garrison > 0) w.garrison(il, seed + 50 + i, it.garrison, 4, 2, it.airfield ? 8 : 0, true);
    }
    // the ships
    if (sc.anchored)
        for (int sd = 0; sd < 2; ++sd)
            for (const AnchoredShip& a : md.anchored[sd]) {
                const int id = w.addShip(a.cls, a.name, a.pos, a.heading, 0);
                w.ships[size_t(id)].order = ShipOrder::Steady; w.ships[size_t(id)].speed = 0;
            }
    for (const ScItem& it : sc.items) {
        switch (it.kind) {
        case ScKind::Carrier: w.addCarrierGroup(it.side, it.pos, it.heading, it.kts, it.battleship, it.cruisers); break;
        case ScKind::Surface: w.addSurfaceGroup(it.side, it.pos, it.heading, it.kts, it.cruisers, it.battleship); break;
        case ScKind::Ship: {
            const ShipClassDef& cd = shipClassDef(it.cls);
            const std::string nm = it.name.empty() ? std::string(cd.side == Nation::USN ? "USS " : "IJN ") + cd.className + " (" + cd.code + ")" : it.name;
            const int id = w.addShip(it.cls, nm, it.pos, it.heading, it.kts);
            Ship& s = w.ships[size_t(id)];
            if (it.kts <= 0) { s.order = ShipOrder::Steady; s.speed = 0; s.targetSpeed = 0; }
            else { s.order = ShipOrder::Patrol; s.patrolCenter = it.pos; s.patrolRadius = 4000; }
            break;
        }
        case ScKind::PtBoats: w.addPtBoats(it.side, it.count, it.pos, 1500); break;
        default: break;
        }
    }
    // ground units: infantry in squads of eight, the rest in a line across their heading
    for (const ScItem& it : sc.items) {
        if (it.kind != ScKind::Ground) continue;
        const UnitDef& d = unitDef(it.unit);
        const V3 f{std::cos(it.heading), 0, std::sin(it.heading)}, r{-f.z, 0, f.x};
        for (int k = 0; k < it.count; ++k) {
            const V3 at = it.pos + r * ((float(k) - float(it.count - 1) * 0.5f) * (d.infantry ? 30.0f : 25.0f));
            if (w.groundHeight(at.x, at.z) <= 0.3f) continue;
            const int il = w.islandAt(at.x, at.z);
            if (d.infantry) w.addSquad(it.unit, at, it.heading, il, 8, {}, false);
            else w.addUnit(it.unit, at, it.heading, il);
        }
    }
    // the player
    const int homeCv = w.carrierOf(side), foeCv = w.carrierOf(enemy);
    w.player = w.spawn(sc.player, side, "You");
    Aircraft& pl = w.ac(w.player);
    pl.homeShip = homeCv;
    if (homeCv >= 0) w.carrier = homeCv;
    m.homeShip = homeCv; m.targetShip = foeCv;
    const V3 homePos = homeCv >= 0 ? w.ships[size_t(homeCv)].pos : sc.startPos;
    bool placed = false;
    if (sc.start == StartKind::Deck && homeCv >= 0) {
        Ship& cv = w.ships[size_t(homeCv)];
        pl.placeOnDeck(cv.toWorld({cv.deckAft + 22, cv.deckY, 0}), cv.heading, cv.velocity());
        pl.ctl.flaps = 0.5f; pl.flapPos = 0.5f;
        placed = true;
    } else if (sc.start == StartKind::Runway) {
        float bd = 1e30f; const Runway* best = nullptr;
        for (const Island& isl : w.islands)
            if (isl.owner == side)
                for (const Runway& rw : isl.runways) { const float d = len(V3{rw.a.x - sc.startPos.x, 0, rw.a.z - sc.startPos.z}); if (d < bd) { bd = d; best = &rw; } }
        if (best) {
            const V3 f = norm(V3{best->b.x - best->a.x, 0, best->b.z - best->a.z});
            V3 pos = best->a + f * 40.0f; pos.y = std::max(0.0f, w.groundHeight(pos.x, pos.z));
            pl.placeOnDeck(pos, best->heading, {});
            pl.ctl.flaps = 0.5f; pl.flapPos = 0.5f;
            placed = true;
        }
    }
    if (!placed) {
        V3 p = sc.startPos;
        p.y = std::max(p.y, w.surfaceY(p.x, p.z) + 300.0f);
        pl.placeFlying(p, sc.startHeading, (sc.player == Type::B5N ? 140 : sc.player == Type::SBD ? 150 : 180) * kKnot, 0.75f);
        m.airborne = true;
    }
    {
        auto p = pilotFor(w.player, sc.player == Type::SBD ? Role::DiveBomber : sc.player == Type::B5N ? Role::TorpedoBomber : Role::Patrol, 0.8f);
        p->patrolCenter = homePos; p->cruiseAlt = std::max(1500.0f, sc.startPos.y); p->cruiseIas = 170 * kKnot; p->maxG = 6.0f; p->home = homePos;
        p->targetShip = foeCv; p->launchAt = 2.0f;
        if (sc.player == Type::F4U || sc.player == Type::A6M) p->role = Role::Fighter;
        else if (placed) p->state = AIState::Approach;
        w.ai[size_t(w.player)] = std::move(p);
    }
    // the flights: strikes first, so that escorts can find their charges
    std::vector<int> leaders;   // first aircraft of each strike or ground-attack flight
    std::vector<Nation> leaderSide;
    std::vector<V3> leaderPos;
    for (int pass = 0; pass < 2; ++pass)
        for (size_t idx = 0; idx < sc.items.size(); ++idx) {
            const ScItem& it = sc.items[idx];
            if (it.kind != ScKind::Flight) continue;
            const bool striker = it.job == FlightJob::Strike || it.job == FlightJob::Ground;
            if ((pass == 0) != striker) continue;
            const bool fighter = it.type == Type::F4U || it.type == Type::A6M;
            const V3 fwd{std::cos(it.heading), 0, std::sin(it.heading)}, right{-fwd.z, 0, fwd.x};
            const int cv = w.carrierOf(it.side);
            const V3 base = cv >= 0 ? w.ships[size_t(cv)].pos : it.pos;
            const float alt = std::max(it.pos.y, w.surfaceY(it.pos.x, it.pos.z) + 300.0f);
            const float ias = fighter ? (it.job == FlightJob::Cap ? 180 : 190) * kKnot : (it.type == Type::B5N ? 140 : 150) * kKnot;
            const V3 tgt = it.hasTarget ? it.target : it.pos + fwd * 20000.0f;
            const int ship = it.job == FlightJob::Strike ? shipNear(w, it.side, tgt) : -1;
            const V3 gp = it.job == FlightJob::Ground ? (it.hasTarget ? it.target : groundNear(w, it.side, it.pos)) : V3{};
            int lead = -1, escortOf = -1;
            if (it.job == FlightJob::Escort) {
                float bd = 1e30f;
                for (size_t k = 0; k < leaders.size(); ++k)
                    if (leaderSide[k] == it.side) { const float d = len(leaderPos[k] - it.pos); if (d < bd) { bd = d; escortOf = leaders[k]; } }
            }
            const bool level = it.type == Type::B5N && it.job == FlightJob::Ground;
            for (int i = 0; i < it.count; ++i) {
                char nm[40];
                if (it.name.empty()) std::snprintf(nm, sizeof nm, "%s %d", typeWord(it.type, it.side), i + 1);
                else std::snprintf(nm, sizeof nm, "%s %d", it.name.c_str(), i + 1);
                const int id = w.spawn(it.type, it.side, nm);
                const int v = i % 3, row = i / 3;
                const V3 off = fwd * (-50.0f * float(v != 0) - 150.0f * float(row)) + right * (v == 1 ? -40.0f : v == 2 ? 40.0f : 0.0f) + V3{0, -12.0f * float(row), 0};
                const V3 at = V3{it.pos.x, alt, it.pos.z} + off;
                Aircraft& a = w.ac(id);
                if (level) { a.torpedoLoad = false; a.storeKg = 800; }
                a.placeFlying(at, it.heading, ias, 0.8f);
                a.homeShip = cv;
                Role role = Role::Patrol;
                switch (it.job) {
                case FlightJob::Cap: role = Role::Patrol; break;
                case FlightJob::Strike: role = fighter ? Role::Strafer : it.type == Type::SBD ? Role::DiveBomber : Role::TorpedoBomber; break;
                case FlightJob::Ground: role = fighter ? Role::Strafer : it.type == Type::SBD ? Role::DiveBomber : Role::LevelBomber; break;
                case FlightJob::Escort: role = escortOf >= 0 ? Role::Escort : Role::Fighter; break;
                default: role = Role::Fighter; break;
                }
                auto p = pilotFor(id, role, it.skill);
                p->cruiseAlt = alt; p->cruiseIas = ias; p->maxG = fighter ? 6.5f : 5.0f;
                p->home = base; p->patrolCenter = it.pos; p->patrolRadius = 4000;
                p->targetShip = ship; p->joinSide = (i % 2) ? 1.0f : -1.0f;
                p->aimJitter = V3{w.rng.normal(), 0, w.rng.normal()} * (1.0f - it.skill) * 0.05f;
                if (it.job == FlightJob::Ground) { p->groundAttack = true; p->groundPoint = gp; }
                if (striker) p->state = AIState::Approach;
                if (it.job == FlightJob::Escort && escortOf >= 0) {
                    const V3 eo = fwd * (100.0f - 80.0f * float(i)) + right * (i % 2 ? 300.0f : -300.0f) + V3{0, 550.0f + 40.0f * float(i), 0};
                    p->leader = escortOf; p->slot = w.ac(escortOf).rot.unrotate(eo);
                    p->cruiseAlt = w.ac(escortOf).pos.y + 550;
                } else if (lead >= 0) {
                    p->leader = lead; p->slot = w.ac(lead).rot.unrotate(off);
                }
                if (lead < 0) lead = id;
                w.ai[size_t(id)] = std::move(p);
                (it.side == side ? m.friends : m.raid).push_back(id);
            }
            if (striker && lead >= 0) { leaders.push_back(lead); leaderSide.push_back(it.side); leaderPos.push_back(it.pos); }
        }
    for (const Ship& s : w.ships) if (s.side == enemy) ++m.enemyShips0;
    m.objectiveText.clear();
    for (const ScGoal& g : m.goals) {
        char b[80];
        if (g.kind == GoalKind::Defend || g.kind == GoalKind::Land) std::snprintf(b, sizeof b, "%s", goalName(g.kind));
        else std::snprintf(b, sizeof b, "%s: %d", goalName(g.kind), g.count);
        if (!m.objectiveText.empty()) m.objectiveText += "; ";
        m.objectiveText += b;
    }
    w.say(sc.name, Msg::Radio);
}

static void updateCustom(World& w, Mission& m, float dt) {
    m.time += dt;
    if (m.over) return;
    Aircraft& pl = w.ac(w.player);
    const Nation side = pl.side, enemy = enemyOf(side);
    if (!m.airborne && pl.status == Status::Flying && pl.altitude > 20) { m.airborne = true; w.say("Airborne.", Msg::Info); }
    // down safely: a wire on one of our carriers, or stopped on one of our strips
    if (m.airborne && !m.landed) {
        if (pl.trappedWire >= 0 && pl.status == Status::Trapped && pl.carrierId >= 0 &&
            w.ships[size_t(pl.carrierId)].side == side && len(pl.vel - w.ships[size_t(pl.carrierId)].velocity()) < 2.0f) {
            m.landed = true; w.say(w.ships[size_t(pl.carrierId)].name + ": Welcome aboard.", Msg::Good);
        }
        int isl = -1;
        if (pl.status == Status::OnDeck && pl.carrierId < 0 && w.isRunway(pl.pos.x, pl.pos.z, &isl) && w.islands[size_t(isl)].owner == side && len(pl.vel) < 3.0f) {
            m.landed = true; w.say(w.islands[size_t(isl)].name + " tower: Down and safe.", Msg::Good);
        }
    }
    // the goals
    int sunk = 0;
    for (const Ship& s : w.ships) if (s.side == enemy && s.sinking) ++sunk;
    bool ownCarrierLost = false, raidLive = false;
    for (const Ship& s : w.ships) if (s.side == side && s.carrier && s.sinking) ownCarrierLost = true;
    for (int id : m.raid) { const Aircraft& a = w.ac(id); if (a.alive() && !w.doomed(a) && a.status == Status::Flying && a.bombAboard) raidLive = true; }
    bool allButLand = true, hasLand = false, failed = false;
    for (size_t i = 0; i < m.goals.size(); ++i) {
        const ScGoal& g = m.goals[i];
        bool met = false;
        switch (g.kind) {
        case GoalKind::SinkShips: met = sunk >= g.count; break;
        case GoalKind::AirKills: met = w.stats.kills[int(side)] >= g.count; break;
        case GoalKind::GroundKills: met = w.stats.groundKills[int(side)] >= g.count; break;
        case GoalKind::Defend: met = !ownCarrierLost && !raidLive && m.time > 30; failed |= ownCarrierLost; break;
        case GoalKind::Survive: met = m.time >= float(g.count) * 60.0f; break;
        case GoalKind::Land: met = m.landed; hasLand = true; break;
        default: break;
        }
        if (g.kind != GoalKind::Land && met && !m.goalMet[i]) {
            char b[120]; std::snprintf(b, sizeof b, "Done: %s", goalName(g.kind));
            w.say(b, Msg::Good);
        }
        if (g.kind != GoalKind::Land) {
            if (g.kind == GoalKind::Defend) { if (!m.goalMet[i] && met) m.goalMet[i] = true; if (ownCarrierLost) m.goalMet[i] = false; }
            else if (met) m.goalMet[i] = true;
            if (!m.goalMet[i]) allButLand = false;
        } else m.goalMet[i] = met;
    }
    if (!m.objective && allButLand && !m.goals.empty()) {
        m.objective = true;
        w.say(hasLand ? "All goals done. Now get her down safely." : "All goals done.", Msg::Good);
    }
    if (m.endTimer < 0) {
        if (m.objective && (!hasLand || m.landed)) m.endTimer = 6;
        if (failed) { m.endTimer = 8; w.say("The carrier is lost.", Msg::Bad); }
        if (m.timeLimit > 0 && m.time > m.timeLimit) { m.endTimer = 1; w.say("Time is up.", Msg::Warn); }
        if (!pl.alive() || pl.pilot.bailedOut || pl.pilot.dead) m.endTimer = 6;
    }
    if (m.endTimer >= 0) {
        m.endTimer -= dt;
        if (m.endTimer <= 0) {
            m.over = true;
            bool all = !m.goals.empty() && !failed;
            for (size_t i = 0; i < m.goals.size(); ++i) all = all && m.goalMet[i];
            m.success = all && pl.alive() && !pl.pilot.dead;
            if (pl.pilot.dead) m.result = "Killed in action.";
            else if (pl.status == Status::Ditched) m.result = "Ditched. Picked up by a destroyer.";
            else if (pl.pilot.bailedOut) m.result = "Bailed out.";
            else if (pl.status == Status::Crashed) m.result = "Crashed.";
            else if (m.success) m.result = "Every goal met.";
            else if (failed) m.result = "The carrier went down.";
            else m.result = "Not every goal met.";
        }
    }
}

static std::string debriefCustom(const World& w, const Mission& m) {
    const Aircraft& pl = w.ac(w.player);
    const int us = int(pl.side), them = 1 - us;
    std::string out = m.result + "\n\n" + m.title + "\n";
    for (size_t i = 0; i < m.goals.size(); ++i) {
        char b[120];
        const ScGoal& g = m.goals[i];
        if (g.kind == GoalKind::Defend || g.kind == GoalKind::Land) std::snprintf(b, sizeof b, "  [%s] %s\n", m.goalMet[i] ? "x" : " ", goalName(g.kind));
        else std::snprintf(b, sizeof b, "  [%s] %s: %d\n", m.goalMet[i] ? "x" : " ", goalName(g.kind), g.count);
        out += b;
    }
    int sunk = 0, lost = 0;
    for (const Ship& s : w.ships) { if (int(s.side) == them && s.sinking) ++sunk; if (int(s.side) == us && s.sinking) ++lost; }
    char buf[600];
    std::snprintf(buf, sizeof buf,
                  "\nAircraft: %s   Your kills: %d\nEnemy aircraft destroyed: %d   Ours lost: %d\nEnemy ships sunk: %d of %d   Ours sunk: %d\n"
                  "Ground targets destroyed: %d (%d yours)\nYour aircraft: %s\nFlight time %d:%02d",
                  pl.def->name, pl.kills, w.stats.losses[them], w.stats.losses[us], sunk, m.enemyShips0, lost,
                  w.stats.groundKills[us], w.stats.playerGround, pl.statusLine().c_str(), int(m.time) / 60, int(m.time) % 60);
    return out + buf;
}

} // namespace pac
