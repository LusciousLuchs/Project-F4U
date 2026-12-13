#include "Updater.hpp"
#include "UpdateKit.hpp"

#include <cstdio>
#include <cstdlib>
#include <functional>
#include <mutex>
#include <string>
#include <thread>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <winhttp.h>

#ifndef FD_VERSION
#define FD_VERSION "0.0.0"
#endif

namespace fd {

namespace {

const char* kFeed = "https://api.github.com/repos/LusciousLuchs/Project-F4U/releases/latest";

std::wstring wide(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    std::wstring w(size_t(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), n);
    return w;
}

std::wstring exeDir() {
    wchar_t buf[MAX_PATH * 4];
    const DWORD n = GetModuleFileNameW(nullptr, buf, DWORD(sizeof buf / sizeof buf[0]));
    std::wstring p(buf, n);
    const size_t s = p.find_last_of(L"\\/");
    return s == std::wstring::npos ? L"." : p.substr(0, s);
}

// GET over HTTP(S), following redirects (release assets redirect to GitHub's download host). The body goes to
// `body` or, with `file`, to that file; `progress` sees (bytes so far, total or 0).
bool httpGet(const std::string& url, const std::string& accept, std::string* body, FILE* file,
             const std::function<void(uint64_t, uint64_t)>& progress, int timeoutMs, std::string& err) {
    const std::wstring wurl = wide(url);
    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof uc;
    wchar_t host[256], path[2048];
    uc.lpszHostName = host; uc.dwHostNameLength = 256;
    uc.lpszUrlPath = path; uc.dwUrlPathLength = 2048;
    wchar_t extra[2048]; uc.lpszExtraInfo = extra; uc.dwExtraInfoLength = 2048;
    if (!WinHttpCrackUrl(wurl.c_str(), 0, 0, &uc)) { err = "bad address"; return false; }
    const std::wstring target = std::wstring(path, uc.dwUrlPathLength) + std::wstring(extra, uc.dwExtraInfoLength);
    const std::wstring agent = wide(std::string("FlightDeck/") + FD_VERSION);

    HINTERNET ses = WinHttpOpen(agent.c_str(), 4 /* WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY */, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!ses) ses = WinHttpOpen(agent.c_str(), WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!ses) { err = "no network"; return false; }
    WinHttpSetTimeouts(ses, timeoutMs, timeoutMs, timeoutMs, timeoutMs);
    HINTERNET con = WinHttpConnect(ses, std::wstring(host, uc.dwHostNameLength).c_str(), uc.nPort, 0);
    HINTERNET req = con ? WinHttpOpenRequest(con, L"GET", target.c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                             uc.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0)
                        : nullptr;
    bool ok = false;
    auto done = [&] {
        if (req) WinHttpCloseHandle(req);
        if (con) WinHttpCloseHandle(con);
        WinHttpCloseHandle(ses);
        return ok;
    };
    if (!req) { err = "offline"; return done(); }
    const std::wstring hdr = accept.empty() ? std::wstring() : L"Accept: " + wide(accept) + L"\r\n";
    if (!WinHttpSendRequest(req, hdr.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : hdr.c_str(), hdr.empty() ? 0 : DWORD(-1L),
                            WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !WinHttpReceiveResponse(req, nullptr)) { err = "offline"; return done(); }
    DWORD code = 0, sz = sizeof code;
    WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &code, &sz, WINHTTP_NO_HEADER_INDEX);
    if (code != 200) { err = "server answered " + std::to_string(code); return done(); }
    wchar_t lenBuf[32]; DWORD lenSz = sizeof lenBuf;
    uint64_t total = 0, got = 0;
    if (WinHttpQueryHeaders(req, WINHTTP_QUERY_CONTENT_LENGTH, WINHTTP_HEADER_NAME_BY_INDEX, lenBuf, &lenSz, WINHTTP_NO_HEADER_INDEX))
        total = std::wcstoull(lenBuf, nullptr, 10);
    std::string chunk;
    for (;;) {
        DWORD avail = 0;
        if (!WinHttpQueryDataAvailable(req, &avail)) { err = "download failed"; return done(); }
        if (avail == 0) break;
        chunk.resize(avail);
        DWORD read = 0;
        if (!WinHttpReadData(req, chunk.data(), avail, &read)) { err = "download failed"; return done(); }
        if (file) { if (std::fwrite(chunk.data(), 1, read, file) != read) { err = "cannot write the download"; return done(); } }
        else body->append(chunk.data(), read);
        got += read;
        if (body && body->size() > (8u << 20)) { err = "reply too large"; return done(); }
        if (progress) progress(got, total);
    }
    if (total && got != total) { err = "download cut short"; return done(); }
    ok = true;
    return done();
}

}  // namespace

struct Updater::Impl {
    std::mutex m;
    UpdateState st;                      // copied to the game each frame
    bool quit = false, busy = false, autoInstall = false;
    std::string feed;
    ReleaseInfo rel;
    std::wstring dir;

