#include "Synth.hpp"
#include "SynthVoices.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace fd {
using namespace pac;
using namespace dsp;

namespace {

constexpr float kSoundSpeed = 343.0f;
constexpr int kMaxEngines = 12;
constexpr float kMasterGain = 0.55f;

float clampv(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }

struct Spatial { float gain = 0, gl = 0.7071f, gr = 0.7071f, lp = 18000, pitch = 1, delay = 0, dist = 0; };

struct Pend {
    Patch patch; float gain, gl, gr, lp, pitch, frac, delay; bool interior; uint32_t seed;
    int64_t at = 0;   // the sample it starts on, once placed
    bool minor = false;
};
constexpr int kMaxMinorPerFrame = 8;
constexpr int kMinorVoices = 64;      // the frequent small sounds share this many voices; the rest are for the big ones
constexpr size_t kMaxWaiting = 1500;

// Loudness of one round at 4 m, by calibre.
float gunLoudness(float cal) {
    return cal < 9 ? 3.5f : cal < 16 ? 5.0f : cal < 30 ? 4.5f : cal < 60 ? 6.0f : cal < 140 ? 8.0f : 11.0f;
}
float gunRange(float cal) { return cal < 9 ? 2500.0f : cal < 16 ? 3500.0f : cal < 60 ? 6000.0f : 25000.0f; }

Impact impactFor(const Aircraft& a, int part) {
    if (part < 0 || part >= P_COUNT) return Impact::Skin;
    switch (a.def->parts[part].kind) {
    case PartKind::Armor: return Impact::Armor;
    case PartKind::Glass: return Impact::Glass;
    case PartKind::Engine: case PartKind::Prop: case PartKind::OilCooler: return Impact::Engine;
    case PartKind::Gear: case PartKind::Guns: case PartKind::Hydraulics: case PartKind::Hook: return Impact::Structure;
    default: return a.parts[part].spar < 0.9f ? Impact::Structure : Impact::Skin;
    }
}

}  // namespace

struct SoundSynth::Impl {
    float fs;
    int64_t clock = 0;
    Noise rnd{77};
    uint32_t seedCounter = 1;
    // the listener (the camera)
    V3 eye{}, right{0, 0, 1}, up{0, 1, 0}, fwd{1, 0, 0}, vel{}, prevEye{};
    bool havePrev = false, inside = false;
    Smooth insideS, masterS;
    float masterT = 0;
    // voices
    struct Slot { int id = -1; EngineVoice v; bool used = false; };
    // what each aircraft was doing over the last half minute, so an engine is heard as it was when the sound left
    // it (a kilometre away, three seconds ago): the roar of a fast pass arrives after the aircraft
    struct Snap { float t; V3 pos, vel, fwd; EngineVoice::Params p; };
    struct History { std::vector<Snap> ring; size_t head = 0, count = 0; float lastT = -1; };
    std::vector<History> hist;
    std::vector<std::unique_ptr<Slot>> engines;
    std::array<OneShot, 128> shots;
    std::array<bool, 128> shotInterior{}, shotMinor{};
    std::vector<Pend> pend;
    std::vector<Pend> waiting;   // placed in time, not yet started (sound still on its way)
    // what has been seen of the world
    float lastTime = -1; int lastPlayer = -2;
    struct Prev {
        bool valid = false; float gear = 0, flap = 0, hook = 0, brake = 0, charge = 0; bool wheels = false, bomb = false, seized = false;
        int wire = -1; Status st = Status::Flying; size_t marks = 0;
    } pp;
    float lastRadio = -1;
    float creakTimer = 0.5f;
    // loops: targets and state
    struct Loops {
        float wind = 0, windF = 500, whistle = 0, whistleF = 1800, buffet = 0, gearMotor = 0, flapMotor = 0, brakeMotor = 0;
        float gearAir = 0, flapAir = 0, diveBrake = 0, roll = 0, rollRate = 0, wire = 0, fire = 0, deckWind = 0, shipHum = 0, sea = 0;
    } lt;
    Smooth sWind, sWhistle, sBuffet, sGearM, sFlapM, sBrakeM, sGearAir, sFlapAir, sDive, sRoll, sWire, sFire, sDeck, sHum, sSea;
    Svf fWind, fWind2, fWhistle, fBuffet, fGearAir, fFlapAir, fDive, fRoll, fWire, fFire, fDeck, fSea;
    double phGear = 0, phFlap = 0, phBrake = 0, phHum = 0, phBuffet = 0, phPlank = 0, phGroan = 0, phDiveAm = 0;
    float plank = 0, fireClick = 0, gust = 1, gustT = 1, seaAm = 1, seaAmT = 1, whistleWander = 0;
    int loopCoef = 0;
    // buses and master
    std::vector<float> extL, extR, inL, inR;
    Svf mufL, mufR;
    OnePoleHP dcL, dcR;
    float compEnv = 0, compGain = 1;

