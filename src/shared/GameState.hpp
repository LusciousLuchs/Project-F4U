#pragma once
// Game state shared by the front ends (Godot and Foundry): the camera, the HUD toggles, the menu, the updater's
// findings. No engine types: everything is in the simulation's frame (x north, y up, z east).
#include "World.hpp"
#include "Mission.hpp"

#include <string>
#include <vector>

namespace fd {

using pac::V3;

enum class View : uint8_t { Cockpit, Chase, Orbit, Padlock, Tower, FlyBy, Other, COUNT };
const char* viewName(View v);

struct CameraState {
    View view = View::Chase;
    V3 eye{}, fwd{1, 0, 0}, up{0, 1, 0};
    float fovy = 60;
    float yaw = 0, pitch = 0, dist = 22, headYaw = 0, headPitch = 0;
    V3 smoothEye{}; bool smoothInit = false;
    V3 flyByPoint{}; bool flyByValid = false;
    int otherIdx = -1, padlockTarget = -1;
    float shake = 0;
};

// Mouse state the camera rig reads (filled from the front end's input each frame).
struct PointerState {
    float dx = 0, dy = 0;   // pixels moved this frame
    float wheel = 0;        // notches this frame (+ = away from the user)
    bool left = false, right = false, middle = false;
};

enum class Mode : uint8_t { Menu, Flying, Debrief };

struct HudState {
    bool damagePanel = false, help = false, paused = false, labels = true, hidden = false;
    float inCloud = 0;
    bool mouseStick = false; float stickX = 0, stickY = 0;
    int timeScale = 1;
    float bailConfirm = 0;
    std::string flash; float flashTime = 0;
    float gMax = 1, gMin = 1;
};

// What the updater has found, for the menu's banner (written by the updater, drawn by the HUD).
struct UpdateState {
    enum class Phase : uint8_t { Off, Checking, UpToDate, Available, Downloading, Installing, Failed };
    Phase phase = Phase::Off;
    std::string current, latest, note;  // versions; note: why it failed
    float progress = -1;                // 0..1 while downloading, -1 when the size is unknown
    bool canInstall = false;            // U installs it here (otherwise U opens the release page)
    bool managed = false;               // the Linux launcher installs updates before it starts the game
};

struct Game {
    pac::World w;
    pac::Mission m;
    CameraState cam;
    HudState hs;
    Mode mode = Mode::Menu;
    // The menu is three steps: 0 side (US Navy or Japanese Navy), 1 that side's aircraft, 2 the mission.
    int menuStep = 0;
    int side = 0;                      // 0 USN, 1 IJN
    int sel = 0;                       // mission on the menu
    int acSel = 0;                     // aircraft on the menu (a pac::Type; always one of the chosen side's)
    pac::MissionType current = pac::MissionType::DeckLaunch;
    pac::Type currentAc = pac::Type::F4U;
    uint64_t seed = 1;
    float sp = 0, sr = 0, sy = 0;      // keyboard stick
    size_t lastMarks = 0;
    float menuTime = 0, time = 0;
    int attractCount = 0;
    bool joystick = false;
    UpdateState upd;
};

// The aircraft types of a side (0 USN, 1 IJN), in menu order.
inline std::vector<int> sideAircraft(int side) {
    std::vector<int> v;
    for (int t = 0; t < int(pac::Type::COUNT); ++t)
        if ((pac::aircraftDef(pac::Type(t)).nation == pac::Nation::USN ? 0 : 1) == side) v.push_back(t);
    return v;
}

}  // namespace fd
