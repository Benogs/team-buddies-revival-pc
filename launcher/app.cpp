// app.cpp - the launcher: settings for teambuddies.ini, disc choice, patch notes, updates and Play. Shared by
// Windows and Linux; the window, files and processes come from the platform layer (plat.h).
// The launcher only edits the ini (atomically, through runtime/settings.cpp) and starts the game; it hides while
// the game runs and comes back, re-reading the ini, when the game exits.
#include "plat.h"
#include "ui.h"
#include "lang.h"
#include "settings.h"
#include "update.h"
#include "update_impl.h" // release_notes: the snapshots feed it a release as GitHub sends it
#include "bundle.h"
#include "buddies.h"
#include <SDL3/SDL.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <cwchar>
#include <cwctype>
#include <filesystem>
#include <initializer_list>
#include <set>

static const float kWinW = 1040, kWinH = 680;  // DIPs
static const float kNavW = 248, kFooterH = 80;
enum { TIMER_POLL = 1, TIMER_SNACK, TIMER_PROGRESS, TIMER_DLG_PAD, TIMER_DISC, TIMER_BUDDIES };

// ---------------------------------------------------------------- text helpers
static std::wstring file_name(const std::wstring& p) {
    size_t s = p.find_last_of(L"\\/");
    return s == std::wstring::npos ? p : p.substr(s + 1);
}
static std::wstring dir_of(const std::wstring& p) {
    size_t s = p.find_last_of(L"\\/");
    return s == std::wstring::npos ? L"" : p.substr(0, s + 1);
}
static bool exists(const std::wstring& p) {
    plat::FileInfo f = plat::file_info(p);
    return f.exists && !f.dir;
}
static bool absolute(const std::wstring& p) {
    return (!p.empty() && (p[0] == L'/' || p[0] == L'\\')) || p.find(L':') != std::wstring::npos;
}
static bool ends_with(std::wstring s, const wchar_t* suffix) { // any case
    std::transform(s.begin(), s.end(), s.begin(), ::towlower);
    const size_t n = wcslen(suffix);
    return s.size() > n && s.compare(s.size() - n, n, suffix) == 0;
}
static std::filesystem::path fs_path(const std::wstring& p) {
#ifdef _WIN32
    return std::filesystem::path(p);
#else
    return std::filesystem::path(plat::to_utf8(p));
#endif
}
static std::wstring ago(long long t) {
    long long s = std::max(0LL, plat::now_seconds() - t);
    wchar_t buf[64];
    const bool de = lang::de();
    if (s < 90) return de ? L"gerade eben" : L"just now";
    if (s < 120) return de ? L"vor einer Minute" : L"a minute ago";
    if (s < 3600) swprintf(buf, 64, de ? L"vor %lld Minuten" : L"%lld minutes ago", s / 60);
    else if (s < 2 * 3600) return de ? L"vor einer Stunde" : L"an hour ago";
    else if (s < 86400) swprintf(buf, 64, de ? L"vor %lld Stunden" : L"%lld hours ago", s / 3600);
    else if (s < 2 * 86400) return de ? L"gestern" : L"yesterday";
    else if (s < 30 * 86400) swprintf(buf, 64, de ? L"vor %lld Tagen" : L"%lld days ago", s / 86400);
    else {
        time_t tt = (time_t)t;
        struct tm lt = {};
#ifdef _WIN32
        localtime_s(&lt, &tt);
#else
        localtime_r(&tt, &lt);
#endif
        static const wchar_t* mon[] = {L"Jan", L"Feb", L"Mar", L"Apr", L"May", L"Jun", L"Jul", L"Aug", L"Sep", L"Oct", L"Nov", L"Dec"};
        static const wchar_t* mon_de[] = {L"Jan.", L"Feb.", L"März", L"Apr.", L"Mai", L"Juni", L"Juli", L"Aug.", L"Sep.", L"Okt.", L"Nov.", L"Dez."};
        if (de) swprintf(buf, 64, L"am %d. %ls %d", lt.tm_mday, mon_de[lt.tm_mon % 12], lt.tm_year + 1900);
        else swprintf(buf, 64, L"on %d %ls %d", lt.tm_mday, mon[lt.tm_mon % 12], lt.tm_year + 1900);
    }
    return buf;
}

// ---------------------------------------------------------------- app state
static std::wstring s_dir;         // folder of the launcher (and the game)
static std::wstring s_bundle;      // a private one-file build (runtime/bundle.h): that file, the disc inside; else empty
static std::string s_ini;          // teambuddies.ini (TB_INI overrides, like the game)
static std::wstring s_save_root;   // savedata/ (TB_CARD_DIR overrides it, like the game)
static std::wstring s_serial = L"SLUS-00869"; // the release of the disc picked: its saves' folder
static std::wstring s_saves;       // savedata/<serial>/
static std::wstring s_legacy;      // folder of old cardN.mcd images
static int s_page = 0;             // 0 play, 1 settings, 2 patch notes
static int s_tab = 0;              // settings: graphics, display, game, controls
static bool s_game;                // the game is running
static std::wstring s_snack;       // M3 snackbar message
static unsigned long long s_snack_until;
static float s_notes_scroll;
static std::wstring s_version;     // this build: the newest released version in the embedded CHANGELOG.md
enum UpdateState { UPD_IDLE, UPD_CHECKING, UPD_LATEST, UPD_AVAILABLE, UPD_FAILED, UPD_INSTALLING, UPD_INSTALL_FAILED, UPD_RESTARTING };
static int s_update = UPD_IDLE;
static std::wstring s_update_tag;  // the newer release's version (UPD_AVAILABLE and after)
static bool s_news;               // the What's new pop-up is open
static bool s_news_then_update;   // the update pop-up opens when it closes
static bool s_play_after_choose;   // Play was pressed with no disc: start once one is chosen

struct DiscInfo { int state = 0; std::wstring title, detail; } static s_disc; // 0 none, 1 recognised, 2 other game, 3 missing
struct SaveInfo { int count = 0; long long newest = 0; bool legacy = false; } static s_save;
static std::vector<std::wstring> s_pads;

static void snack(const std::wstring& s) {
    s_snack = s;
    s_snack_until = plat::ticks_ms() + 6000;
    plat::set_timer(TIMER_SNACK, 6100);
    plat::redraw();
}

static void save() {
    if (!settings_save(s_ini)) snack(L"Couldn't save teambuddies.ini. Is the game folder read-only?");
}

// disc/ next to the launcher: where Install puts the disc (as the game looks there first, runtime/main.cpp)
static const wchar_t* const kInstalledCue = L"Team Buddies.cue";
static std::wstring disc_dir() { return s_dir + L"disc" + plat::kSep; }
static bool disc_installed() {
    const std::wstring p = plat::from_ini_path(g_settings.disc), d = disc_dir();
    if (g_settings.disc.empty() || p.size() <= d.size()) return false;
#ifdef _WIN32
    return _wcsnicmp(p.c_str(), d.c_str(), d.size()) == 0;
#else
    return p.compare(0, d.size(), d) == 0;
#endif
}

static void buddies_want(const std::wstring& bin, uint64_t start); // the buddies come from this disc (empty: none)

// .cue -> first FILE's .bin; SYSTEM.CNF near the start of the data track names the release's executable.
// Cached by path and timestamp: it runs whenever the window is activated.
static void check_disc() {
    static std::string last_path;
    static long long last_time;
    const std::wstring path = plat::from_ini_path(g_settings.disc);
    const plat::FileInfo fa = g_settings.disc.empty() ? plat::FileInfo() : plat::file_info(path);
    // only a playable result is kept: a missing track file may have been added since
    if (fa.exists && (s_disc.state == 1 || s_disc.state == 2) && last_path == g_settings.disc && last_time == fa.mtime) return;
    last_path = g_settings.disc;
    last_time = fa.mtime;
    s_disc = DiscInfo();
    if (g_settings.disc.empty()) { buddies_want(L"", 0); return; }
    if (!fa.exists || fa.dir) {
        buddies_want(L"", 0);
        s_disc.state = 3;
        s_disc.title = L"Disc image not found";
        s_disc.detail = path;
        return;
    }
    std::wstring bin = path;
    std::wstring low = path;
    std::transform(low.begin(), low.end(), low.begin(), ::towlower);
    if (low.size() > 4 && low.substr(low.size() - 4) == L".cue") {
        bin.clear();
        if (FILE* f = plat::open_file(path, "rb")) {
            char line[1024];
            while (fgets(line, sizeof line, f)) {
                std::string ln = line;
                size_t p = ln.find("FILE");
                if (p == std::string::npos) continue;
                size_t q0 = ln.find('"', p), q1 = q0 == std::string::npos ? q0 : ln.find('"', q0 + 1);
                if (q1 == std::string::npos) continue;
                std::wstring name = plat::from_ini_path(ln.substr(q0 + 1, q1 - q0 - 1));
                bin = absolute(name) ? name : dir_of(path) + name;
                break;
            }
            fclose(f);
        }
        if (bin.empty() || !exists(bin)) {
            buddies_want(L"", 0);
            s_disc.state = 3;
            s_disc.title = L"Track file missing";
            s_disc.detail = lang::de() ? (bin.empty() ? file_name(path) + L" nennt keine Spurdatei" : file_name(bin) + L" liegt nicht neben der .cue")
                                       : bin.empty() ? file_name(path) + L" lists no track file" : file_name(bin) + L" is not next to the .cue";
            return;
        }
    }
    // the releases the port can be built from (recomp/region_*.inc); the game checks it is the one it was built from
    static const struct { const char* key; const wchar_t* title; const wchar_t* serial; } releases[] = {
        {"SLUS_008.69", L"Team Buddies (USA)", L"SLUS-00869"},
        {"SCES_019.23", L"Team Buddies (Europe)", L"SCES-01923"},
    };
    int found = -1;
    uint64_t start = 0;
    if (FILE* f = plat::open_file(bin, "rb")) {
        BundleEntry in; // a one-file build: its disc's sectors
        start = !s_bundle.empty() && bin == s_bundle && bundle_find(f, "disc", in) ? in.offset : 0;
        bundle_seek(f, start);
        static char buf[1 << 16];
        size_t total = 0, n;
        std::string tail;
        while (found < 0 && total < (8u << 20) && (n = fread(buf, 1, sizeof buf, f)) > 0) {
            std::string chunk = tail + std::string(buf, n);
            for (int k = 0; k < (int)(sizeof releases / sizeof releases[0]) && found < 0; k++)
                if (chunk.find(releases[k].key) != std::string::npos) found = k;
            tail = chunk.substr(chunk.size() > 16 ? chunk.size() - 16 : 0);
            total += n;
        }
        fclose(f);
    }
    s_disc.state = found >= 0 ? 1 : 2;
    buddies_want(found >= 0 ? bin : std::wstring(), start);
    if (found >= 0) {
        s_serial = releases[found].serial;
        if (!s_save_root.empty()) s_saves = s_save_root + s_serial + plat::kSep;
    }
    s_disc.title = found >= 0 ? releases[found].title : L"Not Team Buddies";
    const std::wstring where = !s_bundle.empty() && path == s_bundle ? (lang::de() ? L"In dieser exe enthalten" : L"Inside this exe")
                               : disc_installed() ? (lang::de() ? L"Im Spielordner installiert" : L"Installed in the game folder")
                                                  : file_name(path);
    s_disc.detail = found >= 0 ? where + L" · " + releases[found].serial
                               : where + (lang::de() ? L" · die Portierung braucht SLUS-00869 (USA) oder SCES-01923 (Europa)"
                                                     : L" · the port needs SLUS-00869 (USA) or SCES-01923 (Europe)");
}

// the same search the game does (runtime/main.cpp), when no disc is set or it is gone (the folder moved): the disc
// Install put in disc/, then a .cue next to the launcher or up to two folders above
static void find_disc() {
    if (!g_settings.disc.empty() && exists(plat::from_ini_path(g_settings.disc))) return;
    std::vector<std::wstring> dirs = {disc_dir()};
    std::wstring d = s_dir;
    for (int up = 0; up < 3 && !d.empty(); up++) {
        dirs.push_back(d);
        if (d.size() < 2) break;
        size_t s = d.find_last_of(L"\\/", d.size() - 2);
        if (s == std::wstring::npos) break;
        d = d.substr(0, s + 1);
    }
    for (const std::wstring& dir : dirs) {
        std::vector<std::wstring> cues = plat::list_files(dir, L".cue");
        if (cues.empty()) continue;
        std::sort(cues.begin(), cues.end());
        std::string a;
        if (plat::to_ini_path(dir + cues[0], a)) { g_settings.disc = a; save(); }
        return;
    }
}

// ---------------------------------------------------------------- Install: the disc into the game folder
// Takes the disc picked (its .cue and every track file it names, or a lone .bin) once into disc/ next to the
// launcher, as "Team Buddies.cue" and its tracks, and points the ini there: after that the player's own files are
// not needed any more. On the same drive each track is a second name of the file (a hard link: instant, no space
// used), elsewhere a copy. It runs on a worker thread. Files are written as .part and renamed only when every one is
// complete, so a copy cut short (the launcher closed) leaves what was there; its .part files go at the next start.
static bool s_installing;
static std::atomic<long long> s_inst_done{0}, s_inst_total{0};
static std::wstring s_inst_src, s_inst_err; // the worker's job and its answer (set before it starts / posts)

static bool copy_part(const std::wstring& from, const std::wstring& to, std::wstring& err) {
    const bool de = lang::de();
    FILE* in = plat::open_file(from, "rb");
    if (!in) { err = (de ? L"kann " : L"can't read ") + file_name(from) + (de ? L" nicht lesen" : L""); return false; }
    FILE* out = plat::open_file(to, "wb");
    if (!out) {
        fclose(in);
        err = de ? L"kann nicht in den Spielordner schreiben" : L"can't write to the game folder";
        return false;
    }
    static std::vector<char> buf(8 << 20); // one worker at a time
    bool good = true;
    for (size_t n; (n = fread(buf.data(), 1, buf.size(), in)) > 0;) {
        if (fwrite(buf.data(), 1, n, out) != n) { good = false; break; }
        s_inst_done += (long long)n;
    }
    if (ferror(in)) {
        good = false;
        err = (de ? L"kann " : L"can't read ") + file_name(from) + (de ? L" nicht lesen" : L"");
    }
    fclose(in);
    if (fclose(out) != 0) good = false;
    if (!good && err.empty()) err = de ? L"kann nicht in den Spielordner schreiben (Platte voll?)" : L"can't write to the game folder (is the drive full?)";
    return good;
}

static bool install_disc(const std::wstring& src, std::wstring& err) {
    const bool de = lang::de();
    struct Part { std::wstring from, name; };
    std::vector<Part> parts;
    std::vector<std::string> cue; // its lines, the FILE names replaced
    if (ends_with(src, L".cue")) {
        std::vector<std::string> lines;
        FILE* f = plat::open_file(src, "rb");
        if (!f) { err = (de ? L"kann " : L"can't read ") + file_name(src) + (de ? L" nicht lesen" : L""); return false; }
        char line[1024];
        while (fgets(line, sizeof line, f)) lines.push_back(line);
        fclose(f);
        int files = 0;
        for (const std::string& ln : lines) if (ln.find("FILE") != std::string::npos && ln.find('"') != std::string::npos) files++;
        for (std::string ln : lines) {
            const size_t p = ln.find("FILE"), q0 = p == std::string::npos ? p : ln.find('"', p),
                         q1 = q0 == std::string::npos ? q0 : ln.find('"', q0 + 1);
            if (q1 != std::string::npos) {
                const std::wstring name = plat::from_ini_path(ln.substr(q0 + 1, q1 - q0 - 1));
                const size_t dot = name.find_last_of(L'.');
                const std::wstring ext = dot == std::wstring::npos || name.find_first_of(L"\\/", dot) != std::wstring::npos ? L".bin" : name.substr(dot);
                wchar_t nn[64];
                if (files == 1) swprintf(nn, 64, L"Team Buddies%ls", ext.c_str());
                else swprintf(nn, 64, L"Team Buddies (Track %02d)%ls", (int)parts.size() + 1, ext.c_str());
                parts.push_back({absolute(name) ? name : dir_of(src) + name, nn});
                std::string a;
                plat::to_ini_path(nn, a); // plain ASCII
                ln = ln.substr(0, q0 + 1) + a + ln.substr(q1);
            }
            cue.push_back(ln);
        }
        if (parts.empty()) { err = de ? L"die .cue nennt keine Spurdatei" : L"the .cue lists no track file"; return false; }
    } else { // a lone image: one data track, as a PlayStation disc has it
        parts.push_back({src, L"Team Buddies.bin"});
        cue = {"FILE \"Team Buddies.bin\" BINARY\r\n", "  TRACK 01 MODE2/2352\r\n", "    INDEX 01 00:00:00\r\n"};
    }
    long long total = 0;
    for (const Part& p : parts) {
        const plat::FileInfo fi = plat::file_info(p.from);
        if (!fi.exists || fi.dir) { err = file_name(p.from) + (de ? L" fehlt" : L" is missing"); return false; }
        total += fi.size;
    }
    s_inst_total = total;
    const std::wstring dir = disc_dir();
    plat::make_dirs(dir);
    std::set<std::wstring> keep = {kInstalledCue};
    auto drop_parts = [&] {
        for (const Part& p : parts) { std::error_code e; std::filesystem::remove(fs_path(dir + p.name + L".part"), e); }
    };
    // a second name on the same drive; else a copy, if the drive has the room (a disc is up to 800 MB)
    std::vector<const Part*> copies;
    long long to_copy = 0;
    for (const Part& p : parts) {
        keep.insert(p.name);
        std::error_code e;
        std::filesystem::remove(fs_path(dir + p.name + L".part"), e);
        if (!getenv("TB_DISC_COPY")) std::filesystem::create_hard_link(fs_path(p.from), fs_path(dir + p.name + L".part"), e);
        if (getenv("TB_DISC_COPY") || e) { copies.push_back(&p); to_copy += plat::file_info(p.from).size; }
        else s_inst_done += plat::file_info(p.from).size;
    }
    if (to_copy) {
        std::error_code e;
        const std::filesystem::space_info sp = std::filesystem::space(fs_path(dir), e);
        if (!e && (long long)sp.available < to_copy + (32LL << 20)) {
            drop_parts();
            wchar_t t[160];
            swprintf(t, 160, de ? L"zu wenig Platz: %.0f MB frei, %.0f MB nötig" : L"not enough room: %.0f MB free, %.0f MB needed",
                     sp.available / 1048576.0, (to_copy + (32LL << 20)) / 1048576.0);
            err = t;
            return false;
        }
    }
    for (const Part* p : copies)
        if (!copy_part(p->from, dir + p->name + L".part", err)) { drop_parts(); return false; }
    // the .cue last; then every file into place
    FILE* f = plat::open_file(dir + kInstalledCue + L".part", "wb");
    bool good = f != nullptr;
    for (const std::string& ln : cue) if (good && fwrite(ln.data(), 1, ln.size(), f) != ln.size()) good = false;
    if (f && fclose(f) != 0) good = false;
    for (const std::wstring& n : keep) {
        std::error_code e;
        if (good) std::filesystem::rename(fs_path(dir + n + L".part"), fs_path(dir + n), e);
        if (e) good = false;
    }
    if (!good) {
        drop_parts();
        std::error_code e;
        std::filesystem::remove(fs_path(dir + kInstalledCue + L".part"), e);
        err = de ? L"kann nicht in den Spielordner schreiben" : L"can't write to the game folder";
        return false;
    }
    // the tracks of a disc installed before that this one doesn't have
    for (const std::wstring& n : plat::list_files(dir, L""))
        if (n.rfind(L"Team Buddies", 0) == 0 && !keep.count(n)) { std::error_code e; std::filesystem::remove(fs_path(dir + n), e); }
    return true;
}

