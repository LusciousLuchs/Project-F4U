// Flight Deck on the Foundry engine: the window, input, the menu and mission flow, the frame loop. The simulation
// (src/sim) and the camera rig (src/shared) are the same code the Godot front end runs; this file replaces
// src/game/FlightDeck.cpp.
//
// Command line (as in the Godot build, plus a few for checks):
//   --mission KEY --aircraft KEY --view NAME --autopilot --other N --warp SECONDS --seed N --timescale N
//   --damage --help-overlay --menu-step N --camera ex,ey,ez,ax,ay,az --models DIR
//   --size WxH                window size
//   --shot FILE.ppm --shot-frame N [--quit-after-shot]   screenshot of frame N
//   --frames N                quit after N frames
#include "CameraRig.hpp"
#include "HudKit.hpp"
#include "Audio.hpp"
#include "Updater.hpp"
#include "Scene.hpp"

#include "compat/raylib.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace rl = foundry::compat;
using namespace fd;
using namespace pac;

namespace {

float stickAxis(float cur, float target, float dt) {
    const float rate = target != 0 ? (std::fabs(target - cur) > 1 ? 5.0f : 2.4f) : 3.5f;
    return approach(cur, target, rate * dt);
}
View viewFromName(const std::string& s) {
    const char* names[] = {"cockpit", "chase", "orbit", "padlock", "tower", "flyby", "other"};
    for (int i = 0; i < 7; ++i) if (s == names[i]) return View(i);
    return View::Chase;
}
float deadzone(float v) { return std::fabs(v) < 0.12f ? 0.0f : (v - std::copysign(0.12f, v)) / 0.88f; }

class App {
public:
    int run(int argc, char** argv);

private:
    bool pressed(int key) const { return rl::IsKeyPressed(key); }
    bool held(int key) const { return rl::IsKeyDown(key); }
    bool pad() const { return rl::IsGamepadAvailable(0); }
    bool joyPressed(int b) const { return pad() && rl::IsGamepadButtonPressed(0, b); }
    float axis(int a) const { return pad() ? rl::GetGamepadAxisMovement(0, a) : (a >= rl::GAMEPAD_AXIS_LEFT_TRIGGER ? -1.0f : 0.0f); }
    void flash(const char* t) { g_.hs.flash = t; g_.hs.flashTime = 2.5f; }
    void setMouseStick(bool on) {
        g_.hs.mouseStick = on; g_.hs.stickX = g_.hs.stickY = 0;
        if (on) rl::DisableCursor(); else rl::EnableCursor();
    }
    void start(MissionType t, Type ac, bool autopilot);
    void startScenario(const Scenario& sc, bool fromEditor);
    void openEditor(const Scenario& sc, const std::string& path);
    void leaveEditor();
    void editorFrame(float dt);
    void attract();
    void commonKeys();
    void playerInput(float dt);
    void menuInput();
    void frame(float dt);

