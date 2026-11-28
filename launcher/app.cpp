// app.cpp - the launcher: settings for teambuddies.ini, disc choice, patch notes, updates and Play. Shared by
// Windows and Linux; the window, files and processes come from the platform layer (plat.h).
// The launcher only edits the ini (atomically, through runtime/settings.cpp) and starts the game; it hides while
// the game runs and comes back, re-reading the ini, when the game exits.
#include "plat.h"
#include "ui.h"
#include "settings.h"
#include "update.h"
#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <cwctype>

static const float kWinW = 1040, kWinH = 680;  // DIPs
static const float kNavW = 248, kFooterH = 80;
enum { TIMER_POLL = 1, TIMER_SNACK, TIMER_PROGRESS };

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
static std::wstring ago(long long t) {
    long long s = std::max(0LL, plat::now_seconds() - t);
    wchar_t buf[64];
    if (s < 90) return L"just now";
    if (s < 120) return L"a minute ago";
    if (s < 3600) swprintf(buf, 64, L"%lld minutes ago", s / 60);
    else if (s < 2 * 3600) return L"an hour ago";
    else if (s < 86400) swprintf(buf, 64, L"%lld hours ago", s / 3600);
    else if (s < 2 * 86400) return L"yesterday";
    else if (s < 30 * 86400) swprintf(buf, 64, L"%lld days ago", s / 86400);
    else {
        time_t tt = (time_t)t;
        struct tm lt = {};
#ifdef _WIN32
        localtime_s(&lt, &tt);
#else
        localtime_r(&tt, &lt);
#endif
        static const wchar_t* mon[] = {L"Jan", L"Feb", L"Mar", L"Apr", L"May", L"Jun", L"Jul", L"Aug", L"Sep", L"Oct", L"Nov", L"Dec"};
        swprintf(buf, 64, L"on %d %ls %d", lt.tm_mday, mon[lt.tm_mon % 12], lt.tm_year + 1900);
    }
    return buf;
}

// ---------------------------------------------------------------- app state
static std::wstring s_dir;         // folder of the launcher (and the game)
static std::string s_ini;          // teambuddies.ini (TB_INI overrides, like the game)
static std::wstring s_saves;       // savedata/SLUS-00869 (TB_CARD_DIR overrides the savedata root, like the game)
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

// .cue -> first FILE's .bin; Team Buddies (USA) has SLUS_008.69 in SYSTEM.CNF near the start of the data track.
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
    if (g_settings.disc.empty()) return;
    if (!fa.exists || fa.dir) {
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
            s_disc.state = 3;
            s_disc.title = L"Track file missing";
            s_disc.detail = bin.empty() ? file_name(path) + L" lists no track file" : file_name(bin) + L" is not next to the .cue";
            return;
        }
    }
    bool found = false;
    if (FILE* f = plat::open_file(bin, "rb")) {
        static char buf[1 << 16];
        const char key[] = "SLUS_008.69";
        size_t total = 0, n;
        std::string tail;
        while (!found && total < (8u << 20) && (n = fread(buf, 1, sizeof buf, f)) > 0) {
            std::string chunk = tail + std::string(buf, n);
            found = chunk.find(key) != std::string::npos;
            tail = chunk.substr(chunk.size() > 16 ? chunk.size() - 16 : 0);
            total += n;
        }
        fclose(f);
    }
    s_disc.state = found ? 1 : 2;
    s_disc.title = found ? L"Team Buddies (USA)" : L"Not Team Buddies (USA)";
    s_disc.detail = found ? file_name(path) + L" · SLUS-00869" : file_name(path) + L" · the port needs SLUS-00869";
}

// the same search the game does: a .cue next to the launcher or up to two folders above
static void find_disc() {
    if (!g_settings.disc.empty()) return;
    std::wstring d = s_dir;
    for (int up = 0; up < 3 && !d.empty(); up++) {
        std::vector<std::wstring> cues = plat::list_files(d, L".cue");
        if (!cues.empty()) {
            std::sort(cues.begin(), cues.end());
            std::string a;
            if (plat::to_ini_path(d + cues[0], a)) { g_settings.disc = a; save(); }
            return;
        }
        if (d.size() < 2) break;
        size_t s = d.find_last_of(L"\\/", d.size() - 2);
        if (s == std::wstring::npos) break;
        d = d.substr(0, s + 1);
    }
}

// saves are one file each in savedata/SLUS-00869 (card 1) and its card2 folder; an old memcards/card1.mcd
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

static void refresh_all() {
    find_disc();
    check_disc();
    check_saves();
    check_pads();
}

static void play();
static void choose_disc() { plat::choose_disc(); }

void app_disc_chosen(const std::wstring& path) {
    std::string a;
    if (!plat::to_ini_path(path, a)) { snack(L"That folder name has characters the game can't open. Move the disc image to a plain-named folder."); return; }
    g_settings.disc = a;
    save();
    check_disc();
    if (s_disc.state == 2) snack(L"This disc image doesn't contain Team Buddies (USA). The port only runs SLUS-00869.");
    plat::redraw();
    if (s_play_after_choose && (s_disc.state == 1 || s_disc.state == 2)) { s_play_after_choose = false; play(); }
}

