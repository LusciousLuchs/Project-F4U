#pragma once
// The Foundry build's updater: the same flow as the Godot build's (src/game/Updater.*), over WinHTTP.
//
// A moment after start (installed copies only: assets/models next to the executable) a worker thread asks the
// GitHub API for the latest release. If its tag is newer than this build's version, the menu shows a banner. U
// downloads SHA256SUMS and FlightDeck-Foundry-<version>-Setup.exe, checks the installer's SHA-256, starts it as
// "/S /UPDATE /PID=<this process> /DIR=<folder>" and quits; the installer waits for the game to end, installs over
// it and starts the new version. If the folder is not writable or the release has no Foundry installer, U opens the
// release page.
//
// Command line: --no-update-check (or FLIGHTDECK_NO_UPDATE_CHECK=1)   --update-url URL (a feed in the GitHub API's
// release format, for tests; also turns the check on in a build tree)   --update-now (install without waiting for U)
// --updates-managed-by-launcher (the banner only says the update installs at the next start)
#include "GameState.hpp"

#include <memory>

namespace fd {

class Updater {
public:
    Updater();
    ~Updater();
    void setup(Game* g, int argc, char** argv, bool installed);
    void poll(float dt);                 // each frame: starts the check, copies the state to the game
    void install();                      // U on the menu
    bool quitRequested() const;          // the installer is running: the game should quit now
    struct Impl;
private:
    std::shared_ptr<Impl> p_;            // shared with the worker thread, which may outlive the game's loop
    Game* g_ = nullptr;
    float startIn_ = -1;
};

}  // namespace fd