static void disc_worker() {
    std::wstring err;
    const bool ok = install_disc(s_inst_src, err);
    s_inst_err = err;
    plat::post(MSG_DISC_INSTALLED, ok);
}

// the Install button: only for a disc that is Team Buddies and not installed yet
static bool install_offered() { return s_disc.state == 1 && !disc_installed() && !s_game && s_bundle.empty(); }

static void install_start() {
    if (s_installing || !install_offered()) return;
    std::string a;
    if (!plat::to_ini_path(disc_dir() + kInstalledCue, a)) {
        snack(L"The game folder's name has characters the game can't open. Move it to a plain-named folder.");
        return;
    }
    s_inst_src = plat::from_ini_path(g_settings.disc);
    s_inst_err.clear();
    s_inst_done = 0;
    s_inst_total = 0;
    s_installing = true;
    if (plat::run_thread(disc_worker)) plat::set_timer(TIMER_DISC, 100); // redraws the progress bar
    else {
        s_installing = false;
        snack(L"Couldn't start the copy.");
    }
    plat::redraw();
}

static void install_done(bool ok) {
    plat::kill_timer(TIMER_DISC);
    s_installing = false;
    if (ok) {
        std::string a;
        plat::to_ini_path(disc_dir() + kInstalledCue, a);
        g_settings.disc = a;
        save();
        check_disc();
        snack(L"Installed. Your disc is in the game folder now, the .cue isn't needed any more.");
    } else snack((lang::de() ? L"Installieren ging nicht: " : L"Couldn't install: ") + s_inst_err + L".");
    if (getenv("TB_DISC_INSTALL")) plat::close(); // test harness
    plat::redraw();
}

// what a copy cut short left
static void install_cleanup() {
    for (const std::wstring& n : plat::list_files(disc_dir(), L".part")) {
        std::error_code e;
        std::filesystem::remove(fs_path(disc_dir() + n), e);
    }
}

// saves are one file each in savedata/<serial> (card 1) and its card2 folder; an old memcards/card1.mcd
// still counts until the game's next start splits it up
static void check_saves() {
    SaveInfo v;
    for (const std::wstring& sub : {std::wstring(), std::wstring(L"card2") + plat::kSep}) {
        const std::wstring d = s_saves + sub;
        for (const std::wstring& n : plat::list_files(d, L".bin")) {
            v.count++;
            v.newest = std::max(v.newest, plat::file_info(d + n).mtime);
        }
    }
    const std::wstring mcd = s_legacy + L"card1.mcd";
    const plat::FileInfo fa = plat::file_info(mcd);
    if (fa.exists && !fa.dir && fa.size == 131072) {
        if (FILE* f = plat::open_file(mcd, "rb")) {
            unsigned char dir[128 * 16];
            if (fread(dir, 1, sizeof dir, f) == sizeof dir)
                for (int b = 1; b < 16; b++) if (dir[b * 128] == 0x51) { v.count++; v.legacy = true; } // first block of a save
            fclose(f);
        }
        if (v.legacy) v.newest = std::max(v.newest, fa.mtime);
    }
    s_save = v;
}

static void open_saves() {
    plat::make_dirs(s_saves);
    plat::open_folder(s_saves);
}

static void check_pads() {
    std::vector<std::wstring> v;
    if (SDL_WasInit(SDL_INIT_GAMEPAD)) {
        SDL_UpdateGamepads();
        int n = 0;
        if (SDL_JoystickID* ids = SDL_GetGamepads(&n)) {
            for (int i = 0; i < n; i++) {
                const char* name = SDL_GetGamepadNameForID(ids[i]);
                v.push_back(name ? plat::from_utf8(name) : L"Controller");
            }
            SDL_free(ids);
        }
    }
    if (v != s_pads) { s_pads = v; plat::redraw(); }
}

// aicache/: the pictures texture_filtering = ai has redrawn, kept by the game next to itself (like savedata/)
static long long s_aic_bytes; // its size, read at start, on activation, after the game and after Clear
static std::filesystem::path aicache_dir() { return fs_path(s_dir + L"aicache"); }
static std::vector<std::filesystem::path> aicache_files(long long* bytes) { // never throws
    std::vector<std::filesystem::path> v;
    std::error_code ec;
    long long n = 0;
    for (std::filesystem::directory_iterator it(aicache_dir(), ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code e;
        const auto size = it->is_regular_file(e) ? it->file_size(e) : 0;
        if (!e) n += (long long)size;
        v.push_back(it->path());
    }
    if (bytes) *bytes = n;
    return v;
}
static void aicache_scan() { aicache_files(&s_aic_bytes); }
static std::wstring mb_text(long long b) {
    wchar_t t[32];
    swprintf(t, 32, L"%.1f MB", std::max(b / 1048576.0, 0.1));
    return t;
}
// the launcher runs while the game is closed, so it deletes the files itself (a game started some other way keeps
// what it has in memory and makes the folder again); a file it can't delete (in use, read-only) is reported
static void aicache_clear() {
    int left = 0;
    for (const auto& p : aicache_files(nullptr)) {
        std::error_code e;
        std::filesystem::remove_all(p, e);
        if (e) left++;
    }
    std::error_code e;
    std::filesystem::remove(aicache_dir(), e); // empty now, or kept with what is left
    aicache_scan();
    if (lang::de())
        snack(left ? std::to_wstring(left) + (left == 1 ? L" Datei" : L" Dateien") +
                         L" im Cache ließen sich nicht löschen (in Benutzung oder schreibgeschützt). " + mb_text(s_aic_bytes) + L" übrig."
                   : L"Cache geleert.");
    else
        snack(left ? std::to_wstring(left) + (left == 1 ? L" file" : L" files") +
                         L" of the cache couldn't be deleted (in use or read-only). " + mb_text(s_aic_bytes) + L" left."
                   : L"Cache cleared.");
}

static void refresh_all() {
    find_disc();
    check_disc();
    check_saves();
    check_pads();
    aicache_scan();
}

static unsigned long long s_play_since; // when the game was started (ticks), 0 when it is not running

static void play();
static void choose_disc() {
    if (!s_bundle.empty()) { // a one-file build plays the disc inside it: there is none to choose
        snack(lang::de() ? L"Die Disc steckt in dieser exe." : L"The disc is inside this exe.");
        return;
    }
    plat::choose_disc();
}

void app_disc_chosen(const std::wstring& path) {
    std::string a;
    if (!plat::to_ini_path(path, a)) { snack(L"That folder name has characters the game can't open. Move the disc image to a plain-named folder."); return; }
    g_settings.disc = a;
    save();
    check_disc();
    if (s_disc.state == 2) snack(L"That disc isn't Team Buddies. This port runs SLUS-00869 (USA) and SCES-01923 (Europe).");
    plat::redraw();
    if (s_play_after_choose && (s_disc.state == 1 || s_disc.state == 2)) { s_play_after_choose = false; play(); }
}

// ---------------------------------------------------------------- game process
static void play() {
    if (s_game) return;
    if (s_update == UPD_INSTALLING || s_update == UPD_RESTARTING) return; // the game's files may be mid-swap
    if (s_installing) return; // the disc is being copied
    const std::wstring exe = s_dir + plat::kGameExe;
    if (!exists(exe)) { snack(std::wstring(plat::kGameExe) + (lang::de() ? L" fehlt in diesem Ordner." : L" is missing from this folder.")); return; }
    if (s_disc.state == 3 || s_disc.state == 0) { s_play_after_choose = true; choose_disc(); return; }
    save();
    // let the game own the controllers while it runs
    if (SDL_WasInit(SDL_INIT_GAMEPAD)) SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
    std::wstring err;
    if (!plat::start_game(exe, s_dir, err)) {
        snack((lang::de() ? L"Das Spiel ließ sich nicht starten (" : L"Couldn't start the game (") + err + L").");
        SDL_InitSubSystem(SDL_INIT_GAMEPAD);
        return;
    }
    s_game = true;
    s_play_since = plat::ticks_ms();
    ui::close_popup();
}

static void game_exited(int code) {
    s_game = false;
    settings_load(s_ini); // the game saves hotkey changes (F2-F11) on exit
    // the time played goes into the ini (the game wrote back what it read)
    const unsigned long long ms = plat::ticks_ms() - s_play_since;
    if (s_play_since && ms < 30ull * 86400 * 1000) {
        g_settings.play_seconds += (long long)(ms / 1000);
        g_settings.last_played = plat::now_seconds();
        save();
    }
    s_play_since = 0;
    SDL_InitSubSystem(SDL_INIT_GAMEPAD);
    refresh_all();
    plat::game_ended();
    if (code != 0) {
        wchar_t msg[200];
        swprintf(msg, 200, lang::de() ? L"Das Spiel wurde mit einem Fehler beendet (Code %u). Details stehen in teambuddies.log."
                                      : L"The game quit with an error (code %u). teambuddies.log has the details.", (unsigned)code);
        snack(msg);
    }
}

// ---------------------------------------------------------------- patch notes (CHANGELOG.md, embedded)
struct NoteLine { int kind; std::wstring text; }; // 0 version, 1 section, 2 bullet, 3 paragraph
static std::vector<NoteLine> s_notes;

static std::wstring strip_md(std::wstring s) {
    std::wstring o;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == L'`') continue;
        if (s[i] == L'*' && i + 1 < s.size() && s[i + 1] == L'*') { i++; continue; }
        o += s[i];
    }
    return o;
}

// CHANGELOG-style markdown (## version, ### section, - bullet, paragraphs) as lines to draw; version: the first
// "## 0.2.0 - ..." heading is this build's (the CHANGELOG's own, not a release's notes)
static void parse_notes(const std::wstring& all, std::vector<NoteLine>& out, bool version) {
    size_t p = 0;
    bool joined = false; // the line before was text of the same paragraph (no blank line since)
    while (p <= all.size()) {
        size_t e = all.find(L'\n', p);
        std::wstring ln = all.substr(p, e == std::wstring::npos ? std::wstring::npos : e - p);
        p = e == std::wstring::npos ? all.size() + 1 : e + 1;
        while (!ln.empty() && (ln.back() == L'\r' || ln.back() == L' ')) ln.pop_back();
        const bool follows = joined;
        joined = false;
        if (ln.empty() || ln.rfind(L"# ", 0) == 0) continue;
        if (follows && ln[0] != L'#' && ln.rfind(L"- ", 0) != 0) { // a paragraph wrapped over several lines
            out.back().text += L" " + strip_md(ln);
            joined = true;
            continue;
        }
        if (version && ln.rfind(L"## ", 0) == 0 && s_version.empty() && ln.size() > 3 && iswdigit(ln[3])) // "## 0.2.0 - 2026-10-31"
            s_version = ln.substr(3, ln.find(L' ', 3) == std::wstring::npos ? std::wstring::npos : ln.find(L' ', 3) - 3);
        if (ln.rfind(L"## ", 0) == 0) out.push_back({0, ln.substr(3)});
        else if (ln.rfind(L"### ", 0) == 0) out.push_back({1, ln.substr(4)});
        else if (ln.rfind(L"- ", 0) == 0) out.push_back({2, strip_md(ln.substr(2))});
        else if (ln.rfind(L"  ", 0) == 0 && !out.empty() && out.back().kind == 2) {
            size_t a = ln.find_first_not_of(L' ');
            out.back().text += L" " + strip_md(ln.substr(a));
        } else {
            out.push_back({3, strip_md(ln)});
            joined = true;
        }
    }
}

static void load_notes() { parse_notes(plat::from_utf8(plat::changelog()), s_notes, true); }

// ---------------------------------------------------------------- updates (update.cpp / linux/update_linux.cpp)
// The check runs when the launcher opens (check_updates in the ini) and from the side bar; an install from the
// update card. Each runs on a worker thread that posts its result; the install's progress is polled for the bar.
static std::wstring s_update_raw_tag;          // the newer release's tag as GitHub has it ("v0.3.0")
static std::wstring s_update_error;            // why an install failed
static std::wstring s_worker_tag, s_worker_err; // a worker's answer, written before it posts, read after
static UpdateProgress s_progress;
static bool s_update_quiet;  // the check at start: offline is no news, only a check the player asked for says so
static bool s_update_auto;   // test harness (TB_UPDATE_AUTO): install what the check finds, then close
static std::string s_worker_notes;  // the check's release notes (plain text, UTF-8), as s_worker_tag
static std::wstring s_update_notes; // the newer release's notes, for the pop-up ("" if GitHub had none)
static void update_dialog_open();   // the pop-up the check at start opens (drawn further down)
static int s_cleanup_tries;  // after an update: the old launcher may still be closing, its files go a moment later

static int run_check() {
    std::wstring tag, err;
    std::string notes;
    int result = UPD_FAILED;
    if (update_latest(tag, err, &notes)) result = !tag.empty() && update_newer(tag, s_version) ? UPD_AVAILABLE : UPD_LATEST;
    s_worker_tag = tag;
    s_worker_err = err;
    s_worker_notes = notes;
    update_log(L"check: latest '%ls' (this is %ls) %ls", tag.c_str(), s_version.c_str(), err.c_str());
    return result;
}

static void check_worker() { plat::post(MSG_UPDATE_CHECKED, run_check()); }

static void install_worker() {
    std::wstring err;
    const bool ok = update_install(s_dir, s_update_raw_tag, s_progress, err);
    s_worker_err = err;
    if (!ok) update_log(L"install failed: %ls", err.c_str());
    plat::post(MSG_UPDATE_INSTALLED, ok);
}

static void check_updates(bool quiet = false) {
    if (!s_bundle.empty()) return; // a one-file build is made anew for a new version (its files are not the release's)
    if (s_update == UPD_CHECKING || s_update == UPD_INSTALLING || s_update == UPD_RESTARTING) return;
    s_update = UPD_CHECKING;
    s_update_quiet = quiet;
    if (!plat::run_thread(check_worker)) s_update = quiet ? UPD_IDLE : UPD_FAILED;
    plat::redraw();
}

static void install_update() {
    if (s_update != UPD_AVAILABLE && s_update != UPD_INSTALL_FAILED) return;
    s_update = UPD_INSTALLING;
    s_update_error.clear();
    s_progress.phase = UPH_DOWNLOAD;
    s_progress.done = s_progress.total = 0;
    if (plat::run_thread(install_worker)) plat::set_timer(TIMER_PROGRESS, 100); // redraws the progress bar
    else {
        s_update = UPD_INSTALL_FAILED;
        s_update_error = L"couldn't start the download";
    }
    plat::redraw();
}

static void update_checked(int result) {
    s_update = result == UPD_FAILED && s_update_quiet ? UPD_IDLE : result;
    if (result == UPD_AVAILABLE) {
        s_update_raw_tag = s_worker_tag;
        s_update_tag = s_worker_tag.size() > 1 && (s_worker_tag[0] == L'v' || s_worker_tag[0] == L'V') ? s_worker_tag.substr(1) : s_worker_tag;
        s_update_notes = plat::from_utf8(s_worker_notes);
        // the check at start asks once (the side bar's check does not), unless this version was skipped: the card
        // still offers it
        if (s_update_quiet && !s_update_auto) {
            if (plat::to_utf8(s_update_raw_tag) != g_settings.update_skip) {
                if (s_news) s_news_then_update = true; // after What's new
                else update_dialog_open();
            }
            else update_log(L"popup: %ls was skipped, not shown", s_update_raw_tag.c_str());
        }
    }
    if (s_update_auto) {
        if (result == UPD_AVAILABLE) install_update();
        else plat::close();
    }
    plat::redraw();
}

static void open_release() { plat::open_url(update_release_page()); }

// the new files are in place: start the new launcher (it deletes the old files) and close this one
static void restart_updated() {
    if (plat::restart_updated(s_dir)) { plat::quit(); return; }
    s_update = UPD_LATEST;
    snack(L"Updated. Open the launcher again to use the new version.");
}

static void update_installed(bool ok) {
    plat::kill_timer(TIMER_PROGRESS);
    if (ok) {
        s_update = UPD_RESTARTING;
        restart_updated();
        return;
    }
    s_update = UPD_INSTALL_FAILED;
    s_update_error = s_worker_err;
    if (!s_update_error.empty()) s_update_error[0] = (wchar_t)towupper(s_update_error[0]);
    if (s_update_auto) plat::close();
    plat::redraw();
}

static void cleanup_tick() {
    if (!s_cleanup_tries) return;
    const bool clean = update_cleanup(s_dir);
    if (clean || --s_cleanup_tries == 0) {
        s_cleanup_tries = 0;
        update_log(L"cleanup %ls", clean ? L"done" : L"left files behind");
        if (s_update_auto) plat::close();
    }
}

// ---------------------------------------------------------------- drawing: shared pieces
enum Ids { // widget ids (segmented buttons use id*32+segment, keep these below 1000)
    ID_MIN = 1, ID_CLOSE, ID_SAVES, ID_NEWS, ID_SEAT, // ID_SEAT + 0..3: the Play page's four players
    ID_NAV = 10, ID_TABS = 20, ID_RESET = 30, ID_CHOOSE, ID_PLAY, ID_PLAY_BIG, ID_DISC_ROW, ID_INSTALL, ID_INSTALL_BAR,
    ID_RENDERER = 40, ID_SCALE, ID_TRUECOLOR, ID_TEXFILTER, ID_VSYNC, ID_FRAMERATE, ID_AA, ID_HDTEXT, ID_RECOMMEND,
    ID_AICLEAR = 49,
    ID_DISPLAY = 50, ID_WINSIZE, ID_ASPECT, ID_SCALING, ID_WIDESCREEN, ID_SHOWFPS, ID_FSRES,
    ID_SKIPINTRO = 60, ID_CPU, ID_VOLUME, ID_MULTITAP, ID_DISCORD, ID_SMOOTH, ID_LANGUAGE,
    ID_ICONS = 70, ID_VIBRATION, ID_ANALOG, ID_MOUSE, ID_MOUSE_SENS, ID_CAM_ANGLE, ID_CAM_TILT, ID_CAM_STICK,
    ID_UPDATE = 80, ID_UPDATE_AUTO, ID_UPDATE_PAGE, ID_UPDATE_BAR,
    ID_BIND_DEV = 90, ID_BIND = 100, // ID_BIND + action * 8 + 0/1: key slots, 2/3: their clear buttons, 4: controller
    ID_BIND_MOUSE = 600, // + MouseInput: what each mouse button presses
    ID_DLG = 900, ID_DLG_SKIP, ID_DLG_LATER, ID_DLG_UPDATE, ID_DLG_NOTES, // the update pop-up
    ID_BUDDY = 910,      // + 0..7: the buddies (0-3 the top of the Play page, 4-7 the seats)
    ID_BUDDY_LOOK = 920, // + 0..7: where each looks
    ID_BUDDY_FADE = 930, ID_NEWS_DLG, ID_NEWS_OK, ID_NEWS_ALL, ID_NEWS_LIST, // What's new
};

