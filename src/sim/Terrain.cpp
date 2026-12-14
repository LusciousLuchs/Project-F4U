// Shaped islands: terrain from an outline (the historical maps). The coast follows the spec's polygons, strips and
// ellipses, worn about by noise so that it does not look drawn with a ruler; harbours and lagoons are cut into it, reefs
// laid round it, ridges, plateaus and volcanoes raised on it, and the airfields flattened into it. A big island is a
// coarse grid over the whole of it with fine 25 m windows where the flying is low (airfields, beaches).
#include "World.hpp"
#include "Noise.hpp"

#include <algorithm>

namespace pac {
using namespace noise;

namespace {

float segDist(float x, float z, V3 a, V3 b) {
    const float abx = b.x - a.x, abz = b.z - a.z, apx = x - a.x, apz = z - a.z;
    const float l2 = abx * abx + abz * abz;
    const float t = l2 > 0 ? clampf((apx * abx + apz * abz) / l2, 0, 1) : 0.0f;
    const float dx = apx - abx * t, dz = apz - abz * t;
    return std::sqrt(dx * dx + dz * dz);
}

// A shape with its bounding box (and how far beyond it the shape still matters), ready to evaluate.
struct Prepared {
    const LandShape* s = nullptr;
    float x0 = 0, z0 = 0, x1 = 0, z1 = 0;
    float cr = 1, sr = 0;   // ellipse axes
    bool near(float x, float z) const { return x >= x0 && x <= x1 && z >= z0 && z <= z1; }

    // signed distance, metres: + inside
    float sdf(float x, float z) const {
        const LandShape& sh = *s;
        if (!sh.pts.empty()) {
            if (sh.width > 0) {
                float d = 1e30f;
                for (size_t i = 0; i + 1 < sh.pts.size(); ++i) d = std::min(d, segDist(x, z, sh.pts[i], sh.pts[i + 1]));
                return sh.width - d;
            }
            bool in = false; float d = 1e30f;
            const size_t n = sh.pts.size();
            for (size_t i = 0, j = n - 1; i < n; j = i++) {
                const V3 a = sh.pts[j], b = sh.pts[i];
                d = std::min(d, segDist(x, z, a, b));
                if ((a.z > z) != (b.z > z) && x < (b.x - a.x) * (z - a.z) / (b.z - a.z) + a.x) in = !in;
            }
            return in ? d : -d;
        }
        return (1.0f - ellipse(x, z)) * std::min(sh.rx, sh.rz);
    }
    // normalised elliptical distance: 0 at the centre, 1 on the edge
    float ellipse(float x, float z) const {
        const float dx = x - s->c.x, dz = z - s->c.z;
        const float u = (dx * cr + dz * sr) / std::max(s->rx, 1.0f), v = (-dx * sr + dz * cr) / std::max(s->rz, 1.0f);
        return std::sqrt(u * u + v * v);
    }
    // 0 at the edge of a hill, 1 at its crest
    float hillFrac(float x, float z) const {
        const LandShape& sh = *s;
        if (sh.pts.empty()) return clampf(1.0f - ellipse(x, z), 0, 1);
        if (sh.width > 0) return clampf(sdf(x, z) / sh.width, 0, 1);
        return clampf(sdf(x, z) / (sh.scale > 0 ? sh.scale : 2000.0f), 0, 1);
    }
};

Prepared prepare(const LandShape& sh, float margin) {
    Prepared p; p.s = &sh;
    if (!sh.pts.empty()) {
        p.x0 = p.z0 = 1e30f; p.x1 = p.z1 = -1e30f;
        for (const V3& q : sh.pts) { p.x0 = std::min(p.x0, q.x); p.x1 = std::max(p.x1, q.x); p.z0 = std::min(p.z0, q.z); p.z1 = std::max(p.z1, q.z); }
        const float m = margin + sh.width;
        p.x0 -= m; p.z0 -= m; p.x1 += m; p.z1 += m;
    } else {
        p.cr = std::cos(sh.rot); p.sr = std::sin(sh.rot);
        const float r = std::max(sh.rx, sh.rz) + margin;
        p.x0 = sh.c.x - r; p.x1 = sh.c.x + r; p.z0 = sh.c.z - r; p.z1 = sh.c.z + r;
    }
    return p;
}

struct Field {
    FieldSpec f;
    V3 fwd{}, right{};
    float elev = 4;
    // the airfield's influence: 1 on the runway and in the camp, falling off over 120 m
    float flat(float x, float z, float rawH, bool& onRunway, bool& inCamp) const {
        const V3 p{x - f.c.x, 0, z - f.c.z};
        const float al = dot(p, fwd), ac = dot(p, right);
        onRunway = std::fabs(al) < f.length * 0.5f + 15 && std::fabs(ac) < 40;
        const float dR = std::max(std::fabs(al) - (f.length * 0.5f + 90.0f), std::fabs(ac) - 70.0f);
        float w = 1.0f - smooth01(dR / 120.0f);
        inCamp = false;
        if (f.main) {
            const float acs = ac * float(f.campSide);
            inCamp = acs > 60 && acs < 520 && std::fabs(al) < f.length * 0.5f;
            const float dC = std::max(std::fabs(al) - f.length * 0.5f, std::max(-acs, acs - 560.0f));
            w = std::max(w, (1.0f - smooth01(dC / 120.0f)) * smooth01(rawH / 2.0f));
        }
        return w;
    }
};

struct Gen {
    const IslandSpec& spec;
    uint32_t sd;
    std::vector<Prepared> land, top, water, reef, hills, cones;
    std::vector<Field> fields;
    float fringe, plain, rough, big, rockAbove;

