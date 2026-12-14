#pragma once
// Procedural sound with no engine dependency, shared by the front ends: a 3D sound scene heard from the camera.
//
//  - every audible aircraft's radial engine (cylinder by cylinder) and propeller, with doppler, distance and air
//    absorption, heard through the canopy from the cockpit;
//  - every round fired (aircraft guns, gunners, ship and shore AA, the big guns) by calibre, every flak burst,
//    explosion and splash, arriving at the speed of sound; bullets cracking past; hits on the player's aircraft;
//  - the cockpit: wind, buffet, gear / flap motors, dive brakes, the airframe creaking under G, touchdown, tyres,
//    the deck, the arresting wire, fire, the radio; wind over the deck and the sea.
//
// update() reads the world once a frame; render() synthesises the frames for that frame (any number).
#include "GameState.hpp"

#include <memory>

namespace fd {

class SoundSynth {
public:
    explicit SoundSynth(float rate = 44100);
    ~SoundSynth();
    SoundSynth(const SoundSynth&) = delete;
    SoundSynth& operator=(const SoundSynth&) = delete;
    float rate() const;
    void update(const pac::World& w, const CameraState& cam, float dt, bool paused);
    void render(float* stereo, int frames);   // interleaved L, R in [-1, 1]
    void reset();                              // a new mission: forget the old one's voices and state
    struct Stats { int engines = 0, oneShots = 0, pending = 0; };
    Stats stats() const;
    struct Impl;
private:
    std::unique_ptr<Impl> p_;
};

}  // namespace fd
