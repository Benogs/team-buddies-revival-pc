// notice.cpp - short messages over the game's picture, for what happens while playing and must not stop the game
// (a player left the online game, the session ended): a dark chip at the top of the window, in the FPS counter's
// font, that fades in, stays a few seconds and fades out. Up to three at a time, the oldest on top. Any thread
// may show one; the presenters draw what notice_overlay() gives them (screenshots include it).
#include "platform_common.h"
#include "font5x7.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

namespace {

// layout in font pixels
const int ADV = 6, GLYPH_H = 7, PAD_X = 6, PAD_Y = 5, LINE_GAP = 3, RADIUS = 3, MARGIN = 6, CHIP_GAP = 3;
const int WRAP = 36;                 // letters a line
const size_t MAX_SHOWN = 3;
const int FADE_IN_MS = 150, FADE_OUT_MS = 400, ALPHA_STEPS = 16;

struct Line { std::string text; bool dim; };
struct Notice {
    std::string key;                 // the text as given: showing it again only makes it stay longer
    std::vector<Line> lines;
    long long from = 0, until = 0;   // plat_ticks()
    unsigned id = 0;
    bool status = false;             // notice_status's: its text changes in place
};

std::mutex s_mtx;
std::vector<Notice> s_shown;         // guarded
unsigned s_next_id = 1;
std::vector<u32> s_pixels;           // the presenter's thread
std::vector<int> s_drawn;            // what s_pixels shows: unit, width, then id and alpha of every notice
FpsOverlay s_overlay;

u32 premul(int r, int g, int b, int a) {
    return (u32)(r * a / 255) | (u32)(g * a / 255) << 8 | (u32)(b * a / 255) << 16 | (u32)a << 24;
}

int text_w(const std::string& s) { return std::max(0, (int)s.size() * ADV - 1); }

// the text before the first line break is the message, the rest its explanation (dimmed); long lines wrap at words
std::vector<Line> layout(const char* text) {
    std::vector<Line> out;
    bool dim = false;
    std::string para;
    for (const char* p = text;; p++) {
        if (*p && *p != '\n') { para += *p; continue; }
        std::string line;
        for (size_t i = 0; i <= para.size();) {
            size_t end = para.find(' ', i);
            if (end == std::string::npos) end = para.size();
            std::string word = para.substr(i, end - i);
            i = end + 1;
            if (word.empty()) continue;
            if (!line.empty() && line.size() + 1 + word.size() > (size_t)WRAP) { out.push_back({line, dim}); line.clear(); }
            while (word.size() > (size_t)WRAP) { out.push_back({word.substr(0, WRAP), dim}); word.erase(0, WRAP); }
            line += (line.empty() ? "" : " ") + word;
        }
        if (!line.empty()) out.push_back({line, dim});
        para.clear();
        dim = true;
        if (!*p) break;
    }
    return out;
}

void draw_text(const std::string& s, int x, int y, int unit, u32 color) {
    for (char ch : s) {
        if (const u8* rows = glyph5x7(ch))
            for (int gy = 0; gy < GLYPH_H; gy++)
                for (int gx = 0; gx < 5; gx++) {
                    if (!(rows[gy] & (0x10 >> gx))) continue;
                    for (int py = 0; py < unit; py++) {
                        u32* row = &s_pixels[(size_t)(y + gy * unit + py) * s_overlay.w + x + gx * unit];
                        std::fill(row, row + unit, color);
                    }
                }
        x += ADV * unit;
    }
}

} // namespace

void notice_show(const char* text, int seconds) {
    if (!text || !*text) return;
    const long long now = plat_ticks(), hz = plat_tick_hz();
    std::lock_guard<std::mutex> lk(s_mtx);
    for (Notice& n : s_shown)
        if (!n.status && n.key == text) { // already there: no second one
            const long long fade = hz * FADE_OUT_MS / 1000;
            if (n.until - now > fade) n.until = std::max(n.until, now + seconds * hz);
            else { n.from = now; n.until = now + seconds * hz; }
            return;
        }
    Notice n;
    n.key = text;
    n.lines = layout(text);
    if (n.lines.empty()) return;
    n.from = now;
    n.until = now + seconds * hz;
    n.id = s_next_id++;
    if (s_shown.size() >= MAX_SHOWN) s_shown.erase(s_shown.begin());
    s_shown.push_back(std::move(n));
}