// ---------------------------------------------------------------- game process
static void play() {
    if (s_game) return;
    if (s_update == UPD_INSTALLING || s_update == UPD_RESTARTING) return; // the game's files may be mid-swap
    const std::wstring exe = s_dir + plat::kGameExe;
    if (!exists(exe)) { snack(std::wstring(plat::kGameExe) + L" is missing from this folder."); return; }
    if (s_disc.state == 3 || s_disc.state == 0) { s_play_after_choose = true; choose_disc(); return; }
    save();
    // let the game own the controllers while it runs
    if (SDL_WasInit(SDL_INIT_GAMEPAD)) SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
    std::wstring err;
    if (!plat::start_game(exe, s_dir, err)) {
        snack(L"Couldn't start the game (" + err + L").");
        SDL_InitSubSystem(SDL_INIT_GAMEPAD);
        return;
    }
    s_game = true;
    ui::close_popup();
}

static void game_exited(int code) {
    s_game = false;
    settings_load(s_ini); // the game saves hotkey changes (F2-F11) on exit
    SDL_InitSubSystem(SDL_INIT_GAMEPAD);
    refresh_all();
    plat::game_ended();
    if (code != 0) {
        wchar_t msg[200];
        swprintf(msg, 200, L"The game stopped with an error (code %u). Details are in teambuddies.log.", (unsigned)code);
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

static void load_notes() {
    std::wstring all = plat::from_utf8(plat::changelog());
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
            s_notes.back().text += L" " + strip_md(ln);
            joined = true;
            continue;
        }
        if (ln.rfind(L"## ", 0) == 0 && s_version.empty() && ln.size() > 3 && iswdigit(ln[3])) // "## 0.2.0 - 2026-10-31"
            s_version = ln.substr(3, ln.find(L' ', 3) == std::wstring::npos ? std::wstring::npos : ln.find(L' ', 3) - 3);
        if (ln.rfind(L"## ", 0) == 0) s_notes.push_back({0, ln.substr(3)});
        else if (ln.rfind(L"### ", 0) == 0) s_notes.push_back({1, ln.substr(4)});
        else if (ln.rfind(L"- ", 0) == 0) s_notes.push_back({2, strip_md(ln.substr(2))});
        else if (ln.rfind(L"  ", 0) == 0 && !s_notes.empty() && s_notes.back().kind == 2) {
            size_t a = ln.find_first_not_of(L' ');
            s_notes.back().text += L" " + strip_md(ln.substr(a));
        } else {
            s_notes.push_back({3, strip_md(ln)});
            joined = true;
        }
    }
}

// ---------------------------------------------------------------- updates (update.cpp / linux/update_linux.cpp)
// The check runs when the launcher opens (check_updates in the ini) and from the side bar; an install from the
// update card. Each runs on a worker thread that posts its result; the install's progress is polled for the bar.
static std::wstring s_update_raw_tag;          // the newer release's tag as GitHub has it ("v0.3.0")
static std::wstring s_update_error;            // why an install failed
static std::wstring s_worker_tag, s_worker_err; // a worker's answer, written before it posts, read after
static UpdateProgress s_progress;
static bool s_update_quiet;  // the check at start: offline is no news, only a check the player asked for says so
static bool s_update_auto;   // test harness (TB_UPDATE_AUTO): install what the check finds, then close
static int s_cleanup_tries;  // after an update: the old launcher may still be closing, its files go a moment later