static float content_x() { return kNavW + 40; }
static float content_w() { return ui::W - kNavW - 80; }

// bottom of the navigation rail: this build's version, and the update check; a newer release shows as a
// crate-yellow card with the way to get it
static void update_panel() {
    using namespace ui;
    const float bottom = H - kFooterH;
    std::wstring date = plat::from_utf8(__DATE__); // "Nov  1 2026": one space, not the padding of a one-digit day
    for (size_t i; (i = date.find(L"  ")) != std::wstring::npos;) date.erase(i, 1);
    if (lang::de() && date.size() >= 8) { // "Dec 7 2026" -> "7. Dez. 2026"
        static const wchar_t* en[] = {L"Jan", L"Feb", L"Mar", L"Apr", L"May", L"Jun", L"Jul", L"Aug", L"Sep", L"Oct", L"Nov", L"Dec"};
        static const wchar_t* dm[] = {L"Jan.", L"Feb.", L"März", L"Apr.", L"Mai", L"Juni", L"Juli", L"Aug.", L"Sep.", L"Okt.", L"Nov.", L"Dez."};
        const size_t a = date.find(L' '), b = date.rfind(L' ');
        if (a != std::wstring::npos && b != a)
            for (int m = 0; m < 12; m++)
                if (date.compare(0, a, en[m]) == 0) { date = date.substr(a + 1, b - a - 1) + L". " + dm[m] + L" " + date.substr(b + 1); break; }
    }
    std::wstring ver = (s_version.empty() ? L"" : L"v" + s_version + L" · ") + (lang::de() ? L"vom " : L"built ") + date;
    text(ver, {28, bottom - 34, kNavW - 40, 20}, F_BODY_SMALL, col::alpha(col::on_surface_variant, 0.7f));
    if (!s_bundle.empty()) {
        text(lang::de() ? L"Private Version mit deiner Disc" : L"Private build with your disc", {28, bottom - 58, kNavW - 40, 20},
             F_BODY_SMALL, col::on_surface_variant);
        return;
    }
    const u32 ink = col::on_tertiary_container, ink2 = col::alpha(col::on_tertiary_container, 0.8f);
    if (s_update == UPD_AVAILABLE) {
        Rc c = {16, bottom - 164, kNavW - 32, 124};
        glow(c.x + c.w / 2, c.y + c.h / 2, c.w * 0.75f, c.h * 0.8f, col::alpha(col::primary, 0.12f));
        gradient(c, 0xFF1F5A39, 0xFF133222, 16, 60);
        stroke(c, col::alpha(col::primary, 0.25f), 16);
        text(lang::de() ? L"Version " + s_update_tag + L" ist da" : L"Version " + s_update_tag + L" is out", {c.x + 16, c.y + 14, c.w - 32, 24}, F_LABEL, ink);
        text(s_version.empty() ? L"A newer version" : (lang::de() ? L"Du hast " : L"You have ") + s_version, {c.x + 16, c.y + 38, c.w - 32, 20}, F_BODY_SMALL, ink2);
        if (button_tertiary(ID_UPDATE, {c.x + 16, c.y + 72, c.w - 32, 36}, L"Update now", ic::download)) install_update();
        return;
    }
    if (s_update == UPD_INSTALLING || s_update == UPD_RESTARTING) {
        // M3 linear progress: the download's share, then full while the files are checked and swapped
        Rc c = {16, bottom - 132, kNavW - 32, 92};
        fill(c, col::tertiary_container, 16);
        const int phase = s_progress.phase;
        const long long done = s_progress.done, total = s_progress.total;
        std::wstring title = lang::de() ? (s_update == UPD_RESTARTING ? L"Installiert: " : phase == UPH_DOWNLOAD ? L"Lädt: " : L"Installiert: ")
                             : s_update == UPD_RESTARTING ? L"Installed " : phase == UPH_DOWNLOAD ? L"Downloading " : L"Installing ";
        text(title + s_update_tag, {c.x + 16, c.y + 14, c.w - 32, 24}, F_LABEL, ink);
        Rc bar = {c.x + 16, c.y + 46, c.w - 32, 4};
        float share = s_update == UPD_RESTARTING || phase != UPH_DOWNLOAD ? 1.0f : total > 0 ? (float)std::min(1.0, (double)done / total) : 0.0f;
        fill(bar, col::alpha(ink, 0.24f), 2);
        if (share > 0) fill({bar.x, bar.y, std::max(4.0f, bar.w * anim(ID_UPDATE_BAR, share, 12)), bar.h}, col::tertiary, 2);
        wchar_t detail[64] = L"Restarting…"; // not by swprintf: on macOS it fails on a non-ASCII character
        if (s_update == UPD_RESTARTING) {}
        else if (phase == UPH_CHECK) swprintf(detail, 64, L"Checking the files");
        else if (phase == UPH_REPLACE) swprintf(detail, 64, L"Replacing the files");
        else if (total > 0) swprintf(detail, 64, lang::de() ? L"%.1f von %.1f MB" : L"%.1f of %.1f MB", done / 1048576.0, total / 1048576.0);
        else swprintf(detail, 64, L"%.1f MB", done / 1048576.0);
        text(detail, {c.x + 16, c.y + 58, c.w - 32, 20}, F_BODY_SMALL, ink2);
        return;
    }
    if (s_update == UPD_INSTALL_FAILED) {
        // nothing was changed: try again, or take the release by hand
        Rc c = {16, bottom - 222, kNavW - 32, 182};
        fill(c, col::surface_high, 16);
        text(L"Update failed", {c.x + 16, c.y + 14, c.w - 32, 24}, F_LABEL, col::error);
        text(lang::tr(s_update_error) + (lang::de() ? L". Deine Dateien sind unverändert." : L". Your files are unchanged."),
             {c.x + 16, c.y + 38, c.w - 32, 52}, F_BODY_SMALL, col::on_surface_variant, A_LEFT, true);
        if (button_tonal(ID_UPDATE, {c.x + 16, c.y + 94, c.w - 32, 36}, L"Try again", ic::sync)) install_update();
        if (button_text(ID_UPDATE_PAGE, {c.x + 16, c.y + 134, c.w - 32, 36}, L"Get it from GitHub", ic::download)) open_release();
        return;
    }
    const bool busy = s_update == UPD_CHECKING;
    const std::wstring label = busy ? L"Checking…" : L"Check for updates";
    if (button_text(ID_UPDATE, {16, bottom - 98, text_width(label, F_LABEL) + 18 + 8 + 32, 36}, label, ic::sync, !busy)) check_updates();
    if (s_update == UPD_LATEST)
        text(L"You're up to date", {28, bottom - 58, kNavW - 40, 20}, F_BODY_SMALL, col::success);
    else if (s_update == UPD_FAILED) text(L"Couldn't reach GitHub", {28, bottom - 58, kNavW - 40, 20}, F_BODY_SMALL, col::error);
}

static void nav() {
    using namespace ui;
    const float nb = H - kFooterH;
    gradient({0, 0, kNavW, nb}, 0xFF132019, 0xFF0B120E);
    gradient({kNavW - 1, 0, 1, nb}, col::alpha(col::primary, 0.3f), col::alpha(col::primary, 0.0f)); // its edge, lit at the top
    glow(86, 84, 160, 84, col::alpha(col::primary, 0.13f)); // the wordmark in a little green light
    // wordmark: the game's name, BUDDIES in the Ben-Cards green; the edition, and the project it is based on
    text(L"TEAM", {28, 34, 200, 32}, F_WORDMARK, col::on_surface);
    text(L"BUDDIES", {28, 62, 200, 32}, F_WORDMARK, col::primary);
    text(L"Benogs Edition", {29, 98, 200, 18}, F_BODY_SMALL, col::tertiary);
    text(L"based on Revival PC", {29, 116, 200, 18}, F_BODY_SMALL, col::on_surface_variant);
    struct Item { const wchar_t* label; wchar_t glyph; } items[] = {{L"Play", ic::play}, {L"Settings", ic::settings}, {L"Patch notes", ic::notes}};
    float y = 148;
    float ind = anim(ID_NAV + 9, (float)s_page, 18); // the active indicator slides between items
    const Rc pill = {16, y + ind * 56, kNavW - 32, 52};
    gradient(pill, col::alpha(col::primary, 0.2f), col::alpha(col::primary, 0.05f), 26, 0);
    stroke(pill, col::alpha(col::primary, 0.22f), 26);
    fill({5, pill.y + 14, 4, 24}, col::primary, 2); // a bar at the edge marks it too
    for (int i = 0; i < 3; i++) {
        Rc r = {16, y + i * 56, kNavW - 32, 52};
        bool sel = s_page == i;
        state_layer(r, ID_NAV + i, col::on_surface, 26);
        u32 fg = sel ? col::primary : col::on_surface_variant;
        icon(items[i].glyph, {r.x + 16, r.y, 24, r.h}, fg, F_ICON_LARGE);
        text(items[i].label, {r.x + 56, r.y, r.w - 64, r.h}, F_LABEL, sel ? col::on_secondary_container : col::on_surface);
        if (clicked(ID_NAV + i, r) && s_page != i) { s_page = i; s_notes_scroll = 0; close_popup(); request_frame(); }
    }
    update_panel();
}

static void title_bar() {
    using namespace ui;
    if (icon_button(ID_MIN, {W - 96, 0, 48, 40}, ic::minimize, col::surface_highest)) plat::minimize();
    if (icon_button(ID_CLOSE, {W - 48, 0, 48, 40}, ic::close, 0xFFC42B1C)) plat::close();
}

static void footer() {
    using namespace ui;
    Rc f = {0, H - kFooterH, W, kFooterH};
    gradient(f, 0xFF19241F, 0xFF101814);
    line(0, f.y + 0.5f, W, f.y + 0.5f, col::outline_variant);
    gradient({0, f.y, W / 2, 1}, col::alpha(col::primary, 0.0f), col::alpha(col::primary, 0.5f), 0, 0); // lit in the middle
    gradient({W / 2, f.y, W / 2, 1}, col::alpha(col::primary, 0.5f), col::alpha(col::primary, 0.0f), 0, 0);
    u32 dot = s_disc.state == 1 ? col::success : s_disc.state == 0 ? col::outline : col::error; // no disc yet: grey
    if (s_disc.state != 0) glow(36, f.y + f.h / 2, 16, 16, col::alpha(dot, 0.55f));
    circle(36, f.y + f.h / 2, 5, dot);
    std::wstring t = s_disc.state == 0 ? L"No disc yet" : s_disc.title;
    std::wstring d = s_disc.state == 0 ? L"Pick your Team Buddies .cue and you're good to go" : s_disc.detail;
    const bool pick = s_bundle.empty(); // a one-file build: only its own disc, no button to choose another
    float bw = 148, cw = pick ? text_width(L"Choose disc", F_LABEL) + 18 + 8 + 48 : 0;
    const bool inst = s_installing || install_offered();
    const float iw = inst ? std::max(text_width(L"Install", F_LABEL), text_width(L"Installing", F_LABEL)) + 18 + 8 + 48 : 0, tw = W - bw - cw - (inst ? iw + 12 : 0) - 120;
    text(t, {52, f.y + 18, tw, 22}, F_TITLE, col::on_surface);
    if (s_installing) { // M3 linear progress, as the update's
        const long long done = s_inst_done, total = s_inst_total;
        const float share = total > 0 ? (float)std::min(1.0, (double)done / total) : 0.0f;
        Rc bar = {52, f.y + 49, std::min(tw, 200.0f), 4};
        fill(bar, col::alpha(col::primary, 0.24f), 2);
        if (share > 0) fill({bar.x, bar.y, std::max(4.0f, bar.w * anim(ID_INSTALL_BAR, share, 12)), bar.h}, col::primary, 2);
        wchar_t mb[64];
        swprintf(mb, 64, lang::de() ? L"%.0f von %.0f MB" : L"%.0f of %.0f MB", done / 1048576.0, total / 1048576.0);
        text(mb, {bar.r() + 12, f.y + 40, tw - bar.w - 12, 20}, F_BODY_SMALL, col::on_surface_variant);
    } else text(d, {52, f.y + 40, tw, 20}, F_BODY_SMALL, col::on_surface_variant);
    if (inst && button_tonal(ID_INSTALL, {W - 28 - bw - 12 - cw - 12 - iw, f.y + 18, iw, 44}, s_installing ? L"Installing" : L"Install",
                             ic::download, !s_installing))
        install_start();
    if (pick && button_outlined(ID_CHOOSE, {W - 28 - bw - 12 - cw, f.y + 18, cw, 44}, L"Choose disc", ic::disc, !s_installing))
        choose_disc();
    const bool updating = s_update == UPD_INSTALLING || s_update == UPD_RESTARTING; // the game's files may be mid-swap
    const bool can_play = (s_disc.state == 1 || s_disc.state == 2) && !updating && !s_installing;
    if (button_hero(ID_PLAY, {W - 28 - bw, f.y + 14, bw, 52}, L"Play", ic::play, can_play)) play();
}

static void snackbar() {
    using namespace ui;
    if (s_snack.empty() || plat::ticks_ms() > s_snack_until) return;
    float w = std::min(text_width(s_snack, F_BODY) + 32, W - kNavW - 48);
    Rc r = {kNavW + (W - kNavW - w) / 2, H - kFooterH - 64, w, 48};
    fill({r.x, r.y + 2, r.w, r.h}, 0x40000000, 6);
    fill(r, col::inverse_surface, 6);
    text(s_snack, r.inset(16, 0), F_BODY, col::inverse_on_surface);
}

static void page_header(const wchar_t* title, const wchar_t* sub) {
    using namespace ui;
    text(title, {content_x(), 36, content_w() - 140, 44}, F_HEADLINE, col::on_surface);
    text(sub, {content_x(), 82, content_w() - 40, 40}, F_BODY, col::on_surface_variant, A_LEFT, true);
}

// one settings row: title + supporting text on the left, the control's rect returned on the right
// refresh rate of the monitor the launcher is on (the game follows the one its own window is on)
static int monitor_hz() { return plat::monitor_hz(); }

static int s_rows = 6; // rows on the settings tab being drawn
static const float kRowTop = 172; // the first row, under the tabs
static Rc row(int i, const std::wstring& title, const std::wstring& sub, float control_w, bool enabled = true) {
    using namespace ui;
    // 66 DIPs per row; a tab with more rows than fit above the footer packs them a little closer (no tab has more
    // than 7, so a row never gets under 60)
    const float pitch = std::min(66.0f, std::floor((H - kFooterH - kRowTop - 4) / s_rows)), off = std::floor((pitch - 66) / 2);
    float y = kRowTop + i * pitch;
    float cx = content_x(), cw = content_w();
    u32 a = enabled ? 0 : 1;
    text(title, {cx, y + 12 + off, cw - control_w - 24, 24}, F_TITLE, a ? col::alpha(col::on_surface, 0.38f) : col::on_surface);
    text(sub, {cx, y + 36 + off, cw - control_w - 24, 22}, F_BODY_SMALL, a ? col::alpha(col::on_surface_variant, 0.38f) : col::on_surface_variant);
    if (i > 0) line(cx, y + 0.5f, cx + cw, y + 0.5f, col::outline_variant);
    return {cx + cw - control_w, y + 12 + off, control_w, 48};
}

// ---------------------------------------------------------------- pages
// ---------------------------------------------------------------- the look: lights, cards
// the four teams' colours as the launcher draws them without a disc (seat tokens): yellow, blue, red, green
static const u32 kTeam[] = {0xFFEBC248, 0xFFB4C5FF, 0xFFFFB4AB, 0xFF9AD49A};

// behind every page: a green light from the top right, a teal one from the bottom
static void backdrop() {
    using namespace ui;
    glow(W - 160, 0, 520, 260, col::alpha(col::primary, 0.08f));
    glow(W - 120, H - kFooterH - 20, 520, 320, col::alpha(col::primary, 0.06f));
    glow(kNavW + 140, H - kFooterH, 440, 260, col::alpha(0xFF14B8A6, 0.06f));
}

// a card on the page: lit a little from above, with a hairline edge
static void card(Rc r, float radius = 16) {
    using namespace ui;
    gradient(r, 0xF0222F29, 0xF017211C, radius);
    stroke(r, col::alpha(0xFFFFFFFF, 0.07f), radius);
}

// ---------------------------------------------------------------- the buddies (buddies.cpp: the game's own, from the disc)
// The model comes from the disc the launcher plays (check_disc: once it is Team Buddies), read on a worker; until
// then, and without a disc, there are none. On the Play page they live a little: they breathe, their hands float,
// they blink now and then, turn to look at the mouse, hop when it comes over them (and spin when clicked), and one
// of them waves from time to time. They move only while the launcher has the focus (TIMER_BUDDIES: 15 frames a
// second as they breathe, 30 for a hop, a spin or a wave).
static std::wstring s_bud_bin, s_bud_job; // the data track file they should come from; the one the worker reads
static uint64_t s_bud_start, s_bud_job_start;
static bool s_bud_busy, s_bud_failed;     // a worker reads; the disc had no buddy to read
static bool s_bud_go;                     // app_start ran: the window is there for the worker's answer
static void buddies_worker() {
    std::string err;
    plat::post(MSG_BUDDIES_LOADED, buddies::load(s_bud_job, s_bud_job_start, err) ? 1 : 0);
}
static void buddies_start() { // a worker for the disc they should come from (one at a time: its answer starts the next)
    if (!s_bud_go || s_bud_busy || s_bud_bin.empty()) return;
    s_bud_job = s_bud_bin;
    s_bud_job_start = s_bud_start;
    s_bud_busy = plat::run_thread(buddies_worker);
}
static void buddies_want(const std::wstring& bin, uint64_t start) {
    if (bin == s_bud_bin && start == s_bud_start) return;
    s_bud_bin = bin;
    s_bud_start = start;
    s_bud_failed = false;
    buddies::drop();
    buddies_start();
}
static void buddies_loaded(bool ok) {
    s_bud_busy = false;
    if (s_bud_job != s_bud_bin || s_bud_job_start != s_bud_start) { // another disc since: that one
        buddies::take();
        buddies::drop();
        buddies_start();
        return;
    }
    if (ok) buddies::take();
    else { buddies::drop(); s_bud_failed = true; }
    plat::redraw();
}

static double s_shot_clock = -1; // test harness: the buddies' clock stands at this second
static double clock_s() { return s_shot_clock >= 0 ? s_shot_clock : plat::ticks_ms() / 1000.0; }
static uint32_t s_rand = 0x2545F491u;
static float rnd() { // 0..1, for when they blink and wave
    s_rand ^= s_rand << 13;
    s_rand ^= s_rand >> 17;
    s_rand ^= s_rand << 5;
    return (s_rand & 0xFFFFFF) / 16777216.0f;
}

struct Life {            // one buddy's moves
    double blink_at = -1, hop_at = -9, spin_at = -9;
    bool over = false;   // the mouse was over it
};
static Life s_life[8];   // 0-3 the top of the Play page, 4-7 the seats
static int s_waver = -1; // who waves (0-3), since when; the next wave
static double s_wave_at = -9, s_wave_next = 8;
static bool s_bud_moving; // a hop, a spin or a wave: the next frame soon
static int s_bud_timer;   // TIMER_BUDDIES's ms (0: off)
static const float kHop = 0.62f, kSpin = 0.8f, kWave = 1.9f; // seconds

