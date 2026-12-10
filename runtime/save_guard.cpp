// save_guard.cpp - closing the window asks first while story progress is on no memory card. The game never saves by
// itself: only HOME > OPTIONS > SAVE does, and its question starts on NO. So closing it used to lose every level won
// since the last save, without a word.
// The game's save holds the 2560 bytes from 8004A9C4 three times over, from its byte 256 (after the title and icon
// frames). In them are the three teams, 780 bytes each from 8004AA70: +0..7 the levels won, +0x0C..0x13 the levels
// open. A team's progress is saved when one copy of that team in a save of this game has every one of those bits
// the team has in RAM. Online on a client (it plays with the host's cards, in memory only) saving is the host's:
// no question there.
// TB_CLOSE_AT=n (test harness): the window is closed at input frame n. In a hidden run TB_CLOSE_ANSWER=yes quits
// where the question would be asked; else the game goes on.
#include "psx.h"
#include "platform_common.h"
#include "region.h"
#include <cstdlib>
#include <cstring>

#ifdef _WIN32
extern "C" __declspec(dllimport) unsigned short __stdcall GetUserDefaultUILanguage(void);
#endif

namespace {
const u32 TEAMS = GA(0x8004AA70u), SAVED = GA(0x8004A9C4u); // the teams; what a save holds, from the save's byte 256
const int TEAM_BYTES = 780, COPY_BYTES = 2560, FIRST_COPY = 256, COPIES = 3;
const int FIELDS[2][2] = {{0x00, 8}, {0x0C, 8}}; // offset, bytes: the levels won, the levels open

u8 team_byte(int t, int off) { return g_ram[(TEAMS + (u32)(t * TEAM_BYTES + off)) & 0x1FFFFF]; }

bool has_progress(int t) {
    for (const auto& f : FIELDS)
        for (int i = 0; i < f[1]; i++)
            if (team_byte(t, f[0] + i)) return true;
    return false;
}

// a copy of team t in save s has every bit of its progress in RAM
bool covered(const std::vector<u8>& s, int t) {
    for (int c = 0; c < COPIES; c++) {
        const size_t at = FIRST_COPY + (size_t)c * COPY_BYTES + (TEAMS - SAVED) + (size_t)t * TEAM_BYTES;
        if (at + TEAM_BYTES > s.size()) break;
        bool all = true;
        for (const auto& f : FIELDS)
            for (int i = 0; i < f[1]; i++)
                if (team_byte(t, f[0] + i) & ~s[at + f[0] + i]) all = false;
        if (all) return true;
    }
    return false;
}

// the launcher's language (lang.h): its setting, else the system's
bool german() {
    if (const char* e = getenv("TB_LANG"); e && *e) return strncmp(e, "de", 2) == 0;
    if (g_settings.language != 0) return g_settings.language == 2;
#ifdef _WIN32
    return (GetUserDefaultUILanguage() & 0x3FF) == 0x07; // LANG_GERMAN
#else
    for (const char* n : {"LC_ALL", "LC_MESSAGES", "LANG"})
        if (const char* e = getenv(n); e && *e) return strncmp(e, "de", 2) == 0;
    return false;
#endif
}
} // namespace

// the first team (1..3) whose story progress is on no card; 0: none, or no card on this machine to save it on
int story_progress_unsaved() {
    bool on_disk = false;
    const std::vector<std::vector<u8>> saves = card_game_saves(on_disk);
    if (!on_disk) return 0;
    for (int t = 0; t < 3; t++) {
        if (!has_progress(t)) continue;
        bool saved = false;
        for (const auto& s : saves) saved = saved || covered(s, t);
        if (!saved) return t + 1;
    }
    return 0;
}

bool save_guard_allows_quit() {
    const int team = story_progress_unsaved();
    if (!team) return true;
    bool quit;
    if (hidden_run()) {
        const char* a = getenv("TB_CLOSE_ANSWER");
        quit = a && strcmp(a, "yes") == 0;
    } else if (german()) {
        quit = plat_ask_yes_no("Team Buddies",
                               "Dein Story-Fortschritt ist noch auf keiner Memory Card gespeichert.\n\n"
                               "Team Buddies speichert nicht von selbst. Speichern kannst du im Hauptmenü unter "
                               "OPTIONS > SAVE. Bei der Frage danach musst du auf YES gehen, vorausgewählt ist NO.\n\n"
                               "Trotzdem beenden? Dann ist alles seit dem letzten Speichern weg.",
                               "Beenden", "Weiterspielen");
    } else {
        quit = plat_ask_yes_no("Team Buddies",
                               "Your story progress is not on a memory card yet.\n\n"
                               "Team Buddies does not save by itself. To save, go to the main menu, OPTIONS > SAVE, "
                               "and answer YES to its question (NO is selected first).\n\n"
                               "Quit anyway? Everything since your last save will be lost.",
                               "Quit", "Keep playing");
    }
    plog("quit: team %d's story progress is on no memory card: %s\n", team, quit ? "quit anyway" : "the game goes on");
    return quit;
}
