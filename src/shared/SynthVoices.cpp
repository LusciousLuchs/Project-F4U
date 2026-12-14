#include "SynthVoices.hpp"

#include "Aircraft.hpp"

#include <algorithm>
#include <cmath>

namespace fd {
using namespace dsp;

namespace {
float decayPerSample(float tau, float fs) { return tau <= 0 ? 0.0f : std::exp(-1.0f / (tau * fs)); }
float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
}  // namespace

// ---------------------------------------------------------------- engine profiles
EngineProfile engineProfile(pac::Type t) {
    EngineProfile p;
    switch (t) {
    case pac::Type::F4U:   // P&W R-2800 Double Wasp: 18 cylinders, deep and smooth, a heavy bass
        p.cylinders = 18;
        p.form[0] = 105; p.form[1] = 310; p.form[2] = 740; p.form[3] = 1750;
        p.formQ[0] = 0.9f; p.formQ[1] = 1.1f; p.formQ[2] = 1.2f; p.formQ[3] = 1.0f;
        p.formG[0] = 0.55f; p.formG[1] = 0.35f; p.formG[2] = 0.16f; p.formG[3] = 0.07f;
        p.sub = 1.0f; p.bark = 0.35f; p.rasp = 0.32f; p.cylVar = 0.07f; p.clatter = 0.05f;
        p.superRatio = 7.6f; p.whine = 0.012f; p.gearMesh = 38; p.gearWhine = 0.006f; p.level = 1.0f;
        break;
    case pac::Type::SBD:   // Wright R-1820 Cyclone: 9 cylinders in one row, the lumpiest, a loud crackling exhaust
        p.cylinders = 9;
        p.form[0] = 95; p.form[1] = 280; p.form[2] = 680; p.form[3] = 1600;
        p.formQ[0] = 0.9f; p.formQ[1] = 1.1f; p.formQ[2] = 1.2f; p.formQ[3] = 1.0f;
        p.formG[0] = 0.55f; p.formG[1] = 0.42f; p.formG[2] = 0.2f; p.formG[3] = 0.1f;
        p.sub = 1.05f; p.bark = 0.6f; p.rasp = 0.48f; p.cylVar = 0.14f; p.clatter = 0.07f;
        p.superRatio = 7.1f; p.whine = 0.008f; p.gearMesh = 32; p.gearWhine = 0.005f; p.level = 1.0f;
        break;
    case pac::Type::A6M:   // Nakajima Sakae / Hikari: 14 cylinders, smaller and higher-pitched
    case pac::Type::B5N:
    default:
        p.cylinders = 14;
        p.form[0] = 125; p.form[1] = 370; p.form[2] = 880; p.form[3] = 2100;
        p.formQ[0] = 0.9f; p.formQ[1] = 1.1f; p.formQ[2] = 1.2f; p.formQ[3] = 1.0f;
        p.formG[0] = 0.45f; p.formG[1] = 0.4f; p.formG[2] = 0.2f; p.formG[3] = 0.09f;
        p.sub = 0.9f; p.bark = 0.5f; p.rasp = 0.42f; p.cylVar = 0.09f; p.clatter = 0.07f;
        p.superRatio = 7.0f; p.whine = 0.011f; p.gearMesh = 34; p.gearWhine = 0.006f; p.level = 0.95f;
        break;
    }
    return p;
}

// ---------------------------------------------------------------- engine voice
// Each firing is a short exhaust pulse (an impulse through two one-pole low passes: an alpha-function pulse a
// millisecond or so long, sharper under load), so most of the energy sits at the firing frequency and its first few
// harmonics, as in a recording. Fixed cylinder-to-cylinder differences in strength and timing make the lumpy,
// throbbing beat of a radial at the cam rate; a burst of gas noise with each pulse makes the rasp; a soft
// saturation makes the growl at full power. The cowling and collector ring colour it gently (low-Q bands).
namespace {
// the propeller's harmonics fall off as 1 / h^1.25
const float kHarmW[12] = {1.0f, 0.4204f, 0.2533f, 0.1768f, 0.1337f, 0.1065f, 0.0878f, 0.0743f, 0.0642f, 0.0562f, 0.0499f, 0.0447f};
}  // namespace

void EngineVoice::init(const EngineProfile& prof, float fs, uint32_t seed) {
    pr_ = prof; fs_ = fs; rnd_ = Noise(seed);
    for (int c = 0; c < pr_.cylinders; ++c) {
        cyl_[c] = std::max(0.4f, 1.0f + pr_.cylVar * 1.6f * rnd_.white());
        off_[c] = pr_.cylVar * 0.5f * rnd_.white();
    }
    for (int c = 0; c < pr_.cylinders; ++c) deadOrder_[c] = c;
    for (int c = pr_.cylinders - 1; c > 0; --c) std::swap(deadOrder_[c], deadOrder_[int(rnd_.uni() * float(c + 1)) % (c + 1)]);
    dGas_ = decayPerSample(0.0013f, fs); dClat_ = decayPerSample(0.0009f, fs); dPop_ = decayPerSample(0.012f, fs);
    rpm_.set(0.05f, fs); load_.set(0.12f, fs); dop_.set(0.12f, fs); gl_.set(0.03f, fs); gr_.set(0.03f, fs);
    thrust_.set(0.15f, fs); speed_.set(0.2f, fs); fade_.set(0.25f, fs); rough_.set(0.3f, fs); propDir_.set(0.05f, fs);
    aeroG_.set(0.1f, fs);
    for (int h = 0; h < 12; ++h) { propHarmPh_[h] = rnd_.uni(); propAm_[h] = propAmT_[h] = 1; }
    dc_.set(22, fs); gasHp_.set(700, fs); popLp_.set(900, fs);
    clatHp_.set(3800, 0.9f, fs);
    inLp_.set(1100, 0.65f, fs); inLp2_.set(2400, 0.6f, fs);
    absorb_.set(16000, fs); absorb2_.set(16000, fs);
    coeffs();
}

void EngineVoice::coeffs() {
    const float d = clampf(dop_.v, 0.5f, 2.0f);
    for (int i = 0; i < 4; ++i) form_[i].set(pr_.form[i] * d, pr_.formQ[i], fs_);
    const float firing = std::max(rpm_.v, 60.0f) / 120.0f * float(pr_.cylinders) * d;
    const float load = clampf(load_.v, 0, 1.2f);
    // the pulse: about half the firing interval long at idle, sharper with load
    const float fc = std::min((0.42f + 0.55f * load) * firing + 40.0f, 0.2f * fs_) * (0.8f + 0.4f * pr_.bark);
    pulse1_.set(fc, fs_); pulse2_.set(fc * 1.3f, fs_);
    pulseNorm_ = 2.718f / std::max(pulse1_.a, 1e-4f);
    gasBp_.set(1400.0f * d, 0.6f, fs_);
    swish_.set((420.0f + 2.2f * speed_.v) * d, 0.75f, fs_);
    aero_.set((260.0f + 6.0f * speed_.v) * d, 0.5f, fs_);
    absorb_.set(tgt_.lpHz, fs_); absorb2_.set(tgt_.lpHz * 1.6f, fs_);
}

void EngineVoice::fire() {
    const int n = pr_.cylinders;
    const int c = int(k_ % n);
    bool dead = false;
    for (int i = 0; i < std::min(tgt_.deadCylinders, n); ++i) if (deadOrder_[i] == c) dead = true;
    const float rough = rough_.v;
    const float load = clampf(load_.v, 0, 1.3f);
    const float rpmFrac = clampf(rpm_.v / std::max(tgt_.rpmMax, 1.0f), 0, 1.4f);
    bool miss = dead || !tgt_.firing || rnd_.uni() < rough * 0.25f;
    // closed throttle at high rpm (a dive, a chop on the approach): lean misfires and exhaust pops
    const float overrun = clampf((0.2f - load) / 0.2f, 0, 1) * clampf((rpmFrac - 0.4f) / 0.4f, 0, 1);
    if (!miss && rnd_.uni() < overrun * 0.18f) miss = true;
    if (tgt_.firing && !dead && rnd_.uni() < overrun * 0.03f) popImp_ += 2.0f + 2.0f * rnd_.uni();
    if (miss) { gas_ += 0.05f; imp_ -= 0.05f; return; }   // a dead cylinder pumps a little air
    // idle is lumpier than full power: the mixture and timing settle as the revs come up
    const float spread = 0.07f + 0.2f * clampf(1.0f - rpmFrac * 1.6f, 0, 1) + 0.3f * rough;
    const float a = cyl_[c] * (1.0f + spread * rnd_.white()) * (0.3f + 0.7f * load);
    imp_ += a;
    gas_ += a * (0.5f + 0.5f * rnd_.uni());
    clat_ += pr_.clatter * (0.5f + 0.5f * rnd_.uni());
}

void EngineVoice::render(float* extL, float* extR, float* inL, float* inR, int n) {
    if (!started_) {   // start at the target state instead of sweeping up from zero
        rpm_.v = tgt_.rpm; load_.v = tgt_.load; dop_.v = tgt_.doppler; gl_.v = tgt_.gainL; gr_.v = tgt_.gainR;
        thrust_.v = tgt_.thrust; speed_.v = tgt_.speed; rough_.v = tgt_.rough; propDir_.v = tgt_.propDir; aeroG_.v = tgt_.aeroGain;
        fade_.v = 0; started_ = true; coeffs();
    }
    const float fadeT = dying_ ? 0.0f : 1.0f;
    const float invFs = 1.0f / fs_;
    for (int i = 0; i < n; ++i) {
        if (++coefCount_ >= 32) {
            coefCount_ = 0; coeffs();
            // the propeller's harmonics wander a little in level: the blades meet gusts and the slipstream unevenly
            for (int h = 0; h < 12; ++h) if (rnd_.uni() < 0.03f) propAmT_[h] = 0.55f + 0.9f * rnd_.uni();
        }
        const float rpm = rpm_(tgt_.rpm), dop = dop_(tgt_.doppler), fade = fade_(fadeT);
        const float load = load_(tgt_.load); thrust_(tgt_.thrust); speed_(tgt_.speed); rough_(tgt_.rough);
        const float g0 = gl_(tgt_.gainL), g1 = gr_(tgt_.gainR), pdir = propDir_(tgt_.propDir), aeroG = aeroG_(tgt_.aeroGain);
        // the firing sequence: cylinders * rpm / 120 pulses a second (four-stroke)
        pos_ += double(rpm / 120.0f * float(pr_.cylinders) * dop * invFs);
        while (pos_ >= double(k_) + double(off_[k_ % pr_.cylinders] + jit_)) {
            fire();
            ++k_;
            jit_ = (0.02f + 0.08f * clampf(1.0f - rpm / 1200.0f, 0, 1) + 0.12f * rough_.v) * rnd_.white();
        }
        const float w = rnd_.white();
        // the exhaust pulse
        const float pulse = pulse2_(pulse1_(imp_)) * pulseNorm_ * (1.0f / 2.718f);
        imp_ = 0;
        float body = 0;
        for (int f = 0; f < 4; ++f) body += form_[f].band(pulse) * pr_.formG[f];
        const float gasN = gasBp_.band(w) * gas_; gas_ *= dGas_;
        const float rasp = gasHp_(gasN) * pr_.rasp * (0.5f + 0.8f * clampf(load, 0, 1.2f));
        const float pop = popLp_(popImp_ * rnd_.white() + popImp_ * 0.5f); popImp_ *= dPop_;
        const float clat = clatHp_.high(w) * clat_; clat_ *= dClat_;
        float exh = pulse * pr_.sub + body + rasp + pop;
        // growl: the pulses flatten a little at full power
        const float drive = 0.8f + 1.2f * clampf(load, 0, 1.2f);
        exh = std::tanh(exh * drive) / drive;
        exh = dc_(exh);
        // supercharger and reduction gear whine
        const float rps = rpm / 60.0f * dop;
        superPh_ += double(rps * pr_.superRatio * invFs); if (superPh_ > 1) superPh_ -= 1;
        gearPh_ += double(rps * tgt_.propGear * pr_.gearMesh * invFs); if (gearPh_ > 1) gearPh_ -= 1;
        const float boost = clampf(load, 0, 1.2f);
        const float whine = sinTurn(float(superPh_) * 8.0f) * pr_.whine * boost * boost + sinTurn(float(gearPh_)) * pr_.gearWhine * clampf(rpm / 1500.0f, 0, 1);
        const float eng = (exh + clat) * pr_.level + whine;
        // the propeller: blade-passing tone and its harmonics, and the swish of each blade
        const float bpf = rps * tgt_.propGear * float(tgt_.blades);
        propPh_ += double(bpf * invFs); if (propPh_ > 1) propPh_ -= 1;
        const float ph = float(propPh_);
        float tone = 0;
        for (int h = 1; h <= 12 && tgt_.blades > 0; ++h) {
            if (bpf * float(h) > 5000.0f) break;
            propAm_[h - 1] += (propAmT_[h - 1] - propAm_[h - 1]) * 0.0004f;
            tone += sinTurn(ph * float(h) + propHarmPh_[h - 1]) * propAm_[h - 1] * kHarmW[h - 1];
        }
        const float rpmFrac = clampf(rpm / std::max(tgt_.rpmMax, 1.0f), 0, 1.3f);
        const float propAmp = tgt_.blades > 0 ? (0.2f + 0.8f * clampf(thrust_.v, 0, 1.2f)) * rpmFrac * rpmFrac : 0.0f;
        const float c = 0.5f + 0.5f * sinTurn(ph + 0.25f);
        const float c2 = c * c;
        const float swish = swish_.band(rnd_.pink()) * (0.35f + 0.65f * c2 * c2) * 1.4f;
        const float prop = (tone * 0.3f + swish) * propAmp;
        // air rushing over the airframe
        const float sp = speed_.v / 130.0f;
        const float aero = aero_.band(rnd_.pink()) * std::min(sp * sp * std::sqrt(std::max(sp, 0.0f)), 3.0f) * 0.4f * aeroG;

        if (tgt_.interior) {
            // through the firewall and canopy: the low end and the prop beat, little of the rasp
            const float s = inLp_.low(eng * 0.9f + prop * 0.6f) + inLp2_.low(clat * 0.3f * pr_.level + whine * 0.7f + rasp * 0.15f);
            const float v = s * fade * 0.75f;
            haas_[haasPos_] = v;
            const float d = haas_[(haasPos_ + 64 - 18) & 63];   // ~0.4 ms: width from the two exhaust banks
            haasPos_ = (haasPos_ + 1) & 63;
            inL[i] += v * 0.75f + d * 0.25f;
            inR[i] += v * 0.25f + d * 0.75f;
        } else {
            const float s = absorb2_(absorb_(eng + prop * (0.5f + 1.0f * pdir) + aero)) * fade;
            extL[i] += s * g0;
            extR[i] += s * g1;
        }
    }
}

// ---------------------------------------------------------------- one-shots
void OneShot::start(const Patch& p, float gain, float gl, float gr, float lpHz, float pitch, int64_t at, uint32_t seed, float fs) {
    p_ = p; on_ = true; fs_ = fs; gain_ = gain; gl_ = gl; gr_ = gr; pitch_ = pitch; at_ = at; t_ = 0;
    len_ = int64_t(p.dur * fs);
    rnd_ = Noise(seed);
    nLp_ = Svf(); nLp_.set(p.nLP0 * pitch, 0.7f, fs);
    nHp_ = OnePoleHP(); nHp_.set(p.nHP * pitch, fs);
    rLp_ = OnePoleLP(); rLp_.set(p.rLP, fs);
    rHp_ = OnePoleHP(); rHp_.set(28, fs);
    absorb_ = OnePoleLP(); absorb_.set(lpHz, fs);
    cHp_ = OnePoleLP(); cHp_.set(1500, fs);
    nEnv_ = 0; dN_ = decayPerSample(p.nDec, fs);
    bEnv_ = 1; dB_ = decayPerSample(p.bDec, fs); bPh_ = 0;
    bSweep_ = 1; dBF_ = decayPerSample(std::max(p.bFTau, 1e-4f), fs);
    rEnv_ = 0; dR_ = decayPerSample(p.rDec, fs);
    cEnvRate_ = p.cRate; dC_ = decayPerSample(p.cDec, fs); click_ = 0;
    for (int m = 0; m < 4; ++m) { mEnv_[m] = 1; dM_[m] = decayPerSample(p.mDec[m], fs); mPh_[m] = rnd_.uni(); }
    am_ = 1; amT_ = 1;
}

bool OneShot::render(float* L, float* R, int n, int64_t blockStart) {
    if (!on_) return false;
    const float invFs = 1.0f / fs_;
    const int64_t nAtkS = std::max<int64_t>(1, int64_t(p_.nAtk * fs_)), rAtkS = std::max<int64_t>(1, int64_t(p_.rAtk * fs_));
    // each ingredient is skipped once it has died below hearing at this voice's level; the voice ends when all have
    const float floor = 2e-5f / std::max(gain_, 1e-6f);
    for (int i = 0; i < n; ++i) {
        if (blockStart + i < at_) continue;
        if (t_ >= len_) { on_ = false; return false; }
        const float t = float(t_) * invFs;
        bool alive = false;
        if ((t_ & 31) == 0) {
            nLp_.set((p_.nLP1 + (p_.nLP0 - p_.nLP1) * std::exp(-t / std::max(p_.nLPTau, 1e-4f))) * pitch_, 0.7f, fs_);
            amT_ = 0.65f + 0.35f * rnd_.uni();   // the rumble rolls
        }
        float s = 0;
        if (p_.nAmp > 0 && (t_ < nAtkS || nEnv_ * p_.nAmp > floor)) {
            if (t_ < nAtkS) nEnv_ = float(t_ + 1) / float(nAtkS); else nEnv_ *= dN_;
            s += nHp_(nLp_.low(rnd_.white())) * nEnv_ * p_.nAmp;
            alive = true;
        }
        if (p_.bAmp > 0 && bEnv_ * p_.bAmp > floor) {
            const float f = (p_.bF1 + (p_.bF0 - p_.bF1) * bSweep_) * pitch_;
            bSweep_ *= dBF_;
            bPh_ += double(f * invFs);
            s += sinTurn(float(bPh_ - std::floor(bPh_))) * bEnv_ * p_.bAmp;
            bEnv_ *= dB_;
            alive = true;
        }
        for (int m = 0; m < p_.modes; ++m) {
            if (mEnv_[m] * p_.mAmp[m] <= floor) continue;
            mPh_[m] += double(p_.mF[m] * pitch_ * invFs);
            s += sinTurn(float(mPh_[m] - std::floor(mPh_[m]))) * mEnv_[m] * p_.mAmp[m];
            mEnv_[m] *= dM_[m];
            alive = true;
        }
        if (p_.rAmp > 0 && (t_ < rAtkS || rEnv_ * p_.rAmp > floor)) {
            if (t_ < rAtkS) rEnv_ = float(t_ + 1) / float(rAtkS); else rEnv_ *= dR_;
            am_ += (amT_ - am_) * 0.0005f;
            s += rHp_(rLp_(rnd_.pink() * 3.0f)) * rEnv_ * p_.rAmp * am_;
            alive = true;
        }
        if (p_.cRate > 0 && (cEnvRate_ > 0.5f || std::fabs(click_) * p_.cAmp > floor)) {
            if (rnd_.uni() < cEnvRate_ * invFs) click_ += (0.4f + rnd_.uni()) * (rnd_.uni() < 0.5f ? -1.0f : 1.0f);
            cEnvRate_ *= dC_;
            const float c = click_ - cHp_(click_);
            s += c * p_.cAmp;
            click_ *= 0.86f;
            alive = true;
        }
        if (!alive && t_ > std::max(nAtkS, rAtkS)) { on_ = false; return false; }
        const float v = absorb_(s) * gain_;
        L[i] += v * gl_;
        R[i] += v * gr_;
        ++t_;
    }
    return true;
}

// ---------------------------------------------------------------- patches
Patch gunPatch(float cal) {
    // the muzzle blast: a few milliseconds of broadband crack, a short thump from the gas, and for the bigger guns a
    // rolling tail. The bigger the bore, the longer and lower each part.
    Patch p;
    if (cal < 9) {            // rifle calibre: a sharp, dry crack
        p.dur = 0.2f; p.nAmp = 1.0f; p.nAtk = 0.0001f; p.nDec = 0.004f; p.nLP0 = 12000; p.nLP1 = 3500; p.nLPTau = 0.006f; p.nHP = 500;
        p.bAmp = 0.3f; p.bF0 = 260; p.bF1 = 160; p.bFTau = 0.006f; p.bDec = 0.006f;
        p.modes = 1; p.mF[0] = 3300; p.mDec[0] = 0.006f; p.mAmp[0] = 0.08f;
        p.rAmp = 0.04f; p.rAtk = 0.002f; p.rDec = 0.04f; p.rLP = 600;
    } else if (cal < 16) {    // .50 / 13.2 mm: a hard, ripping hammer
        p.dur = 0.3f; p.nAmp = 1.1f; p.nAtk = 0.0001f; p.nDec = 0.006f; p.nLP0 = 9500; p.nLP1 = 2600; p.nLPTau = 0.008f; p.nHP = 280;
        p.bAmp = 0.45f; p.bF0 = 170; p.bF1 = 95; p.bFTau = 0.008f; p.bDec = 0.01f;
        p.modes = 1; p.mF[0] = 2500; p.mDec[0] = 0.008f; p.mAmp[0] = 0.08f;
        p.rAmp = 0.06f; p.rAtk = 0.002f; p.rDec = 0.07f; p.rLP = 500;
    } else if (cal < 30) {    // 20 / 25 mm cannon: a heavier, slower pounding
        p.dur = 0.5f; p.nAmp = 1.2f; p.nAtk = 0.0002f; p.nDec = 0.01f; p.nLP0 = 7000; p.nLP1 = 1500; p.nLPTau = 0.012f; p.nHP = 150;
        p.bAmp = 0.7f; p.bF0 = 110; p.bF1 = 62; p.bFTau = 0.012f; p.bDec = 0.022f;
        p.modes = 1; p.mF[0] = 1500; p.mDec[0] = 0.015f; p.mAmp[0] = 0.08f;
        p.rAmp = 0.12f; p.rAtk = 0.003f; p.rDec = 0.13f; p.rLP = 380;
    } else if (cal < 60) {    // 40 mm Bofors: "pom"
        p.dur = 0.9f; p.nAmp = 1.25f; p.nAtk = 0.0003f; p.nDec = 0.016f; p.nLP0 = 5000; p.nLP1 = 1000; p.nLPTau = 0.02f; p.nHP = 90;
        p.bAmp = 1.0f; p.bF0 = 75; p.bF1 = 46; p.bFTau = 0.02f; p.bDec = 0.05f;
        p.modes = 1; p.mF[0] = 860; p.mDec[0] = 0.07f; p.mAmp[0] = 0.06f;   // the empty case clanging out
        p.rAmp = 0.25f; p.rAtk = 0.005f; p.rDec = 0.25f; p.rLP = 260;
    } else if (cal < 140) {   // 75 mm to 12.7 cm: a heavy bang
        p.dur = 2.2f; p.nAmp = 1.45f; p.nAtk = 0.0004f; p.nDec = 0.035f; p.nLP0 = 4000; p.nLP1 = 600; p.nLPTau = 0.05f; p.nHP = 45;
        p.bAmp = 1.4f; p.bF0 = 52; p.bF1 = 32; p.bFTau = 0.04f; p.bDec = 0.12f;
        p.rAmp = 0.5f; p.rAtk = 0.01f; p.rDec = 0.6f; p.rLP = 170;
    } else {                  // a battleship's or cruiser's main battery: a huge, rolling boom
        p.dur = 5.0f; p.nAmp = 1.7f; p.nAtk = 0.0005f; p.nDec = 0.08f; p.nLP0 = 3000; p.nLP1 = 300; p.nLPTau = 0.12f; p.nHP = 25;
        p.bAmp = 2.0f; p.bF0 = 36; p.bF1 = 20; p.bFTau = 0.08f; p.bDec = 0.3f;
        p.rAmp = 0.9f; p.rAtk = 0.02f; p.rDec = 1.6f; p.rLP = 120;
    }
    return p;
}

Patch gunThumpPatch(float cal) {
    Patch p;
    p.dur = 0.12f;
    p.bAmp = cal < 9 ? 0.35f : cal < 16 ? 0.6f : 0.95f;
    p.bF0 = cal < 16 ? 95 : 70; p.bF1 = cal < 16 ? 60 : 45; p.bFTau = 0.01f; p.bDec = cal < 16 ? 0.025f : 0.045f;
    p.nAmp = 0.35f; p.nAtk = 0.0002f; p.nDec = 0.006f; p.nLP0 = 3500; p.nLP1 = 900; p.nLPTau = 0.008f; p.nHP = 250;
    p.modes = 2; p.mF[0] = cal < 16 ? 520 : 380; p.mF[1] = cal < 16 ? 1340 : 980; p.mDec[0] = 0.02f; p.mDec[1] = 0.012f;
    p.mAmp[0] = 0.12f; p.mAmp[1] = 0.07f;   // the gun bay and belt feed rattling
    return p;
}

Patch explosionPatch(float size) {
    const float s = clampf(size, 0.3f, 5.0f);
    Patch p;
    p.dur = 2.5f + 1.2f * s;
    p.nAmp = 1.5f + 0.2f * s; p.nAtk = 0.0005f; p.nDec = 0.04f + 0.03f * s; p.nLP0 = 7000; p.nLP1 = 500; p.nLPTau = 0.06f + 0.04f * s; p.nHP = 30;
    p.bAmp = 1.5f + 0.4f * s; p.bF0 = 60; p.bF1 = 24; p.bFTau = 0.1f; p.bDec = 0.2f + 0.1f * s;
    p.rAmp = 0.7f + 0.2f * s; p.rAtk = 0.03f; p.rDec = 0.8f + 0.5f * s; p.rLP = 160;
    p.cRate = 50; p.cAmp = 0.3f; p.cDec = 0.35f + 0.1f * s;   // debris and secondary crackle
    return p;
}

Patch flakPatch(float size) {
    // an AA shell bursting: a sharp crack and a hollow boom, the fragments whirring off
    const float s = clampf(size, 0.3f, 3.0f);
    Patch p;
    p.dur = 1.0f + 0.5f * s;
    p.nAmp = 1.4f; p.nAtk = 0.0002f; p.nDec = 0.012f + 0.008f * s; p.nLP0 = 9000; p.nLP1 = 1500; p.nLPTau = 0.015f; p.nHP = 120;
    p.bAmp = 0.9f + 0.25f * s; p.bF0 = 90; p.bF1 = 48; p.bFTau = 0.02f; p.bDec = 0.05f + 0.02f * s;
    p.rAmp = 0.25f + 0.1f * s; p.rAtk = 0.008f; p.rDec = 0.35f + 0.15f * s; p.rLP = 260;
    p.cRate = 30; p.cAmp = 0.1f; p.cDec = 0.2f;
    return p;
}

Patch splashPatch(float size) {
    const float s = clampf(size, 0.2f, 4.0f);
    Patch p;
    p.dur = 1.0f + 0.6f * s;
    p.nAmp = 0.55f + 0.1f * s; p.nAtk = 0.012f + 0.01f * s; p.nDec = 0.18f + 0.14f * s; p.nLP0 = 6000; p.nLP1 = 1600; p.nLPTau = 0.3f; p.nHP = 280;
    p.bAmp = 0.35f * s; p.bF0 = 110; p.bF1 = 55; p.bFTau = 0.06f; p.bDec = 0.08f;
    p.rAmp = 0.25f * s; p.rAtk = 0.03f; p.rDec = 0.4f + 0.2f * s; p.rLP = 400;
    p.cRate = 120; p.cAmp = 0.18f; p.cDec = 0.25f + 0.1f * s;   // the spray coming down
    return p;
}

Patch torpedoHitPatch() {
    Patch p = explosionPatch(4.0f);
    p.nLP0 = 2500; p.nLP1 = 250;   // through the water and the hull: deep and muffled, then the column of spray
    p.bF0 = 40; p.bF1 = 16; p.bAmp = 2.6f; p.bDec = 0.6f;
    p.rDec = 2.6f; p.rLP = 110;
    p.cRate = 160; p.cAmp = 0.25f; p.cDec = 1.2f;
    return p;
}

Patch impactPatch(Impact k) {
    Patch p;
    switch (k) {
    case Impact::Armor:   // a clang off the armour plate
        p.dur = 0.9f; p.nAmp = 0.8f; p.nAtk = 0.0001f; p.nDec = 0.004f; p.nLP0 = 9000; p.nLP1 = 3000; p.nHP = 800;
        p.modes = 3; p.mF[0] = 540; p.mF[1] = 1380; p.mF[2] = 2960; p.mDec[0] = 0.28f; p.mDec[1] = 0.2f; p.mDec[2] = 0.12f;
        p.mAmp[0] = 0.55f; p.mAmp[1] = 0.4f; p.mAmp[2] = 0.25f;
        break;
    case Impact::Glass:   // the windscreen: a crack and a tinkle
        p.dur = 0.5f; p.nAmp = 1.0f; p.nAtk = 0.0001f; p.nDec = 0.02f; p.nLP0 = 14000; p.nLP1 = 5000; p.nHP = 1800;
        p.modes = 3; p.mF[0] = 3100; p.mF[1] = 5300; p.mF[2] = 7600; p.mDec[0] = 0.06f; p.mDec[1] = 0.045f; p.mDec[2] = 0.03f;
        p.mAmp[0] = 0.25f; p.mAmp[1] = 0.2f; p.mAmp[2] = 0.15f;
        p.cRate = 300; p.cAmp = 0.35f; p.cDec = 0.12f;
        break;
    case Impact::Engine:  // a heavy clunk into the engine
        p.dur = 0.45f; p.nAmp = 0.7f; p.nAtk = 0.0001f; p.nDec = 0.012f; p.nLP0 = 5000; p.nLP1 = 1200; p.nHP = 200;
        p.bAmp = 0.8f; p.bF0 = 190; p.bF1 = 110; p.bFTau = 0.02f; p.bDec = 0.05f;
        p.modes = 2; p.mF[0] = 720; p.mF[1] = 1900; p.mDec[0] = 0.08f; p.mDec[1] = 0.05f; p.mAmp[0] = 0.35f; p.mAmp[1] = 0.2f;
        break;
    case Impact::Structure:   // a spar or the fuselage frames
        p.dur = 0.5f; p.nAmp = 0.8f; p.nAtk = 0.0001f; p.nDec = 0.01f; p.nLP0 = 7000; p.nLP1 = 1500; p.nHP = 300;
        p.bAmp = 0.55f; p.bF0 = 260; p.bF1 = 170; p.bFTau = 0.02f; p.bDec = 0.04f;
        p.modes = 3; p.mF[0] = 880; p.mF[1] = 2100; p.mF[2] = 3700; p.mDec[0] = 0.09f; p.mDec[1] = 0.06f; p.mDec[2] = 0.04f;
        p.mAmp[0] = 0.4f; p.mAmp[1] = 0.28f; p.mAmp[2] = 0.18f;
        break;
    case Impact::Skin:
    default:              // through the aluminium skin: a sharp thwack
        p.dur = 0.25f; p.nAmp = 0.9f; p.nAtk = 0.0001f; p.nDec = 0.006f; p.nLP0 = 9000; p.nLP1 = 2500; p.nHP = 600;
        p.bAmp = 0.35f; p.bF0 = 420; p.bF1 = 300; p.bFTau = 0.01f; p.bDec = 0.02f;
        p.modes = 3; p.mF[0] = 1150; p.mF[1] = 2650; p.mF[2] = 4300; p.mDec[0] = 0.04f; p.mDec[1] = 0.03f; p.mDec[2] = 0.02f;
        p.mAmp[0] = 0.45f; p.mAmp[1] = 0.32f; p.mAmp[2] = 0.22f;
        break;
    }
    return p;
}

Patch crackPatch() {
    Patch p;
    p.dur = 0.06f; p.nAmp = 1.2f; p.nAtk = 0.00005f; p.nDec = 0.0025f; p.nLP0 = 14000; p.nLP1 = 6000; p.nLPTau = 0.003f; p.nHP = 1500;
    p.bAmp = 0.3f; p.bF0 = 2600; p.bF1 = 1400; p.bFTau = 0.004f; p.bDec = 0.003f;
    return p;
}

Patch touchdownPatch(float strength) {
    const float s = clampf(strength, 0.2f, 2.5f);
    Patch p;
    p.dur = 0.8f; p.nAmp = 0.5f * s; p.nAtk = 0.0005f; p.nDec = 0.04f; p.nLP0 = 1800; p.nLP1 = 400; p.nLPTau = 0.03f; p.nHP = 40;
    p.bAmp = 1.1f * s; p.bF0 = 78; p.bF1 = 42; p.bFTau = 0.04f; p.bDec = 0.12f;
    p.modes = 2; p.mF[0] = 240; p.mF[1] = 1250; p.mDec[0] = 0.12f; p.mDec[1] = 0.05f; p.mAmp[0] = 0.3f * s; p.mAmp[1] = 0.15f * s;   // the oleos bottoming
    return p;
}

Patch tyrePatch() {
    Patch p;
    p.dur = 0.45f; p.nAmp = 0.45f; p.nAtk = 0.004f; p.nDec = 0.09f; p.nLP0 = 4200; p.nLP1 = 2200; p.nLPTau = 0.1f; p.nHP = 1100;
    p.bAmp = 0.25f; p.bF0 = 1050; p.bF1 = 700; p.bFTau = 0.12f; p.bDec = 0.09f;
    return p;
}

Patch wireCatchPatch() {
    Patch p;
    p.dur = 1.6f; p.nAmp = 0.9f; p.nAtk = 0.0002f; p.nDec = 0.03f; p.nLP0 = 6000; p.nLP1 = 900; p.nLPTau = 0.05f; p.nHP = 80;
    p.bAmp = 1.3f; p.bF0 = 70; p.bF1 = 40; p.bFTau = 0.06f; p.bDec = 0.18f;
    p.modes = 4; p.mF[0] = 175; p.mF[1] = 430; p.mF[2] = 1160; p.mF[3] = 2700;
    p.mDec[0] = 0.45f; p.mDec[1] = 0.32f; p.mDec[2] = 0.2f; p.mDec[3] = 0.1f;
    p.mAmp[0] = 0.45f; p.mAmp[1] = 0.35f; p.mAmp[2] = 0.22f; p.mAmp[3] = 0.12f;
    return p;
}

Patch clunkPatch(float size) {
    const float s = clampf(size, 0.3f, 2.0f);
    Patch p;
    p.dur = 0.4f; p.nAmp = 0.35f * s; p.nAtk = 0.0002f; p.nDec = 0.006f; p.nLP0 = 5000; p.nLP1 = 1500; p.nHP = 200;
    p.bAmp = 0.6f * s; p.bF0 = 130; p.bF1 = 90; p.bFTau = 0.02f; p.bDec = 0.05f;
    p.modes = 2; p.mF[0] = 310; p.mF[1] = 920; p.mDec[0] = 0.08f; p.mDec[1] = 0.05f; p.mAmp[0] = 0.3f * s; p.mAmp[1] = 0.18f * s;
    return p;
}

Patch creakPatch() {
    Patch p;
    p.dur = 0.35f; p.nAmp = 0.12f; p.nAtk = 0.03f; p.nDec = 0.08f; p.nLP0 = 1600; p.nLP1 = 900; p.nHP = 250;
    p.modes = 2; p.mF[0] = 330; p.mF[1] = 760; p.mDec[0] = 0.12f; p.mDec[1] = 0.07f; p.mAmp[0] = 0.12f; p.mAmp[1] = 0.07f;
    p.cRate = 220; p.cAmp = 0.12f; p.cDec = 0.15f;   // rivets and frames ticking
    return p;
}

Patch radioPatch() {
    Patch p;
    p.dur = 0.4f; p.nAmp = 0.22f; p.nAtk = 0.002f; p.nDec = 0.16f; p.nLP0 = 3800; p.nLP1 = 3200; p.nHP = 1300;
    p.bAmp = 0.15f; p.bF0 = 1000; p.bF1 = 1000; p.bDec = 0.006f;   // the key click
    p.cRate = 90; p.cAmp = 0.12f; p.cDec = 0.25f;
    return p;
}

Patch grindPatch() {
    Patch p;
    p.dur = 1.8f; p.nAmp = 0.7f; p.nAtk = 0.01f; p.nDec = 0.5f; p.nLP0 = 4500; p.nLP1 = 900; p.nLPTau = 0.6f; p.nHP = 300;
    p.bAmp = 0.7f; p.bF0 = 160; p.bF1 = 30; p.bFTau = 0.5f; p.bDec = 0.6f;
    p.modes = 2; p.mF[0] = 610; p.mF[1] = 1730; p.mDec[0] = 0.4f; p.mDec[1] = 0.3f; p.mAmp[0] = 0.2f; p.mAmp[1] = 0.12f;
    p.cRate = 400; p.cAmp = 0.4f; p.cDec = 0.6f;
    return p;
}

Patch crashPatch() {
    Patch p = explosionPatch(2.5f);
    p.modes = 3; p.mF[0] = 260; p.mF[1] = 870; p.mF[2] = 2300; p.mDec[0] = 0.35f; p.mDec[1] = 0.25f; p.mDec[2] = 0.15f;
    p.mAmp[0] = 0.5f; p.mAmp[1] = 0.4f; p.mAmp[2] = 0.25f;
    p.cRate = 250; p.cAmp = 0.5f; p.cDec = 0.6f;
    return p;
}

}  // namespace fd