static int run_check() {
    std::wstring tag, err;
    int result = UPD_FAILED;
    if (update_latest(tag, err)) result = !tag.empty() && update_newer(tag, s_version) ? UPD_AVAILABLE : UPD_LATEST;
    s_worker_tag = tag;
    s_worker_err = err;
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
    ID_MIN = 1, ID_CLOSE, ID_SAVES, ID_NAV = 10, ID_TABS = 20, ID_RESET = 30, ID_CHOOSE, ID_PLAY, ID_PLAY_BIG, ID_DISC_ROW,
    ID_RENDERER = 40, ID_SCALE, ID_TRUECOLOR, ID_TEXFILTER, ID_VSYNC, ID_FRAMERATE, ID_AA, ID_HDTEXT,
    ID_DISPLAY = 50, ID_WINSIZE, ID_ASPECT, ID_SCALING, ID_WIDESCREEN, ID_SHOWFPS, ID_FSRES,
    ID_SKIPINTRO = 60, ID_CPU, ID_VOLUME, ID_MULTITAP, ID_DISCORD,
    ID_ICONS = 70, ID_VIBRATION,
    ID_UPDATE = 80, ID_UPDATE_AUTO, ID_UPDATE_PAGE, ID_UPDATE_BAR,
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
    std::wstring ver = (s_version.empty() ? L"" : L"v" + s_version + L" · ") + L"built " + date;
    text(ver, {28, bottom - 34, kNavW - 40, 20}, F_BODY_SMALL, col::alpha(col::on_surface_variant, 0.7f));
    const u32 ink = col::on_tertiary_container, ink2 = col::alpha(col::on_tertiary_container, 0.8f);
    if (s_update == UPD_AVAILABLE) {
        Rc c = {16, bottom - 164, kNavW - 32, 124};
        fill(c, col::tertiary_container, 16);
        text(L"Version " + s_update_tag + L" is out", {c.x + 16, c.y + 14, c.w - 32, 24}, F_LABEL, ink);
        text(s_version.empty() ? L"A newer version" : L"You have " + s_version, {c.x + 16, c.y + 38, c.w - 32, 20}, F_BODY_SMALL, ink2);
        if (button_tertiary(ID_UPDATE, {c.x + 16, c.y + 72, c.w - 32, 36}, L"Update now", ic::download)) install_update();
        return;
    }
    if (s_update == UPD_INSTALLING || s_update == UPD_RESTARTING) {
        // M3 linear progress: the download's share, then full while the files are checked and swapped
        Rc c = {16, bottom - 132, kNavW - 32, 92};
        fill(c, col::tertiary_container, 16);
        const int phase = s_progress.phase;
        const long long done = s_progress.done, total = s_progress.total;
        std::wstring title = s_update == UPD_RESTARTING ? L"Installed " : phase == UPH_DOWNLOAD ? L"Downloading " : L"Installing ";
        text(title + s_update_tag, {c.x + 16, c.y + 14, c.w - 32, 24}, F_LABEL, ink);
        Rc bar = {c.x + 16, c.y + 46, c.w - 32, 4};
        float share = s_update == UPD_RESTARTING || phase != UPH_DOWNLOAD ? 1.0f : total > 0 ? (float)std::min(1.0, (double)done / total) : 0.0f;
        fill(bar, col::alpha(ink, 0.24f), 2);
        if (share > 0) fill({bar.x, bar.y, std::max(4.0f, bar.w * anim(ID_UPDATE_BAR, share, 12)), bar.h}, col::tertiary, 2);
        wchar_t detail[64] = L"Restarting…"; // not by swprintf: on macOS it fails on a non-ASCII character
        if (s_update == UPD_RESTARTING) {}
        else if (phase == UPH_CHECK) swprintf(detail, 64, L"Checking the files");
        else if (phase == UPH_REPLACE) swprintf(detail, 64, L"Replacing the files");
        else if (total > 0) swprintf(detail, 64, L"%.1f of %.1f MB", done / 1048576.0, total / 1048576.0);
        else swprintf(detail, 64, L"%.1f MB", done / 1048576.0);
        text(detail, {c.x + 16, c.y + 58, c.w - 32, 20}, F_BODY_SMALL, ink2);
        return;
    }
    if (s_update == UPD_INSTALL_FAILED) {
        // nothing was changed: try again, or take the release by hand
        Rc c = {16, bottom - 222, kNavW - 32, 182};
        fill(c, col::surface_high, 16);
        text(L"Update failed", {c.x + 16, c.y + 14, c.w - 32, 24}, F_LABEL, col::error);
        text(s_update_error + L". Your files are unchanged.", {c.x + 16, c.y + 38, c.w - 32, 52}, F_BODY_SMALL, col::on_surface_variant, A_LEFT, true);
        if (button_tonal(ID_UPDATE, {c.x + 16, c.y + 94, c.w - 32, 36}, L"Try again", ic::sync)) install_update();
        if (button_text(ID_UPDATE_PAGE, {c.x + 16, c.y + 134, c.w - 32, 36}, L"Get it from GitHub", ic::download)) open_release();
        return;
    }
    const bool busy = s_update == UPD_CHECKING;
    const std::wstring label = busy ? L"Checking…" : L"Check for updates";
    if (button_text(ID_UPDATE, {16, bottom - 98, text_width(label, F_LABEL) + 18 + 8 + 32, 36}, label, ic::sync, !busy)) check_updates();
    if (s_update == UPD_LATEST) text(L"You have the latest version", {28, bottom - 58, kNavW - 40, 20}, F_BODY_SMALL, col::success);
    else if (s_update == UPD_FAILED) text(L"Couldn't reach GitHub", {28, bottom - 58, kNavW - 40, 20}, F_BODY_SMALL, col::error);
}

