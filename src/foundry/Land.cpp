#include "Land.hpp"

#include "Frame.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace rl = foundry::compat;

namespace fd {
using namespace pac;

namespace {

float hashf(int x, int z, int s) {
    uint32_t h = uint32_t(x) * 374761393u + uint32_t(z) * 668265263u + uint32_t(s) * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return float((h ^ (h >> 16)) & 0xFFFFFF) / float(0xFFFFFF);
}

Color surfaceColor(Surface s, float jitter) {
    Color c;
    switch (s) {
    case Surface::Reef: c = Color(0.70f, 0.66f, 0.52f); break;
    case Surface::Sand: c = Color(0.86f, 0.80f, 0.64f); break;
    case Surface::Grass: c = Color(0.50f, 0.54f, 0.27f); break;     // kunai grass
    case Surface::Jungle: c = Color(0.15f, 0.27f, 0.10f); break;    // the canopy, seen from above
    case Surface::Runway: c = Color(0.86f, 0.85f, 0.79f); break;    // rolled coral
    case Surface::Road: c = Color(0.74f, 0.69f, 0.56f); break;
    case Surface::Rock: c = Color(0.42f, 0.40f, 0.36f); break;
    case Surface::Camp: c = Color(0.56f, 0.51f, 0.38f); break;
    case Surface::Ash: c = Color(0.25f, 0.23f, 0.22f); break;       // black volcanic sand and ash
    case Surface::Farm: c = Color(0.52f, 0.60f, 0.28f); break;      // cane and rice
    default: c = Color(0.3f, 0.3f, 0.3f); break;
    }
    const float k = 0.9f + 0.2f * jitter;
    return Color(c.r * k, c.g * k, c.b * k);
}
Color scaled(Color c, float k) { return Color(c.r * k, c.g * k, c.b * k, c.a); }

bool jungle(const Island& isl, int i) {
    return isl.h[size_t(i)] > 0 && isl.canopy[size_t(i)] > 0 && Surface(isl.surf[size_t(i)]) == Surface::Jungle;
}
float canopyTop(const Island& isl, int i) { return isl.h[size_t(i)] + float(isl.canopy[size_t(i)]); }

// An unindexed triangle list with normals and colours, uploaded to the GPU (raylib's indices are 16-bit, too few
// for an island).
struct MeshBuilder {
    std::vector<float> pos, nrm;
    std::vector<unsigned char> col;
    void vert(rl::Vector3 p, rl::Vector3 n, Color c) {
        pos.insert(pos.end(), {p.x, p.y, p.z});
        nrm.insert(nrm.end(), {n.x, n.y, n.z});
        const rl::Color k = toRl(c);
        col.insert(col.end(), {k.r, k.g, k.b, k.a});
    }
    bool empty() const { return pos.empty(); }
    rl::Mesh finish() {
        rl::Mesh m{};
        m.vertexCount = int(pos.size() / 3);
        m.triangleCount = m.vertexCount / 3;
        m.vertices = static_cast<float*>(std::malloc(pos.size() * sizeof(float)));
        m.normals = static_cast<float*>(std::malloc(nrm.size() * sizeof(float)));
        m.colors = static_cast<unsigned char*>(std::malloc(col.size()));
        std::memcpy(m.vertices, pos.data(), pos.size() * sizeof(float));
        std::memcpy(m.normals, nrm.data(), nrm.size() * sizeof(float));
        std::memcpy(m.colors, col.data(), col.size());
        rl::UploadMesh(&m, false);
        return m;
    }
};

struct TreeTile {
    V3 center{};                                   // island-local, sim frame
    float radius = 0;
    std::vector<rl::Matrix> palms, crowns;         // island-local, engine frame
    std::vector<rl::Color> crownCol;
};

struct IslandMesh {
    int id = -1;
    V3 center{}; float half = 0;
    rl::Mesh terrain{}, canopy{}, reef{};
    std::vector<TreeTile> tiles;
    std::vector<rl::Matrix> revetments;
};

// Is the span [d0, d1] metres from the eye inside the range [lo, hi]?
bool overlaps(float d0, float d1, float lo, float hi) { return d1 >= lo && d0 <= hi; }

}  // namespace

struct Land::Impl {
    rl::NodeModel* unit[int(UnitType::COUNT)] = {};
    int turret[int(UnitType::COUNT)] = {};
    rl::NodeModel* soldier[4] = {};                // Marine, Marine prone, IJA, IJA prone
    rl::NodeModel* palm = nullptr;
    rl::NodeModel* revetment = nullptr;
    rl::Mesh crown{};
    rl::Material mat{};
    bool haveCrown = false;
    std::vector<IslandMesh> islands;
    V3 O{};
    std::vector<rl::Matrix> scratch;
    std::vector<rl::Matrix> infantry[4];
    std::vector<float> infantryDist[4];