    Game g_;
    Scene scene_;
    FdHud hud_;
    Audio audio_;
    Updater updater_;
    bool quitting_ = false, fixedCam_ = false, quitAfterShot_ = false;
    V3 fixedEye_{}, fixedAt_{};
    std::string shotPath_;
    int shotFrame_ = -1, frame_ = 0, maxFrames_ = -1;
};

void App::start(MissionType t, Type ac, bool autopilot) {
    Game& g = g_;
    scene_.clear();
    g.w = World();
    g.m = Mission();
    setupMission(g.w, g.m, t, ac, g.seed++, MapId(g.mapSel));
    g.w.playerAutopilot = autopilot;
    g.current = t; g.currentAc = ac;
    g.custom = false; g.fromEditor = false;
    const View keep = g.mode == Mode::Menu ? View::Chase : g.cam.view;
    g.cam = CameraState();
    g.cam.view = keep;
    g.hs.paused = false; g.hs.damagePanel = false; g.hs.flashTime = 0; g.hs.timeScale = 1; g.hs.bailConfirm = 0;
    g.sp = g.sr = g.sy = 0; g.lastMarks = 0;
    g.mode = Mode::Flying;
    audio_.reset();
}

void App::startScenario(const Scenario& sc, bool fromEditor) {
    Game& g = g_;
    scene_.clear();
    g.w = World();
    g.m = Mission();
    setupScenario(g.w, g.m, sc, g.seed++);
    g.custom = true; g.fromEditor = fromEditor; g.flying = sc;
    g.currentAc = sc.player;
    g.cam = CameraState();
    g.cam.view = View::Chase;
    g.hs.paused = false; g.hs.damagePanel = false; g.hs.flashTime = 0; g.hs.timeScale = 1; g.hs.bailConfirm = 0;
    g.sp = g.sr = g.sy = 0; g.lastMarks = 0;
    g.mode = Mode::Flying;
    setMouseStick(false);
    audio_.reset();
}

void App::openEditor(const Scenario& sc, const std::string& path) {
    Game& g = g_;
    g.editor.measure = [this](const std::string& s, float size) { return hud_.measure(s.c_str(), int(size)); };
    g.editor.open(sc, path);
    g.mode = Mode::Editor;
    setMouseStick(false);
    audio_.reset();
}

// Back from the editor (or from its test flight's menu): the custom list, with what was being edited chosen.
void App::leaveEditor() {
    Game& g = g_;
    const std::string path = g.editor.path();
    g.customs = listScenarios();
    g.customSel = 0;
    for (size_t i = 0; i < g.customs.size(); ++i) if (!path.empty() && g.customs[i].path == path) g.customSel = int(i);
    g.menuStep = 4; g.topSel = 2;
    g.fromEditor = false;
    attract();
}

void App::editorFrame(float dt) {
    Game& g = g_;
    EditorInput in;
    const rl::Vector2 mp = rl::GetMousePosition();
    in.mx = mp.x; in.my = mp.y; in.wheel = rl::GetMouseWheelMove();
    in.left = rl::IsMouseButtonDown(rl::MOUSE_BUTTON_LEFT);
    in.right = rl::IsMouseButtonDown(rl::MOUSE_BUTTON_RIGHT);
    in.middle = rl::IsMouseButtonDown(rl::MOUSE_BUTTON_MIDDLE);
    in.ctrl = held(rl::KEY_LEFT_CONTROL) || held(rl::KEY_RIGHT_CONTROL);
    in.shift = held(rl::KEY_LEFT_SHIFT) || held(rl::KEY_RIGHT_SHIFT);
    const std::pair<int, EdKey> map[] = {
        {rl::KEY_UP, EdKey::Up}, {rl::KEY_DOWN, EdKey::Down}, {rl::KEY_LEFT, EdKey::Left}, {rl::KEY_RIGHT, EdKey::Right},
        {rl::KEY_ENTER, EdKey::Enter}, {rl::KEY_KP_ENTER, EdKey::Enter}, {rl::KEY_ESCAPE, EdKey::Escape},
        {rl::KEY_BACKSPACE, EdKey::Backspace}, {rl::KEY_DELETE, EdKey::Delete}, {rl::KEY_TAB, EdKey::Tab}, {rl::KEY_F5, EdKey::F5},
        {rl::KEY_PAGE_UP, EdKey::PageUp}, {rl::KEY_PAGE_DOWN, EdKey::PageDown}, {rl::KEY_S, EdKey::S}, {rl::KEY_Z, EdKey::Z},
        {rl::KEY_D, EdKey::D}, {rl::KEY_N, EdKey::N}};
    for (const auto& [k, e] : map) if (rl::IsKeyPressed(k) || rl::IsKeyPressedRepeat(k)) in.keys.push_back(e);
    for (int c = rl::GetCharPressed(); c > 0; c = rl::GetCharPressed()) in.text += char32_t(c);
    g.editor.update(in, dt, float(rl::GetScreenWidth()), float(rl::GetScreenHeight()));
    if (g.editor.wantPlay) { g.editor.wantPlay = false; startScenario(g.editor.scenario(), true); }
    else if (g.editor.wantExit) { g.editor.wantExit = false; leaveEditor(); }
}

void App::attract() {
    Game& g = g_;
    scene_.clear();
    static const MissionType kinds[] = {MissionType::DeckLaunch, MissionType::Recovery, MissionType::Sortie};
    const MissionType t = kinds[g.attractCount % 3];
    const Type ac = Type((g.attractCount * 3 + 1) % int(Type::COUNT));
    ++g.attractCount;
    g.w = World(); g.m = Mission();
    setupMission(g.w, g.m, t, ac, 77 + uint64_t(g.attractCount));
    g.w.playerAutopilot = true;
    g.cam = CameraState(); g.cam.view = View::Chase; g.cam.dist = 26;
    g.mode = Mode::Menu;
    setMouseStick(false);
    audio_.reset();
}

void App::commonKeys() {
    Game& g = g_;
    HudState& hs = g.hs;
    if (pressed(rl::KEY_P) || joyPressed(rl::GAMEPAD_BUTTON_MIDDLE_RIGHT)) hs.paused = !hs.paused;
    if (pressed(rl::KEY_F9)) hs.help = !hs.help;
    if (pressed(rl::KEY_F10)) hs.hidden = !hs.hidden;
    if (pressed(rl::KEY_F11)) rl::ToggleFullscreen();
    if (pressed(rl::KEY_TAB)) hs.damagePanel = !hs.damagePanel;
    if (pressed(rl::KEY_L)) hs.labels = !hs.labels;
    if (pressed(rl::KEY_PAGE_UP)) hs.timeScale = std::min(8, hs.timeScale * 2);
    if (pressed(rl::KEY_PAGE_DOWN)) hs.timeScale = std::max(1, hs.timeScale / 2);
    const View views[] = {View::Cockpit, View::Chase, View::Orbit, View::Padlock, View::Tower, View::FlyBy, View::Other};
    const int fkeys[] = {rl::KEY_F1, rl::KEY_F2, rl::KEY_F3, rl::KEY_F4, rl::KEY_F5, rl::KEY_F6, rl::KEY_F7};
    int chosen = -1;
    for (int k = 0; k < 7; ++k) if (pressed(fkeys[k])) chosen = k;
    if (joyPressed(rl::GAMEPAD_BUTTON_MIDDLE_LEFT)) chosen = (int(g.cam.view) + 1) % 6;
    if (chosen >= 0) {
        g.cam.view = views[chosen]; g.cam.smoothInit = false; g.cam.flyByValid = false;
        if (views[chosen] == View::Cockpit) { g.cam.headYaw = g.cam.headPitch = 0; g.cam.fovy = 68; }
        if (views[chosen] == View::Chase || views[chosen] == View::Other) g.cam.dist = 22;
    }
    if (pressed(rl::KEY_N)) {
        const int n = int(g.w.aircraft.size());
        for (int k = 1; k <= n; ++k) {
            const int i = (std::max(g.cam.otherIdx, 0) + k) % n;
            if (i != g.w.player && g.w.ac(i).status != Status::Sunk) { g.cam.otherIdx = i; break; }
        }
        g.cam.view = View::Other; g.cam.smoothInit = false;
    }
    if (pressed(rl::KEY_F12)) {
        char name[64];
        std::snprintf(name, sizeof name, "flight_deck_%lld.ppm", (long long)(rl::GetTime() * 1000));
        rl::TakeScreenshot(name);
        flash("Screenshot saved");
    }
}

void App::playerInput(float dt) {
    Game& g = g_;
    Aircraft* a = g.w.playerAc();
    if (!a) return;
    HudState& hs = g.hs;
    Controls& c = a->ctl;
    if (pressed(rl::KEY_T)) {
        g.w.playerAutopilot = !g.w.playerAutopilot;
        if (!g.w.playerAutopilot) { g.sp = c.pitch; g.sr = c.roll; g.sy = c.yaw; c.fire = false; }
        flash(g.w.playerAutopilot ? "Autopilot ON" : "Autopilot OFF: you have the aircraft");
    }
    if (!a->controllable()) return;
    if (pressed(rl::KEY_K)) { a->chargeGuns(); flash("Charging guns"); }
    if (pressed(rl::KEY_O)) {
        if (a->eng.extinguishers <= 0) flash("No extinguisher left");
        else flash(a->useExtinguisher() ? "Engine fire out" : "Extinguisher fired");
    }
    if (pressed(rl::KEY_J)) {
        if (hs.bailConfirm > 0) { a->bailOut(); hs.bailConfirm = 0; g.cam.view = View::Chase; }
        else { hs.bailConfirm = 2.0f; flash("Press J again to bail out"); }
    }
    if (g.w.playerAutopilot) return;

    // stick: keyboard (rate-limited so taps give small inputs), mouse stick, gamepad
    float tp = 0, tr = 0, ty = 0;
    if (held(rl::KEY_S) || held(rl::KEY_DOWN)) tp += 1;
    if (held(rl::KEY_W) || held(rl::KEY_UP)) tp -= 1;
    if (held(rl::KEY_A) || held(rl::KEY_LEFT)) tr -= 1;
    if (held(rl::KEY_D) || held(rl::KEY_RIGHT)) tr += 1;
    if (held(rl::KEY_Q)) ty -= 1;
    if (held(rl::KEY_E)) ty += 1;
    g.sp = stickAxis(g.sp, tp, dt); g.sr = stickAxis(g.sr, tr, dt); g.sy = stickAxis(g.sy, ty, dt);
    if (pressed(rl::KEY_M)) setMouseStick(!hs.mouseStick);
    if (hs.mouseStick) {
        if (!rl::IsMouseButtonDown(rl::MOUSE_BUTTON_RIGHT)) {
            const rl::Vector2 d = rl::GetMouseDelta();
            hs.stickX = clampf(hs.stickX + d.x * 0.004f, -1, 1);
            hs.stickY = clampf(hs.stickY + d.y * 0.004f, -1, 1);
        }
        if (rl::IsMouseButtonPressed(rl::MOUSE_BUTTON_MIDDLE)) hs.stickX = hs.stickY = 0;
    }
    const float jx = deadzone(axis(rl::GAMEPAD_AXIS_LEFT_X)), jy = deadzone(axis(rl::GAMEPAD_AXIS_LEFT_Y));
    const float jr = deadzone(axis(rl::GAMEPAD_AXIS_RIGHT_X)), jt = deadzone(axis(rl::GAMEPAD_AXIS_RIGHT_Y));
    c.pitch = clampf(g.sp + (hs.mouseStick ? hs.stickY : 0) + jy, -1, 1);
    c.roll = clampf(g.sr + (hs.mouseStick ? hs.stickX : 0) + jx, -1, 1);
    c.yaw = clampf(g.sy + jr, -1, 1);
    // engine
    if (held(rl::KEY_LEFT_SHIFT) || held(rl::KEY_RIGHT_SHIFT)) c.throttle = clampf(c.throttle + 0.5f * dt, 0, 1);
    if (held(rl::KEY_LEFT_CONTROL) || held(rl::KEY_RIGHT_CONTROL)) c.throttle = clampf(c.throttle - 0.5f * dt, 0, 1);
    if (jt != 0) c.throttle = clampf(c.throttle - jt * 0.6f * dt, 0, 1);
    for (int k = 0; k <= 9; ++k) if (pressed(rl::KEY_ZERO + k)) c.throttle = k == 0 ? 1.0f : float(k) * 0.1f;
    if (pressed(rl::KEY_X)) {
        if (a->def->engine.wepW <= 0) flash("No water injection on this engine");
        else { c.wep = !c.wep; flash(c.wep ? "War emergency power (water injection)" : "Military power"); }
    }
    if (pressed(rl::KEY_C)) { c.cowlOpen = !c.cowlOpen; flash(c.cowlOpen ? "Cowl flaps open" : "Cowl flaps closed"); }
    // systems
    if (pressed(rl::KEY_G) || joyPressed(rl::GAMEPAD_BUTTON_RIGHT_FACE_LEFT)) {
        if (a->def->fixedGear) flash("Fixed undercarriage");
        else { c.gearDown = !c.gearDown; flash(c.gearDown ? "Gear down" : "Gear up"); }
    }
    if (pressed(rl::KEY_F) || joyPressed(rl::GAMEPAD_BUTTON_RIGHT_TRIGGER_1)) c.flaps = std::min(1.0f, c.flaps + 0.25f);
    if (pressed(rl::KEY_V) || joyPressed(rl::GAMEPAD_BUTTON_LEFT_TRIGGER_1)) c.flaps = std::max(0.0f, c.flaps - 0.25f);
    if (pressed(rl::KEY_H) || joyPressed(rl::GAMEPAD_BUTTON_RIGHT_FACE_RIGHT)) { c.hookDown = !c.hookDown; flash(c.hookDown ? "Hook down" : "Hook up"); }
    if (pressed(rl::KEY_Z)) {
        if (a->def->diveBrakeCdA <= 0) flash("No dive brakes on this aircraft");
        else { c.diveBrakes = !c.diveBrakes; flash(c.diveBrakes ? "Dive brakes open" : "Dive brakes closed"); }
    }
    if (pressed(rl::KEY_ENTER) || pressed(rl::KEY_KP_ENTER) || joyPressed(rl::GAMEPAD_BUTTON_RIGHT_FACE_DOWN)) {
        if (a->bombAboard && a->status == Status::Flying) { c.release = true; flash(a->torpedoLoad ? "Torpedo away" : "Bomb away"); }
        else if (a->def->bombKg > 0 && !a->bombAboard) flash("Nothing left to drop");
    }
    c.brakes = held(rl::KEY_B) || axis(rl::GAMEPAD_AXIS_LEFT_TRIGGER) > 0.0f;   // triggers: -1 released .. 1 fully pulled
    if (held(rl::KEY_LEFT_BRACKET)) c.trimPitch = clampf(c.trimPitch - 0.25f * dt, -1, 1);
    if (held(rl::KEY_RIGHT_BRACKET)) c.trimPitch = clampf(c.trimPitch + 0.25f * dt, -1, 1);
    if (held(rl::KEY_SEMICOLON)) c.trimYaw = clampf(c.trimYaw - 0.25f * dt, -1, 1);
    if (held(rl::KEY_APOSTROPHE)) c.trimYaw = clampf(c.trimYaw + 0.25f * dt, -1, 1);
    // guns
    const bool lmb = rl::IsMouseButtonDown(rl::MOUSE_BUTTON_LEFT) && g.cam.view != View::Orbit;
    c.fire = held(rl::KEY_SPACE) || lmb || axis(rl::GAMEPAD_AXIS_RIGHT_TRIGGER) > 0.0f;
}

// The menu: a side, its aircraft, a map, a mission; or the custom scenarios; or the editor (GameState: menuInput).
void App::menuInput() {
    Game& g = g_;
    MenuKeys k;
    k.up = pressed(rl::KEY_UP) || pressed(rl::KEY_W) || joyPressed(rl::GAMEPAD_BUTTON_LEFT_FACE_UP);
    k.down = pressed(rl::KEY_DOWN) || pressed(rl::KEY_S) || joyPressed(rl::GAMEPAD_BUTTON_LEFT_FACE_DOWN);
    k.fly = pressed(rl::KEY_ENTER) || pressed(rl::KEY_KP_ENTER) || joyPressed(rl::GAMEPAD_BUTTON_RIGHT_FACE_DOWN);
    k.next = k.fly || pressed(rl::KEY_RIGHT) || pressed(rl::KEY_D) || joyPressed(rl::GAMEPAD_BUTTON_LEFT_FACE_RIGHT);
    k.back = pressed(rl::KEY_ESCAPE) || pressed(rl::KEY_LEFT) || pressed(rl::KEY_BACKSPACE) ||
             joyPressed(rl::GAMEPAD_BUTTON_RIGHT_FACE_RIGHT) || joyPressed(rl::GAMEPAD_BUTTON_LEFT_FACE_LEFT);
    k.quit = pressed(rl::KEY_ESCAPE) || joyPressed(rl::GAMEPAD_BUTTON_RIGHT_FACE_RIGHT);
    k.flyAuto = pressed(rl::KEY_A) || joyPressed(rl::GAMEPAD_BUTTON_RIGHT_FACE_UP);
    k.edit = pressed(rl::KEY_E);
    k.newOne = pressed(rl::KEY_N);
    if (pressed(rl::KEY_F9)) g.hs.help = !g.hs.help;
    if (pressed(rl::KEY_U)) updater_.install();
    if (pressed(rl::KEY_F11)) rl::ToggleFullscreen();
    switch (fd::menuInput(g, k)) {
    case MenuAct::Quit: quitting_ = true; break;
    case MenuAct::Fly: start(MissionType(g.sel), Type(g.acSel), false); break;
    case MenuAct::FlyAuto: start(MissionType(g.sel), Type(g.acSel), true); break;
    case MenuAct::PlayCustom: startScenario(g.customs[size_t(g.customSel)].sc, false); break;
    case MenuAct::EditCustom: {
        const ScenarioEntry& e = g.customs[size_t(g.customSel)];
        openEditor(e.sc, e.example || !e.ok ? std::string() : e.path);
        break;
    }
    case MenuAct::NewScenario: openEditor(newScenario(MapId(g.mapSel), Type(g.acSel)), ""); break;
    default: break;
    }
}

void App::frame(float rawDt) {
    Game& g = g_;
    HudState& hs = g.hs;
    const float frameDt = std::min(rawDt, 0.1f);
    g.time += frameDt;
    if (hs.flashTime > 0) hs.flashTime -= frameDt;
    if (hs.bailConfirm > 0) hs.bailConfirm -= frameDt;

    if (g.mode == Mode::Editor) {
        editorFrame(frameDt);
    } else if (g.mode == Mode::Menu) {
        g.menuTime += frameDt;
        menuInput();
        if (g.mode == Mode::Menu && !quitting_) {
            g.w.update(frameDt); updateMission(g.w, g.m, frameDt);
            if (g.m.over || g.m.time > 200) attract();
        }
    } else {
        if (pressed(rl::KEY_ESCAPE)) { if (g.fromEditor) { g.mode = Mode::Editor; audio_.reset(); } else attract(); }
        else {
            commonKeys();
            if (g.mode == Mode::Flying) playerInput(frameDt);
            if (g.mode == Mode::Debrief) {
                if (pressed(rl::KEY_ENTER) || pressed(rl::KEY_KP_ENTER)) { if (g.fromEditor) { g.mode = Mode::Editor; audio_.reset(); } else attract(); }
                else if (pressed(rl::KEY_R)) { if (g.custom) startScenario(g.flying, g.fromEditor); else start(g.current, g.currentAc, g.w.playerAutopilot); }
            }
            if (!hs.paused && g.mode != Mode::Menu && g.mode != Mode::Editor) {
                const float simDt = frameDt * float(hs.timeScale);
                g.w.update(simDt);
                updateMission(g.w, g.m, simDt);
                if (g.m.over && g.mode == Mode::Flying && shotFrame_ < 0) { g.mode = Mode::Debrief; setMouseStick(false); }
            }
        }
    }
    const float pdt = hs.paused ? 0.0f : frameDt * float(hs.timeScale);
    scene_.updateParticles(g.w, pdt);
    if (g.w.player >= 0) {
        const Aircraft& pl = g.w.ac(g.w.player);
        if (pl.marks.size() > g.lastMarks) { g.cam.shake = std::min(0.05f, g.cam.shake + 0.012f * float(pl.marks.size() - g.lastMarks)); g.lastMarks = pl.marks.size(); }
    }
    PointerState p;
    const rl::Vector2 md = rl::GetMouseDelta();
    p.dx = md.x; p.dy = md.y; p.wheel = rl::GetMouseWheelMove();
    p.right = rl::IsMouseButtonDown(rl::MOUSE_BUTTON_RIGHT);
    p.left = rl::IsMouseButtonDown(rl::MOUSE_BUTTON_LEFT) && g.mode != Mode::Menu;
    p.middle = rl::IsMouseButtonDown(rl::MOUSE_BUTTON_MIDDLE);
    if (hs.mouseStick && g.mode == Mode::Flying && !p.right) p.dx = p.dy = 0;
    updateCamera(g.cam, g.w, hs.paused ? 0.0f : frameDt, p);
    if (fixedCam_) {
        g.cam.eye = fixedEye_; g.cam.fwd = norm(fixedAt_ - fixedEye_);
        g.cam.up = norm(cross(cross(g.cam.fwd, V3{0, 1, 0}), g.cam.fwd)); g.cam.fovy = 50;
    }
    audio_.update(g.w, g.cam, frameDt, hs.paused || g.mode == Mode::Menu || g.mode == Mode::Editor);
    updater_.poll(frameDt);
    if (updater_.quitRequested()) quitting_ = true;

    const float W = float(rl::GetScreenWidth()), H = float(rl::GetScreenHeight());
    rl::BeginDrawing();
    if (g.mode == Mode::Editor) {
        rl::ClearBackground({12, 16, 22, 255});
    } else {
        rl::ClearBackground({163, 189, 214, 255});
        scene_.draw(g.w, g.cam, g.w.time, W, H);
        hs.inCloud = scene_.inCloud();
    }
    hud_.draw(W, H);
    rl::EndDrawing();
}

int App::run(int argc, char** argv) {
    Game& g = g_;
    std::string missionKey, acKey = "f4u", viewArg, modelDir, mapKeyArg, scenarioPath;
    bool editorArg = false;
    bool acGiven = false, autopilot = false, damage = false, help = false;
    int menuStep = -1, otherIdx = -1, timeScale = 1, width = 1600, height = 900;
    float warp = 0;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        const bool hasNext = i + 1 < argc;
        if (a == "--mission" && hasNext) missionKey = argv[++i];
        else if (a == "--aircraft" && hasNext) { acKey = argv[++i]; acGiven = true; }
        else if (a == "--view" && hasNext) viewArg = argv[++i];
        else if (a == "--other" && hasNext) otherIdx = std::atoi(argv[++i]);
        else if (a == "--warp" && hasNext) warp = float(std::atof(argv[++i]));
        else if (a == "--seed" && hasNext) g.seed = uint64_t(std::atoll(argv[++i]));
        else if (a == "--timescale" && hasNext) timeScale = std::atoi(argv[++i]);
        else if (a == "--shot" && hasNext) shotPath_ = argv[++i];
        else if (a == "--shot-frame" && hasNext) shotFrame_ = std::atoi(argv[++i]);
        else if (a == "--quit-after-shot") quitAfterShot_ = true;
        else if (a == "--frames" && hasNext) maxFrames_ = std::atoi(argv[++i]);
        else if (a == "--models" && hasNext) modelDir = argv[++i];
        else if (a == "--size" && hasNext) std::sscanf(argv[++i], "%dx%d", &width, &height);
        else if (a == "--camera" && hasNext) {
            float f[6];
            if (std::sscanf(argv[++i], "%f,%f,%f,%f,%f,%f", &f[0], &f[1], &f[2], &f[3], &f[4], &f[5]) == 6) {
                fixedCam_ = true; fixedEye_ = {f[0], f[1], f[2]}; fixedAt_ = {f[3], f[4], f[5]};
            }
        }
        else if (a == "--menu-step" && hasNext) menuStep = std::atoi(argv[++i]);
        else if (a == "--map" && hasNext) mapKeyArg = argv[++i];
        else if (a == "--scenario" && hasNext) scenarioPath = argv[++i];
        else if (a == "--editor") editorArg = true;
        else if (a == "--autopilot") autopilot = true;
        else if (a == "--damage") damage = true;
        else if (a == "--help-overlay") help = true;
    }

