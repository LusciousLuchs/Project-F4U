// Sound check: flies scripted scenarios through the sim and the camera rig and renders what the sound synth
// makes of them to WAV files, with a level report per second. Used to tune the procedural sound.
//
//   cmake --build build --target fd_sound && ./build/fd_sound out_dir [scenario ...]
//
// Scenarios: launch, flyby, dogfight, dive, recovery, flak, deck. With none named, all of them.
#include "AI.hpp"
#include "CameraRig.hpp"
#include "GameState.hpp"
#include "Mission.hpp"
#include "Synth.hpp"
#include "SynthVoices.hpp"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <memory>
#include <string>
#include <vector>

using namespace pac;
using fd::CameraState;
using fd::PointerState;
using fd::SoundSynth;
using fd::View;

namespace {

constexpr float kDt = 1.0f / 240.0f;
constexpr int kSub = 4;          // sim steps per frame: 60 frames a second
constexpr int kRate = 44100;
constexpr int kFrame = kRate / 60;

void groups(World& w) {
    w.wind = {-4.1f, 0, 0.3f};
    w.addCarrierGroup(Nation::USN, {0, 0, 0}, 0, 22);
    w.addCarrierGroup(Nation::IJN, {0, 0, 150000}, 0, 22);
}

bool writeWav(const std::string& path, const std::vector<float>& st) {
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    const uint32_t frames = uint32_t(st.size() / 2), bytes = frames * 4;
    auto u32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, f); };
    auto u16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, f); };
    std::fwrite("RIFF", 1, 4, f); u32(36 + bytes); std::fwrite("WAVEfmt ", 1, 8, f);
    u32(16); u16(1); u16(2); u32(kRate); u32(kRate * 4); u16(4); u16(16);
    std::fwrite("data", 1, 4, f); u32(bytes);
    std::vector<int16_t> pcm(st.size());
    for (size_t i = 0; i < st.size(); ++i) pcm[i] = int16_t(std::lround(std::fmax(-1.0f, std::fmin(1.0f, st[i])) * 32767.0f));
    std::fwrite(pcm.data(), 2, pcm.size(), f);
    std::fclose(f);
    return true;
}

struct SoundCase {
    const char* name; const char* what;
    float seconds;
    std::function<void(World&, Mission&, CameraState&)> setup;
    // per frame, before the sim steps: steer the scene or the camera; return false to end early
    std::function<bool(World&, Mission&, CameraState&, float t)> frame;
    bool customCamera = false;
};

