#pragma once
// Islands and the ground war on Foundry (the Godot front end's Land.cpp): terrain meshes built once from the
// simulation's heightfields, the jungle canopy as the raised surface the simulation also treats as solid, the pale
// reef flat, palms and jungle crowns instanced in 1 km tiles drawn only near the eye, revetments, the trucks, tanks,
// gun pits and buildings as the Blender models, and the infantry (Marines and Japanese soldiers, standing and prone).
#include "GameState.hpp"

#include <memory>
#include <string>

namespace fd {

class Land {
public:
    Land();
    ~Land();
    Land(const Land&) = delete;
    Land& operator=(const Land&) = delete;

    void loadAssets(const std::string& dir, std::string& missing);   // unit, soldier, tree and revetment models
    void unloadAssets();
    void clear();                                     // a new world: drop the island meshes
    // Builds meshes for islands the world has gained, then works out what is in sight from `eye` this frame.
    void prepare(const pac::World& w, V3 eye);
    // Opaque: terrain, canopy, trees, revetments, units, infantry; only what reaches into [lo, hi] metres from the eye.
    void drawOpaque(const pac::World& w, float lo, float hi);
    void drawReef(float lo, float hi, float time);    // the lagoons, as translucent water: call with the depth mask off

private:
    struct Impl;
    std::unique_ptr<Impl> p_;
};

}  // namespace fd