static void nav() {
    using namespace ui;
    fill({0, 0, kNavW, H - kFooterH}, col::surface_low);
    // wordmark: the game's name, BUDDIES in the crate yellow
    text(L"TEAM", {28, 34, 200, 32}, F_WORDMARK, col::on_surface);
    text(L"BUDDIES", {28, 62, 200, 32}, F_WORDMARK, col::tertiary);
    text(L"Native PC port", {29, 98, 200, 18}, F_BODY_SMALL, col::on_surface_variant);
    struct Item { const wchar_t* label; wchar_t glyph; } items[] = {{L"Play", ic::play}, {L"Settings", ic::settings}, {L"Patch notes", ic::notes}};
    float y = 148;
    float ind = anim(ID_NAV + 9, (float)s_page, 18); // the active indicator slides between items
    fill({16, y + ind * 56, kNavW - 32, 52}, col::secondary_container, 26);
    for (int i = 0; i < 3; i++) {
        Rc r = {16, y + i * 56, kNavW - 32, 52};
        bool sel = s_page == i;
        state_layer(r, ID_NAV + i, col::on_surface, 26);
        u32 fg = sel ? col::on_secondary_container : col::on_surface_variant;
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
    fill(f, col::surface_container);
    line(0, f.y + 0.5f, W, f.y + 0.5f, col::outline_variant);
    u32 dot = s_disc.state == 1 ? col::success : s_disc.state == 0 ? col::tertiary : col::error;
    circle(36, f.y + f.h / 2, 5, dot);
    std::wstring t = s_disc.state == 0 ? L"No disc image yet" : s_disc.title;
    std::wstring d = s_disc.state == 0 ? L"Choose your Team Buddies (USA) .cue to play" : s_disc.detail;
    float bw = 132, cw = text_width(L"Choose disc", F_LABEL) + 18 + 8 + 48;
    text(t, {52, f.y + 18, W - bw - cw - 120, 22}, F_TITLE, col::on_surface);
    text(d, {52, f.y + 40, W - bw - cw - 120, 20}, F_BODY_SMALL, col::on_surface_variant);
    if (button_outlined(ID_CHOOSE, {W - 28 - bw - 12 - cw, f.y + 18, cw, 44}, L"Choose disc", ic::disc)) choose_disc();
    const bool updating = s_update == UPD_INSTALLING || s_update == UPD_RESTARTING; // the game's files may be mid-swap
    if (button_filled(ID_PLAY, {W - 28 - bw, f.y + 18, bw, 44}, L"Play", ic::play, (s_disc.state == 1 || s_disc.state == 2) && !updating)) play();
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
static Rc row(int i, const std::wstring& title, const std::wstring& sub, float control_w, bool enabled = true) {
    using namespace ui;
    // 66 DIPs per row; a tab with more rows than fit above the footer packs them closer
    const float pitch = std::min(66.0f, std::floor((H - kFooterH - 196 - 4) / s_rows)), off = std::floor((pitch - 66) / 2);
    float y = 196 + i * pitch;
    float cx = content_x(), cw = content_w();
    u32 a = enabled ? 0 : 1;
    text(title, {cx, y + 12 + off, cw - control_w - 24, 24}, F_TITLE, a ? col::alpha(col::on_surface, 0.38f) : col::on_surface);
    text(sub, {cx, y + 36 + off, cw - control_w - 24, 22}, F_BODY_SMALL, a ? col::alpha(col::on_surface_variant, 0.38f) : col::on_surface_variant);
    if (i > 0) line(cx, y + 0.5f, cx + cw, y + 0.5f, col::outline_variant);
    return {cx + cw - control_w, y + 12 + off, control_w, 48};
}

// ---------------------------------------------------------------- pages
static void card(Rc r, wchar_t glyph, const std::wstring& label, const std::wstring& value, const std::wstring& detail, u32 accent) {
    using namespace ui;
    fill(r, col::surface_container, 16);
    circle(r.x + 40, r.y + 40, 20, col::secondary_container);
    icon(glyph, {r.x + 20, r.y + 20, 40, 40}, col::on_secondary_container, F_ICON_LARGE);
    text(label, {r.x + 20, r.y + 72, r.w - 40, 18}, F_LABEL_SMALL, accent);
    text(value, {r.x + 20, r.y + 92, r.w - 40, 26}, F_TITLE, col::on_surface);
    text(detail, {r.x + 20, r.y + 118, r.w - 40, 20}, F_BODY_SMALL, col::on_surface_variant);
}

static void keycaps(float x, float y, const std::vector<std::wstring>& keys, const std::wstring& action, float colw) {
    using namespace ui;
    float kx = x;
    for (auto& k : keys) {
        float w = std::max(28.0f, text_width(k, F_LABEL_SMALL) + 16);
        stroke({kx, y, w, 26}, col::outline, 6);
        text(k, {kx, y, w, 26}, F_LABEL_SMALL, col::on_surface, A_CENTER);
        kx += w + 4;
    }
    text(action, {kx + 6, y, x + colw - kx - 10, 26}, F_BODY_SMALL, col::on_surface_variant);
}

static void page_play() {
    using namespace ui;
    float cx = content_x(), cw = content_w();
    text(L"Team Buddies", {cx, 30, cw, 56}, F_DISPLAY, col::on_surface);
    text(std::wstring(L"PlayStation, 2000 · Psygnosis · running natively on ") + std::wstring(plat::kSystem), {cx, 86, cw, 22}, F_BODY, col::on_surface_variant);
    float gw = (cw - 32) / 3;
    // disc
    std::wstring dv = s_disc.state == 1 ? L"Ready" : s_disc.state == 0 ? L"Not chosen yet" : s_disc.state == 2 ? L"Different game" : L"Missing";
    card({cx, 132, gw, 152}, ic::disc, L"DISC", dv, s_disc.state ? s_disc.detail : L"Use Choose disc below", s_disc.state == 1 ? col::success : col::tertiary);
    // controllers
    std::wstring pv = s_pads.empty() ? L"Keyboard only" : std::to_wstring(s_pads.size()) + (s_pads.size() == 1 ? L" controller" : L" controllers");
    std::wstring pd;
    for (auto& p : s_pads) pd += (pd.empty() ? L"" : L", ") + p;
    card({cx + gw + 16, 132, gw, 152}, ic::game, L"CONTROLLERS", pv, s_pads.empty() ? L"Plug one in any time" : pd, col::primary);
    // saves: the card opens the savedata folder
    std::wstring mv = s_save.count == 0 ? L"No saves yet" : std::to_wstring(s_save.count) + (s_save.count == 1 ? L" save" : L" saves");
    std::wstring md = s_save.count == 0 ? std::wstring(L"savedata") + plat::kSep + L"SLUS-00869" : L"Last saved " + ago(s_save.newest);
    Rc sc = {cx + 2 * (gw + 16), 132, gw, 152};
    card(sc, ic::save, L"SAVES", mv, md, col::primary);
    state_layer(sc, ID_SAVES, col::on_surface, 16);
    icon(ic::folder, {sc.r() - 48, sc.y + 16, 32, 32}, col::on_surface_variant);
    if (clicked(ID_SAVES, sc)) open_saves();

    text(L"Keyboard", {cx, 308, cw, 22}, F_LABEL, col::primary);
    float colw = cw / 3;
    keycaps(cx, 340, {L"←", L"↑", L"→", L"↓"}, L"D-pad", colw);
    keycaps(cx + colw, 340, {L"Z"}, L"Cross", colw);
    keycaps(cx + 2 * colw, 340, {L"X"}, L"Circle", colw);
    keycaps(cx, 374, {L"A"}, L"Square", colw);
    keycaps(cx + colw, 374, {L"S"}, L"Triangle", colw);
    keycaps(cx + 2 * colw, 374, {L"Enter"}, L"Start", colw);
    keycaps(cx, 408, {L"Q", L"W"}, L"L1 / R1", colw);
    keycaps(cx + colw, 408, {L"E", L"R"}, L"L2 / R2", colw);
    keycaps(cx + 2 * colw, 408, {L"Backspace"}, L"Select", colw);

    text(L"In game", {cx, 456, cw, 22}, F_LABEL, col::primary);
#ifdef __APPLE__ // macOS keeps F11 for itself, so the game toggles full screen on Option+Return
    keycaps(cx, 488, {L"Option", L"Return"}, L"Full screen", colw);
#else
    keycaps(cx, 488, {L"F11"}, L"Full screen", colw);
#endif
    keycaps(cx + colw, 488, {L"F12"}, L"Screenshot", colw);
    keycaps(cx + 2 * colw, 488, {L"Tab"}, L"Hold to fast-forward", colw);
    keycaps(cx, 522, {L"F2", L"F3"}, L"Resolution", colw);
    keycaps(cx + colw, 522, {L"F6"}, L"Aspect", colw);
    keycaps(cx + 2 * colw, 522, {L"F4"}, L"Widescreen", colw);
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
    case 2: s.skip_intro = d.skip_intro; s.cpu_cpi = d.cpu_cpi; s.volume = d.volume; s.check_updates = d.check_updates; s.discord = d.discord; break;
    case 3: s.button_icons = d.button_icons; s.vibration = d.vibration; s.multitap = d.multitap; break;
    }
    save();
    static const wchar_t* names[] = {L"Graphics", L"Display", L"Game", L"Controls"};
    snack(std::wstring(names[s_tab]) + L" settings are back to their defaults.");
}

static void page_settings() {
    using namespace ui;
    Settings& s = g_settings;
    page_header(L"Settings", L"Saved to teambuddies.ini as you change them; the game reads them when it starts.");
    if (button_text(ID_RESET, {content_x() + content_w() - 120, 40, 120, 40}, L"Reset tab", ic::reset)) reset_tab();
    // M3 primary tabs
    const wchar_t* tabs[] = {L"Graphics", L"Display", L"Game", L"Controls"};
    float tx = content_x(), ty = 130;
    float xs[5];
    for (int i = 0; i < 4; i++) {
        float w = text_width(tabs[i], F_LABEL) + 32;
        xs[i] = tx;
        Rc r = {tx, ty, w, 48};
        state_layer(r, ID_TABS + i, col::on_surface, 0);
        text(tabs[i], r, F_LABEL, s_tab == i ? col::primary : col::on_surface_variant, A_CENTER);
        if (clicked(ID_TABS + i, r) && s_tab != i) { s_tab = i; close_popup(); request_frame(); }
        tx += w;
    }
    xs[4] = tx;
    line(content_x(), ty + 48.5f, content_x() + content_w(), ty + 48.5f, col::outline_variant);
    float ix = anim(ID_TABS + 8, xs[s_tab], 18), iw = anim(ID_TABS + 9, xs[s_tab + 1] - xs[s_tab], 18);
    fill({ix + 8, ty + 45, iw - 16, 3}, col::primary, 1.5f);

    bool hw = s.renderer == 1;
    s_rows = s_tab <= 1 ? 7 : 6;
    switch (s_tab) {
    case 0: {
        std::vector<std::wstring> ren = {L"Hardware", L"Software"};
        int v = hw ? 0 : 1;
        if (segmented(ID_RENDERER, row(0, L"Renderer", L"Hardware upscales on your GPU; Software draws the original picture", segmented_width(ren)), ren, v)) { s.renderer = v == 0; save(); }
        // first "screen": the multiple that fills what the picture is shown on, the window or the screen at the
        // Display tab's resolution (the game works it out again from the real window, and as it resizes)
        const bool win = s.display == DISPLAY_WINDOW;
        int ow = s.window_w, oh = s.window_h;
        if (!win && s.display == DISPLAY_FULLSCREEN && s.fullscreen_w > 0) { ow = s.fullscreen_w; oh = s.fullscreen_h; }
        else if (!win && screen_modes().desk_w > 0) { ow = screen_modes().desk_w; oh = screen_modes().desk_h; }
        const int fill = screen_scale(s, ow, oh, false);
        std::vector<std::wstring> sc = {(win ? L"Window · " : L"Screen · ") + std::to_wstring(ow) + L" × " + std::to_wstring(oh)};
        for (int k = 1; k <= 8; k++) sc.push_back(std::to_wstring(k) + L"x · " + std::to_wstring(320 * k) + L" × " + std::to_wstring(240 * k) + (k == 1 ? L" (original)" : L""));
        int sv = s.scale == SCALE_SCREEN ? 0 : s.scale;
        std::wstring scsub = s.scale != SCALE_SCREEN ? L"How sharp the 3D picture is drawn (F2/F3 in game)"
                           : (win ? L"Sharp enough to fill the window: " : L"Sharp enough to fill your screen: ") + std::to_wstring(fill) + L"x (F2/F3 in game)";
        if (dropdown(ID_SCALE, row(1, L"Resolution", scsub, 240, hw), sc, sv, hw)) { s.scale = sv == 0 ? SCALE_SCREEN : sv; save(); }
        // anti-aliasing; the game caps the samples so the multisampled VRAM stays within 512 MB
        std::vector<std::wstring> aa = {L"Off", L"FXAA", L"MSAA 2x", L"MSAA 4x", L"MSAA 8x", L"SSAA 2x", L"SSAA 4x", L"SSAA 8x"};
        int aav = std::clamp(s.anti_aliasing, 0, AA_COUNT - 1);
        int cap = 8;
        const int eff = s.scale == SCALE_SCREEN ? fill : s.scale;
        while (cap > 1 && cap * eff * eff > 256) cap /= 2;
        std::wstring capped = aa_samples(aav) > cap ? L" (" + std::to_wstring(cap) + L" samples at this resolution)" : L"";
        std::wstring aasub = !hw ? L"Needs the hardware renderer"
                           : aav == AA_OFF ? L"Smooths jagged edges (F1 in game)"
                           : aav == AA_FXAA ? L"A light filter over the picture; text softens a little"
                           : aa_per_sample(aav) ? L"Smooths edges and textures; the heaviest" + capped
                           : L"Smooths polygon edges; text stays sharp" + capped;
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
                          : s.frame_rate == 0 ? L"The game's own rate: 30 fps in battle"
                          : settings_vsync(s) && s.frame_rate > mhz ? L"V-Sync holds it to your monitor's " + std::to_wstring(mhz) + L" Hz"
                          : L"Draws in-between frames; the game keeps its speed (F10)";
        if (dropdown(ID_FRAMERATE, row(3, L"Frame rate", fsub, 240, hw), fr, fv, hw)) { s.frame_rate = rv[fv]; save(); }
        std::vector<std::wstring> tf = {L"Off", L"Smooth", L"xBR"};
        int tv = std::clamp(s.texture_filter, 0, TEX_COUNT - 1);
        static const wchar_t* tf_sub[] = {L"The original's sharp texture pixels (F7)", L"Blends texture pixels; text and small sprites stay sharp (F7)",
                                          L"Redraws pixel art with smooth edges; heavy above 4x resolution (F7)"};
        if (segmented(ID_TEXFILTER, row(4, L"Texture filtering", hw ? tf_sub[tv] : L"Needs the hardware renderer", segmented_width(tf), hw), tf, tv, hw)) {
            s.texture_filter = tv;
            save();
        }
        if (toggle(ID_HDTEXT, row(5, L"HD text", hw ? L"Letters and HUD numbers redrawn smooth and sharp at any resolution" : L"Needs the hardware renderer", 52, hw), s.hd_text, hw)) save();
        if (toggle(ID_TRUECOLOR, row(6, L"True color", L"Smooth gradients without the PlayStation's dithering", 52, hw), s.true_color, hw)) save();
        break;
    }
    case 1: {
        std::vector<std::wstring> dm = {L"Window", L"Borderless", L"Fullscreen"};
#ifdef __APPLE__ // macOS keeps F11 for itself
        const wchar_t* const full_key = L"Option+Return switches in game";
#else
        const wchar_t* const full_key = L"F11 or Alt+Enter switches in game";
#endif
        if (segmented(ID_DISPLAY, row(0, L"Display", full_key, segmented_width(dm)), dm, s.display)) save();
        if (s.display == DISPLAY_WINDOW) {
            std::vector<std::wstring> ws;
            int wv = -1;
            for (int k = 0; k < (int)(sizeof kSizes / sizeof kSizes[0]); k++) {
                ws.push_back(size_label(kSizes[k].w, kSizes[k].h));
                if (kSizes[k].w == s.window_w && kSizes[k].h == s.window_h) wv = k;
            }
            if (wv < 0) { ws.push_back(std::to_wstring(s.window_w) + L" × " + std::to_wstring(s.window_h) + L"  (your size)"); wv = (int)ws.size() - 1; }
            if (dropdown(ID_WINSIZE, row(1, L"Window size", L"Size of the game window when it opens", 240), ws, wv) && wv < (int)(sizeof kSizes / sizeof kSizes[0])) {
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
                    rs.push_back(std::to_wstring(s.fullscreen_w) + L" × " + std::to_wstring(s.fullscreen_h) + L"  (not on this screen)");
                    rv.push_back({s.fullscreen_w, s.fullscreen_h});
                    v = (int)rv.size() - 1;
                }
            }
            if (dropdown(ID_FSRES, row(1, L"Screen resolution", ex ? L"Your screen switches to this while you play" : L"Borderless uses your desktop's; Fullscreen can change it", 240, ex), rs, v, ex)) {
                s.fullscreen_w = rv[v].first;
                s.fullscreen_h = rv[v].second;
                save();
            }
        }
        std::vector<std::wstring> asp = {L"4:3", L"16:9", L"Wide", L"Stretch", L"Pixels"};
        static const wchar_t* asp_sub[] = {L"The original shape (F6 cycles in game)", L"Always 16:9", L"Fills your screen's shape (with Widescreen)",
                                           L"Fills the window, whatever its shape", L"Whole-number scaling: every pixel the same size"};
        // the buttons' order is not the setting's: Wide and Stretch swap places
        static const int asp_mode[] = {ASPECT_4_3, ASPECT_16_9, ASPECT_WIDE, ASPECT_STRETCH, ASPECT_PIXELS};
        int av = 0;
        for (int i = 0; i < 5; i++) if (asp_mode[i] == s.aspect) av = i;
        if (segmented(ID_ASPECT, row(2, L"Aspect", asp_sub[av], segmented_width(asp)), asp, av)) { s.aspect = asp_mode[av]; save(); }
        std::vector<std::wstring> scl = {L"Sharp", L"Smooth"};
        int bv = s.bilinear ? 1 : 0;
        if (segmented(ID_SCALING, row(3, L"Scaling", L"How the picture is enlarged to fit the window (F5)", segmented_width(scl)), scl, bv)) { s.bilinear = bv == 1; save(); }
        if (toggle(ID_WIDESCREEN, row(4, L"Widescreen", L"Widens the 3D view (F4); the HUD stretches and edges can pop in", 52), s.widescreen)) save();
#ifdef __APPLE__ // always on (settings_vsync): shown switched on and locked, the ini value stays as it is
        bool vs_on = true;
        toggle(ID_VSYNC, row(5, L"V-Sync", L"Always on: macOS shows every window at the monitor's rate", 52, false), vs_on, false);
#else
        if (toggle(ID_VSYNC, row(5, L"V-Sync", L"Waits for the monitor, so the picture never tears", 52), s.vsync)) save();
#endif
        if (toggle(ID_SHOWFPS, row(6, L"FPS counter", L"Frames shown per second and the game's own, top left (Shift+F10)", 52), s.show_fps)) save();
        break;
    }
    case 2: {
        Rc dr = row(0, L"Disc image", g_settings.disc.empty() ? L"Not chosen yet" : plat::from_ini_path(g_settings.disc), 128);
        if (button_tonal(ID_DISC_ROW, {dr.x, dr.y + 4, dr.w, 40}, L"Choose", ic::folder)) choose_disc();
        if (toggle(ID_SKIPINTRO, row(1, L"Skip intro movies", L"Starts at the main menu: logos, movies and the title are skipped", 52), s.skip_intro)) save();
        std::vector<std::wstring> cpu = {L"Original", L"Fast", L"Fastest"};
        static const double cpis[] = {2.0, 1.5, 1.0};
        int cv = s.cpu_cpi >= 1.75 ? 0 : s.cpu_cpi >= 1.25 ? 1 : 2;
        if (segmented(ID_CPU, row(2, L"CPU speed", L"Faster removes slowdown in busy fights; Original matches the console", segmented_width(cpu)), cpu, cv)) { s.cpu_cpi = cpis[cv]; save(); }
        Rc vr = row(3, L"Volume", L"Music, speech and sound effects; 100% is the original", 280);
        int vol = s.volume;
        Rc track = {vr.x + 10, vr.y, vr.w - 70, vr.h};
        if (slider(ID_VOLUME, track, vol, 0, 200)) { s.volume = vol; request_frame(); }
        // stop indicator at 100%, the original loudness (hidden under the handle)
        if (std::abs(s.volume - 100) > 6) circle(track.x + track.w / 2, track.y + track.h / 2, 2, s.volume > 100 ? col::on_primary : col::primary);
        static int saved_volume = -1;
        if (!held(ID_VOLUME) && saved_volume != s.volume) { if (saved_volume >= 0) save(); saved_volume = s.volume; } // one write per drag
        text(std::to_wstring(s.volume) + L"%", {vr.r() - 48, vr.y, 48, vr.h}, F_LABEL, col::on_surface, A_RIGHT);
        if (toggle(ID_UPDATE_AUTO, row(4, L"Check for updates", L"Looks for a new version on GitHub when the launcher opens", 52), s.check_updates)) save();
        if (toggle(ID_DISCORD, row(5, L"Discord status", L"Your Discord profile shows you're playing, and where: menus or battle", 52), s.discord)) save();
        break;
    }
    case 3: {
        std::vector<std::wstring> icons = {L"Auto", L"PlayStation", L"Xbox", L"Keyboard"};
        if (segmented(ID_ICONS, row(0, L"Button prompts", L"Auto follows the device you used last", segmented_width(icons)), icons, s.button_icons)) save();
        if (toggle(ID_VIBRATION, row(1, L"Vibration", L"Controller rumble", 52), s.vibration)) save();
        if (toggle(ID_MULTITAP, row(2, L"Multitap", L"Four players on one PC: controllers 1 to 4 (MULTI games)", 52), s.multitap)) save();
        break;
    }
    }
}

