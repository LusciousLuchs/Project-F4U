// Native tests of the engine-free front-end code: the updater's helpers, the sound synth, the scenario editor.
#include "Editor.hpp"
#include "ReefSheet.hpp"
#include "Maps.hpp"
#include "GameState.hpp"
#include "Synth.hpp"
#include "UpdateKit.hpp"

#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <cstdio>
#include <string>
#include <vector>

using namespace fd;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

// The editor, driven as a person would: place one of everything, work every panel row, drag, undo, save, list, fly.
static void editorTests() {
    using namespace pac;
    const std::string dir = (std::filesystem::temp_directory_path() / "fd_editor_test").string();
    std::filesystem::remove_all(dir);
#ifdef _WIN32
    _putenv_s("APPDATA", dir.c_str());
#else
    setenv("XDG_DATA_HOME", dir.c_str(), 1);
#endif
    for (int mapI = 0; mapI < int(MapId::COUNT); ++mapI) {
        Editor ed;
        ed.open(newScenario(MapId(mapI), mapI % 2 ? Type::A6M : Type::SBD), "");
        EditorInput idle;
        ed.update(idle, 0.016f, 1280, 720);
        CHECK(!ed.draw().empty());
        CHECK(ed.image(0).w == 1024 && ed.image(0).rgba.size() == size_t(1024 * 1024 * 4));
        const MapDef& md = mapDef(MapId(mapI));
        // one of each, near the map's own stations, and every row of each stepped both ways
        for (int tool = 1; tool <= 7; ++tool) {
            const V3 at = md.station[tool % 2] + V3{float(tool) * 3000.0f, 0, 2000.0f};
            const int idx = ed.place(tool, at.x, at.z);
            CHECK(idx == int(ed.scenario().items.size()) - 1);
            std::vector<Editor::Row> rows = ed.rows();
            CHECK(rows.size() >= 3);
            for (size_t r = 0; r < ed.rows().size(); ++r) {
                rows = ed.rows();
                if (r >= rows.size() || rows[r].kind != Editor::Row::Value) continue;
                if (rows[r].label == "Side") continue;   // tried below
                rows[r].step(1);
                rows = ed.rows();
                if (r < rows.size() && rows[r].kind == Editor::Row::Value) rows[r].step(-1);
            }
            ed.update(idle, 0.016f, 1280, 720);
        }
        // the scenario's own rows
        ed.select(-1);
        for (size_t r = 0; r < ed.rows().size(); ++r) {
            std::vector<Editor::Row> rows = ed.rows();
            if (rows[r].kind == Editor::Row::Value && rows[r].label != "Map") { rows[r].step(1); rows = ed.rows(); if (r < rows.size() && rows[r].kind == Editor::Row::Value) rows[r].step(-1); }
        }
        CHECK(ed.dirty());
        // a click on the chart with the carrier tool places one; Ctrl+Z takes it away again
        const size_t before = ed.scenario().items.size();
        EditorInput in;
        in.text = U"1";
        ed.update(in, 0.016f, 1280, 720);
        in = EditorInput{}; in.mx = 600; in.my = 400; in.left = true;
        ed.update(in, 0.016f, 1280, 720);
        in.left = false;
        ed.update(in, 0.016f, 1280, 720);
        CHECK(ed.scenario().items.size() == before + 1);
        in = EditorInput{}; in.ctrl = true; in.keys = {EdKey::Z};
        ed.update(in, 0.016f, 1280, 720);
        CHECK(ed.scenario().items.size() == before);
        // the text survives the trip through a file
        const std::string text = scenarioToText(ed.scenario());
        Scenario back; std::string err;
        CHECK(scenarioFromText(back, text, &err));
        CHECK(scenarioToText(back) == text);
        CHECK(back.items.size() == ed.scenario().items.size());
        CHECK(ed.save());
        CHECK(!ed.dirty());
        // it flies: a minute of the battle as set up
        World w; Mission m;
        setupScenario(w, m, ed.scenario(), 5);
        w.playerAutopilot = true;
        bool finite = true;
        for (int i = 0; i < 60 * 240; ++i) {
            w.step(1.0f / 240); updateMission(w, m, 1.0f / 240);
            if (i % 240 == 0) for (auto& a : w.aircraft) if (!std::isfinite(a->pos.x + a->pos.y + a->pos.z)) finite = false;
        }
        CHECK(finite);
        CHECK(m.custom);
        CHECK(!debrief(w, m).empty());
        std::printf("  editor on %-14s %zu things, %zu aircraft, %zu ships, %zu units, %zu grids\n", md.name, ed.scenario().items.size(),
                    w.aircraft.size(), w.ships.size(), w.units.size(), w.islands.size());
    }
    // the menu's list: the examples, then the eight saved above
    const std::vector<ScenarioEntry> list = listScenarios();
    int saved = 0;
    for (const ScenarioEntry& e : list) { if (!e.example) { ++saved; CHECK(e.ok); } }
    CHECK(saved == int(MapId::COUNT));
    CHECK(list.size() == exampleScenarios().size() + size_t(saved));
    // the examples fly
    for (const Scenario& sc : exampleScenarios()) {
        World w; Mission m;
        setupScenario(w, m, sc, 3);
        w.playerAutopilot = true;
        for (int i = 0; i < 30 * 240; ++i) { w.step(1.0f / 240); updateMission(w, m, 1.0f / 240); }
        CHECK(w.player >= 0 && !m.goals.empty());
    }
    // the menu: down to the editor and in
    Game g;
    MenuKeys k;
    k.down = true;
    fd::menuInput(g, k); fd::menuInput(g, k); fd::menuInput(g, k);
    CHECK(g.topSel == 3);
    k = MenuKeys{}; k.next = true;
    CHECK(fd::menuInput(g, k) == MenuAct::NewScenario);
    // a side, an aircraft, a map with no invasion: close support is not offered there
    g = Game{}; g.topSel = 0;
    k = MenuKeys{}; k.next = true;
    fd::menuInput(g, k); fd::menuInput(g, k);
    CHECK(g.menuStep == 2);
    g.mapSel = int(MapId::PacificOcean);
    fd::menuInput(g, k);
    CHECK(g.menuStep == 3);
    CHECK(!missionOffered(g, int(MissionType::CloseSupport)));
    for (int i = 0; i < 20; ++i) { k = MenuKeys{}; k.down = true; fd::menuInput(g, k); CHECK(missionOffered(g, g.sel)); }
    std::filesystem::remove_all(dir);
}