    rl::SetConfigFlags(rl::FLAG_WINDOW_RESIZABLE | rl::FLAG_VSYNC_HINT);
    rl::InitWindow(width, height, "Flight Deck");
    if (!rl::IsWindowReady()) { std::fprintf(stderr, "Flight Deck: cannot open a Vulkan window\n"); return 1; }
    rl::SetExitKey(0);   // Esc is the menu's "back"
    rl::EnableShadows(true);

    // the models: next to the executable (installed), else the Godot project's copy (a build tree)
    std::string err;
    std::vector<std::string> dirs;
    if (!modelDir.empty()) dirs.push_back(modelDir);
    const std::string app = ::GetApplicationDirectory();
    dirs.push_back(app + "assets/models");
    dirs.push_back(app + "../project/assets/models");
    dirs.push_back("project/assets/models");
    bool loaded = false;
    for (const std::string& d : dirs)
        if (::DirectoryExists(d.c_str()) && scene_.load(d, err)) { loaded = true; break; }
    if (!loaded) std::fprintf(stderr, "Flight Deck: models not found (%s)\n", err.empty() ? "no assets/models folder" : err.c_str());

    hud_.setGame(&g_);
    hud_.loadFont();
    audio_.init();
    updater_.setup(&g_, argc, argv, ::DirectoryExists((app + "assets/models").c_str()));

