#include "UpdateKit.hpp"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>

namespace fd {

int compareVersions(const std::string& a, const std::string& b) {
    auto parts = [](std::string s) {
        if (!s.empty() && (s[0] == 'v' || s[0] == 'V')) s.erase(0, 1);
        std::vector<long> v;
        size_t i = 0;
        while (i <= s.size()) {
            const size_t j = s.find('.', i);
            v.push_back(std::strtol(s.substr(i, j == std::string::npos ? std::string::npos : j - i).c_str(), nullptr, 10));
            if (j == std::string::npos) break;
            i = j + 1;
        }
        return v;
    };
    const std::vector<long> pa = parts(a), pb = parts(b);
    for (size_t i = 0; i < std::max(pa.size(), pb.size()); ++i) {
        const long x = i < pa.size() ? pa[i] : 0, y = i < pb.size() ? pb[i] : 0;
        if (x != y) return x < y ? -1 : 1;
    }
    return 0;
}

// ---- a small JSON reader: enough for the release feed (objects, arrays, strings, the rest skipped) ----
namespace {

struct JVal {
    enum class T { Null, Str, Num, Bool, Obj, Arr } t = T::Null;
    std::string s;
    std::map<std::string, std::unique_ptr<JVal>> obj;
    std::vector<std::unique_ptr<JVal>> arr;
    const JVal* get(const char* k) const { auto it = obj.find(k); return it == obj.end() ? nullptr : it->second.get(); }
    std::string str(const char* k) const { const JVal* v = get(k); return v && v->t == T::Str ? v->s : std::string(); }
};

struct JParser {
    const char* p; const char* e; int depth = 0;
    void ws() { while (p < e && std::isspace((unsigned char)*p)) ++p; }
    bool lit(const char* w) { const size_t n = std::strlen(w); if (size_t(e - p) < n || std::strncmp(p, w, n)) return false; p += n; return true; }
    static void utf8(std::string& o, uint32_t c) {
        if (c < 0x80) o += char(c);
        else if (c < 0x800) { o += char(0xc0 | c >> 6); o += char(0x80 | (c & 0x3f)); }
        else if (c < 0x10000) { o += char(0xe0 | c >> 12); o += char(0x80 | (c >> 6 & 0x3f)); o += char(0x80 | (c & 0x3f)); }
        else { o += char(0xf0 | c >> 18); o += char(0x80 | (c >> 12 & 0x3f)); o += char(0x80 | (c >> 6 & 0x3f)); o += char(0x80 | (c & 0x3f)); }
    }
    bool hex4(uint32_t& c) {
        if (e - p < 4) return false;
        c = 0;
        for (int i = 0; i < 4; ++i) {
            const char h = *p++;
            c = c * 16 + uint32_t(std::isdigit((unsigned char)h) ? h - '0' : (std::tolower((unsigned char)h) - 'a' + 10));
            if (!std::isxdigit((unsigned char)h)) return false;
        }
        return true;
    }
    bool string(std::string& o) {
        if (p >= e || *p != '"') return false;
        ++p;
        while (p < e && *p != '"') {
            if (*p != '\\') { o += *p++; continue; }
            if (++p >= e) return false;
            const char c = *p++;
            switch (c) {
            case 'n': o += '\n'; break; case 't': o += '\t'; break; case 'r': o += '\r'; break;
            case 'b': o += '\b'; break; case 'f': o += '\f'; break;
            case 'u': {
                uint32_t u;
                if (!hex4(u)) return false;
                if (u >= 0xd800 && u < 0xdc00 && e - p >= 6 && p[0] == '\\' && p[1] == 'u') {
                    p += 2; uint32_t lo;
                    if (!hex4(lo)) return false;
                    u = 0x10000 + ((u - 0xd800) << 10) + (lo - 0xdc00);
                }
                utf8(o, u);
                break;
            }
            default: o += c;   // \" \\ \/
            }
        }
        if (p >= e) return false;
        ++p;
        return true;
    }
    bool value(JVal& v) {
        ws();
        if (p >= e || ++depth > 64) return false;
        bool ok = true;
        if (*p == '{') {
            v.t = JVal::T::Obj; ++p; ws();
            if (p < e && *p == '}') ++p;
            else for (;;) {
                std::string k;
                ws();
                if (!string(k)) { ok = false; break; }
                ws();
                if (p >= e || *p != ':') { ok = false; break; }
                ++p;
                auto c = std::make_unique<JVal>();
                if (!value(*c)) { ok = false; break; }
                v.obj[k] = std::move(c);
                ws();
                if (p < e && *p == ',') { ++p; continue; }
                if (p < e && *p == '}') { ++p; break; }
                ok = false; break;
            }
        } else if (*p == '[') {
            v.t = JVal::T::Arr; ++p; ws();
            if (p < e && *p == ']') ++p;
            else for (;;) {
                auto c = std::make_unique<JVal>();
                if (!value(*c)) { ok = false; break; }
                v.arr.push_back(std::move(c));
                ws();
                if (p < e && *p == ',') { ++p; continue; }
                if (p < e && *p == ']') { ++p; break; }
                ok = false; break;
            }
        } else if (*p == '"') {
            v.t = JVal::T::Str; ok = string(v.s);
        } else if (lit("true") || lit("false")) {
            v.t = JVal::T::Bool;
        } else if (lit("null")) {
            v.t = JVal::T::Null;
        } else {
            const char* s = p;
            while (p < e && (std::isdigit((unsigned char)*p) || std::strchr("+-.eE", *p))) ++p;
            v.t = JVal::T::Num; v.s.assign(s, p);
            ok = p > s;
        }
        --depth;
        return ok;
    }
};

}  // namespace

const ReleaseInfo::Asset* ReleaseInfo::find(const std::string& name) const {
    for (const Asset& a : assets) if (a.name == name) return &a;
    return nullptr;
}

bool parseRelease(const std::string& json, ReleaseInfo& out) {
    JVal root;
    JParser jp{json.data(), json.data() + json.size()};
    if (!jp.value(root) || root.t != JVal::T::Obj) return false;
    out = ReleaseInfo();
    out.version = root.str("tag_name");
    if (!out.version.empty() && (out.version[0] == 'v' || out.version[0] == 'V')) out.version.erase(0, 1);
    out.page = root.str("html_url");
    if (const JVal* as = root.get("assets"); as && as->t == JVal::T::Arr)
        for (const auto& a : as->arr)
            if (a->t == JVal::T::Obj) out.assets.push_back({a->str("name"), a->str("browser_download_url")});
    return !out.version.empty();
}

std::string checksumFor(const std::string& sums, const std::string& file) {
    size_t i = 0;
    while (i < sums.size()) {
        size_t j = sums.find('\n', i);
        if (j == std::string::npos) j = sums.size();
        std::string line = sums.substr(i, j - i);
        while (!line.empty() && std::isspace((unsigned char)line.back())) line.pop_back();
        const size_t sp = line.find(' ');
        if (sp == 64) {
            size_t n = sp;
            while (n < line.size() && line[n] == ' ') ++n;
            if (n < line.size() && line[n] == '*') ++n;
            if (line.compare(n, std::string::npos, file) == 0) {
                std::string h = line.substr(0, 64);
                bool hex = true;
                for (char& c : h) { c = char(std::tolower((unsigned char)c)); hex = hex && std::isxdigit((unsigned char)c); }
                if (hex) return h;
            }
        }
        i = j + 1;
    }
    return {};
}

// ---- SHA-256 (FIPS 180-4) ----
namespace {
constexpr uint32_t K[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01,
    0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc,
    0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147,
    0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116, 0x1e376c08,
    0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208,
    0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
inline uint32_t rotr(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }
}  // namespace

Sha256::Sha256() : h_{0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19}, buf_{} {}

void Sha256::block(const uint8_t* p) {
    uint32_t w[64];
    for (int i = 0; i < 16; ++i) w[i] = uint32_t(p[4 * i]) << 24 | uint32_t(p[4 * i + 1]) << 16 | uint32_t(p[4 * i + 2]) << 8 | p[4 * i + 3];
    for (int i = 16; i < 64; ++i) {
        const uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
        const uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    uint32_t a = h_[0], b = h_[1], c = h_[2], d = h_[3], e = h_[4], f = h_[5], g = h_[6], h = h_[7];
    for (int i = 0; i < 64; ++i) {
        const uint32_t t1 = h + (rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25)) + ((e & f) ^ (~e & g)) + K[i] + w[i];
        const uint32_t t2 = (rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
        h = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
    }
    h_[0] += a; h_[1] += b; h_[2] += c; h_[3] += d; h_[4] += e; h_[5] += f; h_[6] += g; h_[7] += h;
}

void Sha256::add(const void* data, size_t n) {
    const uint8_t* p = static_cast<const uint8_t*>(data);
    total_ += n;
    while (n > 0) {
        const size_t k = std::min(n, size_t(64) - len_);
        std::memcpy(buf_ + len_, p, k);
        len_ += k; p += k; n -= k;
        if (len_ == 64) { block(buf_); len_ = 0; }
    }
}

std::string Sha256::hex() {
    const uint64_t bits = total_ * 8;
    const uint8_t one = 0x80, zero = 0;
    add(&one, 1);
    while (len_ != 56) add(&zero, 1);
    uint8_t L[8];
    for (int i = 0; i < 8; ++i) L[i] = uint8_t(bits >> (56 - 8 * i));
    add(L, 8);
    char out[65];
    for (int i = 0; i < 8; ++i) std::snprintf(out + 8 * i, 9, "%08x", h_[i]);
    return std::string(out, 64);
}

}  // namespace fd
