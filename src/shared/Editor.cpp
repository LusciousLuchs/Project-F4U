#include "Editor.hpp"

#include <algorithm>
#include <cctype>
#include <cstdarg>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>

namespace fd {

using namespace pac;
namespace fs = std::filesystem;

namespace {

fs::path fromU8(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }
std::string u8(const fs::path& p) { const auto s = p.u8string(); return std::string(s.begin(), s.end()); }

constexpr float kPalW = 200, kPanW = 340, kTopH = 34, kBotH = 26, kRowH = 24;
constexpr uint32_t kInk = edColor(232, 230, 220), kDim = edColor(160, 160, 150), kHi = edColor(255, 214, 120);
constexpr uint32_t kPanel = edColor(16, 20, 26), kBar = edColor(10, 12, 16);
constexpr uint32_t kUSN = edColor(110, 170, 255), kIJN = edColor(240, 95, 80);

uint32_t sideColor(Nation n, int a = 255) {
    const uint32_t c = n == Nation::USN ? kUSN : kIJN;
    return (c & 0xffffff00u) | uint32_t(a);
}
const char* sideName(Nation n) { return n == Nation::USN ? "US Navy" : "Japanese Navy"; }
float deg(float d) { return d * kPi / 180.0f; }
int toDeg(float r) { int d = int(std::lround(r * 180.0f / kPi)) % 360; return d < 0 ? d + 360 : d; }
std::string fmt(const char* f, ...) __attribute__((format(printf, 1, 2)));
std::string fmt(const char* f, ...) {
    char b[256];
    va_list ap; va_start(ap, f); std::vsnprintf(b, sizeof b, f, ap); va_end(ap);
    return b;
}
template <typename E> E cycle(E v, int dir, int count) { return E((int(v) + dir + count) % count); }

// The aircraft of a side, in menu order.
std::vector<Type> typesOf(Nation n) {
    std::vector<Type> v;
    for (int t = 0; t < int(Type::COUNT); ++t) if (aircraftDef(Type(t)).nation == n) v.push_back(Type(t));
    return v;
}
Type cycleType(Type t, int dir, Nation side) {
    const std::vector<Type> l = typesOf(side);
    int i = 0;
    for (size_t k = 0; k < l.size(); ++k) if (l[k] == t) i = int(k);
    return l[size_t((i + dir + int(l.size())) % int(l.size()))];
}
Type fighterOf(Nation n) { return n == Nation::USN ? Type::F4U : Type::A6M; }
// ship classes and units of a side
template <typename E, typename F> E cycleSide(E v, int dir, int count, Nation side, F sideOf) {
    for (int k = 1; k <= count; ++k) {
        const E e = E((int(v) + dir * k + count * k) % count);
        if (sideOf(e) == side) return e;
    }
    return v;
}
Nation shipSide(ShipClass c) { return shipClassDef(c).side; }
Nation unitSide(UnitType u) { return unitDef(u).side; }

const char* toolName(int t) {
    static const char* n[] = {"Select", "Carrier task group", "Surface force", "Ship", "PT boats", "Flight", "Ground units", "Island", "Your start"};
    return n[std::clamp(t, 0, 8)];
}

// chart colours
void landColor(Surface s, float& r, float& g, float& b) {
    switch (s) {
    case Surface::Sand: r = 0.86f; g = 0.80f; b = 0.62f; break;
    case Surface::Grass: r = 0.52f; g = 0.58f; b = 0.30f; break;
    case Surface::Jungle: r = 0.18f; g = 0.36f; b = 0.14f; break;
    case Surface::Runway: r = 0.92f; g = 0.90f; b = 0.84f; break;
    case Surface::Road: r = 0.76f; g = 0.70f; b = 0.55f; break;
    case Surface::Rock: r = 0.46f; g = 0.43f; b = 0.39f; break;
    case Surface::Camp: r = 0.62f; g = 0.55f; b = 0.40f; break;
    case Surface::Ash: r = 0.30f; g = 0.28f; b = 0.27f; break;
    case Surface::Farm: r = 0.58f; g = 0.66f; b = 0.32f; break;
    case Surface::Reef: r = 0.74f; g = 0.70f; b = 0.56f; break;
    default: r = 0.40f; g = 0.45f; b = 0.30f; break;
    }
}

}  // namespace

// ---------------- files ----------------
std::string scenarioDir() {
#ifdef _WIN32
    const char* app = std::getenv("APPDATA");
    if (app && *app) return std::string(app) + "\\FlightDeck\\scenarios";
    return "scenarios";
#else
    const char* xdg = std::getenv("XDG_DATA_HOME");
    if (xdg && *xdg) return std::string(xdg) + "/FlightDeck/scenarios";
    const char* home = std::getenv("HOME");
    if (home && *home) return std::string(home) + "/.local/share/FlightDeck/scenarios";
    return "scenarios";
#endif
}

std::vector<ScenarioEntry> listScenarios() {
    std::vector<ScenarioEntry> out;
    for (const Scenario& sc : exampleScenarios()) { ScenarioEntry e; e.sc = sc; e.example = true; out.push_back(e); }
    std::vector<ScenarioEntry> mine;
    std::error_code ec;
    const fs::path dir = fromU8(scenarioDir());
    if (fs::is_directory(dir, ec))
        for (const fs::directory_entry& f : fs::directory_iterator(dir, ec)) {
            if (!f.is_regular_file(ec) || f.path().extension() != ".scenario") continue;
            ScenarioEntry e; e.path = u8(f.path());
            std::string err;
            if (!loadScenario(e.sc, e.path, &err)) {
                e.ok = false; e.sc = Scenario{};
                e.sc.name = u8(f.path().stem());
                e.sc.description = "This file would not load: " + err;
            }
            mine.push_back(std::move(e));
        }
    std::sort(mine.begin(), mine.end(), [](const ScenarioEntry& a, const ScenarioEntry& b) { return a.sc.name < b.sc.name; });
    for (ScenarioEntry& e : mine) out.push_back(std::move(e));
    return out;
}

std::string scenarioPathFor(const std::string& name) {
    std::string slug;
    for (char ch : name) {
        const unsigned char c = (unsigned char)ch;
        if (std::isalnum(c)) slug += char(std::tolower(c));
        else if (!slug.empty() && slug.back() != '-') slug += '-';
    }
    while (!slug.empty() && slug.back() == '-') slug.pop_back();
    if (slug.empty()) slug = "scenario";
    if (slug.size() > 48) slug.resize(48);
    const fs::path dir = fromU8(scenarioDir());
    std::error_code ec;
    for (int k = 1; k < 1000; ++k) {
        const fs::path p = dir / fromU8(k == 1 ? slug + ".scenario" : slug + "-" + std::to_string(k) + ".scenario");
        if (!fs::exists(p, ec)) return u8(p);
    }
    return u8(dir / fromU8(slug + ".scenario"));
}

// ---------------- the editor ----------------
Editor::Editor() { open(newScenario(MapId::PacificOcean, Type::F4U), ""); }

void Editor::open(const Scenario& sc, const std::string& path) {
    sc_ = sc; path_ = path;
    dirty_ = false; exitArmed_ = false;
    undo_.clear();
    sel_ = -1; rowSel_ = 0; rowScroll_ = 0; tool_ = 0;
    editing_ = false; dragging_ = panning_ = false;
    newSide_ = sc.side();
    terrainDirty_ = true; fitted_ = false;
    wantPlay = wantExit = false;
    msg_.clear();
}

float Editor::textW(const std::string& s, float size) const {
    return measure ? measure(s, size) : float(s.size()) * size * 0.55f;
}

void Editor::touch() {
    undo_.push_back(sc_);
    if (undo_.size() > 80) undo_.erase(undo_.begin());
    dirty_ = true; exitArmed_ = false;
}

void Editor::undo() {
    if (undo_.empty()) { note("Nothing to undo"); return; }
    sc_ = undo_.back(); undo_.pop_back();
    terrainDirty_ = true;   // cheap: the map's grids are cached
    if (sel_ >= int(sc_.items.size())) sel_ = -1;
    dirty_ = true;
    note("Undone");
}

bool Editor::save() {
    std::error_code ec;
    fs::create_directories(fromU8(scenarioDir()), ec);
    if (path_.empty()) path_ = scenarioPathFor(sc_.name);
    std::string err;
    if (!saveScenario(sc_, path_, &err)) { note("Could not save: " + err); return false; }
    dirty_ = false; exitArmed_ = false;
    note("Saved to " + path_);
    return true;
}

// The view that shows everything: the map's islands, both carrier stations, the scenario's forces and your start.
void Editor::fit() {
    const MapDef& md = mapDef(sc_.map);
    float x0 = 1e30f, x1 = -1e30f, z0 = 1e30f, z1 = -1e30f;
    auto add = [&](float x, float z, float r) { x0 = std::min(x0, x - r); x1 = std::max(x1, x + r); z0 = std::min(z0, z - r); z1 = std::max(z1, z + r); };
    for (const MapIsland& mi : md.islands) {
        // the land, not the sea around it: the shapes' points and ellipses
        for (const LandShape& sh : mi.spec.shapes) {
            if (sh.role != ShapeRole::Land) continue;
            for (const V3& p : sh.pts) add(p.x, p.z, sh.width);
            if (sh.pts.empty()) add(sh.c.x, sh.c.z, std::max(sh.rx, sh.rz));
        }
        add(mi.spec.center.x, mi.spec.center.z, 2000);
    }
    for (int s = 0; s < 2; ++s) add(md.station[s].x, md.station[s].z, 5000);
    for (const ScItem& it : sc_.items) add(it.pos.x, it.pos.z, it.kind == ScKind::Island ? it.size : 3000);
    if (sc_.start != StartKind::Deck) add(sc_.startPos.x, sc_.startPos.z, 3000);
    if (x0 > x1) { x0 = z0 = -md.half; x1 = z1 = md.half; }
    const float w = std::max(100.0f, mapX1_ - mapX0_), h = std::max(100.0f, mapY1_ - mapY0_);
    scale_ = std::min(w / std::max(z1 - z0, 4000.0f), h / std::max(x1 - x0, 4000.0f)) * 0.85f;
    viewX_ = (x0 + x1) * 0.5f; viewZ_ = (z0 + z1) * 0.5f;
    img1Valid_ = false; settle_ = 0;
}

void Editor::rebuildTerrain() {
    world_ = World{};
    scenarioTerrain(world_, sc_);
    terrainDirty_ = false;
    img0Half_ = mapDef(sc_.map).half * 1.1f;
    renderChart(images_[0], 1024, 1024, img0Half_, -img0Half_, 2 * img0Half_ / 1024.0f);
    img1Valid_ = false; settle_ = 0;
}

void Editor::renderChart(EdImage& img, int w, int h, float xTop, float zLeft, float mpp) {
    img.w = w; img.h = h;
    img.rgba.assign(size_t(w) * size_t(h) * 4, 255);
    // heights on a grid one pixel larger, for the hill shading
    std::vector<float> hs(size_t(w + 1) * size_t(h + 1));
    std::vector<uint8_t> surf(size_t(w) * size_t(h));
    for (int py = 0; py <= h; ++py)
        for (int px = 0; px <= w; ++px) {
            const float x = xTop - (float(py) + 0.5f) * mpp, z = zLeft + (float(px) + 0.5f) * mpp;
            const Island* isl = world_.islandUnder(x, z);
            float hv = -60;
            if (isl) {
                hv = isl->heightAt(x, z);
                if (px < w && py < h) surf[size_t(py) * size_t(w) + size_t(px)] = uint8_t(isl->surfaceAt(x, z));
                // the sea: the deepest of the grids there (a detail window's offshore edge is shallower than its coarse grid)
                if (hv <= 0)
                    for (const Island& o : world_.islands) if (o.inside(x, z)) hv = std::min(hv, o.heightAt(x, z));
            }
            hs[size_t(py) * size_t(w + 1) + size_t(px)] = hv;
        }
    for (int py = 0; py < h; ++py)
        for (int px = 0; px < w; ++px) {
            const float hv = hs[size_t(py) * size_t(w + 1) + size_t(px)];
            const float hr = hs[size_t(py) * size_t(w + 1) + size_t(px + 1)], hd = hs[size_t(py + 1) * size_t(w + 1) + size_t(px)];
            float r, g, b;
            if (hv <= 0.0f) {
                const float d = std::clamp(-hv, 0.0f, 60.0f);
                const float t = std::clamp(d / 30.0f, 0.0f, 1.0f);
                r = 0.42f + (0.10f - 0.42f) * t; g = 0.76f + (0.30f - 0.76f) * t; b = 0.74f + (0.50f - 0.74f) * t;
                if (d >= 59) { r = 0.09f; g = 0.26f; b = 0.45f; }
            } else {
                landColor(Surface(surf[size_t(py) * size_t(w) + size_t(px)]), r, g, b);
                // light from the north-west: slope toward the light brightens
                const float gx = (hv - hd) / mpp, gz = (hr - hv) / mpp;   // +x north (up the image), +z east
                const float shade = std::clamp(1.0f + 1.6f * (gx * 0.7f - gz * 0.7f) / std::sqrt(1.0f + gx * gx + gz * gz), 0.55f, 1.35f);
                const float lift = std::min(hv / 1500.0f, 0.35f);
                r = (r + (0.9f - r) * lift) * shade; g = (g + (0.88f - g) * lift) * shade; b = (b + (0.8f - b) * lift) * shade;
                // the coast: a thin dark line
                if (hr <= 0 || hd <= 0) { r *= 0.6f; g *= 0.6f; b *= 0.6f; }
            }
            uint8_t* o = &img.rgba[(size_t(py) * size_t(w) + size_t(px)) * 4];
            o[0] = uint8_t(std::clamp(r, 0.0f, 1.0f) * 255); o[1] = uint8_t(std::clamp(g, 0.0f, 1.0f) * 255);
            o[2] = uint8_t(std::clamp(b, 0.0f, 1.0f) * 255); o[3] = 255;
        }
    ++img.version;
}

void Editor::layout() {
    mapX0_ = kPalW; mapY0_ = kTopH; mapX1_ = W_ - kPanW; mapY1_ = H_ - kBotH;
    mapCx_ = (mapX0_ + mapX1_) * 0.5f; mapCy_ = (mapY0_ + mapY1_) * 0.5f;
}

// ---------------- what is where ----------------
Editor::Hit Editor::hitTest(float px, float py) const {
    Hit best; float bd = 12;
    auto consider = [&](float x, float z, int item, int what, float r) {
        const float d = std::hypot(sx(z) - px, sy(x) - py);
        if (d < r && d < bd) { bd = d; best.item = item; best.what = what; }
    };
    if (sc_.start != StartKind::Deck) consider(sc_.startPos.x, sc_.startPos.z, -1, 2, 12);
    for (size_t i = 0; i < sc_.items.size(); ++i) {
        const ScItem& it = sc_.items[i];
        if (it.kind == ScKind::Flight && it.hasTarget) consider(it.target.x, it.target.z, int(i), 1, 10);
        float r = 12;
        if (it.kind == ScKind::Island) r = std::max(12.0f, it.size * scale_ * 0.9f);
        consider(it.pos.x, it.pos.z, int(i), 0, r);
    }
    return best;
}

int Editor::place(int tool, float x, float z) {
    if (tool == 8) {
        touch();
        if (sc_.start == StartKind::Deck) sc_.start = StartKind::Air;
        sc_.startPos.x = x; sc_.startPos.z = z;
        note("Your start moved");
        return -1;
    }
    if (tool < 1 || tool > 7) return -1;
    touch();
    ScItem it;
    it.kind = ScKind(tool - 1);
    it.side = newSide_;
    it.pos = {x, 0, z};
    const bool us = newSide_ == Nation::USN;
    switch (it.kind) {
    case ScKind::Carrier: it.heading = sc_.windFrom; it.kts = 22; it.cruisers = true; break;
    case ScKind::Surface: it.kts = 20; it.cruisers = true; it.battleship = false; break;
    case ScKind::Ship: it.cls = us ? ShipClass::Fletcher : ShipClass::Kagero; it.kts = 0; break;
    case ScKind::PtBoats: it.count = 4; break;
    case ScKind::Flight:
        it.type = fighterOf(newSide_); it.count = 4; it.job = FlightJob::Cap; it.pos.y = 3000; it.skill = 0.6f;
        it.heading = 0;
        break;
    case ScKind::Ground: it.unit = us ? UnitType::Marine : UnitType::IJASoldier; it.count = 4; break;
    case ScKind::Island: it.size = 3000; it.style = 0; it.airfield = true; it.garrison = 24; terrainDirty_ = true; break;
    default: break;
    }
    sc_.items.push_back(it);
    sel_ = int(sc_.items.size()) - 1; rowSel_ = 0; rowScroll_ = 0;
    if (it.kind == ScKind::Ground && world_.groundHeight(x, z) <= 0.3f) note("Ground units on water are left out: put them ashore");
    else note(std::string(toolName(tool)) + " placed");
    return sel_;
}

void Editor::deleteSelected() {
    if (sel_ < 0 || sel_ >= int(sc_.items.size())) return;
    touch();
    if (sc_.items[size_t(sel_)].kind == ScKind::Island) terrainDirty_ = true;
    sc_.items.erase(sc_.items.begin() + sel_);
    sel_ = -1; rowSel_ = 0;
    note("Deleted");
}

void Editor::duplicateSelected() {
    if (sel_ < 0 || sel_ >= int(sc_.items.size())) return;
    touch();
    ScItem it = sc_.items[size_t(sel_)];
    const float off = 30.0f / scale_;
    it.pos.x -= off; it.pos.z += off;
    if (it.hasTarget) { it.target.x -= off; it.target.z += off; }
    if (it.kind == ScKind::Island) terrainDirty_ = true;
    sc_.items.push_back(it);
    sel_ = int(sc_.items.size()) - 1;
    note("Duplicated");
}

void Editor::rotateSelected(float rad) {
    auto wrap = [](float a) { while (a < 0) a += 2 * kPi; while (a >= 2 * kPi) a -= 2 * kPi; return a; };
    if (sel_ >= 0 && sel_ < int(sc_.items.size())) {
        touch();
        ScItem& it = sc_.items[size_t(sel_)];
        it.heading = wrap(it.heading + rad);
    } else if (startSel_ && sc_.start != StartKind::Deck) {
        touch();
        sc_.startHeading = wrap(sc_.startHeading + rad);
    }
}

// ---------------- the panel ----------------
std::vector<Editor::Row> Editor::rows() {
    std::vector<Row> r;
    auto header = [&](const std::string& s) { Row x; x.label = s; x.kind = Row::Header; r.push_back(x); };
    auto value = [&](const std::string& label, const std::string& v, std::function<void(int)> f) {
        Row x; x.label = label; x.value = v; x.kind = Row::Value; x.step = std::move(f); r.push_back(x);
    };
    auto textRow = [&](const std::string& label, std::string* s, size_t maxLen) {
        Row x; x.label = label; x.value = s->empty() ? "(none)" : *s; x.kind = Row::Text; x.maxLen = maxLen;
        x.get = [s] { return *s; };
        x.set = [this, s](const std::string& v) { if (v != *s) { touch(); *s = v; } };
        r.push_back(x);
    };
    auto action = [&](const std::string& label, std::function<void()> f) {
        Row x; x.label = label; x.kind = Row::Action; x.act = std::move(f); r.push_back(x);
    };
    auto onOff = [](bool b) { return std::string(b ? "Yes" : "No"); };

    if (sel_ < 0 || sel_ >= int(sc_.items.size())) {
        Scenario& s = sc_;
        header("SCENARIO");
        textRow("Name", &s.name, 60);
        textRow("Briefing", &s.description, 400);
        value("Map", mapDef(s.map).name, [this](int d) {
            touch(); sc_.map = cycle(sc_.map, d, int(MapId::COUNT));
            const MapDef& md = mapDef(sc_.map);
            sc_.windFrom = md.windFrom; sc_.windKts = md.windKts;
            terrainDirty_ = true; fitted_ = false;
            note(std::string(md.name) + ": " + md.when + ". The forces stay where they were: move them onto the new chart.");
        });
        value("Your aircraft", aircraftDef(s.player).name, [this](int d) {
            touch(); sc_.player = cycle(sc_.player, d, int(Type::COUNT));
        });
        value("Your side", sideName(s.side()), [](int) {});
        value("You start", startKindName(s.start), [this](int d) { touch(); sc_.start = cycle(sc_.start, d, int(StartKind::COUNT)); });
        if (s.start == StartKind::Air) {
            value("Start altitude", fmt("%d m", int(s.startPos.y)), [this](int d) { touch(); sc_.startPos.y = std::clamp(sc_.startPos.y + 250.0f * float(d), 250.0f, 8000.0f); });
            value("Start heading", fmt("%03d", toDeg(s.startHeading)), [this](int d) { touch(); sc_.startHeading = deg(float((toDeg(sc_.startHeading) + 15 * d + 360) % 360)); });
        }
        value("Wind from", fmt("%03d", toDeg(s.windFrom)), [this](int d) { touch(); sc_.windFrom = deg(float((toDeg(sc_.windFrom) + 10 * d + 360) % 360)); });
        value("Wind speed", fmt("%d knots", int(std::lround(s.windKts))), [this](int d) { touch(); sc_.windKts = std::clamp(sc_.windKts + float(d), 0.0f, 30.0f); });
        value("Map garrisons", onOff(s.garrisons), [this](int) { touch(); sc_.garrisons = !sc_.garrisons; });
        value("Map ships at anchor", onOff(s.anchored), [this](int) { touch(); sc_.anchored = !sc_.anchored; });
        value("Time limit", s.timeLimit > 0 ? fmt("%d min", int(s.timeLimit)) : std::string("None"), [this](int d) {
            touch(); sc_.timeLimit = std::clamp(sc_.timeLimit + 5.0f * float(d), 0.0f, 120.0f);
        });
        header("GOALS (all of them to win)");
        for (size_t g = 0; g < s.goals.size(); ++g) {
            value(fmt("Goal %zu", g + 1), goalName(s.goals[g].kind), [this, g](int d) {
                if (g >= sc_.goals.size()) return;
                touch(); sc_.goals[g].kind = cycle(sc_.goals[g].kind, d, int(GoalKind::COUNT));
            });
            const GoalKind k = s.goals[g].kind;
            if (k == GoalKind::SinkShips || k == GoalKind::AirKills || k == GoalKind::GroundKills || k == GoalKind::Survive)
                value(k == GoalKind::Survive ? "   minutes" : "   how many", fmt("%d", s.goals[g].count), [this, g](int d) {
                    if (g >= sc_.goals.size()) return;
                    touch(); sc_.goals[g].count = std::clamp(sc_.goals[g].count + d, 1, 99);
                });
        }
        action("Add a goal", [this] { touch(); sc_.goals.push_back({GoalKind::SinkShips, 1}); note("Goal added"); });
        if (!s.goals.empty()) action("Remove the last goal", [this] { touch(); sc_.goals.pop_back(); });
        return r;
    }

    ScItem& it = sc_.items[size_t(sel_)];
    const size_t i = size_t(sel_);
    auto me = [this, i]() -> ScItem& { return sc_.items[i]; };
    header(scKindName(it.kind));
    value("Side", sideName(it.side), [this, me](int) {
        touch(); ScItem& x = me();
        x.side = x.side == Nation::USN ? Nation::IJN : Nation::USN;
        if (aircraftDef(x.type).nation != x.side) x.type = fighterOf(x.side);
        if (shipClassDef(x.cls).side != x.side) x.cls = x.side == Nation::USN ? ShipClass::Fletcher : ShipClass::Kagero;
        if (unitDef(x.unit).side != x.side) x.unit = x.side == Nation::USN ? UnitType::Marine : UnitType::IJASoldier;
        if (x.kind == ScKind::Island) terrainDirty_ = true;
    });
    if (it.kind != ScKind::Island && it.kind != ScKind::PtBoats)
        value("Heading", fmt("%03d", toDeg(it.heading)), [this, me](int d) { touch(); me().heading = deg(float((toDeg(me().heading) + 15 * d + 360) % 360)); });
    switch (it.kind) {
    case ScKind::Carrier:
    case ScKind::Surface:
        value("Speed", fmt("%d knots", int(it.kts)), [this, me](int d) { touch(); me().kts = std::clamp(me().kts + 2.0f * float(d), 0.0f, 32.0f); });
        value("Battleship", onOff(it.battleship), [this, me](int) { touch(); me().battleship = !me().battleship; });
        value("Cruisers", onOff(it.cruisers), [this, me](int) { touch(); me().cruisers = !me().cruisers; });
        break;
    case ScKind::Ship:
        value("Class", fmt("%s (%s)", shipClassDef(it.cls).className, shipClassDef(it.cls).code), [this, me](int d) {
            touch(); me().cls = cycleSide(me().cls, d, int(ShipClass::COUNT), me().side, shipSide);
        });
        textRow("Name", &it.name, 40);
        value("Speed", it.kts <= 0 ? std::string("At anchor") : fmt("%d knots", int(it.kts)), [this, me](int d) {
            touch(); me().kts = std::clamp(me().kts + 2.0f * float(d), 0.0f, 34.0f);
        });
        break;
    case ScKind::PtBoats:
        value("Boats", fmt("%d", it.count), [this, me](int d) { touch(); me().count = std::clamp(me().count + d, 1, 12); });
        break;
    case ScKind::Flight:
        value("Aircraft", aircraftDef(it.type).name, [this, me](int d) { touch(); me().type = cycleType(me().type, d, me().side); });
        value("How many", fmt("%d", it.count), [this, me](int d) { touch(); me().count = std::clamp(me().count + d, 1, 12); });
        value("Job", flightJobName(it.job), [this, me](int d) { touch(); me().job = cycle(me().job, d, int(FlightJob::COUNT)); });
        value("Altitude", fmt("%d m", int(it.pos.y)), [this, me](int d) { touch(); me().pos.y = std::clamp(me().pos.y + 250.0f * float(d), 250.0f, 8000.0f); });
        value("Pilots", fmt("%s (%d%%)", it.skill < 0.35f ? "green" : it.skill < 0.65f ? "average" : it.skill < 0.85f ? "veteran" : "aces", int(std::lround(it.skill * 100))),
              [this, me](int d) { touch(); me().skill = std::clamp(me().skill + 0.1f * float(d), 0.2f, 1.0f); });
        if (it.job == FlightJob::Strike || it.job == FlightJob::Ground)
            value("Target", it.hasTarget ? std::string("Marked (drag the X)") : std::string("The nearest"), [this, me](int) {
                touch(); ScItem& x = me();
                x.hasTarget = !x.hasTarget;
                if (x.hasTarget && x.target.x == 0 && x.target.z == 0) {
                    const V3 f{std::cos(x.heading), 0, std::sin(x.heading)};
                    x.target = x.pos + f * 20000.0f; x.target.y = 0;
                }
            });
        textRow("Call sign", &it.name, 24);
        break;
    case ScKind::Ground:
        value("Unit", unitDef(it.unit).name, [this, me](int d) { touch(); me().unit = cycleSide(me().unit, d, int(UnitType::COUNT), me().side, unitSide); });
        value(unitDef(it.unit).infantry ? "Squads" : "How many", fmt("%d", it.count), [this, me](int d) { touch(); me().count = std::clamp(me().count + d, 1, 20); });
        break;
    case ScKind::Island:
        textRow("Name", &it.name, 32);
        value("Size", fmt("%.1f km across", it.size * 2 / 1000), [this, me](int d) { touch(); me().size = std::clamp(me().size + 500.0f * float(d), 1500.0f, 8000.0f); terrainDirty_ = true; });
        value("Kind", it.style == 1 ? "Coral atoll island" : "Volcanic, jungle", [this, me](int) { touch(); me().style = me().style == 1 ? 0 : 1; terrainDirty_ = true; });
        value("Airfield", onOff(it.airfield), [this, me](int) { touch(); me().airfield = !me().airfield; terrainDirty_ = true; });
        value("Garrison", it.garrison > 0 ? fmt("%d infantry", it.garrison) : std::string("None"), [this, me](int d) { touch(); me().garrison = std::clamp(me().garrison + 8 * d, 0, 96); });
        break;
    default: break;
    }
    header("");
    action("Duplicate  (Ctrl+D)", [this] { duplicateSelected(); });
    action("Delete  (Del)", [this] { deleteSelected(); });
    return r;
}

void Editor::finishText(bool keep) {
    if (!editing_) return;
    std::vector<Row> r = rows();
    if (keep && editRow_ >= 0 && editRow_ < int(r.size()) && r[size_t(editRow_)].kind == Row::Text) r[size_t(editRow_)].set(editBuf_);
    editing_ = false; editRow_ = -1;
}

// ---------------- input ----------------
void Editor::keys(const EditorInput& in) {
    if (editing_) {
        for (char32_t c : in.text) {
            if (c < 32 || c == 127) continue;
            std::vector<Row> r = rows();
            const size_t maxLen = editRow_ >= 0 && editRow_ < int(r.size()) ? r[size_t(editRow_)].maxLen : 60;
            if (editBuf_.size() >= maxLen) continue;
            if (c < 0x80) editBuf_ += char(c);
            else if (c < 0x800) { editBuf_ += char(0xC0 | (c >> 6)); editBuf_ += char(0x80 | (c & 0x3F)); }
            else if (c < 0x10000) { editBuf_ += char(0xE0 | (c >> 12)); editBuf_ += char(0x80 | ((c >> 6) & 0x3F)); editBuf_ += char(0x80 | (c & 0x3F)); }
        }
        for (EdKey k : in.keys) {
            if (k == EdKey::Backspace && !editBuf_.empty()) {
                do editBuf_.pop_back(); while (!editBuf_.empty() && (uint8_t(editBuf_.back()) & 0xC0) == 0x80);
                if (!editBuf_.empty() && (uint8_t(editBuf_.back()) & 0xC0) == 0xC0) editBuf_.pop_back();
            }
            if (k == EdKey::Enter) { finishText(true); return; }
            if (k == EdKey::Escape) { finishText(false); return; }
        }
        return;
    }
    std::vector<Row> r = rows();
    auto selectable = [&](int i) { return i >= 0 && i < int(r.size()) && r[size_t(i)].kind != Row::Header; };
    if (!selectable(rowSel_)) {
        int k = 0;
        while (k < int(r.size()) && !selectable(k)) ++k;
        rowSel_ = k;
    }
    for (EdKey k : in.keys) {
        if (in.ctrl) {
            if (k == EdKey::S) save();
            else if (k == EdKey::Z) undo();
            else if (k == EdKey::D) duplicateSelected();
            continue;
        }
        switch (k) {
        case EdKey::Up: for (int i = rowSel_ - 1; i >= 0; --i) if (selectable(i)) { rowSel_ = i; break; } break;
        case EdKey::Down: for (int i = rowSel_ + 1; i < int(r.size()); ++i) if (selectable(i)) { rowSel_ = i; break; } break;
        case EdKey::Left:
        case EdKey::Right:
            if (selectable(rowSel_) && r[size_t(rowSel_)].kind == Row::Value) r[size_t(rowSel_)].step(k == EdKey::Left ? -1 : 1);
            break;
        case EdKey::Enter:
            if (selectable(rowSel_)) {
                Row& row = r[size_t(rowSel_)];
                if (row.kind == Row::Text) { editing_ = true; editRow_ = rowSel_; editBuf_ = row.get(); }
                else if (row.kind == Row::Action) row.act();
                else if (row.kind == Row::Value) row.step(1);
            }
            return;   // the rows may have changed
        case EdKey::Delete: deleteSelected(); return;
        case EdKey::Tab:
            if (!sc_.items.empty()) { sel_ = (sel_ + 1) % int(sc_.items.size()); rowSel_ = 0; rowScroll_ = 0; }
            return;
        case EdKey::F5: wantPlay = true; return;
        case EdKey::PageUp: scale_ *= 1.5f; img1Valid_ = false; settle_ = 0; break;
        case EdKey::PageDown: scale_ /= 1.5f; img1Valid_ = false; settle_ = 0; break;
        case EdKey::Escape:
            if (tool_ != 0) tool_ = 0;
            else if (sel_ >= 0) { sel_ = -1; rowSel_ = 0; rowScroll_ = 0; }
            else if (dirty_ && !exitArmed_) { exitArmed_ = true; note("Unsaved changes: Esc again to leave without saving, Ctrl+S to save"); }
            else wantExit = true;
            return;
        default: break;
        }
    }
    if (in.ctrl) return;
    for (char32_t c : in.text) {
        if (c >= '1' && c <= '8') { tool_ = int(c - '0'); note(std::string("Click the chart to place: ") + toolName(tool_) + (tool_ < 8 ? std::string(" (") + sideName(newSide_) + ")" : std::string())); }
        else if (c == '0') tool_ = 0;
        else if (c == 'q' || c == 'Q') rotateSelected(-deg(15));
        else if (c == 'e' || c == 'E') rotateSelected(deg(15));
        else if (c == 'x' || c == 'X') { newSide_ = newSide_ == Nation::USN ? Nation::IJN : Nation::USN; note(std::string("New things: ") + sideName(newSide_)); }
        else if (c == 'f' || c == 'F') fit();
        else if (c == '+' || c == '=') { scale_ *= 1.25f; img1Valid_ = false; settle_ = 0; }
        else if (c == '-') { scale_ /= 1.25f; img1Valid_ = false; settle_ = 0; }
    }
}

void Editor::mouse(const EditorInput& in, float dt) {
    (void)dt;
    const bool lPress = in.left && !prevLeft_, lRel = !in.left && prevLeft_;
    const bool rPress = (in.right && !prevRight_) || (in.middle && !prevMiddle_);
    const float px = in.mx, py = in.my;
    const bool overMap = px >= mapX0_ && px < mapX1_ && py >= mapY0_ && py < mapY1_;
    // zoom about the pointer
    if (overMap && in.wheel != 0) {
        const float x = wx(py), z = wz(px);
        const float half = mapDef(sc_.map).half;
        const float minS = std::min(mapX1_ - mapX0_, mapY1_ - mapY0_) / (6.0f * half);
        scale_ = std::clamp(scale_ * std::pow(1.2f, in.wheel), minS, 0.5f);
        viewX_ = x + (py - mapCy_) / scale_; viewZ_ = z - (px - mapCx_) / scale_;
        settle_ = 0;
    }
    // pan with the right or middle button
    if (rPress && overMap) { panning_ = true; lastX_ = px; lastY_ = py; }
    if (panning_) {
        if (!(in.right || in.middle || in.left)) panning_ = false;
        else {
            viewZ_ -= (px - lastX_) / scale_; viewX_ += (py - lastY_) / scale_;
            if (px != lastX_ || py != lastY_) settle_ = 0;
            lastX_ = px; lastY_ = py;
        }
    }
    if (lPress) {
        pressX_ = px; pressY_ = py; moved_ = false;
        if (overMap) {
            if (editing_) finishText(true);
            const Hit h = hitTest(px, py);
            startSel_ = false;
            if (tool_ >= 1 && tool_ <= 8) {
                const int was = tool_;
                place(tool_, wx(py), wz(px));
                if (!in.shift) tool_ = 0;
                if (was == 8) { sel_ = -1; startSel_ = true; }
            } else if (h.item >= 0 || h.what == 2) {
                if (h.what == 2) { sel_ = -1; startSel_ = true; }
                else if (h.item != sel_) { sel_ = h.item; rowSel_ = 0; rowScroll_ = 0; }
                drag_ = h; dragging_ = true; lastX_ = px; lastY_ = py;
                dirtyBefore_ = dirty_;
                touch();   // one undo step for the whole drag (taken back if nothing moves)
            } else {
                sel_ = -1; rowSel_ = 0; rowScroll_ = 0;
                panning_ = true; lastX_ = px; lastY_ = py;
            }
        } else if (px < mapX0_) {
            // the palette
            const float y0 = kTopH + 64;
            const int idx = int((py - y0) / 30.0f);
            if (py >= y0 && idx >= 0 && idx <= 8) { tool_ = idx; if (idx) note(std::string("Click the chart to place: ") + toolName(idx)); }
            const float by = H_ - kBotH - 4 * 30.0f - 8;
            if (py >= kTopH + 34 && py < kTopH + 60) { newSide_ = newSide_ == Nation::USN ? Nation::IJN : Nation::USN; }
            if (py >= by) {
                const int b = int((py - by) / 30.0f);
                if (b == 0) save();
                else if (b == 1) wantPlay = true;
                else if (b == 2) undo();
                else if (b == 3) { if (dirty_ && !exitArmed_) { exitArmed_ = true; note("Unsaved changes: click again to leave without saving"); } else wantExit = true; }
            }
        } else if (px >= mapX1_) {
            // the panel: pick a row; the left or right part of its value steps it
            std::vector<Row> r = rows();
            const int idx = int((py - (kTopH + 12)) / kRowH) + rowScroll_;
            if (idx >= 0 && idx < int(r.size()) && r[size_t(idx)].kind != Row::Header) {
                if (editing_ && idx != editRow_) finishText(true);
                rowSel_ = idx;
                Row& row = r[size_t(idx)];
                const float vx0 = mapX1_ + kPanW * 0.45f, vmid = (vx0 + W_ - 12) * 0.5f;
                if (row.kind == Row::Value && px >= vx0) row.step(px < vmid ? -1 : 1);
                else if (row.kind == Row::Text && !editing_) { editing_ = true; editRow_ = idx; editBuf_ = row.get(); }
                else if (row.kind == Row::Action) row.act();
            }
        }
    }
    if (dragging_) {
        if (in.left) {
            if (std::hypot(px - pressX_, py - pressY_) > 3) moved_ = true;
            if (moved_ && (px != lastX_ || py != lastY_)) {
                const float dx = -(py - lastY_) / scale_, dz = (px - lastX_) / scale_;
                if (drag_.what == 2) { sc_.startPos.x += dx; sc_.startPos.z += dz; }
                else if (drag_.item >= 0 && drag_.item < int(sc_.items.size())) {
                    ScItem& it = sc_.items[size_t(drag_.item)];
                    if (drag_.what == 1) { it.target.x += dx; it.target.z += dz; }
                    else {
                        it.pos.x += dx; it.pos.z += dz;
                        if (it.hasTarget && in.shift) { it.target.x += dx; it.target.z += dz; }
                    }
                }
                lastX_ = px; lastY_ = py;
            }
        }
        if (lRel || !in.left) {
            dragging_ = false;
            if (!moved_) {   // a click: nothing changed
                if (!undo_.empty()) undo_.pop_back();
                dirty_ = dirtyBefore_;
            } else if (drag_.item >= 0 && drag_.item < int(sc_.items.size()) && sc_.items[size_t(drag_.item)].kind == ScKind::Island) {
                terrainDirty_ = true;
            }
        }
    }
    prevLeft_ = in.left; prevRight_ = in.right; prevMiddle_ = in.middle;
}

void Editor::update(const EditorInput& in, float dt, float screenW, float screenH) {
    time_ += dt;
    W_ = std::max(640.0f, screenW); H_ = std::max(400.0f, screenH);
    layout();
    mx_ = in.mx; my_ = in.my;
    if (!fitted_) { fit(); fitted_ = true; }
    if (terrainDirty_ && !dragging_) rebuildTerrain();
    keys(in);
    mouse(in, dt);
    if (terrainDirty_ && !dragging_) rebuildTerrain();
    if (msgTime_ > 0) msgTime_ -= dt;
    // the sharp chart: once the view has been still a moment, where the whole-map image is coarser than the screen
    settle_ += dt;
    const float mpp0 = 2 * img0Half_ / 1024.0f;
    if (settle_ > 0.25f && !img1Valid_ && 1.0f / scale_ < mpp0 * 0.8f && !dragging_) {
        const float mapW = mapX1_ - mapX0_, mapH = mapY1_ - mapY0_;
        float mpp = 1.0f / scale_;
        int w = int(mapW), h = int(mapH);
        while (w * h > 520000) { w /= 2; h /= 2; mpp *= 2; }   // a coarser image of a big window, quickly
        img1X_ = viewX_ + (mapCy_ - mapY0_) / scale_;   // the top edge (north)
        img1Z_ = viewZ_ - (mapCx_ - mapX0_) / scale_;   // the left edge (west)
        img1Mpp_ = mpp; img1W_ = w; img1H_ = h;
        renderChart(images_[1], w, h, img1X_, img1Z_, mpp);
        img1Valid_ = true;
    }
    if (img1Valid_ && 1.0f / scale_ >= mpp0 * 0.8f) img1Valid_ = false;
    // keep the selected panel row in view
    const int visible = int((mapY1_ - mapY0_ - 24) / kRowH);
    if (rowSel_ < rowScroll_) rowScroll_ = rowSel_;
    if (rowSel_ >= rowScroll_ + visible) rowScroll_ = rowSel_ - visible + 1;
    drawAll();
}

// ---------------- drawing ----------------
void Editor::rect(float x, float y, float w, float h, uint32_t c) { DrawCmd d; d.kind = DrawCmd::Rect; d.x = x; d.y = y; d.w = w; d.h = h; d.rgba = c; cmds_.push_back(std::move(d)); }
void Editor::rectLine(float x, float y, float w, float h, float t, uint32_t c) { DrawCmd d; d.kind = DrawCmd::RectLine; d.x = x; d.y = y; d.w = w; d.h = h; d.width = t; d.rgba = c; cmds_.push_back(std::move(d)); }
void Editor::line(float x0, float y0, float x1, float y1, float t, uint32_t c) { DrawCmd d; d.kind = DrawCmd::Line; d.x = x0; d.y = y0; d.w = x1; d.h = y1; d.width = t; d.rgba = c; cmds_.push_back(std::move(d)); }
void Editor::disc(float x, float y, float r, uint32_t c) { DrawCmd d; d.kind = DrawCmd::Disc; d.x = x; d.y = y; d.w = r; d.rgba = c; cmds_.push_back(std::move(d)); }
void Editor::ring(float x, float y, float r, float t, uint32_t c) { DrawCmd d; d.kind = DrawCmd::Ring; d.x = x; d.y = y; d.w = r; d.width = t; d.rgba = c; cmds_.push_back(std::move(d)); }
void Editor::tri(float x0, float y0, float x1, float y1, float x2, float y2, uint32_t c) {
    DrawCmd d; d.kind = DrawCmd::Tri; d.x = x0; d.y = y0; d.w = x1; d.h = y1; d.x2 = x2; d.y2 = y2; d.rgba = c; cmds_.push_back(std::move(d));
}
void Editor::text(const std::string& s, float x, float y, float size, uint32_t c) {
    if (s.empty()) return;
    DrawCmd d; d.kind = DrawCmd::Text; d.x = x; d.y = y; d.h = size; d.rgba = c; d.text = s; cmds_.push_back(std::move(d));
}
void Editor::shadow(const std::string& s, float x, float y, float size, uint32_t c) {
    text(s, x + 1, y + 1, size, edColor(0, 0, 0, int((c & 0xff) * 0.8f)));
    text(s, x, y, size, c);
}

void Editor::drawAll() {
    cmds_.clear();
    drawChart();
    drawItems();
    drawPalette();
    drawPanel();
    drawBars();
}

void Editor::drawChart() {
    rect(mapX0_, mapY0_, mapX1_ - mapX0_, mapY1_ - mapY0_, edColor(23, 66, 115));
    // an image clipped to the chart's window: world rectangle (top x, left z, metres per pixel, size) to screen
    auto image = [&](int id, float xTop, float zLeft, float mpp, int w, int h) {
        float x0 = sx(zLeft), y0 = sy(xTop), x1 = sx(zLeft + mpp * float(w)), y1 = sy(xTop - mpp * float(h));
        float u0 = 0, v0 = 0, u1 = 1, v1 = 1;
        if (x1 <= mapX0_ || x0 >= mapX1_ || y1 <= mapY0_ || y0 >= mapY1_) return;
        auto clipLo = [](float& a, float& b, float& ua, float ub, float lo) { if (a < lo) { ua += (ub - ua) * (lo - a) / (b - a); a = lo; } };
        auto clipHi = [](float& a, float& b, float ua, float& ub, float hi) { if (b > hi) { ub -= (ub - ua) * (b - hi) / (b - a); b = hi; } };
        clipLo(x0, x1, u0, u1, mapX0_); clipHi(x0, x1, u0, u1, mapX1_);
        clipLo(y0, y1, v0, v1, mapY0_); clipHi(y0, y1, v0, v1, mapY1_);
        DrawCmd d; d.kind = DrawCmd::Image; d.image = id; d.x = x0; d.y = y0; d.w = x1 - x0; d.h = y1 - y0;
        d.u0 = u0; d.v0 = v0; d.u1 = u1; d.v1 = v1; cmds_.push_back(std::move(d));
    };
    image(0, img0Half_, -img0Half_, 2 * img0Half_ / 1024.0f, 1024, 1024);
    if (img1Valid_) image(1, img1X_, img1Z_, img1Mpp_, img1W_, img1H_);

    // the grid: lines every 1, 5, 10, 20 or 50 km, whichever is 60 px or more apart
    float step = 1000;
    for (float s : {1000.0f, 5000.0f, 10000.0f, 20000.0f, 50000.0f}) { step = s; if (s * scale_ >= 60) break; }
    const float xa = wx(mapY1_), xb = wx(mapY0_), za = wz(mapX0_), zb = wz(mapX1_);
    for (float x = std::ceil(xa / step) * step; x <= xb; x += step) {
        const float y = sy(x);
        line(mapX0_, y, mapX1_, y, 1, edColor(255, 255, 255, std::fabs(x) < 1 ? 70 : 28));
        text(fmt("%+.0f km", x / 1000), mapX0_ + 4, y + 2, 10, edColor(220, 230, 240, 120));
    }
    for (float z = std::ceil(za / step) * step; z <= zb; z += step) {
        const float x = sx(z);
        line(x, mapY0_, x, mapY1_, 1, edColor(255, 255, 255, std::fabs(z) < 1 ? 70 : 28));
    }
    // the map's own places: island names, airfields, the anchorages, where the carriers usually stand
    const MapDef& md = mapDef(sc_.map);
    for (const MapIsland& mi : md.islands) {
        const float px = sx(mi.spec.center.z), py = sy(mi.spec.center.x);
        if (px < mapX0_ || px > mapX1_ || py < mapY0_ || py > mapY1_ || mi.spec.name.empty()) continue;
        const float tw = textW(mi.spec.name, 12);
        shadow(mi.spec.name, px - tw * 0.5f, py - 6, 12, edColor(255, 250, 230, 220));
        if (mi.field && scale_ > 0.002f) {
            for (const FieldSpec& f : mi.spec.fields) {
                if (!f.main) continue;
                const float fx = sx(f.c.z), fy = sy(f.c.x);
                const float fw = textW(mi.field, 10);
                shadow(mi.field, fx - fw * 0.5f, fy + 8, 10, edColor(255, 240, 200, 200));
                break;
            }
        }
    }
    for (const Island& isl : world_.islands)
        for (const Runway& rw : isl.runways)
            line(sx(rw.a.z), sy(rw.a.x), sx(rw.b.z), sy(rw.b.x), std::max(2.0f, rw.halfWidth * 2 * scale_), edColor(240, 236, 222, 230));
    for (int s = 0; s < 2; ++s) {
        const float px = sx(md.station[s].z), py = sy(md.station[s].x);
        ring(px, py, 16, 1, sideColor(Nation(s), 90));
        const std::string l = s == 0 ? "US carrier station" : "Japanese carrier station";
        text(l, px - textW(l, 10) * 0.5f, py + 18, 10, sideColor(Nation(s), 140));
        if (sc_.anchored)
            for (const AnchoredShip& a : md.anchored[s]) {
                const float ax = sx(a.pos.z), ay = sy(a.pos.x);
                const float fx = std::sin(a.heading), fy = -std::cos(a.heading);
                line(ax - fx * 5, ay - fy * 5, ax + fx * 5, ay + fy * 5, 3, sideColor(Nation(s), 200));
                if (scale_ > 0.02f) text(a.name, ax + 6, ay - 5, 9, edColor(230, 230, 220, 180));
            }
    }
    if (md.invasion >= 0 && md.islands[size_t(md.invasion)].spec.hasBeach) {
        const IslandSpec& sp = md.islands[size_t(md.invasion)].spec;
        const float bx = sx(sp.beach.z), by = sy(sp.beach.x);
        rectLine(bx - 5, by - 5, 10, 10, 1.5f, edColor(255, 220, 120, 200));
        text("Invasion beach", bx + 8, by - 5, 10, edColor(255, 220, 120, 200));
    }
    // north arrow and scale
    const float nx = mapX1_ - 26, ny = mapY0_ + 30;
    tri(nx, ny - 16, nx - 7, ny + 4, nx + 7, ny + 4, edColor(240, 240, 230, 220));
    text("N", nx - 4, ny + 6, 12, edColor(240, 240, 230, 220));
    float barM = step;
    while (barM * scale_ > 220) barM /= 2;
    const float bx = mapX0_ + 14, by = mapY1_ - 16, bw = barM * scale_;
    rect(bx, by, bw, 4, edColor(240, 240, 230, 220));
    text(barM >= 1000 ? fmt("%g km", barM / 1000) : fmt("%g m", barM), bx + bw + 6, by - 5, 10, edColor(240, 240, 230, 220));
}

void Editor::drawItems() {
    auto inMap = [&](float x, float y) { return x > mapX0_ - 40 && x < mapX1_ + 40 && y > mapY0_ - 40 && y < mapY1_ + 40; };
    // the player's start
    {
        const Nation side = sc_.side();
        if (sc_.start != StartKind::Deck) {
            const float px = sx(sc_.startPos.z), py = sy(sc_.startPos.x);
            const float fx = std::sin(sc_.startHeading), fy = -std::cos(sc_.startHeading);
            if (inMap(px, py)) {
                disc(px, py, 9, edColor(255, 220, 90, 230));
                line(px, py, px + fx * 22, py + fy * 22, 2, edColor(255, 220, 90, 230));
                shadow(sc_.start == StartKind::Air ? fmt("You, %d m", int(sc_.startPos.y)) : std::string("You: the nearest runway"),
                       px + 12, py - 6, 11, edColor(255, 230, 140));
            }
        }
        (void)side;
    }
    for (size_t i = 0; i < sc_.items.size(); ++i) {
        const ScItem& it = sc_.items[i];
        const float px = sx(it.pos.z), py = sy(it.pos.x);
        const bool selected = int(i) == sel_;
        const uint32_t c = sideColor(it.side), ink = edColor(240, 240, 232);
        const float fx = std::sin(it.heading), fy = -std::cos(it.heading), rx = -fy, ry = fx;
        if (it.kind == ScKind::Flight && it.hasTarget && (it.job == FlightJob::Strike || it.job == FlightJob::Ground)) {
            const float tx = sx(it.target.z), ty = sy(it.target.x);
            const float L = std::hypot(tx - px, ty - py);
            for (float s = 0; s < L; s += 12) {
                const float a = s / L, b = std::min(1.0f, (s + 6) / L);
                line(px + (tx - px) * a, py + (ty - py) * a, px + (tx - px) * b, py + (ty - py) * b, 1.5f, (c & 0xffffff00u) | 170);
            }
            line(tx - 7, ty - 7, tx + 7, ty + 7, 2.5f, c);
            line(tx - 7, ty + 7, tx + 7, ty - 7, 2.5f, c);
        }
        if (!inMap(px, py)) continue;
        std::string label;
        switch (it.kind) {
        case ScKind::Carrier:
            tri(px + fx * 14, py + fy * 14, px - fx * 10 + rx * 6, py - fy * 10 + ry * 6, px - fx * 10 - rx * 6, py - fy * 10 - ry * 6, c);
            ring(px, py, 16, 1.5f, c);
            label = it.side == Nation::USN ? "US carriers" : "Japanese carriers";
            break;
        case ScKind::Surface:
            tri(px + fx * 12, py + fy * 12, px + rx * 8, py + ry * 8, px - rx * 8, py - ry * 8, c);
            tri(px - fx * 12, py - fy * 12, px - rx * 8, py - ry * 8, px + rx * 8, py + ry * 8, c);
            label = it.battleship ? "Battle force" : "Surface force";
            break;
        case ScKind::Ship:
            tri(px + fx * 11, py + fy * 11, px - fx * 8 + rx * 4, py - fy * 8 + ry * 4, px - fx * 8 - rx * 4, py - fy * 8 - ry * 4, c);
            label = it.name.empty() ? std::string(shipClassDef(it.cls).className) + " " + shipClassDef(it.cls).code : it.name;
            if (it.kts <= 0) label += " (anchored)";
            break;
        case ScKind::PtBoats:
            for (int k = 0; k < std::min(it.count, 6); ++k) disc(px + float(k % 3 - 1) * 7, py + float(k / 3) * 7 - 3, 2.5f, c);
            label = fmt("%d PT boats", it.count);
            break;
        case ScKind::Flight: {
            // a little aircraft: wings across, fuselage along the heading
            line(px - fx * 9, py - fy * 9, px + fx * 10, py + fy * 10, 3, c);
            line(px + rx * 10 + fx * 2, py + ry * 10 + fy * 2, px - rx * 10 + fx * 2, py - ry * 10 + fy * 2, 3, c);
            line(px + rx * 4 - fx * 8, py + ry * 4 - fy * 8, px - rx * 4 - fx * 8, py - ry * 4 - fy * 8, 2, c);
            const AircraftDef& d = aircraftDef(it.type);
            label = fmt("%d %s, %s", it.count, d.nickname && *d.nickname ? d.nickname : d.name, flightJobName(it.job));
            break;
        }
        case ScKind::Ground:
            rect(px - 6, py - 6, 12, 12, c);
            rectLine(px - 6, py - 6, 12, 12, 1, edColor(0, 0, 0, 160));
            label = fmt("%d %s", it.count, unitDef(it.unit).name);
            break;
        case ScKind::Island: {
            const float hs = std::max(6.0f, it.size * scale_);
            rectLine(px - hs, py - hs, hs * 2, hs * 2, 1.5f, (c & 0xffffff00u) | 200);
            label = it.name.empty() ? std::string("Island") : it.name;
            break;
        }
        default: break;
        }
        if (selected) ring(px, py, 20 + 2 * std::sin(time_ * 5), 2, kHi);
        if (scale_ > 0.0006f || selected) shadow(label, px + 18, py - 6, 11, selected ? kHi : ink);
    }
}

void Editor::drawPalette() {
    rect(0, kTopH, kPalW, H_ - kTopH - kBotH, kPanel);
    shadow("PLACE", 14, kTopH + 10, 11, kDim);
    // the side new things belong to
    rect(10, kTopH + 34, kPalW - 20, 24, sideColor(newSide_, 60));
    shadow(std::string("New: ") + sideName(newSide_) + "  (X)", 18, kTopH + 39, 12, sideColor(newSide_));
    const float y0 = kTopH + 64;
    for (int t = 0; t <= 8; ++t) {
        const float y = y0 + float(t) * 30;
        if (t == tool_) rect(6, y, kPalW - 12, 26, edColor(255, 214, 120, 60));
        if (t > 0) shadow(fmt("%d", t), 16, y + 6, 12, kDim);
        shadow(toolName(t), 36, y + 6, 13, t == tool_ ? kHi : kInk);
    }
    const char* buttons[4] = {"Save  (Ctrl+S)", "Fly it  (F5)", "Undo  (Ctrl+Z)", "Back to the menu"};
    const float by = H_ - kBotH - 4 * 30.0f - 8;
    for (int b = 0; b < 4; ++b) {
        const float y = by + float(b) * 30;
        const bool hover = mx_ < kPalW && my_ >= y && my_ < y + 26;
        rect(8, y, kPalW - 16, 26, hover ? edColor(255, 255, 255, 40) : edColor(255, 255, 255, 18));
        shadow(buttons[b], 18, y + 6, 12, b == 1 ? edColor(150, 235, 160) : kInk);
    }
}

void Editor::drawPanel() {
    const float x0 = mapX1_;
    rect(x0, kTopH, kPanW, H_ - kTopH - kBotH, kPanel);
    std::vector<Row> r = rows();
    const int visible = int((mapY1_ - mapY0_ - 24) / kRowH);
    float y = kTopH + 12;
    const float vx0 = x0 + kPanW * 0.45f, vx1 = W_ - 12;
    for (int i = rowScroll_; i < int(r.size()) && i < rowScroll_ + visible; ++i, y += kRowH) {
        const Row& row = r[size_t(i)];
        if (row.kind == Row::Header) { shadow(row.label, x0 + 14, y + 6, 11, kDim); continue; }
        const bool on = i == rowSel_;
        if (on) rect(x0 + 6, y, kPanW - 12, kRowH - 2, edColor(255, 214, 120, editing_ ? 30 : 55));
        if (row.kind == Row::Action) { shadow(row.label, x0 + 14, y + 5, 13, on ? kHi : edColor(160, 210, 255)); continue; }
        shadow(row.label, x0 + 14, y + 5, 12, on ? kHi : kDim);
        std::string v = row.value;
        if (editing_ && i == editRow_) v = editBuf_ + ((int(time_ * 2.5f) & 1) ? "|" : " ");
        // fit the value in its column (the end shows while typing)
        const float room = vx1 - vx0 - (row.kind == Row::Value ? 24 : 4);
        if (textW(v, 12) > room) {
            if (editing_ && i == editRow_) { while (v.size() > 1 && textW("..." + v, 12) > room) v.erase(0, 1); v = "..." + v; }
            else { while (v.size() > 1 && textW(v + "...", 12) > room) v.pop_back(); v += "..."; }
        }
        if (row.kind == Row::Value) {
            shadow("<", vx0, y + 5, 12, on ? kHi : edColor(120, 120, 112));
            shadow(">", vx1 - 8, y + 5, 12, on ? kHi : edColor(120, 120, 112));
            shadow(v, (vx0 + vx1) * 0.5f - textW(v, 12) * 0.5f, y + 5, 12, kInk);
        } else {
            shadow(v, vx0, y + 5, 12, editing_ && i == editRow_ ? kHi : kInk);
        }
    }
    if (rowScroll_ > 0) shadow("more above", W_ - 90, kTopH + 2, 9, kDim);
    if (rowScroll_ + visible < int(r.size())) shadow("more below", W_ - 90, mapY1_ - 12, 9, kDim);
}

void Editor::drawBars() {
    rect(0, 0, W_, kTopH, kBar);
    const MapDef& md = mapDef(sc_.map);
    shadow("SCENARIO EDITOR", 14, 9, 14, kHi);
    std::string t = sc_.name + "   -   " + md.name + ", " + md.when + (dirty_ ? "   (unsaved)" : "");
    shadow(t, 190, 10, 13, kInk);
    rect(0, H_ - kBotH, W_, kBotH, kBar);
    std::string hint;
    if (editing_) hint = "Type   Enter keep   Esc cancel";
    else if (tool_ >= 1) hint = std::string("Click the chart to place: ") + toolName(tool_) + "   (Shift: keep placing)   Esc stop";
    else if (sel_ >= 0) hint = "Drag to move   Q/E turn   Up/Down/Left/Right change   Del delete   Ctrl+D duplicate   Tab next   Esc deselect";
    else hint = "1-8 place   click to select   drag or right-drag to pan   wheel zoom   F fit   Tab select   Ctrl+S save   F5 fly   Esc menu";
    shadow(hint, 12, H_ - kBotH + 6, 11, kDim);
    if (msgTime_ > 0 && !msg_.empty()) {
        const float w = textW(msg_, 13) + 24;
        rect((mapX0_ + mapX1_) * 0.5f - w * 0.5f, mapY1_ - 46, w, 26, edColor(0, 0, 0, 190));
        shadow(msg_, (mapX0_ + mapX1_) * 0.5f - w * 0.5f + 12, mapY1_ - 40, 13, kHi);
    }
    // what the battle will be: warnings the player should see before flying it
    std::string warn;
    bool ownCv = false, enemy = false;
    for (const ScItem& it : sc_.items) {
        if (it.kind == ScKind::Carrier && it.side == sc_.side()) ownCv = true;
        if (it.side != sc_.side()) enemy = true;
    }
    if (sc_.start == StartKind::Deck && !ownCv) warn = "You start on a deck but your side has no carrier group: you will start in the air";
    else if (!enemy && !sc_.garrisons) warn = "There is no enemy in this battle";
    else if (sc_.goals.empty()) warn = "No goals: the flight never ends by itself";
    if (!warn.empty()) shadow(warn, mapX0_ + 12, mapY0_ + 8, 12, edColor(255, 180, 90));
}

}  // namespace fd