void render(const SoundCase& sc, const std::string& dir) {
    World w; Mission m; CameraState cam; PointerState ptr;
    sc.setup(w, m, cam);
    SoundSynth syn{float(kRate)};
    std::vector<float> out, buf(size_t(kFrame) * 2);
    const int frames = int(sc.seconds * 60);
    double secSum = 0, secPeak = 0, allSum = 0, allPeak = 0;
    int maxEng = 0, maxShots = 0;
    float nearest = 1e9f;
    double synthSec = 0, updSec = 0;
    std::printf("%s: %s\n", sc.name, sc.what);
    for (int f = 0; f < frames; ++f) {
        const float t = float(f) / 60.0f;
        if (sc.frame && !sc.frame(w, m, cam, t)) break;
        for (int k = 0; k < kSub; ++k) { w.step(kDt); if (m.type != MissionType::COUNT) updateMission(w, m, kDt); }
        if (!sc.customCamera) fd::updateCamera(cam, w, 1.0f / 60.0f, ptr);
        const auto c0 = std::chrono::steady_clock::now();
        syn.update(w, cam, 1.0f / 60.0f, false);
        updSec += std::chrono::duration<double>(std::chrono::steady_clock::now() - c0).count();
        syn.render(buf.data(), kFrame);
        synthSec += std::chrono::duration<double>(std::chrono::steady_clock::now() - c0).count();
        out.insert(out.end(), buf.begin(), buf.end());
        const auto s = syn.stats();
        for (auto& a : w.aircraft) if (a->alive() && a->id != w.player) nearest = std::min(nearest, len(a->pos - cam.eye));
        if (w.player >= 0) nearest = std::min(nearest, sc.customCamera ? len(w.ac(w.player).pos - cam.eye) : 1e9f);
        maxEng = std::max(maxEng, s.engines); maxShots = std::max(maxShots, s.oneShots);
        for (float v : buf) { secSum += double(v) * v; secPeak = std::max(secPeak, double(std::fabs(v))); }
        if ((f + 1) % 60 == 0) {
            const double rms = std::sqrt(secSum / (kFrame * 120.0));
            const Aircraft* p = w.player >= 0 ? &w.ac(w.player) : nullptr;
            std::printf("  %3d s  rms %5.1f dBFS  peak %5.1f dBFS  %s  eng %d shots %d", (f + 1) / 60, 20 * std::log10(rms + 1e-9),
                        20 * std::log10(secPeak + 1e-9), "", s.engines, s.oneShots);
            std::printf("  near %4.0f m", nearest); nearest = 1e9f;
            if (p) std::printf("  | %.0f m %.0f kt %.0f rpm %s", p->pos.y, p->ias / kKnot, p->eng.rpm, p->statusLine().c_str());
            std::printf("\n");
            if (std::getenv("FD_SOUND_FLEET")) for (auto& a : w.aircraft) std::printf("      #%d %s %.0f m %s\n", a->id, a->callsign.c_str(), a->pos.y, a->statusLine().c_str());
            allSum += secSum; allPeak = std::max(allPeak, secPeak); secSum = 0; secPeak = 0;
        }
    }
    const double rms = std::sqrt(allSum / std::max<double>(1, double(out.size())));
    std::printf("  overall rms %.1f dBFS, peak %.1f dBFS, up to %d engines and %d one-shots; synth %.1f%% of real time (update %.1f%%)\n", 20 * std::log10(rms + 1e-9),
                20 * std::log10(allPeak + 1e-9), maxEng, maxShots, 100.0 * synthSec / (double(out.size()) / 2 / kRate), 100.0 * updSec / (double(out.size()) / 2 / kRate));
    const std::string path = dir + "/" + sc.name + ".wav";
    if (!writeWav(path, out)) std::printf("  could not write %s\n", path.c_str());
}

// Run the sim (without sound) until the condition holds or the time runs out.
void skipUntil(World& w, Mission& m, float maxSeconds, const std::function<bool()>& cond) {
    for (int i = 0; i < int(maxSeconds / kDt) && !cond(); ++i) { w.step(kDt); if (m.type != MissionType::COUNT) updateMission(w, m, kDt); }
}

