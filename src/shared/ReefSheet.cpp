#include "ReefSheet.hpp"
#include "Noise.hpp"
#include <algorithm>
#include <cmath>

namespace fd {
using namespace pac;

namespace {
float clamp01(float v) { return std::min(1.0f, std::max(0.0f, v)); }
}

std::vector<ReefVert> reefSheet(const Island& isl) {
    std::vector<ReefVert> out;
    const int n = isl.n;
    if (n < 2 || isl.h.size() < size_t(n) * size_t(n)) return out;
    auto H = [&](int ix, int iz) { return isl.h[size_t(std::clamp(iz, 0, n - 1) * n + std::clamp(ix, 0, n - 1))]; };

    // the depth, smoothed with a 1-2-1 kernel each way: enough to round off a cliff one square wide
    std::vector<float> tmp(size_t(n) * size_t(n)), soft(size_t(n) * size_t(n));
    for (int iz = 0; iz < n; ++iz)
        for (int ix = 0; ix < n; ++ix) tmp[size_t(iz * n + ix)] = 0.25f * (H(ix - 1, iz) + 2 * H(ix, iz) + H(ix + 1, iz));
    auto T = [&](int ix, int iz) { return tmp[size_t(std::clamp(iz, 0, n - 1) * n + ix)]; };
    for (int iz = 0; iz < n; ++iz)
        for (int ix = 0; ix < n; ++ix) soft[size_t(iz * n + ix)] = 0.25f * (T(ix, iz - 1) + 2 * T(ix, iz) + T(ix, iz + 1));

    // the noise is a function of the position, so neighbouring squares agree along their shared edge
    const uint32_t seed = uint32_t(isl.id) * 977u + 41u;
    const float wander = isl.cell > 30 ? 1.2f : 0.5f;   // metres of depth either way
    auto opacity = [&](float x, float z, float hs, float hr) {
        const float d = hs + wander * 2.0f * (noise::fbm(x / 230.0f, z / 230.0f, seed, 3) - 0.5f);
        const float a = 0.75f * clamp01(1.0f + d / 4.0f);
        return a * clamp01(1.0f - hr * 2.0f);   // gone where the ground stands out of the water
    };
    const float x0 = -isl.half, z0 = -isl.half, c = isl.cell;
    const int fine = std::clamp(int(std::lround(c / 25.0f)), 1, 4);

    for (int iz = 0; iz < n - 1; ++iz)
        for (int ix = 0; ix < n - 1; ++ix) {
            if (isl.hiddenQuad(ix, iz)) continue;   // a detail window draws it
            const size_t i00 = size_t(iz * n + ix), i10 = i00 + 1, i01 = i00 + size_t(n), i11 = i01 + 1;
            const float s[4] = {soft[i00], soft[i10], soft[i01], soft[i11]};
            const float r[4] = {isl.h[i00], isl.h[i10], isl.h[i01], isl.h[i11]};
            const float sHi = std::max(std::max(s[0], s[1]), std::max(s[2], s[3]));
            const float rLo = std::min(std::min(r[0], r[1]), std::min(r[2], r[3]));
            if (sHi < -4.0f - wander || rLo > 0.5f) continue;   // deep water or dry land all round
            auto corner = [&](float u, float v) {
                const float x = x0 + (float(ix) + u) * c, z = z0 + (float(iz) + v) * c;
                const float hs = (s[0] * (1 - u) + s[1] * u) * (1 - v) + (s[2] * (1 - u) + s[3] * u) * v;
                const float hr = (r[0] * (1 - u) + r[1] * u) * (1 - v) + (r[2] * (1 - u) + r[3] * u) * v;
                return ReefVert{x, z, opacity(x, z, hs, hr)};
            };
            const ReefVert q[4] = {corner(0, 0), corner(1, 0), corner(0, 1), corner(1, 1)};
            const float aHi = std::max(std::max(q[0].a, q[1].a), std::max(q[2].a, q[3].a));
            const float sLo = std::min(std::min(s[0], s[1]), std::min(s[2], s[3]));
            const float rHi = std::max(std::max(r[0], r[1]), std::max(r[2], r[3]));
            // the open reef flat or lagoon changes slowly: one square will do; where the depth falls away or the
            // shore runs, cut it finer
            const bool edge = (sHi - sLo > 0.8f && sLo < -0.5f) || (rHi > 0 && rLo < 0.5f);
            const int k = edge ? fine : 1;
            if (aHi <= 0.003f && k == 1) continue;
            const float st = 1.0f / float(k);
            for (int b = 0; b < k; ++b)
                for (int a = 0; a < k; ++a) {
                    const float u0 = float(a) * st, v0 = float(b) * st, u1 = u0 + st, v1 = v0 + st;
                    const ReefVert p00 = k == 1 ? q[0] : corner(u0, v0), p10 = k == 1 ? q[1] : corner(u1, v0);
                    const ReefVert p01 = k == 1 ? q[2] : corner(u0, v1), p11 = k == 1 ? q[3] : corner(u1, v1);
                    if (std::max(std::max(p00.a, p10.a), std::max(p01.a, p11.a)) <= 0.003f) continue;
                    out.push_back(p00); out.push_back(p10); out.push_back(p11);
                    out.push_back(p00); out.push_back(p11); out.push_back(p01);
                }
        }
    return out;
}

}  // namespace fd