    explicit Impl(float rate) : fs(rate) {
        insideS.set(0.08f, fs); masterS.set(0.12f, fs);
        for (Smooth* s : {&sWind, &sWhistle, &sBuffet, &sGearAir, &sFlapAir, &sDive, &sRoll, &sWire, &sFire, &sDeck, &sHum, &sSea}) s->set(0.15f, fs);
        for (Smooth* s : {&sGearM, &sFlapM, &sBrakeM}) s->set(0.06f, fs);
        fBuffet.set(70, 0.8f, fs); fGearAir.set(520, 0.7f, fs); fFlapAir.set(900, 0.6f, fs); fDive.set(470, 3.0f, fs);
        fRoll.set(170, 0.8f, fs); fWire.set(1300, 1.5f, fs); fFire.set(450, 0.7f, fs); fDeck.set(480, 0.45f, fs); fSea.set(750, 0.6f, fs);
        fWind.set(500, 0.6f, fs); fWind2.set(180, 0.7f, fs); fWhistle.set(1800, 9.0f, fs);
        mufL.set(2600, 0.7f, fs); mufR.set(2600, 0.7f, fs);
        dcL.set(18, fs); dcR.set(18, fs);
    }

    Spatial spatial(V3 pos, V3 srcVel, float r0, float loud, float expo) const {
        Spatial s;
        const V3 d = pos - eye;
        s.dist = std::max(len(d), 0.1f);
        const V3 dir = d / s.dist;
        // the distance law, softened past a knee: the full range of the real thing would leave anything beyond a few
        // hundred metres inaudible under the cockpit noise
        constexpr float kKnee = 150.0f;
        if (s.dist <= r0) s.gain = loud;
        else if (s.dist <= kKnee || r0 >= kKnee) s.gain = loud * std::pow(r0 / s.dist, expo);
        else s.gain = loud * std::pow(r0 / kKnee, expo) * std::pow(kKnee / s.dist, expo * 0.7f);
        const float x = clampv(dot(dir, right), -1, 1), z = dot(dir, fwd);
        const float pan = x * 0.85f;
        s.gl = std::sqrt(0.5f * (1 - pan)); s.gr = std::sqrt(0.5f * (1 + pan));
        s.lp = clampv(18000.0f * 420.0f / (420.0f + s.dist), 250, 18000);
        if (z < 0) { s.lp *= 1 + 0.35f * z; s.gain *= 1 + 0.12f * z; }   // the head shadows sounds from behind
        const V3 u = dir * -1.0f;   // source -> listener
        s.pitch = clampv((kSoundSpeed - dot(vel, u)) / std::max(kSoundSpeed - dot(srcVel, u), 60.0f), 0.5f, 2.0f);
        s.delay = s.dist / kSoundSpeed;
        return s;
    }

    void queue(const Patch& p, const Spatial& s, float frac, float delay, bool interior, float pitchVar = 0.03f, bool minor = false) {
        if (s.gain < 6e-4f || pend.size() > 400) return;   // below about -65 dB: lost under everything else
        pend.push_back({p, s.gain, s.gl, s.gr, s.lp, s.pitch * (1.0f + pitchVar * rnd.white()), frac, delay, interior, seedCounter++ * 2654435761u, 0, minor});
    }
    void queueInterior(const Patch& p, float gain, float frac, float pan = 0, float pitchVar = 0.03f) {
        Spatial s; s.gain = gain; s.gl = std::sqrt(0.5f * (1 - pan)); s.gr = std::sqrt(0.5f * (1 + pan)); s.lp = 18000; s.pitch = 1;
        queue(p, s, frac, 0, true, pitchVar);
    }

    void updateEngines(const World& w);
    void updateEvents(const World& w, float span);
    void updatePlayer(const World& w, float span, bool fresh);
    void updateAmbience(const World& w);
    void renderLoops(int n);
    void render(float* out, int n);
};

// ---------------------------------------------------------------- engines
namespace {
constexpr size_t kHistLen = 640;      // 32 s at 20 Hz
constexpr float kHistStep = 0.05f;
}  // namespace

static EngineVoice::Params engineState(const Aircraft& a) {
    const EngineDef& ed = a.def->engine;
    EngineVoice::Params p;
    p.rpm = a.eng.rpm; p.rpmMax = ed.rpmMax;
    p.load = clampv(a.eng.power / std::max(ed.powerW, 1.0f), 0, 1.25f);
    p.rough = clampv(a.eng.roughness + (a.eng.fuelStarved ? 0.6f : 0.0f), 0, 1);
    p.deadCylinders = int(a.eng.cylindersOut + 0.5f);
    p.firing = a.eng.running && !a.eng.seized && !(a.eng.fuelStarved && a.eng.starveTimer > 0.5f);
    p.propGear = ed.propGear;
    p.blades = a.hasPart(P_PROP) ? a.def->shape.blades : 0;
    p.thrust = clampv(std::fabs(a.eng.thrust) / std::max(ed.staticThrust, 1.0f), 0, 1.3f);
    p.speed = a.tas;
    return p;
}

