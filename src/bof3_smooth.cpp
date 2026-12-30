/* Smooth motion: the game draws 30 pictures a second, the toolkit draws those in between ([video] smooth_motion). For
 * that it has to know what is the same thing in two pictures, and here everything gets its name.
 *
 * The tiles of a map have packets of their own, which stay with a tile as long as it is in view. All else goes through
 * two functions that take the next piece of one stretch of memory: those pieces are named by what is being drawn (an
 * object, or a record of the map), by the place in the code that asks, and by how many it asked for before. Names of
 * functions are from bof3-decomp. */
#include "bof3_where.h"
#include "bof3_smooth.h"
#include "bof3_light.h"
#include "bof3_memory.h"
#include "bof3_plants.h"
#include "func_override.h"
#include "mod_plugins.h"
#include "cpu_state.h"
#include "pgxp.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iterator>
#include <vector>

namespace {

constexpr uint32_t kAddPrim = us(0x8014E5A0);              /* GFX_AddPrim(layer, size) */
constexpr uint32_t kCellAddPrim = us(0x80155A08);          /* Area_CellAddPrim(x, y, depth, size) */
constexpr uint32_t kCursor = us(0x8014598C);               /* g_GfxPrimCursor */
constexpr uint32_t kSelf = 0x1F800044;                 /* g_Self */
constexpr uint32_t kCells = us(0x8012C000);                /* g_AreaCells[56][28]: tile x, tile y, number of its packets */
constexpr uint32_t kPrims = us(0x8012D880);                /* g_AreaCellPrims[1024][2], a POLY_FT4 for each of the two pictures */
constexpr uint32_t kGameMode = us(0x80143B90), kArea = us(0x80143F00), kBuffer = us(0x80143D44);
constexpr int kCellCount = 56 * 28, kPrimCount = 1024, kPrimSize = 40;
/* g_AreaCellDrawHandlers: what draws the trees, signs and machines of a map; each gets its record. */
constexpr uint32_t kPlant = us(0x8015642C);
constexpr uint32_t kThings[] = {us(0x80156000), us(0x8015642C), us(0x8015684C), us(0x801569B8), us(0x80156C18), us(0x80156E00),
                                us(0x8015707C), us(0x80157358), us(0x80157644), us(0x801576A0), us(0x801579A8), us(0x80157CE4), us(0x8015864C)};
constexpr uint32_t kDrawModel = us(0x8015AD00);        /* a solid thing: carts, barrels, machines */
constexpr uint32_t kCamera = us(0x801492E8);           /* g_CameraMatrix */
enum : uint64_t { MODEL = 7ull << 60, TILE = 1ull << 60, WALL_EAST = 2ull << 60, WALL_SOUTH = 3ull << 60, PIECE = 4ull << 60, OWN = 5ull << 60, LAID = 8ull << 60, SWAYS = 9ull << 60, PART = 6ull << 60, UPPER = PART | 1ull << 56 };

uint32_t s_record;                                     /* the thing of the map being drawn and its tile, 0 for an object */

/* How many pieces the same thing asked for at the same place, in this picture. */
struct Seen { uint64_t key; uint32_t picture, count; };
Seen s_seen[8192];
uint32_t s_picture = 1;

uint32_t which(uint64_t key) {
    uint32_t at = (uint32_t)((key * 0x9E3779B97F4A7C15ull) >> 51);
    for (int i = 0; i < 64; ++i, at = (at + 1) & 8191) {
        Seen &s = s_seen[at];
        if (s.picture == s_picture && s.key == key) return s.count++;
        if (s.picture != s_picture) {
            s = {key, s_picture, 1};
            return 0;
        }
    }
    return 0xFFF;
}

/* A character is a few squares, and other ones at each picture of its walk. So it moves as a whole, by as much as its
 * place on the screen has changed. */
constexpr uint32_t kDrawSprite = us(0x8014C4D4), kDrawSpriteEnd = us(0x8014D260);       /* Area_DrawObjectSprite, Area_DrawSpriteCell */
struct Place { uint32_t who, picture, east, south; double x, y, far, dx, dy, dfar, rest_x, rest_y; bool known; };
Place s_places[1024];

/* Where a character stands on the screen, between the dots too. The game knows only whole dots of a picture 320 wide, and the
 * ground under it moves by parts of them: the character would slide on it. */
struct Exact { double x, y, far; };
Exact project(const CPUState *cpu, const double (&at)[3], const Exact &whole) {
    double v[3];
    for (uint32_t i = 0; i < 3; ++i) {
        v[i] = (int32_t)psx_mod_read_word(kCamera + 20 + 4 * i);
        for (uint32_t k = 0; k < 3; ++k) v[i] += (int16_t)psx_mod_read_half(kCamera + 6 * i + 2 * k) / 4096.0 * at[k];
    }
    if (v[2] < 1) return whole;
    const double by = (cpu->gte_ctrl[26] & 0xFFFF) / v[2];
    return {(int32_t)cpu->gte_ctrl[24] / 65536.0 + v[0] * by, (int32_t)cpu->gte_ctrl[25] / 65536.0 + v[1] * by, v[2]};
}

Exact exact_at(const CPUState *cpu, const double (&at)[3], const Exact &whole) {
    const Exact e = project(cpu, at, whole);
    /* anything else than the game's own place, only finer, is not what it was drawn with */
    return std::abs(e.x - whole.x - 0.5) < 1.6 && std::abs(e.y - whole.y - 0.5) < 1.6 && std::abs(e.far - whole.far) < 12 ? e : whole;
}

Exact exact_place(const CPUState *cpu, uint32_t who) {
    const Exact whole{(double)(int16_t)psx_mod_read_half(who + 0x2E), (double)(int16_t)psx_mod_read_half(who + 0x30), psx_mod_read_word(who + 0x60) * 4.0};
    const double at[3] = {(int32_t)psx_mod_read_word(who + 0x34) / 512.0 - 16384, (int32_t)psx_mod_read_word(who + 0x38) / 512.0 - 16384, -(int16_t)psx_mod_read_half(who + 0x3E) / 2.0};
    if (!bof3_exact()) return whole;                   /* drawn on whole dots, so it moves by whole dots */
    return exact_at(cpu, at, whole);
}

const Place *moved(const CPUState *cpu, uint32_t who) {
    uint32_t at = (who >> 2) * 2654435761u >> 22;
    Place *p = nullptr;
    for (int i = 0; i < 16 && !p; ++i, at = (at + 1) & 1023)
        if (s_places[at].who == who || s_picture - s_places[at].picture > 1) p = &s_places[at];
    if (!p) return nullptr;
    if (p->who == who && p->picture == s_picture) return p;
    Exact e = exact_place(cpu, who);
    const uint32_t east = psx_mod_read_word(who + 0x34), south = psx_mod_read_word(who + 0x38);
    p->known = p->who == who && s_picture - p->picture == 1;
    /* The camera goes along with the leader, in whole steps of the map, a quarter of a dot each. Who walks and yet stays where they are on
     * the screen would tremble by as much: they stay. */
    if (p->known && (east != p->east || south != p->south) && std::abs(e.x - p->x) < 0.3 && std::abs(e.y - p->y) < 0.3) { e.x = p->x; e.y = p->y; }
    p->east = east;
    p->south = south;
    p->dx = p->known ? e.x - p->x : 0;
    p->dy = p->known ? e.y - p->y : 0;
    p->dfar = p->known ? e.far - p->far : 0;
    p->who = who;
    p->picture = s_picture;
    p->x = e.x;
    p->y = e.y;
    p->far = e.far;
    p->rest_x = e.x - (int16_t)psx_mod_read_half(who + 0x2E);
    p->rest_y = e.y - (int16_t)psx_mod_read_half(who + 0x30);
    return p;
}

/* Letters, icons and windows stay where the newer picture has them: letter number five is not the same letter in both.
 * These are the places of the game's code for them, and in menus and shops it is so for all there is. */
bool writing(uint32_t from) {
    static const uint32_t text[][2] = {{us(0x8014ECAC), us(0x801527E4)}, {us(0x80158C80), us(0x8015A758)}, {us(0x801644D8), us(0x801648A0)},
        {us(0x801660B0), us(0x8016628C)}, {us(0x80198C38), us(0x8019A0E4)}, {us(0x801A7CF0), us(0x801A7E54)}, {us(0x801AE214), us(0x801AFE18)}};
    for (const auto &t : text)
        if (from >= t[0] && from < t[1]) return true;
    return false;
}

enum { FIELD = 2, MESSAGE = 4, BATTLE = 5, FISHING = 8 };
bool moving(uint32_t mode) { return mode == FIELD || mode == MESSAGE || mode == BATTLE || mode == FISHING; }

/* As the GTE works it out, in whole steps of the map beside the camera, but between the dots. */
Bof3Place by_steps(const CPUState *cpu, int x, int y, int down) {
    const int at[3] = {x, y, down};
    double v[3];
    for (uint32_t i = 0; i < 3; ++i) {
        int64_t sum = 0;
        for (uint32_t k = 0; k < 3; ++k) sum += (int64_t)(int16_t)psx_mod_read_half(kCamera + 6 * i + 2 * k) * at[k];
        v[i] = (double)((int32_t)psx_mod_read_word(kCamera + 20 + 4 * i) + (sum >> 12));
    }
    if (v[2] < 1) return {0, 0, 0};
    const double by = (cpu->gte_ctrl[26] & 0xFFFF) / v[2];
    return {(int32_t)cpu->gte_ctrl[24] / 65536.0 + v[0] * by, (int32_t)cpu->gte_ctrl[25] / 65536.0 + v[1] * by, v[2]};
}
Bof3Foot s_plant_foot;                                 /* the plant being drawn, and how many pictures of it there were */
uint32_t s_plant_picture, s_plant_part;

/* Flat pictures of things that stand on the map: where they stand, for the light. */
void stand(CPUState *cpu) {
    constexpr uint32_t kScratch = 0x1F800000;
    const uint32_t from = cpu->gpr[31];
    const bool actor = from >= kDrawSprite && from < kDrawSpriteEnd, sprite = from >= us(0x801579A8) && from < us(0x80157CE4), pair = from >= us(0x8015642C) && from < us(0x8015684C);
    if (!actor && !sprite && !pair) return;
    if (!bof3_exact() && !(pair && bof3_plants_sway())) return;
    bof3_light_camera((int32_t)cpu->gte_ctrl[25] / 65536.0, (int)(cpu->gte_ctrl[26] & 0xFFFF));
    Bof3Foot foot;
    double rest_x = 0, rest_y = 0;
    uint64_t name = 0;
    Bof3Move move{};
    if (actor) {
        const uint32_t who = psx_mod_read_word(kSelf);
        if (const Place *p = moved(cpu, who)) { foot = {p->y, p->far}; rest_x = p->rest_x; rest_y = p->rest_y; move = {p->dx, p->dy, p->dfar}; }
        else foot = {(double)(int16_t)psx_mod_read_half(who + 0x30), psx_mod_read_word(who + 0x60) * 4.0};
        bof3_light_who(who);
        name = who;
    } else if (sprite) {
        /* Area_SceneDrawSprite: a jar, for example. Its place on the map is still where the GTE got it from; the edges are so many parts
         * of the distance away, and the game rounds each of them. All again, without the rounding. */
        const double x = (int16_t)psx_mod_read_half(kScratch + 0x34), y = (int16_t)psx_mod_read_half(kScratch + 0x36), depth = cpu->gte_data[19] & 0xFFFF;
        const double at[3] = {(double)(int16_t)psx_mod_read_half(kScratch + 0x14), (double)(int16_t)psx_mod_read_half(kScratch + 0x16), (double)(int16_t)psx_mod_read_half(kScratch + 0x18)};
        const Exact e = exact_at(cpu, at, {x, y, depth});
        foot = {e.y, e.far};
        const uint32_t shape = cpu->gpr[17] + 8;
        const auto part = [&](uint32_t i) { return (int8_t)psx_mod_read_byte(shape + i) * 4500.0 / e.far; };
        if (e.far >= 1 && (e.x != x || e.y != y)) {
            const Bof3Box box{e.x - part(0), e.y - part(2), e.x - part(0) + part(1), e.y - part(2) + part(3)};
            const uint32_t to = psx_mod_read_word(kCursor);
            const auto beside = [&](double v, uint32_t from) { return std::abs(v - 0.5 - (int16_t)psx_mod_read_half(from)) < 2.6; };
            if (beside(box.left, to + 8) && beside(box.top, to + 10) && beside(box.right, to + 32) && beside(box.low, to + 34)) {
                bof3_light_sprite(to, foot, false, 0, 0, move, &box, UPPER | s_record);
                return;
            }
        }
    }
    else {                                             /* Area_DrawCellSpritePairs: the cell, and the height of the top beside the corners */
        const int x = (int32_t)psx_mod_read_word(kScratch), y = (int32_t)psx_mod_read_word(kScratch + 4), low = (int32_t)psx_mod_read_word(kScratch + 8), high = (int16_t)psx_mod_read_half(kScratch + 0x18);
        foot = bof3_light_foot(x, y, low);
        const Bof3Middle middle{by_steps(cpu, x, y, high), by_steps(cpu, x, y, low)};
        const uint32_t packet = psx_mod_read_word(kCursor);
        if (foot.y != s_plant_foot.y || foot.depth != s_plant_foot.depth || s_plant_picture != s_picture) s_plant_part = 0;
        s_plant_foot = foot;
        s_plant_picture = s_picture;
        bof3_light_sprite(packet, foot, false, bof3_plants_sway(), 0, move, nullptr, SWAYS | (uint64_t)(s_plant_part++ & 15) << 24 | s_record, &middle);
        return;
    }
    bof3_light_sprite(psx_mod_read_word(kCursor), foot, actor, rest_x, rest_y, move, nullptr, name);
}

/* For the tests: BOF3_STAND_LOG names a file that gets, in every picture, the camera and the corners of everything that stands on
 * the map, as they are drawn. So a program can ask whether anything changes its size or its foot moves (tools/robot/steady.py). */
struct Stood { uint32_t at, from; int kind, x, y, place[3], tall; };
std::vector<Stood> s_stood;
int s_thing_kind = -1, s_thing_x, s_thing_y;
uint32_t s_gte[3];                                     /* OFX, OFY, H */
FILE *stand_log() {
    static FILE *f = std::getenv("BOF3_STAND_LOG") ? std::fopen(std::getenv("BOF3_STAND_LOG"), "w") : nullptr;
    return f;
}
void note_stood(const CPUState *cpu) {
    if (s_thing_kind < 0) return;
    const auto small = [](uint32_t at) { return (int)(int16_t)psx_mod_read_half(at); };
    Stood s{psx_mod_read_word(kCursor), cpu->gpr[31], s_thing_kind, s_thing_x, s_thing_y, {}, 0};
    const bool plant = s.from >= kPlant && s.from < us(0x8015684C);
    for (uint32_t i = 0; i < 3; ++i) s.place[i] = plant ? (int32_t)psx_mod_read_word(0x1F800000 + 4 * i) : small(0x1F800014 + 2 * i);
    if (plant) s.tall = s.place[2] - small(0x1F800014 + 16 + 4);
    for (int i = 0; i < 3; ++i) s_gte[i] = cpu->gte_ctrl[24 + i];
    s_stood.push_back(s);
}
void write_stood() {
    FILE *f = stand_log();
    if (!f || s_stood.empty()) return;
    std::fprintf(f, "P %u %u", s_picture, psx_mod_read_half(kArea));
    for (uint32_t i = 0; i < 9; ++i) std::fprintf(f, " %d", (int16_t)psx_mod_read_half(kCamera + 2 * i));
    for (uint32_t i = 0; i < 3; ++i) std::fprintf(f, " %d", (int32_t)psx_mod_read_word(kCamera + 20 + 4 * i));
    std::fprintf(f, " %d %d %u\n", (int32_t)s_gte[0], (int32_t)s_gte[1], s_gte[2] & 0xFFFF);
    for (const Stood &s : s_stood) {
        const uint32_t code = psx_mod_read_byte(s.at + 7);
        std::fprintf(f, "T %x %x %d %d %d %d %d %d %d %x %x", s.at, s.from, s.kind, s.x, s.y, s.place[0], s.place[1], s.place[2], s.tall, code, psx_mod_read_word(s.at + 12));
        uint32_t last = s.at;                           /* of a plant that is cut (lean_on_dots): its foot is in the last piece */
        for (const uint32_t own = bof3_packet_memory() & 0xFFFFFF; s.tall && own;) {
            const uint32_t next = psx_mod_read_word(last) & 0xFFFFFF;
            if (next - own >= 40 * 12000 || (next - own) / 40 % 6000 < 5600) break;
            last = 0x80000000u | next;
        }
        for (uint32_t i = 0; i < 4 && (code & 0xFC) == 0x2C; ++i) {
            const uint32_t at = (i & 1 ? last : s.at) + 8 + 8 * i, word = psx_mod_read_word(at);
            PGXPNativeWord known;
            const bool exact = pgxp_active() && pgxp_native_capture_words(&at, &word, &known, 1) && known.word.valid && (known.word.flags & PGXP_F_VXY) == PGXP_F_VXY;
            std::fprintf(f, " %d %d %d", exact, exact ? known.word.x16 : (int32_t)(word << 16), exact ? known.word.y16 : (int32_t)(word & 0xFFFF0000u));
        }
        std::fputc('\n', f);
    }
    std::fflush(f);
    s_stood.clear();
}

struct { uint32_t tile, from; } s_laid = {~0u, 0};     /* the tile the next piece is laid onto, and where in the game's code that was asked */

int add_prim(CPUState *cpu) {
    bof3_window_packet(psx_mod_read_word(kCursor));
    /* the same function goes on with the piece right away; anybody else's piece is not laid there */
    const uint32_t laid = cpu->gpr[31] - s_laid.from < 0x800 ? s_laid.tile : ~0u;
    s_laid.tile = ~0u;
    if (stand_log()) note_stood(cpu);
    if (bof3_exact() || bof3_plants_sway()) stand(cpu);
    if (!psx_mod_draw_interpolation_active()) return 0;
    if (writing(cpu->gpr[31]) || !moving(psx_mod_read_half(kGameMode))) return 0;
    const uint32_t from = cpu->gpr[31], first = psx_mod_read_word(kCursor);
    func_override_call_original(cpu);
    const uint32_t end = psx_mod_read_word(kCursor);
    if (end <= first || end - first > 256) return 1;
    const uint32_t what = s_record ? s_record : psx_mod_read_word(kSelf);
    if (from >= kDrawSprite && from < kDrawSpriteEnd) {
        const Place *p = moved(cpu, psx_mod_read_word(kSelf));
        bof3_smooth_moved(first, end, p ? Bof3Move{p->dx, p->dy, p->dfar} : Bof3Move{});
        return 1;
    }
    /* The shadow of a cloud is 8 by 8 tiles, less those the game does not draw: others at each step. The tile is what stays the same. */
    if (laid != ~0u) {
        const uint64_t key = LAID | (uint64_t)(laid & 0xFFFF) << 24 | (what & 0xFFFFFF);
        psx_mod_draw_owner_range(first, end, key | (uint64_t)(which(key) & 0xFFF) << 44, 0);
        return 1;
    }
    /* two places leave out the pieces beyond the picture: there the piece's own record tells which it is */
    if (from == us(0x801561D4) || from == us(0x801563D8)) {
        psx_mod_draw_owner_range(first, end, PART | (uint64_t)(cpu->gpr[17] >> 2 & 0x7FFFF) << 24 | what, 0);
        return 1;
    }
    const uint64_t key = PIECE | (uint64_t)(from >> 2 & 0x7FFFF) << 24 | (what & 0xFFFFFF);
    psx_mod_draw_owner_range(first, end, key | (uint64_t)(which(key) & 0xFFF) << 44, 0);
    return 1;
}

int draw_thing(CPUState *cpu) {
    if (!stand_log() && !psx_mod_draw_interpolation_active()) return 0;
    const int kind = s_thing_kind, x = s_thing_x, y = s_thing_y;
    s_thing_kind = psx_mod_read_byte(cpu->gpr[4] + 3); s_thing_x = (int)cpu->gpr[5]; s_thing_y = (int)cpu->gpr[6];
    const uint32_t before = s_record;                  /* one of these can call another */
    s_record = ((cpu->gpr[4] >> 2) * 31 + cpu->gpr[5] * 0x10001 + cpu->gpr[6] * 0x4F1B) & 0xFFFFFF;
    func_override_call_original(cpu);
    s_record = before;
    s_thing_kind = kind; s_thing_x = x; s_thing_y = y;
    return 1;
}

/* Solid things that are actors, a cart for example, have a function of their own: always the same faces in the same order,
 * one after the other in the memory for packets. */
int draw_model(CPUState *cpu) {
    if (!psx_mod_draw_interpolation_active() || !moving(psx_mod_read_half(kGameMode))) return 0;
    const uint32_t first = psx_mod_read_word(kCursor);
    func_override_call_original(cpu);
    const uint32_t end = psx_mod_read_word(kCursor);
    if (end > first && end - first <= 256 * kPrimSize) psx_mod_draw_owner_range(first, end, MODEL | (psx_mod_read_word(kSelf) & 0xFFFFFF), 0);
    return 1;
}

/* Trees and other plants, with the wind and the new pictures (bof3_plants.cpp). */
int draw_plant(CPUState *cpu) {
    if (!bof3_plants_on()) return draw_thing(cpu);
    const uint32_t before = bof3_plants_begin(cpu->gpr[4]);
    if (!draw_thing(cpu)) func_override_call_original(cpu);
    bof3_plants_end(before);
    return 1;
}

struct Packet { uint32_t at, name; };
std::vector<Packet> s_own[2];                          /* those of bof3_picture.cpp */

void name_tiles() {
    const uint32_t mine = kPrims + (psx_mod_read_byte(kBuffer) & 1u) * kPrimSize;
    for (int i = 0; i < kCellCount; ++i) {
        const uint32_t cell = psx_mod_read_word(kCells + 4u * (uint32_t)i), slot = cell >> 16 & 0xFFF;
        if (!slot || slot >= kPrimCount || !(cell & 0xFF)) continue;
        const uint64_t place = cell & 0xFFFF;
        const uint32_t at = mine + slot * 2 * kPrimSize, other = kPrims + slot * 2 * kPrimSize + kPrimSize;
        psx_mod_draw_owner_range(at, at + kPrimSize, TILE | place, 0);
        /* the second packet's spare bytes hold the numbers of the walls next to it */
        const uint32_t east = psx_mod_read_half(other + 0x1E), south = psx_mod_read_half(other + 0x26);
        if (east && east < kPrimCount) psx_mod_draw_owner_range(mine + east * 2 * kPrimSize, mine + east * 2 * kPrimSize + kPrimSize, WALL_EAST | place, 0);
        if (south && south < kPrimCount) psx_mod_draw_owner_range(mine + south * 2 * kPrimSize, mine + south * 2 * kPrimSize + kPrimSize, WALL_SOUTH | place, 0);
    }
}

struct Register {
    Register() {
        func_override_add("bof3.smooth.pieces", kAddPrim, add_prim, FO_CREDIT_SELF);
        func_override_add("bof3.smooth.cells", kCellAddPrim, add_prim, FO_CREDIT_SELF);
        func_override_add("bof3.smooth.models", kDrawModel, draw_model, FO_CREDIT_SELF);
        static char names[std::size(kThings)][24];
        for (size_t i = 0; i < std::size(kThings); ++i) {
            std::snprintf(names[i], sizeof names[i], "bof3.smooth.thing%d", (int)i);
            func_override_add(names[i], kThings[i], kThings[i] == kPlant ? draw_plant : draw_thing, FO_CREDIT_SELF);
        }
    }
} s_register;
}  // namespace

