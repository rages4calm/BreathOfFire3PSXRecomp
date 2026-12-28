/* The pieces of a map (bof3_scene.h). The records and tables are the game's own, named by bof3-decomp: Area_CellDrawRing
 * draws the ground and its walls, Area_CellDrawLayer what stands on the cells. */
#include "bof3_where.h"
#include "bof3_scene.h"
#include "gpu.h"
#include "mod_plugins.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

extern "C" uint8_t *memory_get_ram_ptr(void);

namespace {

constexpr uint32_t kMap = us(0x80104000), kThings = kMap + 0x24, kSides = us(0x8017F8E0);
constexpr uint32_t kFlags = us(0x80144E88), kSceneMode = us(0x8014933B), kScript = us(0x8014933C), kCellType = us(0x80143F03), kWorldMap = us(0x80143F02);
constexpr uint32_t kCounts = us(0x8017F79C), kCornerX = us(0x8017F7A8), kCornerY = us(0x8017F814), kHeights = us(0x8017F880), kTopV = us(0x8017F894),
                   kBottomV = us(0x8017F8A8), kLeftU = us(0x8017F8BC), kRightU = us(0x8017F8C8), kColours = us(0x8017F8D4);     /* g_SpriteCell... */
constexpr int kScale = 12, kWhole = 128;               /* half a cell is this many dots wide */
constexpr double kDown = 0.5, kUp = 1.2247;            /* seen from 30 degrees above */

uint32_t word(uint32_t at) { return psx_mod_read_word(at); }
int half(uint32_t at) { return (int16_t)psx_mod_read_half(at); }
int byte(uint32_t at) { return psx_mod_read_byte(at); }
int small(uint32_t at) { return (int8_t)psx_mod_read_byte(at); }
uint32_t section(uint32_t at) { return kMap + 4u * psx_mod_read_half(at); }

/* Area_TestCondition: whether a thing is there at this point of the story. */
bool there(uint32_t record) {
    const uint32_t say = psx_mod_read_half(record), kind = say >> 8, low = say & 255;
    switch (kind) {
    case 0xFF: return byte(kScript) != (int)(low & 1);
    case 0xFE: return low == (uint32_t)byte(kSceneMode);
    case 0xFD: return low != (uint32_t)byte(kCellType);
    case 0xFC: return low & 1;
    case 0xFB: return !(low & 1);                      /* as the camera stands when nobody turned it */
    case 0xFA: return true;
    default: break;
    }
    if (kind >= 0x40) return low & 1;
    const bool set = byte(kFlags + 8 * (kind & 0x1F) + low / 8) >> (low % 8) & 1;
    return kind < 0x20 ? set : !set;
}

/* The picture memory as it was when the menu opened. While the menu is being drawn nobody may ask the graphics card for it:
 * on a phone everything drawn after that would go into the picture memory itself. */
std::vector<uint16_t> s_kept;
bool s_from_kept = false;
uint16_t dot(int x, int y) { return s_from_kept ? s_kept[(size_t)(y & 511) * 1024 + (size_t)(x & 1023)] : gpu_vram_peek(x, y); }

/* A picture out of video memory, the way its four corners lie. */
uint16_t texture(Bof3Scene &s, uint64_t key, const Bof3TileTexture &t) {
    if (const auto found = s.known.find(key); found != s.known.end()) return found->second;
    const int px = (int)(t.page & 15) * 64, py = (int)(t.page >> 4 & 1) * 256, cx = (int)(t.clut & 63) * 16, cy = (int)(t.clut >> 6 & 511);
    const bool wide = t.page >> 7 & 1;                 /* 256 colours */
    int u[4], v[4];
    for (int i = 0; i < 4; ++i) { u[i] = (int)(t.uv[i] & 255); v[i] = (int)(t.uv[i] >> 8 & 255); }
    Bof3Texture out;
    out.w = (uint8_t)std::min(255, std::max(std::abs(u[1] - u[0]), std::abs(v[1] - v[0])) + 1);
    out.h = (uint8_t)std::min(255, std::max(std::abs(u[2] - u[0]), std::abs(v[2] - v[0])) + 1);
    out.px.reserve((size_t)out.w * out.h);
    for (int j = 0; j < out.h; ++j)
        for (int i = 0; i < out.w; ++i) {
            const double a = out.w > 1 ? (double)i / (out.w - 1) : 0, b = out.h > 1 ? (double)j / (out.h - 1) : 0;
            const auto mix = [&](const int (&c)[4]) { return (int)std::lround((c[0] * (1 - a) + c[1] * a) * (1 - b) + (c[2] * (1 - a) + c[3] * a) * b); };
            const int x = mix(u), y = mix(v);
            const uint16_t four = dot(px + (wide ? x / 2 : x / 4), py + y);
            out.px.push_back(dot(cx + (wide ? four >> (x & 1) * 8 & 255 : four >> (x & 3) * 4 & 15), cy));
        }
    const uint16_t number = (uint16_t)s.textures.size();
    if (number == 0xFFFF) return 0;
    s.textures.push_back(std::move(out));
    s.known[key] = number;
    return number;
}

struct Corner { int x, y, up; };

struct Taker {
    Bof3Scene &s;
    int x, y;
    bool world;
    uint8_t plant = 0;
    void piece(const Corner (&c)[4], uint16_t number, int order, uint32_t light, uint32_t look) {
        Bof3Piece p{};
        for (int i = 0; i < 4; ++i) { p.at[i][0] = (int16_t)c[i].x; p.at[i][1] = (int16_t)c[i].y; p.at[i][2] = (int16_t)c[i].up; }
        p.texture = number; p.x = (uint8_t)x; p.y = (uint8_t)y; p.order = (uint8_t)order; p.light = (uint8_t)light; p.look = (uint8_t)look; p.plant = plant;
        s.pieces.push_back(p);
    }
    void tile(const Corner (&c)[4], uint32_t part, int order) {
        if (world && bof3_unmade_tile(part)) return;
        piece(c, texture(s, part & ~0x00F8C000ull, bof3_tile_texture(part)), order, part >> 16 & 0xF8, (part >> 15 & 1) | (part >> 12 & 3) << 1);
    }
    /* four corners in a record: a byte each for where, a word for how high */
    void corners(uint32_t at, Corner (&c)[4]) const {
        for (int i = 0; i < 4; ++i, at += 4) c[i] = {x * kWhole + small(at + 3) * 2, y * kWhole + small(at + 2) * 2, -half(at)};
    }
};

} // namespace

