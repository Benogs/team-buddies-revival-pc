// update_impl.h - the parts of the updater both systems share (update_common.cpp); the downloads, the signature
// check and the install are per system (update.cpp on Windows, linux/update_linux.cpp on Linux).
#pragma once
#include <string>
#include <vector>

namespace upd {
extern const wchar_t* const kRepo; // GitHub: where releases are published

// "v0.12.3" -> {0, 12, 3}; whatever follows the numbers ("-rc1") is ignored
std::vector<int> version_parts(const std::wstring& v);
// a tag we are willing to show and put in a URL: v1.2.3 style, short, plain characters
bool valid_tag(const std::wstring& t);
std::wstring without_v(const std::wstring& t);
std::string ascii(const std::wstring& w); // only for checked names
// the string value of a key of the outermost JSON object ("" if missing)
std::string json_field(const std::string& j, const char* key);
// the SHA-256 (lowercase hex) SHA256SUMS.txt lists for name ("hash  name" lines), "" if none
std::string listed_hash(const std::string& sums, const std::string& name);
std::string hex(const unsigned char* p, size_t n);
// the newest released version in a CHANGELOG.md's text ("## 0.3.0 - 2026-11-30"), "" if none
std::string changelog_version(const std::string& text);
} // namespace upd
