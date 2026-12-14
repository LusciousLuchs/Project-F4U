#pragma once
// FlightDeck: the game's root node (main.tscn holds just this node). Everything is C++: it owns the simulation,
// reads the keyboard, mouse and gamepad, runs the menu, missions and debrief, and drives the scene, HUD and sound.
//
// Command line (after "--", e.g. godot --path project -- --mission launch --aircraft f4u):
//   --mission launch|qual|recovery|damaged|sortie|free   --aircraft f4u|sbd|a6m|b5n   --autopilot
//   --view cockpit|chase|orbit|padlock|tower|flyby|other  --other N  --warp SECONDS  --seed N  --damage
//   --timescale N  --help-overlay  --shot PATH --shot-frame N (save a PNG of frame N)  --menu-step 0..4
//   --map pacific|leyte|truk|midway|pearl|makin|guadalcanal|iwojima  --scenario FILE|example:N  --editor
//   --no-update-check  --update-url URL  --update-now  --updates-managed-by-launcher   (see Updater.hpp)
#include "Audio.hpp"
#include "Game.hpp"
#include "Hud.hpp"
#include "Scene.hpp"
#include "Updater.hpp"

#include <godot_cpp/classes/input_event.hpp>
#include <godot_cpp/classes/node3d.hpp>

#include <memory>
#include <set>
#include <vector>

namespace fd {

class FlightDeck : public godot::Node3D {
    GDCLASS(FlightDeck, godot::Node3D)
protected:
    static void _bind_methods() {}
public:
    FlightDeck();
    ~FlightDeck() override;
    void _ready() override;
    void _process(double delta) override;
    void _input(const godot::Ref<godot::InputEvent>& event) override;

private:
    void start(pac::MissionType t, pac::Type ac, bool autopilot);
    void startScenario(const pac::Scenario& sc, bool fromEditor);
    void openEditor(const pac::Scenario& sc, const std::string& path);
    void leaveEditor();
    void editorFrame(float dt);
    void attract();
    void flash(const char* t) { g_->hs.flash = t; g_->hs.flashTime = 2.5f; }
    void playerInput(float dt);
    void commonKeys();
    void menuInput();
    bool pressed(int key) const { return pressed_.count(key) > 0; }   // went down this frame (physical keycode)
    bool held(int key) const;
    bool joyPressed(int button) const { return joyPressed_.count(button) > 0; }
    void setMouseStick(bool on);
    void saveShot(const godot::String& path);

    std::unique_ptr<Game> g_;
    Scene scene_;
    Audio audio_;
    FdHud* hud_ = nullptr;
    Updater* updater_ = nullptr;
    PointerState ptr_;
    std::set<int> pressed_, joyPressed_;
    std::vector<EdKey> edKeys_; std::u32string edText_;   // the editor's keys (with repeats) and typed text this frame
    int frame_ = 0, shotFrame_ = -1;
    godot::String shotPath_;
    bool quitAfterShot_ = false;
    bool quitting_ = false;
    bool fixedCam_ = false; pac::V3 fixedEye_{}, fixedAt_{};   // --camera x,y,z,tx,ty,tz (sim metres): a still view for checks
};

}  // namespace fd