void bof3_scene_keep() {
    gpu_vram_peek(0, 0);                               /* brings what only the graphics card has */
    s_kept.assign(gpu_get_vram(), gpu_get_vram() + 1024 * 512);
}
bool bof3_scene_from_kept(bool on) {
    if (on && s_kept.empty()) return false;
    s_from_kept = on;
    return true;
}

/* A cell x goes from 128 x - 64 to 128 x + 64. */
void bof3_scene_take(Bof3Scene &scene, int x, int y) {
    const int w = byte(kMap), h = byte(kMap + 1);
    if (x < 1 || y < 1 || x >= w - 1 || y >= h - 1) return;
    Taker t{scene, x, y, (byte(kWorldMap) & 1) != 0};
    const auto cell = [&](int cx, int cy) { return kMap + 0x30 + 4u * (uint32_t)(cy * w + cx); };
    const auto high = [&](int cx, int cy, int corner) { return small(cell(cx, cy) + (uint32_t)corner); };
    const int west = x * kWhole - 64, east = west + 128, north = y * kWhole - 64, south = north + 128;
    const uint32_t grid = section(kMap + 2), tile = psx_mod_read_half(grid + 2u * (uint32_t)(y * w + x));
    if (tile) {
        const Corner top[4] = {{west, north, high(x, y, 0) * 16}, {east, north, high(x, y, 1) * 16}, {west, south, high(x, y, 2) * 16}, {east, south, high(x, y, 3) * 16}};
        uint32_t at = grid + 4u * (uint32_t)((w * h + 1) / 2) + 4 * tile;
        t.tile(top, word(at), 0);
        at += 4;
        const int below[2] = {high(x, y + 1, 0), high(x, y + 1, 1)}, beside[2] = {high(x + 1, y, 0), high(x + 1, y, 2)};
        if (below[0] < high(x, y, 2) || below[1] < high(x, y, 3)) {
            t.tile({top[2], top[3], {west, south, below[0] * 16}, {east, south, below[1] * 16}}, word(at), 1);
            at += 4;
        }
        if ((beside[0] < high(x, y, 1) || beside[1] < high(x, y, 3)) && word(at))
            t.tile({top[3], top[1], {east, south, beside[1] * 16}, {east, north, beside[0] * 16}}, word(at), 1);
    }
    /* what stands here: records one after the other, each with the cell it belongs to in front */
    for (uint32_t at = section(kThings), last = at + 0x20000; at < last && word(at); at += 4u * psx_mod_read_half(at + 2)) {
        const uint32_t size = 4u * psx_mod_read_half(at + 2);
        if (!size) break;
        if (byte(at) != y || byte(at + 1) != x) continue;
        for (uint32_t r = at + 4; r < at + size && byte(r + 2); r += 4u * (uint32_t)byte(r + 2)) {
            const int kind = byte(r + 3), n = byte(r + 2);
            t.plant = kind == 39 || (kind && kind < 15 && kind != 4) || (kind >= 49 && kind < 63 && kind != 52);
            const auto order = [](uint32_t part) { return part >> 30 & 1 ? 1 : 2; };
            Corner c[4];
            if (kind == 0) {
                if (there(r))
                    for (uint32_t q = r + 4; q + 20 <= r + 4u * (uint32_t)n; q += 20) { t.corners(q, c); t.tile(c, word(q + 16), order(word(q + 16))); }
            } else if (kind == 16) {                   /* one that moves: its first picture */
                if (there(r))
                    for (uint32_t q = r + 4; q + 20 <= r + 4u * (uint32_t)n;) {
                        t.corners(q, c);
                        const int extra = byte(q + 17);
                        const uint32_t skip = (uint32_t)(extra + 5) >> 2;
                        t.tile(c, word(q + 16 + 4 * skip), 2);
                        q += 16 + 4 * (skip + (uint32_t)extra);
                    }
            } else if (kind == 39) {                   /* always turned to the camera */
                if (!there(r)) continue;
                const uint32_t q = r + 4 * ((uint32_t)(byte(r + 9) + 5) >> 2) + 8;
                const int across = small(q + 1), up = byte(q + 3) * 1155 / 1000, left = small(q), above = small(q + 2) * 1155 / 1000, mx = x * kWhole + small(r + 7) * 2, my = y * kWhole + small(r + 6) * 2, mz = -half(r + 4);
                const double side = 0.7071;
                const Corner a{mx - (int)(left * side), my + (int)(left * side), mz + above}, b{a.x + (int)(across * side), a.y - (int)(across * side), a.up};
                t.tile({a, b, {a.x, a.y, a.up - up}, {b.x, b.y, b.up - up}}, word(q + 4), 2);
            } else if (kind == 4 || kind == 52) {
                const Corner a{west, south, high(x, y, 2) * 16}, b{east, north, high(x, y, 1) * 16};
                t.tile({{a.x, a.y, a.up + 128}, {b.x, b.y, b.up + 128}, a, b}, 0xB1800110u, 2);
            } else if (kind < 15 || (kind >= 49 && kind < 63)) {        /* plants: pictures that cross in the middle */
                const uint32_t i = (uint32_t)(kind & 15) - 1;
                if (i >= 10) continue;
                const int mx = (x - 1) * kWhole, my = y * kWhole, ground = (high(x - 1, y, 0) + high(x - 1, y, 1) + high(x - 1, y, 2) + high(x - 1, y, 3)) * 4, top = ground + half(kHeights + 2 * i);
                for (uint32_t part = 0; part < (uint32_t)byte(kCounts + i); ++part)
                    for (uint32_t j = 0; j < 2; ++j) {
                        const int px = mx + half(kCornerX + 12 * i + 4 * part + 2 * j), py = my + half(kCornerY + 12 * i + 4 * part + 2 * j);
                        const uint32_t l = (uint32_t)byte(kLeftU + i), rr = (uint32_t)byte(kRightU + i), v0 = (uint32_t)byte(kTopV + 2 * i + j) << 8, v1 = (uint32_t)byte(kBottomV + 2 * i + j) << 8;
                        const Bof3TileTexture picture{{l | v0, rr | v0, l | v1, rr | v1}, 483u << 6 | (uint32_t)byte(kColours + i) >> 4, 11 | 1 << 4};
                        t.piece({{px, py, top}, {px, py, ground}, {mx, my, top}, {mx, my, ground}}, texture(scene, 1ull << 40 | i << 1 | j, picture), 2, 128, 0);
                    }
            } else if (kind >= 63 && kind < 77) {      /* low walls between two cells */
                const int type = (kind - 63) >> 1, first = type < 4 ? type : (type - 4) * 2, count = type < 4 ? 1 : 2;
                for (int side = first; side < first + count && side < 4; ++side) {
                    const bool along = side & 1;
                    int a = high(x, y, 0), b = along ? high(x, y, 2) : high(x, y, 1);
                    const int a2 = along ? high(x - 1, y, 1) : high(x, y - 1, 2), b2 = along ? high(x - 1, y, 3) : high(x, y - 1, 3);
                    if (a < a2 || b2 > b) { a = a2; b = b2; }
                    const Corner from{west, north, a * 16}, to{along ? west : east, along ? south : north, b * 16};
                    t.tile({{from.x, from.y, from.up + 128}, {to.x, to.y, to.up + 128}, from, to}, word(kSides + 4u * (uint32_t)side), 2);
                }
            }
        }
    }
}

