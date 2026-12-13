#pragma once
// Procedural sound (the shared SoundSynth) fed into an AudioStreamGenerator.
#include "Common.hpp"
#include "Synth.hpp"

#include <godot_cpp/classes/audio_stream_generator_playback.hpp>
#include <godot_cpp/classes/audio_stream_player.hpp>
#include <godot_cpp/classes/node.hpp>

#include <vector>

namespace fd {

class Audio {
public:
    void init(godot::Node* parent);
    void update(const pac::World& w, const CameraState& cam, float dt, bool paused);
    void reset() { synth_.reset(); }
private:
    godot::AudioStreamPlayer* player_ = nullptr;
    godot::Ref<godot::AudioStreamGeneratorPlayback> pb_;
    SoundSynth synth_{44100};
    std::vector<float> buf_;
};

}  // namespace fd