    Gen(const IslandSpec& s, uint64_t seed) : spec(s), sd(uint32_t(seed ^ (seed >> 32))) {
        fringe = s.fringe >= 0 ? s.fringe : s.style == 1 ? 260.0f : s.style == 2 ? 0.0f : 130.0f;
        plain = s.style == 1 ? 2.5f : 4.0f;
        rough = s.rough;
        big = std::min(s.half, 40000.0f) * 0.02f;   // a big island's coast wanders by a kilometre or so
        rockAbove = s.half > 6000 ? 1900.0f : 330.0f;
        const float m = fringe + 1500 + 600 * rough;
        for (const LandShape& sh : s.shapes) {
            switch (sh.role) {
            case ShapeRole::Land: (sh.top ? top : land).push_back(prepare(sh, m)); break;
            case ShapeRole::Water: water.push_back(prepare(sh, 300 * rough + 50)); break;
            case ShapeRole::Reef: reef.push_back(prepare(sh, 80)); break;
            case ShapeRole::Hill: hills.push_back(prepare(sh, 0)); break;
            case ShapeRole::Cone: cones.push_back(prepare(sh, 0)); break;
            }
        }
        for (const FieldSpec& f : s.fields) {
            Field fl; fl.f = f;
            fl.fwd = {std::cos(f.heading), 0, std::sin(f.heading)};
            fl.right = {-std::sin(f.heading), 0, std::cos(f.heading)};
            fields.push_back(fl);
        }
        for (Field& fl : fields) {
            float ls;
            fl.elev = fl.f.elev > 0 ? fl.f.elev : std::max(3.0f, raw(fl.f.c.x, fl.f.c.z, ls));
        }
    }

    // the coast wobble: a few hundred metres at the large scale, tens at the small
    float wobble(float x, float z, uint32_t salt) const {
        return big * 2.0f * (fbm(x / 14000.0f, z / 14000.0f, sd + salt + 7, 2) - 0.5f) +
               rough * (520.0f * (fbm(x / 4000.0f, z / 4000.0f, sd + salt, 3) - 0.5f) + 190.0f * (fbm(x / 900.0f, z / 900.0f, sd + salt + 3, 3) - 0.5f) +
                        44.0f * (fbm(x / 180.0f, z / 180.0f, sd + salt + 5, 2) - 0.5f));
    }