// buddy i (t placed, its resting yaw set) as it moves now; over: where it is on the screen (the mouse's target);
// awake: it breathes, looks and hops (a seat nobody plays sleeps, its eyes shut)
static void live(int i, buddies::Thing& t, Rc over, bool awake) {
    using namespace ui;
    Life& l = s_life[i];
    const double now = clock_s();
    const float ph = i * 1.7f;
    if (l.blink_at < 0) l.blink_at = now + 0.6 + 3.0 * rnd();
    if (now >= l.blink_at + 0.14) l.blink_at = now + 2.5 + 3.5 * rnd(); // every 2.5 to 6 seconds
    t.blink = !awake || (now >= l.blink_at && now < l.blink_at + 0.14);
    if (awake) { // breathing, the hands floating
        t.hands = 14 * (float)std::sin(now * 2.1 + ph);
        t.squash = 0.012f * (float)std::sin(now * 2.1 + ph + 1.2);
    }
    // the mouse over the window: they turn to it; else their resting yaw; a slow sway
    float look = t.yaw;
    if (awake && in.mx >= 0 && !popup_open()) look = std::clamp((in.mx - (over.x + over.w / 2)) / 260.0f, -1.0f, 1.0f) * 0.75f;
    t.yaw = anim(ID_BUDDY_LOOK + i, look, 5) + (awake ? 0.08f * (float)std::sin(now * 0.6 + ph) : 0.0f);
    const bool on = awake && hovered(over);
    if (on && !l.over && now - l.hop_at > kHop) l.hop_at = now; // the mouse came over it
    l.over = on;
    if (awake && clicked(ID_BUDDY + i, over)) { l.hop_at = now; l.spin_at = now; }
    const float hp = (float)((now - l.hop_at) / kHop), pi = 3.14159265f;
    if (hp >= 0 && hp < 1) {
        if (hp < 0.15f) t.squash += 0.12f * std::sin(hp / 0.15f * pi); // a crouch
        else if (hp < 0.85f) {                                          // up and down, stretched
            const float a = std::sin((hp - 0.15f) / 0.7f * pi);
            t.y += 170 * a;
            t.squash -= 0.07f * a;
            t.shadow *= 1 - 0.5f * a;
        } else t.squash += 0.1f * std::sin((hp - 0.85f) / 0.15f * pi); // landing
        s_bud_moving = true;
    }
    const float sp = (float)((now - l.spin_at) / kSpin);
    if (sp >= 0 && sp < 1) { t.yaw += 2 * pi * sp * sp * (3 - 2 * sp); s_bud_moving = true; }
    if (s_waver == i) {
        const float w = (float)((now - s_wave_at) / kWave);
        if (w >= 0 && w < 1) {
            const float e = std::min({1.0f, w / 0.18f, (1 - w) / 0.2f});
            t.wave = e;
            t.wiggle = 0.35f * e * (float)std::sin((now - s_wave_at) * 11);
            s_bud_moving = true;
        }
    }
}

// the top of the Play page, under its headline: green light over the page's black, a halftone that thins out
// downwards, and the four teams around a stack of the game's crates on the right (with a disc: the place is kept
// while the buddies are read). Returns where that group starts (W - 48 without one).
static float hero() {
    using namespace ui;
    const Rc h = {kNavW, 0, W - kNavW, 184};
    gradient(h, col::alpha(col::primary_container, 0.6f), col::alpha(col::primary_container, 0.0f), 0, 90);
    push_clip(h);
    for (float y = h.y + 7; y < h.b(); y += 14) // the halftone: big dots at the top right, none at the bottom left
        for (float x = h.x + 7; x < h.r(); x += 14) {
            const float rad = 1.9f * (1 - (y - h.y) / h.h) * (0.25f + 0.75f * (x - h.x) / h.w);
            if (rad > 0.35f) circle(x, y, rad, col::alpha(col::primary, 0.14f));
        }
    pop_clip();
    const float fade = anim(ID_BUDDY_FADE, buddies::ready() ? 1.0f : 0.0f, 5); // they come in softly
    if (!buddies::ready() && (s_disc.state != 1 || s_bud_failed)) return W - 48;
    // the scene, in the model's units (a buddy is 500 tall, a crate 400): two crates with one on top and yellow on
    // it, blue and green on the left, red on the right; the ground 18 above the bottom
    buddies::View v;
    v.scale = 0.105f;
    v.pitch = 0.22f;
    v.left = -1580;
    v.bottom = -18 / v.scale;
    const Rc r = {W - 40 - 2560 * v.scale, 0, 2560 * v.scale, h.b()};
    const float gx = r.x + 8;
    if (!buddies::ready()) return gx;
    glow(r.x + 1580 * v.scale, h.b() - 78, 190, 118, col::alpha(col::primary, 0.2f * fade));
    std::vector<buddies::Thing> s(7);
    const float crates[3][3] = {{-205, 0, 0}, {205, 0, 0}, {0, 400, -10}};
    for (int i = 0; i < 3; i++) {
        s[i].kind = 1;
        s[i].x = crates[i][0];
        s[i].y = s[i].ground = crates[i][1];
        s[i].z = crates[i][2];
        s[i].shadow = i < 2 ? 0.55f : 0.45f;
    }
    static const struct { int team; float x, y, z, yaw; } kBud[4] = {
        {buddies::YELLOW, 0, 800, 0, -0.25f}, {buddies::BLUE, -690, 0, 120, -0.1f},
        {buddies::GREEN, -1230, 0, 30, 0.25f}, {buddies::RED, 700, 0, 110, -0.45f}};
    const double now = clock_s();
    if (s_shot_clock < 0 && now >= s_wave_next) { // somebody waves now and then
        s_waver = (int)(rnd() * 4) & 3;
        s_wave_at = now;
        s_wave_next = now + 12 + 14 * rnd();
    }
    for (int i = 0; i < 4; i++) {
        buddies::Thing& t = s[3 + i];
        t.team = kBud[i].team;
        t.x = kBud[i].x;
        t.y = t.ground = kBud[i].y;
        t.z = kBud[i].z;
        t.yaw = kBud[i].yaw;
        live(i, t, buddies::bounds(r, v, t), true);
    }
    buddies::draw(0, r, v, s, fade);
    return gx;
}

// seat i of the Play page's card: its buddy stands with its feet at (cx, ground). on: somebody plays there (k: the
// hop it joins with); else it sleeps, grey and faint (locked: fainter, the seat needs the multitap first). Without
// a disc: a token in the team's colour.
static void seat(int i, float cx, float ground, bool on, bool locked, float k) {
    using namespace ui;
    if (!buddies::ready()) {
        if (on) {
            glow(cx, ground - 26, 30, 30, col::alpha(kTeam[i], 0.25f));
            circle(cx, ground - 26, 17, kTeam[i]);
        } else stroke({cx - 17, ground - 43, 34, 34}, col::alpha(col::outline, locked ? 0.35f : 0.8f), 17, 1.5f);
        return;
    }
    static const int kSeatTeam[4] = {buddies::YELLOW, buddies::BLUE, buddies::RED, buddies::GREEN};
    buddies::View v;
    v.scale = 0.1f;
    v.pitch = 0.16f;
    v.left = -340;
    v.bottom = -4 / v.scale;
    const Rc r = {cx - 34, ground - 84, 68, 88};
    buddies::Thing t;
    t.team = on ? kSeatTeam[i] : buddies::GREY;
    t.yaw = -0.3f;
    t.shadow = on ? 0.6f : 0.3f;
    live(4 + i, t, buddies::bounds(r, v, t), on);
    if (on) t.y += 800 * k * (1 - k); // joining: a hop
    buddies::draw(1 + i, r, v, {t}, on ? 1.0f : locked ? 0.3f : 0.55f);
}

// time played (the launcher counts it, play_time in the ini), and when last
static void play_time(float x, float y) {
    using namespace ui;
    if (g_settings.play_seconds <= 0 && g_settings.last_played <= 0) return;
    const bool de = lang::de();
    const long long m = g_settings.play_seconds / 60, hh = m / 60;
    wchar_t buf[96];
    if (m < 1) swprintf(buf, 96, de ? L"Unter einer Minute gespielt" : L"Under a minute played");
    else if (hh == 0) swprintf(buf, 96, de ? L"%lld Min. gespielt" : L"%lld min played", m);
    else swprintf(buf, 96, de ? L"%lld Std. %lld Min. gespielt" : L"%lld h %lld min played", hh, m % 60);
    std::wstring s = buf;
    if (g_settings.last_played > 0) s += (de ? L" \u00B7 zuletzt " : L" \u00B7 last played ") + ago(g_settings.last_played);
    const float tw = text_width(s, F_LABEL_SMALL);
    const Rc chip = {x, y, tw + 44, 28};
    fill(chip, col::alpha(col::primary, 0.12f), 14);
    stroke(chip, col::alpha(col::primary, 0.3f), 14);
    icon(ic::game, {chip.x + 10, chip.y, 18, chip.h}, col::primary);
    text(s, {chip.x + 34, chip.y, tw + 4, chip.h}, F_LABEL_SMALL, col::on_primary_container);
}

// s wrapped into r; what does not fit is cut at a word and ends in an ellipsis
static void text_fit(std::wstring s, Rc r, Font f, u32 c) {
    using namespace ui;
    if (text_height(s, f, r.w) > r.h + 1) {
        const std::wstring dots = L"\u2026";
        while (!s.empty() && text_height(s + dots, f, r.w) > r.h + 1) {
            const size_t sp = s.find_last_of(L' ');
            s.erase(sp == std::wstring::npos ? 0 : sp);
        }
        s += dots;
    }
    text(s, r, f, c, A_LEFT, true);
}

static void keycaps(float x, float y, const std::vector<std::wstring>& keys, const std::wstring& action, float colw) {
    using namespace ui;
    float kx = x;
    for (auto& k : keys) {
        float w = std::max(28.0f, text_width(k, F_LABEL_SMALL) + 16);
        fill({kx, y + 2, w, 26}, 0xFF070C09, 6); // a key cap, standing on its side
        gradient({kx, y, w, 26}, 0xFF2B3C33, 0xFF1E2D25, 6);
        stroke({kx, y, w, 26}, col::alpha(0xFFFFFFFF, 0.09f), 6);
        text(k, {kx, y, w, 26}, F_LABEL_SMALL, col::on_surface, A_CENTER);
        kx += w + 4;
    }
    text(action, {kx + 6, y, x + colw - kx - 10, 26}, F_BODY_SMALL, col::on_surface_variant);
}

// the keys on BindAction a (the first only unless all), arrows as arrows
static std::vector<std::wstring> keys_of(int a, bool all = false) {
    std::vector<std::wstring> v;
    for (int i = 0; i < (all ? BIND_KEYS : 1); i++) {
        const int k = g_settings.bind.key[a][i];
        if (k < 0 || k >= KEY_COUNT) continue;
        const std::string n = key_info(k).name;
        v.push_back(n == "Up" ? L"↑" : n == "Down" ? L"↓" : n == "Left" ? L"←" : n == "Right" ? L"→" : plat::from_utf8(n));
    }
    return v;
}
static std::vector<std::wstring> keys_of(std::initializer_list<int> as) {
    std::vector<std::wstring> v;
    for (int a : as) for (auto& k : keys_of(a)) v.push_back(k);
    return v;
}

static void page_play() {
    using namespace ui;
    float cx = content_x(), cw = content_w();
    // the headline says where things stand, the line under it what to do next
    std::wstring head = L"Ready when you are.";
    std::wstring sub = L"Team Buddies (PlayStation, 2000) by Psygnosis, running natively on ";
    sub += std::wstring(plat::kSystem) + L".";
    if (s_game) {
        head = L"Game on!";
        sub = L"Team Buddies is up and running. Have fun!";
    } else if (s_disc.state == 0) {
        head = L"First, find your disc.";
        sub = L"Pick your Team Buddies .cue with Choose disc, down in the corner.";
    } else if (s_disc.state == 2) {
        head = L"Is that the right disc?"; // not recognised; Play stays on, the check may miss
        sub = L"It doesn't look like Team Buddies. Pick another disc, or hit Play to try it anyway.";
    } else if (s_disc.state != 1) {
        head = L"Can't find your disc.";
        sub = L"The disc image isn't where it used to be. Choose it again down below.";
    } else if (s_installing) {
        head = L"Installing\u2026";
        sub = L"Your disc is going into the game folder. Play is ready in a moment.";
    } else if (install_offered()) {
        sub = L"Tip: Install puts your disc into the game folder once. After that you won't need the .cue any more.";
    }
    const float gx = hero(); // the headline may reach over to the stack of crates, the line under it to the group
    text(head, {cx, 40, gx + 94 - cx, 56}, F_DISPLAY, col::on_surface);
    text(sub, {cx, 98, gx - 24 - cx, 44}, F_BODY, col::on_surface_variant, A_LEFT, true);
    play_time(cx, 148);

    // who can play on this PC right now: the keyboard is player 1 and shares it with the first controller; every
    // controller after that is the next player, up to two, or four with the multitap
    const int pads = (int)s_pads.size(), seats = g_settings.multitap ? 4 : 2, ready = std::clamp(pads, 1, seats);
    Rc pc = {cx, 196, 464, 152};
    card(pc);
    text(L"WHO'S PLAYING", {pc.x + 20, pc.y + 18, 200, 18}, F_LABEL_SMALL, col::tertiary);
    static const wchar_t* const kHowMany[] = {L"Just you so far", L"Two players in", L"Three players in",
                                              L"Full house"};
    text(kHowMany[ready - 1], {pc.x + 20, pc.y + 38, 200, 26}, F_TITLE, col::on_surface);
    std::wstring hint;
    if (g_settings.multitap)
        hint = ready == 4 ? L"Four controllers, four players. Go easy on each other."
                          : L"Multitap is on, so up to four can play. Plug in controllers to fill the seats.";
    else if (pads == 0) hint = L"The keyboard's ready. Plug a controller in whenever you like.";
    else if (pads == 1) hint = lang::de() ? s_pads[0] + L" teilt sich Spieler 1 mit der Tastatur. Ein weiterer holt Spieler 2 dazu."
                                          : s_pads[0] + L" shares player 1 with the keyboard. One more brings in player 2.";
    else if (pads == 2) hint = L"Two controllers, two players. For three or four, turn on Multitap in Settings.";
    else
        hint = std::to_wstring(pads) +
               (lang::de() ? L" Controller, aber nur zwei können spielen. Schalte Multitap in den Einstellungen ein, damit alle mitspielen."
                           : L" controllers, but only two can play. Turn on Multitap in Settings to seat everyone.");
    text_fit(hint, {pc.x + 20, pc.y + 68, 184, 72}, F_BODY_SMALL, col::on_surface_variant);
    const float bw = 42, pitch = 58, x0 = pc.r() - 28 - (3 * pitch + bw);
    for (int i = 0; i < 4; i++) {
        const bool on = i < ready, locked = i >= seats;
        const float sx = x0 + i * pitch;
        const float k = anim(ID_SEAT + i, on ? 1.0f : 0.0f, 14); // a new player hops in
        seat(i, sx + bw / 2, pc.y + 86, on, locked, k);
        const u32 ink = on ? col::on_surface : col::alpha(col::on_surface_variant, locked ? 0.38f : 0.7f);
        text(L"P" + std::to_wstring(i + 1), {sx - 10, pc.y + 94, bw + 20, 18}, F_LABEL_SMALL, ink, A_CENTER);
        // what plays there: the keyboard and the first controller for player 1, a controller for the others
        if (i == 0) {
            const float gx = sx + bw / 2 - (pads ? 20 : 9);
            icon(ic::keyboard, {gx, pc.y + 112, 18, 18}, col::on_surface_variant);
            if (pads) icon(ic::game, {gx + 22, pc.y + 112, 18, 18}, col::on_surface_variant);
        } else if (on) icon(ic::game, {sx + bw / 2 - 9, pc.y + 112, 18, 18}, col::on_surface_variant);
    }

    // what's new: the first line of the newest notes; the card opens them all
    Rc nc = {cx + 480, 196, cw - 480, 152};
    card(nc);
    state_layer(nc, ID_NEWS, col::on_surface, 16);
    std::wstring ver, news;
    for (const NoteLine& n : s_notes) {
        if (n.kind == 0) ver = n.text.substr(0, n.text.find(L' '));
        if (n.kind == 2) { news = n.text; break; }
    }
    const bool numbered = !ver.empty() && ver[0] >= L'0' && ver[0] <= L'9';
    const std::wstring over = numbered ? (lang::de() ? L"NEU IN " : L"NEW IN ") + ver : L"LATEST CHANGES";
    text(over, {nc.x + 20, nc.y + 18, nc.w - 40, 18}, F_LABEL_SMALL, col::tertiary);
    text_fit(news.empty() ? L"Nothing to report yet." : news, {nc.x + 20, nc.y + 40, nc.w - 40, 72}, F_BODY_SMALL,
             col::on_surface);
    text(L"All patch notes", {nc.x + 20, nc.y + 118, nc.w - 40, 20}, F_LABEL, col::primary);
    if (clicked(ID_NEWS, nc)) { s_page = 2; s_notes_scroll = 0; close_popup(); request_frame(); }

    // saves: the strip opens the savedata folder
    Rc sc = {cx, 360, cw, 52};
    card(sc);
    state_layer(sc, ID_SAVES, col::on_surface, 16);
    circle(sc.x + 30, sc.y + 26, 16, col::secondary_container);
    icon(ic::save, {sc.x + 14, sc.y + 10, 32, 32}, col::on_secondary_container);
    const bool de = lang::de();
    const std::wstring mv = s_save.count == 0 ? L"No saves yet"
                          : std::to_wstring(s_save.count) + (de ? (s_save.count == 1 ? L" Spielstand" : L" Spielstände")
                                                                : (s_save.count == 1 ? L" save" : L" saves"));
    const std::wstring md = s_save.count == 0 ? std::wstring(de ? L"Sie landen in savedata" : L"They'll land in savedata") + plat::kSep + s_serial
                                              : (de ? L"Zuletzt gespeichert " : L"Last saved ") + ago(s_save.newest);
    const float mw = text_width(mv, F_TITLE);
    text(mv, {sc.x + 60, sc.y, mw + 4, sc.h}, F_TITLE, col::on_surface);
    text(md, {sc.x + 74 + mw, sc.y + 1, sc.w - 74 - mw - 60 - text_width(L"Open folder", F_LABEL), sc.h}, F_BODY_SMALL, col::on_surface_variant);
    const float ow = text_width(L"Open folder", F_LABEL);
    icon(ic::folder, {sc.r() - 38 - ow, sc.y, 18, sc.h}, col::primary);
    text(L"Open folder", {sc.r() - 12 - ow, sc.y, ow + 2, sc.h}, F_LABEL, col::primary);
    if (clicked(ID_SAVES, sc)) open_saves();

    text(L"On the keyboard", {cx, 432, cw, 22}, F_LABEL, col::tertiary);
    float colw = cw / 3;
    // as teambuddies.ini has them (Settings, Buttons)
    keycaps(cx, 460, keys_of({BA_LEFT, BA_UP, BA_RIGHT, BA_DOWN}), L"D-pad", colw);
    keycaps(cx + colw, 460, keys_of(BA_CROSS), L"Cross", colw);
    keycaps(cx + 2 * colw, 460, keys_of(BA_CIRCLE), L"Circle", colw);
    keycaps(cx, 492, keys_of(BA_SQUARE), L"Square", colw);
    keycaps(cx + colw, 492, keys_of(BA_TRIANGLE), L"Triangle", colw);
    keycaps(cx + 2 * colw, 492, keys_of(BA_START), L"Start", colw);
    keycaps(cx, 524, keys_of({BA_L1, BA_R1}), L"L1 / R1", colw);
    keycaps(cx + colw, 524, keys_of({BA_L2, BA_R2}), L"L2 / R2", colw);
    keycaps(cx + 2 * colw, 524, keys_of(BA_SELECT), L"Select", colw);
}