void SoundSynth::Impl::updateEngines(const World& w) {
    const float now = w.time;
    if (hist.size() < w.aircraft.size()) hist.resize(w.aircraft.size());
    for (size_t i = 0; i < w.aircraft.size(); ++i) {
        const Aircraft& a = *w.aircraft[i];
        History& h = hist[i];
        if (h.ring.empty()) h.ring.resize(kHistLen);
        if (h.count && now - h.lastT < kHistStep) continue;
        h.ring[h.head] = {now, a.toWorld({a.def->shape.propX - 0.7f, 0, 0}), a.vel, a.forward(), engineState(a)};
        h.head = (h.head + 1) % kHistLen; h.count = std::min(h.count + 1, kHistLen); h.lastT = now;
    }
    // the state at time t, interpolated (or the oldest / newest held)
    auto at = [&](size_t id, float t, const Aircraft& a) -> Snap {
        const History& h = hist[id];
        Snap now0{now, a.toWorld({a.def->shape.propX - 0.7f, 0, 0}), a.vel, a.forward(), engineState(a)};
        if (h.count == 0 || t >= h.lastT) return now0;
        auto idx = [&](size_t back) { return (h.head + kHistLen - 1 - back) % kHistLen; };   // back = 0: newest
        for (size_t b = 0; b + 1 < h.count; ++b) {
            const Snap& n = h.ring[idx(b)];
            const Snap& o = h.ring[idx(b + 1)];
            if (o.t <= t) {
                const float f = clampv((t - o.t) / std::max(n.t - o.t, 1e-4f), 0, 1);
                Snap r = f < 0.5f ? o : n;
                r.pos = o.pos + (n.pos - o.pos) * f; r.vel = o.vel + (n.vel - o.vel) * f; r.t = t;
                r.p.rpm = o.p.rpm + (n.p.rpm - o.p.rpm) * f; r.p.load = o.p.load + (n.p.load - o.p.load) * f;
                r.p.thrust = o.p.thrust + (n.p.thrust - o.p.thrust) * f; r.p.speed = o.p.speed + (n.p.speed - o.p.speed) * f;
                return r;
            }
        }
        return h.ring[idx(h.count - 1)];
    };

    struct Cand { int id; float score; };
    std::vector<Cand> cands;
    for (size_t i = 0; i < w.aircraft.size(); ++i) {
        const Aircraft& a = *w.aircraft[i];
        const bool pl = int(i) == w.player;
        if (a.parked) continue;
        const float d = len(a.pos - eye);
        if (d > 9000 && !pl) continue;
        // judged by what is being heard now, which may be from before the aircraft fell silent
        const Snap s = pl && inside ? at(i, now, a) : at(i, now - d / kSoundSpeed, a);
        if (s.p.rpm < 40 && !(pl && a.alive())) continue;
        if (!a.alive() && s.t >= now - 0.05f) continue;
        cands.push_back({int(i), pl ? 1e9f : (0.4f + s.p.load) / (1.0f + d / 40.0f)});
    }
    std::sort(cands.begin(), cands.end(), [](const Cand& x, const Cand& y) { return x.score > y.score; });
    if (cands.size() > size_t(kMaxEngines)) cands.resize(size_t(kMaxEngines));
    for (auto& s : engines) s->used = false;
    for (const Cand& c : cands) {
        const Aircraft& a = w.ac(c.id);
        const bool interior = c.id == w.player && inside;
        // the emission time: when the sound now arriving left the engine
        Snap s = at(size_t(c.id), now, a);
        if (!interior) {
            float te = now - len(s.pos - eye) / kSoundSpeed;
            for (int it = 0; it < 3; ++it) { s = at(size_t(c.id), te, a); te = now - len(s.pos - eye) / kSoundSpeed; }
        }
        if (s.p.rpm < 40) continue;
        Slot* slot = nullptr;
        for (auto& e : engines) if (e->id == c.id && !e->v.dying()) { slot = e.get(); break; }
        if (!slot) {
            engines.push_back(std::make_unique<Slot>());
            slot = engines.back().get();
            slot->id = c.id;
            slot->v.init(engineProfile(a.def->type), fs, uint32_t(c.id) * 7919u + 17u);
        }
        slot->used = true;
        EngineVoice::Params p = s.p;
        p.interior = interior;
        const Spatial sp = spatial(s.pos, s.vel, 15.0f, 0.85f, 1.0f);
        p.gainL = sp.gain * sp.gl * 1.41f; p.gainR = sp.gain * sp.gr * 1.41f;
        p.lpHz = sp.lp; p.doppler = interior ? 1.0f : sp.pitch;
        const float cf = dot(s.fwd, norm(eye - s.pos));
        p.propDir = clampv(1.0f - std::fabs(cf) * 0.45f + (cf < 0 ? 0.2f : 0.0f), 0.3f, 1.2f);
        p.aeroGain = 1;
        slot->v.setTarget(p);
    }
    for (auto& s : engines) if (!s->used && !s->v.dying()) s->v.fadeOut();
}