int Bof3Scene::height(int x, int y) const {
    for (const Bof3Piece &p : pieces)
        if (p.x == x && p.y == y && !p.order) return (p.at[0][2] + p.at[1][2] + p.at[2][2] + p.at[3][2]) / 4;
    return 0;
}

static void project(double x, double y, double up, double *sx, double *sy) {
    *sx = (x - y) * kScale / kWhole;
    *sy = ((x + y) * kDown - up * kUp) * kScale / kWhole;
}
void Bof3Picture::place(double x, double y, int up, int *to_x, int *to_y) const {
    double sx, sy;
    project((x - 0.5) * kWhole, (y - 0.5) * kWhole, up, &sx, &sy);
    *to_x = (int)std::lround(sx) - left; *to_y = (int)std::lround(sy) - top;
}

Bof3Picture bof3_scene_draw(const Bof3Scene &scene) {
    Bof3Picture out;
    struct Flat { double x[4], y[4]; const Bof3Piece *p; };
    std::vector<Flat> all;
    double left = 1e9, right = -1e9, top = 1e9, low = -1e9;
    for (const Bof3Piece &p : scene.pieces) {
        Flat f{{}, {}, &p};
        for (int i = 0; i < 4; ++i) {
            project(p.at[i][0], p.at[i][1], p.at[i][2], &f.x[i], &f.y[i]);
            left = std::min(left, f.x[i]); right = std::max(right, f.x[i]); top = std::min(top, f.y[i]); low = std::max(low, f.y[i]);
        }
        all.push_back(f);
    }
    if (all.empty()) return out;
    out.left = (int)std::floor(left) - 2; out.top = (int)std::floor(top) - 2;
    out.w = std::min(8192, (int)std::ceil(right) + 2 - out.left); out.h = std::min(8192, (int)std::ceil(low) + 2 - out.top);
    out.px.assign((size_t)out.w * out.h, 0);
    std::stable_sort(all.begin(), all.end(), [](const Flat &a, const Flat &b) { return (a.p->x + a.p->y) * 4 + a.p->order < (b.p->x + b.p->y) * 4 + b.p->order; });
    for (const Flat &f : all) {
        const Bof3Texture &t = scene.textures[f.p->texture];
        const unsigned light = f.p->light, look = f.p->look;
        constexpr double kS[4] = {0, 1, 0, 1}, kT[4] = {0, 0, 1, 1};
        for (int half = 0; half < 2; ++half) {         /* two triangles, as the console draws them */
            const int a = half ? 1 : 0, b = half ? 2 : 1, c = half ? 3 : 2;
            const double ax = f.x[a] - out.left, ay = f.y[a] - out.top, bx = f.x[b] - out.left, by = f.y[b] - out.top, cx = f.x[c] - out.left, cy = f.y[c] - out.top;
            const double area = (bx - ax) * (cy - ay) - (cx - ax) * (by - ay);
            if (std::abs(area) < 0.01) continue;
            const int y0 = std::max(0, (int)std::floor(std::min({ay, by, cy}))), y1 = std::min(out.h - 1, (int)std::ceil(std::max({ay, by, cy})));
            const int x0 = std::max(0, (int)std::floor(std::min({ax, bx, cx}))), x1 = std::min(out.w - 1, (int)std::ceil(std::max({ax, bx, cx})));
            for (int j = y0; j <= y1; ++j)
                for (int i = x0; i <= x1; ++i) {
                    const double px = i + 0.5, py = j + 0.5;
                    const double kb = ((px - ax) * (cy - ay) - (cx - ax) * (py - ay)) / area, kc = ((bx - ax) * (py - ay) - (px - ax) * (by - ay)) / area, ka = 1 - kb - kc;
                    if (ka < -1e-6 || kb < -1e-6 || kc < -1e-6) continue;
                    const int u = std::clamp((int)((ka * kS[a] + kb * kS[b] + kc * kS[c]) * t.w), 0, t.w - 1), v = std::clamp((int)((ka * kT[a] + kb * kT[b] + kc * kT[c]) * t.h), 0, t.h - 1);
                    const uint16_t texel = t.px[(size_t)v * t.w + u];
                    if (!texel) continue;
                    uint32_t &to = out.px[(size_t)j * out.w + i];
                    uint32_t now = 0xFF000000u;
                    for (int k = 0; k < 3; ++k) {
                        int c8 = std::min(255, (int)((texel >> 5 * k & 31) * 255 / 31 * light / 128));
                        if (look & 1 && texel >> 15) {
                            const int was = (int)(to >> 8 * k & 255);
                            const int how = look >> 1 & 3;
                            c8 = how == 0 ? (was + c8) / 2 : how == 1 ? was + c8 : how == 2 ? was - c8 : was + c8 / 4;
                            c8 = std::clamp(c8, 0, 255);
                        }
                        now |= (uint32_t)c8 << 8 * k;
                    }
                    to = now;
                }
        }
    }
    return out;
}
