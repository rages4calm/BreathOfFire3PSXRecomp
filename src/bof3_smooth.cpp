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
#include "bof3_plants.h"
#include "func_override.h"
#include "mod_plugins.h"
#include "cpu_state.h"
#include <cstdio>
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
enum : uint64_t { TILE = 1ull << 60, WALL_EAST = 2ull << 60, WALL_SOUTH = 3ull << 60, PIECE = 4ull << 60, OWN = 5ull << 60, PART = 6ull << 60 };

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
struct Place { uint32_t who, picture; int16_t x, y, dx, dy; bool known; };
Place s_places[1024];

const Place *moved(uint32_t who) {
    uint32_t at = (who >> 2) * 2654435761u >> 22;
    Place *p = nullptr;
    for (int i = 0; i < 16 && !p; ++i, at = (at + 1) & 1023)
        if (s_places[at].who == who || s_picture - s_places[at].picture > 1) p = &s_places[at];
    if (!p) return nullptr;
    if (p->who == who && p->picture == s_picture) return p;
    const int16_t x = (int16_t)psx_mod_read_half(who + 0x2E), y = (int16_t)psx_mod_read_half(who + 0x30);
    p->known = p->who == who && s_picture - p->picture == 1;
    p->dx = p->known ? x - p->x : 0;
    p->dy = p->known ? y - p->y : 0;
    p->who = who;
    p->picture = s_picture;
    p->x = x;
    p->y = y;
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

/* Flat pictures of things that stand on the map: where they stand, for the light. */
void stand(CPUState *cpu) {
    constexpr uint32_t kScratch = 0x1F800000;
    const uint32_t from = cpu->gpr[31];
    const bool actor = from >= kDrawSprite && from < kDrawSpriteEnd, sprite = from >= us(0x801579A8) && from < us(0x80157CE4), pair = from >= us(0x8015642C) && from < us(0x8015684C);
    if (!actor && !sprite && !pair) return;
    bof3_light_camera((int32_t)cpu->gte_ctrl[25] / 65536.0, (int)(cpu->gte_ctrl[26] & 0xFFFF));
    Bof3Foot foot;
    if (actor) {
        const uint32_t who = psx_mod_read_word(kSelf);
        foot = {(int16_t)psx_mod_read_half(who + 0x30), psx_mod_read_word(who + 0x60) * 4};
        bof3_light_who(who);
    } else if (sprite) foot = {(int16_t)psx_mod_read_half(kScratch + 0x36), cpu->gte_data[19] & 0xFFFF};       /* Area_SceneDrawSprite */
    else foot = bof3_light_foot((int32_t)psx_mod_read_word(kScratch), (int32_t)psx_mod_read_word(kScratch + 4), (int32_t)psx_mod_read_word(kScratch + 8));      /* Area_DrawCellSpritePairs */
    bof3_light_sprite(psx_mod_read_word(kCursor), foot);
}

int add_prim(CPUState *cpu) {
    if (bof3_light_needed()) stand(cpu);
    if (!psx_mod_draw_interpolation_active()) return 0;
    if (writing(cpu->gpr[31]) || !moving(psx_mod_read_half(kGameMode))) return 0;
    const uint32_t from = cpu->gpr[31], first = psx_mod_read_word(kCursor);
    func_override_call_original(cpu);
    const uint32_t end = psx_mod_read_word(kCursor);
    if (end <= first || end - first > 256) return 1;
    const uint32_t what = s_record ? s_record : psx_mod_read_word(kSelf);
    if (from >= kDrawSprite && from < kDrawSpriteEnd) {
        const Place *p = moved(psx_mod_read_word(kSelf));
        psx_mod_draw_owner_moved(first, end, p ? p->dx * 65536 : 0, p ? p->dy * 65536 : 0);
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
    if (!psx_mod_draw_interpolation_active()) return 0;
    const uint32_t before = s_record;                  /* one of these can call another */
    s_record = ((cpu->gpr[4] >> 2) * 31 + cpu->gpr[5] * 0x10001 + cpu->gpr[6] * 0x4F1B) & 0xFFFFFF;
    func_override_call_original(cpu);
    s_record = before;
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
        static char names[std::size(kThings)][24];
        for (size_t i = 0; i < std::size(kThings); ++i) {
            std::snprintf(names[i], sizeof names[i], "bof3.smooth.thing%d", (int)i);
            func_override_add(names[i], kThings[i], kThings[i] == kPlant ? draw_plant : draw_thing, FO_CREDIT_SELF);
        }
    }
} s_register;
}  // namespace

void bof3_smooth_packet(uint32_t buffer, uint32_t at, uint32_t name) { s_own[buffer & 1].push_back({at, name}); }
void bof3_smooth_forget(uint32_t buffer) { s_own[buffer & 1].clear(); }

/* From bof3_picture.cpp, at every DrawOTag, before the list is sent. */
void bof3_smooth_list() {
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
        for (const Packet &p : s_own[psx_mod_read_byte(kBuffer) & 1]) psx_mod_draw_owner_range(p.at, p.at + kPrimSize, OWN | p.name, 0);
    }
    ++s_picture;
}