// ---------------------------------------------------------------- what happened in the world since the last frame
void SoundSynth::Impl::updateEvents(const World& w, float span) {
    const float now = w.time;
    auto fracOf = [&](float ts) { return clampv((ts - lastTime) / span, 0, 1); };
    const Aircraft* pl = w.player >= 0 ? &w.ac(w.player) : nullptr;

    // every round fired: aircraft guns, gunners, AA, guns ashore
    // frequent small sounds (other people's rounds, small shell bursts, small splashes, sparks): only the loudest few
    // each frame get a voice; around a task group in full cry there are hundreds a second, and past the loudest
    // they blur into the roar anyway
    struct Minor { Patch patch; Spatial s; float frac, pitchVar; };
    std::vector<Minor> minor;
    int cracks = 0;
    for (const Projectile& b : w.bullets) {
        const float ts = now - b.age;
        const bool own = pl && b.owner == w.player;
        if (ts > lastTime && b.age >= 0) {
            const float cal = ammoDef(b.kind).caliberMM;
            const V3 muzzle = b.pos - b.vel * b.age;
            const V3 srcVel = b.owner >= 0 && b.owner < int(w.aircraft.size()) ? w.ac(b.owner).vel : V3{};
            if (own) {
                Spatial s = spatial(muzzle, srcVel, 4.0f, inside ? 1.2f : gunLoudness(cal), 0.85f);
                queue(gunPatch(cal), s, fracOf(ts), 0, false, 0.04f);
                if (inside) {
                    const float side = clampv(dot(norm(muzzle - eye), right), -1, 1);
                    queueInterior(gunThumpPatch(cal), 0.55f, fracOf(ts), side * 0.6f, 0.08f);
                }
            } else if (len(muzzle - eye) < gunRange(cal)) {
                minor.push_back({gunPatch(cal), spatial(muzzle, srcVel, 4.0f, gunLoudness(cal), 0.85f), fracOf(ts), 0.05f});
            }
        }
        // supersonic rounds passing close: the crack of the shock wave
        if (!own && b.alive && cracks < 12) {
            const float sp = len(b.vel);
            const float travelled = std::min(b.age, span);
            if (sp > 360 && travelled > 0) {
                const V3 a0 = b.pos - b.vel * travelled, a1 = b.pos, seg = a1 - a0;
                const float L2 = dot(seg, seg);
                if (L2 > 1e-3f) {
                    const float t = dot(eye - a0, seg) / L2;
                    if (t > 0 && t < 1) {
                        const V3 cp = a0 + seg * t;
                        const float d = len(cp - eye);
                        if (d < 25) {
                            ++cracks;
                            Spatial s = spatial(cp, {}, 3.0f, 1.5f * (ammoDef(b.kind).caliberMM > 15 ? 1.3f : 1.0f), 1.0f);
                            s.pitch = 1;
                            queue(crackPatch(), s, fracOf(now - travelled * (1 - t)), 0, false, 0.1f);
                        }
                    }
                }
            }
        }
    }
    // the big guns
    for (const Shell& sh : w.shells) {
        const float ts = now - sh.age;
        if (ts <= lastTime || sh.age < 0) continue;
        const V3 muzzle = sh.pos - sh.vel * sh.age;
        if (len(muzzle - eye) > 30000) continue;
        const Spatial s = spatial(muzzle, {}, 4.0f, gunLoudness(sh.caliber), 0.85f);
        queue(gunPatch(sh.caliber), s, fracOf(ts), s.delay, false, 0.04f);
    }
    // bursts, blasts and splashes
    for (const Effect& e : w.effects) {
        const float ts = now - e.age;
        if (ts <= lastTime || e.age < 0) continue;
        const float d = len(e.pos - eye);
        const float fr = fracOf(ts);
        switch (e.kind) {
        case FxKind::Flak: case FxKind::Sanshiki: {
            if (d > 14000) break;
            const bool big = e.kind == FxKind::Sanshiki;
            const Spatial s = spatial(e.pos, e.vel, 30.0f, big ? 1.8f : 1.4f, 0.8f);
            queue(flakPatch(big ? 3.0f : 1.5f), s, fr, s.delay, false);
            if (pl && d < 70) {   // splinters rattling on the airframe
                const int n = 2 + int((70 - d) / 12);
                for (int k = 0; k < n; ++k) {
                    Spatial h = spatial(pl->pos + V3{rnd.white(), rnd.white() * 0.5f, rnd.white()} * 3.0f, pl->vel, 3.0f, 0.25f * (1 - d / 70), 1.0f);
                    queue(impactPatch(Impact::Skin), h, fr, s.delay + 0.01f + 0.08f * rnd.uni(), inside, 0.15f);
                }
            }
            break;
        }
        case FxKind::Explosion: {
            if (e.size <= 2.5f && e.life <= 1.3f) {   // a small HE shell bursting (20 / 25 / 40 mm)
                if (d > 4000) break;
                minor.push_back({flakPatch(0.4f), spatial(e.pos, e.vel, 10.0f, 0.55f, 0.85f), fr, 0.03f});
            } else {
                if (d > 20000) break;
                const Spatial s = spatial(e.pos, e.vel, 25.0f, 2.0f, 0.8f);
                queue(explosionPatch(e.size / 6.0f), s, fr, s.delay, false);
            }
            break;
        }
        case FxKind::Fireball: case FxKind::DeckHit: {
            if (d > 20000) break;
            const float sz = e.kind == FxKind::DeckHit ? 3.0f : e.size / 7.0f;
            const Spatial s = spatial(e.pos, e.vel, 25.0f, e.kind == FxKind::DeckHit ? 2.2f : 1.6f, 0.8f);
            queue(explosionPatch(sz), s, fr, s.delay, false);
            break;
        }
        case FxKind::TorpedoHit: {
            if (d > 25000) break;
            const Spatial s = spatial(e.pos, {}, 40.0f, 2.2f, 0.8f);
            queue(torpedoHitPatch(), s, fr, s.delay, false, 0.01f);
            break;
        }
        case FxKind::BigSplash: {
            if (d > 8000) break;
            const Spatial s = spatial(e.pos, {}, 25.0f, 0.9f, 0.85f);
            queue(splashPatch(e.size / 6.0f), s, fr, s.delay, false);
            break;
        }
        case FxKind::Splash: case FxKind::ShellSplash: case FxKind::WaterImpact: {
            if (d > (e.size <= 2.0f ? 350.0f : 5000.0f)) break;
            const Spatial s = spatial(e.pos, {}, 15.0f, e.size <= 2.0f ? 0.25f : 0.55f, 0.9f);
            if (e.size <= 2.0f) minor.push_back({splashPatch(e.size / 4.0f), s, fr, 0.1f});
            else queue(splashPatch(e.size / 4.0f), s, fr, s.delay, false, 0.1f);
            break;
        }
        case FxKind::HitSpark: {
            if (d > 150) break;
            minor.push_back({impactPatch(Impact::Skin), spatial(e.pos, e.vel, 5.0f, 0.3f, 1.0f), fr, 0.15f});
            break;
        }
        default: break;
        }
    }
    if (minor.size() > size_t(kMaxMinorPerFrame)) {
        std::nth_element(minor.begin(), minor.begin() + kMaxMinorPerFrame, minor.end(), [](const Minor& x, const Minor& y) { return x.s.gain > y.s.gain; });
        minor.resize(size_t(kMaxMinorPerFrame));
    }
    for (const Minor& m : minor) queue(m.patch, m.s, m.frac, m.s.delay, false, m.pitchVar, true);
    // the radio: a squelch break with each new call
    for (const RadioMsg& m : w.radio) {
        if (m.time <= lastRadio) continue;
        lastRadio = m.time;
        if (m.kind == Msg::Radio) queueInterior(radioPatch(), inside ? 0.4f : 0.25f, 0.0f, 0, 0.02f);
    }
}