    bool okAc = true;
    const Type ac = typeFromKey(acKey.c_str(), &okAc);
    g.acSel = okAc ? int(ac) : 0;
    g.side = aircraftDef(Type(g.acSel)).nation == Nation::USN ? 0 : 1;
    g.topSel = g.side;
    if (!mapKeyArg.empty()) {
        bool okMap = true;
        const MapId mp = mapFromKey(mapKeyArg.c_str(), &okMap);
        if (okMap) g.mapSel = int(mp);
        else std::fprintf(stderr, "Flight Deck: unknown map %s\n", mapKeyArg.c_str());
    }
    if (okAc && acGiven) g.menuStep = 3;
    if (menuStep >= 0) g.menuStep = std::min(menuStep, 4);
    if (g.menuStep == 4) { g.customs = listScenarios(); g.topSel = 2; }
    attract();
    if (!scenarioPath.empty() || editorArg) {
        Scenario sc = newScenario(MapId(g.mapSel), Type(g.acSel));
        std::string err;
        bool loaded = true;
        if (!scenarioPath.empty()) {
            if (scenarioPath.rfind("example:", 0) == 0) {
                const size_t k = size_t(std::atoi(scenarioPath.c_str() + 8));
                if (k < exampleScenarios().size()) sc = exampleScenarios()[k];
                else loaded = false;
            } else loaded = loadScenario(sc, scenarioPath, &err);
            if (!loaded) std::fprintf(stderr, "Flight Deck: cannot load %s %s\n", scenarioPath.c_str(), err.c_str());
        }
        if (editorArg) openEditor(sc, loaded && scenarioPath.rfind("example:", 0) != 0 ? scenarioPath : std::string());
        else if (loaded) { startScenario(sc, false); g.w.playerAutopilot = autopilot; }
    }
    if (!missionKey.empty() || (!scenarioPath.empty() && !editorArg)) {
        for (int t = 0; t < int(MissionType::COUNT); ++t)
            if (missionKey == missionInfo(MissionType(t)).key) { g.sel = t; g.menuStep = 3; start(MissionType(t), Type(g.acSel), autopilot); }
        if (g.mode != Mode::Flying) std::fprintf(stderr, "Flight Deck: unknown mission %s\n", missionKey.c_str());
        if (!viewArg.empty()) g.cam.view = viewFromName(viewArg);
        if (otherIdx >= 0) g.cam.otherIdx = otherIdx;
        if (g.cam.view == View::Cockpit) g.cam.fovy = 68;
        g.hs.damagePanel = damage;
        g.hs.timeScale = std::max(1, timeScale);
        const float step = 1.0f / 60.0f;   // fast-forward (checks of later moments of a mission)
        for (float t = 0; t < warp; t += step) {
            g.w.update(step); updateMission(g.w, g.m, step);
            if (warp - t < 30) scene_.updateParticles(g.w, step);
        }
    }
    g.hs.help = help;

    const bool fixedStep = shotFrame_ >= 0 || maxFrames_ >= 0;   // checks run at a steady 60 Hz whatever the machine
    while (!rl::WindowShouldClose() && !quitting_) {
        frame(fixedStep ? 1.0f / 60.0f : rl::GetFrameTime());
        if (frame_ == shotFrame_ && !shotPath_.empty()) {
            rl::TakeScreenshot(shotPath_.c_str());
            std::printf("Flight Deck: screenshot %s\n", shotPath_.c_str());
        }
        if (quitAfterShot_ && shotFrame_ >= 0 && frame_ >= shotFrame_ + 2) break;   // the capture lands a frame later
        if (maxFrames_ >= 0 && frame_ >= maxFrames_) break;
        ++frame_;
    }
    audio_.shutdown();
    hud_.unloadFont();
    scene_.unload();
    rl::CloseWindow();
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    App app;
    return app.run(argc, argv);
}
