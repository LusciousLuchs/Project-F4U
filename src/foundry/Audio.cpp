#include "Audio.hpp"

#include <algorithm>

namespace fd {

namespace {
constexpr float kQueueSeconds = 0.06f;   // ahead of the device's own ~90 ms: about what the Godot build keeps
}

void Audio::init() {
    ::InitAudioDevice();
    if (!::IsAudioDeviceReady()) return;   // no sound device: fly in silence
    ::SetAudioStreamBufferSizeDefault(4096);
    stream_ = ::LoadAudioStream(unsigned(synth_.rate()), 32, 2);
    if (!::IsAudioStreamValid(stream_)) { ::CloseAudioDevice(); return; }
    ::SetAudioStreamVolume(stream_, 1.0f);   // unity: the synth has its own compressor and soft clip
    ::PlayAudioStream(stream_);
    ok_ = true;
}

void Audio::shutdown() {
    if (!ok_) return;
    ::StopAudioStream(stream_);
    ::UnloadAudioStream(stream_);
    ::CloseAudioDevice();
    ok_ = false;
}

void Audio::update(const pac::World& w, const CameraState& cam, float dt, bool paused) {
    if (!ok_) return;
    synth_.update(w, cam, dt, paused);
    const int want = int(synth_.rate() * kQueueSeconds) - foundry::compat::GetAudioStreamQueuedFrames(stream_);
    if (want <= 0) return;
    buf_.resize(size_t(want) * 2);
    synth_.render(buf_.data(), want);
    ::UpdateAudioStream(stream_, buf_.data(), want);
}

}  // namespace fd