static const struct { int w, h; } kSizes[] = {{960, 720}, {1280, 960}, {1440, 1080}, {1600, 1200}, {1920, 1440},
                                              {1280, 720}, {1600, 900}, {1920, 1080}, {2560, 1440}};

// "1920 × 1080  (16:9)": the common shapes named, within 3%
static std::wstring size_label(int w, int h) {
    static const struct { int a, b; const wchar_t* name; } shapes[] = {
        {16, 9, L"16:9"}, {16, 10, L"16:10"}, {4, 3, L"4:3"}, {5, 4, L"5:4"}, {21, 9, L"21:9"}, {32, 9, L"32:9"}};
    std::wstring s = std::to_wstring(w) + L" × " + std::to_wstring(h);
    for (const auto& k : shapes)
        if (std::abs(w * k.b - h * k.a) * 100 <= 3 * h * k.a) return s + L"  (" + k.name + L")";
    return s;
}

// the resolutions of the main monitor (where the game opens), widest first, without the desktop's own
struct ScreenModes {
    int desk_w = 0, desk_h = 0;
    std::vector<std::pair<int, int>> sizes;
};
static const ScreenModes& screen_modes() {
    static ScreenModes m;
    static bool done;
    if (done) return m;
    done = true;
    plat::screen_modes(m.desk_w, m.desk_h, m.sizes);
    std::sort(m.sizes.begin(), m.sizes.end(), [](const auto& a, const auto& b) { return a > b; }); // widest first
    return m;
}

static void reset_tab() {
    Settings d;
    Settings& s = g_settings;
    switch (s_tab) {
    case 0: s.renderer = d.renderer; s.scale = d.scale; s.anti_aliasing = d.anti_aliasing; s.frame_rate = d.frame_rate; s.true_color = d.true_color; s.texture_filter = d.texture_filter; s.hd_text = d.hd_text; break;
    case 1: s.display = d.display; s.window_w = d.window_w; s.window_h = d.window_h; s.fullscreen_w = d.fullscreen_w; s.fullscreen_h = d.fullscreen_h; s.aspect = d.aspect; s.bilinear = d.bilinear; s.widescreen = d.widescreen; s.vsync = d.vsync; s.show_fps = d.show_fps; break;
    case 2: // CPU speed and smooth sound are set in the ini only, so Reset leaves them
        s.skip_intro = d.skip_intro; s.volume = d.volume;
        s.check_updates = d.check_updates; s.discord = d.discord; s.language = d.language; lang::mode() = s.language; break;
    case 3: s.button_icons = d.button_icons; s.vibration = d.vibration; s.multitap = d.multitap; s.analog_stick = d.analog_stick; break;
    case 4:
        s.mouse = d.mouse; s.mouse_sensitivity = d.mouse_sensitivity; s.camera_angle = d.camera_angle;
        s.camera_tilt_free = d.camera_tilt_free; s.camera_stick = d.camera_stick; break;
    case 5: s.bind = d.bind; break;
    }
    save();
    static const wchar_t* names[] = {L"Graphics", L"Display", L"Game", L"Controls", L"Mouse & camera", L"Buttons"};
    if (lang::de()) snack(L"Die Einstellungen unter „" + lang::tr(names[s_tab]) + L"“ sind wieder auf Standard.");
    else snack(std::wstring(names[s_tab]) + L" settings are back to their defaults.");
}

// what the picture is shown on: the window, or the screen at the Display tab's resolution (the game works the
// multiple out again from the real window, and as it resizes)
static void picture_size(const Settings& s, int& ow, int& oh) {
    ow = s.window_w;
    oh = s.window_h;
    if (s.display == DISPLAY_FULLSCREEN && s.fullscreen_w > 0) { ow = s.fullscreen_w; oh = s.fullscreen_h; }
    else if (s.display != DISPLAY_WINDOW && screen_modes().desk_w > 0) { ow = screen_modes().desk_w; oh = screen_modes().desk_h; }
}

// "Recommended": a good picture for this machine in one click. The hardware renderer at the resolution that fills
// the window or screen, MSAA 4x (the game lowers the samples at high resolutions), xBR up to 4x and Smooth above
// (xBR gets heavy there), the monitor's frame rate with V-Sync, HD text and true color. Each stays changeable.
static void recommend() {
    Settings& s = g_settings;
    int ow, oh;
    picture_size(s, ow, oh);
    const int fill = screen_scale(s, ow, oh, false);
    const bool xbr = fill <= 4;
    s.renderer = 1;
    s.scale = SCALE_SCREEN;
    s.anti_aliasing = AA_MSAA4;
    s.texture_filter = xbr ? TEX_XBR : TEX_BILINEAR;
    s.frame_rate = FRAME_RATE_MONITOR;
    s.vsync = true;
    s.hd_text = true;
    s.true_color = true;
    save();
    if (lang::de())
        snack(L"Empfohlen: " + std::to_wstring(fill) + L"x, MSAA 4x, Texturen " + (xbr ? L"xBR" : L"weich") + L", " +
              std::to_wstring(monitor_hz()) + L" fps mit V-Sync.");
    else
        snack(L"Recommended: " + std::to_wstring(fill) + L"x, MSAA 4x, " + (xbr ? L"xBR" : L"Smooth") + L" textures, " +
              std::to_wstring(monitor_hz()) + L" fps with V-Sync.");
}

// ---------------------------------------------------------------- settings: the Buttons tab
static int s_bind_dev;            // what the Buttons tab shows: 0 = the keyboard's keys, 1 = the controller's buttons,
                                  // 2 = the mouse's
static int s_cap_action = -1;     // the key slot waiting for its key (action, slot); -1 = none
static int s_cap_slot;

static std::wstring key_wname(int k) { return k >= 0 && k < KEY_COUNT ? lang::tr(plat::from_utf8(key_info(k).name)) : L""; }
static std::wstring act_name(int a) { return lang::tr(bind_action(a).name); }

static void compact_keys(int a) { // an emptied first slot takes the second's key
    int* k = g_settings.bind.key[a];
    if (k[0] < 0 && k[1] >= 0) { k[0] = k[1]; k[1] = -1; }
}

// key k onto slot i of action a. A button that had it gets a's old key there instead (a swap), so no button loses
// its key without the snackbar saying so. Fast-forward (not on the tab, only in the ini) just lets it go.
static void bind_key(int a, int i, int k) {
    Bindings& b = g_settings.bind;
    const int old = b.key[a][i];
    const bool de = lang::de();
    std::wstring msg = de ? key_wname(k) + L" ist jetzt " + act_name(a) : key_wname(k) + L" is " + act_name(a) + L" now";
    for (int o = 0; o < BA_COUNT; o++)
        for (int j = 0; j < BIND_KEYS; j++)
            if (o != a && b.key[o][j] == k) {
                b.key[o][j] = o == BA_FAST ? -1 : old;
                compact_keys(o);
                if (o == BA_FAST) msg += L"; " + key_wname(k) + (de ? L" spult nicht mehr vor" : L" no longer fast-forwards");
                else msg += old >= 0 ? L"; " + key_wname(old) + (de ? L" ist " : L" is ") + act_name(o)
                          : b.key[o][0] < 0 ? L"; " + act_name(o) + (de ? L" hat keine Taste" : L" has no key") : L"";
            }
    b.key[a][i] = k;
    compact_keys(a);
    save();
    snack(msg + L".");
}

static void bind_pad(int a, int p) {
    Bindings& b = g_settings.bind;
    const int old = b.pad[a];
    const bool de = lang::de();
    std::wstring msg = p < 0 ? act_name(a) + (de ? L" hat jetzt keine Controller-Taste" : L" has no controller button now")
                     : de ? lang::tr(pad_info(p).name) + std::wstring(L" ist jetzt ") + act_name(a)
                          : pad_info(p).name + std::wstring(L" is ") + act_name(a) + L" now";
    for (int o = 0; o < BA_COUNT && p >= 0; o++)
        if (o != a && b.pad[o] == p) {
            b.pad[o] = o == BA_FAST ? -1 : old;
            if (o != BA_FAST) msg += old >= 0 ? L"; " + lang::tr(pad_info(old).name) + (de ? L" ist " : L" is ") + act_name(o)
                                              : L"; " + act_name(o) + (de ? L" hat keine" : L" has none");
        }
    b.pad[a] = p;
    save();
    snack(msg + L".");
}

bool app_key_capture(int key, bool escape) {
    if (s_cap_action < 0) return false;
    const int a = s_cap_action, i = s_cap_slot;
    if (escape) s_cap_action = -1;
    else if (key < 0) snack(L"That key stays the game's own (Esc, F1 to F12). Press another, or Esc to keep the old one.");
    else {
        s_cap_action = -1;
        if (g_settings.bind.key[a][i] != key && g_settings.bind.key[a][1 - i] != key) bind_key(a, i, key);
    }
    plat::redraw();
    return true;
}

// the PlayStation button's own mark, small, centred on x, y
static void ps_mark(int a, float x, float y) {
    using namespace ui;
    const u32 blue = 0xFF8FB8F0, red = 0xFFF0908C, pink = 0xFFE7A0DA, green = 0xFF7FD4B0, grey = col::on_surface_variant;
    switch (a) {
    case BA_UP: case BA_DOWN: case BA_LEFT: case BA_RIGHT: { // an arrow: shaft and head along (dx, dy)
        static const float dir[4][2] = {{0, -1}, {0, 1}, {-1, 0}, {1, 0}};
        const float dx = dir[a][0], dy = dir[a][1], tx = x + dx * 7, ty = y + dy * 7;
        line(x - dx * 7, y - dy * 7, tx, ty, grey, 2);
        line(tx, ty, tx - dx * 5 - dy * 5, ty - dy * 5 - dx * 5, grey, 2);
        line(tx, ty, tx - dx * 5 + dy * 5, ty - dy * 5 + dx * 5, grey, 2);
        break;
    }
    case BA_CROSS: line(x - 6, y - 6, x + 6, y + 6, blue, 2); line(x - 6, y + 6, x + 6, y - 6, blue, 2); break;
    case BA_CIRCLE: stroke({x - 7, y - 7, 14, 14}, red, 7, 2); break;
    case BA_SQUARE: stroke({x - 6, y - 6, 12, 12}, pink, 1, 2); break;
    case BA_TRIANGLE: line(x - 7, y + 5, x, y - 7, green, 2); line(x, y - 7, x + 7, y + 5, green, 2); line(x + 7, y + 5, x - 7, y + 5, green, 2); break;
    case BA_START: line(x - 5, y - 6, x + 6, y, grey, 2); line(x + 6, y, x - 5, y + 6, grey, 2); line(x - 5, y + 6, x - 5, y - 6, grey, 2); break;
    case BA_SELECT: stroke({x - 8, y - 3, 16, 6}, grey, 3, 2); break;
    case BA_FAST: for (float d : {-6.0f, 1.0f}) { line(x + d, y - 6, x + d + 6, y, grey, 2); line(x + d + 6, y, x + d, y + 6, grey, 2); } break;
    case BA_CAM_UP: case BA_CAM_DOWN: case BA_CAM_LEFT: case BA_CAM_RIGHT: { // a camera: body, lens, and which way
        stroke({x - 9, y - 6, 14, 12}, grey, 2, 1.5f);
        line(x + 5, y - 2, x + 10, y - 5, grey, 1.5f);
        line(x + 5, y + 2, x + 10, y + 5, grey, 1.5f);
        line(x + 10, y - 5, x + 10, y + 5, grey, 1.5f);
        static const float dir[4][2] = {{0, -1}, {0, 1}, {-1, 0}, {1, 0}};
        const float dx = dir[a - BA_CAM_UP][0], dy = dir[a - BA_CAM_UP][1], tx = x - 2 + dx * 3, ty = y + dy * 3;
        line(tx, ty, tx - dx * 3 - dy * 3, ty - dy * 3 - dx * 3, grey, 1.5f);
        line(tx, ty, tx - dx * 3 + dy * 3, ty - dy * 3 + dx * 3, grey, 1.5f);
        break;
    }
    default: {
        static const wchar_t* sh[] = {L"L1", L"R1", L"L2", L"R2"};
        static const wchar_t* st[] = {L"L3", L"R3"};
        const wchar_t* t = a >= BA_L1 && a <= BA_R2 ? sh[a - BA_L1] : st[a - BA_L3];
        stroke({x - 12, y - 9, 24, 18}, grey, 5, 1);
        text(t, {x - 12, y - 9, 24, 18}, F_LABEL_SMALL, grey, A_CENTER);
    }
    }
}

// a key slot: an M3 input chip with the key and a clear button, "Add key" when empty, "Press a key" while waiting
static bool key_chip(int a, int i, Rc r) {
    using namespace ui;
    const int k = g_settings.bind.key[a][i], id = ID_BIND + a * 8 + i;
    const bool wait = s_cap_action == a && s_cap_slot == i;
    bool hit = false;
    if (wait) {
        fill(r, col::primary_container, 8);
        stroke(r, col::primary, 8, 2);
        text(L"Press a key", r.inset(10, 0), F_LABEL_SMALL, col::on_primary_container, A_CENTER);
    } else if (k >= 0) {
        stroke(r, col::outline_variant, 8, 1);
        state_layer(r, id, col::on_surface, 8);
        text(key_wname(k), {r.x + 12, r.y, r.w - 40, r.h}, F_LABEL_SMALL, col::on_surface);
    } else {
        stroke(r, col::alpha(col::outline_variant, 0.6f), 8, 1);
        state_layer(r, id, col::on_surface, 8);
        text(L"Add key", r, F_LABEL_SMALL, col::on_surface_variant, A_CENTER);
    }
    if (clicked(id, r)) {
        s_cap_action = wait ? -1 : a; // a second click: never mind
        s_cap_slot = i;
        hit = true;
        request_frame();
    }
    if (!wait && k >= 0) { // the clear button, drawn (and asked) after the chip so it takes its own clicks
        Rc x = {r.r() - 30, r.y + (r.h - 24) / 2, 24, 24};
        state_layer(x, id + 2, col::on_surface, 12);
        const float mx = x.x + 12, my = x.y + 12; // a small cross, the input chip's remove icon
        line(mx - 4.5f, my - 4.5f, mx + 4.5f, my + 4.5f, col::on_surface_variant, 1.5f);
        line(mx - 4.5f, my + 4.5f, mx + 4.5f, my - 4.5f, col::on_surface_variant, 1.5f);
        if (clicked(id + 2, x)) {
            g_settings.bind.key[a][i] = -1;
            compact_keys(a);
            save();
            snack(lang::de() ? key_wname(k) + L" ist nicht mehr " + act_name(a) + L"." : key_wname(k) + L" is off " + act_name(a) + L".");
            hit = true;
        }
    }
    return hit;
}

static void tab_buttons() {
    using namespace ui;
    const float cx = content_x(), cw = content_w();
    std::vector<std::wstring> dev = {L"Keyboard", L"Controller", L"Mouse"};
    if (segmented(ID_BIND_DEV, {cx, kRowTop + 2, segmented_width(dev), 40}, dev, s_bind_dev)) s_cap_action = -1;
    text(s_bind_dev == 0 ? L"Click a key, then press the new one. Esc keeps the old one."
         : s_bind_dev == 1 ? L"Every controller plays with these; the left stick always walks."
                           : L"For battles. In the menus a click picks, a right-click goes back.",
         {cx + segmented_width(dev) + 20, kRowTop + 2, cw - segmented_width(dev) - 20, 40}, F_BODY_SMALL, col::on_surface_variant);
    const float y0 = kRowTop + 60;
    bool hit = false;
    if (s_bind_dev == 2) { // the mouse: what each button presses
        static const wchar_t* names[MI_COUNT] = {L"Left button", L"Right button", L"Middle button", L"Back side button",
                                                 L"Forward side button", L"Wheel up", L"Wheel down"};
        const float pitch = std::min(44.0f, std::floor((H - kFooterH - 8 - y0) / MI_COUNT)), colw = std::min(cw, 520.0f);
        std::vector<std::wstring> items = {L"None"};
        for (int a = 0; a < BA_FAST; a++) items.push_back(act_name(a));
        for (int m = 0; m < MI_COUNT; m++) {
            const float y = y0 + m * pitch;
            if (m > 0) line(cx, y + 0.5f, cx + colw, y + 0.5f, col::outline_variant);
            text(names[m], {cx, y, colw - 200, pitch}, F_BODY, col::on_surface);
            int v = g_settings.bind.mouse[m] + 1;
            if (dropdown(ID_BIND_MOUSE + m, {cx + colw - 176, y + (pitch - 32) / 2, 176, 32}, items, v)) {
                g_settings.bind.mouse[m] = v - 1;
                save();
                snack(lang::de() ? lang::tr(names[m]) + L" ist jetzt " + lang::tr(items[v]) + L"."
                                 : std::wstring(names[m]) + L" is " + items[v] + L" now.");
            }
        }
        return;
    }
    // two columns: the d-pad, the face buttons, Start and Select; the shoulders, the sticks and the camera keys
    // (fast-forward: ini only)
    const float pitch = std::min(40.0f, std::floor((H - kFooterH - 8 - y0) / 10)), colw = (cw - 32) / 2;
    static const int order[2][10] = {
        {BA_UP, BA_DOWN, BA_LEFT, BA_RIGHT, BA_CROSS, BA_CIRCLE, BA_SQUARE, BA_TRIANGLE, BA_START, BA_SELECT},
        {BA_L1, BA_R1, BA_L2, BA_R2, BA_L3, BA_R3, BA_CAM_UP, BA_CAM_DOWN, BA_CAM_LEFT, BA_CAM_RIGHT}};
    for (int c = 0; c < 2; c++) {
    float namew = 0;
    for (int n = 0; n < 10; n++) namew = std::max(namew, text_width(act_name(order[c][n]), F_BODY));
    const float chipw = std::min(104.0f, std::floor((colw - 36 - namew - 12 + 8) / BIND_KEYS) - 8);
    for (int n = 0; n < 10 && order[c][n] >= 0; n++) {
        const int a = order[c][n];
        const float x = cx + c * (colw + 32), y = y0 + n * pitch;
        if (n > 0) line(x, y + 0.5f, x + colw, y + 0.5f, col::outline_variant);
        ps_mark(a, x + 14, y + pitch / 2);
        text(act_name(a), {x + 36, y, colw - 36, pitch}, F_BODY, col::on_surface);
        const float ch = 30, cy = y + (pitch - ch) / 2;
        if (s_bind_dev == 1 && a >= BA_CAM_UP) { // a controller turns the camera with its right stick
            text(a <= BA_CAM_DOWN ? L"Right stick (free tilt)" : L"Right stick", {x + colw - 176, cy, 176, ch},
                 F_BODY_SMALL, col::on_surface_variant, A_RIGHT);
        } else if (s_bind_dev == 0) {
            const float w = chipw;
            for (int i = 0; i < BIND_KEYS; i++) hit |= key_chip(a, i, {x + colw - (BIND_KEYS - i) * (w + 8) + 8, cy, w, ch});
        } else {
            // the menu in the pad's own order: face buttons, shoulders, triggers, sticks, Start, Select, d-pad, guide
            static const int menu[PI_COUNT + 1] = {-1, PI_SOUTH, PI_EAST, PI_WEST, PI_NORTH, PI_LEFT_SHOULDER,
                PI_RIGHT_SHOULDER, PI_LEFT_TRIGGER, PI_RIGHT_TRIGGER, PI_LEFT_STICK, PI_RIGHT_STICK, PI_START, PI_BACK,
                PI_DPAD_UP, PI_DPAD_DOWN, PI_DPAD_LEFT, PI_DPAD_RIGHT, PI_GUIDE};
            std::vector<std::wstring> items;
            int v = 0;
            for (int i = 0; i <= PI_COUNT; i++) {
                items.push_back(menu[i] < 0 ? L"None" : pad_info(menu[i]).name);
                if (menu[i] == g_settings.bind.pad[a]) v = i;
            }
            if (dropdown(ID_BIND + a * 8 + 4, {x + colw - 176, cy - 1, 176, ch + 2}, items, v)) bind_pad(a, menu[v]);
        }
    }
    }
    if (in.released && !hit && s_cap_action >= 0) s_cap_action = -1; // a click anywhere else: never mind
}

