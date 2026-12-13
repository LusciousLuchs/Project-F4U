#include "Updater.hpp"

#include <godot_cpp/classes/dir_access.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/json.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/project_settings.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

namespace fd {
using namespace godot;

namespace {
const char* kFeed = "https://api.github.com/repos/LusciousLuchs/Project-F4U/releases/latest";
const char* kUpdateDir = "user://update";

std::string str(const String& s) { return std::string(s.utf8().get_data()); }
String native(const String& p) { return p.replace("/", "\\"); }   // Windows paths for the installer's command line
}  // namespace

int compareVersions(const String& a, const String& b) {
    const PackedStringArray pa = a.trim_prefix("v").split("."), pb = b.trim_prefix("v").split(".");
    for (int i = 0; i < std::max(pa.size(), pb.size()); ++i) {
        const int64_t x = i < pa.size() ? pa[i].to_int() : 0, y = i < pb.size() ? pb[i].to_int() : 0;
        if (x != y) return x < y ? -1 : 1;
    }
    return 0;
}

void Updater::setup(Game* g, const PackedStringArray& args) {
    g_ = g;
    OS* os = OS::get_singleton();
    current_ = String(ProjectSettings::get_singleton()->get_setting("application/config/version", "0.0.0"));
    g_->upd.current = str(current_);
    bool off = os->has_environment("FLIGHTDECK_NO_UPDATE_CHECK");
    for (int i = 0; i < args.size(); ++i) {
        if (args[i] == "--no-update-check") off = true;
        else if (args[i] == "--update-url" && i + 1 < args.size()) feed_ = args[++i];
        else if (args[i] == "--update-now") autoInstall_ = true;
        else if (args[i] == "--updates-managed-by-launcher") g_->upd.managed = true;
    }
    // Only exported builds update themselves (a run from the editor or "godot --path" is a development copy),
    // unless a test feed is given.
    if (off || (feed_.is_empty() && !os->has_feature("template"))) return;
    if (feed_.is_empty()) feed_ = kFeed;

    // installers left over from an earlier update
    if (DirAccess::dir_exists_absolute(kUpdateDir))
        for (const String& f : DirAccess::get_files_at(kUpdateDir)) DirAccess::remove_absolute(String(kUpdateDir) + "/" + f);

    http_ = memnew(HTTPRequest);
    http_->set_use_threads(true);
    http_->set_max_redirects(8);                     // release assets redirect to GitHub's download host
    add_child(http_);
    http_->connect("request_completed", callable_mp(this, &Updater::onDone));
    set_process(true);
    startIn_ = 1.5f;
}

void Updater::_process(double delta) {
    if (startIn_ > 0) {
        startIn_ -= float(delta);
        if (startIn_ <= 0) { g_->upd.phase = UpdateState::Phase::Checking; request(Step::Feed, feed_); }
    }
    if (step_ == Step::Installer && http_) {
        const int total = http_->get_body_size();
        g_->upd.progress = total > 0 ? float(http_->get_downloaded_bytes()) / float(total) : -1.0f;
    }
}

void Updater::request(Step s, const String& url, const String& toFile) {
    step_ = s;
    http_->set_download_file(toFile);
    http_->set_timeout(s == Step::Installer ? 600.0 : 20.0);
    PackedStringArray headers;
    headers.push_back("User-Agent: FlightDeck/" + current_);
    if (s == Step::Feed) headers.push_back("Accept: application/vnd.github+json");
    if (http_->request(url, headers) != OK) fail("could not start the request");
}

void Updater::onDone(int64_t result, int64_t code, const PackedStringArray&, const PackedByteArray& body) {
    const Step s = step_;
    step_ = Step::None;
    if (result != HTTPRequest::RESULT_SUCCESS) { fail(s == Step::Feed ? "offline" : "download failed"); return; }
    if (code != 200) { fail("server answered " + String::num_int64(code)); return; }
    if (s == Step::Feed) onFeed(body);
    else if (s == Step::Sums) onSums(body);
    else if (s == Step::Installer) onInstaller();
}

void Updater::onFeed(const PackedByteArray& body) {
    const Variant v = JSON::parse_string(body.get_string_from_utf8());
    if (v.get_type() != Variant::DICTIONARY) { fail("unreadable release feed"); return; }
    const Dictionary rel = v;
    latest_ = String(rel.get("tag_name", "")).trim_prefix("v");
    pageUrl_ = rel.get("html_url", "");
    if (latest_.is_empty()) { fail("no release found"); return; }
    if (compareVersions(latest_, current_) <= 0) { g_->upd.phase = UpdateState::Phase::UpToDate; return; }

    const Array assets = rel.get("assets", Array());
    for (int i = 0; i < assets.size(); ++i) {
        const Dictionary as = assets[i];
        const String name = as.get("name", ""), url = as.get("browser_download_url", "");
        // exactly this build's installer: the release also carries the Foundry build's (FlightDeck-Foundry-...)
        if (name == "FlightDeck-" + latest_ + "-Setup.exe") { installerName_ = name; installerUrl_ = url; }
        if (name == "SHA256SUMS") sumsUrl_ = url;
    }
    // Installing in place needs Windows (Proton and Wine count), an exported build and a folder we can write to.
    OS* os = OS::get_singleton();
    const String dir = os->get_executable_path().get_base_dir();
    bool writable = false;
    if (Ref<FileAccess> f = FileAccess::open(dir + String("/.update-check"), FileAccess::WRITE); f.is_valid()) {
        f->close(); DirAccess::remove_absolute(dir + String("/.update-check")); writable = true;
    }
    UpdateState& u = g_->upd;
    u.latest = str(latest_);
    u.phase = UpdateState::Phase::Available;
    u.canInstall = !u.managed && os->get_name() == "Windows" && os->has_feature("template") && writable &&
                   !installerUrl_.is_empty() && !sumsUrl_.is_empty();
    UtilityFunctions::print("Flight Deck: version ", latest_, " is available (this is ", current_, ")");
    if (autoInstall_ && u.canInstall) install();
}

void Updater::install() {
    UpdateState& u = g_->upd;
    if (u.phase != UpdateState::Phase::Available && u.phase != UpdateState::Phase::Failed) return;
    if (latest_.is_empty() || u.managed) return;
    if (!u.canInstall) { if (!pageUrl_.is_empty()) OS::get_singleton()->shell_open(pageUrl_); return; }
    u.phase = UpdateState::Phase::Downloading; u.progress = -1; u.note.clear();
    request(Step::Sums, sumsUrl_);
}

void Updater::onSums(const PackedByteArray& body) {
    // "sha256  name" per line, as sha256sum writes it
    expected_ = "";
    for (const String& line : body.get_string_from_utf8().split("\n", false)) {
        const PackedStringArray p = line.strip_edges().split(" ", false);
        if (p.size() == 2 && p[1].trim_prefix("*") == installerName_) expected_ = p[0].to_lower();
    }
    if (expected_.length() != 64) { fail("no checksum for the installer"); return; }
    DirAccess::make_dir_recursive_absolute(kUpdateDir);
    installerPath_ = ProjectSettings::get_singleton()->globalize_path(String(kUpdateDir) + "/" + installerName_);
    request(Step::Installer, installerUrl_, installerPath_);
}

void Updater::onInstaller() {
    if (FileAccess::get_sha256(installerPath_) != expected_) {
        DirAccess::remove_absolute(installerPath_);
        fail("the download did not match its checksum");
        return;
    }
    g_->upd.phase = UpdateState::Phase::Installing; g_->upd.progress = 1;
    const String dir = OS::get_singleton()->get_executable_path().get_base_dir();
    PackedStringArray a;
    a.push_back("/S");
    a.push_back("/UPDATE");
    a.push_back("/PID=" + String::num_int64(OS::get_singleton()->get_process_id()));   // the installer waits for it
    a.push_back("/DIR=" + native(dir));             // last: the folder may hold spaces (see installer.nsi)
    const int pid = OS::get_singleton()->create_process(native(installerPath_), a);
    if (pid <= 0) { fail("could not start the installer"); return; }
    UtilityFunctions::print("Flight Deck: installing ", latest_, " (installer pid ", pid, ")");
    get_tree()->quit();
}

void Updater::fail(const String& why) {
    UtilityFunctions::print("Flight Deck: update check: ", why);
    UpdateState& u = g_->upd;
    // a failed check stays quiet; a failed install says why on the banner
    u.phase = u.phase == UpdateState::Phase::Checking ? UpdateState::Phase::Off : UpdateState::Phase::Failed;
    u.note = str(why);
}

}  // namespace fd
