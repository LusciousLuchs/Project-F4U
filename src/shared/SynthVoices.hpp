#pragma once
// The sound scene's voices: a radial engine with its propeller (one per audible aircraft), and one-shots built from
// a general "patch" (a noise burst, a swept body tone, metal modes, a rumble tail and crackle) that makes gunshots,
// flak, explosions, splashes, hits, clanks and thumps.
#include "Dsp.hpp"

#include <cstdint>

namespace pac { enum class Type : uint8_t; }

namespace fd {

// Exhaust and mechanical character of an engine type.
struct EngineProfile {
    int cylinders = 14;
    float form[4]{}, formQ[4]{}, formG[4]{};   // exhaust / cowling resonances (Hz), their Q and level
    float sub = 1, bark = 0.4f, rasp = 0.5f;   // low thump, the crisp edge of each pulse, exhaust-gas noise
    float cylVar = 0.08f;                      // fixed cylinder-to-cylinder spread (the lumpy beat of a radial)
    float clatter = 0.15f;                     // valve train
    float superRatio = 7.6f, whine = 0.02f;    // supercharger impeller per crank turn, its whine
    float gearMesh = 36, gearWhine = 0.01f;    // reduction gear teeth per propeller turn
    float level = 1;
};
EngineProfile engineProfile(pac::Type t);

class EngineVoice {
public:
    struct Params {
        float rpm = 0;           // crank
        float load = 0;          // power / rated power (0..1.2)
        float rough = 0;         // 0..1: misfires and uneven running
        int deadCylinders = 0;
        bool firing = false;     // fuel and spark (off: windmilling or stopped)
        float propGear = 0.5f; int blades = 3;
        float thrust = 0;        // 0..1 of static thrust
        float speed = 0;         // airspeed (aero noise)
        float doppler = 1;
        float gainL = 0, gainR = 0;   // pan and distance
        float lpHz = 16000;      // air absorption
        float propDir = 1, aeroGain = 1;   // directivity of the propeller, the airframe's own rush
        bool interior = false;   // the player's engine heard from the cockpit
        float rpmMax = 2700;
    };
    void init(const EngineProfile& prof, float fs, uint32_t seed);
    void setTarget(const Params& p) { tgt_ = p; }
    // Adds to the buses: exterior (panned) and interior (the cockpit).
    void render(float* extL, float* extR, float* inL, float* inR, int n);
    void fadeOut() { dying_ = true; }
    bool finished() const { return dying_ && fade_.v < 1e-4f; }
    bool dying() const { return dying_; }
private:
    void fire();
    void coeffs();
    EngineProfile pr_{};
    Params tgt_{};
    float fs_ = 44100;
    dsp::Noise rnd_{1};
    double pos_ = 0;             // cumulative firing position (cylinders fired)
    int64_t k_ = 0; float jit_ = 0;
    float cyl_[24]{};            // per-cylinder strength
    float off_[24]{};            // per-cylinder timing error (fraction of a firing interval)
    int deadOrder_[24]{};
    float imp_ = 0, gas_ = 0, clat_ = 0, pop_ = 0, popImp_ = 0;
    float dGas_ = 0, dClat_ = 0, dPop_ = 0;
    dsp::OnePoleLP pulse1_, pulse2_, popLp_;
    dsp::OnePoleHP dc_, gasHp_;
    dsp::Svf form_[4], gasBp_, clatHp_, swish_, aero_, inLp_, inLp2_;
    dsp::OnePoleLP absorb_, absorb2_;
    float pulseNorm_ = 1;
    double propPh_ = 0, superPh_ = 0, gearPh_ = 0;
    float propHarmPh_[12]{}, propAm_[12]{}, propAmT_[12]{};
    dsp::Smooth rpm_, load_, dop_, gl_, gr_, thrust_, speed_, fade_, rough_, propDir_, aeroG_;
    int coefCount_ = 0;
    bool dying_ = false, started_ = false;
    float haas_[64]{}; int haasPos_ = 0;
};

// A one-shot sound, from these ingredients (times in seconds, frequencies in Hz).
struct Patch {
    float dur = 0.5f;
    float nAmp = 0, nAtk = 0.0005f, nDec = 0.02f, nLP0 = 8000, nLP1 = 2000, nLPTau = 0.05f, nHP = 100;
    float bAmp = 0, bF0 = 100, bF1 = 60, bFTau = 0.05f, bDec = 0.05f;
    int modes = 0; float mF[4]{}, mDec[4]{}, mAmp[4]{};
    float rAmp = 0, rAtk = 0.005f, rDec = 0.3f, rLP = 200;
    float cRate = 0, cAmp = 0, cDec = 0.3f;
};

class OneShot {
public:
    void start(const Patch& p, float gain, float gl, float gr, float lpHz, float pitch, int64_t at, uint32_t seed, float fs);
    // Adds this block (samples [blockStart, blockStart + n)); false once it has finished.
    bool render(float* L, float* R, int n, int64_t blockStart);
    bool active() const { return on_; }
    float loudness() const { return gain_; }
private:
    Patch p_{};
    bool on_ = false;
    float fs_ = 44100, gain_ = 0, gl_ = 0, gr_ = 0, pitch_ = 1;
    int64_t at_ = 0; int64_t t_ = 0; int64_t len_ = 0;
    dsp::Noise rnd_{1};
    dsp::Svf nLp_; dsp::OnePoleHP nHp_, rHp_; dsp::OnePoleLP rLp_, absorb_, cHp_;
    float nEnv_ = 0, dN_ = 0, bEnv_ = 0, dB_ = 0, rEnv_ = 0, dR_ = 0, cEnvRate_ = 0, dC_ = 0, click_ = 0;
    float bSweep_ = 1, dBF_ = 0;   // the body's pitch sweep: exp(-t / bFTau), run as a product
    float mEnv_[4]{}, dM_[4]{};
    double bPh_ = 0, mPh_[4]{};
    float am_ = 1, amT_ = 1;
};

// The patch library.
Patch gunPatch(float caliberMM);                 // a single round: rifle calibre to 46 cm
Patch gunThumpPatch(float caliberMM);            // own guns felt through the airframe (cockpit)
Patch explosionPatch(float size);                // bombs, ship hits, aircraft blowing up: size ~ 1 (100 kg) .. 4
Patch flakPatch(float size);                     // an AA shell bursting
Patch splashPatch(float size);
Patch torpedoHitPatch();
enum class Impact : uint8_t { Skin, Armor, Glass, Engine, Structure };
Patch impactPatch(Impact k);                     // a round striking the player's aircraft
Patch crackPatch();                              // a supersonic bullet passing close
Patch touchdownPatch(float strength);            // wheels meeting the deck
Patch tyrePatch();
Patch wireCatchPatch();                          // the hook taking a wire
Patch clunkPatch(float size);                    // gear locks, hook, bomb release, gun chargers
Patch creakPatch();                              // the airframe under G
Patch radioPatch();                              // squelch break on the radio
Patch grindPatch();                              // the engine seizing
Patch crashPatch();

}  // namespace fd
