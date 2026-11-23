// netplay_ui.cpp - the small native windows of online play: the "Online" dialog (F9) that opens the waiting room
// as host or client (the room itself is drawn in the game: online_menu.cpp), and message boxes.
#define NOMINMAX
#include <windows.h>
#include <cstdlib>
#include <cstring>
#include <string>
#include "psx.h"
#include "platform_common.h"
// modern control look (Common Controls 6) for the dialogs
#pragma comment(linker, "\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

static HWND game_hwnd() { return (HWND)platform_hwnd(); }

static HFONT ui_font() {
    static HFONT f = nullptr;
    if (!f) {
        NONCLIENTMETRICSA m = {sizeof m};
        SystemParametersInfoA(SPI_GETNONCLIENTMETRICS, sizeof m, &m, 0);
        f = CreateFontIndirectA(&m.lfMessageFont);
    }
    return f;
}

static HWND child(HWND parent, const char* cls, const char* text, DWORD style, int x, int y, int w, int h, int id) {
    HWND c = CreateWindowExA(cls[0] == 'E' ? WS_EX_CLIENTEDGE : 0, cls, text, WS_CHILD | WS_VISIBLE | style, x, y, w, h, parent,
                             (HMENU)(INT_PTR)id, GetModuleHandle(nullptr), nullptr);
    SendMessageA(c, WM_SETFONT, (WPARAM)ui_font(), TRUE);
    return c;
}

static void center_on_game(HWND w, int cw, int ch) {
    RECT r;
    HWND g = game_hwnd();
    if (!g || !GetWindowRect(g, &r)) SystemParametersInfoA(SPI_GETWORKAREA, 0, &r, 0);
    SetWindowPos(w, HWND_TOPMOST, (r.left + r.right - cw) / 2, (r.top + r.bottom - ch) / 2, cw, ch, SWP_SHOWWINDOW);
}

void np_message(const char* text, bool warning) {
    if (hidden_run()) return; // the log has it
    MessageBoxA(nullptr, text, "Team Buddies online", MB_OK | (warning ? MB_ICONWARNING : MB_ICONINFORMATION));
}

// ---------------------------------------------------------------- F9: Online dialog
enum { ID_HOST = 101, ID_JOIN, ID_ADDR, ID_PORT, ID_START };
static HWND s_dlg;
static bool s_dlg_done, s_dlg_start;

static LRESULT CALLBACK dialog_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_COMMAND:
        switch (LOWORD(w)) {
        case ID_HOST: case ID_JOIN:
            EnableWindow(GetDlgItem(h, ID_ADDR), IsDlgButtonChecked(h, ID_JOIN) == BST_CHECKED);
            return 0;
        case ID_START: case IDOK: s_dlg_start = true; s_dlg_done = true; return 0;
        case IDCANCEL: s_dlg_done = true; return 0;
        }
        break;
    case WM_CLOSE: s_dlg_done = true; return 0;
    }
    return DefWindowProcA(h, m, w, l);
}

static bool ask_yes(const char* text) {
    return MessageBoxA(game_hwnd(), text, "Team Buddies online", MB_YESNO | MB_ICONQUESTION) == IDYES;
}

void netplay_dialog() {
    const LobbyStage st = netplay_lobby().stage;
    if (st != LOBBY_OFF && st != LOBBY_FAILED) {
        if (ask_yes("You are in an online waiting room. Leave it?")) netplay_lobby_leave();
        return;
    }
    if (netplay_needs_leave()) {
        if (ask_yes(netplay_active() ? "You are playing online. Leave the session? The game restarts offline."
                                     : "The online session is over. Restart the game offline, with your own settings and memory cards?"))
            netplay_leave();
        return;
    }
    static bool reg = false;
    if (!reg) {
        WNDCLASSA wc = {};
        wc.lpfnWndProc = dialog_proc;
        wc.hInstance = GetModuleHandle(nullptr);
        wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
        wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
        wc.lpszClassName = "TBOnlineDialog";
        RegisterClassA(&wc);
        reg = true;
    }
    const int W = 470, H = 300;
    s_dlg = CreateWindowExA(WS_EX_TOPMOST | WS_EX_DLGMODALFRAME, "TBOnlineDialog", "Play online", WS_POPUP | WS_CAPTION | WS_SYSMENU,
                            0, 0, W, H, game_hwnd(), nullptr, GetModuleHandle(nullptr), nullptr);
    child(s_dlg, "BUTTON", "Host a game (you are player 1)", BS_AUTORADIOBUTTON | WS_GROUP | WS_TABSTOP, 16, 14, 420, 22, ID_HOST);
    child(s_dlg, "BUTTON", "Join a game (you are player 2, 3 or 4)", BS_AUTORADIOBUTTON | WS_TABSTOP, 16, 40, 420, 22, ID_JOIN);
    child(s_dlg, "STATIC", "Host address:", SS_LEFT, 36, 74, 100, 20, 0);
    child(s_dlg, "EDIT", g_settings.online_address.c_str(), ES_AUTOHSCROLL | WS_TABSTOP, 140, 70, 296, 24, ID_ADDR);
    child(s_dlg, "STATIC", "Port (UDP):", SS_LEFT, 36, 106, 100, 20, 0);
    child(s_dlg, "EDIT", std::to_string(g_settings.online_port).c_str(), ES_NUMBER | WS_TABSTOP, 140, 102, 80, 24, ID_PORT);
    child(s_dlg, "STATIC",
          "The waiting room opens in the game; the host starts once 2 to 4 players are in. Everyone needs the same "
          "disc image and the same version of this port. The host's router port is opened automatically when "
          "it supports UPnP; otherwise forward the UDP port to the host's PC.",
          SS_LEFT, 16, 136, 420, 70, 0);
    child(s_dlg, "BUTTON", "Start", BS_DEFPUSHBUTTON | WS_TABSTOP, 236, 216, 96, 30, ID_START);
    child(s_dlg, "BUTTON", "Cancel", BS_PUSHBUTTON | WS_TABSTOP, 340, 216, 96, 30, IDCANCEL);
    bool join = !g_settings.online_address.empty();
    CheckRadioButton(s_dlg, ID_HOST, ID_JOIN, join ? ID_JOIN : ID_HOST);
    EnableWindow(GetDlgItem(s_dlg, ID_ADDR), join);
    center_on_game(s_dlg, W, H);
    SetFocus(GetDlgItem(s_dlg, join ? ID_ADDR : ID_HOST));

    // modal loop (the game is paused meanwhile)
    s_dlg_done = s_dlg_start = false;
    EnableWindow(game_hwnd(), FALSE);
    MSG msg;
    while (!s_dlg_done && GetMessageA(&msg, nullptr, 0, 0) > 0) {
        if (IsDialogMessageA(s_dlg, &msg)) continue;
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }
    char addr[256] = {}, port[16] = {};
    GetWindowTextA(GetDlgItem(s_dlg, ID_ADDR), addr, sizeof addr);
    GetWindowTextA(GetDlgItem(s_dlg, ID_PORT), port, sizeof port);
    bool host = IsDlgButtonChecked(s_dlg, ID_HOST) == BST_CHECKED;
    EnableWindow(game_hwnd(), TRUE);
    DestroyWindow(s_dlg);
    s_dlg = nullptr;
    SetForegroundWindow(game_hwnd());
    if (!s_dlg_start) return;

    int p = atoi(port);
    if (p >= 1 && p <= 65535) g_settings.online_port = p;
    if (const char* why = online_start(host ? ONLINE_HOST : ONLINE_JOIN, addr)) {
        np_message(why, true);
        netplay_lobby_leave(); // shown here: not again in the game
    }
}