std::vector<SoundCase> scenarios() {
    std::vector<SoundCase> v;
    const MissionType none = MissionType::COUNT;

    v.push_back({"launch", "F4U deck launch from the cockpit: start-up idle, run-up, the deck run, climb-out, gear up", 30,
        [](World& w, Mission& m, CameraState& cam) {
            setupMission(w, m, MissionType::DeckLaunch, Type::F4U, 3);
            w.playerAutopilot = true;
            cam.view = View::Cockpit;
        }, nullptr});

    v.push_back({"flyby", "F4U at full power passing a camera 25 m off its track at 30 m, then an A6M the other way", 20,
        [none](World& w, Mission& m, CameraState& cam) {
            m.type = none;
            w.wind = {};
            w.player = w.spawn(Type::F4U, Nation::USN, "Corsair");
            w.ac(w.player).placeFlying({-1400, 40, 0}, 0, 160, 1.0f);
            const int z = w.spawn(Type::A6M, Nation::IJN, "Zero");
            w.ac(z).placeFlying({1900, 40, 60}, kPi, 140, 1.0f);
            cam.view = View::Tower;
            cam.eye = {0, 30, 25};
        },
        [](World& w, Mission&, CameraState& cam, float) {
            // hold each on its track: 40 m up, the Corsair at z 0 and the Zero at z 60 (the camera is at z 25)
            for (auto& a : w.aircraft) {
                a->ctl.throttle = 1.0f;
                const float dirX = a->vel.x >= 0 ? 1.0f : -1.0f, zT = a->def->type == Type::F4U ? 0.0f : 60.0f;
                steerTo(*a, norm(V3{dirX, (40 - a->pos.y) * 0.004f - a->vel.y * 0.002f, (zT - a->pos.z) * 0.006f - a->vel.z * 0.004f}), 3.0f, 0.5f);
            }
            // keep looking at whichever aircraft is nearer
            const Aircraft* best = nullptr; float bd = 1e9f;
            for (auto& a : w.aircraft) { const float d = len(a->pos - cam.eye); if (d < bd) { bd = d; best = a.get(); } }
            if (best) { cam.fwd = norm(best->pos - cam.eye); cam.up = {0, 1, 0}; }
            return true;
        }, true});

    v.push_back({"dogfight", "F4U firing bursts into an A6M with another A6M on its own tail, chase view: guns, hits both ways, rounds cracking past", 30,
        [none](World& w, Mission& m, CameraState& cam) {
            m.type = none;
            groups(w);
            const V3 base{0, 2500, 60000};
            const int z1 = w.spawn(Type::A6M, Nation::IJN, "Zero");
            w.ac(z1).placeFlying(base + V3{260, 0, 0}, 0, 125, 0.8f);
            w.player = w.spawn(Type::F4U, Nation::USN, "Corsair");
            w.ac(w.player).placeFlying(base, 0, 135, 0.8f);
            const int z2 = w.spawn(Type::A6M, Nation::IJN, "Zero");
            w.ac(z2).placeFlying(base + V3{-300, 20, 15}, 0, 140, 1.0f);
            auto p = std::make_unique<AIPilot>(); p->id = z2; p->role = Role::Fighter; p->skill = 0.85f; p->recover = false; p->target = w.player;
            p->state = AIState::Engage;
            w.ai[size_t(z2)] = std::move(p);
            cam.view = View::Chase;
        },
        [](World& w, Mission&, CameraState&, float t) {
            Aircraft& pl = w.ac(w.player);
            Aircraft& z1 = w.ac(0);
            if (z1.controllable()) { steerTo(z1, norm(V3{1, 0.0f, 0.15f * std::sin(t * 0.4f)}), 2.5f); z1.ctl.throttle = 0.8f; }
            if (pl.controllable()) {
                steerTo(pl, norm(z1.pos + z1.vel * 0.6f - pl.pos), 4.0f, 0.5f);
                holdSpeed(pl, 135);
                pl.ctl.fire = std::fmod(t, 2.6f) > 1.2f && std::fmod(t, 2.6f) < 2.3f && z1.alive();
            }
            return true;
        }});

    v.push_back({"dive", "SBD dive-bombing the IJN carrier from the cockpit: flak, dive brakes, release, pull-out", 45,
        [none](World& w, Mission& m, CameraState& cam) {
            m.type = none;
            groups(w);
            const int ijn = w.carrierOf(Nation::IJN);
            const Ship& cv = w.ships[size_t(ijn)];
            int lead = -1;
            for (int i = 0; i < 3; ++i) {
                const int id = w.spawn(Type::SBD, Nation::USN, "Dauntless");
                w.ac(id).placeFlying(cv.pos + V3{-2500.0f - 60.0f * float(i), 4300, -9000.0f + 40.0f * float(i)}, kPi / 2, 150 * kKnot, 0.8f);
                auto p = std::make_unique<AIPilot>(); p->id = id; p->role = Role::DiveBomber; p->skill = 0.6f; p->cruiseAlt = 4300; p->targetShip = ijn; p->recover = false;
                if (lead < 0) lead = id; else { p->leader = lead; p->slot = {-60, 0, i == 1 ? -45.0f : 45.0f}; }
                w.ai[size_t(id)] = std::move(p);
            }
            w.player = lead; w.playerAutopilot = true;
            // fly in silence to about twenty seconds before the dive
            skipUntil(w, m, 300, [&w, lead] { return w.ai[size_t(lead)]->state == AIState::Dive; });
            cam.view = View::Cockpit;
        }, nullptr});

    v.push_back({"recovery", "F4U carrier landing from the cockpit: approach, gear and flaps, the cut, the trap", 50,
        [](World& w, Mission& m, CameraState& cam) {
            setupMission(w, m, MissionType::Recovery, Type::F4U, 11);
            w.playerAutopilot = true;
            skipUntil(w, m, 120, [&w] { const Aircraft& a = w.ac(w.player); return len(a.pos - w.carrierShip().pos) < 3200; });
            cam.view = View::Cockpit;
        },
        [](World& w, Mission&, CameraState&, float) {
            Aircraft& a = w.ac(w.player);
            if (a.trappedWire >= 0 && len(a.vel - w.carrierShip().velocity()) < 2) a.ctl.brakes = true;
            return true;
        }});

    v.push_back({"flak", "B5N torpedo run on the USN carrier from the chase view: the task group's AA at full song", 40,
        [none](World& w, Mission& m, CameraState& cam) {
            m.type = none;
            groups(w);
            const int usn = w.carrierOf(Nation::USN);
            const Ship& cv = w.ships[size_t(usn)];
            const int id = w.spawn(Type::B5N, Nation::IJN, "Kate");
            w.ac(id).placeFlying(cv.pos + V3{3500, 300, 3500}, -kPi * 0.75f, 70, 0.9f);
            auto p = std::make_unique<AIPilot>(); p->id = id; p->role = Role::TorpedoBomber; p->skill = 0.7f; p->targetShip = usn; p->recover = false;
            w.ai[size_t(id)] = std::move(p);
            w.player = id; w.playerAutopilot = true;
            cam.view = View::Chase;
        }, nullptr});

    v.push_back({"deck", "the USN deck during a launch, heard from the island: three Corsairs run up and go, wind over the deck", 40,
        [none](World& w, Mission& m, CameraState& cam) {
            m.type = none;
            groups(w);
            Ship& cv = w.ships[size_t(w.carrierOf(Nation::USN))];
            for (int i = 0; i < 3; ++i) {
                const int id = w.spawn(Type::F4U, Nation::USN, "Corsair");
                Aircraft& a = w.ac(id);
                a.homeShip = cv.id;
                a.placeOnDeck(cv.toWorld({cv.deckAft + 22 + 20.0f * float(2 - i), cv.deckY, 0}), cv.heading, cv.velocity());
                auto p = std::make_unique<AIPilot>(); p->id = id; p->role = Role::Patrol; p->recover = false; p->cruiseAlt = 1500;
                p->patrolCenter = cv.pos; p->launchAt = 4.0f + 11.0f * float(i);
                w.ai[size_t(id)] = std::move(p);
                if (i == 0) w.player = id;
            }
            w.playerAutopilot = true;
            cam.view = View::Tower;
        },
        [](World& w, Mission&, CameraState& cam, float) {
            // standing at the deck edge abreast the island, looking aft along the deck
            const Ship& cv = w.ships[size_t(w.carrierOf(Nation::USN))];
            cam.eye = cv.toWorld({20, cv.deckY + 3, 14});
            cam.fwd = norm(cv.toWorld({-60, cv.deckY, 0}) - cam.eye); cam.up = {0, 1, 0};
            return true;
        }, true});
    return v;
}

}  // namespace

