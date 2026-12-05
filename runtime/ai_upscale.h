// ai_upscale.h - texture_filtering = ai: 2D art (sprites, the menus' pictures) redrawn at 4x by a small neural
// network, Real-ESRGAN's realesr-animevideov3 (SRVGGNetCompact, licenses/Real-ESRGAN-BSD-3.txt), on the CPU.
// Pictures are worked on by one background thread (helped by a second on machines with 4 or more), below normal
// priority, and kept by a hash of their texels. gpu_hw.h draws the xBR cache's cell until the picture is ready,
// then uploads it into the cell. Finished pictures are also kept on disk, in aicache/ next to the ini (at most
// ai_disk_cache_mb, least recently used dropped first; -1, the default: no limit), and read back in later
// sessions instead of redrawn.
// Presentation only: nothing here touches the emulated machine.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace ai_up {

constexpr int PAD = 6;                     // texels of context on each side of a picture (its edge repeated)
constexpr int MAX_TEXELS = 256 * 256;      // larger pictures are not redrawn (one texture page)
constexpr int MAX_QUEUE = 24;              // pictures waiting; past this the oldest is dropped
constexpr int STALE_FRAMES = 60;           // a waiting picture not asked for in this many frames is dropped
constexpr size_t CACHE_BYTES = 64u << 20;  // finished pictures kept (least recently used dropped first)

struct Result {
    int w = 0, h = 0;           // pixels: 4x the picture without its PAD
    std::vector<uint32_t> px;   // RGBA8 (r in the low byte), premultiplied alpha
    int s = 4;                  // at: the picture at s pixels per texel, made on the background thread (s != 4)
    std::vector<uint32_t> at;
};

// hash of a picture: w x h straight RGBA8 texels (PAD included)
uint64_t hash(const uint32_t* rgba, int w, int h);

// main thread. The picture with this hash: 2 = done (r set; it counts as used), 1 = queued or being worked on (its
// request refreshed), or being read from disk (then scaled to s pixels per texel), 0 = unknown (never asked for,
// dropped, or failed). The disk cache is read at the first call
int find(uint64_t hash, const Result*& r, int s = 4);

// main thread: queue the picture (w x h straight RGBA8 texels including PAD; alpha 0 = transparent, else opaque), to
// be shown at s pixels per texel (also scaled to that on the background thread).
// With TB_AI_SYNC=1 in the environment (tests: the same frames every run) it is worked on here and then: returns it
const Result* ask(uint64_t hash, std::vector<uint32_t>&& rgba, int w, int h, int s);

// main thread, once a frame: finished pictures into the cache (and the log), the frame count for dropping
void next_frame(int log_level);

// main thread: texture filtering left ai: the queue emptied, the picture being worked on dropped, the cache freed
void release();

// at start, before any find(): the disk cache's folder deleted (ai_disk_cache_clear = true)
void clear_disk();

// r scaled from 4x to s pixels per texel (s >= 1): out holds r.w * s / 4 x r.h * s / 4 pixels
void resample(const Result& r, int s, std::vector<uint32_t>& out);

// r's pixels at s pixels per texel: r.px (s = 4) or r.at (made for s), else resampled here into tmp (the internal
// resolution changed since the picture was asked for)
const uint32_t* pixels(const Result& r, int s, std::vector<uint32_t>& tmp);

// the network on one picture on this thread (+1 helper when threads = 2): false = nothing opaque, or cancelled.
// Exposed for tests; ask() and the background thread use it
bool run(const uint32_t* rgba, int w, int h, Result& out, int threads);

// the network's code in use: "avx2" (x86-64 CPUs with AVX2 and FMA), "sse2", "neon" or "plain". In the log lines.
// TB_AI_SIMD=sse2 in the environment keeps SSE2 on an AVX2 CPU (tests)
const char* simd();

} // namespace ai_up
