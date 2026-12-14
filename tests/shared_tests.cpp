// Native tests of the engine-free front-end code: the updater's helpers and the sound synth.
#include "Synth.hpp"
#include "UpdateKit.hpp"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

using namespace fd;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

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

    std::printf(failures ? "%d failure(s)\n" : "all shared tests passed\n", failures);
    return failures ? 1 : 0;
}