void notice_status(const char* text) {
    const long long now = plat_ticks(), hz = plat_tick_hz(), fade = hz * FADE_OUT_MS / 1000;
    std::lock_guard<std::mutex> lk(s_mtx);
    auto it = std::find_if(s_shown.begin(), s_shown.end(), [](const Notice& n) { return n.status; });
    if (!text || !*text) { // fades out from where it is
        if (it != s_shown.end()) it->until = std::min(it->until, now + fade);
        return;
    }
    if (it != s_shown.end() && it->until - now > fade) { // up: the text changes in place, no fade
        if (it->key != text) {
            it->key = text;
            it->lines = layout(text);
            it->id = s_next_id++; // drawn again
        }
        it->until = now + 2 * hz;
        return;
    }
    if (it != s_shown.end()) s_shown.erase(it); // fading out: a new one
    Notice n;
    n.key = text;
    n.lines = layout(text);
    if (n.lines.empty()) return;
    n.status = true;
    n.from = now;
    n.until = now + 2 * hz;
    n.id = s_next_id++;
    if (s_shown.size() >= MAX_SHOWN) s_shown.erase(s_shown.begin());
    s_shown.push_back(std::move(n));
}

const FpsOverlay* notice_overlay(int window_w, int window_h) {
    if (window_w <= 0 || window_h <= 0) return nullptr;
    const long long now = plat_ticks(), hz = plat_tick_hz();
    std::lock_guard<std::mutex> lk(s_mtx);
    s_shown.erase(std::remove_if(s_shown.begin(), s_shown.end(), [now](const Notice& n) { return n.until <= now; }), s_shown.end());
    if (s_shown.empty()) { s_drawn.clear(); return nullptr; }

    // the chips' sizes in font pixels: as wide as the widest line
    int wide = 0, high = 0;
    for (const Notice& n : s_shown) {
        for (const Line& l : n.lines) wide = std::max(wide, text_w(l.text));
        high += 2 * PAD_Y + (int)n.lines.size() * GLYPH_H + ((int)n.lines.size() - 1) * LINE_GAP;
    }
    high += ((int)s_shown.size() - 1) * CHIP_GAP;
    int unit = std::max(1, (window_h + 180) / 360); // 2 screen pixels a font pixel at 540 to 899 lines, 3 at 1080
    while (unit > 1 && ((wide + 2 * PAD_X + 2 * MARGIN) * unit > window_w || (high + 2 * MARGIN) * unit > window_h)) unit--;

    std::vector<int> sig = {unit, window_w};
    std::vector<int> alpha;
    for (const Notice& n : s_shown) {
        const double in = (double)(now - n.from) * 1000.0 / (double)hz / FADE_IN_MS;
        const double out = (double)(n.until - now) * 1000.0 / (double)hz / FADE_OUT_MS;
        const int a = (int)std::lround(std::clamp(std::min(in, out), 0.0, 1.0) * ALPHA_STEPS);
        alpha.push_back(a);
        sig.push_back((int)n.id);
        sig.push_back(a);
    }
    if (sig == s_drawn) return &s_overlay;
    s_drawn = sig;

    s_overlay.w = (wide + 2 * PAD_X) * unit;
    s_overlay.h = high * unit;
    s_overlay.x = (window_w - s_overlay.w) / 2;
    s_overlay.y = MARGIN * unit;
    s_pixels.assign((size_t)s_overlay.w * s_overlay.h, 0);
    const float r = (float)(RADIUS * unit);
    int top = 0;
    for (size_t i = 0; i < s_shown.size(); i++) {
        const Notice& n = s_shown[i];
        const int a = alpha[i];
        int chip_w = 0;
        for (const Line& l : n.lines) chip_w = std::max(chip_w, text_w(l.text));
        chip_w = (chip_w + 2 * PAD_X) * unit;
        const int chip_h = (2 * PAD_Y + (int)n.lines.size() * GLYPH_H + ((int)n.lines.size() - 1) * LINE_GAP) * unit;
        const int left = (s_overlay.w - chip_w) / 2;
        // the chip: dark, 80% opaque, rounded corners (as the FPS counter's)
        for (int y = 0; y < chip_h; y++)
            for (int x = 0; x < chip_w; x++) {
                const float cx = x + 0.5f, cy = y + 0.5f;
                const float dx = std::max({r - cx, cx - (chip_w - r), 0.0f}), dy = std::max({r - cy, cy - (chip_h - r), 0.0f});
                const float cover = std::clamp(r - std::sqrt(dx * dx + dy * dy) + 0.5f, 0.0f, 1.0f);
                s_pixels[(size_t)(top + y) * s_overlay.w + left + x] = premul(16, 16, 16, (int)std::lround(204 * cover) * a / ALPHA_STEPS);
            }
        int y = top + PAD_Y * unit;
        for (const Line& l : n.lines) {
            const int c = l.dim ? 180 : 255;
            draw_text(l.text, left + (chip_w - text_w(l.text) * unit) / 2, y, unit, premul(c, c, c, 255 * a / ALPHA_STEPS));
            y += (GLYPH_H + LINE_GAP) * unit;
        }
        top += chip_h + CHIP_GAP * unit;
    }
    s_overlay.rgba = s_pixels.data();
    s_overlay.version++;
    return &s_overlay;
}