// One engine on its own at a fixed state, gain 1 (8 m away, or the cockpit): for tuning the voice.
int engineLab(int argc, char** argv) {
    if (argc < 10) { std::printf("usage: fd_sound engine f4u|sbd|a6m|b5n rpm load thrust speed interior seconds out.wav\n"); return 2; }
    const Type t = typeFromKey(argv[2]);
    const AircraftDef& def = aircraftDef(t);
    fd::EngineVoice v;
    v.init(fd::engineProfile(t), float(kRate), 7);
    fd::EngineVoice::Params p;
    p.rpm = float(std::atof(argv[3])); p.load = float(std::atof(argv[4])); p.thrust = float(std::atof(argv[5]));
    p.speed = float(std::atof(argv[6])); p.interior = std::atoi(argv[7]) != 0;
    p.firing = true; p.propGear = def.engine.propGear; p.blades = def.shape.blades; p.rpmMax = def.engine.rpmMax;
    p.gainL = p.gainR = 1; p.lpHz = 16000; p.propDir = 1;
    v.setTarget(p);
    const int n = int(std::atof(argv[8]) * kRate);
    std::vector<float> L(size_t(n), 0.0f), R(size_t(n), 0.0f), st(size_t(n) * 2);
    v.render(L.data(), R.data(), L.data(), R.data(), n);
    double sum = 0, pk = 0;
    for (int i = 0; i < n; ++i) { st[2 * size_t(i)] = L[size_t(i)]; st[2 * size_t(i) + 1] = R[size_t(i)]; sum += double(L[size_t(i)]) * L[size_t(i)]; pk = std::max(pk, double(std::fabs(L[size_t(i)]))); }
    std::printf("rms %.3f (%.1f dB) peak %.3f\n", std::sqrt(sum / n), 20 * std::log10(std::sqrt(sum / n) + 1e-9), pk);
    return writeWav(argv[9], st) ? 0 : 1;
}