static void page_settings() {
    using namespace ui;
    Settings& s = g_settings;
    page_header(L"Settings", L"Changes save on their own. The game picks them up the next time it starts.");
    const float rw = text_width(L"Reset tab", F_LABEL) + 26 + 24;
    if (button_text(ID_RESET, {content_x() + content_w() - rw, 40, rw, 40}, L"Reset tab", ic::reset)) reset_tab();
    if (s_tab == 0) { // one click to a good picture for this machine
        const float w = text_width(L"Recommended", F_LABEL) + 26 + 48;
        if (button_tonal(ID_RECOMMEND, {content_x() + content_w() - rw - 8 - w, 40, w, 40}, L"Recommended", ic::check)) recommend();
    }
    // M3 primary tabs
    const wchar_t* tabs[] = {L"Graphics", L"Display", L"Game", L"Controls", L"Mouse & camera", L"Buttons"};
    float tx = content_x(), ty = kRowTop - 66;
    float xs[7];
    for (int i = 0; i < 6; i++) {
        float w = text_width(tabs[i], F_LABEL) + 32;
        xs[i] = tx;
        Rc r = {tx, ty, w, 48};
        state_layer(r, ID_TABS + i, col::on_surface, 0);
        text(tabs[i], r, F_LABEL, s_tab == i ? col::primary : col::on_surface_variant, A_CENTER);
        if (clicked(ID_TABS + i, r) && s_tab != i) { s_tab = i; close_popup(); request_frame(); }
        tx += w;
    }
    xs[6] = tx;
    line(content_x(), ty + 48.5f, content_x() + content_w(), ty + 48.5f, col::outline_variant);
    float ix = anim(ID_TABS + 8, xs[s_tab], 18), iw = anim(ID_TABS + 9, xs[s_tab + 1] - xs[s_tab], 18);
    fill({ix + 8, ty + 45, iw - 16, 3}, col::primary, 1.5f);

    bool hw = s.renderer == 1;
    s_rows = s_tab == 0 || s_tab == 1 || s_tab == 2 ? 7 : 6; // Graphics, Display and Game have 7 rows
    switch (s_tab) {
    case 0: {
        std::vector<std::wstring> ren = {L"Hardware", L"Software"};
        int v = hw ? 0 : 1;
        if (segmented(ID_RENDERER,
                      row(0, L"Renderer", L"Hardware looks sharper (uses your GPU). Software is the plain original.",
                          segmented_width(ren)),
                      ren, v)) {
            s.renderer = v == 0;
            save();
        }
        // first "screen": the multiple that fills what the picture is shown on
        const bool win = s.display == DISPLAY_WINDOW;
        int ow, oh;
        picture_size(s, ow, oh);
        const int fill = screen_scale(s, ow, oh, false);
        const bool de = lang::de();
        std::vector<std::wstring> sc = {(win ? (de ? L"Fenster · " : L"Window · ") : (de ? L"Bildschirm · " : L"Screen · ")) +
                                        std::to_wstring(ow) + L" × " + std::to_wstring(oh)};
        for (int k = 1; k <= 8; k++) sc.push_back(std::to_wstring(k) + L"x · " + std::to_wstring(320 * k) + L" × " + std::to_wstring(240 * k) + (k == 1 ? L" (Original)" : L""));
        int sv = s.scale == SCALE_SCREEN ? 0 : s.scale;
        std::wstring scsub = s.scale != SCALE_SCREEN ? L"Higher is sharper, and heavier to run (F2/F3 in game)"
                           : de ? (win ? L"Gerade genug, um das Fenster zu füllen: " : L"Gerade genug, um den Bildschirm zu füllen: ") +
                                      std::to_wstring(fill) + L"x (F2/F3 im Spiel)"
                           : (win ? L"Just enough to fill the window: " : L"Just enough to fill your screen: ") +
                                 std::to_wstring(fill) + L"x (F2/F3 in game)";
        if (dropdown(ID_SCALE, row(1, L"Resolution", scsub, 240, hw), sc, sv, hw)) { s.scale = sv == 0 ? SCALE_SCREEN : sv; save(); }
        // anti-aliasing; the game caps the samples so the multisampled VRAM stays within 512 MB
        std::vector<std::wstring> aa = {L"Off", L"FXAA", L"MSAA 2x", L"MSAA 4x", L"MSAA 8x", L"SSAA 2x", L"SSAA 4x", L"SSAA 8x"};
        int aav = std::clamp(s.anti_aliasing, 0, AA_COUNT - 1);
        int cap = 8;
        const int eff = s.scale == SCALE_SCREEN ? fill : s.scale;
        while (cap > 1 && cap * eff * eff > 256) cap /= 2;
        std::wstring capped = aa_samples(aav) > cap ? L" (" + std::to_wstring(cap) + (de ? L" Samples bei dieser Auflösung)" : L" samples at this resolution)") : L"";
        std::wstring aasub = !hw ? L"Needs the hardware renderer"
                           : aav == AA_OFF ? L"Takes the jaggies off edges (F1 in game)"
                           : aav == AA_FXAA ? L"A light blur over the whole picture. Text goes a bit soft."
                           : aa_per_sample(aav) ? L"Smooths edges and textures, the heavy one" + capped
                           : L"Smooths 3D edges, text stays sharp" + capped;
        if (dropdown(ID_AA, row(2, L"Anti-aliasing", aasub, 240, hw), aa, aav, hw)) { s.anti_aliasing = aav; save(); }
        // frame rate: the game's own, fixed rates or the monitor's; a rate typed into the ini keeps an entry
        const int mhz = monitor_hz();
        std::vector<int> rv = {0, 60, 120, 144, 165, 240};
        if (s.frame_rate > 0 && std::find(rv.begin(), rv.end(), s.frame_rate) == rv.end()) { rv.push_back(s.frame_rate); std::sort(rv.begin(), rv.end()); }
        rv.push_back(FRAME_RATE_MONITOR);
        std::vector<std::wstring> fr;
        for (int r : rv) fr.push_back(r == 0 ? L"Original" : r == FRAME_RATE_MONITOR ? L"Monitor · " + std::to_wstring(mhz) + L" Hz" : std::to_wstring(r) + L" fps");
        int fv = (int)(std::find(rv.begin(), rv.end(), s.frame_rate) - rv.begin());
        std::wstring fsub = !hw ? L"Above Original needs the hardware renderer"
                          : s.frame_rate == 0 ? L"Just as the game shipped: 30 fps in battle"
                          : settings_vsync(s) && s.frame_rate > mhz
                                ? (lang::de() ? L"V-Sync begrenzt sie auf die " + std::to_wstring(mhz) + L" Hz deines Monitors"
                                              : L"V-Sync caps it at your monitor's " + std::to_wstring(mhz) + L" Hz")
                          : L"Adds in-between frames, the game itself runs no faster (F10)";
        if (dropdown(ID_FRAMERATE, row(3, L"Frame rate", fsub, 240, hw), fr, fv, hw)) { s.frame_rate = rv[fv]; save(); }
        std::vector<std::wstring> tf = {L"Off", L"Smooth", L"xBR", L"AI"};
        int tv = std::clamp(s.texture_filter, 0, TEX_COUNT - 1);
        static const wchar_t* tf_sub[] = {L"Chunky pixels, just like the original (F7)",
                                          L"Softens the pixels, text and small sprites stay sharp (F7)",
                                          L"Redraws pixel art with clean edges. Heavy above 4x (F7)",
                                          L"A neural network repaints menus, units and the ground (F7)"};
        if (segmented(ID_TEXFILTER, row(4, L"Texture filtering", hw ? tf_sub[tv] : L"Needs the hardware renderer", segmented_width(tf), hw), tf, tv, hw)) {
            s.texture_filter = tv;
            save();
        }
        if (toggle(ID_HDTEXT,
                   row(5, L"HD text",
                       hw ? L"Crisp letters and HUD numbers, whatever the resolution" : L"Needs the hardware renderer",
                       52, hw),
                   s.hd_text, hw))
            save();
        if (toggle(ID_TRUECOLOR,
                   row(6, L"True color", L"Smoother shading, without the PlayStation's dotted pattern", 52, hw),
                   s.true_color, hw))
            save();
        break;
    }
    case 1: {
        std::vector<std::wstring> dm = {L"Window", L"Borderless", L"Fullscreen"};
#ifdef __APPLE__ // macOS keeps F11 for itself
        const wchar_t* const full_key = L"Option+Return flips it mid-game";
#else
        const wchar_t* const full_key = L"F11 or Alt+Enter flips it mid-game";
#endif
        if (segmented(ID_DISPLAY, row(0, L"Display", full_key, segmented_width(dm)), dm, s.display)) save();
        if (s.display == DISPLAY_WINDOW) {
            std::vector<std::wstring> ws;
            int wv = -1;
            for (int k = 0; k < (int)(sizeof kSizes / sizeof kSizes[0]); k++) {
                ws.push_back(size_label(kSizes[k].w, kSizes[k].h));
                if (kSizes[k].w == s.window_w && kSizes[k].h == s.window_h) wv = k;
            }
            if (wv < 0) { ws.push_back(std::to_wstring(s.window_w) + L" × " + std::to_wstring(s.window_h) + (lang::de() ? L"  (deine Größe)" : L"  (your size)")); wv = (int)ws.size() - 1; }
            if (dropdown(ID_WINSIZE, row(1, L"Window size", L"How big the game window opens", 240), ws, wv) &&
                wv < (int)(sizeof kSizes / sizeof kSizes[0])) {
                s.window_w = kSizes[wv].w;
                s.window_h = kSizes[wv].h;
                save();
            }
        } else {
            // the screen's resolution: Fullscreen switches the monitor to it, Borderless keeps the desktop's
            const ScreenModes& sm = screen_modes();
            const bool ex = s.display == DISPLAY_FULLSCREEN;
            std::vector<std::wstring> rs = {sm.desk_w > 0 ? L"Desktop · " + std::to_wstring(sm.desk_w) + L" × " + std::to_wstring(sm.desk_h) : L"Desktop"};
            std::vector<std::pair<int, int>> rv = {{0, 0}};
            for (const auto& z : sm.sizes) { rs.push_back(size_label(z.first, z.second)); rv.push_back(z); }
            int v = 0;
            if (ex && s.fullscreen_w > 0 && !(s.fullscreen_w == sm.desk_w && s.fullscreen_h == sm.desk_h)) {
                auto it = std::find(rv.begin(), rv.end(), std::make_pair(s.fullscreen_w, s.fullscreen_h));
                if (it != rv.end()) v = (int)(it - rv.begin());
                else {
                    rs.push_back(std::to_wstring(s.fullscreen_w) + L" × " + std::to_wstring(s.fullscreen_h) + (lang::de() ? L"  (nicht auf diesem Bildschirm)" : L"  (not on this screen)"));
                    rv.push_back({s.fullscreen_w, s.fullscreen_h});
                    v = (int)rv.size() - 1;
                }
            }
            const wchar_t* fssub = ex ? L"Your screen switches to this while you play"
                                      : L"Borderless keeps your desktop's. Fullscreen can change it.";
            if (dropdown(ID_FSRES, row(1, L"Screen resolution", fssub, 240, ex), rs, v, ex)) {
                s.fullscreen_w = rv[v].first;
                s.fullscreen_h = rv[v].second;
                save();
            }
        }
        std::vector<std::wstring> asp = {L"4:3", L"16:9", L"Wide", L"Stretch", L"Pixels"};
        static const wchar_t* asp_sub[] = {L"The original shape (F6 cycles in game)", L"Always 16:9",
                                           L"Your screen's shape (with Widescreen)",
                                           L"Fills the window, whatever its shape",
                                           L"Whole-number zoom, pixels all one size"};
        // the buttons' order is not the setting's: Wide and Stretch swap places
        static const int asp_mode[] = {ASPECT_4_3, ASPECT_16_9, ASPECT_WIDE, ASPECT_STRETCH, ASPECT_PIXELS};
        int av = 0;
        for (int i = 0; i < 5; i++) if (asp_mode[i] == s.aspect) av = i;
        if (segmented(ID_ASPECT, row(2, L"Aspect", asp_sub[av], segmented_width(asp)), asp, av)) { s.aspect = asp_mode[av]; save(); }
        std::vector<std::wstring> scl = {L"Sharp", L"Smooth"};
        int bv = s.bilinear ? 1 : 0;
        if (segmented(ID_SCALING,
                      row(3, L"Scaling", L"How the picture gets blown up to fit the window (F5)",
                          segmented_width(scl)),
                      scl, bv)) {
            s.bilinear = bv == 1;
            save();
        }
        if (toggle(ID_WIDESCREEN,
                   row(4, L"Widescreen",
                       L"A wider 3D view (F4). The HUD stretches and things can pop in at the edges.", 52),
                   s.widescreen))
            save();
#ifdef __APPLE__ // always on (settings_vsync): shown switched on and locked, the ini value stays as it is
        bool vs_on = true;
        toggle(ID_VSYNC, row(5, L"V-Sync", L"Always on: macOS shows every window at the monitor's rate", 52, false), vs_on, false);
#else
        if (toggle(ID_VSYNC, row(5, L"V-Sync", L"Waits for your monitor, so the picture never tears", 52), s.vsync))
            save();
#endif
        if (toggle(ID_SHOWFPS,
                   row(6, L"FPS counter",
                       L"Frames per second in the top left, next to the game's own rate (Shift+F10)", 52),
                   s.show_fps))
            save();
        break;
    }
    case 2: {
        if (!s_bundle.empty()) // a one-file build: its own disc, nothing to choose
            row(0, L"Disc image", lang::de() ? L"In dieser exe enthalten" : L"Inside this exe", 0);
        else {
            Rc dr = row(0, L"Disc image",
                        g_settings.disc.empty() ? L"Not picked yet" : plat::from_ini_path(g_settings.disc), 128);
            if (button_tonal(ID_DISC_ROW, {dr.x, dr.y + 4, dr.w, 40}, L"Choose", ic::folder)) choose_disc();
        }
        if (toggle(ID_SKIPINTRO,
                   row(1, L"Skip intro movies", L"Straight to the main menu, no logos, movies or title screen", 52),
                   s.skip_intro))
            save();
        // CPU speed (cpu_cycles_per_instruction) and smooth sound are set in the ini only
        Rc vr = row(2, L"Volume", L"Music, voices and effects. 100% is how the game shipped.", 280);
        int vol = s.volume;
        Rc track = {vr.x + 10, vr.y, vr.w - 70, vr.h};
        if (slider(ID_VOLUME, track, vol, 0, 200)) { s.volume = vol; request_frame(); }
        // stop indicator at 100%, the original loudness (hidden under the handle)
        if (std::abs(s.volume - 100) > 6) circle(track.x + track.w / 2, track.y + track.h / 2, 2, s.volume > 100 ? col::on_primary : col::primary);
        static int saved_volume = -1;
        if (!held(ID_VOLUME) && saved_volume != s.volume) { if (saved_volume >= 0) save(); saved_volume = s.volume; } // one write per drag
        text(std::to_wstring(s.volume) + L"%", {vr.r() - 48, vr.y, 48, vr.h}, F_LABEL, col::on_surface, A_RIGHT);
        if (toggle(ID_UPDATE_AUTO,
                   row(3, L"Check for updates", L"Has a look on GitHub for a new version when the launcher opens", 52),
                   s.check_updates))
            save();
        if (toggle(ID_DISCORD,
                   row(4, L"Discord status",
                       L"Shows your Discord friends you're playing, and whether it's menus or a battle", 52),
                   s.discord))
            save();
        std::vector<std::wstring> langs = {L"Auto", L"Deutsch", L"English"};
        int lv = s.language == 2 ? 1 : s.language == 1 ? 2 : 0;
        if (segmented(ID_LANGUAGE,
                      row(5, L"Language", plat::kSystem == std::wstring(L"Windows") ? L"The launcher's language. Auto follows Windows"
                                                                                  : L"The launcher's language. Auto follows the system",
                          segmented_width(langs)),
                      langs, lv)) {
            s.language = lv == 1 ? 2 : lv == 2 ? 1 : 0;
            lang::mode() = s.language;
            save();
        }
        // the cache: pictures the AI texture filter drew, kept on disk (aicache/)
        const bool aic = s_aic_bytes > 0 && !s_game;
        const std::wstring aisub = s_aic_bytes > 0
                                       ? (lang::de() ? L"Gespeicherte Bilder der KI-Texturen, damit sie sofort da sind: "
                                                     : L"Pictures saved so they show up right away: ") + mb_text(s_aic_bytes)
                                       : L"Empty for now. Pictures land here once they're drawn.";
        const float aiw = std::ceil(text_width(L"Clear cache", F_LABEL)) + 48;
        if (button_outlined(ID_AICLEAR, row(6, L"Cache", aisub, aiw), L"Clear cache", 0, aic)) aicache_clear();
        break;
    }
    case 3: {
        std::vector<std::wstring> icons = {L"Auto", L"PlayStation", L"Xbox", L"Keyboard"};
        if (segmented(ID_ICONS,
                      row(0, L"Button prompts", L"Auto goes with whatever you touched last", segmented_width(icons)),
                      icons, s.button_icons))
            save();
        if (toggle(ID_VIBRATION, row(1, L"Vibration", L"Rumble in your controller", 52), s.vibration)) save();
        if (toggle(ID_MULTITAP,
                   row(2, L"Multitap", L"Four players on one screen, a controller each (MULTI games)", 52),
                   s.multitap))
            save();
        if (toggle(ID_ANALOG,
                   row(3, L"Analog stick", L"Walk any way you like with the left stick (off: 8 directions)", 52),
                   s.analog_stick))
            save();
        break;
    }
    case 4: {
        if (toggle(ID_MOUSE,
                   row(0, L"Mouse",
                       L"Turns the camera and aims in a battle, Esc pauses. In the menus: click, right-click, wheel", 52),
                   s.mouse))
            save();
        // the two sliders: one write per drag
        auto percent_row = [&](int id, int r, const wchar_t* title, const wchar_t* sub, int& v, int lo, int hi,
                               const wchar_t* unit, bool on) {
            Rc vr = row(r, title, sub, 280, on);
            Rc track = {vr.x + 10, vr.y, vr.w - 70, vr.h};
            int x = v;
            if (slider(id, track, x, lo, hi, on)) { v = x; request_frame(); }
            static int saved[2] = {-1, -1};
            int& sv = saved[id == ID_MOUSE_SENS ? 0 : 1];
            if (!held(id) && sv != v) { if (sv >= 0) save(); sv = v; }
            text(std::to_wstring(v) + unit, {vr.r() - 48, vr.y, 48, vr.h}, F_LABEL,
                 on ? col::on_surface : col::alpha(col::on_surface, 0.38f), A_RIGHT);
        };
        percent_row(ID_MOUSE_SENS, 1, L"Mouse speed", L"How fast the camera turns as you move the mouse",
                    s.mouse_sensitivity, 10, 400, L"%", s.mouse);
        percent_row(ID_CAM_ANGLE, 2, L"Camera height",
                    L"The arrow keys up and down change it in a battle. 45\u00B0 is the original",
                    s.camera_angle, 15, 85, L"\u00B0", true);
        if (toggle(ID_CAM_TILT,
                   row(3, L"Free camera tilt",
                       L"Moving the mouse or the right stick up and down tilts the camera too (off: it stays where you set it)", 52),
                   s.camera_tilt_free))
            save();
        if (toggle(ID_CAM_STICK,
                   row(4, L"Right stick camera", L"A controller's right stick turns the camera; pushed, your buddy aims that way", 52),
                   s.camera_stick))
            save();
        break;
    }
    case 5: tab_buttons(); break;
    }
}

