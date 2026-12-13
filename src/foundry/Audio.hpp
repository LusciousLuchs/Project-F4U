#pragma once
// Sound for the Foundry front end: the shared procedural synth (SoundSynth) pushed into an engine audio stream,
// keeping a short queue so the sound follows the aircraft closely.
#include "Synth.hpp"

#include "compat/raylib.hpp"

#include <vector>

namespace fd {

class Audio {
public:
    void init();
    void shutdown();
    void update(const pac::World& w, const CameraState& cam, float dt, bool paused);
    void reset() { synth_.reset(); }
private:
    foundry::compat::AudioStream stream_{};
    SoundSynth synth_{44100};
    std::vector<float> buf_;
    bool ok_ = false;
};

}  // namespace fd
