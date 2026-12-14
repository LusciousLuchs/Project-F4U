#pragma once
// Game state shared by the front ends (Godot and Foundry): the camera, the HUD toggles, the menu, the updater's
// findings. No engine types: everything is in the simulation's frame (x north, y up, z east).
#include "World.hpp"
#include "Mission.hpp"
#include "Editor.hpp"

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

enum class Mode : uint8_t { Menu, Flying, Debrief, Editor };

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
    // The menu: 0 the top (a side, the custom scenarios, the editor), 1 that side's aircraft, 2 the map, 3 the mission;
    // 4 the list of custom scenarios.
    int menuStep = 0;
    int topSel = 0;                    // step 0: 0 US Navy, 1 Japanese Navy, 2 custom scenarios, 3 the scenario editor
    int side = 0;                      // 0 USN, 1 IJN
    int sel = 0;                       // mission on the menu
    int acSel = 0;                     // aircraft on the menu (a pac::Type; always one of the chosen side's)
    int mapSel = int(pac::MapId::Guadalcanal);
    std::vector<ScenarioEntry> customs; int customSel = 0;
    Editor editor;
    bool custom = false;               // flying a scenario (not a menu mission)
    bool fromEditor = false;           // the flight was the editor's test: back to it afterwards
    pac::Scenario flying;              // the scenario being flown (R flies it again)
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

// The menu's keys, as the front end reads them this frame.
struct MenuKeys {
    bool up = false, down = false;
    bool next = false;     // Enter, Right, gamepad A
    bool back = false;     // Esc, Left, Backspace, gamepad B
    bool fly = false;      // Enter, gamepad A
    bool flyAuto = false;  // A, gamepad Y
    bool edit = false;     // E
    bool newOne = false;   // N
    bool quit = false;     // Esc (on the first step: leave the game)
};
enum class MenuAct : uint8_t { None, Quit, Fly, FlyAuto, PlayCustom, EditCustom, NewScenario };
// Moves through the menu; returns what the front end must do (start g.sel on g.mapSel with g.acSel, play or edit
// g.customs[g.customSel], or open the editor on a new scenario).
MenuAct menuInput(Game& g, const MenuKeys& k);
// The missions the menu offers for the current side and map, in order.
bool missionOffered(const Game& g, int mission);

}  // namespace fd