// a note's height in a list cw wide (the room left of its scroll bar)
static float note_h(const NoteLine& n, float cw) {
    return n.kind == 0 ? 52 : n.kind == 1 ? 34 : ui::text_height(n.text, F_BODY, n.kind == 2 ? cw - 20 : cw) + 10;
}

// notes in view, scrolled by the wheel over them (eased by anim_id), with their scroll bar: the patch notes page
// and the update pop-up. The furthest scroll, 0 if they fit.
static float notes_list(const std::vector<NoteLine>& notes, Rc view, float& scroll, int anim_id) {
    using namespace ui;
    const float cx = view.x, cw = view.w - 24;
    // measure, then draw with the scroll offset
    float total = 0;
    std::vector<float> hs(notes.size());
    for (size_t i = 0; i < notes.size(); i++) {
        hs[i] = note_h(notes[i], cw);
        total += hs[i];
    }
    float maxs = std::max(0.0f, total - view.h + 16);
    if (hovered(view)) scroll -= in.wheel * 72;
    scroll = std::clamp(scroll, 0.0f, maxs);
    float sy = anim(anim_id, scroll, 20);
    push_clip(view);
    float y = view.y - sy;
    for (size_t i = 0; i < notes.size(); i++) {
        const NoteLine& n = notes[i];
        if (y + hs[i] >= view.y && y <= view.b()) {
            if (n.kind == 0) text(n.text, {cx, y + 14, cw, 32}, F_TITLE_LARGE, col::on_surface);
            else if (n.kind == 1) text(n.text, {cx, y + 8, cw, 22}, F_LABEL, col::tertiary);
            else if (n.kind == 2) {
                circle(cx + 6, y + 11, 2.5f, col::on_surface_variant);
                text(n.text, {cx + 20, y, cw - 20, hs[i]}, F_BODY, col::on_surface, A_LEFT, true);
            } else text(n.text, {cx, y, cw, hs[i]}, F_BODY, col::on_surface_variant, A_LEFT, true);
        }
        y += hs[i];
    }
    pop_clip();
    if (maxs > 0) { // scroll position
        float th = std::max(32.0f, view.h * view.h / (total + 16));
        float ty = view.y + (view.h - th) * (sy / maxs);
        fill({view.r() - 4, ty, 4, th}, col::alpha(col::on_surface_variant, 0.38f), 2);
    }
    return maxs;
}

static void page_notes() {
    using namespace ui;
    page_header(L"Patch notes", L"Everything new or fixed in this port, newest first.");
    notes_list(s_notes, {content_x(), 132, content_w(), H - kFooterH - 132 - 8}, s_notes_scroll, ID_NAV + 30);
}

// ---------------------------------------------------------------- What's new: the patch notes once after an update
// The first start of a newer version than the one whose notes the launcher last showed (notes_seen in the ini)
// opens the notes of every version since, over the window; Got it (Enter, Esc) closes it, All patch notes goes to
// the page. Nothing in notes_seen: only when the launcher that installed this one started it (--updated), with
// this version's notes; a first start ever shows nothing, there is nothing new yet. While it is open the update
// pop-up waits.
static float s_news_scroll, s_news_page = 160;
static int s_news_versions;      // how many versions its notes cover
static Uint64 s_news_since;      // when it opened: Enter or Esc in its first half second is not taken
static std::vector<NoteLine> s_news_notes;

// version a before b ("0.0.9" < "0.0.26": by number)
static bool older(const std::wstring& a, const std::wstring& b) {
    auto nums = [](const std::wstring& s) {
        std::vector<long> v;
        for (size_t p = 0; p < s.size();) {
            v.push_back(wcstol(s.c_str() + p, nullptr, 10));
            const size_t d = s.find(L'.', p);
            if (d == std::wstring::npos) break;
            p = d + 1;
        }
        return v;
    };
    return nums(a) < nums(b);
}

// since: the version whose notes were seen last ("" = this one's only)
static void news_open(const std::wstring& since) {
    s_news_notes.clear();
    s_news_versions = 0;
    bool take = false;
    for (const NoteLine& n : s_notes) {
        if (n.kind == 0) {
            const std::wstring ver = n.text.substr(0, n.text.find(L' '));
            take = !ver.empty() && iswdigit(ver[0]) && (since.empty() ? s_news_versions == 0 : older(since, ver)) && !older(s_version, ver);
            if (take) s_news_versions++;
        }
        if (take) s_news_notes.push_back(n);
    }
    if (s_news_notes.empty()) return;
    if (s_news_versions == 1) s_news_notes.erase(s_news_notes.begin()); // the title names the version
    s_news = true;
    s_news_scroll = 0;
    s_news_since = SDL_GetTicks();
    s_cap_action = -1;
    ui::close_popup();
    plat::redraw();
}

static void news_close(bool all_notes) {
    if (SDL_GetTicks() - s_news_since < 500) return;
    s_news = false;
    if (all_notes) { s_page = 2; s_notes_scroll = 0; }
    if (s_news_then_update) { s_news_then_update = false; update_dialog_open(); }
    plat::redraw();
}

static void news_dialog() {
    using namespace ui;
    const float t = anim(ID_NEWS_DLG, s_news ? 1.0f : 0.0f, s_news ? 14.0f : 1000.0f); // fades and rises in
    if (!s_news) return;
    const bool de = lang::de();
    const float pad = 24, dw = std::min(560.0f, W - 48), nw = dw - 2 * pad;
    float total = 0;
    for (const NoteLine& n : s_news_notes) total += note_h(n, nw - 24);
    const float nh = std::min(total + 16, std::max(120.0f, H - 330));
    const float dh = pad + 24 + 16 + 30 + 8 + 20 + 16 + nh + 24 + 40 + pad;
    const Rc d = {std::round((W - dw) / 2), std::round((H - dh) / 2 + (1 - t) * 24), dw, dh};
    fill({0, 0, W, H}, col::alpha(0xFF000000, 0.32f * t)); // the scrim
    modal_drawing(true);
    fill(d, col::surface_high, 28);
    glow(d.x + d.w / 2, d.y, d.w * 0.5f, 90, col::alpha(col::primary, 0.12f));
    float y = d.y + pad;
    icon(ic::notes, {d.x, y, d.w, 24}, col::primary, F_ICON_LARGE);
    y += 24 + 16;
    text(L"What's new", {d.x + pad, y, nw, 30}, F_TITLE_LARGE, col::on_surface, A_CENTER);
    y += 30 + 8;
    const std::wstring sub = s_news_versions > 1
        ? (de ? L"Version " + s_version + L" ist da. Das hat sich seit deinem letzten Start getan:"
              : L"Version " + s_version + L" is here. This changed since you last played:")
        : (de ? L"Version " + s_version + L" ist da. Das ist neu:" : L"Version " + s_version + L" is here. This is new:");
    text(sub, {d.x + pad, y, nw, 20}, F_BODY, col::on_surface_variant, A_CENTER);
    y += 20 + 16;
    const Rc view = {d.x + pad, y, nw, nh};
    s_news_page = std::max(40.0f, nh - 40);
    if (notes_list(s_news_notes, view, s_news_scroll, ID_NEWS_LIST) > 0) { // it scrolls: dividers mark its edges
        line(view.x, view.y, view.r(), view.y, col::outline_variant);
        line(view.x, view.b(), view.r(), view.b(), col::outline_variant);
    }
    y += nh + 24;
    const std::wstring ok = L"Got it", all = L"All patch notes";
    const Rc ro = {d.r() - pad - (text_width(ok, F_LABEL) + 48), y, text_width(ok, F_LABEL) + 48, 40};
    const Rc ra = {d.x + pad - 12, y, text_width(all, F_LABEL) + 24, 40}; // a text button: its label on the edge
    int chosen = -1;
    if (button_text(ID_NEWS_ALL, ra, all)) chosen = 1;
    if (button_filled(ID_NEWS_OK, ro, ok, ic::check)) chosen = 0;
    modal_drawing(false);
    if (chosen < 0 && in.escape) chosen = 0;
    if (chosen >= 0) news_close(chosen == 1);
}

// ---------------------------------------------------------------- the update pop-up
// The check at start found a newer release: its version, its notes from GitHub (plain text: release_notes) and
// Update now / Later / Skip this version, over the window, which takes no input until it closes (but for the
// title bar's minimize and close). Keyboard: Tab and the arrows move the focus, Enter or Space choose, Up / Down /
// Page Up / Page Down scroll the notes, Esc is Later. A controller the same: d-pad, A / Cross, B / Circle.
// Update now hands over to the side bar's card, which shows the download; Later asks again the next time the
// launcher opens; Skip this version keeps its tag in the ini (update_skip): no pop-up until a newer one.
enum { DLG_SKIP, DLG_LATER, DLG_UPDATE }; // the buttons, left to right
static bool s_dlg;                  // open
static bool s_dlg_keys;             // the keyboard or a controller was used: the focus ring shows
static int s_dlg_focus = DLG_UPDATE;
static float s_dlg_scroll, s_dlg_page = 160; // the notes' offset, and a page of them (their height less a line)
static Uint64 s_dlg_since;          // when it opened: a key or click in its first half second is not taken (a
                                    // press meant for the window behind, Enter to play)
static std::vector<NoteLine> s_dlg_notes;
static std::vector<SDL_Gamepad*> s_dlg_pads;
static int s_dlg_pad_ids = -1;      // how many controllers were there at the last look
static Uint32 s_dlg_held;           // their buttons held then (a press is a button that was not)
static int s_dlg_test = -1;         // test harness (TB_UPDATE_POPUP, a test server only): the button it presses

static void update_dialog_open() {
    update_log(L"popup: shown for %ls", s_update_raw_tag.c_str());
    s_dlg = true;
    s_dlg_keys = false;
    s_dlg_focus = DLG_UPDATE;
    s_dlg_scroll = 0;
    s_dlg_since = SDL_GetTicks();
    s_dlg_notes.clear();
    parse_notes(s_update_notes, s_dlg_notes, false);
    // a first heading that only names the version ("## 0.4.0 - 2026-12-01") says what the pop-up already does
    if (!s_dlg_notes.empty() && s_dlg_notes[0].kind == 1 && !s_update_tag.empty() &&
        (s_dlg_notes[0].text.rfind(s_update_tag, 0) == 0 || s_dlg_notes[0].text.rfind(L"v" + s_update_tag, 0) == 0))
        s_dlg_notes.erase(s_dlg_notes.begin());
    s_cap_action = -1; // a key slot waiting on the Buttons tab gives way (Esc is the pop-up's)
    ui::close_popup();
    s_dlg_pad_ids = -1;
    plat::set_timer(TIMER_DLG_PAD, 50);
    plat::redraw();
}

static void dlg_close() {
    s_dlg = false;
    plat::kill_timer(TIMER_DLG_PAD);
    for (SDL_Gamepad* g : s_dlg_pads) SDL_CloseGamepad(g);
    s_dlg_pads.clear();
    plat::redraw();
}

static void dlg_choose(int which) {
    if (SDL_GetTicks() - s_dlg_since < 500) return;
    update_log(L"popup: %ls %ls", which == DLG_UPDATE ? L"update" : which == DLG_SKIP ? L"skip" : L"later", s_update_raw_tag.c_str());
    dlg_close();
    if (which == DLG_UPDATE) install_update(); // the side bar's card shows the download
    else if (which == DLG_SKIP) {
        g_settings.update_skip = plat::to_utf8(s_update_raw_tag); // valid_tag: plain ASCII, no line break
        save();
        snack(lang::de() ? L"Version " + s_update_tag + L" übersprungen. Die Seitenleiste bietet sie weiter an, falls du es dir anders überlegst."
                         : L"Skipped version " + s_update_tag + L". The side bar still has it if you change your mind.");
    }
}

// test harness: TB_UPDATE_POPUP's button, pressed once on the pop-up's timer as soon as it takes input
static void dlg_test() {
    if (!s_dlg || s_dlg_test < 0 || SDL_GetTicks() - s_dlg_since < 500) return;
    const int which = s_dlg_test;
    s_dlg_test = -1;
    update_log(L"popup: pressed by TB_UPDATE_POPUP");
    dlg_choose(which);
}

bool app_key_nav(int key) {
    if (s_news) { // What's new: the arrows and pages scroll, Enter / Space and Esc close it
        if (key == NK_UP || key == NK_DOWN) s_news_scroll += key == NK_UP ? -40.0f : 40.0f;
        else if (key == NK_PAGE_UP || key == NK_PAGE_DOWN) s_news_scroll += key == NK_PAGE_UP ? -s_news_page : s_news_page;
        else if (key == NK_CHOOSE || key == NK_BACK) news_close(false);
        plat::redraw();
        return true;
    }
    if (!s_dlg) return false;
    s_dlg_keys = true;
    if (key == NK_NEXT) s_dlg_focus = (s_dlg_focus + 1) % 3; // the focus stays in the pop-up
    else if (key == NK_PREV) s_dlg_focus = (s_dlg_focus + 2) % 3;
    else if (key == NK_LEFT) s_dlg_focus = std::max(s_dlg_focus - 1, (int)DLG_SKIP);
    else if (key == NK_RIGHT) s_dlg_focus = std::min(s_dlg_focus + 1, (int)DLG_UPDATE);
    else if (key == NK_UP || key == NK_DOWN) s_dlg_scroll += key == NK_UP ? -40.0f : 40.0f; // notes_list keeps it in range
    else if (key == NK_PAGE_UP || key == NK_PAGE_DOWN) s_dlg_scroll += key == NK_PAGE_UP ? -s_dlg_page : s_dlg_page;
    else if (key == NK_CHOOSE) dlg_choose(s_dlg_focus);
    else if (key == NK_BACK) dlg_choose(DLG_LATER);
    plat::redraw();
    return true;
}

// TIMER_DLG_PAD while it is open: the controllers' d-pad, A / Cross and B / Circle (the launcher has no other use
// for their buttons, and lets them go while the game runs)
static void dlg_pads() {
    if (!s_dlg || !SDL_WasInit(SDL_INIT_GAMEPAD)) return;
    SDL_UpdateGamepads();
    int n = 0;
    if (SDL_JoystickID* ids = SDL_GetGamepads(&n)) {
        if (n != s_dlg_pad_ids) { // at opening, or one came or went: open them (again)
            for (SDL_Gamepad* g : s_dlg_pads) SDL_CloseGamepad(g);
            s_dlg_pads.clear();
            for (int i = 0; i < n; i++)
                if (SDL_Gamepad* g = SDL_OpenGamepad(ids[i])) s_dlg_pads.push_back(g);
            s_dlg_pad_ids = n;
            s_dlg_held = ~0u; // what is held now is no press
        }
        SDL_free(ids);
    }
    static const SDL_GamepadButton kButtons[] = {SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_EAST, SDL_GAMEPAD_BUTTON_DPAD_LEFT,
                                                 SDL_GAMEPAD_BUTTON_DPAD_RIGHT, SDL_GAMEPAD_BUTTON_DPAD_UP, SDL_GAMEPAD_BUTTON_DPAD_DOWN};
    static const int kKeys[] = {NK_CHOOSE, NK_BACK, NK_LEFT, NK_RIGHT, NK_UP, NK_DOWN};
    Uint32 held = 0;
    for (SDL_Gamepad* g : s_dlg_pads)
        for (int b = 0; b < 6; b++)
            if (SDL_GetGamepadButton(g, kButtons[b])) held |= 1u << b;
    const Uint32 pressed = held & ~s_dlg_held;
    s_dlg_held = held;
    for (int b = 0; b < 6 && s_dlg; b++)
        if (pressed & (1u << b)) app_key_nav(kKeys[b]);
}

static void update_dialog() {
    using namespace ui;
    const float t = anim(ID_DLG, s_dlg ? 1.0f : 0.0f, s_dlg ? 14.0f : 1000.0f); // M3: fades and rises in
    if (!s_dlg) return;
    if (s_update != UPD_AVAILABLE) { dlg_close(); return; }
    const float pad = 24, dw = std::min(560.0f, W - 48), nw = dw - 2 * pad;
    float total = 0;
    for (const NoteLine& n : s_dlg_notes) total += note_h(n, nw - 24);
    const float nh = s_dlg_notes.empty() ? 0 : std::min(total + 16, 240.0f);
    const float dh = pad + 24 + 16 + 30 + 8 + 20 + (nh > 0 ? 16 + nh : 0) + 24 + 40 + pad;
    const Rc d = {std::round((W - dw) / 2), std::round((H - dh) / 2 + (1 - t) * 24), dw, dh};
    fill({0, 0, W, H}, col::alpha(0xFF000000, 0.32f * t)); // the scrim
    modal_drawing(true);
    fill(d, col::surface_high, 28);
    float y = d.y + pad;
    icon(ic::download, {d.x, y, d.w, 24}, col::tertiary, F_ICON_LARGE); // the side bar card's blue
    y += 24 + 16;
    text(L"Update available", {d.x + pad, y, nw, 30}, F_TITLE_LARGE, col::on_surface, A_CENTER);
    y += 30 + 8;
    text(L"v" + s_update_tag + (s_version.empty() ? L"" : (lang::de() ? L" (du hast v" : L" (you have v") + s_version + L")"), {d.x + pad, y, nw, 20}, F_BODY,
         col::on_surface_variant, A_CENTER);
    y += 20;
    if (nh > 0) {
        y += 16;
        const Rc view = {d.x + pad, y, nw, nh};
        s_dlg_page = std::max(40.0f, nh - 40);
        if (notes_list(s_dlg_notes, view, s_dlg_scroll, ID_DLG_NOTES) > 0) { // it scrolls: dividers mark its edges
            line(view.x, view.y, view.r(), view.y, col::outline_variant);
            line(view.x, view.b(), view.r(), view.b(), col::outline_variant);
        }
        y += nh;
    }
    y += 24;
    const std::wstring skip = L"Skip this version", later = L"Later", update = L"Update now";
    const Rc ru = {d.r() - pad - (text_width(update, F_LABEL) + 18 + 8 + 48), y, text_width(update, F_LABEL) + 18 + 8 + 48, 40};
    const Rc rl = {ru.x - 8 - (text_width(later, F_LABEL) + 24), y, text_width(later, F_LABEL) + 24, 40};
    const Rc rs = {d.x + pad - 12, y, text_width(skip, F_LABEL) + 24, 40}; // a text button: its label on the edge
    const Rc focus = s_dlg_focus == DLG_SKIP ? rs : s_dlg_focus == DLG_LATER ? rl : ru;
    int chosen = -1;
    if (button_text(ID_DLG_SKIP, rs, skip)) chosen = DLG_SKIP;
    if (button_text(ID_DLG_LATER, rl, later)) chosen = DLG_LATER;
    if (button_filled(ID_DLG_UPDATE, ru, update, ic::download)) chosen = DLG_UPDATE;
    if (s_dlg_keys) stroke(focus.inset(-3, -3), col::secondary, focus.h / 2 + 3, 3); // M3 focus indicator
    modal_drawing(false);
    if (chosen < 0 && in.escape) chosen = DLG_LATER;
    if (chosen >= 0) dlg_choose(chosen);
}

