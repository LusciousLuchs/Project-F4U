#include "Synth.hpp"

#include <algorithm>
#include <cmath>

namespace fd {
using namespace pac;

void SoundSynth::update(const World& w, const CameraState& cam, float dt, bool paused) {
    const Aircraft* a = w.player >= 0 ? &w.ac(w.player) : nullptr;
    rpmT_ = 0; thrT_ = 0; windT_ = 0; gunT_ = 0; rumbleT_ = 0; distF_ = 1;
    insideT_ = cam.view == View::Cockpit || cam.view == View::Padlock ? 1.0f : 0.0f;
    if (a && !paused) {
        const float d = len(a->pos - cam.eye);
        distF_ = clampf(30.0f / std::max(d, 30.0f), 0, 1);
        cylinders_ = a->def->engine.cylinders;
        if (a->eng.running && !a->eng.seized) { rpmT_ = a->eng.rpm; thrT_ = clampf(a->eng.power / std::max(a->def->engine.powerW, 1.0f), 0.08f, 1.2f); }
        windT_ = clampf(a->tas / 160.0f, 0, 1.4f) * (a->status == Status::Flying ? 1.0f : 0.4f);
        if (a->ctl.fire && a->controllable() && a->status == Status::Flying) {
            int live = 0; float rof = 0;
            for (size_t g = 0; g < a->def->guns.size(); ++g) if (a->gunUsable(int(g))) { ++live; rof = std::max(rof, a->def->guns[g].rof); }
            if (live) gunT_ = rof;
        }
        rumbleT_ = (a->wheelsOnDeck ? clampf(len(a->vel) / 30.0f, 0, 1) : 0) + (a->status == Status::Trapped ? 0.6f : 0);
    }
    // new explosions and flak near the eye: a thud scaled by distance (the sound arrives late from far bursts,
    // which we ignore)
    if (w.time < lastTime_) seenEffects_ = 0;
    lastTime_ = w.time;
    for (const Effect& e : w.effects) {
        if (e.age > dt * 1.5f + 1e-3f) continue;
        float k = 0;
        switch (e.kind) {
        case FxKind::Flak: k = 0.5f; break;
        case FxKind::Explosion: case FxKind::Fireball: case FxKind::DeckHit: k = 1.0f; break;
        case FxKind::TorpedoHit: case FxKind::BigSplash: k = 1.2f; break;
        case FxKind::HitSpark: k = 0.12f; break;
        default: break;
        }
        if (k <= 0) continue;
        const float d = len(e.pos - cam.eye);
        const float lvl = k * clampf(120.0f / std::max(d, 40.0f), 0, 1.5f);
        if (lvl > boom_) { boom_ = lvl; boomTone_ = e.kind == FxKind::HitSpark ? 900.0f : 55.0f + rng_.uniform() * 30; }
    }
}

void SoundSynth::render(float* out, int frames) {
    const float inv = 1.0f / rate_;
    const float k = 1 - std::exp(-inv * 8.0f);   // parameter smoothing per sample
    for (int i = 0; i < frames; ++i) {
        rpm_ += (rpmT_ - rpm_) * k; thr_ += (thrT_ - thr_) * k; wind_ += (windT_ - wind_) * k;
        inside_ += (insideT_ - inside_) * k; rumble_ += (rumbleT_ - rumble_) * k;
        gunRate_ = gunT_;
        // engine: firing pulses at rpm/60 * cylinders/2, shaped into a throaty buzz with harmonics and crackle
        const double fire = double(rpm_) / 60.0 * double(cylinders_) * 0.5;
        phase_ += fire * inv; if (phase_ > 1) phase_ -= std::floor(phase_);
        const float p = float(phase_);
        const float pulse = std::exp(-p * 9.0f) - 0.12f;
        const float noise = rng_.uniform() * 2 - 1;
        lpCrackle_ += (noise - lpCrackle_) * 0.35f;
        float eng = pulse * (0.55f + 0.45f * thr_) + lpCrackle_ * 0.18f * thr_ * std::exp(-p * 4.0f);
        eng *= clampf(rpm_ / 600.0f, 0, 1) * (0.35f + 0.5f * thr_);
        // propeller: a low beat at blade-passing frequency
        propPhase_ += double(rpm_) / 60.0 * 0.5 * 3.0 * inv; if (propPhase_ > 1) propPhase_ -= 1;
        const float prop = std::sin(float(propPhase_) * 2 * kPi) * 0.12f * clampf(rpm_ / 2000.0f, 0, 1);
        // wind: low-passed noise rising with airspeed; muffled inside the cockpit
        lpWind_ += (noise - lpWind_) * (0.02f + 0.06f * wind_);
        const float wnd = lpWind_ * wind_ * wind_ * 0.9f;
        // guns: a sharp crack at the rate of fire
        float gun = 0;
        if (gunRate_ > 0) {
            gunPhase_ += double(gunRate_) * 1.6 * inv;
            if (gunPhase_ > 1) gunPhase_ -= 1;
            const float gp = float(gunPhase_);
            gun = (rng_.uniform() * 2 - 1) * std::exp(-gp * 30.0f) * 0.9f + std::sin(gp * 2 * kPi * 3) * std::exp(-gp * 12.0f) * 0.4f;
        }
        // explosions / flak: decaying low thump plus noise
        boom_ *= 1 - inv * 5.0f;
        lpBoom_ += (noise - lpBoom_) * 0.05f;
        boomClock_ += inv; if (boomClock_ > 1000.0) boomClock_ -= 1000.0;
        const float boom = boom_ * (lpBoom_ * 1.6f + std::sin(float(boomClock_) * boomTone_ * 2 * kPi) * 0.4f);
        const float rumble = rumble_ * lpWind_ * 0.6f;
        const float engMix = (eng + prop) * (inside_ > 0.5f ? 1.0f : 0.35f + 0.65f * distF_);
        float s = engMix * 0.55f + wnd * (1 - 0.5f * inside_) + gun * (0.45f + 0.2f * inside_) + boom + rumble;
        s = std::tanh(s * 1.3f) * 0.8f;
        out[2 * i] = s; out[2 * i + 1] = s;
    }
}

}  // namespace fd