    // the terrain without the airfields; landS: signed distance to the coast (+ ashore)
    float raw(float x, float z, float& landS) const {
        landS = -1e30f;
        for (const Prepared& p : land) if (p.near(x, z)) landS = std::max(landS, p.sdf(x, z));
        if (landS > -2600.0f) landS += wobble(x, z, 17);
        float wS = -1e30f, depth = 14;
        for (const Prepared& p : water)
            if (p.near(x, z)) {
                const float d = p.sdf(x, z);
                if (d > wS) { wS = d; depth = p.s->h > 0 ? p.s->h : 14.0f; }
            }
        if (wS > -700.0f) { wS += 0.35f * wobble(x, z, 29); landS = std::min(landS, -wS); }
        float tS = -1e30f;
        for (const Prepared& p : top) if (p.near(x, z)) tS = std::max(tS, p.sdf(x, z));
        if (tS > -2600.0f) { tS += 0.3f * wobble(x, z, 53); if (tS > landS) { landS = tS; if (tS > -fringe) wS = std::min(wS, -1.0f); } }
        float rS = -1e30f;
        for (const Prepared& p : reef) if (p.near(x, z)) rS = std::max(rS, p.sdf(x, z));
        if (rS > -200.0f) rS += 0.12f * wobble(x, z, 41);

        float h;
        if (landS >= 0) {
            h = 1.0f + plain * smooth01(landS / 150.0f);
            int k = 0;
            for (const Prepared& p : hills) {
                ++k;
                if (!p.near(x, z)) continue;
                const float t = p.hillFrac(x, z);
                if (t <= 0) continue;
                const float var = 0.55f + 0.9f * fbm(x * 0.0014f, z * 0.0014f, sd + 11 + uint32_t(k) * 7u);
                const float gully = 0.16f * (fbm(x * 0.006f, z * 0.006f, sd + 61, 3) - 0.5f);
                h += p.s->h * (std::pow(t, 1.6f) * var + gully * t) * smooth01(landS / 250.0f);
            }
            for (const Prepared& p : cones) {
                if (!p.near(x, z)) continue;
                const float e = p.ellipse(x, z);
                if (e >= 1) continue;
                const float prof = e < 0.18f ? 0.78f + 0.22f * smooth01(e / 0.18f) : std::pow((1.0f - e) / 0.82f, 1.45f);
                h += p.s->h * prof * smooth01(landS / 40.0f);
            }
            switch (spec.style) {
            case 1: h += 1.5f * fbm(x * 0.006f, z * 0.006f, sd + 13); break;
            case 2: h += 9.0f * fbm(x * 0.005f, z * 0.005f, sd + 13) * smooth01(landS / 200.0f); break;
            case 3: h += 14.0f * fbm(x * 0.004f, z * 0.004f, sd + 13) * smooth01(landS / 400.0f); break;
            default: h += 22.0f * fbm(x * 0.004f, z * 0.004f, sd + 13) * smooth01(landS / 400.0f); break;
            }
        } else {
            const float d = -landS;
            if (wS > 0) h = std::max(-depth, -1.2f - wS * 0.05f);
            else if (spec.style == 2) h = std::max(-60.0f, -0.8f - d * 0.05f);
            else if (d < fringe) h = -0.9f - 0.6f * fbm(x * 0.01f, z * 0.01f, sd + 3);
            else h = std::max(-60.0f, -3.0f - (d - fringe) * 0.08f);
            if (rS > 0) h = std::max(h, -0.9f - 0.6f * fbm(x * 0.01f, z * 0.01f, sd + 3));
        }
        return h;
    }

    float height(float x, float z, float& landS, int* fieldOut = nullptr, bool* runway = nullptr, bool* camp = nullptr) const {
        float h = raw(x, z, landS);
        float wBest = 0;
        for (size_t i = 0; i < fields.size(); ++i) {
            const Field& fl = fields[i];
            if (std::fabs(x - fl.f.c.x) > fl.f.length + 900 || std::fabs(z - fl.f.c.z) > fl.f.length + 900) continue;
            bool rw = false, cp = false;
            const float w = fl.flat(x, z, h, rw, cp);
            if (w > wBest) {
                wBest = w;
                if (fieldOut) *fieldOut = int(i);
                if (runway) *runway = rw;
                if (camp) *camp = cp;
            }
            h = lerpf(h, fl.elev, w);
        }
        if (fieldOut && wBest < 0.4f) *fieldOut = -1;
        return h;
    }