// ---------------------------------------------------------------- the player's aircraft
void SoundSynth::Impl::updatePlayer(const World& w, float span, bool fresh) {
    lt = Loops{};
    if (w.player < 0) { pp.valid = false; return; }
    const Aircraft& a = w.ac(w.player);
    const float ins = inside ? 1.0f : 0.0f;
    const V3 cg = a.pos;
    auto local = [&](float loud, float r0 = 3.0f) {   // a sound from the airframe: inside, or heard from the camera
        return spatial(cg, a.vel, r0, loud, 1.0f);
    };
    auto emit = [&](const Patch& p, float loudIn, float loudOut, float frac) {
        if (inside) queueInterior(p, loudIn, frac);
        else { const Spatial s = local(loudOut, 6.0f); queue(p, s, frac, s.delay, false); }
    };
    const bool events = pp.valid && !fresh && span > 0;
    const float gearRate = span > 0 ? (a.gearPos - pp.gear) / span : 0, flapRate = span > 0 ? (a.flapPos - pp.flap) / span : 0;
    const float brakeRate = span > 0 ? (a.diveBrakePos - pp.brake) / span : 0;
    if (events) {
        if (std::fabs(pp.gear - a.gearPos) > 1e-5f && (a.gearPos >= 0.999f || a.gearPos <= 0.001f)) emit(clunkPatch(1.3f), 0.5f, 0.4f, 1.0f);   // up-locks / down-locks
        if (pp.hook < 0.9f && a.hookPos >= 0.9f) emit(clunkPatch(0.8f), 0.35f, 0.3f, 1.0f);
        if (!pp.wheels && a.wheelsOnDeck) {
            emit(touchdownPatch(clampv(a.sinkAtTouch / 2.5f, 0.3f, 2.5f)), 0.9f, 0.8f, 1.0f);
            if (len(V3{a.vel.x, 0, a.vel.z}) > 15) emit(tyrePatch(), 0.35f, 0.5f, 1.0f);
        }
        if (pp.wire < 0 && a.trappedWire >= 0) emit(wireCatchPatch(), 0.85f, 0.9f, 1.0f);
        if (pp.bomb && !a.bombAboard) emit(clunkPatch(1.6f), 0.6f, 0.5f, 1.0f);
        if (!pp.seized && a.eng.seized) emit(grindPatch(), 0.8f, 0.6f, 0.5f);
        if (pp.st != a.status && (a.status == Status::Crashed || a.status == Status::Ditched)) {
            emit(crashPatch(), 1.3f, 1.2f, 1.0f);
            if (a.status == Status::Ditched) emit(splashPatch(3.0f), 1.0f, 1.0f, 1.0f);
        }
        if (a.chargeTimer > pp.charge + 0.5f) emit(clunkPatch(0.6f), 0.3f, 0.2f, 1.0f);   // the hydraulic chargers
        for (size_t k = pp.marks; k < a.marks.size(); ++k) {   // rounds striking the aircraft
            const HitMark& m = a.marks[k];
            const Impact imp = impactFor(a, m.part);
            const float loud = imp == Impact::Glass ? 0.9f : imp == Impact::Armor ? 0.8f : 0.6f;
            if (inside) {
                const V3 wp = a.toWorld(m.pos);
                const float side = clampv(dot(norm(wp - eye), right), -1, 1);
                const float near = clampv(3.0f / std::max(len(wp - eye), 1.0f), 0.25f, 1.0f);
                queueInterior(impactPatch(imp), loud * near, rnd.uni(), side * 0.8f, 0.12f);
            } else {
                const Spatial s = spatial(a.toWorld(m.pos), a.vel, 3.0f, loud * 0.7f, 1.0f);
                queue(impactPatch(imp), s, rnd.uni(), s.delay, false, 0.12f);
            }
        }
        if (a.gLoad > 4.5f && a.status == Status::Flying && inside) {
            creakTimer -= span;
            if (creakTimer <= 0) {
                queueInterior(creakPatch(), clampv((a.gLoad - 4.5f) * 0.18f, 0.05f, 0.5f), rnd.uni(), rnd.white() * 0.7f, 0.25f);
                creakTimer = rnd.uni() * 1.1f / (a.gLoad - 3.5f) + 0.12f;
            }
        }
    }
    pp.valid = true; pp.gear = a.gearPos; pp.flap = a.flapPos; pp.hook = a.hookPos; pp.brake = a.diveBrakePos;
    pp.wheels = a.wheelsOnDeck; pp.wire = a.trappedWire; pp.bomb = a.bombAboard; pp.seized = a.eng.seized; pp.st = a.status;
    pp.marks = a.marks.size(); pp.charge = a.chargeTimer;
    (void)local;

    // the loops
    if (!a.alive()) return;
    const float tas = a.tas;
    const float q = (tas / 120.0f) * (tas / 120.0f);
    const bool flying = a.status == Status::Flying;
    lt.wind = ins * std::pow(std::min(q, 4.0f), 0.8f) * 0.075f;
    lt.windF = 320 + 4.5f * tas;
    lt.whistle = ins * clampv((tas - 105) / 90, 0, 1.3f) * 0.022f;
    lt.whistleF = 1500 + 6 * tas;
    lt.buffet = ins * (clampv(a.buffet, 0, 1) * clampv(tas / 60, 0.3f, 1.5f) * 0.45f + (a.ias > a.def->vne ? 0.25f : 0.0f));
    lt.gearMotor = ins * (std::fabs(gearRate) > 0.01f ? 1.0f : 0.0f);
    lt.flapMotor = ins * (std::fabs(flapRate) > 0.01f ? 1.0f : 0.0f);
    lt.brakeMotor = ins * (std::fabs(brakeRate) > 0.01f ? 1.0f : 0.0f);
    lt.gearAir = a.def->fixedGear ? 0.0f : ins * a.gearPos * std::min(q, 3.0f) * 0.045f;
    lt.flapAir = ins * a.flapPos * std::min(q, 3.0f) * 0.035f;
    lt.diveBrake = (inside ? 1.0f : 0.5f) * a.diveBrakePos * std::min(q, 4.0f) * 0.08f;
    if (a.wheelsOnDeck || a.status == Status::OnDeck || a.status == Status::Trapped) {
        V3 rel = a.vel;
        if (a.carrierId >= 0 && a.carrierId < int(w.ships.size())) rel = rel - w.ships[size_t(a.carrierId)].velocity();
        const float gs = len(V3{rel.x, 0, rel.z});
        lt.roll = clampv(gs / 30.0f, 0, 1.5f) * 0.16f * (inside ? 1.0f : 0.5f);
        lt.rollRate = gs / 1.6f;
        if (a.trappedWire >= 0 && gs > 1) lt.wire = clampv(gs / 30.0f, 0, 1.2f) * 0.2f * (inside ? 1.0f : 0.7f);
    }
    if (a.onFire()) lt.fire = clampv(a.burnIntensity(), 0.2f, 1.0f) * 0.22f * (inside ? 1.0f : 0.6f);
    (void)flying;
}

