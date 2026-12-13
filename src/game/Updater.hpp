#pragma once
// Updater: checks GitHub for a newer release of Flight Deck and installs it.
//
// At start (exported builds only) it asks the GitHub API for the latest release of the game's repository. If its
// tag is newer than config/version, the menu shows a banner. Pressing U downloads SHA256SUMS and the release's
// installer (FlightDeck-<version>-Setup.exe), checks the installer's SHA-256 against the list, runs it silently over
// the current install (/S /UPDATE /PID=<this process> /DIR=<folder>) and quits; the installer waits for the game's
// process to end, installs, and starts the new version.
//
// Where the update cannot be installed from inside the game (the folder is not writable), U opens the release page.
// The Linux launcher updates the game itself before starting it and passes --updates-managed-by-launcher; then the
// banner only says that the update installs at the next start.
//
// Command line: --no-update-check   --update-url URL (a feed in the GitHub API's release format, for tests)
//               --update-now (install an available update without waiting for U, for tests)
#include "Game.hpp"

#include <godot_cpp/classes/http_request.hpp>
#include <godot_cpp/classes/node.hpp>

namespace fd {

class Updater : public godot::Node {
    GDCLASS(Updater, godot::Node)
protected:
    static void _bind_methods() {}
public:
    void setup(Game* g, const godot::PackedStringArray& userArgs);
    void install();                                     // U on the menu
    void _process(double delta) override;

private:
    enum class Step : uint8_t { None, Feed, Sums, Installer };
    void request(Step s, const godot::String& url, const godot::String& toFile = godot::String());
    void onDone(int64_t result, int64_t code, const godot::PackedStringArray& headers, const godot::PackedByteArray& body);
    void onFeed(const godot::PackedByteArray& body);
    void onSums(const godot::PackedByteArray& body);
    void onInstaller();
    void fail(const godot::String& why);

    Game* g_ = nullptr;
    godot::HTTPRequest* http_ = nullptr;
    Step step_ = Step::None;
    float startIn_ = -1;                                // seconds until the check (lets the first frames settle)
    bool autoInstall_ = false;
    godot::String feed_, current_, latest_, pageUrl_, installerUrl_, installerName_, sumsUrl_, installerPath_, expected_;
};

// Compares dotted versions ("1.2.10" > "1.2.9"); a leading 'v' is ignored. <0, 0, >0 like strcmp.
int compareVersions(const godot::String& a, const godot::String& b);

}  // namespace fd