    void set(std::function<void(UpdateState&)> f) { std::lock_guard<std::mutex> lk(m); f(st); }
    void fail(const std::string& why) {
        std::printf("Flight Deck: update check: %s\n", why.c_str());
        set([&](UpdateState& u) {
            // a failed check stays quiet; a failed install says why on the banner
            u.phase = u.phase == UpdateState::Phase::Checking ? UpdateState::Phase::Off : UpdateState::Phase::Failed;
            u.note = why;
        });
    }
    std::string installerName() const { return "FlightDeck-Foundry-" + rel.version + "-Setup.exe"; }

    void check() {
        std::string body, err;
        if (!httpGet(feed, "application/vnd.github+json", &body, nullptr, nullptr, 20000, err)) { fail(err); return; }
        ReleaseInfo r;
        if (!parseRelease(body, r)) { fail("unreadable release feed"); return; }
        std::string current;
        { std::lock_guard<std::mutex> lk(m); current = st.current; }
        if (compareVersions(r.version, current) <= 0) { set([](UpdateState& u) { u.phase = UpdateState::Phase::UpToDate; }); return; }
        rel = r;
        const std::wstring probe = dir + L"\\.update-check";
        const HANDLE h = CreateFileW(probe.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_FLAG_DELETE_ON_CLOSE, nullptr);
        const bool writable = h != INVALID_HANDLE_VALUE;
        if (writable) CloseHandle(h);
        bool doInstall = false;
        set([&](UpdateState& u) {
            u.latest = rel.version;
            u.phase = UpdateState::Phase::Available;
            u.canInstall = !u.managed && writable && rel.find(installerName()) && rel.find("SHA256SUMS");
            doInstall = autoInstall && u.canInstall;
        });
        std::printf("Flight Deck: version %s is available (this is %s)\n", rel.version.c_str(), current.c_str());
        if (doInstall) download();
    }

    void download() {
        const ReleaseInfo::Asset* inst = rel.find(installerName());
        const ReleaseInfo::Asset* sumsAsset = rel.find("SHA256SUMS");
        if (!inst || !sumsAsset) { fail("the release has no installer for this build"); return; }
        set([](UpdateState& u) { u.phase = UpdateState::Phase::Downloading; u.progress = -1; u.note.clear(); });
        std::string sums, err;
        if (!httpGet(sumsAsset->url, "", &sums, nullptr, nullptr, 20000, err)) { fail(err); return; }
        const std::string expected = checksumFor(sums, inst->name);
        if (expected.empty()) { fail("no checksum for the installer"); return; }

        wchar_t tmp[MAX_PATH];
        GetTempPathW(MAX_PATH, tmp);
        const std::wstring folder = std::wstring(tmp) + L"FlightDeck-update";
        CreateDirectoryW(folder.c_str(), nullptr);
        const std::wstring path = folder + L"\\" + wide(inst->name);
        FILE* f = _wfopen(path.c_str(), L"wb");
        if (!f) { fail("cannot write the download"); return; }
        const bool ok = httpGet(inst->url, "", nullptr, f, [this](uint64_t got, uint64_t total) {
            set([&](UpdateState& u) { u.progress = total ? float(double(got) / double(total)) : -1.0f; });
        }, 60000, err);
        std::fclose(f);
        if (!ok) { DeleteFileW(path.c_str()); fail(err); return; }

        Sha256 h;
        f = _wfopen(path.c_str(), L"rb");
        if (!f) { fail("cannot read the download"); return; }
        char buf[1 << 16];
        size_t n;
        while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) h.add(buf, n);
        std::fclose(f);
        if (h.hex() != expected) { DeleteFileW(path.c_str()); fail("the download did not match its checksum"); return; }

