/* What shows between tiles only when the world is not drawn the way the PlayStation did.
 *
 * Corners: the toolkit remembers the exact place of each corner the game computes. A map's tile has one corner that the game
 * copies in a way the toolkit does not follow, and a wall two. Such a corner stays on a whole dot while the tile next to it
 * has the same corner in the exact place, which tears a black crack between the two. Here it gets the exact place from a
 * neighbour that has the same corner. This happens at the PlayStation's own size too, once "Steady 3D" is on.
 *
 * Fillers: where one tall tile of a map meets two short ones, the maps have a filler in the crack: three corners almost on one line,
 * so thin that the PlayStation hardly ever drew a dot of it. Nobody saw that a whole tile is squeezed across it, and drawn
 * sharper it is a line of wrong colours down a wall. Here a filler gets the edge of the tall tile next to it, so that the
 * tile goes on over the crack. Only the picture's own list changes, and it is put back before the game uses it again. */
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <unordered_map>
#include <vector>

#include "bof3_where.h"
#include "bof3_light.h"
#include "bof3_seams.h"
#include "gpu_render.h"
#include "mod_plugins.h"
#include "pgxp.h"

namespace {

constexpr uint32_t kBuffer = us(0x80143D44);               /* g_GfxBufferIndex */
constexpr uint32_t kPrims = us(0x8012D880), kPrimsEnd = kPrims + 1024 * 80;      /* g_AreaCellPrims[1024][2]: the tiles of a map */
constexpr float kThin = 1.5f;                          /* how far a filler's middle corner lies off the line, at most */

struct Corner { uint32_t xy; uint32_t uv; };           /* uv: where the packet has it */
struct Face { uint32_t at; int count; bool plain; Corner corner[4]; };        /* plain: a texture, one colour, not see-through */
struct Change { uint32_t at, was, now; };
std::vector<Face> s_faces;
std::unordered_multimap<uint32_t, uint32_t> s_at;      /* a corner's place on the screen: 4 * the face that has it + its number there */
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

uint32_t place_of(const Face &f, int corner) { return f.at + 8 + (uint32_t)corner * (f.corner[1].uv - f.corner[0].uv); }

/* For the light: a tile whose neighbour is not in the picture, at the ridge of a roof or at the edge of what the game draws. It comes and
 * goes while one walks, and a tile with a corner that has no distance gets no sunlight: that blinked. So the corner is worked out from
 * the other three: a tile is a parallelogram, or else one whose corner is higher or lower than that. known and trusted: four for each
 * face, as in corners(). */
template <class Tile> void missing_corners(std::vector<PGXPNativeWord> &known, std::vector<uint8_t> &trusted, const Tile &tile) {
    struct Made { size_t at; PGXPNativeWord word; };
    static std::vector<Made> made;
    made.clear();
    const auto same = [&](const Face &f, int c) {       /* a trusted corner of another tile, or none */
        const auto range = s_at.equal_range(f.corner[c].xy);
        const PGXPNativeWord *best = nullptr;
        int most = 0;
        for (auto it = range.first; it != range.second; ++it) {
            const Face &other = s_faces[it->second / 4];
            if (!trusted[it->second] || !tile(other)) continue;
            int shared = 1;
            for (int k = 0; k < f.count; ++k) for (int l = 0; l < other.count; ++l) shared += 2 * (f.corner[k].xy == other.corner[l].xy);
            if (shared > most) { most = shared; best = &known[it->second]; }
        }
        return best;
    };
    struct Place { double x, y, z; };
    for (size_t i = 0; i < s_faces.size(); ++i) {
        const Face &f = s_faces[i];
        if (!tile(f) || f.count != 4) continue;
        Place p[4];
        bool got[4];
        int missing = 0;
        for (int c = 0; c < 4; ++c) {
            const PGXPNativeWord *w = trusted[4 * i + c] ? &known[4 * i + c] : same(f, c);
            got[c] = w && w->word.z;
            missing += !got[c];
            if (got[c]) p[c] = {w->word.x16 / 65536.0, w->word.y16 / 65536.0, (double)w->word.z};
        }
        if (!missing || !got[2] || !got[3]) continue;
        for (int c = 0; c < 2; ++c) {
            if (got[c]) continue;
            const double ix = px(f.corner[c].xy), iy = py(f.corner[c].xy);
            Place q{ix + 0.5, iy + 0.5, 0};
            Bof3Foot base{p[c + 2].y, p[c + 2].z};       /* a wall: straight above its lower corner */
            if (got[1 - c]) {
                const Place &a = p[1 - c], &b = p[c + 2], &d = p[3 - c];
                const double z = a.z + b.z - d.z;
                if (z >= 1) {
                    const Place r{(a.x * a.z + b.x * b.z - d.x * d.z) / z, (a.y * a.z + b.y * b.z - d.y * d.z) / z, z};
                    base = {r.y, z};
                    if (std::fabs(r.x - q.x) <= 0.75 && std::fabs(r.y - q.y) <= 0.75) q = {std::clamp(r.x, ix, ix + 0.999), std::clamp(r.y, iy, iy + 0.999), z};
                }
            }
            if (q.z < 1) q.z = bof3_light_above(base, q.y).depth;
            const double most = std::max(p[2].z, p[3].z), least = std::min(p[2].z, p[3].z);
            if (q.z < 1 || q.z > 65534 || q.z > most * 1.5 || q.z < least / 1.5) continue;
            const uint32_t at = place_of(f, c);
            PGXPNativeWord w;
            if (!pgxp_native_capture_words(&at, &f.corner[c].xy, &w, 1)) continue;
            w.source = 0;
            w.word.valid = 1;
            w.word.x16 = (int32_t)std::lround(q.x * 65536);
            w.word.y16 = (int32_t)std::lround(q.y * 65536);
            w.word.z = (decltype(w.word.z))std::lround(q.z);
            w.word.flags = PGXP_F_VXY | PGXP_F_VZ;
            made.push_back({4 * i + (size_t)c, w});
        }
    }
    for (const Made &m : made) {
        const uint32_t at = place_of(s_faces[m.at / 4], (int)(m.at % 4));
        pgxp_native_publish_words(&at, &m.word, 1);
        known[m.at] = m.word;
        trusted[m.at] = 1;
    }
}

/* Exact places for the corners that lost theirs. */
void corners() {
    if (!pgxp_active()) return;
    static std::vector<PGXPNativeWord> known;           /* four for each face */
    static std::vector<uint8_t> trusted;
    static std::vector<bool> wall;
    known.assign(s_faces.size() * 4, {});
    trusted.assign(s_faces.size() * 4, 0);
    wall.assign(1024, false);
    const auto tile = [](const Face &f) { return f.at >= kPrims && f.at < kPrimsEnd; };
    for (const Face &f : s_faces) {
        if (!tile(f)) continue;
        const uint32_t first = kPrims + (f.at - kPrims) / 80 * 80;                    /* its walls are in the spare bytes of its second packet */
        for (uint32_t side : {30u, 38u}) if (const uint32_t slot = psx_mod_read_half(first + 40 + side); slot < 1024 && slot) wall[slot] = true;
    }
    for (size_t i = 0; i < s_faces.size(); ++i) {
        const Face &f = s_faces[i];
        const int copied = !tile(f) ? 0 : wall[(f.at - kPrims) / 80] ? 2 : 1;
        for (int c = 0; c < f.count; ++c) {
            const uint32_t at = place_of(f, c);
            PGXPNativeWord &w = known[4 * i + c];
            trusted[4 * i + c] = pgxp_native_capture_words(&at, &f.corner[c].xy, &w, 1) && w.word.valid &&
                                 (w.word.flags & PGXP_F_VXY) == PGXP_F_VXY && c >= copied;
        }
    }
    if (bof3_light_needed()) missing_corners(known, trusted, tile);
    for (size_t i = 0; i < s_faces.size(); ++i) {
        const Face &f = s_faces[i];
        int have = 0;
        for (int c = 0; c < f.count; ++c) have += trusted[4 * i + c];
        if (have == f.count) continue;
        if (have == 0) {                                 /* letters and windows, or something laid right onto a tile */
            bool onto = false;
            const auto range = s_at.equal_range(f.corner[0].xy);
            for (auto it = range.first; it != range.second && !onto; ++it) {
                const size_t other = it->second / 4;
                bool exact = false;                      /* its own copied corners are not, so one that is will do */
                for (int l = 0; l < s_faces[other].count; ++l) exact |= trusted[4 * other + l] != 0;
                onto = exact;
                for (int k = 0; k < f.count && onto; ++k) {
                    onto = false;
                    for (int l = 0; l < s_faces[other].count; ++l) onto |= s_faces[other].corner[l].xy == f.corner[k].xy;
                }
            }
            if (!onto) continue;
        }
        for (int c = 0; c < f.count; ++c) {
            if (trusted[4 * i + c]) continue;
            const PGXPNativeWord *best = nullptr;
            int most = 0;
            const auto range = s_at.equal_range(f.corner[c].xy);
            for (auto it = range.first; it != range.second; ++it) {
                const size_t from = it->second;
                if (!trusted[from]) continue;
                const Face &other = s_faces[it->second / 4];
                int shared = tile(f) == tile(other);     /* the one it shares the most with */
                for (int k = 0; k < f.count; ++k)
                    for (int l = 0; l < other.count; ++l) shared += 2 * (f.corner[k].xy == other.corner[l].xy);
                if (shared > most) { most = shared; best = &known[from]; }
            }
            PGXPNativeWord none{};
            none.word = known[4 * i + c].word;
            none.word.valid = 0;
            const uint32_t at = place_of(f, c);
            pgxp_native_publish_words(&at, best ? best : &none, 1);
        }
    }
}

/* A face with both of these corners that is no filler itself. */
const Face *neighbour(const Face &own, uint32_t a, uint32_t b) {
    const auto range = s_at.equal_range(a);
    for (auto it = range.first; it != range.second; ++it) {
        const Face &f = s_faces[it->second / 4];
        uint32_t p, q, r;
        if (f.plain && f.at != own.at && corner(f, b) && !filler(f, p, q, r)) return &f;
    }
    return nullptr;
}

}  // namespace