static void page_notes() {
    using namespace ui;
    page_header(L"Patch notes", L"What changed in this port, newest first.");
    float cx = content_x(), cw = content_w() - 24;
    Rc view = {cx, 132, content_w(), H - kFooterH - 132 - 8};
    // measure, then draw with the scroll offset
    float total = 0;
    std::vector<float> hs(s_notes.size());
    for (size_t i = 0; i < s_notes.size(); i++) {
        const NoteLine& n = s_notes[i];
        float h = n.kind == 0 ? 52 : n.kind == 1 ? 34 : text_height(n.text, F_BODY, n.kind == 2 ? cw - 20 : cw) + 10;
        hs[i] = h;
        total += h;
    }
    float maxs = std::max(0.0f, total - view.h + 16);
    if (hovered(view)) s_notes_scroll -= in.wheel * 72;
    s_notes_scroll = std::clamp(s_notes_scroll, 0.0f, maxs);
    float sy = anim(ID_NAV + 30, s_notes_scroll, 20);
    push_clip(view);
    float y = view.y - sy;
    for (size_t i = 0; i < s_notes.size(); i++) {
        const NoteLine& n = s_notes[i];
        if (y + hs[i] >= view.y && y <= view.b()) {
            if (n.kind == 0) text(n.text, {cx, y + 14, cw, 32}, F_TITLE_LARGE, col::on_surface);
            else if (n.kind == 1) text(n.text, {cx, y + 8, cw, 22}, F_LABEL, col::primary);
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
}

static void draw() {
    if (!ui::begin_frame()) return;
    nav();
    if (s_page == 0) page_play();
    else if (s_page == 1) page_settings();
    else page_notes();
    title_bar();
    footer();
    ui::popups();
    snackbar();
    ui::end_frame();
}

// ---------------------------------------------------------------- test harness snapshots
// TB_LAUNCHER_SHOTS=<dir>: render every page/tab (and an open menu) to PNGs, then exit
void app_shots(const std::wstring& dir) { // dir ends in the separator
    ui::W = kWinW;
    ui::H = kWinH;
    struct S { int page, tab; const wchar_t* name; } list[] = {
        {0, 0, L"play"}, {1, 0, L"settings_graphics"}, {1, 1, L"settings_display"}, {1, 2, L"settings_game"}, {1, 3, L"settings_controls"}, {2, 0, L"patch_notes"}};
    for (auto& s : list) {
        s_page = s.page;
        s_tab = s.tab;
        ui::snapshot(dir + L"launcher_" + s.name + L".png", draw, 2);
    }
    s_notes_scroll = 400; // the patch notes further down (snapshots step a whole second, so the scroll is there)
    ui::snapshot(dir + L"launcher_patch_notes_scrolled.png", draw, 2);
    s_notes_scroll = 0;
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
}

// ---------------------------------------------------------------- the platform layer's calls
static std::wstring folder(std::wstring d) {
    while (d.size() > 1 && (d.back() == L'/' || d.back() == L'\\')) d.pop_back();
    return d + plat::kSep;
}

void app_init(const AppStart& st) {
    s_dir = st.dir;
    s_ini = st.ini;
    s_saves = (st.card_dir.empty() ? s_dir + L"savedata" + plat::kSep : folder(st.card_dir)) + L"SLUS-00869" + plat::kSep;
    s_legacy = st.card_dir.empty() ? s_dir + L"memcards" + plat::kSep : folder(st.card_dir);
    s_cleanup_tries = st.updated ? 8 : 0;
    settings_load(s_ini);
    load_notes();
    // test harness: pretend to be another version; install what the check finds, then close
    if (const char* v = getenv("TB_UPDATE_VERSION")) s_version = plat::from_utf8(v);
    s_update_auto = getenv("TB_UPDATE_AUTO") != nullptr;
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    SDL_InitSubSystem(SDL_INIT_GAMEPAD);
    refresh_all();
}

void app_start() {
    plat::set_timer(TIMER_POLL, 1500); // controllers and memory cards (and the files an update left)
    if (s_cleanup_tries) { // started by the launcher that installed this one
        update_log(L"started after the update: %ls", s_version.c_str());
        snack(L"Updated to version " + s_version + L".");
        cleanup_tick();
    } else {
        update_cleanup(s_dir); // what an interrupted install left
        if (g_settings.check_updates || s_update_auto) check_updates(true);
    }
}

void app_draw() { draw(); }

void app_timer(int id) {
    if (id == TIMER_POLL) { check_pads(); check_saves(); cleanup_tick(); }
    if (id == TIMER_SNACK) plat::kill_timer(TIMER_SNACK); // the snackbar's time is up: draw it away
    plat::redraw();
}

void app_message(int msg, int arg) {
    if (msg == MSG_GAME_EXITED) game_exited(arg);
    else if (msg == MSG_UPDATE_CHECKED) update_checked(arg);
    else if (msg == MSG_UPDATE_INSTALLED) update_installed(arg != 0);
}

void app_activated() {
    check_disc();
    plat::redraw();
}

void app_key_enter() {
    if (!ui::popup_open() && (s_disc.state == 1 || s_disc.state == 2)) play(); // play() refuses during an update
}

// not while files are being swapped (a second or so). Closing claims the gate, so an install that reaches the
// swap afterwards stops instead of being cut off inside it.
bool app_can_close() {
    int gate = UPG_IDLE;
    return s_progress.gate.compare_exchange_strong(gate, UPG_CLOSING) || gate == UPG_CLOSING;
}

void app_shutdown() { SDL_Quit(); }
