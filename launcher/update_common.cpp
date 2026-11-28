// update_common.cpp - the updater's text handling, the same on both systems: versions, tags, GitHub's JSON,
// SHA256SUMS.txt and the CHANGELOG.md version.
#include "update.h"
#include "update_impl.h"
#include <algorithm>
#include <cctype>
#include <cwctype>

namespace upd {
const wchar_t* const kRepo = L"LostTheCodeInside/team-buddies-revival-pc";

std::vector<int> version_parts(const std::wstring& v) {
    std::vector<int> p;
    size_t i = !v.empty() && (v[0] == L'v' || v[0] == L'V') ? 1 : 0;
    while (i < v.size() && iswdigit(v[i]) && p.size() < 8) {
        int n = 0;
        while (i < v.size() && iswdigit(v[i])) n = std::min(n * 10 + (v[i++] - L'0'), 1000000);
        p.push_back(n);
        if (i < v.size() && v[i] == L'.') i++;
        else break;
    }
    return p;
}

bool valid_tag(const std::wstring& t) {
    if (t.empty() || t.size() > 40 || version_parts(t).empty()) return false;
    for (wchar_t c : t)
        if (!((c >= L'0' && c <= L'9') || (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') || c == L'.' || c == L'-' || c == L'+' || c == L'_'))
            return false;
    return true;
}

std::wstring without_v(const std::wstring& t) { return !t.empty() && (t[0] == L'v' || t[0] == L'V') ? t.substr(1) : t; }

std::string ascii(const std::wstring& w) { return std::string(w.begin(), w.end()); }

// \" and \\ are unescaped, nothing else
std::string json_field(const std::string& j, const char* key) {
    int depth = 0;
    bool value = false; // after "key": at depth 1
    std::string s, last_key;
    for (size_t i = 0; i < j.size(); i++) {
        const char c = j[i];
        if (c == '"') {
            s.clear();
            for (i++; i < j.size() && j[i] != '"'; i++) {
                if (j[i] == '\\' && i + 1 < j.size()) i++;
                s += j[i];
            }
            if (depth != 1) continue;
            if (!value) last_key = s;
            else if (last_key == key) return s;
            else value = false;
        } else if (c == ':' && depth == 1) value = true;
        else if (c == ',' && depth == 1) value = false;
        else if (c == '{' || c == '[') depth++;
        else if (c == '}' || c == ']') depth--;
    }
    return "";
}

std::string listed_hash(const std::string& sums, const std::string& name) {
    size_t p = 0;
    while (p < sums.size()) {
        size_t e = sums.find('\n', p);
        std::string ln = sums.substr(p, e == std::string::npos ? std::string::npos : e - p);
        p = e == std::string::npos ? sums.size() : e + 1;
        if (!ln.empty() && ln.back() == '\r') ln.pop_back();
        if (ln.size() != 66 + name.size() || ln.compare(64, 2, "  ") != 0 || ln.compare(66, std::string::npos, name) != 0) continue;
        std::string h = ln.substr(0, 64);
        for (char& c : h) {
            c = (char)tolower((unsigned char)c);
            if (!isxdigit((unsigned char)c)) return "";
        }
        return h;
    }
    return "";
}

std::string hex(const unsigned char* p, size_t n) {
    static const char d[] = "0123456789abcdef";
    std::string s;
    for (size_t i = 0; i < n; i++) { s += d[p[i] >> 4]; s += d[p[i] & 15]; }
    return s;
}

std::string changelog_version(const std::string& text) {
    size_t p = 0;
    while (p < text.size()) {
        size_t e = text.find('\n', p);
        if (e == std::string::npos) e = text.size();
        if (e - p > 3 && text.compare(p, 3, "## ") == 0 && isdigit((unsigned char)text[p + 3])) {
            size_t n = p + 3;
            while (n < e && !isspace((unsigned char)text[n])) n++;
            return text.substr(p + 3, n - p - 3);
        }
        p = e + 1;
    }
    return "";
}
} // namespace upd

bool update_newer(const std::wstring& a, const std::wstring& b) {
    std::vector<int> x = upd::version_parts(a), y = upd::version_parts(b);
    size_t n = std::max(x.size(), y.size());
    x.resize(n);
    y.resize(n);
    return x > y;
}

std::wstring update_release_page() { return std::wstring(L"https://github.com/") + upd::kRepo + L"/releases/latest"; }
