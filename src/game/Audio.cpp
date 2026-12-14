#include "Audio.hpp"

#include <godot_cpp/classes/audio_stream_generator.hpp>
#include <godot_cpp/variant/packed_vector2_array.hpp>

namespace fd {
using namespace godot;

void Audio::init(Node* parent) {
    Ref<AudioStreamGenerator> gen; gen.instantiate();
    gen->set_mix_rate(synth_.rate());
    gen->set_buffer_length(0.15f);
    player_ = memnew(AudioStreamPlayer);
    player_->set_stream(gen);
    player_->set_volume_db(0.0f);   // unity: the synth has its own compressor and soft clip
    parent->add_child(player_);
    player_->play();
    pb_ = player_->get_stream_playback();
}

void Audio::update(const pac::World& w, const CameraState& cam, float dt, bool paused) {
    if (pb_.is_null()) return;
    synth_.update(w, cam, dt, paused);
    const int frames = pb_->get_frames_available();
    if (frames <= 0) return;
    buf_.resize(size_t(frames) * 2);
    synth_.render(buf_.data(), frames);
    PackedVector2Array out;
    out.resize(frames);
    Vector2* o = out.ptrw();
    for (int i = 0; i < frames; ++i) o[i] = Vector2(buf_[size_t(2 * i)], buf_[size_t(2 * i + 1)]);
    pb_->push_buffer(out);
}

}  // namespace fd