// One one-shot on its own at gain 1: for tuning the patches.
int patchLab(int argc, char** argv) {
    if (argc < 5) { std::printf("usage: fd_sound patch gun|thump|flak|explosion|splash|torpedo|impact|crack|touchdown|tyre|wire|clunk|creak|radio|grind|crash param out.wav [repeat_hz count]\n"); return 2; }
    const std::string k = argv[2];
    const float x = float(std::atof(argv[3]));
    fd::Patch pt;
    if (k == "gun") pt = fd::gunPatch(x); else if (k == "thump") pt = fd::gunThumpPatch(x); else if (k == "flak") pt = fd::flakPatch(x);
    else if (k == "explosion") pt = fd::explosionPatch(x); else if (k == "splash") pt = fd::splashPatch(x); else if (k == "torpedo") pt = fd::torpedoHitPatch();
    else if (k == "impact") pt = fd::impactPatch(fd::Impact(int(x))); else if (k == "crack") pt = fd::crackPatch(); else if (k == "touchdown") pt = fd::touchdownPatch(x);
    else if (k == "tyre") pt = fd::tyrePatch(); else if (k == "wire") pt = fd::wireCatchPatch(); else if (k == "clunk") pt = fd::clunkPatch(x);
    else if (k == "creak") pt = fd::creakPatch(); else if (k == "radio") pt = fd::radioPatch(); else if (k == "grind") pt = fd::grindPatch(); else pt = fd::crashPatch();
    const float rate = argc > 6 ? float(std::atof(argv[5])) : 1.0f;
    const int count = argc > 6 ? std::atoi(argv[6]) : 1;
    const int n = int((float(count) / rate + pt.dur + 0.2f) * kRate);
    std::vector<float> L(size_t(n), 0.0f), R(size_t(n), 0.0f), st(size_t(n) * 2);
    std::vector<fd::OneShot> shots(static_cast<size_t>(count));
    for (int c = 0; c < count; ++c) shots[size_t(c)].start(pt, 1, 0.7071f, 0.7071f, 16000, 1.0f + 0.04f * float((c * 7) % 5 - 2) / 2, int64_t(float(c) / rate * kRate), uint32_t(c + 1), float(kRate));
    for (auto& o : shots) o.render(L.data(), R.data(), n, 0);
    double sum = 0, pk = 0;
    for (int i = 0; i < n; ++i) { st[2 * size_t(i)] = L[size_t(i)]; st[2 * size_t(i) + 1] = R[size_t(i)]; sum += double(L[size_t(i)]) * L[size_t(i)]; pk = std::max(pk, double(std::fabs(L[size_t(i)]))); }
    std::printf("rms %.3f peak %.3f\n", std::sqrt(sum / n), pk);
    return writeWav(argv[4], st) ? 0 : 1;
}

int main(int argc, char** argv) {
    if (argc < 2) { std::printf("usage: fd_sound out_dir [scenario ...]\n       fd_sound engine ...\n"); return 2; }
    if (std::strcmp(argv[1], "engine") == 0) return engineLab(argc, argv);
    if (std::strcmp(argv[1], "patch") == 0) return patchLab(argc, argv);
    const std::string dir = argv[1];
    for (const SoundCase& sc : scenarios()) {
        bool want = argc == 2;
        for (int i = 2; i < argc; ++i) want |= std::strcmp(argv[i], sc.name) == 0;
        if (want) render(sc, dir);
    }
    return 0;
}