// ---------------------------------------------------------------- wind over the deck, the ship, the sea
void SoundSynth::Impl::updateAmbience(const World& w) {
    float best = 1e9f; const Ship* near = nullptr;
    for (const Ship& s : w.ships) {
        const float d = len(V3{s.pos.x - eye.x, 0, s.pos.z - eye.z});
        if (d < s.length * 0.7f + 60 && d < best) { best = d; near = &s; }
    }
    if (near && eye.y < near->deckY + 35 && eye.y > near->deckY - 3) {
        const float rel = len(w.wind - near->velocity());
        lt.deckWind = clampv(rel / 15.0f, 0.2f, 2.0f) * 0.06f;
        lt.shipHum = near->hull == HullType::PT ? 0.0f : 0.05f;
    } else {
        const float h = eye.y - std::max(0.0f, w.groundHeight(eye.x, eye.z));
        if (h < 50 && w.groundHeight(eye.x, eye.z) <= 0) lt.sea = 0.02f * (1 - h / 50) * (1 - h / 50);
    }
}

// ---------------------------------------------------------------- loops
void SoundSynth::Impl::renderLoops(int n) {
    const float invFs = 1.0f / fs;
    for (int i = 0; i < n; ++i) {
        if (++loopCoef >= 64) {
            loopCoef = 0;
            fWind.set(sWind.v > 0 ? lt.windF : 500, 0.45f, fs);
            whistleWander += (rnd.white() * 0.02f - whistleWander * 0.01f);
            fWhistle.set(lt.whistleF * (1 + whistleWander * 0.05f), 9.0f, fs);
            if (rnd.uni() < 0.02f) gustT = 0.6f + 0.8f * rnd.uni();
            if (rnd.uni() < 0.01f) seaAmT = 0.5f + rnd.uni();
        }
        gust += (gustT - gust) * 0.00008f;
        seaAm += (seaAmT - seaAm) * 0.00005f;
        float in = 0, ext = 0;
        const float wv = sWind(lt.wind);
        if (wv > 1e-5f) {
            const float p = rnd.pink();
            in += (fWind.band(p) * 1.6f + fWind2.low(p) * 0.35f) * wv * gust;
        }
        const float wh = sWhistle(lt.whistle);
        if (wh > 1e-5f) in += fWhistle.band(rnd.white()) * wh * 3.0f;
        const float bf = sBuffet(lt.buffet);
        if (bf > 1e-5f) {
            phBuffet += double((9.0f + 5.0f * rnd.uni()) * invFs);
            const float am = 0.5f + 0.5f * sinTurn(float(phBuffet));
            in += fBuffet.low(rnd.white() * 6.0f) * bf * (0.3f + am);
        }
        const float gm = sGearM(lt.gearMotor);
        if (gm > 1e-5f) {
            phGear += double(380.0f * invFs);
            in += (sinTurn(float(phGear)) * 0.6f + sinTurn(float(phGear) * 2.01f) * 0.25f + rnd.white() * 0.15f) * gm * 0.045f;
        }
        const float fm = sFlapM(lt.flapMotor);
        if (fm > 1e-5f) { phFlap += double(610.0f * invFs); in += (sinTurn(float(phFlap)) * 0.6f + sinTurn(float(phFlap) * 3.0f) * 0.15f) * fm * 0.03f; }
        const float bm = sBrakeM(lt.brakeMotor);
        if (bm > 1e-5f) { phBrake += double(520.0f * invFs); in += sinTurn(float(phBrake)) * bm * 0.03f; }
        const float ga = sGearAir(lt.gearAir);
        if (ga > 1e-5f) in += fGearAir.low(rnd.white()) * ga * 1.6f;
        const float fa = sFlapAir(lt.flapAir);
        if (fa > 1e-5f) in += fFlapAir.band(rnd.pink()) * fa * 2.0f;
        const float db = sDive(lt.diveBrake);
        if (db > 1e-5f) {
            phDiveAm += double(23.0f * invFs);
            in += fDive.band(rnd.white()) * db * 2.4f * (0.6f + 0.4f * sinTurn(float(phDiveAm)));
        }
        const float rl = sRoll(lt.roll);
        if (rl > 1e-5f) {
            phPlank += double(lt.rollRate * invFs);
            if (phPlank >= 1) { phPlank -= 1; plank = 1; }
            in += fRoll.low(rnd.pink() * 2.0f + plank * 6.0f) * rl;
            plank *= 0.996f;
        }
        const float wr = sWire(lt.wire);
        if (wr > 1e-5f) {
            phGroan += double(85.0f * invFs);
            in += fWire.band(rnd.white()) * wr * 1.4f + sinTurn(float(phGroan)) * wr * 0.35f;
        }
        const float fi = sFire(lt.fire);
        if (fi > 1e-5f) {
            if (rnd.uni() < 40.0f * invFs) fireClick += rnd.white() * 3.0f;
            fireClick *= 0.9f;
            in += fFire.low(rnd.pink() * 2.0f) * fi + fireClick * fi * 0.5f;
        }
        const float dw = sDeck(lt.deckWind);
        if (dw > 1e-5f) ext += fDeck.band(rnd.pink() * 2.0f) * dw * gust * 2.0f;
        const float hm = sHum(lt.shipHum);
        if (hm > 1e-5f) { phHum += double(41.0f * invFs); ext += (sinTurn(float(phHum)) + sinTurn(float(phHum) * 2.0f) * 0.4f) * hm * 0.6f; }
        const float se = sSea(lt.sea);
        if (se > 1e-5f) ext += fSea.low(rnd.pink() * 2.0f) * se * seaAm * 2.0f;
        inL[size_t(i)] += in; inR[size_t(i)] += in;
        extL[size_t(i)] += ext; extR[size_t(i)] += ext;
    }
}

