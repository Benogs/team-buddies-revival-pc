// bundle.h - a private one-file build: the launcher with the game, SDL3.dll and the player's own disc image appended
// (tools/make_bundle.py; never published, the disc is the player's). The launcher unpacks the game and SDL3.dll into
// a data folder and points the game at the disc inside the file; the game reads it from there (cdrom.cpp).
// The file's last 16 bytes: u64 the table's offset, "TBBUNDL1". The table: u32 count, then for each entry u32 name
// length, the name, u64 offset, u64 size (offsets from the start of the file).
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

struct BundleEntry {
    std::string name;
    uint64_t offset = 0, size = 0;
};

inline bool bundle_seek(FILE* f, uint64_t at, int whence = SEEK_SET) {
#ifdef _WIN32
    return _fseeki64(f, (long long)at, whence) == 0;
#else
    return fseeko(f, (off_t)at, whence) == 0;
#endif
}
inline uint64_t bundle_tell(FILE* f) {
#ifdef _WIN32
    return (uint64_t)_ftelli64(f);
#else
    return (uint64_t)ftello(f);
#endif
}

// the entries of the bundle f is (false: no bundle)
inline bool bundle_entries(FILE* f, std::vector<BundleEntry>& out) {
    out.clear();
    if (!bundle_seek(f, 0, SEEK_END)) return false;
    const uint64_t end = bundle_tell(f);
    if (end < 16) return false;
    uint8_t tail[16];
    if (!bundle_seek(f, end - 16) || fread(tail, 1, 16, f) != 16 || memcmp(tail + 8, "TBBUNDL1", 8) != 0) return false;
    uint64_t table;
    memcpy(&table, tail, 8);
    uint32_t count = 0;
    if (table >= end - 16 || !bundle_seek(f, table) || fread(&count, 4, 1, f) != 1 || count > 64) return false;
    for (uint32_t i = 0; i < count; i++) {
        uint32_t len = 0;
        BundleEntry e;
        if (fread(&len, 4, 1, f) != 1 || len > 255) return false;
        e.name.resize(len);
        if ((len && fread(&e.name[0], 1, len, f) != len) || fread(&e.offset, 8, 1, f) != 1 || fread(&e.size, 8, 1, f) != 1)
            return false;
        if (e.offset > table || e.size > table - e.offset) return false;
        out.push_back(e);
    }
    return true;
}

inline bool bundle_find(FILE* f, const char* name, BundleEntry& e) {
    std::vector<BundleEntry> all;
    if (!bundle_entries(f, all)) return false;
    for (const BundleEntry& b : all)
        if (b.name == name) { e = b; return true; }
    return false;
}
