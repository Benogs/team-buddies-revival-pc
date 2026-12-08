// buddies.cpp - the game's buddy and crate from the player's disc, drawn in software (see buddies.h).
//
// The disc: ISO 9660 in 2352-byte sectors (mode 1 or 2) or 2048-byte ones; BUDDIES.DAT's index is its first 6
// sectors ("BD", u16 entries, then u32 first sector (from the DAT's) and u32 size each). The entries are BINDs
// (u32 'BIND', u32 n, n x (char[32] name, u32 offset, u32 size)): the buddy's has BUDDY.LOD and BUDDIEX.TIM (the
// memory card screen's: Europe entry 966), the crate's texture is UNICRATE.TIM in the effects BIND (entry 0).
// BUDDY.LOD as runtime/level_gen.cpp reads a .LOD (ENG 800AF284 / 800AFBF8): its first level of detail, 10 parts:
// 0 the body (textured), 1-4 the feet (heel and toe each), 5-6 and 7-8 the hands (fist and thumb), flat colours.
// BUDDIEX.TIM: 64 x 64 4-bit texels, 10 palettes: the nine teams (buddies.h Team) and a white one; the face is
// texels (21..42, 33..41), the eyes (24..35, 36..40).
//
// Drawing: the scene's triangles go to a sample grid of 2 x 2 (3 x 3 under 1.25 pixels a DIP) samples a pixel,
// nearest wins; then each sample is lit (a key light from the top left, a fill from the right, the sky above, the
// launcher's green from behind on the edges, a highlight on the plastic) with normals smoothed across each part's
// rounded faces, textured with sharp bilinear filtering (crisp texels, smooth steps between them), and darkened
// where a shadow falls on a level surface or the ground (the ground itself is not drawn: its shadows are). The
// samples average into a picture with alpha, premultiplied.
#include "buddies.h"
#include "plat.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <memory>
#include <mutex>