    void grid(Island& isl, const Island* coarse) const {
        const int n = isl.n;
        isl.h.assign(size_t(n * n), 0); isl.surf.assign(size_t(n * n), 0); isl.canopy.assign(size_t(n * n), 0);
        std::vector<int8_t> fieldAt(size_t(n * n), -1);
        std::vector<uint8_t> flags(size_t(n * n), 0);   // 1 runway, 2 camp
        for (int iz = 0; iz < n; ++iz)
            for (int ix = 0; ix < n; ++ix) {
                const size_t i = size_t(iz * n + ix);
                if (!isl.hidden.empty() && isl.hidden[i] == 2) { isl.h[i] = -20; continue; }   // deep under a detail window
                const float x = isl.x0() + float(ix) * isl.cell, z = isl.z0() + float(iz) * isl.cell;
                float ls; int fi = -1; bool rw = false, cp = false;
                isl.h[i] = height(x, z, ls, &fi, &rw, &cp);
                fieldAt[i] = int8_t(fi);
                flags[i] = uint8_t((rw ? 1 : 0) | (cp ? 2 : 0));
            }
        // a coarse grid's land runs down to the sea at its edge (the world ends there, not in a cliff)
        if (!coarse && !isl.detail && isl.half > 9000) {
            for (int iz = 0; iz < n; ++iz)
                for (int ix = 0; ix < n; ++ix) {
                    const float e = float(std::min(std::min(ix, iz), std::min(n - 1 - ix, n - 1 - iz))) * isl.cell;
                    if (e > 3000) continue;
                    float& h = isl.h[size_t(iz * n + ix)];
                    if (h > -5) h = lerpf(-5.0f, h, smooth01(e / 3000.0f));
                }
        }
        // a detail window meets the coarse grid exactly at its edge, and blends into it over four cells
        if (coarse) {
            for (int iz = 0; iz < n; ++iz)
                for (int ix = 0; ix < n; ++ix) {
                    const int ring = std::min(std::min(ix, iz), std::min(n - 1 - ix, n - 1 - iz));
                    if (ring >= 4) continue;
                    const float x = isl.x0() + float(ix) * isl.cell, z = isl.z0() + float(iz) * isl.cell;
                    const size_t i = size_t(iz * n + ix);
                    isl.h[i] = lerpf(coarse->heightAt(x, z), isl.h[i], float(ring) / 4.0f);
                }
        }
        // surfaces and trees
        for (int iz = 0; iz < n; ++iz)
            for (int ix = 0; ix < n; ++ix) {
                const size_t i = size_t(iz * n + ix);
                if (!isl.hidden.empty() && isl.hidden[i] == 2) continue;
                const float x = isl.x0() + float(ix) * isl.cell, z = isl.z0() + float(iz) * isl.cell;
                const float hgt = isl.h[i];
                const float fq = std::sqrt(25.0f / isl.cell);   // coarse grids: broader patches, not speckle
                const float gx = ix > 0 && ix < n - 1 ? (isl.h[i + 1] - isl.h[i - 1]) / (2 * isl.cell) : 0;
                const float gz = iz > 0 && iz < n - 1 ? (isl.h[i + size_t(n)] - isl.h[i - size_t(n)]) / (2 * isl.cell) : 0;
                const float slope = std::sqrt(gx * gx + gz * gz);
                Surface s = Surface::Grass; uint8_t can = 0;
                const float g = fbm(x * 0.0025f * fq, z * 0.0025f * fq, sd + 21);
                if (hgt <= -3.0f) s = Surface::Water;
                else if (hgt <= 0) s = spec.style == 2 ? Surface::Water : Surface::Reef;
                else if (hgt < 2.4f) s = spec.style == 2 ? Surface::Ash : Surface::Sand;
                else {
                    switch (spec.style) {
                    case 1:
                        if (spec.trees < 1 && fbm(x * 0.004f, z * 0.004f, sd + 71) > spec.trees * 0.45f + 0.3f) s = g > 0.5f ? Surface::Grass : Surface::Sand;
                        else { s = Surface::Jungle; can = uint8_t(16 + int(4 * vnoise(x * 0.05f, z * 0.05f, sd))); }
                        break;
                    case 2:   // Iwo Jima: ash, rock and sulphur, scrub on the plateau
                        if (slope > 0.6f || hgt > 140) s = Surface::Rock;
                        else if (g > 0.62f && hgt > 30) { s = Surface::Jungle; can = uint8_t(5 + int(4 * vnoise(x * 0.05f, z * 0.05f, sd))); }
                        else s = g > 0.47f ? Surface::Grass : Surface::Ash;
                        break;
                    case 3:   // high island: cane and pineapple on the plain, forest on the ranges, bare cliffs
                        if (slope > 0.95f) s = Surface::Rock;
                        else if (hgt > 150 || slope > 0.32f || g < 0.36f) { s = Surface::Jungle; can = uint8_t(16 + int(12 * fbm(x * 0.01f, z * 0.01f, sd + 5))); }
                        else s = fbm(x * 0.0012f * fq, z * 0.0012f * fq, sd + 33) > 0.47f ? Surface::Farm : Surface::Grass;
                        break;
                    default:
                        if (slope > 0.75f || hgt > rockAbove) s = Surface::Rock;
                        else {
                            s = g > 0.6f || (hgt < 30 && g > 0.52f) ? Surface::Grass : Surface::Jungle;
                            if (s == Surface::Jungle) can = uint8_t(20 + int(10 * fbm(x * 0.01f, z * 0.01f, sd + 5)));
                        }
                        break;
                    }
                }
                if (s == Surface::Sand && hgt > 1.4f && vnoise(x * 0.04f, z * 0.04f, sd + 9) > 0.45f) can = uint8_t(15 + int(4 * vnoise(x * 0.1f, z * 0.1f, sd)));
                if (fieldAt[i] >= 0 && hgt > 0.3f) {
                    s = (flags[i] & 1) ? Surface::Runway : (flags[i] & 2) ? Surface::Camp : Surface::Grass;
                    can = 0;
                }
                isl.surf[i] = uint8_t(s); isl.canopy[i] = can;
            }
    }