void SoundSynth::Impl::render(float* out, int n) {
    extL.assign(size_t(n), 0.0f); extR.assign(size_t(n), 0.0f); inL.assign(size_t(n), 0.0f); inR.assign(size_t(n), 0.0f);
    // place what was queued this frame in time, then start whatever is due in this block
    for (Pend& p : pend) {
        p.at = clock + int64_t(p.frac * float(n)) + int64_t(p.delay * fs);
        waiting.push_back(p);
    }
    pend.clear();
    if (waiting.size() > kMaxWaiting) {
        std::nth_element(waiting.begin(), waiting.begin() + kMaxWaiting, waiting.end(), [](const Pend& x, const Pend& y) { return x.gain > y.gain; });
        waiting.resize(kMaxWaiting);
    }
    const int64_t blockEnd = clock + n;
    auto due = std::partition(waiting.begin(), waiting.end(), [blockEnd](const Pend& p) { return p.at >= blockEnd; });
    std::sort(due, waiting.end(), [](const Pend& x, const Pend& y) { return x.gain > y.gain; });
    int activeMinor = 0;
    for (size_t k = 0; k < shots.size(); ++k) activeMinor += shots[k].active() && shotMinor[k] ? 1 : 0;
    for (auto it = due; it != waiting.end(); ++it) {
        const Pend& p = *it;
        // a free voice, or else the quietest one this sound may take: any for a big sound, only a minor one for a minor
        // sound once the minor sounds have used their share
        const bool minorFull = p.minor && activeMinor >= kMinorVoices;
        int slot = -1; float quietest = 1e9f;
        for (int k = 0; k < int(shots.size()); ++k) {
            const OneShot& o = shots[size_t(k)];
            if (!o.active()) { if (!minorFull) { slot = k; quietest = -1; break; } continue; }
            if (minorFull && !shotMinor[size_t(k)]) continue;
            if (o.loudness() < quietest) { quietest = o.loudness(); slot = k; }
        }
        if (slot < 0 || (quietest >= 0 && quietest >= p.gain)) continue;
        if (shots[size_t(slot)].active() && shotMinor[size_t(slot)]) --activeMinor;
        shots[size_t(slot)].start(p.patch, p.gain, p.gl, p.gr, p.lp, p.pitch, p.at, p.seed, fs);
        shotInterior[size_t(slot)] = p.interior;
        shotMinor[size_t(slot)] = p.minor;
        if (p.minor) ++activeMinor;
    }
    waiting.erase(due, waiting.end());
    for (auto& e : engines) e->v.render(extL.data(), extR.data(), inL.data(), inR.data(), n);
    engines.erase(std::remove_if(engines.begin(), engines.end(), [](const std::unique_ptr<Slot>& s) { return s->v.finished(); }), engines.end());
    for (size_t k = 0; k < shots.size(); ++k)
        if (shots[k].active()) {
            if (shotInterior[k]) shots[k].render(inL.data(), inR.data(), n, clock);
            else shots[k].render(extL.data(), extR.data(), n, clock);
        }
    renderLoops(n);
    const float att = 1.0f - std::exp(-1.0f / (0.0015f * fs)), rel = 1.0f - std::exp(-1.0f / (0.25f * fs));
    for (int i = 0; i < n; ++i) {
        const float m = insideS(inside ? 1.0f : 0.0f);
        float eL = extL[size_t(i)], eR = extR[size_t(i)];
        const float mL = mufL.low(eL), mR = mufR.low(eR);
        eL += (mL * 0.55f - eL) * m;   // the canopy: outside sounds lose their top and some level
        eR += (mR * 0.55f - eR) * m;
        const float g = masterS(masterT) * kMasterGain;
        float L = dcL((inL[size_t(i)] + eL) * g), R = dcR((inR[size_t(i)] + eR) * g);
        const float pk = std::max(std::fabs(L), std::fabs(R));
        compEnv += (pk - compEnv) * (pk > compEnv ? att : rel);
        if ((i & 15) == 0) compGain = compEnv > 0.5f ? std::pow(0.5f / compEnv, 0.65f) : 1.0f;
        L *= compGain; R *= compGain;
        out[2 * i] = std::tanh(L * 1.1f) * 0.92f;
        out[2 * i + 1] = std::tanh(R * 1.1f) * 0.92f;
    }
    clock += n;
}