static void draw() {
    if (!ui::begin_frame()) return;
    ui::set_modal(s_dlg || s_news);
    s_bud_moving = false;
    lang::mode() = g_settings.language;
    backdrop();
    if (s_page != 1 || s_tab != 5) s_cap_action = -1; // the Buttons tab was left while a key slot waited
    nav();
    if (s_page == 0) page_play();
    else if (s_page == 1) page_settings();
    else page_notes();
    footer();
    update_dialog();
    news_dialog();
    // the buddies move while the launcher has the focus: their breath is slow (under a fifth of a pixel a frame at
    // 15 frames a second), a hop, a spin or a wave gets 30
    const bool idle = s_page == 0 && !s_game && buddies::ready() && plat::focused();
    const int every = !idle ? 0 : s_bud_moving ? 33 : 66;
    if (every != s_bud_timer) {
        s_bud_timer = every;
        if (every) plat::set_timer(TIMER_BUDDIES, every);
        else plat::kill_timer(TIMER_BUDDIES);
    }
    ui::modal_drawing(true); // the title bar's minimize and close work under the pop-up too
    title_bar();
    ui::modal_drawing(false);
    ui::popups();
    snackbar();
    ui::end_frame();
}

// ---------------------------------------------------------------- test harness snapshots
// TB_LAUNCHER_SHOTS=<dir>: render every page/tab (and an open menu) to PNGs, then exit
void app_shots(const std::wstring& dir) { // dir ends in the separator
    ui::W = kWinW;
    ui::H = kWinH;
    // the buddies: read from the disc here and now; their clock stands still
    s_shot_clock = 100;
    if (!s_bud_bin.empty()) {
        std::string err;
        if (buddies::load(s_bud_bin, s_bud_start, err)) buddies::take();
        else fprintf(stderr, "buddies: %s\n", err.c_str());
    }
    struct S { int page, tab; const wchar_t* name; } list[] = {
        {0, 0, L"play"}, {1, 0, L"settings_graphics"}, {1, 1, L"settings_display"}, {1, 2, L"settings_game"}, {1, 3, L"settings_controls"},
        {1, 4, L"settings_mouse"}, {1, 5, L"settings_buttons"},
        {2, 0, L"patch_notes"}};
    for (auto& s : list) {
        s_page = s.page;
        s_tab = s.tab;
        ui::snapshot(dir + L"launcher_" + s.name + L".png", draw, 2);
    }
    s_notes_scroll = 400; // the patch notes further down (snapshots step a whole second, so the scroll is there)
    ui::snapshot(dir + L"launcher_patch_notes_scrolled.png", draw, 2);
    s_notes_scroll = 0;
    { // the Play page's other faces: no disc, another game, the game running, one, three and four controllers
        const DiscInfo disc = s_disc;
        const std::vector<std::wstring> pads = s_pads;
        const bool tap = g_settings.multitap;
        s_page = 0;
        s_disc = DiscInfo();
        ui::snapshot(dir + L"launcher_play_nodisc.png", draw, 2);
        s_disc.state = 2;
        s_disc.title = L"Not Team Buddies (USA)";
        s_disc.detail = L"Other Game.cue \u00B7 the port needs SLUS-00869";
        ui::snapshot(dir + L"launcher_play_othergame.png", draw, 2);
        // Install: offered for a disc outside the game folder, then on its way in
        const std::string disc_ini = g_settings.disc;
        g_settings.disc = "C:\\Games\\Team Buddies (Europe).cue";
        s_disc.state = 1;
        s_disc.title = L"Team Buddies (Europe)";
        s_disc.detail = L"Team Buddies (Europe).cue \u00B7 SCES-01923";
        ui::snapshot(dir + L"launcher_play_install.png", draw, 2);
        s_installing = true;
        s_inst_total = 747952464;
        s_inst_done = 312475648;
        ui::snapshot(dir + L"launcher_play_installing.png", draw, 12); // the progress bar eases in
        s_installing = false;
        s_inst_done = s_inst_total = 0;
        g_settings.disc = disc_ini;
        s_disc = disc;
        s_game = true;
        ui::snapshot(dir + L"launcher_play_running.png", draw, 2);
        s_game = false;
        s_pads = {L"Xbox Wireless Controller"};
        ui::snapshot(dir + L"launcher_play_pad1.png", draw, 2);
        s_pads = {L"Xbox Wireless Controller", L"DualSense Wireless Controller", L"8BitDo Pro 2"};
        ui::snapshot(dir + L"launcher_play_pad3.png", draw, 2);
        g_settings.multitap = true;
        s_pads.push_back(L"Nintendo Switch Pro Controller");
        ui::snapshot(dir + L"launcher_play_pad4.png", draw, 2);
        g_settings.multitap = tap;
        s_pads = pads;
    }
    // the update check's answers (no network here: the states are set directly)
    s_page = 0;
    s_update_tag = L"9.9.9";
    s_update_error = L"The release's signature is not valid";
    struct U { int state, phase; const wchar_t* name; } updates[] = {
        {UPD_CHECKING, 0, L"update_checking"}, {UPD_LATEST, 0, L"update_latest"}, {UPD_FAILED, 0, L"update_failed"},
        {UPD_AVAILABLE, 0, L"update_available"}, {UPD_INSTALLING, UPH_DOWNLOAD, L"update_downloading"},
        {UPD_INSTALLING, UPH_CHECK, L"update_installing"}, {UPD_RESTARTING, 0, L"update_restarting"}, {UPD_INSTALL_FAILED, 0, L"update_install_failed"}};
    for (auto& u : updates) {
        s_update = u.state;
        s_progress.phase = u.phase;
        s_progress.done = 4404019;
        s_progress.total = 9856000;
        ui::snapshot(dir + L"launcher_" + u.name + L".png", draw, 12); // the progress bar eases in
    }
    // the pop-up: notes from a sample release (as GitHub's JSON has them), its focus ring, the notes scrolled to
    // the end, none at all
    s_update = UPD_AVAILABLE;
    s_update_raw_tag = L"v9.9.9";
    const std::string release =
        "{\"tag_name\":\"v9.9.9\",\"name\":\"Team Buddies 9.9.9\",\"body\":\"## 9.9.9 - 2026-12-01\\r\\n\\r\\n"
        "### Added\\r\\n- **Four Fords**, a new Death Match map: four islands and two streams, for 2-6 players "
        "online ([how to play](https://example.invalid/fords)).\\r\\n- Custom buttons: any key or controller "
        "button on each `PlayStation` button.\\u200b\\r\\n  The game's prompts show the keys you chose.\\r\\n"
        "- Capture with 5 or 6 players online.<br>\\r\\n\\r\\n### Fixed\\r\\n- Online: the radar map is back, "
        "without the other players' buddies.\\r\\n- The launcher asks when a new version is out.\\r\\n"
        "- A \\\"quoted\\\" note, a backslash \\\\ and \\u00e9t\\u00e9 \\u2014 all as text.\\r\\n\\r\\n---\\r\\n"
        "\\r\\n> Thanks to everyone who tested the online party screens.\\r\\n\"}";
    s_update_notes = plat::from_utf8(upd::release_notes(release, 4096));
    update_dialog_open();
    ui::snapshot(dir + L"launcher_update_dialog.png", draw, 3);
    s_dlg_keys = true;
    s_dlg_focus = DLG_LATER;
    ui::snapshot(dir + L"launcher_update_dialog_focus.png", draw, 3);
    s_dlg_keys = false;
    s_dlg_focus = DLG_UPDATE;
    s_dlg_scroll = 10000;
    ui::snapshot(dir + L"launcher_update_dialog_scrolled.png", draw, 3);
    s_update_notes.clear();
    update_dialog_open();
    ui::snapshot(dir + L"launcher_update_dialog_plain.png", draw, 3);
    dlg_close();
    s_update_raw_tag.clear();
    s_update_notes.clear();
    s_update = UPD_IDLE;
    // TB_UPDATE_LIVE: also ask GitHub for real (the same request the launcher makes when it opens)
    if (getenv("TB_UPDATE_LIVE")) {
        update_checked(run_check()); // on this thread: the answer goes straight in
        ui::snapshot(dir + L"launcher_update_live.png", draw, 2);
    }
    // Display set to Fullscreen: the screen's resolutions
    s_page = 1;
    s_tab = 1;
    const int display = g_settings.display;
    g_settings.display = DISPLAY_FULLSCREEN;
    ui::close_popup();
    ui::snapshot(dir + L"launcher_settings_display_fullscreen.png", draw, 2);
    // Resolution set to the screen's (Display still Fullscreen)
    const int scale = g_settings.scale;
    g_settings.scale = SCALE_SCREEN;
    s_tab = 0;
    ui::snapshot(dir + L"launcher_settings_graphics_screen.png", draw, 2);
    // the menus open: press and release on the field, then draw the menu
    static int step, menu_id;
    struct M { int tab, id; const wchar_t* name; bool screen; } menus[] = {
        {0, ID_SCALE, L"menu"}, {0, ID_AA, L"menu_aa"}, {0, ID_FRAMERATE, L"menu_framerate"}, {1, ID_FSRES, L"menu_screen_res"},
        {0, ID_SCALE, L"menu_scale_screen", true}};
    for (auto& m : menus) {
        ui::close_popup();
        g_settings.scale = m.screen ? SCALE_SCREEN : scale;
        s_tab = m.tab;
        step = 0;
        menu_id = m.id;
        ui::snapshot(dir + L"launcher_" + m.name + L".png", [] {
            Rc r = ui::last_rect(menu_id);
            ui::in.mx = r.x + r.w / 2;
            ui::in.my = r.y + r.h / 2;
            ui::in.pressed = step == 1;
            ui::in.down = step == 1;
            ui::in.released = step == 2;
            step++;
            draw();
        }, 4);
    }
    g_settings.scale = scale;
    g_settings.display = display;
    // the Buttons tab: a key slot waiting for its key, then the controller's side with a menu open
    ui::close_popup();
    s_page = 1;
    s_tab = 5;
    s_bind_dev = 0;
    s_cap_action = BA_CIRCLE;
    s_cap_slot = 1;
    ui::snapshot(dir + L"launcher_settings_buttons_wait.png", draw, 2);
    s_cap_action = -1;
    s_bind_dev = 1;
    ui::snapshot(dir + L"launcher_settings_buttons_pad.png", draw, 2);
    step = 0;
    menu_id = ID_BIND + BA_START * 8 + 4;
    ui::snapshot(dir + L"launcher_settings_buttons_pad_menu.png", [] {
        Rc r = ui::last_rect(menu_id);
        ui::in.mx = r.x + r.w / 2;
        ui::in.my = r.y + r.h / 2;
        ui::in.pressed = step == 1;
        ui::in.down = step == 1;
        ui::in.released = step == 2;
        step++;
        draw();
    }, 4);
    ui::close_popup();
    s_bind_dev = 2;
    ui::snapshot(dir + L"launcher_settings_buttons_mouse.png", draw, 2);
    s_bind_dev = 0;
    // the buddies moving: blue in the air, yellow turning round, red waving; then the time played
    s_page = 0;
    s_life[1].hop_at = s_shot_clock - kHop * 0.5;
    s_life[0].spin_at = s_shot_clock - kSpin * 0.4;
    s_waver = 3;
    s_wave_at = s_shot_clock - 0.5;
    ui::snapshot(dir + L"launcher_play_buddies.png", draw, 2);
    s_life[1].hop_at = s_life[0].spin_at = -9;
    s_waver = -1;
    const long long secs = g_settings.play_seconds, last = g_settings.last_played;
    g_settings.play_seconds = 12 * 3600 + 34 * 60;
    g_settings.last_played = plat::now_seconds() - 2 * 86400 - 600;
    ui::snapshot(dir + L"launcher_play_time.png", draw, 2);
    g_settings.play_seconds = secs;
    g_settings.last_played = last;
    // What's new: since an older version (several), and this version's only
    news_open(L"0.0.24");
    ui::snapshot(dir + L"launcher_whats_new.png", draw, 3);
    s_news = false;
    news_open(L"");
    ui::snapshot(dir + L"launcher_whats_new_one.png", draw, 3);
    s_news = false;
    // no disc: no buddies, seat tokens
    buddies::drop();
    s_disc = DiscInfo();
    ui::snapshot(dir + L"launcher_play_nobuddies.png", draw, 2);
}

// ---------------------------------------------------------------- the platform layer's calls
static std::wstring folder(std::wstring d) {
    while (d.size() > 1 && (d.back() == L'/' || d.back() == L'\\')) d.pop_back();
    return d + plat::kSep;
}

void app_init(const AppStart& st) {
    s_dir = st.dir;
    s_bundle = st.bundle;
    s_ini = st.ini;
    s_save_root = st.card_dir.empty() ? s_dir + L"savedata" + plat::kSep : folder(st.card_dir);
    s_saves = s_save_root + s_serial + plat::kSep;
    s_legacy = st.card_dir.empty() ? s_dir + L"memcards" + plat::kSep : folder(st.card_dir);
    s_cleanup_tries = st.updated ? 8 : 0;
    settings_load(s_ini);
    if (!s_bundle.empty()) { // a one-file build: its own disc, wherever the file is now
        std::string a;
        if (plat::to_ini_path(s_bundle, a) && g_settings.disc != a) { g_settings.disc = a; save(); }
    }
    load_notes();
    // test harness: pretend to be another version; install what the check finds, then close
    if (const char* v = getenv("TB_UPDATE_VERSION")) s_version = plat::from_utf8(v);
    s_update_auto = getenv("TB_UPDATE_AUTO") != nullptr;
    // test harness: TB_UPDATE_POPUP=update|later|skip answers the pop-up once; only against a test server
    // (TB_UPDATE_SERVER=http://127.0.0.1:<port>, the update code's rule), so a real check never acts on it
    if (const char* p = getenv("TB_UPDATE_POPUP")) {
        const char* srv = getenv("TB_UPDATE_SERVER");
        const std::string pre = "http://127.0.0.1:";
        const int port = srv && std::string(srv).rfind(pre, 0) == 0 ? atoi(srv + pre.size()) : 0;
        const std::string v = p;
        const int which = v == "update" ? DLG_UPDATE : v == "later" ? DLG_LATER : v == "skip" ? DLG_SKIP : -1;
        if (port > 0 && port <= 65535 && which >= 0) s_dlg_test = which;
        else update_log(L"popup: TB_UPDATE_POPUP ignored (update, later or skip, with TB_UPDATE_SERVER)");
    }
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    SDL_InitSubSystem(SDL_INIT_GAMEPAD);
    refresh_all();
}

void app_start() {
    const bool updated = s_cleanup_tries > 0; // started by the launcher that installed this one
    s_bud_go = true; // app_init found the disc before the window was there
    buddies_start();
    plat::set_timer(TIMER_POLL, 1500); // controllers and memory cards (and the files an update left)
    if (s_cleanup_tries) { // started by the launcher that installed this one
        update_log(L"started after the update: %ls", s_version.c_str());
        snack((lang::de() ? L"Auf Version " + s_version + L" aktualisiert." : L"Updated to version " + s_version + L"."));
        cleanup_tick();
    } else {
        update_cleanup(s_dir); // what an interrupted install left
        if (g_settings.check_updates || s_update_auto) check_updates(true);
    }
    install_cleanup(); // what a disc copy cut short left
    // What's new: once for each newer version (notes_seen), and after an update from a launcher before it
    if (!s_version.empty() && iswdigit(s_version[0])) {
        const std::wstring seen = plat::from_utf8(g_settings.notes_seen);
        if (seen.empty() ? updated : older(seen, s_version)) news_open(seen);
        if (g_settings.notes_seen != plat::to_utf8(s_version)) {
            g_settings.notes_seen = plat::to_utf8(s_version);
            save();
        }
    }
    // test harness: TB_DISC_INSTALL installs the disc set in the ini, then closes (TB_DISC_COPY: a copy even on the
    // same drive)
    if (getenv("TB_DISC_INSTALL")) {
        install_start();
        if (!s_installing) plat::close();
    }
}

void app_draw() { draw(); }

void app_timer(int id) {
    if (id == TIMER_DLG_PAD) { dlg_test(); dlg_pads(); return; } // draws only on a press
    if (id == TIMER_BUDDIES && !plat::focused()) { // they rest while the launcher is in the background
        plat::kill_timer(TIMER_BUDDIES);
        s_bud_timer = 0;
        return;
    }
    if (id == TIMER_POLL) { check_pads(); check_saves(); cleanup_tick(); }
    if (id == TIMER_SNACK) plat::kill_timer(TIMER_SNACK); // the snackbar's time is up: draw it away
    plat::redraw();
}

void app_message(int msg, int arg) {
    if (msg == MSG_GAME_EXITED) game_exited(arg);
    else if (msg == MSG_UPDATE_CHECKED) update_checked(arg);
    else if (msg == MSG_UPDATE_INSTALLED) update_installed(arg != 0);
    else if (msg == MSG_DISC_INSTALLED) install_done(arg != 0);
    else if (msg == MSG_BUDDIES_LOADED) buddies_loaded(arg != 0);
}

void app_activated() {
    check_disc();
    aicache_scan();
    plat::redraw();
}

void app_key_enter() {
    if (s_news) { news_close(false); return; }
    if (s_dlg) { app_key_nav(NK_CHOOSE); return; } // the update pop-up's focused button
    if (!ui::popup_open() && (s_disc.state == 1 || s_disc.state == 2)) play(); // play() refuses during an update
}

// not while files are being swapped (a second or so). Closing claims the gate, so an install that reaches the
// swap afterwards stops instead of being cut off inside it.
bool app_can_close() {
    int gate = UPG_IDLE;
    return s_progress.gate.compare_exchange_strong(gate, UPG_CLOSING) || gate == UPG_CLOSING;
}

void app_shutdown() { SDL_Quit(); }
