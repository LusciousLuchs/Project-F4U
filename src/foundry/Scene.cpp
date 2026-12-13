#include "Scene.hpp"

#include "compat/raylib.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace rl = foundry::compat;

namespace fd {
using namespace pac;

namespace {

const char* kAcNodeNames[N_COUNT] = {
    "Prop", "PropDisc", "AileronL", "AileronR", "ElevatorL", "ElevatorR", "Rudder",
    "FlapInL", "FlapOutL", "FlapInR", "FlapOutR",
    "DiveBrakeInL", "DiveBrakeOutL", "DiveBrakeInR", "DiveBrakeOutR",
    "GearL", "GearR", "Hook", "Store", "Canopy", "CanopyFrame", "Crew", "GunnerGun", "TailWheel",
    "WingInL", "WingOutL", "WingInR", "WingOutR", "Fuselage", "FuselageAft", "StabL", "StabR", "Fin", "Engine"};
// the simulation part each node belongs to (hidden once it is shot away), -1 none
const int kAcNodePart[N_COUNT] = {
    P_PROP, P_PROP, P_AIL_L, P_AIL_R, P_ELEV_L, P_ELEV_R, P_RUDDER,
    P_WING_IN_L, P_WING_OUT_L, P_WING_IN_R, P_WING_OUT_R,
    P_WING_IN_L, P_WING_OUT_L, P_WING_IN_R, P_WING_OUT_R,
    P_GEAR_L, P_GEAR_R, P_HOOK, -1, -1, -1, -1, P_GUNNER, P_FUS_AFT,
    P_WING_IN_L, P_WING_OUT_L, P_WING_IN_R, P_WING_OUT_R, P_FUS_FWD, P_FUS_AFT, P_STAB_L, P_STAB_R, P_FIN, P_ENGINE};

const char* partNodeName(int p) {
    switch (p) {
    case P_WING_IN_L: return "WingInL"; case P_WING_OUT_L: return "WingOutL";
    case P_WING_IN_R: return "WingInR"; case P_WING_OUT_R: return "WingOutR";
    case P_FUS_AFT: return "FuselageAft"; case P_FUS_FWD: return "Fuselage"; case P_STAB_L: return "StabL"; case P_STAB_R: return "StabR";
    case P_FIN: return "Fin"; case P_AIL_L: return "AileronL"; case P_AIL_R: return "AileronR";
    case P_ELEV_L: return "ElevatorL"; case P_ELEV_R: return "ElevatorR"; case P_RUDDER: return "Rudder";
    case P_GEAR_L: return "GearL"; case P_GEAR_R: return "GearR"; case P_HOOK: return "Hook"; case P_PROP: return "Prop";
    case P_ENGINE: return "Engine";
    default: return nullptr;
    }
}

const V3 kSunDir = norm(V3{0.42f, 0.74f, -0.52f});   // toward the sun: high, from the north-west quarter
const Color kFog = rgba(168, 191, 217);
constexpr float kFogDensity = 0.00005f;               // per metre (exponential)

// Depth ranges: [0, 150) m, [150, 1500) m, [1500, ...) m from the eye, drawn far to near.
constexpr float kNearEnd = 150.0f, kMidEnd = 1500.0f;

// Sim frame (x north, y up, z east) to the engine's (y up, -z north), as in the Godot front end.
rl::Vector3 G(V3 v) { return {v.z, v.y, -v.x}; }
rl::Color C(const Color& c) {
    auto u = [](float v) { return (unsigned char)(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f); };
    return {u(c.r), u(c.g), u(c.b), u(c.a)};
}
// A body-frame pose (body x forward, y up, z right) at `p` relative to the eye: the Blender models face -Z.
rl::Matrix poseMatrix(const Quat& q, V3 p) {
    const rl::Vector3 X = G(q.rotate({0, 0, 1})), Y = G(q.rotate({0, 1, 0})), F = G(q.rotate({1, 0, 0})), T = G(p);
    rl::Matrix m{};
    m.m0 = X.x; m.m1 = X.y; m.m2 = X.z;
    m.m4 = Y.x; m.m5 = Y.y; m.m6 = Y.z;
    m.m8 = -F.x; m.m9 = -F.y; m.m10 = -F.z;
    m.m12 = T.x; m.m13 = T.y; m.m14 = T.z; m.m15 = 1;
    return m;
}
Color withA(Color c, float a) { c.a = clampf(a, 0, 1); return c; }
Color mixc(Color a, Color b, float t) { return a.lerp(b, clampf(t, 0, 1)); }
// Sprites are unlit, so the haze is applied here (alpha kept).
Color fogged(Color c, float dist) {
    const float f = 1 - std::exp(-dist * kFogDensity);
    Color o = c.lerp(kFog, f);
    o.a = c.a;
    return o;
}

float hash2(int x, int z) {
    uint32_t h = uint32_t(x) * 374761393u + uint32_t(z) * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return float((h ^ (h >> 16)) & 0xFFFFFF) / float(0xFFFFFF);
}

int rangeOf(float nearestDist) { return nearestDist < kNearEnd ? 0 : nearestDist < kMidEnd ? 1 : 2; }

}  // namespace

// ============================================================ models
bool Scene::load(const std::string& dir, std::string& error) {
    unload();
    std::string missing;
    for (int t = 0; t < int(Type::COUNT); ++t) {
        const std::string path = dir + "/" + typeKey(Type(t)) + ".glb";
        AcModel& a = ac_[t];
        a.m = rl::LoadNodeModel(path.c_str());
        if (!a.m) { missing += " " + path; continue; }
        for (int i = 0; i < N_COUNT; ++i) a.n[size_t(i)] = rl::FindModelNode(a.m, kAcNodeNames[i]);
        const rl::BoundingBox b = rl::GetNodeModelBoundingBox(a.m);
        a.radius = std::max(rl::Vector3Length(b.min), rl::Vector3Length(b.max));
    }
    for (int c = 0; c < int(ShipClass::COUNT); ++c) {
        const std::string path = dir + "/" + shipClassDef(ShipClass(c)).key + ".glb";
        ShipModel& s = ships_[c];
        s.m = rl::LoadNodeModel(path.c_str());
        if (!s.m) { missing += " " + path; continue; }
        for (int k = 0;; ++k) {
            char name[24]; std::snprintf(name, sizeof name, "Wire%d", k);
            const int n = rl::FindModelNode(s.m, name);
            if (n < 0) break;
            s.wires.push_back(n);
        }
        for (int k = 0;; ++k) {
            char name[24]; std::snprintf(name, sizeof name, "Turret%d", k);
            const int n = rl::FindModelNode(s.m, name);
            if (n < 0) break;
            s.turrets.push_back(n);
        }
        s.barrier = rl::FindModelNode(s.m, "Barrier");
    }
    loaded_ = true;
    if (!missing.empty()) { error = "cannot load:" + missing; return false; }
    return true;
}

void Scene::unload() {
    for (AcModel& a : ac_) { rl::UnloadNodeModel(a.m); a = AcModel{}; }
    for (ShipModel& s : ships_) { rl::UnloadNodeModel(s.m); s = ShipModel{}; }
    loaded_ = false;
}

void Scene::clear() { puffs_.clear(); emitTimer_.clear(); }

void Scene::poseAircraft(const Aircraft& a, bool fromCockpit) {
    AcModel& v = ac_[int(a.def->type)];
    rl::NodeModel* m = v.m;
    if (!m) return;
    rl::ResetNodeTransforms(m);
    auto node = [&](int i) { return v.n[size_t(i)]; };
    auto show = [&](int i, bool on) { if (node(i) >= 0) rl::SetNodeVisible(m, node(i), on); };
    auto turn = [&](int i, float ang) {
        if (node(i) >= 0) rl::SetNodeTransform(m, node(i), rl::MatrixMultiply(rl::MatrixRotateX(ang), rl::GetNodeRestTransform(m, node(i))));
    };
    // parts that are gone
    for (int i = 0; i < N_COUNT; ++i) {
        const int p = kAcNodePart[i];
        if (p >= 0 && a.def->parts[p].present) show(i, !a.parts[p].detached);
    }
    // control surfaces: jammed surfaces stay where they jammed, a cut cable lets the surface trail and flutter
    auto surf = [&](int part, int cable, int idx, float sign) {
        const PartState& cs = a.parts[part];
        float d = a.defl[idx] * sign;
        if (cable >= 0 && a.parts[cable].severed) d = 0.04f * std::sin(a.timeAlive * 7.3f + float(part));
        if (cs.jammed) d = cs.jamAngle;
        return d;
    };
    turn(N_AIL_L, surf(P_AIL_L, P_CABLE_AIL_L, 0, 1));
    turn(N_AIL_R, surf(P_AIL_R, P_CABLE_AIL_R, 0, -1));
    turn(N_ELEV_L, surf(P_ELEV_L, P_CABLE_ELEV, 1, -1));
    turn(N_ELEV_R, surf(P_ELEV_R, P_CABLE_ELEV, 1, -1));
    turn(N_RUDDER, -surf(P_RUDDER, P_CABLE_RUD, 2, -1));
    // flaps; the Dauntless' perforated split flaps open above and below the wing as dive brakes
    const bool sbd = a.def->type == Type::SBD;
    const float flap = sbd ? std::max(a.flapPos * 45.0f, a.diveBrakePos * 52.0f) * kDeg : a.flapPos * 50.0f * kDeg;
    for (int i : {N_FLAP_IN_L, N_FLAP_OUT_L, N_FLAP_IN_R, N_FLAP_OUT_R}) turn(i, flap);
    for (int i : {N_DB_IN_L, N_DB_OUT_L, N_DB_IN_R, N_DB_OUT_R}) turn(i, -a.diveBrakePos * 52.0f * kDeg);
    // gear: the Corsair's legs turn 90 degrees and fold aft into the wing, the others fold inboard
    const float gearRet = (1 - a.gearPos) * (a.def->type == Type::F4U ? 90.0f : 87.0f) * kDeg;
    if (!a.def->fixedGear) { turn(N_GEAR_L, gearRet); turn(N_GEAR_R, gearRet); }
    turn(N_HOOK, -(1 - a.hookPos) * 17.0f * kDeg);
    // propeller: blades below ~1,200 rpm, a translucent disc above
    const float rpmF = clampf((a.eng.rpm - 450) / 1200.0f, 0, 1);
    const bool spinning = a.eng.rpm > 450 && a.hasPart(P_PROP);
    turn(N_PROP, a.eng.propAngle);
    if (a.hasPart(P_PROP)) {
        show(N_PROP, !(spinning && (rpmF > 0.85f || (fromCockpit && rpmF > 0.5f))));
        show(N_PROPDISC, spinning && rpmF > 0.25f);
    }
    show(N_STORE, a.bombAboard);
    show(N_CANOPY, !fromCockpit);
    show(N_CANOPY_FRAME, !fromCockpit);
    show(N_CREW, !fromCockpit && !a.pilot.bailedOut);
    if (a.def->parts[P_GUNNER].present) {
        show(N_GUNNER_GUN, a.parts[P_GUNNER].health > 0);
        turn(N_GUNNER_GUN, std::sin(a.timeAlive * 0.7f) * 0.5f);
    }
    // holed, burnt and wrecked panels go dark
    static const int tinted[] = {N_WING_IN_L, N_WING_OUT_L, N_WING_IN_R, N_WING_OUT_R, N_FUS, N_FUS_AFT, N_STAB_L, N_STAB_R, N_FIN, N_ENGINE,
                                 N_AIL_L, N_AIL_R, N_ELEV_L, N_ELEV_R, N_RUDDER};
    for (int i : tinted) {
        const int p = kAcNodePart[i];
        if (node(i) < 0 || p < 0) continue;
        const PartState& ps = a.parts[p];
        float dark = std::min(0.45f, ps.holes * 2.5f);
        if (a.def->parts[p].kind == PartKind::Panel) dark += (1 - ps.spar) * 0.25f;
        for (const Tank& t : a.tanks) {
            if (t.fire <= 0) continue;
            if ((t.part == P_FUEL_L && p == P_WING_IN_L) || (t.part == P_FUEL_R && p == P_WING_IN_R) || (t.part == P_FUEL_FUS && p == P_FUS_FWD))
                dark += 0.3f + 0.3f * t.fire;
        }
        if (p == P_ENGINE) dark += a.eng.fire * 0.4f + (a.smokeOil ? 0.12f : 0);
        if (a.status == Status::Crashed || a.status == Status::Sunk || a.status == Status::Ditched) dark += 0.3f;
        if (a.wreck) dark += 0.55f;
        const int lvl = std::clamp(int(dark * 10 + 0.5f), 0, 7);
        const unsigned char k = (unsigned char)(255 * (1.0f - 0.1f * float(lvl)));   // the Godot overlay: 10% black per level
        if (lvl > 0) rl::SetNodeTint(m, node(i), {k, k, k, 255});
    }
}

// ============================================================ particles (render side)
void Scene::updateParticles(const World& w, float dt) {
    if (dt <= 0) return;
    for (Puff& p : puffs_) { p.age += dt; p.pos += p.vel * dt; }
    puffs_.erase(std::remove_if(puffs_.begin(), puffs_.end(), [](const Puff& p) { return p.age >= p.life; }), puffs_.end());
    if (emitTimer_.size() < w.aircraft.size()) emitTimer_.resize(w.aircraft.size(), 0);
    const V3 wind = w.wind;
    auto smoke = [&](V3 p, V3 v, float life, float s0, float s1, Color c0, Color c1, bool glow = false) {
        if (puffs_.size() > 7000) return;
        puffs_.push_back({p, v, 0, life, s0, s1, c0, c1, glow});
    };
    auto pc = [](const Aircraft& a, int p) { return center(a.def->parts[p].box); };
    for (size_t i = 0; i < w.aircraft.size(); ++i) {
        const Aircraft& a = *w.aircraft[i];
        if (a.status == Status::Sunk || a.pos.y < -5) continue;
        float& t = emitTimer_[i];
        t -= dt;
        if (t > 0) continue;
        t = 0.045f;
        const V3 drift = wind + V3{rng_.normal(), rng_.normal() + 0.5f, rng_.normal()} * 0.6f;
        const bool wreck = !a.alive();
        const float spdF = clampf(a.tas / 60.0f, 0.3f, 1.0f);
        for (const Tank& tk : a.tanks) {
            if (tk.fire <= 0 || a.parts[tk.part].detached) continue;
            const V3 wp = a.toWorld(pc(a, tk.part) + V3{-0.8f, 0, 0});
            smoke(wp, a.vel * 0.55f + drift, 0.35f, 1.2f + tk.fire, 2.2f + tk.fire * 2, rgba(255, 200, 80, 230), rgba(255, 90, 20, 0), true);
            smoke(wp - a.vel * 0.02f, drift, 9.0f * spdF + 2, 1.5f, 10.0f + tk.fire * 6, rgba(30, 28, 26, 210), rgba(70, 70, 70, 0));
        }
        if (a.eng.fire > 0) {
            const V3 wp = a.toWorld(pc(a, P_ENGINE) + V3{-0.6f, -0.3f, 0});
            smoke(wp, a.vel * 0.55f + drift, 0.3f, 1.0f, 2.0f, rgba(255, 190, 70, 220), rgba(255, 80, 20, 0), true);
            smoke(wp, drift, 8.0f, 1.4f, 9.0f, rgba(25, 24, 22, 200), rgba(60, 60, 60, 0));
        }
        if (a.smokeOil && !wreck) {
            const V3 wp = a.toWorld(pc(a, P_OILCOOLER) + V3{-0.5f, -0.2f, 0});
            smoke(wp, drift, 4.0f, 0.5f, 3.5f, rgba(44, 40, 36, 105), rgba(90, 88, 84, 0));
        }
        if (a.smokeEngine && !wreck) {
            const V3 wp = a.toWorld(pc(a, P_ENGINE) + V3{-0.7f, 0, 0});
            smoke(wp, drift, 4.0f, 0.7f, 4.0f, rgba(120, 118, 114, 130), rgba(160, 160, 160, 0));
        }
        for (int k = 0; k < 3; ++k) {
            if (!a.smokeFuel[k] || a.parts[a.tanks[k].part].detached || a.tanks[k].fuel <= 0) continue;
            const V3 c = pc(a, a.tanks[k].part);
            const V3 wp = a.toWorld(V3{a.def->shape.wingLE - a.def->shape.rootChord, c.y, c.z});
            smoke(wp, drift, 1.6f, 0.3f, 2.4f, rgba(235, 238, 240, 110), rgba(240, 240, 240, 0));
        }
        if (wreck && a.status != Status::Sunk && a.onFire() && a.pos.y < 30) {
            smoke(a.pos + V3{0, 1, 0}, V3{0, 2.5f, 0} + wind, 14.0f, 3.0f, 18.0f, rgba(28, 26, 24, 200), rgba(90, 90, 90, 0));
            smoke(a.pos + V3{0, 1, 0}, V3{0, 2, 0}, 0.5f, 2.0f, 3.5f, rgba(255, 180, 60, 220), rgba(255, 80, 20, 0), true);
        }
        if (!wreck && a.gLoad > 5.0f && a.altitude < 2500) {
            for (int sd = -1; sd <= 1; sd += 2) {
                const Shape& s = a.def->shape;
                const V3 wp = a.toWorld({s.leAt(float(sd) * s.semiSpan) - s.tipChord, s.wingYAt(s.semiSpan), float(sd) * s.semiSpan});
                smoke(wp, a.vel * 0.2f, 0.5f, 0.15f, 0.5f, rgba(245, 245, 250, 90), rgba(255, 255, 255, 0));
            }
        }
        if (!wreck && a.eng.running && a.status != Status::Flying && a.ctl.throttle > 0.8f) {
            const V3 wp = a.toWorld(pc(a, P_ENGINE) + V3{-0.4f, -0.4f, 0});
            smoke(wp, drift - a.forward() * 6.0f, 1.5f, 0.3f, 1.6f, rgba(90, 90, 92, 60), rgba(140, 140, 140, 0));
        }
    }
    for (const Debris& d : w.debris)
        if (d.burning) smoke(d.pos, wind, 3.5f, 0.8f, 5.0f, rgba(35, 32, 30, 180), rgba(70, 70, 70, 0));
    for (const Ship& s : w.ships) {
        for (const ShipFire& f : s.fires) {
            if (f.intensity <= 0 || rng_.uniform() > dt * 25.0f) continue;
            const V3 wp = s.toWorld(f.local);
            smoke(wp, s.velocity() + wind + V3{0, 6, 0}, 16.0f, 4.0f, 30.0f * f.intensity + 8, rgba(30, 28, 26, 200), rgba(95, 95, 95, 0));
            smoke(wp + V3{0, 2, 0}, s.velocity() + V3{0, 4, 0}, 0.7f, 3.0f, 5.0f * f.intensity + 2, rgba(255, 170, 60, 230), rgba(255, 70, 20, 0), true);
        }
        if ((s.side == Nation::IJN || !s.carrier) && rng_.uniform() < dt * 4.0f && s.speed > 2) {
            const V3 wp = s.carrier ? s.toWorld({8, s.deckY - 3, s.beam * 0.5f + 2}) : s.toWorld({s.length * 0.08f, s.deckY + 9, 0});
            smoke(wp, s.velocity() * 0.6f + wind + V3{0, 2, 0}, 10.0f, 3.0f, 14.0f, rgba(80, 80, 82, 70), rgba(130, 130, 135, 0));
        }
    }
}

// ============================================================ sprites
void Scene::addPuff(V3 world, float r, Color c, bool glow) {
    const V3 rel = world - O_;
    const float z = dot(rel, fwd_);
    if (z < -r) return;
    if (std::fabs(dot(rel, right_)) > (z + r) * tanHalf_ * aspect_ + r * 2 || std::fabs(dot(rel, up_)) > (z + r) * tanHalf_ + r * 2) return;
    (glow ? glow_ : alpha_).push_back({rel, V3{}, z, r, fogged(c, len(rel)), 0});
}
void Scene::addStreak(V3 a, V3 b, float width, Color c, bool glow) {
    const V3 ra = a - O_, rb = b - O_;
    const float z = std::max(dot(ra, fwd_), dot(rb, fwd_));
    if (z < 0) return;
    (glow ? glow_ : alpha_).push_back({ra, rb, z, width, fogged(c, len(ra)), 1});
}
void Scene::addColumn(V3 base, float h, float width, Color c) {
    const V3 rel = base - O_;
    if (dot(rel, fwd_) < -h - width) return;
    alpha_.push_back({rel, V3{0, h, 0}, std::max(dot(rel, fwd_), 0.0f), width, fogged(c, len(rel)), 2});
}

void Scene::clouds(float time) {
    // fair-weather cumulus on a hashed 5 km grid around the eye: every tile has the same clouds whenever it is seen
    const float tile = 5000.0f, base = 1350.0f;
    const int cx = int(std::floor(O_.x / tile)), cz = int(std::floor(O_.z / tile));
    for (int i = -6; i <= 6; ++i)
        for (int j = -6; j <= 6; ++j) {
            const int tx = cx + i, tz = cz + j;
            if (hash2(tx, tz) > 0.55f) continue;
            const V3 c0{(float(tx) + 0.2f + 0.6f * hash2(tz * 7 + 1, tx * 3 + 2)) * tile, base + 250 * hash2(tx + 11, tz - 5),
                        (float(tz) + 0.2f + 0.6f * hash2(tx * 5 - 3, tz * 9 + 4)) * tile};
            const V3 drift = V3{-4.1f, 0, 0.3f} * time;
            const int n = 7 + int(hash2(tx - 9, tz + 13) * 9);
            const float size = 220 + 260 * hash2(tz, tx);
            for (int k = 0; k < n; ++k) {
                const float a = hash2(tx * 31 + k, tz * 17 - k), b = hash2(tx * 13 - k * 7, tz * 29 + k * 3), h = hash2(k * 11 + tx, k * 5 - tz);
                const V3 off{(a - 0.5f) * size * 2.6f, h * size * 0.9f, (b - 0.5f) * size * 2.6f};
                const float r = size * (0.55f + 0.5f * (1 - std::fabs(a - 0.5f) * 2) * (0.6f + 0.4f * h));
                const V3 p = c0 + off + drift;
                const float d = len(p - O_);
                if (d < r) inCloud_ = std::max(inCloud_, 1 - d / r);
                const float shade = 0.80f + 0.2f * h;
                addPuff(p, r, Color(shade, shade, std::min(1.0f, shade + 0.03f), 0.62f), false);
            }
        }
}

void Scene::gatherSprites(const World& w, float time) {
    clouds(time);
    for (const Puff& p : puffs_) {
        const float t = p.age / p.life;
        addPuff(p.pos, lerpf(p.size0, p.size1, std::sqrt(t)), mixc(p.c0, p.c1, t), p.glow);
    }
    for (const Ship& s : w.ships)   // the IJN carriers' deck landing lights
        if (s.side == Nation::IJN && s.carrier && len(s.pos - O_) < 8000)
            for (const LandingLight& L : s.landingLights)
                addPuff(s.toWorld(L.local), 0.9f, L.red ? Color(1.0f, 0.25f, 0.15f, 0.9f) : Color(0.3f, 1.0f, 0.4f, 0.9f), true);
    for (const Effect& e : w.effects) {
        const float t = clampf(e.age / std::max(e.life, 1e-3f), 0, 1);
        switch (e.kind) {
        case FxKind::Flak: {
            const float grow = std::sqrt(std::min(1.0f, e.age / 0.4f));
            if (e.age < 0.12f) addPuff(e.pos, e.size * 0.6f, rgba(255, 200, 120), true);
            addPuff(e.pos + w.wind * e.age, e.size * (0.4f + 0.8f * grow) + e.age * 0.6f, rgba(22, 20, 20, int(230 * (1 - t * t))), false);
            break;
        }
        case FxKind::Explosion: case FxKind::DeckHit:
            addPuff(e.pos, e.size * (0.5f + t), rgba(255, 190, 90, int(255 * (1 - t))), true);
            addPuff(e.pos + V3{0, e.size * t, 0}, e.size * (0.8f + 1.5f * t), rgba(40, 36, 34, int(200 * (1 - t))), false);
            break;
        case FxKind::Fireball:
            addPuff(e.pos, e.size * (0.6f + 0.6f * t), mixc(rgba(255, 220, 120), rgba(200, 60, 20, 0), t), true);
            addPuff(e.pos + V3{0, e.size * t * 1.5f, 0}, e.size * (0.7f + 1.8f * t), rgba(30, 28, 26, int(210 * (1 - t))), false);
            break;
        case FxKind::HitSpark: case FxKind::MuzzleFlash:
            addPuff(e.pos, e.size * (1 - t * 0.5f), rgba(255, 230, 150, int(255 * (1 - t))), true);
            break;
        case FxKind::Smoke:
            addPuff(e.pos, e.size * (0.5f + t), rgba(90, 90, 90, int(160 * (1 - t))), false);
            break;
        case FxKind::Splash: case FxKind::BigSplash: case FxKind::WaterImpact: case FxKind::TorpedoHit: {
            const float k = e.kind == FxKind::TorpedoHit ? 6.0f : e.kind == FxKind::BigSplash ? 3.5f : 2.0f;
            const float h = e.size * k * std::sin(std::min(1.0f, t * 1.6f) * kPi * 0.5f) * (1 - t * 0.4f);
            addColumn(V3{e.pos.x, 0, e.pos.z}, std::max(h, 0.5f), e.size * (e.kind == FxKind::TorpedoHit ? 1.6f : 1.0f), rgba(236, 240, 244, int(220 * (1 - t))));
            if (e.kind == FxKind::TorpedoHit && t < 0.3f) addPuff(e.pos + V3{0, 3, 0}, e.size * 1.5f, rgba(255, 200, 120, int(255 * (1 - t / 0.3f))), true);
            break;
        }
        case FxKind::ShellSplash: {
            const float h = e.size * 2.6f * std::sin(std::min(1.0f, t * 1.4f) * kPi * 0.5f) * (1 - t * 0.35f);
            addColumn(V3{e.pos.x, 0, e.pos.z}, std::max(h, 0.5f), e.size * 0.6f, rgba(236, 240, 244, int(225 * (1 - t))));
            break;
        }
        case FxKind::Dust:
            addPuff(e.pos + V3{0, e.size * 0.8f * t, 0}, e.size * (0.4f + 1.1f * std::sqrt(t)), rgba(170, 150, 118, int(190 * (1 - t))), false);
            break;
        case FxKind::GroundBlast: {
            if (t < 0.12f) addPuff(e.pos + V3{0, e.size * 0.3f, 0}, e.size * 0.9f, rgba(255, 210, 130, int(255 * (1 - t / 0.12f))), true);
            const float h = e.size * 2.2f * std::sin(std::min(1.0f, t * 2.0f) * kPi * 0.5f);
            addColumn(e.pos, std::max(h, 0.5f), e.size * 0.55f, rgba(120, 100, 76, int(220 * (1 - t))));
            addPuff(e.pos + V3{0, h * 0.8f, 0}, e.size * (0.6f + 0.9f * t), rgba(60, 52, 44, int(200 * (1 - t))), false);
            break;
        }
        case FxKind::GunFlash:
            if (t < 0.35f) addPuff(e.pos, e.size * (0.6f + t), rgba(255, 200, 110, int(255 * (1 - t / 0.35f))), true);
            addPuff(e.pos + e.vel * e.age, e.size * (0.5f + 1.2f * t), rgba(120, 108, 92, int(150 * (1 - t))), false);
            break;
        case FxKind::Sanshiki: {
            if (t < 0.15f) addPuff(e.pos, e.size * 0.5f, rgba(255, 240, 200, int(255 * (1 - t / 0.15f))), true);
            addPuff(e.pos + e.vel * e.age, e.size * (0.3f + 0.4f * t), rgba(225, 222, 215, int(180 * (1 - t))), false);
            if (t < 0.7f)
                for (int k = 0; k < 10; ++k) {
                    const float a = float(k) * 0.628f + e.pos.x * 0.01f;
                    const V3 dir = norm(norm(e.vel) + V3{std::cos(a), -0.4f, std::sin(a)} * 0.7f);
                    const V3 tip = e.pos + dir * (e.size * 0.9f * std::sqrt(t / 0.7f)) + V3{0, -4.9f * e.age * e.age, 0};
                    addStreak(tip, tip - dir * (e.size * 0.25f), 0.6f, rgba(255, 170, 70, int(230 * (1 - t / 0.7f))), true);
                }
            break;
        }
        }
    }
    for (const Projectile& p : w.bullets) {
        if (!p.alive) continue;
        const AmmoDef& ad = ammoDef(p.kind);
        if (!ad.tracer) continue;
        const V3 b = p.pos - norm(p.vel) * std::min(len(p.vel) * 0.03f, 24.0f);
        const float d = len(p.pos - O_);
        if (d > 6000) continue;
        Color c = p.side == Nation::USN ? rgba(255, 120, 60, 235) : rgba(255, 235, 170, 235);
        if (p.kind == A_BOFORS || p.kind == A_OERLIKON) c = rgba(255, 95, 70, 235);
        addStreak(p.pos, b, std::max(0.07f, d * 0.0011f), c, true);
    }
    for (const Shell& sh : w.shells) {
        if (!sh.alive) continue;
        const float d = len(sh.pos - O_);
        if (d > 7000) continue;
        addStreak(sh.pos, sh.pos - sh.vel * 0.025f, std::max(0.1f, d * 0.0009f) * (sh.caliber > 300 ? 1.8f : 1.0f), rgba(50, 46, 42, 150), false);
    }
    for (const auto& ap : w.aircraft) {
        const Aircraft& a = *ap;
        const float dist = len(a.pos - O_);
        if (dist > 1500 || !a.alive()) continue;
        if (a.ctl.fire && a.status == Status::Flying)
            for (size_t g = 0; g < a.def->guns.size(); ++g)
                if (a.gunUsable(int(g)) && a.gunCooldown[g] > 0 && (int(w.time * 60) + int(g)) % 2 == 0)
                    addPuff(a.toWorld(a.def->guns[g].pos + V3{0.3f, 0, 0}), a.def->guns[g].rof > 14 ? 0.35f : 0.5f, rgba(255, 210, 120, 220), true);
        if (dist > 160) continue;
        // bullet holes, lifted to the skin on the side facing the eye
        const V3 camB = a.toBody(O_);
        const size_t first = a.marks.size() > 160 ? a.marks.size() - 160 : 0;
        for (size_t k = first; k < a.marks.size(); ++k) {
            const HitMark& hm = a.marks[k];
            if (hm.part >= 0 && a.parts[hm.part].detached) continue;
            V3 bp = hm.pos;
            const PartKind kind = hm.part >= 0 ? a.def->parts[hm.part].kind : PartKind::Fuselage;
            if (kind == PartKind::Panel || kind == PartKind::ControlSurface || kind == PartKind::FuelTank) {
                bp.y += (camB.y > bp.y ? 1.0f : -1.0f) * 0.16f;
            } else {
                const V3 radial = norm(V3{0, camB.y - bp.y, camB.z - bp.z});
                const Box& bx = hm.part >= 0 ? a.def->parts[hm.part].box : a.def->parts[P_FUS_FWD].box;
                bp = V3{bp.x, 0, 0} + radial * (std::max(bx.hi.y - bx.lo.y, bx.hi.z - bx.lo.z) * 0.5f + 0.03f);
            }
            const float sz = std::max(hm.size, 0.05f) * (hm.burn ? 1.0f : 0.8f);
            addPuff(a.toWorld(bp), sz, hm.burn ? rgba(20, 16, 14, 230) : rgba(12, 12, 12, 255), false);
        }
    }
}

void Scene::wakes(const World& w) {
    // Godot blends these in linear space, where the same alpha reads lighter; 0.6 matches the look
    auto triU = [&](V3 a, V3 b, V3 c, Color ka, Color kb, Color kc) {
        ka.a *= 0.6f; kb.a *= 0.6f; kc.a *= 0.6f;
        fx_.push_back({{a - O_, b - O_, c - O_}, {fogged(ka, len(a - O_)), fogged(kb, len(b - O_)), fogged(kc, len(c - O_))}});
    };
    for (const Ship& s : w.ships) {
        if (len(s.pos - O_) > 30000) continue;
        const V3 f = s.forward(), r{-f.z, 0, f.x};
        const float spd = clampf(s.speed / 14.0f, 0, 1.2f);
        if (spd < 0.05f) continue;
        const V3 stern = s.pos - f * (s.length * 0.48f);
        const int N = 16;
        auto P = [&](V3 p) { p.y = 0.12f; return p; };
        for (int i = 0; i < N; ++i) {
            const float t0 = float(i) / N, t1 = float(i + 1) / N;
            const float L = 1100 * spd;
            const V3 p0 = stern - f * (t0 * L), p1 = stern - f * (t1 * L);
            const float w0 = s.beam * (0.35f + t0 * 2.2f), w1 = s.beam * (0.35f + t1 * 2.2f);
            const Color c0 = rgba(235, 240, 245, int(170 * (1 - t0) * spd)), c1 = rgba(235, 240, 245, int(170 * (1 - t1) * spd));
            const Color e0 = withA(c0, 0), e1 = withA(c1, 0);
            triU(P(p0), P(p0 + r * w0), P(p1 + r * w1), c0, e0, e1);
            triU(P(p0), P(p1 + r * w1), P(p1), c0, e1, c1);
            triU(P(p0), P(p1), P(p1 - r * w1), c0, c1, e1);
            triU(P(p0), P(p1 - r * w1), P(p0 - r * w0), c0, e1, e0);
        }
        const V3 bow = s.pos + f * (s.length * 0.47f);
        for (int sd = -1; sd <= 1; sd += 2) {
            const Color wc = rgba(245, 248, 250, int(200 * std::min(spd, 1.0f))), e = withA(wc, 0);
            triU(P(bow), P(bow - f * (s.length * 0.35f) + r * (float(sd) * s.beam * 0.9f)), P(bow - f * (s.length * 0.15f) + r * (float(sd) * s.beam * 0.5f)), wc, e, wc);
        }
    }
    for (const Torpedo& t : w.torpedoes) {   // the bubble track of a running torpedo
        if (t.state != Torpedo::Running || len(t.pos - O_) > 12000) continue;
        const V3 f{std::cos(t.heading), 0, std::sin(t.heading)}, r{-f.z, 0, f.x};
        const float L = std::min(260.0f, t.run);
        const int N = 8;
        for (int i = 0; i < N; ++i) {
            const float t0 = float(i) / N, t1 = float(i + 1) / N;
            V3 p0 = t.pos - f * (t0 * L), p1 = t.pos - f * (t1 * L);
            p0.y = p1.y = 0.1f;
            const float w0 = 0.8f + 4 * t0, w1 = 0.8f + 4 * t1;
            const Color c0 = rgba(240, 245, 248, int(170 * (1 - t0))), c1 = rgba(240, 245, 248, int(170 * (1 - t1)));
            triU(p0 - r * w0, p0 + r * w0, p1 + r * w1, c0, c0, c1);
            triU(p0 - r * w0, p1 + r * w1, p1 - r * w1, c0, c1, c1);
        }
    }
}

void Scene::dynamicGeometry(const World& w, float time) {
    // craters on land: scorched earth fading to the rim (translucent, with the wakes)
    for (const auto& c : w.craters) {
        if (len(c.pos - O_) > 5000) continue;
        const int N = 10;
        const Color in = rgba(40, 33, 26, 225), out = rgba(95, 80, 58, 0);
        const V3 ctr{c.pos.x, w.groundHeight(c.pos.x, c.pos.z) + 0.35f, c.pos.z};
        if (ctr.y < 0.2f) continue;
        for (int k = 0; k < N; ++k) {
            const float a0 = 2 * kPi * float(k) / N, a1 = 2 * kPi * float(k + 1) / N;
            V3 e0 = c.pos + V3{std::cos(a0), 0, std::sin(a0)} * (c.r * 1.6f), e1 = c.pos + V3{std::cos(a1), 0, std::sin(a1)} * (c.r * 1.6f);
            e0.y = w.groundHeight(e0.x, e0.z) + 0.35f; e1.y = w.groundHeight(e1.x, e1.z) + 0.35f;
            fx_.push_back({{ctr - O_, e0 - O_, e1 - O_}, {fogged(in, len(ctr - O_)), fogged(out, len(e0 - O_)), fogged(out, len(e1 - O_))}});
        }
    }
    // lit: stores in flight, parachutes, the LSO, deck damage
    auto tri = [&](V3 a, V3 b, V3 c, Color k) { lit_.push_back({{a - O_, b - O_, c - O_}, k}); };
    auto quad = [&](V3 a, V3 b, V3 c, V3 d, Color k) { tri(a, b, c, k); tri(a, c, d, k); };
    auto obox = [&](V3 c, V3 h, V3 ax, V3 ay, V3 az, Color k) {
        V3 p[8];
        for (int i = 0; i < 8; ++i) p[i] = c + ax * ((i & 1) ? h.x : -h.x) + ay * ((i & 2) ? h.y : -h.y) + az * ((i & 4) ? h.z : -h.z);
        quad(p[0], p[1], p[3], p[2], k); quad(p[4], p[6], p[7], p[5], k); quad(p[0], p[4], p[5], p[1], k);
        quad(p[2], p[3], p[7], p[6], k); quad(p[0], p[2], p[6], p[4], k); quad(p[1], p[5], p[7], p[3], k);
    };
    auto cyl = [&](V3 a, V3 b, float ra, float rb, int seg, Color k) {
        const V3 ax = norm(b - a);
        const V3 t = std::fabs(ax.y) < 0.9f ? V3{0, 1, 0} : V3{1, 0, 0};
        const V3 u = norm(cross(ax, t)), v = cross(ax, u);
        for (int i = 0; i < seg; ++i) {
            const float a0 = 2 * kPi * float(i) / float(seg), a1 = 2 * kPi * float(i + 1) / float(seg);
            const V3 d0 = u * std::cos(a0) + v * std::sin(a0), d1 = u * std::cos(a1) + v * std::sin(a1);
            quad(a + d0 * ra, b + d0 * rb, b + d1 * rb, a + d1 * ra, k);
            tri(a, a + d1 * ra, a + d0 * ra, k); tri(b, b + d0 * rb, b + d1 * rb, k);
        }
    };
    for (const Bomb& b : w.bombs) {
        if (!b.alive || len(b.pos - O_) > 4000) continue;
        const V3 dir = norm(b.vel);
        const float s = std::cbrt(b.kg / 250.0f);
        cyl(b.pos + dir * (0.9f * s), b.pos - dir * (0.9f * s), 0.18f * s, 0.12f * s, 8, rgba(58, 60, 56));
    }
    for (const Torpedo& t : w.torpedoes) {
        if (t.state != Torpedo::Falling || len(t.pos - O_) > 4000) continue;
        const V3 dir = norm(t.vel);
        cyl(t.pos + dir * 2.6f, t.pos - dir * 2.6f, 0.23f, 0.2f, 10, rgba(70, 72, 70));
    }
    for (const Chute& c : w.chutes) {
        if (len(c.pos - O_) > 4000) continue;
        const V3 p = c.pos;
        if (c.inWater) {   // a pilot in his yellow life vest, the canopy spread on the water
            obox(p + V3{0, 0.25f, 0}, {0.15f, 0.2f, 0.15f}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, rgba(230, 200, 40));
            for (int k = 0; k < 10; ++k) {
                const float a0 = 2 * kPi * float(k) / 10, a1 = 2 * kPi * float(k + 1) / 10;
                tri(p + V3{0, 0.06f, 0}, p + V3{std::cos(a0) * 2.5f + 3, 0.06f, std::sin(a0) * 2.5f}, p + V3{std::cos(a1) * 2.5f + 3, 0.06f, std::sin(a1) * 2.5f},
                    rgba(225, 222, 210));
            }
            continue;
        }
        const float open = clampf((c.age - 1.5f) / 1.5f, 0, 1);
        obox(p + V3{0, 0.85f, 0}, {0.2f, 0.85f, 0.2f}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, rgba(110, 100, 70));
        if (open <= 0) continue;
        const Color silk = c.side == Nation::USN ? rgba(235, 235, 225) : rgba(215, 210, 190);
        const Color silkDark(silk.r * 0.92f, silk.g * 0.92f, silk.b * 0.92f);
        const V3 top = p + V3{0, 8.5f * open, 0};
        const float R = 3.6f * open;
        for (int k = 0; k < 12; ++k) {
            const float a0 = 2 * kPi * float(k) / 12, a1 = 2 * kPi * float(k + 1) / 12;
            const V3 e0 = top + V3{std::cos(a0) * R, -1.6f, std::sin(a0) * R}, e1 = top + V3{std::cos(a1) * R, -1.6f, std::sin(a1) * R};
            tri(top + V3{0, 0.6f, 0}, e0, e1, (k & 1) ? silk : silkDark);
        }
    }
    for (size_t si = 0; si < w.ships.size(); ++si) {
        const Ship& s = w.ships[si];
        if (!s.carrier || len(s.pos - O_) > 6000) continue;
        const Quat q = s.rot();
        const V3 X = q.rotate({1, 0, 0}), Y = q.rotate({0, 1, 0}), Z = q.rotate({0, 0, 1});
        // bomb holes in the flight deck, planked over little by little by the repair parties
        for (const DeckHole& h : s.holes) {
            const V3 c = s.toWorld({h.x, s.deckY + 0.06f, h.z});
            const float r = h.r * (h.repair < 1 ? 1.0f : 0.8f);
            const Color k = h.repair < 1 ? rgba(18, 14, 12) : rgba(70, 62, 50);
            for (int i = 0; i < 12; ++i) {
                const float a0 = 2 * kPi * float(i) / 12, a1 = 2 * kPi * float(i + 1) / 12;
                tri(c, c + (X * std::cos(a0) + Z * std::sin(a0)) * r, c + (X * std::cos(a1) + Z * std::sin(a1)) * r, k);
            }
        }
        // the Landing Signal Officer on his platform at the port quarter, facing aft, paddles up
        if (s.side == Nation::USN && !s.sinking) {
            float la = 0, ra = 0;
            const bool mine = int(si) == w.carrier;
            const Lso sig = mine && w.lso.active ? w.lso.signal : Lso::Roger;
            const float wave = std::sin(time * 9) * 0.35f;
            switch (sig) {
            case Lso::High: case Lso::TooHigh: la = ra = 0.75f; break;
            case Lso::Low: case Lso::TooLow: la = ra = -0.75f; break;
            case Lso::Fast: la = ra = -0.5f + wave; break;
            case Lso::Slow: la = ra = wave * 0.6f; break;
            case Lso::ComeLeft: la = 0.6f; ra = -0.6f; break;
            case Lso::ComeRight: la = -0.6f; ra = 0.6f; break;
            case Lso::Cut: la = -1.2f; ra = 1.0f; break;
            case Lso::WaveOff: la = ra = 1.3f + wave; break;
            default: break;
            }
            const V3 base = s.toWorld({s.deckAft + 16, s.deckY - 0.2f, -s.deckHalfW - 1.2f});
            const Color khaki = rgba(200, 190, 140), skin = rgba(200, 160, 120), paddle = rgba(245, 120, 40);
            obox(base + Y * 0.5f, {0.14f, 0.5f, 0.22f}, X, Y, Z, khaki);
            obox(base + Y * 1.3f, {0.14f, 0.32f, 0.24f}, X, Y, Z, khaki);
            obox(base + Y * 1.78f, {0.11f, 0.12f, 0.1f}, X, Y, Z, skin);
            for (int sd = -1; sd <= 1; sd += 2) {   // facing aft: his right arm is toward port
                const float ang = sd < 0 ? ra : la;
                const V3 sh = base + Y * 1.55f + Z * (float(sd) * 0.26f);
                const V3 dir = Z * (float(sd) * std::cos(ang)) + Y * std::sin(ang);
                const V3 hand = sh + dir * 0.65f;
                obox((sh + hand) * 0.5f, {0.05f, 0.05f, 0.33f}, X, norm(cross(dir, X)), dir, khaki);
                obox(hand + dir * 0.15f, {0.02f, 0.24f, 0.24f}, X, Y, Z, paddle);
            }
            obox(base + Y * 1.2f + X * 0.9f, {0.03f, 1.0f, 1.2f}, X, Y, Z, rgba(60, 58, 52));   // the canvas screen behind him
        }
    }
    // an arresting wire paying out behind a trapped aircraft
    for (const auto& ap : w.aircraft) {
        const Aircraft& a = *ap;
        if (a.trappedWire < 0 || a.carrierId < 0 || a.carrierId >= int(w.ships.size())) continue;
        const Ship& s = w.ships[size_t(a.carrierId)];
        if (size_t(a.trappedWire) >= s.wires.size() || len(a.pos - O_) > 3000) continue;
        const float x = s.wires[size_t(a.trappedWire)];
        const V3 hook = a.toWorld(a.def->hookPoint);
        const V3 L0 = s.toWorld({x, s.deckY + 0.12f, -s.wireHalfW}), R0 = s.toWorld({x, s.deckY + 0.12f, s.wireHalfW});
        lines_.push_back({L0 - O_, hook - O_});
        lines_.push_back({hook - O_, R0 - O_});
    }
}

// Debris: a piece of airframe tumbling away, drawn from the aircraft's model (the part and everything hinged to it).
void Scene::drawDebris(const World& w, int range) {
    for (const Debris& d : w.debris) {
        AcModel& v = ac_[int(d.type)];
        const char* name = partNodeName(d.part);
        if (!v.m || !name) continue;
        const float dist = len(d.pos - O_);
        if (dist > 4000 || rangeOf(dist - 6.0f) != range) continue;
        const int node = rl::FindModelNode(v.m, name);
        if (node < 0) continue;
        rl::ResetNodeTransforms(v.m);
        const V3 pc = center(aircraftDef(d.type).parts[d.part].box);
        const unsigned char k = d.burning ? 128 : 255;
        rl::DrawNodeSubtree(v.m, node, poseMatrix(d.rot, d.pos - d.rot.rotate(pc) - O_), {k, k, k, 255});
    }
}

// Soft sprites: a puff is an octagon fading to transparent at the rim, a streak a quad facing the eye, a column a
// vertical quad that fades towards its top.
void Scene::drawSprites(int range, const std::vector<Sprite>& list, bool glow) {
    const float lo = range == 0 ? -1e9f : range == 1 ? kNearEnd : kMidEnd;
    const float hi = range == 0 ? kNearEnd : range == 1 ? kMidEnd : 1e9f;
    const V3 R = right_, U = up_;
    for (const Sprite& s : list) {
        if (s.depth < lo || s.depth >= hi) continue;
        const rl::Color c = C(s.c), e = C(withA(s.c, 0));
        if (s.kind == 0) {
            const rl::Vector3 ctr = G(s.a);
            constexpr int N = 8;
            rl::Vector3 rim[N];
            for (int k = 0; k < N; ++k) {
                const float an = 2 * kPi * float(k) / N;
                rim[k] = G(s.a + R * (std::cos(an) * s.width) + U * (std::sin(an) * s.width));
            }
            for (int k = 0; k < N; ++k) rl::DrawTriangle3DUnlit(ctr, rim[k], rim[(k + 1) % N], c, e, e);
        } else if (s.kind == 1) {
            const V3 d = s.b - s.a;
            V3 side = cross(d, (s.a + s.b) * 0.5f);
            side = len(side) > 1e-6f ? norm(side) * s.width : R * s.width;
            const rl::Vector3 a0 = G(s.a - side), a1 = G(s.a + side), b0 = G(s.b - side), b1 = G(s.b + side);
            const rl::Color tail = C(withA(s.c, s.c.a * 0.3f));
            rl::DrawTriangle3DUnlit(a0, a1, b1, c, c, tail);
            rl::DrawTriangle3DUnlit(a0, b1, b0, c, tail, tail);
        } else {
            V3 side{R.x, 0, R.z};
            side = len(side) > 1e-4f ? norm(side) * s.width : V3{s.width, 0, 0};
            const float h = s.b.y;
            const rl::Vector3 p0 = G(s.a - side), p1 = G(s.a + side), q0 = G(s.a - side * 0.6f + V3{0, h, 0}), q1 = G(s.a + side * 0.6f + V3{0, h, 0});
            const rl::Vector3 mid = G(s.a + V3{0, h * 0.45f, 0});
            rl::DrawTriangle3DUnlit(p0, p1, mid, c, c, c);
            rl::DrawTriangle3DUnlit(p1, q1, mid, c, e, c);
            rl::DrawTriangle3DUnlit(q1, q0, mid, e, e, c);
            rl::DrawTriangle3DUnlit(q0, p0, mid, e, c, c);
        }
    }
    (void)glow;
}

// ============================================================ the frame
void Scene::draw(const World& w, const CameraState& cam, float time, float screenW, float screenH) {
    O_ = cam.eye; fwd_ = cam.fwd; up_ = cam.up; right_ = norm(cross(cam.fwd, cam.up));
    aspect_ = screenH > 0 ? screenW / screenH : 16.0f / 9.0f;
    tanHalf_ = std::tan(cam.fovy * 0.5f * kDeg);
    inCloud_ = 0;
    alpha_.clear(); glow_.clear(); fx_.clear(); lit_.clear(); lines_.clear();
    const bool cockpit = cam.view == View::Cockpit || cam.view == View::Padlock;

    // light: the sun high in the north-west, sky and sea ambient, haze
    const rl::Vector3 sunTravel = G(kSunDir * -1.0f);
    rl::SetSunLight(sunTravel, {255, 245, 227, 255}, 2.6f);
    rl::SetAmbientLight({150, 175, 210, 255}, {30, 55, 75, 255});
    rl::SetFog(C(kFog), kFogDensity);
    // the sun's shadow map covers the neighbourhood of what the camera is looking at
    V3 focus = O_ + fwd_ * 40.0f;
    if (const Aircraft* pl = w.player >= 0 ? &w.ac(w.player) : nullptr) if (len(pl->pos - O_) < 400) focus = pl->pos;
    rl::SetShadowBounds(G(focus - O_), cockpit ? 60.0f : 110.0f);

    gatherSprites(w, time);
    wakes(w);
    dynamicGeometry(w, time);
    std::sort(alpha_.begin(), alpha_.end(), [](const Sprite& a, const Sprite& b) { return a.depth > b.depth; });

    // which range each ship and aircraft belongs to (by its nearest point)
    std::vector<int> shipRange(w.ships.size(), -1), acRange(w.aircraft.size(), -1);
    for (size_t i = 0; i < w.ships.size(); ++i) {
        const Ship& s = w.ships[i];
        const float d = len(s.pos - O_);
        if (d > 50000 || s.pos.y < -60 || !ships_[int(s.cls)].m) continue;
        shipRange[i] = rangeOf(d - s.length * 0.55f);
    }
    for (size_t i = 0; i < w.aircraft.size(); ++i) {
        const Aircraft& a = *w.aircraft[i];
        const float d = len(a.pos - O_);
        if (a.status == Status::Sunk || a.pos.y < -4 || d > 9000 || !ac_[int(a.def->type)].m) continue;
        acRange[i] = rangeOf(d - ac_[int(a.def->type)].radius);
    }

    const rl::Camera3D cam3{{0, 0, 0}, G(fwd_), G(up_), cam.fovy, rl::CAMERA_PERSPECTIVE};
    for (int range = 2; range >= 0; --range) {
        const double nearPlane = range == 2 ? 1000.0 : range == 1 ? 100.0 : (cockpit ? 0.12 : 0.4);
        const double farPlane = range == 2 ? 80000.0 : range == 1 ? 2200.0 : 500.0;
        rl::rlSetClipPlanes(nearPlane, farPlane);
        rl::BeginMode3D(cam3);
        if (range == 2) {   // the sky: a dome around the eye, deep blue overhead fading to haze at the horizon
            rl::rlDisableDepthMask();
            constexpr int NA = 32, NE = 8;
            constexpr float R = 60000.0f;
            const Color top(0.20f, 0.38f, 0.68f), horizon = kFog, below(0.30f, 0.42f, 0.55f);
            auto dir = [](float az, float el) { return V3{std::cos(el) * std::cos(az), std::sin(el), std::cos(el) * std::sin(az)}; };
            auto col = [&](float el) { return el <= 0 ? horizon.lerp(below, clampf(-el / 0.3f, 0, 1)) : horizon.lerp(top, std::pow(clampf(el / (kPi * 0.5f), 0, 1), 0.55f)); };
            for (int e = -2; e < NE; ++e) {
                const float e0 = float(e) / NE * kPi * 0.5f, e1 = float(e + 1) / NE * kPi * 0.5f;
                const rl::Color c0 = C(col(e0)), c1 = C(col(e1));
                for (int k = 0; k < NA; ++k) {
                    const float a0 = 2 * kPi * float(k) / NA, a1 = 2 * kPi * float(k + 1) / NA;
                    const rl::Vector3 p00 = G(dir(a0, e0) * R), p10 = G(dir(a1, e0) * R), p01 = G(dir(a0, e1) * R), p11 = G(dir(a1, e1) * R);
                    rl::DrawTriangle3DUnlit(p00, p10, p11, c0, c0, c1);
                    rl::DrawTriangle3DUnlit(p00, p11, p01, c0, c1, c1);
                }
            }
            rl::rlEnableDepthMask();
        }
        // the sea: one large plane under the eye (each range sees its own slice of it)
        rl::DrawPlane({0, -O_.y, 0}, {160000, 160000}, {14, 46, 74, 255});
        // ships
        for (size_t i = 0; i < w.ships.size(); ++i) {
            if (shipRange[i] != range) continue;
            const Ship& s = w.ships[i];
            ShipModel& v = ships_[int(s.cls)];
            rl::ResetNodeTransforms(v.m);
            int engaged = -1;
            for (const auto& ap : w.aircraft) if (ap->trappedWire >= 0 && ap->carrierId == int(i)) engaged = ap->trappedWire;
            for (size_t k = 0; k < v.wires.size(); ++k) rl::SetNodeVisible(v.m, v.wires[k], int(k) != engaged);
            if (v.barrier >= 0) rl::SetNodeVisible(v.m, v.barrier, s.barrierUp);
            // the gunhouses were built trained on their arc centre; local X is the training axis (up)
            for (size_t k = 0; k < v.turrets.size() && k < s.turrets.size(); ++k)
                rl::SetNodeTransform(v.m, v.turrets[k], rl::MatrixMultiply(rl::MatrixRotateX(-(s.turrets[k].train - s.turrets[k].arcCenter)),
                                                                           rl::GetNodeRestTransform(v.m, v.turrets[k])));
            const unsigned char k = s.sinking ? 128 : s.integrity < 0.5f ? 204 : 255;
            rl::DrawNodeModel(v.m, poseMatrix(s.rot(), s.pos - O_), {k, k, k, 255});
        }
        // aircraft
        for (size_t i = 0; i < w.aircraft.size(); ++i) {
            if (acRange[i] != range) continue;
            const Aircraft& a = *w.aircraft[i];
            poseAircraft(a, cockpit && int(i) == w.player);
            rl::DrawNodeModel(ac_[int(a.def->type)].m, poseMatrix(a.rot, a.pos - a.rot.rotate(a.cgOffset) - O_), rl::WHITE);
        }
        drawDebris(w, range);
        // opaque per-frame geometry and the wire, by their nearest point
        auto inRange = [&](const V3* p, int n) {
            float d = 1e9f;
            for (int k = 0; k < n; ++k) d = std::min(d, len(p[k]));
            return rangeOf(d) == range;
        };
        for (const LitTri& t : lit_)
            if (inRange(t.p, 3)) rl::DrawTriangle3D(G(t.p[0]), G(t.p[1]), G(t.p[2]), C(t.c));
        for (const Line& l : lines_) {
            const V3 ends[2] = {l.a, l.b};
            if (inRange(ends, 2)) rl::DrawLine3D(G(l.a), G(l.b), {26, 26, 26, 255});
        }
        // translucent: wakes (with their ship), then smoke and spray, then the glowing bits
        rl::rlDisableDepthMask();
        if (range == 1 || range == 2)
            for (const Tri& t : fx_) {
                const float d = std::min({dot(t.p[0], fwd_), dot(t.p[1], fwd_), dot(t.p[2], fwd_)});
                if ((range == 2) != (d >= kMidEnd)) continue;
                rl::DrawTriangle3DUnlit(G(t.p[0]), G(t.p[1]), G(t.p[2]), C(t.c[0]), C(t.c[1]), C(t.c[2]));
            }
        else
            for (const Tri& t : fx_) {
                const float d = std::min({dot(t.p[0], fwd_), dot(t.p[1], fwd_), dot(t.p[2], fwd_)});
                if (d >= kNearEnd) continue;
                rl::DrawTriangle3DUnlit(G(t.p[0]), G(t.p[1]), G(t.p[2]), C(t.c[0]), C(t.c[1]), C(t.c[2]));
            }
        drawSprites(range, alpha_, false);
        rl::BeginBlendMode(rl::BLEND_ADDITIVE);
        drawSprites(range, glow_, true);
        rl::EndBlendMode();
        rl::rlEnableDepthMask();
        rl::EndMode3D();
        if (range > 0) rl::ClearDepthBuffer();
    }
}

}  // namespace fd