// the reef sheet: finite, within the island, opacity in range, and not too heavy to draw
static void reefTests() {
    using namespace pac;
    for (int mi = 0; mi < int(MapId::COUNT); ++mi) {
        World w; std::vector<int> home;
        buildMap(w, MapId(mi), home, false, 1);
        size_t total = 0;
        for (const Island& isl : w.islands) {
            const std::vector<fd::ReefVert> v = fd::reefSheet(isl);
            CHECK(v.size() % 3 == 0);
            bool ok = true;
            for (const fd::ReefVert& p : v)
                ok = ok && std::isfinite(p.a) && p.a >= 0 && p.a <= 0.75f && std::fabs(p.x) <= isl.half + 1 && std::fabs(p.z) <= isl.half + 1;
            CHECK(ok);
            total += v.size();
        }
        std::printf("  reef sheet %d: %zu vertices\n", mi, total);
        CHECK(total < 1500000);
    }
}

int main() {
    // versions
    CHECK(compareVersions("1.2.10", "1.2.9") > 0);
    CHECK(compareVersions("v1.0.0", "1.0") == 0);
    CHECK(compareVersions("1.0.0", "1.0.1") < 0);
    CHECK(compareVersions("2", "1.99.99") > 0);

    // SHA-256 test vectors (FIPS 180-4 examples)
    CHECK(Sha256::of("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    CHECK(Sha256::of("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK(Sha256::of("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq") ==
          "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    {
        Sha256 h;
        const std::string chunk(1000, 'a');
        for (int i = 0; i < 1000; ++i) h.add(chunk.data(), chunk.size());   // a million 'a's, in pieces
        CHECK(h.hex() == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
    }

    // the release feed: the top level's html_url, not the author's; assets; escapes
    const std::string feed = R"({"url":"https://api.github.com/x","author":{"login":"a","html_url":"https://github.com/a"},
        "html_url":"https://github.com/o/r/releases/tag/v1.0.1","tag_name":"v1.0.1","name":"Flight Deck 1.0.1",
        "draft":false,"prerelease":false,"id":12,"body":"line\n\"quoted\" é 🚀",
        "assets":[{"name":"FlightDeck-1.0.1-Setup.exe","browser_download_url":"https://h/FlightDeck-1.0.1-Setup.exe","size":5},
                  {"name":"FlightDeck-Foundry-1.0.1-Setup.exe","browser_download_url":"https://h/FlightDeck-Foundry-1.0.1-Setup.exe"},
                  {"name":"SHA256SUMS","browser_download_url":"https://h/SHA256SUMS","uploader":{"html_url":"x"}}]})";
    ReleaseInfo r;
    CHECK(parseRelease(feed, r));
    CHECK(r.version == "1.0.1");
    CHECK(r.page == "https://github.com/o/r/releases/tag/v1.0.1");
    CHECK(r.assets.size() == 3);
    CHECK(r.find("SHA256SUMS") && r.find("SHA256SUMS")->url == "https://h/SHA256SUMS");
    CHECK(r.find("FlightDeck-Foundry-1.0.1-Setup.exe") != nullptr);
    CHECK(!parseRelease("{\"message\":\"Not Found\"}", r));
    CHECK(!parseRelease("<html>rate limited</html>", r));
    CHECK(!parseRelease("{\"tag_name\":\"v1\"", r));   // truncated

    // SHA256SUMS
    const std::string a(64, 'a'), B(64, 'B');
    const std::string sums = a + "  FlightDeck-1.0.1-Setup.exe\n" + B + " *FlightDeck-Foundry-1.0.1-Setup.exe\r\nshort  x\n";
    CHECK(checksumFor(sums, "FlightDeck-1.0.1-Setup.exe") == a);
    CHECK(checksumFor(sums, "FlightDeck-Foundry-1.0.1-Setup.exe") == std::string(64, 'b'));
    CHECK(checksumFor(sums, "FlightDeck-1.0.1-win64.zip").empty());
    CHECK(checksumFor(sums, "x").empty());

    // the synth: with no aircraft and the camera high above the sea it is silent; at sea level only the
    // sea washes, quietly; output always stays within [-1, 1]
    {
        auto run = [](float height, double& rms, double& peak) {
            pac::World w;
            CameraState cam;
            cam.eye = {0, height, 0};
            SoundSynth s(44100);
            std::vector<float> buf(4410 * 2);
            rms = 0; peak = 0;
            double sum = 0; size_t count = 0;
            for (int f = 0; f < 10; ++f) {
                w.time += 0.1f;
                s.update(w, cam, 0.1f, false);
                s.render(buf.data(), 4410);
                for (float v : buf) { sum += double(v) * v; peak = std::max(peak, double(std::fabs(v))); }
                count += buf.size();
            }
            rms = std::sqrt(sum / double(count));
        };
        double rms, peak;
        run(3000, rms, peak);
        CHECK(peak < 1e-4);
        run(5, rms, peak);
        CHECK(peak <= 0.92 + 1e-6);
        CHECK(rms > 1e-4 && rms < 0.05);
    }

    editorTests();
    reefTests();
    std::printf(failures ? "%d failure(s)\n" : "all shared tests passed\n", failures);
    return failures ? 1 : 0;
}
