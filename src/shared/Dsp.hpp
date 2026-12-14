#pragma once
// Small DSP kit for the procedural sound (no engine types): noise, filters, a sine table, smoothing.
#include <cmath>
#include <cstdint>

namespace fd::dsp {

constexpr float kPi = 3.14159265358979f;
constexpr float kTau = 6.28318530717959f;

// xorshift32 noise: white in [-1, 1), Paul Kellet's economy pink.
struct Noise {
    uint32_t s = 0x9E3779B9u;
    float b0 = 0, b1 = 0, b2 = 0;
    explicit Noise(uint32_t seed = 1) : s(seed * 2654435761u | 1u) {}
    float white() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return float(int32_t(s)) * (1.0f / 2147483648.0f); }
    float uni() { return white() * 0.5f + 0.5f; }   // [0, 1)
    float pink() {
        const float w = white();
        b0 = 0.99765f * b0 + w * 0.0990460f;
        b1 = 0.96300f * b1 + w * 0.2965164f;
        b2 = 0.57000f * b2 + w * 1.0526913f;
        return (b0 + b1 + b2 + w * 0.1848f) * 0.25f;
    }
};

struct OnePoleLP {
    float z = 0, a = 1;
    void set(float fc, float fs) { a = 1.0f - std::exp(-kTau * std::fmin(fc, 0.49f * fs) / fs); }
    float operator()(float x) { z += a * (x - z); return z; }
};
struct OnePoleHP {
    OnePoleLP lp;
    void set(float fc, float fs) { lp.set(fc, fs); }
    float operator()(float x) { return x - lp(x); }
};

// Topology-preserving state-variable filter (Zavalishin): low, band (unity peak) and high pass from one state.
struct Svf {
    float k = 1.4f, a1 = 0, a2 = 0, a3 = 0, ic1 = 0, ic2 = 0;
    float lp = 0, bp = 0, hp = 0;
    void set(float fc, float q, float fs) {
        const float g = std::tan(kPi * std::fmin(std::fmax(fc, 5.0f), 0.45f * fs) / fs);
        k = 1.0f / q;
        a1 = 1.0f / (1.0f + g * (g + k)); a2 = g * a1; a3 = g * a2;
    }
    void run(float x) {
        const float v3 = x - ic2, v1 = a1 * ic1 + a2 * v3, v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2 * v1 - ic1; ic2 = 2 * v2 - ic2;
        lp = v2; bp = v1 * k; hp = x - k * v1 - v2;
    }
    float low(float x) { run(x); return lp; }
    float band(float x) { run(x); return bp; }
    float high(float x) { run(x); return hp; }
};

// sin(2 pi t) for t in turns, from a table (linear interpolation).
struct SineTable {
    static constexpr int N = 4096;
    float t[N + 1];
    SineTable() { for (int i = 0; i <= N; ++i) t[i] = std::sin(kTau * float(i) / float(N)); }
};
inline float sinTurn(float turns) {
    static const SineTable tab;
    const float x = (turns - std::floor(turns)) * float(SineTable::N);
    const int i = int(x);
    const float f = x - float(i);
    return tab.t[i] + (tab.t[i + 1] - tab.t[i]) * f;
}

// Per-sample exponential approach to a target (one time constant `tau` seconds).
struct Smooth {
    float v = 0, k = 1;
    void set(float tau, float fs) { k = 1.0f - std::exp(-1.0f / (std::fmax(tau, 1e-4f) * fs)); }
    float operator()(float target) { v += (target - v) * k; return v; }
};

inline float dbToGain(float db) { return std::pow(10.0f, db / 20.0f); }

}  // namespace fd::dsp