// ---------------------------------------------------------------- the public face
SoundSynth::SoundSynth(float rate) : p_(std::make_unique<Impl>(rate)) {}
SoundSynth::~SoundSynth() = default;
float SoundSynth::rate() const { return p_->fs; }

void SoundSynth::update(const World& w, const CameraState& cam, float dt, bool paused) {
    Impl& I = *p_;
    I.masterT = paused ? 0.0f : 1.0f;
    V3 f = norm(cam.fwd);
    V3 r = norm(cross(f, cam.up));
    if (!(len(r) > 0.5f)) r = {0, 0, 1};
    const V3 u = norm(cross(r, f));
    const Aircraft* pl = w.player >= 0 ? &w.ac(w.player) : nullptr;
    if (I.havePrev && dt > 1e-4f) {
        V3 v = (cam.eye - I.prevEye) / dt;
        if (len(v) > 400) v = pl ? pl->vel : V3{};   // a cut to another view
        I.vel = I.vel + (v - I.vel) * 0.3f;
    } else I.vel = pl ? pl->vel : V3{};
    I.prevEye = cam.eye; I.havePrev = true;
    I.eye = cam.eye; I.fwd = f; I.right = r; I.up = u;
    I.inside = pl && (cam.view == View::Cockpit || cam.view == View::Padlock) && pl->alive();
    if (paused) return;

    const float now = w.time;
    const bool fresh = I.lastTime < 0 || now < I.lastTime || now - I.lastTime > 2.0f || w.player != I.lastPlayer;
    const float span = fresh ? 0.0f : now - I.lastTime;
    if (fresh) {
        I.pp.valid = false;
        I.hist.clear();
        I.lastRadio = w.radio.empty() ? -1.0f : w.radio.back().time;
    }
    I.updateEngines(w);
    if (!fresh && span > 0) I.updateEvents(w, span);
    I.updatePlayer(w, span, fresh);
    I.updateAmbience(w);
    I.lastTime = now; I.lastPlayer = w.player;
}

void SoundSynth::render(float* out, int frames) { if (frames > 0) p_->render(out, frames); }

void SoundSynth::reset() {
    Impl& I = *p_;
    I.lastTime = -1; I.lastPlayer = -2; I.pp = Impl::Prev{}; I.hist.clear();
    for (auto& e : I.engines) e->v.fadeOut();
    I.pend.clear(); I.waiting.clear();
}

SoundSynth::Stats SoundSynth::stats() const {
    Stats s;
    s.engines = int(p_->engines.size());
    for (const OneShot& o : p_->shots) s.oneShots += o.active() ? 1 : 0;
    s.pending = int(p_->pend.size() + p_->waiting.size());
    return s;
}

}  // namespace fd
