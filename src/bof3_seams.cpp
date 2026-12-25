/* Fillers between tiles, when the world is drawn sharper than the PlayStation did.
 *
 * Where one tall tile of a map meets two short ones, the maps have a filler in the crack: three corners almost on one line,
 * so thin that the PlayStation hardly ever drew a dot of it. Nobody saw that a whole tile is squeezed across it, and drawn
 * sharper it is a line of wrong colours down a wall. Here a filler gets the edge of the tall tile next to it, so that the
 * tile goes on over the crack. Only the picture's own list changes, and it is put back before the game uses it again. */
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <unordered_map>
#include <vector>

#include "bof3_seams.h"
#include "gpu_gl_renderer.h"
#include "mod_plugins.h"

namespace {

constexpr uint32_t kBuffer = 0x80143D44;               /* g_GfxBufferIndex */
constexpr float kThin = 1.5f;                          /* how far a filler's middle corner lies off the line, at most */

struct Corner { uint32_t xy; uint32_t uv; };           /* uv: where the packet has it */
struct Face { uint32_t at; int count; Corner corner[4]; };
struct Change { uint32_t at, was, now; };
std::vector<Face> s_faces;
std::unordered_multimap<uint32_t, uint32_t> s_at;      /* a corner's place on the screen: the faces that have it */
std::vector<Change> s_changes[2];
uint32_t s_buffer = 2;

float px(uint32_t xy) { return (float)(int16_t)(xy & 0xFFFF); }
float py(uint32_t xy) { return (float)(int16_t)(xy >> 16); }
float far_apart(uint32_t a, uint32_t b) { return std::hypot(px(a) - px(b), py(a) - py(b)); }

void change(uint32_t buffer, uint32_t at, uint32_t to, uint32_t mask) {
    const uint32_t was = psx_mod_read_word(at), now = (was & ~mask) | (to & mask);
    if (was == now) return;
    s_changes[buffer].push_back({at, was, now});
    psx_mod_write_word(at, now);
}

/* The three corners of a filler, P and R at its ends and Q between them on the line; false: no filler. */
bool filler(const Face &f, uint32_t &p, uint32_t &q, uint32_t &r) {
    uint32_t own[4];
    int n = 0;
    for (int i = 0; i < f.count; ++i)
        if (std::find(own, own + n, f.corner[i].xy) == own + n) own[n++] = f.corner[i].xy;
    if (n != 3) return false;
    int a = 0, b = 1;
    for (int i = 0; i < 3; ++i)
        for (int j = i + 1; j < 3; ++j)
            if (far_apart(own[i], own[j]) > far_apart(own[a], own[b])) { a = i; b = j; }
    p = own[a]; r = own[b]; q = own[3 - a - b];
    const float length = far_apart(p, r);
    const float area = (px(r) - px(p)) * (py(q) - py(p)) - (py(r) - py(p)) * (px(q) - px(p));
    return length >= 4.0f && std::fabs(area) <= kThin * length;
}

const Corner *corner(const Face &f, uint32_t xy) {
    for (int i = 0; i < f.count; ++i) if (f.corner[i].xy == xy) return &f.corner[i];
    return nullptr;
}

/* A face with both of these corners that is no filler itself. */
const Face *neighbour(const Face &own, uint32_t a, uint32_t b) {
    const auto range = s_at.equal_range(a);
    for (auto it = range.first; it != range.second; ++it) {
        const Face &f = s_faces[it->second];
        uint32_t p, q, r;
        if (f.at != own.at && corner(f, b) && !filler(f, p, q, r)) return &f;
    }
    return nullptr;
}

}  // namespace

void bof3_seams_list(uint32_t list) {
    const uint32_t buffer = psx_mod_read_byte(kBuffer) & 1;
    if (buffer != s_buffer) {                          /* the screen has shown what this one held before */
        for (auto c = s_changes[buffer].rbegin(); c != s_changes[buffer].rend(); ++c)
            if (psx_mod_read_word(c->at) == c->now) psx_mod_write_word(c->at, c->was);
        s_changes[buffer].clear();
        s_buffer = buffer;
    }
    GlScaleInfo sharp{};
    gl_renderer_scale_info(&sharp);
    if (sharp.effective < 2) return;
    s_faces.clear();
    s_at.clear();
    bool any = false;
    for (int i = 0; i < 20000; ++i) {
        const uint32_t at = 0x80000000u | (list & 0xFFFFFC), tag = psx_mod_read_word(at), length = tag >> 24;
        const uint32_t kind = length ? psx_mod_read_byte(at + 7) & 0xFE : 0;      /* a texture, one colour, not see-through */
        const int count = kind == 0x24 && length == 7 ? 3 : kind == 0x2C && length == 9 ? 4 : 0;
        if (count) {
            Face f{at, count, {}};
            for (int c = 0; c < count; ++c) f.corner[c] = {psx_mod_read_word(at + 8 + 8 * c), at + 12 + 8 * (uint32_t)c};
            for (int c = 0; c < count; ++c) s_at.emplace(f.corner[c].xy, (uint32_t)s_faces.size());
            s_faces.push_back(f);
            uint32_t p, q, r;
            any = any || filler(f, p, q, r);
        }
        if ((tag & 0xFFFFFF) == 0xFFFFFF) break;
        list = tag;
    }
    if (!any) return;
    for (const Face &f : s_faces) {
        uint32_t p, q, r;
        if (!filler(f, p, q, r)) continue;
        const Face *by = neighbour(f, p, r);
        if (!by) continue;
        const uint32_t up = psx_mod_read_word(corner(*by, p)->uv), ur = psx_mod_read_word(corner(*by, r)->uv);
        const float t = far_apart(p, q) / far_apart(p, r);
        auto mid = [&](int shift) {
            const float a = (float)(up >> shift & 0xFF), b = (float)(ur >> shift & 0xFF);
            return (uint32_t)std::lround(a + (b - a) * t) << shift;
        };
        for (int c = 0; c < f.count; ++c) {
            const uint32_t xy = f.corner[c].xy;
            change(buffer, f.corner[c].uv, xy == p ? up : xy == r ? ur : mid(0) | mid(8), 0xFFFF);
        }
        change(buffer, f.corner[0].uv, psx_mod_read_word(by->corner[0].uv), 0xFFFF0000u);      /* the colours of the tile */
        change(buffer, f.corner[1].uv, psx_mod_read_word(by->corner[1].uv), 0xFFFF0000u);      /* the page it is on */
        change(buffer, f.at + 4, psx_mod_read_word(by->at + 4), 0xFFFFFF);
    }
}