namespace buddies {
namespace {

typedef uint8_t u8;
typedef uint16_t u16;

// ---------------------------------------------------------------- the disc
struct Disc {
    FILE* f = nullptr;
    uint64_t start = 0;
    bool raw = true;  // 2352-byte sectors
    int data = 24;    // the 2048 bytes' place in a raw sector
    ~Disc() { if (f) fclose(f); }
    bool seek(uint64_t at) {
#ifdef _WIN32
        return _fseeki64(f, (long long)at, SEEK_SET) == 0;
#else
        return fseeko(f, (off_t)at, SEEK_SET) == 0;
#endif
    }
    bool sector(uint32_t lba, u8* out) { // its 2048 data bytes
        return seek(start + (uint64_t)lba * (raw ? 2352 : 2048) + (raw ? data : 0)) && fread(out, 1, 2048, f) == 2048;
    }
    bool open(const std::wstring& path, uint64_t at) {
        f = plat::open_file(path, "rb");
        if (!f) return false;
        start = at;
        u8 s[2352];
        static const u8 sync[12] = {0, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0};
        if (seek(start + 16 * 2352) && fread(s, 1, 2352, f) == 2352 && memcmp(s, sync, 12) == 0) {
            raw = true;
            data = s[15] == 1 ? 16 : 24;
            if (memcmp(s + data + 1, "CD001", 5) == 0) return true;
        }
        raw = false;
        return seek(start + 16 * 2048) && fread(s, 1, 2048, f) == 2048 && memcmp(s + 1, "CD001", 5) == 0;
    }
    bool read(uint32_t lba, uint32_t size, std::vector<u8>& out) {
        out.assign(((size_t)size + 2047) / 2048 * 2048, 0);
        for (uint32_t i = 0; i * 2048 < size; i++)
            if (!sector(lba + i, &out[(size_t)i * 2048])) return false;
        out.resize(size);
        return true;
    }
};

uint32_t w16(const u8* p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8; }
uint32_t w32(const u8* p) { return w16(p) | w16(p + 2) << 16; }

std::string upper_name(const u8* p, size_t n) { // a BIND part's or a file's name: no leading '\', upper case
    std::string s;
    for (size_t i = 0; i < n && p[i]; i++) s += (char)toupper(p[i]);
    while (!s.empty() && s[0] == '\\') s.erase(0, 1);
    return s;
}

// a file in the disc's root folder
bool find_file(Disc& d, const char* name, uint32_t& lba, uint32_t& size) {
    u8 pvd[2048];
    if (!d.sector(16, pvd)) return false;
    const uint32_t root = w32(pvd + 156 + 2), rsize = w32(pvd + 156 + 10);
    std::vector<u8> dir;
    if (rsize > (1u << 20) || !d.read(root, rsize, dir)) return false;
    for (size_t p = 0; p < dir.size();) {
        const u8 len = dir[p];
        if (!len) { p = (p / 2048 + 1) * 2048; continue; }
        if (p + 33 > dir.size() || p + len > dir.size()) break;
        std::string n = upper_name(&dir[p + 33], dir[p + 32]);
        n = n.substr(0, n.find(';'));
        if (n == name) { lba = w32(&dir[p + 2]); size = w32(&dir[p + 10]); return true; }
        p += len;
    }
    return false;
}

struct Part { std::string name; std::vector<u8> data; };

// a BIND entry whose parts include every name of want (the first sector is enough to tell); `first` is tried first
bool find_bind(Disc& d, uint32_t dat, const std::vector<u8>& index, std::initializer_list<const char*> want, uint32_t first,
               std::vector<Part>& out) {
    const uint32_t n = w16(&index[2]);
    auto try_entry = [&](uint32_t i) {
        if (i >= n || 4 + 8 * ((size_t)i + 1) + 4 > index.size()) return false;
        const uint32_t st = w32(&index[4 + 8 * (size_t)i]), size = w32(&index[8 + 8 * (size_t)i]);
        if (size < 64 || size > (4u << 20)) return false;
        u8 s[2048];
        if (!d.sector(dat + st, s) || memcmp(s, "BIND", 4) != 0) return false;
        const uint32_t k = w32(s + 4);
        if (k == 0 || k > 1000 || 8 + 40 * (size_t)k > size) return false;
        std::vector<u8> table; // the part names (a long list goes past the first sector)
        if (!d.read(dat + st, 8 + 40 * k, table)) return false;
        for (const char* w : want) {
            bool has = false;
            for (uint32_t j = 0; j < k && !has; j++) has = upper_name(&table[8 + 40 * (size_t)j], 32) == w;
            if (!has) return false;
        }
        std::vector<u8> all;
        if (!d.read(dat + st, size, all)) return false;
        out.clear();
        for (uint32_t j = 0; j < k; j++) {
            if (8 + 40 * ((size_t)j + 1) > all.size()) return false;
            const u8* e = &all[8 + 40 * (size_t)j];
            const uint32_t off = w32(e + 32), sz = w32(e + 36);
            if (off > all.size() || sz > all.size() - off) return false;
            out.push_back({upper_name(e, 32), std::vector<u8>(all.begin() + off, all.begin() + off + sz)});
        }
        return true;
    };
    if (try_entry(first)) return true;
    for (uint32_t i = 0; i < n; i++)
        if (i != first && try_entry(i)) return true;
    return false;
}

const std::vector<u8>* part(const std::vector<Part>& ps, const char* name) {
    for (const Part& p : ps) if (p.name == name) return &p.data;
    return nullptr;
}

// ---------------------------------------------------------------- the model
struct Tex {
    int w = 0, h = 0;
    std::vector<float> rgb; // w x h x 3, 0..1
};

// a TIM with a palette (4- or 8-bit) as palette indices, and its palettes as colours
bool tim_indices(const std::vector<u8>& t, int& w, int& h, std::vector<u8>& idx, std::vector<std::vector<float>>& pals) {
    if (t.size() < 20 || w32(&t[0]) != 0x10) return false;
    const uint32_t flags = w32(&t[4]), bpp = flags & 7;
    if (!(flags & 8) || bpp > 1) return false;
    const uint32_t clen = w32(&t[8]), cw = w16(&t[16]), ch = w16(&t[18]);
    if (clen < 12 || 20 + 2 * (size_t)cw * ch > t.size() || 8 + (size_t)clen + 12 > t.size()) return false;
    pals.assign(ch, std::vector<float>(cw * 3));
    for (uint32_t p = 0; p < ch; p++)
        for (uint32_t i = 0; i < cw; i++) {
            const uint32_t c = w16(&t[20 + 2 * ((size_t)p * cw + i)]);
            pals[p][i * 3 + 0] = (c & 31) / 31.0f;
            pals[p][i * 3 + 1] = (c >> 5 & 31) / 31.0f;
            pals[p][i * 3 + 2] = (c >> 10 & 31) / 31.0f;
        }
    const size_t io = 8 + clen;
    w = (int)w16(&t[io + 8]) * (bpp ? 2 : 4);
    h = (int)w16(&t[io + 10]);
    if (w <= 0 || h <= 0 || io + 12 + (size_t)w * h / (bpp ? 1 : 2) > t.size()) return false;
    idx.resize((size_t)w * h);
    for (size_t i = 0; i < idx.size(); i++) {
        const u8 b = t[io + 12 + (bpp ? i : i / 2)];
        idx[i] = bpp ? b : (i & 1 ? b >> 4 : b & 15);
        if (idx[i] * 3 >= (int)cw * 3) return false;
    }
    return true;
}

Tex make_tex(int w, int h, const std::vector<u8>& idx, const std::vector<float>& pal) {
    Tex t;
    t.w = w;
    t.h = h;
    t.rgb.resize((size_t)w * h * 3);
    for (size_t i = 0; i < idx.size(); i++)
        for (int c = 0; c < 3; c++) t.rgb[i * 3 + c] = pal[idx[i] * 3 + c];
    return t;
}

struct V3 { float x = 0, y = 0, z = 0; };
V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
V3 operator*(V3 a, float k) { return {a.x * k, a.y * k, a.z * k}; }
float dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
V3 cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
V3 norm(V3 a) { const float l = std::sqrt(dot(a, a)); return l > 1e-12f ? a * (1 / l) : V3{0, 1, 0}; }

struct Tri {
    V3 p[3], n[3];       // model space: corners and their smoothed normals
    float u[3] = {}, v[3] = {};
    bool tex = false;    // textured (else flat in the part's colour)
    int part = 0;
};

// what a surface is made of
enum Mat { M_BODY, M_FOOT, M_HAND, M_CRATE };

struct Model {
    std::vector<Tri> buddy;
    Tex team[TEAMS][2];  // [team][eyes shut]
    Tex crate;
    std::vector<Tri> box; // the crate: a cube of edge 1, bottom at 0
};

std::mutex s_lock;
std::unique_ptr<Model> s_pending; // load()'s, until take()
std::unique_ptr<Model> s_model;

// the .LOD's first level of detail as triangles
bool parse_lod(const std::vector<u8>& b, std::vector<Tri>& out, std::string& err) {
    auto need = [&](size_t o, size_t n) { return o + n <= b.size(); };
    if (!need(0, 44) || w16(&b[32]) == 0) { err = "BUDDY.LOD is too short"; return false; }
    const size_t hlen = w32(&b[36]), nparts = w16(&b[42]);
    size_t p = 36 + hlen;
    const double tau = 6.283185307179586;
    for (size_t k = 0; k < nparts; k++) {
        if (!need(p, 40)) { err = "BUDDY.LOD: a part is cut off"; return false; }
        const uint32_t plen = w32(&b[p]), w0 = w32(&b[p + 4]), w1 = w32(&b[p + 8]);
        if (!need(p + plen, 4)) { err = "BUDDY.LOD: a part is cut off"; return false; }
        const uint32_t dsize = w32(&b[p + plen]);
        const size_t s0 = p + plen + 4;
        if (!need(s0, dsize)) { err = "BUDDY.LOD: a part is cut off"; return false; }
        // its place: angles in 4096ths of a turn, R = Rz Ry Rx of their negatives; a 13-bit signed offset each way
        const double ax = -(double)(((w0 >> 16) & 255) << 4) * tau / 4096, ay = -(double)(((w0 >> 8) & 255) << 4) * tau / 4096,
                     az = -(double)((w0 & 255) << 4) * tau / 4096;
        const double cx = cos(ax), sx = sin(ax), cy = cos(ay), sy = sin(ay), cz = cos(az), sz = sin(az);
        const double r[3][3] = {{cz * cy, cz * sy * sx - sz * cx, cz * sy * cx + sz * sx},
                                {sz * cy, sz * sy * sx + cz * cx, sz * sy * cx - cz * sx},
                                {-sy, cy * sx, cy * cx}};
        auto sbits = [](uint32_t v, int n) { v &= (1u << n) - 1; return (int)(v >> (n - 1) ? (int)v - (1 << n) : (int)v); };
        const double t[3] = {(double)sbits(((w0 >> 30) & 1) << 12 | ((w0 >> 24) & 63) << 6 | w1 >> 26, 13), (double)sbits(w1 >> 13, 13),
                             (double)sbits(w1, 13)};
        V3 slot[64];
        bool full[64] = {};
        for (size_t s = s0; s + 4 <= s0 + dsize;) {
            const uint32_t cmd = w32(&b[s]);
            if (cmd == 0) break;
            const uint32_t f[4] = {cmd & 63, cmd >> 6 & 63, cmd >> 12 & 63, cmd >> 18 & 63};
            if (!(cmd >> 31)) { // three vertices into slots
                if (s + 40 > s0 + dsize) break;
                auto sv = [&](size_t o) { return (double)(int16_t)w16(&b[s + o]); };
                const double v[3][3] = {{sv(4), sv(6), sv(36)}, {sv(8), sv(10), sv(16)}, {sv(12), sv(14), sv(18)}};
                for (int q = 0; q < 3; q++) {
                    double w[3];
                    for (int i = 0; i < 3; i++) w[i] = r[i][0] * v[q][0] + r[i][1] * v[q][1] + r[i][2] * v[q][2] + t[i];
                    slot[f[q]] = {(float)w[0], (float)-w[1], (float)w[2]}; // the game's y is down
                    full[f[q]] = true;
                }
                s += 40;
                continue;
            }
            const int n = f[3] ? 4 : 3;
            const bool tex = cmd >> 30 & 1;
            if (s + (tex ? 12 : 4) > s0 + dsize) break;
            bool ok = true;
            for (int q = 0; q < n; q++) ok = ok && full[f[q]];
            if (!ok) { err = "BUDDY.LOD: a polygon on an empty slot"; return false; }
            float uv[4][2] = {};
            if (tex)
                for (int q = 0; q < n; q++) { uv[q][0] = b[s + 4 + 2 * q]; uv[q][1] = b[s + 5 + 2 * q]; }
            s += tex ? 12 : 4;
            static const int sets[2][3] = {{0, 1, 2}, {1, 3, 2}};
            for (int hh = 0; hh < n - 2; hh++) {
                Tri tr;
                for (int q = 0; q < 3; q++) {
                    const int c = sets[hh][q];
                    tr.p[q] = slot[f[c]];
                    tr.u[q] = uv[c][0];
                    tr.v[q] = uv[c][1];
                }
                tr.tex = tex;
                tr.part = (int)k;
                out.push_back(tr);
            }
        }
        p = s0 + (dsize & ~1u);
    }
    if (out.size() < 20) { err = "BUDDY.LOD has too few polygons"; return false; }
    return true;
}

// normals: each face's points outward from its part's middle; a corner takes the faces around it that bend less
// than about 60 degrees from its own (the rounded body and fists come out smooth, a crease stays sharp)
void smooth(std::vector<Tri>& tris) {
    const size_t n = tris.size();
    std::vector<V3> fn(n), mid(64);
    std::vector<int> cnt(64);
    for (const Tri& t : tris) {
        if (t.part < 0 || t.part >= 64) continue;
        for (int q = 0; q < 3; q++) mid[t.part] = mid[t.part] + t.p[q];
        cnt[t.part] += 3;
    }
    for (int k = 0; k < 64; k++) if (cnt[k]) mid[k] = mid[k] * (1.0f / cnt[k]);
    for (size_t i = 0; i < n; i++) {
        const Tri& t = tris[i];
        V3 c = cross(t.p[1] - t.p[0], t.p[2] - t.p[0]); // its length is twice the area: a weight
        const V3 centre = (t.p[0] + t.p[1] + t.p[2]) * (1.0f / 3);
        if (dot(c, centre - mid[std::clamp(t.part, 0, 63)]) < 0) c = c * -1;
        fn[i] = c;
    }
    for (size_t i = 0; i < n; i++) {
        const V3 own = norm(fn[i]);
        for (int q = 0; q < 3; q++) {
            V3 sum;
            for (size_t j = 0; j < n; j++) {
                if (tris[j].part != tris[i].part) continue;
                bool shares = false;
                for (int r = 0; r < 3 && !shares; r++) {
                    const V3 d = tris[j].p[r] - tris[i].p[q];
                    shares = dot(d, d) < 1.0f;
                }
                if (shares && dot(norm(fn[j]), own) > 0.5f) sum = sum + fn[j];
            }
            tris[i].n[q] = norm(sum);
        }
    }
}

void make_box(std::vector<Tri>& box) {
    // six faces of the unit cube (x, z -0.5..0.5, y 0..1), each the whole texture
    static const float c[6][4][3] = {
        {{-.5f, 1, .5f}, {.5f, 1, .5f}, {-.5f, 0, .5f}, {.5f, 0, .5f}},       // front (+z)
        {{.5f, 1, -.5f}, {-.5f, 1, -.5f}, {.5f, 0, -.5f}, {-.5f, 0, -.5f}},   // back
        {{.5f, 1, .5f}, {.5f, 1, -.5f}, {.5f, 0, .5f}, {.5f, 0, -.5f}},       // right
        {{-.5f, 1, -.5f}, {-.5f, 1, .5f}, {-.5f, 0, -.5f}, {-.5f, 0, .5f}},   // left
        {{-.5f, 1, -.5f}, {.5f, 1, -.5f}, {-.5f, 1, .5f}, {.5f, 1, .5f}},     // top
        {{-.5f, 0, .5f}, {.5f, 0, .5f}, {-.5f, 0, -.5f}, {.5f, 0, -.5f}},     // bottom
    };
    static const float n[6][3] = {{0, 0, 1}, {0, 0, -1}, {1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}};
    static const float uv[4][2] = {{0, 0}, {64, 0}, {0, 64}, {64, 64}};
    static const int sets[2][3] = {{0, 1, 2}, {1, 3, 2}};
    for (int f = 0; f < 6; f++)
        for (int h = 0; h < 2; h++) {
            Tri t;
            for (int q = 0; q < 3; q++) {
                const int k = sets[h][q];
                t.p[q] = {c[f][k][0], c[f][k][1], c[f][k][2]};
                t.n[q] = {n[f][0], n[f][1], n[f][2]};
                t.u[q] = uv[k][0];
                t.v[q] = uv[k][1];
            }
            t.tex = true;
            t.part = 100;
            box.push_back(t);
        }
}

// ---------------------------------------------------------------- drawing
struct RTri {                 // a triangle of the scene, ready to draw
    float sx[3], sy[3], d[3]; // sample grid position, depth (more is nearer)
    V3 w[3], n[3];            // world corners and normals
    float u[3], v[3];
    const Tex* tex;           // null: flat
    Mat mat;
    float sharp;              // samples per texel along an edge: how crisp the texels stay
    float umin, umax, vmin, vmax;
};

struct Shadow { float x, z, y, rx, rz, k; };

struct Slot {
    std::vector<uint32_t> px;
    int w = 0, h = 0;
    std::vector<float> key;
};
Slot s_slots[16];

V3 rot_y(V3 p, float c, float s) { return {p.x * c + p.z * s, p.y, -p.x * s + p.z * c}; }
V3 rot_z(V3 p, float c, float s) { return {p.x * c - p.y * s, p.x * s + p.y * c, p.z}; }

const float kGreen[3] = {0.29f, 0.87f, 0.50f}; // col::primary: the launcher's light from behind

float ipow(float x, int n) { // x^n for a whole n, by squaring
    float r = 1;
    for (; n; n >>= 1, x *= x)
        if (n & 1) r *= x;
    return r;
}

void shade(const RTri& t, float b0, float b1, float b2, float cp, float sp, const std::vector<Shadow>& shadows, float out[3]) {
    const float u = b0 * t.u[0] + b1 * t.u[1] + b2 * t.u[2], v = b0 * t.v[0] + b1 * t.v[1] + b2 * t.v[2];
    V3 nw = norm(t.n[0] * b0 + t.n[1] * b1 + t.n[2] * b2);
    const V3 wp = t.w[0] * b0 + t.w[1] * b1 + t.w[2] * b2;
    // the camera's view of the normal (it looks down at the pitch)
    V3 n = {nw.x, nw.y * cp - nw.z * sp, nw.y * sp + nw.z * cp};
    if (n.z < 0) n = norm({n.x, n.y, 0.05f}); // a smoothed normal past the edge: as on the edge
    float base[3];
    float ks = 0.35f;
    int shin = 28;
    if (t.tex) {
        // sharp bilinear: whole texels with a smooth step a sample or so wide between them, inside the polygon's
        // own texels (no colour of the next one in the texture bleeds in)
        auto axis = [&](float c, float lo, float hi, int size, int& i0, int& i1, float& f) {
            float x = c - 0.5f;
            float fl = std::floor(x);
            f = std::clamp((x - fl - 0.5f) * t.sharp + 0.5f, 0.0f, 1.0f);
            const int a = (int)std::max(0.0f, lo), b = std::max(a, (int)std::min((float)size - 1, hi - 1));
            i0 = std::clamp((int)fl, a, b);
            i1 = std::clamp((int)fl + 1, a, b);
        };
        int x0, x1, y0, y1;
        float fx, fy;
        axis(u, t.umin, t.umax, t.tex->w, x0, x1, fx);
        axis(v, t.vmin, t.vmax, t.tex->h, y0, y1, fy);
        const float* p = t.tex->rgb.data();
        const int W = t.tex->w;
        for (int c = 0; c < 3; c++) {
            const float a = p[(y0 * W + x0) * 3 + c] * (1 - fx) + p[(y0 * W + x1) * 3 + c] * fx;
            const float bb = p[(y1 * W + x0) * 3 + c] * (1 - fx) + p[(y1 * W + x1) * 3 + c] * fx;
            base[c] = a * (1 - fy) + bb * fy;
        }
        if (t.mat == M_CRATE) { ks = 0.12f; shin = 16; }
        else { ks = 0.42f; shin = 36; }
    } else if (t.mat == M_FOOT) { // glossy black boots
        base[0] = base[1] = base[2] = 0.13f;
        ks = 0.75f;
        shin = 30;
    } else {
        base[0] = base[1] = base[2] = 0.93f;
        ks = 0.22f;
        shin = 18;
    }
    static const V3 key = norm({-0.45f, 0.72f, 0.55f}), fill = norm({0.75f, 0.1f, 0.45f}), half = norm(key + V3{0, 0, 1});
    const float amb = 0.34f + 0.12f * n.y;
    const float dk = std::max(0.0f, dot(n, key)), df = std::max(0.0f, dot(n, fill));
    const float light = amb + 0.72f * dk + 0.2f * df;
    const float spec = ks * ipow(std::max(0.0f, dot(n, half)), shin);
    const float rim = [](float e) { return e * e * e; }(1 - std::clamp(n.z, 0.0f, 1.0f)) * 0.55f;
    float dark = 1;
    for (const Shadow& s : shadows) {
        if (nw.y < 0.7f || std::fabs(wp.y - s.y) > 6) continue;
        const float dx = (wp.x - s.x) / s.rx, dz = (wp.z - s.z) / s.rz, d2 = dx * dx + dz * dz;
        if (d2 < 1) dark *= 1 - s.k * (1 - d2) * (1 - d2);
    }
    for (int c = 0; c < 3; c++) out[c] = std::min(1.0f, (base[c] * light + spec + rim * kGreen[c]) * dark);
}

} // namespace

// ---------------------------------------------------------------- loading
bool load(const std::wstring& bin, uint64_t start, std::string& err) {
    Disc d;
    if (!d.open(bin, start)) { err = "not a disc image"; return false; }
    uint32_t dat, dsize;
    if (!find_file(d, "BUDDIES.DAT", dat, dsize)) { err = "no BUDDIES.DAT"; return false; }
    std::vector<u8> index;
    if (!d.read(dat, 6 * 2048, index) || memcmp(index.data(), "BD", 2) != 0) { err = "BUDDIES.DAT has no index"; return false; }
    std::vector<Part> bud, fx;
    if (!find_bind(d, dat, index, {"BUDDY.LOD", "BUDDIEX.TIM"}, 966, bud)) { err = "no buddy on the disc"; return false; }
    auto m = std::make_unique<Model>();
    if (!parse_lod(*part(bud, "BUDDY.LOD"), m->buddy, err)) return false;
    smooth(m->buddy);
    int w, h;
    std::vector<u8> idx;
    std::vector<std::vector<float>> pals;
    if (!tim_indices(*part(bud, "BUDDIEX.TIM"), w, h, idx, pals) || w != 64 || h != 64 || pals.size() < TEAMS || pals[0].size() < 48) {
        err = "BUDDIEX.TIM is not the one expected";
        return false;
    }
    std::vector<u8> shut = idx; // the eyes shut: the eye whites all over, a dark line across each
    for (int y = 36; y <= 40; y++)
        for (int x = 24; x <= 35; x++) shut[y * 64 + x] = y == 38 && ((x >= 25 && x <= 28) || (x >= 31 && x <= 34)) ? 4 : 15;
    for (int t = 0; t < TEAMS; t++) {
        m->team[t][0] = make_tex(w, h, idx, pals[t]);
        m->team[t][1] = make_tex(w, h, shut, pals[t]);
    }
    // the crate's texture (the effects BIND, entry 0): without it the crates are left out
    if (find_bind(d, dat, index, {"UNICRATE.TIM"}, 0, fx)) {
        int cw, ch;
        std::vector<u8> ci;
        std::vector<std::vector<float>> cp;
        if (tim_indices(*part(fx, "UNICRATE.TIM"), cw, ch, ci, cp) && !cp.empty()) {
            m->crate = make_tex(cw, ch, ci, cp[0]);
            make_box(m->box);
        }
    }
    std::lock_guard<std::mutex> g(s_lock);
    s_pending = std::move(m);
    return true;
}

bool take() {
    std::lock_guard<std::mutex> g(s_lock);
    if (!s_pending) return false;
    s_model = std::move(s_pending);
    for (Slot& s : s_slots) s.key.clear();
    return true;
}

bool ready() { return s_model != nullptr; }

void drop() {
    std::lock_guard<std::mutex> g(s_lock);
    s_pending.reset();
    s_model.reset();
}

Rc bounds(Rc r, const View& v, const Thing& t) {
    const float cp = std::cos(v.pitch), sp = std::sin(v.pitch);
    const float sy0 = t.y * cp - t.z * sp, sy1 = (t.y + 500) * cp - t.z * sp;
    const float x0 = r.x + (t.x - 230 - v.left) * v.scale, x1 = r.x + (t.x + 230 - v.left) * v.scale;
    return {x0, r.b() - (sy1 - v.bottom) * v.scale, x1 - x0, (sy1 - sy0) * v.scale};
}

void draw(int slot, Rc r, const View& v, const std::vector<Thing>& things, float opacity) {
    if (!s_model || slot < 0 || slot >= 16 || r.w <= 1 || r.h <= 1 || opacity <= 0) return;
    const Model& m = *s_model;
    const float ps = ui::pixel_scale();
    // whole device pixels
    const float X0 = std::floor(r.x * ps), Y0 = std::floor(r.y * ps), X1 = std::ceil(r.r() * ps), Y1 = std::ceil(r.b() * ps);
    const int pw = (int)(X1 - X0), ph = (int)(Y1 - Y0);
    if (pw <= 0 || ph <= 0 || pw > 4096 || ph > 4096) return;
    const Rc pr = {X0 / ps, Y0 / ps, pw / ps, ph / ps};
    Slot& sl = s_slots[slot];
    std::vector<float> key = {pr.x, pr.y, pr.w, pr.h, ps, v.left, v.bottom, v.scale, v.pitch};
    for (const Thing& t : things)
        key.insert(key.end(), {(float)t.kind, t.x, t.y, t.z, t.yaw, t.tilt, t.size, (float)t.team, t.squash, t.hands, t.wave,
                               t.wiggle, (float)t.blink, t.shadow, t.ground});
    if (key != sl.key) {
        sl.key = key;
        const int ss = ps < 1.25f ? 3 : 2, gw = pw * ss, gh = ph * ss;
        const float cp = std::cos(v.pitch), sp = std::sin(v.pitch);
        // a world point's place on the sample grid: x along, the camera's up, and its depth
        const float k = v.scale * ps * ss; // samples per unit
        const float ox = (r.x * ps - X0) * ss, oy = (r.b() * ps - Y0) * ss;
        auto to_grid = [&](V3 w, float& gx, float& gy, float& dd) {
            const float up = w.y * cp - w.z * sp;
            gx = ox + (w.x - v.left) * k;
            gy = oy - (up - v.bottom) * k;
            dd = w.y * sp + w.z * cp;
        };
        std::vector<RTri> rt;
        std::vector<Shadow> shadows;
        for (const Thing& t : things) {
            const bool crate = t.kind == 1;
            if (crate && m.box.empty()) continue;
            const float cy = std::cos(t.yaw), sy = std::sin(t.yaw), ct = std::cos(t.tilt), st = std::sin(t.tilt);
            const float wc = std::cos(t.wave * 1.65f + t.wiggle), ws = std::sin(t.wave * 1.65f + t.wiggle);
            const float sxz = 1 + t.squash * 0.5f, syy = 1 - t.squash;
            const std::vector<Tri>& src = crate ? m.box : m.buddy;
            const float edge = 400 * t.size;
            for (const Tri& tr : src) {
                RTri o;
                for (int q = 0; q < 3; q++) {
                    V3 p = tr.p[q], n = tr.n[q];
                    if (crate) p = p * edge;
                    else {
                        if (tr.part >= 5 && tr.part <= 8) p.y += t.hands;
                        if ((tr.part == 5 || tr.part == 6) && (t.wave != 0 || t.wiggle != 0)) { // about its shoulder
                            const V3 sh = {110, 300 + t.hands, 0};
                            p = rot_z(p - sh, wc, ws) + sh;
                            n = rot_z(n, wc, ws);
                        }
                        p = {p.x * sxz, p.y * syy, p.z * sxz};
                        p = rot_z(p, ct, -st); // leaning right: the top goes right
                        n = rot_z(n, ct, -st);
                    }
                    p = rot_y(p, cy, sy);
                    n = rot_y(n, cy, sy);
                    o.w[q] = p + V3{t.x, t.y, t.z};
                    o.n[q] = n;
                    o.u[q] = tr.u[q];
                    o.v[q] = tr.v[q];
                    to_grid(o.w[q], o.sx[q], o.sy[q], o.d[q]);
                }
                o.tex = crate ? &m.crate : tr.tex ? &m.team[std::clamp(t.team, 0, TEAMS - 1)][t.blink ? 1 : 0] : nullptr;
                o.mat = crate ? M_CRATE : tr.part >= 1 && tr.part <= 4 ? M_FOOT : tr.part >= 5 ? M_HAND : M_BODY;
                o.umin = std::min({o.u[0], o.u[1], o.u[2]});
                o.umax = std::max({o.u[0], o.u[1], o.u[2]});
                o.vmin = std::min({o.v[0], o.v[1], o.v[2]});
                o.vmax = std::max({o.v[0], o.v[1], o.v[2]});
                const float area = std::fabs((o.sx[1] - o.sx[0]) * (o.sy[2] - o.sy[0]) - (o.sx[2] - o.sx[0]) * (o.sy[1] - o.sy[0]));
                const float uva = std::fabs((o.u[1] - o.u[0]) * (o.v[2] - o.v[0]) - (o.u[2] - o.u[0]) * (o.v[1] - o.v[0]));
                o.sharp = uva > 0.01f ? std::max(1.0f, std::sqrt(area / uva) / ss * 1.5f) : 1.0f;
                rt.push_back(o);
            }
            if (t.shadow > 0)
                shadows.push_back({t.x, t.z, t.ground, crate ? edge * 0.62f : 215.0f, crate ? edge * 0.5f : 140.0f, t.shadow});
        }
        // what is drawn at all: the triangles' boxes and the shadows on the ground, in whole pixels (only that part of
        // the grid is cleared, drawn and lit)
        struct Box { int x0, y0, x1, y1; };
        std::vector<Box> boxes(rt.size());
        int ux0 = gw, uy0 = gh, ux1 = -1, uy1 = -1;
        auto grow = [&](float a0, float b0, float a1, float b1_) {
            ux0 = std::min(ux0, std::max(0, (int)std::floor(a0)));
            uy0 = std::min(uy0, std::max(0, (int)std::floor(b0)));
            ux1 = std::max(ux1, std::min(gw - 1, (int)std::ceil(a1)));
            uy1 = std::max(uy1, std::min(gh - 1, (int)std::ceil(b1_)));
        };
        for (size_t i = 0; i < rt.size(); i++) {
            const RTri& t = rt[i];
            Box& b = boxes[i];
            b.x0 = std::max(0, (int)std::floor(std::min({t.sx[0], t.sx[1], t.sx[2]})));
            b.x1 = std::min(gw - 1, (int)std::ceil(std::max({t.sx[0], t.sx[1], t.sx[2]})));
            b.y0 = std::max(0, (int)std::floor(std::min({t.sy[0], t.sy[1], t.sy[2]})));
            b.y1 = std::min(gh - 1, (int)std::ceil(std::max({t.sy[0], t.sy[1], t.sy[2]})));
            if (b.x0 <= b.x1 && b.y0 <= b.y1) grow((float)b.x0, (float)b.y0, (float)b.x1, (float)b.y1);
        }
        float gsx0 = 1e30f, gsy0 = 1e30f, gsx1 = -1e30f, gsy1 = -1e30f; // where the ground has shadows
        if (sp > 0.01f)
            for (const Shadow& s : shadows) {
                if (std::fabs(s.y) > 1) continue;
                float ax, ay, bx, by, dd;
                to_grid({s.x - s.rx, 0, s.z + s.rz}, ax, ay, dd);
                to_grid({s.x + s.rx, 0, s.z - s.rz}, bx, by, dd);
                grow(ax, std::min(ay, by), bx, std::max(ay, by));
                gsx0 = std::min(gsx0, ax);
                gsx1 = std::max(gsx1, bx);
                gsy0 = std::min(gsy0, std::min(ay, by));
                gsy1 = std::max(gsy1, std::max(ay, by));
            }
        if (ux1 < ux0 || uy1 < uy0) { ux0 = uy0 = 0; ux1 = uy1 = -1; }
        else { // whole pixels
            ux0 = ux0 / ss * ss;
            uy0 = uy0 / ss * ss;
            ux1 = std::min(gw - 1, (ux1 / ss + 1) * ss - 1);
            uy1 = std::min(gh - 1, (uy1 / ss + 1) * ss - 1);
        }
        // nearest wins: each sample keeps its triangle and where in it (the grids stay for the next frame)
        static std::vector<float> depth, b1, b2;
        static std::vector<int> tri;
        depth.resize((size_t)gw * gh);
        b1.resize((size_t)gw * gh);
        b2.resize((size_t)gw * gh);
        tri.resize((size_t)gw * gh);
        for (int y = uy0; y <= uy1; y++) {
            std::fill(depth.begin() + (size_t)y * gw + ux0, depth.begin() + (size_t)y * gw + ux1 + 1, -1e30f);
            std::fill(tri.begin() + (size_t)y * gw + ux0, tri.begin() + (size_t)y * gw + ux1 + 1, -1);
        }
        for (size_t i = 0; i < rt.size(); i++) {
            const RTri& t = rt[i];
            const Box& b = boxes[i];
            const float ar = (t.sx[1] - t.sx[0]) * (t.sy[2] - t.sy[0]) - (t.sx[2] - t.sx[0]) * (t.sy[1] - t.sy[0]);
            if (std::fabs(ar) < 1e-6f || b.x0 > b.x1 || b.y0 > b.y1) continue;
            if (ar > 0 && t.mat != M_CRATE) continue; // a buddy's back: its triangles all turn one way round, as the game culls them
            const float inv = 1 / ar;
            // the corners' weights at a sample, a step to the right adding the same each time
            const float e1x = (t.sy[2] - t.sy[0]) * inv, e2x = -(t.sy[1] - t.sy[0]) * inv;
            const float dd0 = t.d[0], dd1 = t.d[1] - t.d[0], dd2 = t.d[2] - t.d[0];
            for (int y = b.y0; y <= b.y1; y++) {
                const float py = y + 0.5f, px = b.x0 + 0.5f;
                float l1 = ((t.sx[2] - t.sx[0]) * (py - t.sy[0]) - (px - t.sx[0]) * (t.sy[2] - t.sy[0])) * -inv;
                float l2 = ((t.sx[1] - t.sx[0]) * (py - t.sy[0]) - (px - t.sx[0]) * (t.sy[1] - t.sy[0])) * inv;
                size_t at = (size_t)y * gw + b.x0;
                for (int x = b.x0; x <= b.x1; x++, at++, l1 += e1x, l2 += e2x) {
                    if (l1 < 0 || l2 < 0 || l1 + l2 > 1) continue;
                    const float dd = dd0 + l1 * dd1 + l2 * dd2;
                    if (dd <= depth[at]) continue;
                    depth[at] = dd;
                    tri[at] = (int)i;
                    b1[at] = l1;
                    b2[at] = l2;
                }
            }
        }
        // light each pixel once per triangle in it, where its samples of that triangle are, weighed by how many there
        // are (the edges stay as smooth as with a light for each sample); the ground's shadows once at its middle
        sl.w = pw;
        sl.h = ph;
        sl.px.assign((size_t)pw * ph, 0);
        const float inv_n = 1.0f / (ss * ss);
        for (int py = uy0 / ss; uy1 >= uy0 && py <= uy1 / ss; py++)
            for (int pxx = ux0 / ss; pxx <= ux1 / ss; pxx++) {
                int ids[9], cnt[9], ng = 0, bg = 0;
                float s1[9], s2[9];
                for (int j = 0; j < ss; j++)
                    for (int i = 0; i < ss; i++) {
                        const size_t at = (size_t)(py * ss + j) * gw + pxx * ss + i;
                        const int ti = tri[at];
                        if (ti < 0) { bg++; continue; }
                        int g = 0;
                        while (g < ng && ids[g] != ti) g++;
                        if (g == ng) { ids[g] = ti; cnt[g] = 0; s1[g] = s2[g] = 0; ng++; }
                        cnt[g]++;
                        s1[g] += b1[at];
                        s2[g] += b2[at];
                    }
                float acc[4] = {};
                for (int g = 0; g < ng; g++) {
                    float c[3];
                    const float l1 = s1[g] / cnt[g], l2 = s2[g] / cnt[g];
                    shade(rt[ids[g]], 1 - l1 - l2, l1, l2, cp, sp, shadows, c);
                    for (int q = 0; q < 3; q++) acc[q] += c[q] * cnt[g];
                    acc[3] += cnt[g];
                }
                const float gx = (pxx + 0.5f) * ss, gy = (py + 0.5f) * ss;
                if (bg && gx >= gsx0 - ss && gx <= gsx1 + ss && gy >= gsy0 - ss && gy <= gsy1 + ss) { // the ground (y = 0) there: its shadows
                    const float up = v.bottom + (oy - gy) / k, wx = v.left + (gx - ox) / k, wz = -up / sp;
                    float a = 0;
                    for (const Shadow& s : shadows) {
                        if (std::fabs(s.y) > 1) continue;
                        const float dx = (wx - s.x) / s.rx, dz = (wz - s.z) / s.rz, d2 = dx * dx + dz * dz;
                        if (d2 < 1) a = 1 - (1 - a) * (1 - s.k * (1 - d2) * (1 - d2));
                    }
                    acc[3] += a * bg; // black: no colour to add
                }
                if (acc[3] <= 0) continue;
                const uint32_t A = (uint32_t)std::lround(std::min(1.0f, acc[3] * inv_n) * 255);
                const uint32_t R = (uint32_t)std::lround(std::min(1.0f, acc[0] * inv_n) * 255);
                const uint32_t G = (uint32_t)std::lround(std::min(1.0f, acc[1] * inv_n) * 255);
                const uint32_t B = (uint32_t)std::lround(std::min(1.0f, acc[2] * inv_n) * 255);
                sl.px[(size_t)py * pw + pxx] = A << 24 | std::min(R, A) << 16 | std::min(G, A) << 8 | std::min(B, A);
            }
    }
    ui::image(sl.px.data(), sl.w, sl.h, pr, opacity);
}
} // namespace buddies