void bof3_seams_corner(uint32_t at, uint32_t word, int32_t x16, int32_t y16, uint16_t z) {
    psx_mod_write_word(at, word);
    PGXPNativeWord exact;
    if (!pgxp_active() || !pgxp_native_capture_words(&at, &word, &exact, 1)) return;
    exact.source = 0;
    exact.word.valid = 1;
    exact.word.x16 = x16;
    exact.word.y16 = y16;
    exact.word.z = z;
    exact.word.flags = PGXP_F_VXY | (z ? PGXP_F_VZ : 0);
    pgxp_native_publish_words(&at, &exact, 1);
}

void bof3_seams_list(uint32_t list) {
    const uint32_t buffer = psx_mod_read_byte(kBuffer) & 1;
    if (buffer != s_buffer) {                          /* the screen has shown what this one held before */
        for (auto c = s_changes[buffer].rbegin(); c != s_changes[buffer].rend(); ++c)
            if (psx_mod_read_word(c->at) == c->now) psx_mod_write_word(c->at, c->was);
        s_changes[buffer].clear();
        s_buffer = buffer;
    }
    const bool sharper = gr_scale() >= 2;
    if (!sharper && !pgxp_active()) return;            /* whole dots everywhere, as on the PlayStation */
    s_faces.clear();
    s_at.clear();
    bool any = false;
    for (int i = 0; i < 20000; ++i) {
        const uint32_t at = 0x80000000u | (list & 0xFFFFFC), tag = psx_mod_read_word(at), length = tag >> 24;
        const uint32_t kind = length ? psx_mod_read_byte(at + 7) : 0;
        const uint32_t step = 4 + (kind & 4) + (kind & 0x10 ? 4 : 0);
        const int count = kind & 8 ? 4 : 3;
        if ((kind & 0xE0) == 0x20 && length * 4 == 4 + count * step - (kind & 0x10 ? 4 : 0)) {
            Face f{at, count, (kind & 0xF6) == 0x24, {}};
            for (int c = 0; c < count; ++c) {
                f.corner[c] = {psx_mod_read_word(at + 8 + step * c), at + 12 + step * c};
                s_at.emplace(f.corner[c].xy, (uint32_t)(4 * s_faces.size() + c));
            }
            s_faces.push_back(f);
            uint32_t p, q, r;
            any = any || (sharper && f.plain && filler(f, p, q, r));
        }
        if ((tag & 0xFFFFFF) == 0xFFFFFF) break;
        list = tag;
    }
    corners();
    if (!any) return;
    for (const Face &f : s_faces) {
        uint32_t p, q, r;
        if (!f.plain || !filler(f, p, q, r)) continue;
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
