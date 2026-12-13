#pragma once
// Engine-free pieces of the in-game updater: version comparison, the GitHub release feed, SHA256SUMS and SHA-256.
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace fd {

// Compares dotted versions ("1.2.10" > "1.2.9"); a leading 'v' is ignored. <0, 0, >0 like strcmp.
int compareVersions(const std::string& a, const std::string& b);

// The parts of a GitHub API release ("releases/latest") the updater uses.
struct ReleaseInfo {
    struct Asset { std::string name, url; };
    std::string version;                // tag_name without a leading 'v'
    std::string page;                   // html_url
    std::vector<Asset> assets;          // name, browser_download_url
    const Asset* find(const std::string& name) const;
};
// False when the text is not a release object (bad JSON, no tag_name).
bool parseRelease(const std::string& json, ReleaseInfo& out);

// The lowercase hex SHA-256 listed for `file` in a sha256sum listing ("<hex>  <name>" or "<hex> *<name>"), or "".
std::string checksumFor(const std::string& sums, const std::string& file);

// SHA-256, incrementally.
class Sha256 {
public:
    Sha256();
    void add(const void* data, size_t n);
    std::string hex();                  // finishes the hash
    static std::string of(const std::string& s) { Sha256 h; h.add(s.data(), s.size()); return h.hex(); }
private:
    void block(const uint8_t* p);
    uint32_t h_[8];
    uint8_t buf_[64];
    size_t len_ = 0;
    uint64_t total_ = 0;
};

}  // namespace fd