    IslandMesh build(const Island& isl);
    static void free(IslandMesh& m) {
        for (rl::Mesh* x : {&m.terrain, &m.canopy, &m.reef})
            if (x->vertices) { rl::UnloadMesh(*x); *x = rl::Mesh{}; }
    }
};

Land::Land() : p_(std::make_unique<Impl>()) {}
Land::~Land() { unloadAssets(); }

void Land::loadAssets(const std::string& dir, std::string& missing) {
    unloadAssets();
    Impl& p = *p_;
    auto load = [&](const char* key) {
        const std::string path = dir + "/" + key + ".glb";
        rl::NodeModel* m = rl::LoadNodeModel(path.c_str());
        if (!m) missing += " " + path;
        return m;
    };
    for (int t = 0; t < int(UnitType::COUNT); ++t) {
        const UnitDef& d = unitDef(UnitType(t));
        p.turret[t] = -1;
        if (d.infantry) continue;
        p.unit[t] = load(d.key);
        if (p.unit[t]) p.turret[t] = rl::FindModelNode(p.unit[t], "Turret");
    }
    const char* soldiers[4] = {"marine", "marine_prone", "ija", "ija_prone"};
    for (int i = 0; i < 4; ++i) p.soldier[i] = load(soldiers[i]);
    p.palm = load("tree_palm");
    p.revetment = load("revetment");
    p.crown = rl::GenMeshSphere(1.0f, 4, 8);
    p.mat = rl::LoadMaterialDefault();
    p.haveCrown = true;
}

void Land::unloadAssets() {
    if (!p_) return;
    Impl& p = *p_;
    clear();
    for (auto*& m : p.unit) { rl::UnloadNodeModel(m); m = nullptr; }
    for (auto*& m : p.soldier) { rl::UnloadNodeModel(m); m = nullptr; }
    rl::UnloadNodeModel(p.palm); p.palm = nullptr;
    rl::UnloadNodeModel(p.revetment); p.revetment = nullptr;
    if (p.haveCrown) { rl::UnloadMesh(p.crown); rl::UnloadMaterial(p.mat); p.crown = rl::Mesh{}; p.mat = rl::Material{}; p.haveCrown = false; }
}

void Land::clear() {
    for (IslandMesh& m : p_->islands) Impl::free(m);
    p_->islands.clear();
}

IslandMesh Land::Impl::build(const Island& isl) {
    IslandMesh out;
    out.id = isl.id; out.center = isl.center; out.half = isl.half;
    const int n = isl.n;
    auto local = [&](int ix, int iz, float y) { return G(V3{-isl.half + float(ix) * isl.cell, y, -isl.half + float(iz) * isl.cell}); };
    auto H = [&](int ix, int iz) { return isl.h[size_t(std::clamp(iz, 0, n - 1) * n + std::clamp(ix, 0, n - 1))]; };

    // ---- terrain: every grid square that is above water or next to it ----
    {
        MeshBuilder b;
        auto vtx = [&](int ix, int iz) {
            const int i = iz * n + ix;
            const float gx = (H(ix + 1, iz) - H(ix - 1, iz)) / (2 * isl.cell), gz = (H(ix, iz + 1) - H(ix, iz - 1)) / (2 * isl.cell);
            Surface s = Surface(isl.surf[size_t(i)]);
            if (isl.h[size_t(i)] <= 0) s = Surface::Reef;
            const float j = hashf(ix, iz, isl.id);
            Color c = surfaceColor(s, j);
            if (s == Surface::Jungle) c = scaled(Color(0.20f, 0.24f, 0.12f), 0.85f + 0.3f * j);   // the forest floor, where it shows
            b.vert(local(ix, iz, H(ix, iz)), G(norm(V3{-gx, 1, -gz})), c);
        };
        for (int iz = 0; iz < n - 1; ++iz)
            for (int ix = 0; ix < n - 1; ++ix) {
                const float h00 = isl.h[size_t(iz * n + ix)], h10 = isl.h[size_t(iz * n + ix + 1)];
                const float h01 = isl.h[size_t((iz + 1) * n + ix)], h11 = isl.h[size_t((iz + 1) * n + ix + 1)];
                if (std::max(std::max(h00, h10), std::max(h01, h11)) < -0.4f) continue;   // under the (opaque) sea
            if (isl.hiddenQuad(ix, iz)) continue;                                    // a detail window draws it
                vtx(ix, iz); vtx(ix + 1, iz); vtx(ix + 1, iz + 1);
                vtx(ix, iz); vtx(ix + 1, iz + 1); vtx(ix, iz + 1);
            }
        // on a coarse grid a cell is wider than the runway: lay the strip over the ground in 40 m pieces
        if (isl.cell > 30)
            for (const Runway& rw : isl.runways) {
                const V3 f = norm(V3{rw.b.x - rw.a.x, 0, rw.b.z - rw.a.z}), r{-f.z, 0, f.x};
                const float L = len(V3{rw.b.x - rw.a.x, 0, rw.b.z - rw.a.z});
                const int segs = std::max(1, int(L / 40.0f));
                auto at = [&](float t, float side) {
                    const V3 p = rw.a + f * t + r * (side * rw.halfWidth);
                    return G(V3{p.x - isl.center.x, isl.heightAt(p.x, p.z) + 0.35f, p.z - isl.center.z});
                };
                const rl::Vector3 up = G(V3{0, 1, 0});
                // wound like the terrain's squares: compare the sign of the cross product's vertical
                auto crossY = [](rl::Vector3 p, rl::Vector3 q, rl::Vector3 r) {
                    const float ax = q.x - p.x, az = q.z - p.z, bx = r.x - p.x, bz = r.z - p.z;
                    return az * bx - ax * bz;
                };
                const float ref = crossY(local(0, 0, 0), local(1, 0, 0), local(1, 1, 0));
                for (int k = 0; k < segs; ++k) {
                    const float t0 = L * float(k) / float(segs), t1 = L * float(k + 1) / float(segs);
                    const Color c = surfaceColor(Surface::Runway, hashf(k, isl.id, 31));
                    const rl::Vector3 A = at(t0, -1), B = at(t1, -1), C = at(t1, 1), D = at(t0, 1);
                    if ((crossY(A, B, C) > 0) == (ref > 0)) { b.vert(A, up, c); b.vert(B, up, c); b.vert(C, up, c); b.vert(A, up, c); b.vert(C, up, c); b.vert(D, up, c); }
                    else { b.vert(A, up, c); b.vert(C, up, c); b.vert(B, up, c); b.vert(A, up, c); b.vert(D, up, c); b.vert(C, up, c); }
                }
            }
        if (!b.empty()) out.terrain = b.finish();
    }

    // ---- the jungle canopy: a surface over every all-jungle grid square, walls of foliage where it ends ----
    {
        MeshBuilder b;
        auto CH = [&](int ix, int iz) {
            const int i = std::clamp(iz, 0, n - 1) * n + std::clamp(ix, 0, n - 1);
            return jungle(isl, i) ? canopyTop(isl, i) : isl.h[size_t(i)] + 6.0f;
        };
        // the forest edge must not follow the grid: every canopy point is pushed about by up to 40% of a cell
        auto jl = [&](int ix, int iz, float y, V3 o = {}) {
            const float jx = (hashf(ix, iz, 21) - 0.5f) * 0.8f * isl.cell, jz = (hashf(ix, iz, 22) - 0.5f) * 0.8f * isl.cell;
            return G(V3{-isl.half + float(ix) * isl.cell + jx + o.x, y, -isl.half + float(iz) * isl.cell + jz + o.z});
        };
        auto top = [&](int ix, int iz) { return canopyTop(isl, iz * n + ix) + 2.5f * (hashf(ix, iz, 11) - 0.5f); };
        auto cv = [&](int ix, int iz) {
            const float gx = (CH(ix + 1, iz) - CH(ix - 1, iz)) / (2 * isl.cell), gz = (CH(ix, iz + 1) - CH(ix, iz - 1)) / (2 * isl.cell);
            const float k = 0.72f + 0.5f * hashf(ix, iz, isl.id + 7) * (0.6f + 0.4f * hashf(ix / 3, iz / 3, 2));
            b.vert(jl(ix, iz, top(ix, iz)), G(norm(V3{-gx * 0.5f, 1, -gz * 0.5f})), Color(0.15f * k, 0.28f * k, 0.10f * k));
        };
        auto sq = [&](int ix, int iz) {
            return ix >= 0 && iz >= 0 && ix < n - 1 && iz < n - 1 && !isl.hiddenQuad(ix, iz) && jungle(isl, iz * n + ix) && jungle(isl, iz * n + ix + 1) &&
                   jungle(isl, (iz + 1) * n + ix) && jungle(isl, (iz + 1) * n + ix + 1);
        };
        auto wall = [&](int ax, int az, int bx, int bz, V3 outward) {
            const int ia = az * n + ax, ib = bz * n + bx;
            const rl::Vector3 p0 = jl(ax, az, top(ax, az)), p1 = jl(bx, bz, top(bx, bz));
            const rl::Vector3 p2 = jl(bx, bz, isl.h[size_t(ib)] - 0.5f, outward * 5.0f), p3 = jl(ax, az, isl.h[size_t(ia)] - 0.5f, outward * 5.0f);
            const rl::Vector3 nn = G(norm(outward + V3{0, 0.6f, 0}));
            const float k = 0.75f + 0.25f * hashf(ax, az, 13);
            const Color hi(0.26f * k, 0.42f * k, 0.16f * k), lo(0.20f, 0.30f, 0.12f);
            b.vert(p0, nn, hi); b.vert(p2, nn, lo); b.vert(p1, nn, hi);
            b.vert(p0, nn, hi); b.vert(p3, nn, lo); b.vert(p2, nn, lo);
        };
        for (int iz = 0; iz < n - 1; ++iz)
            for (int ix = 0; ix < n - 1; ++ix) {
                if (!sq(ix, iz)) continue;
                cv(ix, iz); cv(ix + 1, iz); cv(ix + 1, iz + 1);
                cv(ix, iz); cv(ix + 1, iz + 1); cv(ix, iz + 1);
                if (!sq(ix - 1, iz)) wall(ix, iz + 1, ix, iz, {-1, 0, 0});
                if (!sq(ix + 1, iz)) wall(ix + 1, iz, ix + 1, iz + 1, {1, 0, 0});
                if (!sq(ix, iz - 1)) wall(ix, iz, ix + 1, iz, {0, 0, -1});
                if (!sq(ix, iz + 1)) wall(ix + 1, iz + 1, ix, iz + 1, {0, 0, 1});
            }
        if (!b.empty()) out.canopy = b.finish();
    }

    // ---- the reef flat and lagoon: pale water over the coral, a translucent sheet of water just above the sea ----
    {
        MeshBuilder b;
        auto rv = [&](int ix, int iz) {
            const float h = isl.h[size_t(iz * n + ix)];
            const float a = h > 0 ? 0.0f : clampf(0.75f * (1.0f + h / 4.0f), 0, 0.75f);
            b.vert(local(ix, iz, 0.06f), {0, 1, 0}, Color(0.36f, 0.80f, 0.76f, a));
        };
        for (int iz = 0; iz < n - 1; ++iz)
            for (int ix = 0; ix < n - 1; ++ix) {
                const float h00 = isl.h[size_t(iz * n + ix)], h11 = isl.h[size_t((iz + 1) * n + ix + 1)];
                const float h10 = isl.h[size_t(iz * n + ix + 1)], h01 = isl.h[size_t((iz + 1) * n + ix)];
                const float lo = std::min(std::min(h00, h10), std::min(h01, h11)), hi = std::max(std::max(h00, h10), std::max(h01, h11));
                if (hi < -4.0f || lo > 0.0f) continue;
                if (isl.hiddenQuad(ix, iz)) continue;
                rv(ix, iz); rv(ix + 1, iz); rv(ix + 1, iz + 1);
                rv(ix, iz); rv(ix + 1, iz + 1); rv(ix, iz + 1);
            }
        if (!b.empty()) out.reef = b.finish();
    }

    // ---- trees, in 1 km tiles ----
    const float tile = 1000;
    const int tiles = int(std::ceil(2 * isl.half / tile));
    out.tiles.resize(size_t(tiles * tiles));
    for (int tx = 0; tx < tiles; ++tx)
        for (int tz = 0; tz < tiles; ++tz) {
            TreeTile& t = out.tiles[size_t(tx * tiles + tz)];
            t.center = {-isl.half + (float(tx) + 0.5f) * tile, 0, -isl.half + (float(tz) + 0.5f) * tile};
            t.radius = tile * 0.71f + 40.0f;
        }
    auto tree = [](float yaw, float sx, float sy, rl::Vector3 at) {
        return rl::MatrixMultiply(rl::MatrixMultiply(rl::MatrixScale(sx, sy, sx), rl::MatrixRotateY(yaw)), rl::MatrixTranslate(at.x, at.y, at.z));
    };
    for (int iz = 0; iz < n; ++iz)
        for (int ix = 0; ix < n; ++ix) {
            const int i = iz * n + ix;
            const float can = float(isl.canopy[size_t(i)]), h = isl.h[size_t(i)];
            if (can <= 0 || h <= 0) continue;
            if (!isl.hidden.empty() && isl.hidden[size_t(i)]) continue;   // the detail window has its own
            const Surface s = Surface(isl.surf[size_t(i)]);
            const float jx = (hashf(ix, iz, 3) - 0.5f) * isl.cell * 0.8f, jz = (hashf(ix, iz, 4) - 0.5f) * isl.cell * 0.8f;
            const float x = -isl.half + float(ix) * isl.cell + jx, z = -isl.half + float(iz) * isl.cell + jz;
            TreeTile& t = out.tiles[size_t(std::clamp(int((x + isl.half) / tile), 0, tiles - 1) * tiles + std::clamp(int((z + isl.half) / tile), 0, tiles - 1))];
            const float yaw = hashf(ix, iz, 5) * 6.2832f;
            if (s == Surface::Sand || isl.style == 1) {   // coconut palms: every beach cell, and through the coral islands' groves
                if (s != Surface::Sand && hashf(ix, iz, 6) > 0.35f) continue;
                const float sc = (can + 3.0f) / 20.0f;
                const float gy = isl.heightAt(isl.center.x + x, isl.center.z + z);
                t.palms.push_back(tree(yaw, sc, sc, G(V3{x, gy - 0.3f, z})));
                if (s == Surface::Sand && hashf(ix, iz, 8) > 0.5f) {   // and a second one leaning another way
                    const float sc2 = sc * 0.85f;
                    t.palms.push_back(tree(yaw + 2.4f, sc2, sc2, G(V3{x + 6, gy - 0.3f, z - 4})));
                }
            } else if (s == Surface::Jungle) {   // emergent crowns over the canopy, and a ragged fringe along its edge
                bool edge = false;
                for (int q = 0; q < 4; ++q) {
                    const int qx = ix + (q == 0) - (q == 1), qz = iz + (q == 2) - (q == 3);
                    if (qx < 0 || qz < 0 || qx >= n || qz >= n || !jungle(isl, qz * n + qx)) edge = true;
                }
                if (!edge && hashf(ix, iz, 6) > 0.3f) continue;
                const float r = (edge ? 6.0f : 5.0f) + 4.0f * hashf(ix, iz, 7);
                const float topY = canopyTop(isl, i) - (edge ? 3.0f : 0.0f);
                t.crowns.push_back(tree(yaw, r, r * 0.56f, G(V3{x, topY + r * 0.25f, z})));   // Godot's crown: a sphere 1.4 high, scaled 0.8 in y
                const float k = 0.75f + 0.5f * hashf(ix, iz, 9);
                t.crownCol.push_back(toRl(Color(0.10f * k, 0.20f * k, 0.07f * k)));
            }
        }
    for (const Revetment& r : isl.revetments)
        out.revetments.push_back(poseMatrix(fromEuler(r.heading, 0, 0), V3{r.pos.x - isl.center.x, r.pos.y, r.pos.z - isl.center.z}));
    return out;
}

void Land::prepare(const World& w, V3 eye) {
    Impl& p = *p_;
    p.O = eye;
    // a different world (another mission): start again
    bool same = p.islands.size() <= w.islands.size();
    for (size_t i = 0; same && i < p.islands.size(); ++i) same = p.islands[i].id == w.islands[i].id && len(p.islands[i].center - w.islands[i].center) < 1;
    if (!same) clear();
    while (p.islands.size() < w.islands.size()) p.islands.push_back(p.build(w.islands[p.islands.size()]));

    // infantry: standing or prone (the dead lie where they fell for a while)
    for (int k = 0; k < 4; ++k) { p.infantry[k].clear(); p.infantryDist[k].clear(); }
    for (const GroundUnit& u : w.units) {
        if (!u.def().infantry || (u.dead && u.deadTime > 240)) continue;
        const float d = len(u.pos - eye);
        if (d > 2500) continue;
        const bool prone = u.dead || u.state == UnitState::Prone;
        const int k = (u.side == Nation::USN ? 0 : 2) + (prone ? 1 : 0);
        V3 pos = u.pos;
        if (!prone && u.state == UnitState::Move) pos.y += 0.05f * std::fabs(std::sin(u.anim * 6.0f));
        float hdg = u.heading;
        if (u.dead) hdg += float(u.id % 7) * 0.9f;
        p.infantry[k].push_back(poseMatrix(fromEuler(hdg, 0, 0), pos - eye));
        p.infantryDist[k].push_back(d);
    }
}

void Land::drawOpaque(const World& w, float lo, float hi) {
    Impl& p = *p_;
    const rl::Color white{255, 255, 255, 255};
    for (const IslandMesh& m : p.islands) {
        const V3 rel = m.center - p.O;
        const float d = len(V3{rel.x, 0, rel.z});
        const float reach = m.half * 1.42f;
        if (d > 60000 + reach || !overlaps(std::max(0.0f, d - reach), d + reach, lo, hi)) continue;
        const rl::Vector3 at = G(rel);
        const rl::Matrix place = rl::MatrixTranslate(at.x, at.y, at.z);
        if (m.terrain.vertices) rl::DrawMesh(m.terrain, p.mat, place);
        if (m.canopy.vertices) rl::DrawMesh(m.canopy, p.mat, place);
        // trees near the eye, revetments within 9 km
        rl::rlPushMatrix();
        rl::rlMultMatrixf(rl::MatrixToFloatV(place).v);
        for (const TreeTile& t : m.tiles) {
            const float td = len(m.center + t.center - p.O);
            const float t0 = std::max(0.0f, td - t.radius), t1 = td + t.radius;
            if (!overlaps(t0, t1, lo, hi)) continue;
            if (!t.palms.empty() && p.palm && t0 < 3200) rl::DrawNodeModelInstanced(p.palm, t.palms.data(), int(t.palms.size()), white);
            if (!t.crowns.empty() && p.haveCrown && t0 < 5000)
                rl::DrawMeshInstancedTinted(p.crown, p.mat, t.crowns.data(), t.crownCol.data(), int(t.crowns.size()));
        }
        if (!m.revetments.empty() && p.revetment && d - reach < 9000)
            rl::DrawNodeModelInstanced(p.revetment, m.revetments.data(), int(m.revetments.size()), white);
        rl::rlPopMatrix();
    }

    // vehicles, guns and buildings
    for (const GroundUnit& u : w.units) {
        const UnitDef& d = u.def();
        rl::NodeModel* model = d.infantry ? nullptr : p.unit[int(u.type)];
        if (!model) continue;
        const float dist = len(u.pos - p.O), r = std::max(d.halfL, d.halfW) + d.height;
        if (dist > (d.structure ? 12000.0f : 7000.0f) || !overlaps(std::max(0.0f, dist - r), dist + r, lo, hi)) continue;
        rl::ResetNodeTransforms(model);
        const int tn = p.turret[int(u.type)];
        if (tn >= 0) rl::SetNodeTransform(model, tn, rl::MatrixMultiply(rl::MatrixRotateX(-u.turret), rl::GetNodeRestTransform(model, tn)));
        rl::Matrix xf = poseMatrix(fromEuler(u.heading, 0, 0), u.pos - p.O);
        if (u.dead && d.structure && u.type != UnitType::TowerUS) xf = rl::MatrixMultiply(rl::MatrixScale(1.0f, 0.3f, 1.0f), xf);   // knocked flat
        const int lvl = u.dead ? 6 : u.burn > 0 ? 3 : u.health < 0.5f ? 2 : 0;
        const unsigned char k = (unsigned char)(255 * (1.0f - 0.1f * float(lvl)));
        rl::DrawNodeModel(model, xf, {k, k, k, 255});
    }
    for (int k = 0; k < 4; ++k) {
        if (!p.soldier[k] || p.infantry[k].empty()) continue;
        p.scratch.clear();
        for (size_t j = 0; j < p.infantry[k].size(); ++j)
            if (overlaps(std::max(0.0f, p.infantryDist[k][j] - 2), p.infantryDist[k][j] + 2, lo, hi)) p.scratch.push_back(p.infantry[k][j]);
        if (!p.scratch.empty()) rl::DrawNodeModelInstanced(p.soldier[k], p.scratch.data(), int(p.scratch.size()), white);
    }
}

void Land::drawReef(float lo, float hi, float time) {
    Impl& p = *p_;
    for (const IslandMesh& m : p.islands) {
        if (!m.reef.vertices) continue;
        const V3 rel = m.center - p.O;
        const float d = len(V3{rel.x, 0, rel.z}), reach = m.half * 1.42f;
        if (d > 60000 + reach || !overlaps(std::max(0.0f, d - reach), d + reach, lo, hi)) continue;
        const rl::Vector3 at = G(rel);
        rl::DrawWaterMesh(m.reef, rl::MatrixTranslate(at.x, at.y, at.z), {p.O.z, -p.O.x}, time);
    }
}

}  // namespace fd
