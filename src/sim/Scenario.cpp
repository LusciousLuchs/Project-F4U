// Scenarios: the names, the text format (read and written), the built-in examples, and a new scenario's defaults.
#include "Scenario.hpp"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <sstream>

namespace pac {

const char* scKindName(ScKind k) {
    static const char* n[] = {"Carrier task group", "Surface force", "Ship", "PT boats", "Flight", "Ground units", "Island"};
    return n[int(k) % int(ScKind::COUNT)];
}
const char* scKindKey(ScKind k) {
    static const char* n[] = {"carrier", "surface", "ship", "pt", "flight", "ground", "island"};
    return n[int(k) % int(ScKind::COUNT)];
}
const char* flightJobName(FlightJob j) {
    static const char* n[] = {"Combat air patrol", "Strike ships", "Attack ground targets", "Escort", "Fighter sweep"};
    return n[int(j) % int(FlightJob::COUNT)];
}
const char* flightJobKey(FlightJob j) {
    static const char* n[] = {"cap", "strike", "ground", "escort", "sweep"};
    return n[int(j) % int(FlightJob::COUNT)];
}
const char* startKindName(StartKind s) {
    static const char* n[] = {"On the carrier's deck", "In the air", "On a friendly runway"};
    return n[int(s) % int(StartKind::COUNT)];
}
const char* goalName(GoalKind g) {
    static const char* n[] = {"Sink enemy ships", "Shoot down enemy aircraft", "Destroy ground targets", "Keep the carrier afloat",
                              "Survive (minutes)", "Land safely"};
    return n[int(g) % int(GoalKind::COUNT)];
}
const char* goalKey(GoalKind g) {
    static const char* n[] = {"sink", "air", "ground", "defend", "survive", "land"};
    return n[int(g) % int(GoalKind::COUNT)];
}

Scenario newScenario(MapId map, Type player) {
    const MapDef& md = mapDef(map);
    Scenario sc;
    sc.map = map; sc.player = player;
    sc.name = std::string("New battle: ") + md.name;
    sc.windFrom = md.windFrom; sc.windKts = md.windKts;
    for (int s = 0; s < 2; ++s) {
        ScItem c; c.kind = ScKind::Carrier; c.side = Nation(s); c.pos = md.station[s]; c.heading = md.windFrom; c.kts = 22;
        sc.items.push_back(c);
    }
    const Nation side = aircraftDef(player).nation;
    sc.startPos = md.station[int(side)] + V3{0, 1500, 0};
    sc.startHeading = md.windFrom;
    sc.goals.push_back({GoalKind::Land, 1});
    return sc;
}

// ---------------- text ----------------
namespace {

std::string quote(const std::string& s) {
    std::string o = "\"";
    for (char c : s) {
        if (c == '"' || c == '\\') o += '\\';
        if (c == '\n') { o += "\\n"; continue; }
        o += c;
    }
    return o + "\"";
}
std::string num(float v) {
    char b[32]; std::snprintf(b, sizeof b, "%.6g", double(v));
    return b;
}
const char* sideKey(Nation n) { return n == Nation::USN ? "usn" : "ijn"; }

// one line: a command word, then key=value pairs (values may be "quoted")
struct Line {
    std::string cmd;
    std::map<std::string, std::string> kv;
    bool has(const char* k) const { return kv.count(k) > 0; }
    std::string str(const char* k, const std::string& d = "") const { auto it = kv.find(k); return it == kv.end() ? d : it->second; }
    float f(const char* k, float d = 0) const { auto it = kv.find(k); return it == kv.end() ? d : float(std::atof(it->second.c_str())); }
    int i(const char* k, int d = 0) const { auto it = kv.find(k); return it == kv.end() ? d : std::atoi(it->second.c_str()); }
};
bool parseLine(const std::string& raw, Line& out, std::string& err) {
    size_t p = 0;
    auto skip = [&] { while (p < raw.size() && (raw[p] == ' ' || raw[p] == '\t' || raw[p] == '\r')) ++p; };
    skip();
    if (p >= raw.size() || raw[p] == '#') return false;
    while (p < raw.size() && raw[p] != ' ' && raw[p] != '\t' && raw[p] != '\r') out.cmd += raw[p++];
    for (;;) {
        skip();
        if (p >= raw.size()) break;
        std::string key;
        while (p < raw.size() && raw[p] != '=' && raw[p] != ' ' && raw[p] != '\t') key += raw[p++];
        if (p >= raw.size() || raw[p] != '=') { err = "expected key=value near '" + key + "'"; return true; }
        ++p;
        std::string val;
        if (p < raw.size() && raw[p] == '"') {
            ++p;
            while (p < raw.size() && raw[p] != '"') {
                if (raw[p] == '\\' && p + 1 < raw.size()) { ++p; val += raw[p] == 'n' ? '\n' : raw[p]; ++p; continue; }
                val += raw[p++];
            }
            if (p < raw.size()) ++p;
        } else {
            while (p < raw.size() && raw[p] != ' ' && raw[p] != '\t' && raw[p] != '\r') val += raw[p++];
        }
        out.kv[key] = val;
    }
    return true;
}

template <typename E> E enumFromKey(const std::string& k, int count, const char* (*keyOf)(E), E dflt, bool& ok) {
    for (int i = 0; i < count; ++i) if (k == keyOf(E(i))) return E(i);
    ok = false;
    return dflt;
}
const char* shipKey(ShipClass c) { return shipClassDef(c).key; }
const char* unitKey(UnitType t) { return unitDef(t).key; }
const char* typeKeyOf(Type t) { return typeKey(t); }

}  // namespace

std::string scenarioToText(const Scenario& sc) {
    std::ostringstream o;
    o << "# Flight Deck scenario. One thing per line; distances in metres from the map's origin (x north, z east),\n"
         "# headings in degrees from north, speeds in knots.\n";
    o << "flightdeck-scenario version=1\n";
    o << "scenario name=" << quote(sc.name) << " map=" << mapKey(sc.map) << " player=" << typeKey(sc.player)
      << " start=" << (sc.start == StartKind::Deck ? "deck" : sc.start == StartKind::Air ? "air" : "runway")
      << " x=" << num(sc.startPos.x) << " z=" << num(sc.startPos.z) << " alt=" << num(sc.startPos.y) << " hdg=" << num(sc.startHeading / kDeg)
      << " wind=" << num(sc.windFrom / kDeg) << " windkts=" << num(sc.windKts) << " garrisons=" << (sc.garrisons ? 1 : 0)
      << " anchored=" << (sc.anchored ? 1 : 0) << " time=" << num(sc.timeLimit) << "\n";
    if (!sc.description.empty()) o << "description text=" << quote(sc.description) << "\n";
    for (const ScGoal& g : sc.goals) o << "goal kind=" << goalKey(g.kind) << " count=" << g.count << "\n";
    for (const ScItem& it : sc.items) {
        o << "item kind=" << scKindKey(it.kind) << " side=" << sideKey(it.side) << " x=" << num(it.pos.x) << " z=" << num(it.pos.z)
          << " hdg=" << num(it.heading / kDeg);
        switch (it.kind) {
        case ScKind::Carrier: case ScKind::Surface:
            o << " kts=" << num(it.kts) << " bb=" << (it.battleship ? 1 : 0) << " cruisers=" << (it.cruisers ? 1 : 0); break;
        case ScKind::Ship: o << " class=" << shipClassDef(it.cls).key << " kts=" << num(it.kts); break;
        case ScKind::PtBoats: o << " count=" << it.count; break;
        case ScKind::Flight:
            o << " type=" << typeKey(it.type) << " count=" << it.count << " job=" << flightJobKey(it.job) << " alt=" << num(it.pos.y)
              << " skill=" << num(it.skill);
            if (it.hasTarget) o << " tx=" << num(it.target.x) << " tz=" << num(it.target.z);
            break;
        case ScKind::Ground: o << " unit=" << unitDef(it.unit).key << " count=" << it.count; break;
        case ScKind::Island: o << " size=" << num(it.size) << " style=" << it.style << " airfield=" << (it.airfield ? 1 : 0) << " garrison=" << it.garrison; break;
        default: break;
        }
        if (!it.name.empty()) o << " name=" << quote(it.name);
        o << "\n";
    }
    return o.str();
}

bool scenarioFromText(Scenario& out, const std::string& text, std::string* errOut) {
    Scenario sc;
    sc.goals.clear();
    std::istringstream in(text);
    std::string raw, err;
    int lineNo = 0;
    bool header = false;
    auto fail = [&](const std::string& e) { if (errOut) { char b[32]; std::snprintf(b, sizeof b, "line %d: ", lineNo); *errOut = b + e; } return false; };
    while (std::getline(in, raw)) {
        ++lineNo;
        Line l;
        if (!parseLine(raw, l, err)) continue;
        if (!err.empty()) return fail(err);
        bool ok = true;
        if (l.cmd == "flightdeck-scenario") { header = true; continue; }
        if (!header) return fail("not a Flight Deck scenario");
        if (l.cmd == "scenario") {
            sc.name = l.str("name", sc.name);
            bool mok = true;
            sc.map = mapFromKey(l.str("map", "pacific").c_str(), &mok);
            if (!mok) return fail("unknown map " + l.str("map"));
            bool tok = true;
            sc.player = typeFromKey(l.str("player", "f4u").c_str(), &tok);
            if (!tok) return fail("unknown aircraft " + l.str("player"));
            const std::string st = l.str("start", "deck");
            sc.start = st == "air" ? StartKind::Air : st == "runway" ? StartKind::Runway : StartKind::Deck;
            sc.startPos = {l.f("x"), l.f("alt", 1500), l.f("z")};
            sc.startHeading = l.f("hdg") * kDeg;
            sc.windFrom = l.f("wind") * kDeg; sc.windKts = l.f("windkts", 8);
            sc.garrisons = l.i("garrisons", 1) != 0; sc.anchored = l.i("anchored", 1) != 0;
            sc.timeLimit = l.f("time", 0);
        } else if (l.cmd == "description") {
            sc.description = l.str("text");
        } else if (l.cmd == "goal") {
            ScGoal g;
            g.kind = enumFromKey<GoalKind>(l.str("kind"), int(GoalKind::COUNT), goalKey, GoalKind::Land, ok);
            if (!ok) return fail("unknown goal " + l.str("kind"));
            g.count = std::max(0, l.i("count", 1));
            sc.goals.push_back(g);
        } else if (l.cmd == "item") {
            ScItem it;
            it.kind = enumFromKey<ScKind>(l.str("kind"), int(ScKind::COUNT), scKindKey, ScKind::Flight, ok);
            if (!ok) return fail("unknown item kind " + l.str("kind"));
            it.side = l.str("side", "usn") == "ijn" ? Nation::IJN : Nation::USN;
            it.pos = {l.f("x"), l.f("alt", 0), l.f("z")};
            it.heading = l.f("hdg") * kDeg;
            it.kts = l.f("kts", it.kind == ScKind::Ship ? 0.0f : 22.0f);
            it.battleship = l.i("bb", 0) != 0; it.cruisers = l.i("cruisers", 1) != 0;
            it.count = std::max(1, l.i("count", 1));
            it.name = l.str("name");
            if (l.has("class")) { it.cls = enumFromKey<ShipClass>(l.str("class"), int(ShipClass::COUNT), shipKey, ShipClass::Fletcher, ok); if (!ok) return fail("unknown ship class " + l.str("class")); }
            if (l.has("type")) { it.type = enumFromKey<Type>(l.str("type"), int(Type::COUNT), typeKeyOf, Type::F4U, ok); if (!ok) return fail("unknown aircraft " + l.str("type")); }
            if (l.has("job")) { it.job = enumFromKey<FlightJob>(l.str("job"), int(FlightJob::COUNT), flightJobKey, FlightJob::Cap, ok); if (!ok) return fail("unknown job " + l.str("job")); }
            if (l.has("unit")) { it.unit = enumFromKey<UnitType>(l.str("unit"), int(UnitType::COUNT), unitKey, UnitType::Marine, ok); if (!ok) return fail("unknown unit " + l.str("unit")); }
            it.skill = clampf(l.f("skill", 0.6f), 0, 1);
            if (l.has("tx")) { it.hasTarget = true; it.target = {l.f("tx"), 0, l.f("tz")}; }
            it.size = clampf(l.f("size", 3000), 1000, 8000);
            it.style = l.i("style", 0) ? 1 : 0;
            it.airfield = l.i("airfield", 1) != 0;
            it.garrison = std::max(0, l.i("garrison", 24));
            if (it.kind == ScKind::Flight && it.pos.y < 50) it.pos.y = 1500;
            sc.items.push_back(it);
        } else {
            return fail("unknown line '" + l.cmd + "'");
        }
    }
    if (!header) return fail("not a Flight Deck scenario");
    out = std::move(sc);
    return true;
}

bool saveScenario(const Scenario& sc, const std::string& path, std::string* err) {
    std::ofstream f(path, std::ios::binary);
    if (!f) { if (err) *err = "cannot write " + path; return false; }
    f << scenarioToText(sc);
    return bool(f);
}
bool loadScenario(Scenario& sc, const std::string& path, std::string* err) {
    std::ifstream f(path, std::ios::binary);
    if (!f) { if (err) *err = "cannot read " + path; return false; }
    std::stringstream ss; ss << f.rdbuf();
    return scenarioFromText(sc, ss.str(), err);
}

const std::vector<Scenario>& exampleScenarios() {
    static const std::vector<Scenario> ex = [] {
        std::vector<Scenario> v;
        const char* texts[] = {
            // Pearl Harbor from the American side: a few fighters got up, as at Haleiwa
            "flightdeck-scenario version=1\n"
            "scenario name=\"Example: Haleiwa scramble\" map=pearl player=f4u start=air x=21000 z=-14000 alt=600 hdg=180 wind=60 windkts=10 garrisons=1 anchored=1 time=0\n"
            "description text=\"The first wave is over Pearl Harbor and you are one of the few fighters off the ground. Get among the torpedo planes before they reach Battleship Row.\"\n"
            "goal kind=air count=2\n"
            "goal kind=land count=1\n"
            "item kind=flight side=ijn x=30000 z=-2000 hdg=200 type=b5n count=6 job=strike alt=900 skill=0.6 tx=-1000 tz=800 name=\"Kate\"\n"
            "item kind=flight side=ijn x=31000 z=-1500 hdg=200 type=a6m count=4 job=escort alt=1500 skill=0.6 name=\"Zero\"\n"
            "item kind=flight side=usn x=19000 z=-13000 hdg=180 type=f4u count=1 job=sweep alt=600 skill=0.5 name=\"Welch\"\n",
            // Truk: the fleet at anchor
            "flightdeck-scenario version=1\n"
            "scenario name=\"Example: Hailstone\" map=truk player=sbd start=air x=26000 z=34000 alt=4300 hdg=225 wind=70 windkts=10 garrisons=1 anchored=1 time=0\n"
            "description text=\"Dawn over Truk. Lead the Dauntlesses through the gap in the reef and put a bomb into the cruisers anchored off Dublon.\"\n"
            "goal kind=sink count=1\n"
            "goal kind=land count=1\n"
            "item kind=carrier side=usn x=50000 z=60000 hdg=70 kts=22 bb=0 cruisers=1\n"
            "item kind=carrier side=ijn x=-30000 z=-60000 hdg=70 kts=22 bb=0 cruisers=1\n"
            "item kind=flight side=usn x=26200 z=34300 hdg=225 type=sbd count=5 job=strike alt=4300 skill=0.6 tx=-3600 tz=13600 name=\"Dauntless\"\n"
            "item kind=flight side=usn x=26600 z=34500 hdg=225 type=f4u count=4 job=escort alt=4900 skill=0.6 name=\"Corsair\"\n"
            "item kind=flight side=ijn x=-4000 z=10000 hdg=60 type=a6m count=4 job=cap alt=3000 skill=0.55 name=\"Shotai\"\n",
            // open ocean: a straight carrier duel
            "flightdeck-scenario version=1\n"
            "scenario name=\"Example: Carrier duel\" map=pacific player=a6m start=deck x=0 z=0 alt=1500 hdg=0 wind=0 windkts=8 garrisons=1 anchored=1 time=0\n"
            "description text=\"Two carriers, sixty miles apart, each with its strike in the air. Defend Amagumo.\"\n"
            "goal kind=defend count=1\n"
            "goal kind=land count=1\n"
            "item kind=carrier side=usn x=0 z=0 hdg=0 kts=22 bb=1 cruisers=1\n"
            "item kind=carrier side=ijn x=60000 z=-104000 hdg=0 kts=22 bb=0 cruisers=1\n"
            "item kind=flight side=usn x=40000 z=-70000 hdg=300 type=sbd count=6 job=strike alt=4300 skill=0.6 tx=60000 tz=-104000\n"
            "item kind=flight side=usn x=40300 z=-70200 hdg=300 type=f4u count=4 job=escort alt=4900 skill=0.6\n"
            "item kind=flight side=ijn x=20000 z=-35000 hdg=120 type=b5n count=6 job=strike alt=2800 skill=0.55 tx=0 tz=0\n"
            "item kind=flight side=ijn x=20300 z=-35200 hdg=120 type=a6m count=4 job=escort alt=3400 skill=0.6\n",
        };
        for (const char* t : texts) {
            Scenario sc;
            if (scenarioFromText(sc, t)) v.push_back(sc);
        }
        return v;
    }();
    return ex;
}

}  // namespace pac