    // a point ashore on this grid near `p` (up to `reach` metres away), or `p` itself if there is none
    static V3 ashore(const Island& isl, V3 p, float reach, float minH = 0.8f) {
        if (isl.heightAt(p.x, p.z) > minH) return p;
        for (float r = 20; r <= reach; r += 20)
            for (int k = 0; k < 16; ++k) {
                const float a = float(k) * kPi / 8;
                const V3 q{p.x + std::cos(a) * r, 0, p.z + std::sin(a) * r};
                if (isl.inside(q.x, q.z) && isl.heightAt(q.x, q.z) > minH) return q;
            }
        return p;
    }

    // the airfield's runway, revetments, camp, beach and roads, on the grid that holds it
    void features(Island& isl, size_t fi, bool first) const {
        const Field& fl = fields[fi];
        const FieldSpec& f = fl.f;
        const float L = f.length, side = float(f.campSide);
        Runway rw;
        rw.a = f.c - fl.fwd * (L * 0.5f); rw.b = f.c + fl.fwd * (L * 0.5f);
        rw.a.y = rw.b.y = fl.elev; rw.halfWidth = 30; rw.heading = f.heading; rw.elev = fl.elev;
        isl.runways.push_back(rw);
        if (!f.main || !first) return;
        for (int k = 0; k < 14; ++k) {
            const float al = -L * 0.42f + float(k) * L * 0.84f / 13.0f;
            for (float s : {side, -side}) {
                const float ac = (k % 2 ? 175.0f : 235.0f) * s;
                const V3 p = f.c + fl.fwd * al + fl.right * ac;
                if (isl.heightAt(p.x, p.z) < 1.0f) continue;
                isl.revetments.push_back({{p.x, isl.heightAt(p.x, p.z), p.z}, std::atan2(-fl.right.z * s, -fl.right.x * s)});
                break;
            }
        }
        isl.camp = spec.hasCamp ? spec.camp : ashore(isl, f.c + fl.right * (side * 380.0f), 400);
        isl.camp.y = 0;
        if (spec.hasBeach) {
            isl.beach = spec.beach; isl.beachHeading = spec.beachHeading;
        } else {
            V3 p = f.c;
            for (int k = 0; k < 400; ++k) { const V3 q = p - fl.right * (side * 20.0f); if (isl.heightAt(q.x, q.z) < 0.6f) break; p = q; }
            isl.beach = p; isl.beachHeading = std::atan2(fl.right.z * side, fl.right.x * side);
        }
        isl.beach.y = std::max(0.5f, isl.heightAt(isl.beach.x, isl.beach.z));
        // roads: beach to camp, and the loop round the field
        std::vector<V3> road;
        const V3 inl{std::cos(isl.beachHeading), 0, std::sin(isl.beachHeading)};
        const V3 b0 = isl.beach + inl * 40.0f;
        for (int k = 0; k <= 12; ++k) {
            const float u = float(k) / 12.0f;
            V3 q = lerp(b0, isl.camp, u) + V3{-inl.z, 0, inl.x} * (std::sin(u * 3.0f) * 80.0f);
            q.y = isl.heightAt(q.x, q.z);
            road.push_back(q);
        }
        isl.roads.push_back(road);
        std::vector<V3> loop;
        for (int k = 0; k <= 10; ++k) { V3 q = f.c + fl.fwd * (-L * 0.5f + L * float(k) / 10.0f) + fl.right * (side * 120.0f); q.y = fl.elev; loop.push_back(q); }
        for (int k = 0; k <= 6; ++k) { V3 q = f.c + fl.fwd * (L * 0.5f - L * float(k) / 6.0f) + fl.right * (side * 110.0f); q.y = fl.elev; loop.push_back(q); }
        loop.push_back(loop.front());
        isl.roads.push_back(loop);
        for (const auto& rd : isl.roads)
            for (size_t k = 0; k + 1 < rd.size(); ++k)
                for (float u = 0; u <= 1; u += 0.1f) {
                    const V3 q = lerp(rd[k], rd[k + 1], u);
                    const int i = isl.index(q.x, q.z);
                    if (i >= 0 && isl.h[size_t(i)] > 0.3f && Surface(isl.surf[size_t(i)]) != Surface::Runway) { isl.surf[size_t(i)] = uint8_t(Surface::Road); isl.canopy[size_t(i)] = 0; }
                }
    }
};

Island blank(const IslandSpec& s, V3 c, float half, float cell, bool detail) {
    Island isl;
    isl.name = s.name; isl.owner = s.owner; isl.style = s.style; isl.detail = detail;
    isl.center = {c.x, 0, c.z}; isl.half = half; isl.cell = cell;
    isl.n = int(std::lround(2 * half / cell)) + 1;
    return isl;
}

}  // namespace

std::vector<Island> generateShaped(const IslandSpec& spec, uint64_t seed) {
    const Gen gen(spec, seed);
    Island coarse = blank(spec, spec.center, spec.half, spec.cell, false);
    // the windows, snapped onto the coarse grid's lines so that the two meet exactly
    std::vector<IslandSpec::Window> wins;
    for (IslandSpec::Window w : spec.detail) {
        const float k = spec.cell;
        w.center.x = coarse.x0() + std::round((w.center.x - coarse.x0()) / k) * k;
        w.center.z = coarse.z0() + std::round((w.center.z - coarse.z0()) / k) * k;
        w.half = std::max(k, std::round(w.half / k) * k);
        w.cell = 25;
        wins.push_back(w);
    }
    if (!wins.empty()) {
        coarse.hidden.assign(size_t(coarse.n * coarse.n), 0);
        for (int iz = 0; iz < coarse.n; ++iz)
            for (int ix = 0; ix < coarse.n; ++ix) {
                const float x = coarse.x0() + float(ix) * coarse.cell, z = coarse.z0() + float(iz) * coarse.cell;
                for (const auto& w : wins) {
                    const float m = std::max(std::fabs(x - w.center.x), std::fabs(z - w.center.z));
                    if (m <= w.half + 0.01f) {   // 1: near the window's edge (the window blends into it), 2: deep inside
                        coarse.hidden[size_t(iz * coarse.n + ix)] = uint8_t(w.half - m < 3 * coarse.cell ? 1 : 2);
                        break;
                    }
                }
            }
    }
    gen.grid(coarse, nullptr);
    std::vector<Island> out;
    for (const auto& w : wins) {
        Island d = blank(spec, w.center, w.half, w.cell, true);
        gen.grid(d, &coarse);
        out.push_back(std::move(d));
    }
    out.push_back(std::move(coarse));
    // the airfields go on the grid that holds them (a window before the coarse grid); the first main one carries the
    // camp, beach and roads
    bool first = true;
    for (size_t fi = 0; fi < gen.fields.size(); ++fi) {
        const V3 c = gen.fields[fi].f.c;
        for (Island& isl : out)
            if (std::fabs(c.x - isl.center.x) < isl.half - 300 && std::fabs(c.z - isl.center.z) < isl.half - 300) {
                const bool main = gen.fields[fi].f.main && first;
                gen.features(isl, fi, main);
                if (main) first = false;
                break;
            }
    }
    // an island without an airfield still has its camp and beach
    if (first) {
        Island& home = out.front();
        home.camp = spec.hasCamp ? spec.camp : Gen::ashore(home, spec.center, home.half);
        home.beach = spec.hasBeach ? spec.beach : home.camp;
        home.beachHeading = spec.beachHeading;
    }
    // the coarse grid (and the other windows) know where the camp and beach are too
    const Island* withCamp = nullptr;
    for (const Island& isl : out) if (!isl.revetments.empty() || (&isl == &out.front() && first)) { withCamp = &isl; break; }
    if (!withCamp) for (const Island& isl : out) if (!isl.runways.empty()) { withCamp = &isl; break; }
    if (withCamp)
        for (Island& isl : out)
            if (&isl != withCamp && isl.revetments.empty()) { isl.camp = withCamp->camp; isl.beach = withCamp->beach; isl.beachHeading = withCamp->beachHeading; }
    return out;
}

}  // namespace pac
