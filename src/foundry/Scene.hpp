#pragma once
// The 3D scene on Foundry: the sea, the Blender-built ships and aircraft posed from the simulation every frame
// (control surfaces, gear, flaps, hook and propeller animated, parts hidden as they are shot away, panels darkened),
// wakes, and smoke / fire / flak / splashes / tracers / clouds as soft camera-facing sprites. Ported from the Godot
// front end's Scene.cpp.
//
// Floating origin: the eye is at the origin and everything is placed relative to it, so a 100 km battle keeps full
// float precision near the viewer. The scene is drawn as three depth ranges (near, middle, far), each with its own
// clip planes and a cleared depth buffer, so a deck wire close by and a ship on the horizon both resolve.
#include "GameState.hpp"
#include "HudKit.hpp"   // Color, rgba
#include "Land.hpp"

#include <array>
#include <string>
#include <vector>

namespace foundry::compat { struct NodeModel; }

namespace fd {

// Nodes of an aircraft model the game moves or hides (names as the Blender builder writes them).
enum AcNode : int {
    N_PROP, N_PROPDISC, N_AIL_L, N_AIL_R, N_ELEV_L, N_ELEV_R, N_RUDDER,
    N_FLAP_IN_L, N_FLAP_OUT_L, N_FLAP_IN_R, N_FLAP_OUT_R,
    N_DB_IN_L, N_DB_OUT_L, N_DB_IN_R, N_DB_OUT_R,
    N_GEAR_L, N_GEAR_R, N_HOOK, N_STORE, N_CANOPY, N_CANOPY_FRAME, N_CREW, N_GUNNER_GUN, N_TAILWHEEL,
    N_WING_IN_L, N_WING_OUT_L, N_WING_IN_R, N_WING_OUT_R, N_FUS, N_FUS_AFT, N_STAB_L, N_STAB_R, N_FIN, N_ENGINE,
    N_COUNT
};

class Scene {
public:
    // Loads the models from `dir` (aircraft and ship .glb files); false with `error` naming what is missing.
    bool load(const std::string& dir, std::string& error);
    void unload();
    void clear();                                                  // a new world: drop the particles
    void updateParticles(const pac::World& w, float dt);
    void draw(const pac::World& w, const CameraState& cam, float time, float screenW, float screenH);
    float inCloud() const { return inCloud_; }

private:
    struct AcModel { foundry::compat::NodeModel* m = nullptr; std::array<int, N_COUNT> n{}; float radius = 8; };
    struct ShipModel { foundry::compat::NodeModel* m = nullptr; std::vector<int> wires, turrets; int barrier = -1; };
    struct Sprite { V3 a, b; float depth, width; Color c; uint8_t kind; };   // relative to the eye; 0 puff, 1 streak, 2 column
    struct Tri { V3 p[3]; Color c[3]; };                                     // translucent, unlit, relative to the eye
    struct LitTri { V3 p[3]; Color c; };                                     // opaque, lit, relative to the eye
    struct Line { V3 a, b; };
    struct Puff { V3 pos, vel; float age, life, size0, size1; Color c0, c1; bool glow; };

    void addPuff(V3 world, float r, Color c, bool glow);
    void addStreak(V3 a, V3 b, float width, Color c, bool glow);
    void addColumn(V3 base, float h, float width, Color c);
    void clouds(float time);
    void gatherSprites(const pac::World& w, float time);
    void wakes(const pac::World& w);
    void dynamicGeometry(const pac::World& w, float time);   // stores in flight, parachutes, the LSO, deck holes, wires
    void drawDebris(const pac::World& w, int range);
    void poseAircraft(const pac::Aircraft& a, bool fromCockpit);
    void drawSprites(int range, const std::vector<Sprite>& list, bool glow);

    AcModel ac_[int(pac::Type::COUNT)];
    ShipModel ships_[int(pac::ShipClass::COUNT)];
    bool loaded_ = false;
    // eye frame for this frame (sim coordinates)
    V3 O_{}, fwd_{1, 0, 0}, up_{0, 1, 0}, right_{0, 0, 1};
    float tanHalf_ = 0.5f, aspect_ = 1.7f, inCloud_ = 0;
    std::vector<Sprite> alpha_, glow_;
    std::vector<Tri> fx_;
    std::vector<LitTri> lit_;
    std::vector<Line> lines_;
    std::vector<Puff> puffs_;
    std::vector<float> emitTimer_;
    pac::Rng rng_{99};
    Land land_;
};

}  // namespace fd
