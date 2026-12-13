#pragma once
// Procedural sound with no engine dependency, shared by the front ends: the radial's firing pulses and exhaust
// crackle, the propeller, wind over the airframe, the guns, flak and explosions nearby, tyres and the wire.
// update() reads the world once a frame; render() synthesises any number of stereo frames from that state.
#include "GameState.hpp"

namespace fd {

class SoundSynth {
public:
    explicit SoundSynth(float rate = 44100) : rate_(rate) {}
    float rate() const { return rate_; }
    void update(const pac::World& w, const CameraState& cam, float dt, bool paused);
    void render(float* stereo, int frames);   // interleaved L, R in [-1, 1]
    void reset() { seenEffects_ = 0; lastTime_ = -1; }
private:
    float rate_;
    // targets set by update()
    float rpmT_ = 0, thrT_ = 0, windT_ = 0, gunT_ = 0, insideT_ = 0, rumbleT_ = 0, distF_ = 1;
    // synthesis state
    double phase_ = 0, propPhase_ = 0, gunPhase_ = 0;
    float lpWind_ = 0, lpBoom_ = 0, lpCrackle_ = 0;
    float rpm_ = 0, thr_ = 0, wind_ = 0, gunRate_ = 0, inside_ = 0, rumble_ = 0;
    float boom_ = 0, boomTone_ = 0;
    double boomClock_ = 0;
    size_t seenEffects_ = 0; float lastTime_ = -1;
    int cylinders_ = 14;
    pac::Rng rng_{4242};
};

}  // namespace fd