        set([](UpdateState& u) { u.phase = UpdateState::Phase::Installing; u.progress = 1; });
        // /DIR last: the folder may hold spaces (see packaging/installer.nsi)
        std::wstring cmd = L"\"" + path + L"\" /S /UPDATE /PID=" + std::to_wstring(GetCurrentProcessId()) + L" /DIR=" + dir;
        STARTUPINFOW si{}; si.cb = sizeof si;
        PROCESS_INFORMATION pi{};
        if (!CreateProcessW(path.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
            fail("could not start the installer");
            return;
        }
        CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
        std::printf("Flight Deck: installing %s\n", rel.version.c_str());
        std::lock_guard<std::mutex> lk(m);
        quit = true;
    }
};

Updater::Updater() : p_(std::make_shared<Impl>()) {}
Updater::~Updater() = default;

void Updater::setup(Game* g, int argc, char** argv, bool installed) {
    g_ = g;
    Impl& p = *p_;
    p.st.current = FD_VERSION;
    bool off = std::getenv("FLIGHTDECK_NO_UPDATE_CHECK") != nullptr;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--no-update-check") off = true;
        else if (a == "--update-url" && i + 1 < argc) p.feed = argv[++i];
        else if (a == "--update-now") p.autoInstall = true;
        else if (a == "--updates-managed-by-launcher") p.st.managed = true;
    }
    g_->upd = p.st;
    // only installed copies update themselves (a build tree is a development copy), unless a test feed is given
    if (off || (p.feed.empty() && !installed)) return;
    if (p.feed.empty()) p.feed = kFeed;
    p.dir = exeDir();
    // installers left over from an earlier update
    wchar_t tmp[MAX_PATH];
    GetTempPathW(MAX_PATH, tmp);
    const std::wstring folder = std::wstring(tmp) + L"FlightDeck-update";
    WIN32_FIND_DATAW fd;
    const HANDLE h = FindFirstFileW((folder + L"\\*.exe").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do DeleteFileW((folder + L"\\" + fd.cFileName).c_str()); while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    startIn_ = 1.5f;
}

void Updater::poll(float dt) {
    if (!g_) return;
    if (startIn_ > 0 && (startIn_ -= dt) <= 0) {
        p_->set([](UpdateState& u) { u.phase = UpdateState::Phase::Checking; });
        p_->busy = true;
        std::thread([p = p_] { p->check(); std::lock_guard<std::mutex> lk(p->m); p->busy = false; }).detach();
    }
    std::lock_guard<std::mutex> lk(p_->m);
    g_->upd = p_->st;
}

void Updater::install() {
    std::lock_guard<std::mutex> lk(p_->m);
    UpdateState& u = p_->st;
    if (p_->busy || (u.phase != UpdateState::Phase::Available && u.phase != UpdateState::Phase::Failed)) return;
    if (p_->rel.version.empty() || u.managed) return;
    if (!u.canInstall) {
        if (!p_->rel.page.empty()) ShellExecuteW(nullptr, L"open", wide(p_->rel.page).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        return;
    }
    p_->busy = true;
    std::thread([p = p_] { p->download(); std::lock_guard<std::mutex> lk(p->m); p->busy = false; }).detach();
}

bool Updater::quitRequested() const {
    std::lock_guard<std::mutex> lk(p_->m);
    return p_->quit;
}

}  // namespace fd