void bof3_smooth_packet(uint32_t buffer, uint32_t at, uint32_t name) { s_own[buffer & 1].push_back({at, name}); }
void bof3_smooth_laid(uint32_t tile, uint32_t from) { s_laid = {tile, from}; }
void bof3_smooth_moved(uint32_t first, uint32_t end, const Bof3Move &by) {
    const auto fixed = [](double v) { return (int32_t)std::lround(std::clamp(v, -30000.0, 30000.0) * 65536); };
#ifdef PSX_MOD_DRAW_OWNER_MOVED_FAR
    psx_mod_draw_owner_moved_far(first, end, fixed(by.x), fixed(by.y), fixed(by.depth));
#else
    psx_mod_draw_owner_moved(first, end, fixed(by.x), fixed(by.y));
#endif
}
void bof3_smooth_forget(uint32_t buffer) { s_own[buffer & 1].clear(); }

void bof3_smooth_drawn() { write_stood(); }

/* From bof3_picture.cpp, at every DrawOTag, before the list is sent. */
void bof3_smooth_list() {
    ++s_picture;                                       /* also without pictures in between: the places of the characters are new in each */
    psx_mod_draw_owner_range(0, 0, 0, 0);              /* names nothing: it only says that this game gives names */
    if (!psx_mod_draw_interpolation_active()) return;
    static uint32_t place = 0;
    const uint32_t now = (uint32_t)psx_mod_read_half(kGameMode) << 16 | psx_mod_read_half(kArea);
    /* a box of text opens and closes over the same picture; everything else is another one */
    const uint32_t mode = now >> 16, was = place >> 16;
    if (now != place && !((now ^ place) << 16 == 0 && (mode == FIELD || mode == MESSAGE) && (was == FIELD || was == MESSAGE)))
        psx_mod_draw_interpolation_cut();
    place = now;
    if (moving(mode)) {
        name_tiles();
        for (const Packet &p : s_own[psx_mod_read_byte(kBuffer) & 1]) {
            constexpr uint64_t kKind[] = {OWN, TILE, WALL_SOUTH, WALL_EAST};
            psx_mod_draw_owner_range(p.at, p.at + kPrimSize, kKind[p.name >> 16 & 3] | (p.name & 0xFFFF), 0);
        }
    }
}
