/* The picture beyond the PlayStation's: a wide view of the maps.
 *
 * The toolkit draws the strips left and right of the old picture, and [widescreen.cull] in game.toml lets the game
 * send it the tiles and sprites out there. What is left is here: when the wide view is on (only while a map is being
 * drawn, so menus and movies keep their shape), how many columns of tiles the game goes through, and the people it
 * would leave out. Without a wide picture nothing here does anything. Names are from bof3-decomp. */
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "bof3_plants.h"
#include "bof3_where.h"
#include "bof3_scene.h"
#include "bof3_memory.h"
#include "bof3_options.h"
#include "func_override.h"
#include "mod_plugins.h"
#include "cpu_state.h"

extern "C" uint8_t *memory_get_ram_ptr(void);

#include "bof3_light.h"
#include "bof3_seams.h"
#include "bof3_smooth.h"

namespace {

constexpr uint32_t kCameraUpdate = us(0x801527E4);    /* Camera_Update: runs every frame a map is on screen */
constexpr uint32_t kDrawRing = us(0x801530D0);        /* Area_CellDrawRing */
constexpr uint32_t kProjectVisible = us(0x8015A9A4);  /* Actor_ProjectVisible */
constexpr uint32_t kSceneMode = us(0x8014933B);       /* g_AreaSceneMode */
constexpr uint32_t kRefreshCount = us(0x80149333);    /* g_AreaCameraRefreshCount: frames to still draw the tiles in */
constexpr uint32_t kFrameCount = us(0x80143E6C);      /* g_FrameCount */
constexpr uint32_t kDrawOTag = us(0x8017B9CC);        /* DrawOTag(list): everything of a frame goes to the screen here */
constexpr uint32_t kSelf = 0x1F800044;            /* g_Self: the actor being worked on */
constexpr uint32_t kMargins = us(0x80182174);         /* g_ActorCullMargins */
constexpr uint32_t kActors = us(0x8014828C), kActorCount = us(0x8014832D), kMostActors = 40; /* g_AreaGridActors */

uint32_t s_seen_at;    /* the frame a map was last on screen in */
bool s_seen;

int map_on_screen(void) {
    return s_seen && psx_mod_read_word(kFrameCount) - s_seen_at <= 8;
}

/* "Picture shape", at the start and whenever the player changes it. */
void take_shape(void) {
    static unsigned seen = ~0u;
    static char now[8] = "4:3";
    if (seen == bof3_options_generation) return;
    seen = bof3_options_generation;
    const char *shape = bof3_option_get("picture.shape");
    if (!std::strcmp(shape, now)) return;
    std::strncpy(now, shape, sizeof now - 1);
    if (!std::strcmp(shape, "window")) {
        psx_mod_set_adaptive_display_aspect(48, 9);
    } else if (!std::strcmp(shape, "4:3") || !std::strcmp(shape, "stretch")) {      /* bof3_menu.cpp stretches it */
        psx_mod_set_fixed_display_aspect(4, 3);
    } else {
        psx_mod_set_fixed_display_aspect((uint32_t)std::atoi(shape), 9);
    }
}

/* The tiles are only drawn anew while the camera moves, so a picture that has just become wider asks for it. */
int camera_update(CPUState *) {
    static int32_t shown = 0;
    psx_mod_set_world_scene_predicate(map_on_screen);
    take_shape();
    const uint32_t now = psx_mod_read_word(kFrameCount);
    const bool jumped = s_seen && now - s_seen_at > 3;  /* a new map or a loaded state: its lists are not ours */
    s_seen_at = now;
    s_seen = true;
    const int32_t wide = psx_mod_widescreen_view_x_margin();
    if (wide != shown || (jumped && wide > 0)) {
        shown = wide;
        psx_mod_write_byte(kRefreshCount, 3);
    }
    return 0;
}

/* ---- Tiles beyond the game's own window -----------------------------------------------------------------------------
 * The game keeps a window of 28 by 56 tiles and has room for 1024 of them on screen. A wide view of the world map holds
 * more than that. The game then draws the middle as it always does, and the rest is drawn here from the same map data,
 * into the same lists of each row, with packets of our own. */

constexpr uint32_t kMap = us(0x80104000);             /* g_AreaMapBundle */
constexpr uint32_t kCells = us(0x8012C000);           /* g_AreaCells: tile x, tile y, slot */
constexpr uint32_t kGrid = us(0x80141880);            /* g_AreaCellGrid: what stands on each tile */
constexpr uint32_t kLists = us(0x80142CC0);           /* g_AreaCellPacketLists: 6 lists of {first, last} for each row */
constexpr uint32_t kBuffer = us(0x80143D44);          /* g_GfxBufferIndex */
constexpr uint32_t kCamera = us(0x801492E8);          /* g_CameraMatrix */
constexpr uint32_t kOriginX = us(0x80149320), kOriginY = us(0x80149322);
constexpr uint32_t kGridRow = us(0x80149326);
constexpr uint32_t kBackdrop = us(0x8014933A);        /* g_AreaBackdropFlags */
constexpr uint32_t kWorldMap = us(0x80143F02);        /* g_GameArea.request_flags, bit 0 */
constexpr uint32_t kArea = us(0x80143F00);            /* g_GameArea.area_id */
constexpr uint16_t kBridge = 60, kDesert = 189;   /* two places that draw their own sky */
constexpr uint32_t kCameraAngle = us(0x801492D8);
constexpr uint32_t kTilePacket = us(0x801559AC);      /* (x, y) -> the packet of that tile, or 0 when the game does not draw it */
constexpr uint32_t kFloor = us(0x8012D880);           /* g_AreaCellPrims: there it takes them from the start, one after the other */
constexpr uint32_t kDesertScan = us(0x801F6108), kDesertBlocks = us(0x801F6138); /* g_AreaDesertMapScanRows, ...BlockGrid */
constexpr uint32_t kDrawLayer = us(0x80155B40);       /* Area_CellDrawLayer */
constexpr int kColumns = 28, kRows = 56, kRowLists = 55;
constexpr uint32_t kPacket = 40, kMostPackets = 6000;
constexpr uint32_t kPageX = 5, kPageY = 1;        /* where the tiles are in video memory */

/* one arena for each of the two frames in flight, and one for the sky */
uint32_t arena(uint32_t buffer) { return bof3_packet_memory() + buffer * kPacket * kMostPackets; }

const uint8_t *ram(uint32_t at) { return memory_get_ram_ptr() + (at & 0x1FFFFF); }
uint32_t word(uint32_t at) { uint32_t v; std::memcpy(&v, ram(at), 4); return v; }
int half(uint32_t at) { int16_t v; std::memcpy(&v, ram(at), 2); return v; }

struct Point { int32_t x, y, x16, y16; uint16_t z; };      /* a whole dot, the exact place in 1/65536, the distance */

struct Camera {
    int32_t m[9], t[3], ox, oy, far;
    explicit Camera(const CPUState *cpu) {
        ox = (int32_t)cpu->gte_ctrl[24]; oy = (int32_t)cpu->gte_ctrl[25]; far = (int32_t)(cpu->gte_ctrl[26] & 0xFFFF);
        for (int i = 0; i < 9; i++) m[i] = half(kCamera + 2 * i);
        for (int i = 0; i < 3; i++) t[i] = (int32_t)word(kCamera + 20 + 4 * i);
    }
    /* what the console's 3D chip makes of a point */
    bool see(int32_t x, int32_t y, int32_t z, Point &to) const {
        int64_t v[3];
        for (int r = 0; r < 3; r++)
            v[r] = (((int64_t)t[r] << 12) + (int64_t)m[3 * r] * x + (int64_t)m[3 * r + 1] * y + (int64_t)m[3 * r + 2] * z) >> 12;
        if (v[2] <= 500) return false;
        const int64_t n = (((int64_t)far * 0x20000 / v[2]) + 1) / 2;
        const auto exact = [n](int64_t value, int32_t middle) { return (int32_t)std::clamp<int64_t>(value * n + middle, -(4096ll << 16), (4096ll << 16) - 1); };
        to = {(int32_t)((v[0] * n + ox) >> 16), (int32_t)((v[1] * n + oy) >> 16), exact(v[0], ox), exact(v[1], oy),
              (uint16_t)std::min<int64_t>(v[2], 0xFFFF)};
        return true;
    }
    /* the same with the chip's own limits: a point behind the camera ends up at an edge, and the game goes by that */
    void chip(int32_t x, int32_t y, int32_t z, int32_t *sx, int32_t *sy) const {
        int64_t v[3];
        for (int r = 0; r < 3; r++)
            v[r] = (((int64_t)t[r] << 12) + (int64_t)m[3 * r] * x + (int64_t)m[3 * r + 1] * y + (int64_t)m[3 * r + 2] * z) >> 12;
        const int64_t depth = std::clamp<int64_t>(v[2], 0, 0xFFFF);
        const int64_t n = far < depth * 2 ? std::min<int64_t>((((int64_t)far * 0x20000 / depth) + 1) / 2, 0x1FFFF) : 0x1FFFF;
        *sx = (int32_t)std::clamp<int64_t>((std::clamp<int64_t>(v[0], -0x8000, 0x7FFF) * n + ox) >> 16, -0x400, 0x3FF);
        *sy = (int32_t)std::clamp<int64_t>((std::clamp<int64_t>(v[1], -0x8000, 0x7FFF) * n + oy) >> 16, -0x400, 0x3FF);
    }
};

struct Map {
    int width, height, ox, oy;
    uint32_t cells, grid, tiles, records;
    Map() {
        width = *ram(kMap); height = *ram(kMap + 1);
        ox = half(kOriginX); oy = half(kOriginY);
        cells = kMap + 0x30;
        grid = kMap + 4u * (uint16_t)half(kMap + 2);
        tiles = grid + 4u * (uint32_t)((width * height + 1) / 2);
        records = kMap + 4u * (uint16_t)half(kMap + 0x24);
    }
    uint32_t corners(int x, int y) const { return cells + 4u * (uint32_t)(y * width + x); }
    /* the window of the game holds this tile */
    bool inside(int x, int y) const {
        const unsigned row = (unsigned)(x - ox + y - oy);
        const int column = x - ox - ((int)row + 1) / 2;
        return row < (unsigned)kRows && column >= 0 && column < kColumns;
    }
};

/* Area_ApplyTileToQuad: the texture of one tile, from its word in the map */
Bof3TileTexture texture_of(uint32_t part) {
    Bof3TileTexture t;
    uint32_t (&uv)[4] = t.uv;
    const uint32_t direct = !(part >> 31), sheet = part >> 28 & 3;
    if (part & 0x800) {
        const uint32_t row = kMap + 4u * (uint16_t)half(kMap + 6 + 4 * sheet) + 8 * (part & 0x7FF);
        const uint32_t a = word(row), b = word(row + 4);
        uv[0] = (a >> 24) | (a >> 16 & 0xFF) << 8; uv[1] = (a >> 8 & 0xFF) | (a & 0xFF) << 8;
        uv[2] = (b >> 24) | (b >> 16 & 0xFF) << 8; uv[3] = (b >> 8 & 0xFF) | (b & 0xFF) << 8;
    } else {
        uint32_t u = (part & 0xF) << 4, v = part & 0xF0, w = 15, h = 15;
        if (part & 0xF00) {
            const uint32_t a = word(kMap + 4u * (uint16_t)half(kMap + 4 + 4 * sheet) + 4 * (part & 0xFF));
            u = a >> 24; v = a >> 16 & 0xFF; w = a >> 8 & 0xFF; h = a & 0xFF;
        }
        const uint32_t right = (u + w) & 0xFF, low = (v + h) & 0xFF;
        uv[0] = u | v << 8; uv[1] = right | v << 8; uv[2] = u | low << 8; uv[3] = right | low << 8;
    }
    auto swap = [&uv](int a, int b) { const uint32_t t = uv[a]; uv[a] = uv[b]; uv[b] = t; };
    if (part & 0x40000) {                         /* a quarter turn */
        const uint32_t t = uv[0];
        uv[0] = uv[2]; uv[2] = uv[3]; uv[3] = uv[1]; uv[1] = t;
    }
    if (part & 0x10000) { swap(0, 1); swap(2, 3); }
    if (part & 0x20000) { swap(0, 2); swap(1, 3); }
    const uint32_t colours = part >> 24 & 0xF;
    t.clut = (colours * direct + 0x1E3) << 6;
    if (!direct) t.clut |= colours;
    t.page = direct << 7 | (part >> 12 & 3) << 5 | kPageY << 4 | (kPageX + 2 * sheet);
    return t;
}
void put_texture(uint32_t at, uint32_t part) {
    const auto [uv, clut, page] = texture_of(part);
    const uint32_t light = part >> 16 & 0xF8;
    psx_mod_write_word(at + 4, 0x2C000000u | (part >> 15 & 1) << 25 | light << 16 | light << 8 | light);
    psx_mod_write_word(at + 12, uv[0] | (clut & 0xFFFF) << 16);
    psx_mod_write_word(at + 20, uv[1] | page << 16);
    psx_mod_write_word(at + 28, uv[2]);
    psx_mod_write_word(at + 36, uv[3]);
}

uint32_t s_beyond[2][256][256];                       /* the packets of the tiles drawn here, for what is laid onto them */

struct Drawer {
    uint32_t next, end, buffer;
    uint32_t place = 0, side = 0;                      /* for smooth motion: the tile, and which piece of it */
    /* adds a packet to the end of a list of a row, the way the game does */
    uint32_t add(uint32_t part, int row, uint32_t list, const Point (&xy)[4]) {
        if (next + kPacket > end) return 0;
        const uint32_t at = next, last = kLists + 0x30u * (uint32_t)row + 8 * (buffer + list) + 4;
        next += kPacket;
        put_texture(at, part);
        for (uint32_t i = 0; i < 4; i++)
            bof3_seams_corner(at + 8 + 8 * i, (uint32_t)(uint16_t)xy[i].x | (uint32_t)xy[i].y << 16, xy[i].x16, xy[i].y16, xy[i].z);
        const uint32_t before = psx_mod_read_word(last);
        psx_mod_write_word(at, 9u << 24);
        psx_mod_write_word(before, (psx_mod_read_word(before) & 0xFF000000u) | (at & 0xFFFFFF));
        psx_mod_write_word(last, at);
        bof3_smooth_packet(buffer, at, side << 16 | place);
        return at;
    }
};

void draw_beyond(const CPUState *cpu, int32_t wide, const uint8_t *held) {       /* held: tiles of the window left to us */
    if (!bof3_packet_memory()) return;
    const uint32_t buffer = psx_mod_read_byte(kBuffer) & 1;
    const Map map;
    const Camera camera(cpu);
    static uint8_t drawn[256][256];
    std::memset(drawn, 0, sizeof drawn);
    for (int i = 0; i < kColumns * kRows; i++) {
        const uint8_t *cell = ram(kCells + 4u * (uint32_t)i);
        if (!held[i] && (cell[2] | (cell[3] & 0x0F))) drawn[cell[1]][cell[0]] = 1;
    }
    Drawer out{arena(buffer), arena(buffer + 1), buffer};
    bof3_smooth_forget(buffer);
    std::memset(s_beyond[buffer], 0, sizeof s_beyond[buffer]);
    /* These six world maps are filled up with the makers' empty tile, thin lines around one colour. */
    const uint16_t area = psx_mod_read_half(kArea);
    const bool some = area == 16 || area == 33 || area == 45 || area == 65 || area == 115 || area == 151;
    const auto unmade = [some](uint32_t part) { return some && bof3_unmade_tile(part); };
    for (int y = 1; y < map.height - 1; y++) {
        for (int x = 1; x < map.width - 1; x++) {
            if (drawn[y][x]) continue;
            const uint32_t at = map.corners(x, y);
            const int8_t *h = (const int8_t *)ram(at);
            const int32_t px = (x << 7) - 0x4040, py = (y << 7) - 0x4040;
            Point top[4];
            if (!camera.see(px, py, -h[0] * 16, top[0])) continue;
            if (top[0].x < -50 - wide || top[0].x > 370 + wide || top[0].y < -200 || top[0].y > 290) continue;
            const uint32_t tile = (uint16_t)half(map.grid + 2u * (uint32_t)(y * map.width + x));
            if (!tile) continue;
            if (!camera.see(px + 0x80, py, -h[1] * 16, top[1]) ||
                !camera.see(px, py + 0x80, -h[2] * 16, top[2]) ||
                !camera.see(px + 0x80, py + 0x80, -h[3] * 16, top[3])) continue;
            uint32_t entry = map.tiles + 4 * tile, part = word(entry);
            out.place = (uint32_t)(y << 8 | x);
            out.side = kSmoothTile;
            int row = x - map.ox + y - map.oy;
            row = row < 0 ? 0 : row >= kRowLists ? kRowLists - 1 : row;
            const bool under = part >> 30 & 1, raised = part >> 14 & 1;
            if (unmade(part)) {}
            else if (under && raised) s_beyond[buffer][y][x] = out.add(part, row ? row - 1 : 0, 0, top);
            else s_beyond[buffer][y][x] = out.add(part, row, under ? 2 : 0, top);
            entry += 4;
            const int8_t *south = (const int8_t *)ram(map.corners(x, y + 1)), *east = h + 4;
            if (south[0] < h[2] || south[1] < h[3]) {
                Point wall[4] = {top[2], top[3]};
                part = word(entry);
                entry += 4;
                out.side = kSmoothSouth;
                if (!unmade(part) && camera.see(px, py + 0x80, -south[0] * 16, wall[2]) &&
                    camera.see(px + 0x80, py + 0x80, -south[1] * 16, wall[3]))
                    out.add(part, row, part >> 30 & 1 ? 0 : 2, wall);
            }
            if (east[0] < h[1] || east[2] < h[3]) {
                Point wall[4] = {top[3], top[1]};
                part = word(entry);
                out.side = kSmoothEast;
                if (part && !unmade(part) && camera.see(px + 0x80, py, -east[0] * 16, wall[3]) &&
                    camera.see(px + 0x80, py + 0x80, -east[2] * 16, wall[2]))
                    out.add(part, row, part >> 30 & 1 ? 0 : 2, wall);
            }
        }
    }
}

/* The game leaves out some columns of its window at both sides, by the camera's angle and height. Scene mode 0x23 is
 * its own way to leave out none. On the world map, and wherever a very wide picture needs more pieces than the game has
 * room for, it only gets the tiles of the old picture, so it never runs out. */
constexpr int kRoom = 1024;
bool crowded(const Map &map, const Camera &camera, int32_t wide) {
    int pieces = 0;
    for (int i = 0; i < kColumns * kRows; i++) {
        const uint32_t at = kCells + 4u * (uint32_t)i;
        const int x = *ram(at), y = *ram(at + 1);
        if (!x || !y || !half(map.grid + 2u * (uint32_t)(y * map.width + x))) continue;
        const int8_t *h = (const int8_t *)ram(map.corners(x, y)), *south = (const int8_t *)ram(map.corners(x, y + 1)), *east = h + 4;
        Point to;
        if (!camera.see((x << 7) - 0x4040, (y << 7) - 0x4040, -h[0] * 16, to) || to.x < -50 - wide || to.x > 370 + wide) continue;
        pieces += 1 + (south[0] < h[2] || south[1] < h[3]) + (east[0] < h[1] || east[2] < h[3]);
    }
    return pieces > kRoom - 24;
}

int draw_ring(CPUState *cpu) {
    const int32_t wide = psx_mod_widescreen_view_x_margin();
    if (wide <= 0) return 0;
    const uint8_t mode = psx_mod_read_byte(kSceneMode);
    static uint8_t held[kColumns * kRows];
    std::memset(held, 0, sizeof held);
    bool edge = false;
    const Map map;
    const Camera camera(cpu);
    const bool world = psx_mod_read_byte(kWorldMap) & 1, split = world || crowded(map, camera, wide);
    if (split) {
        for (int i = 0; i < kColumns * kRows; i++) {
            const uint32_t at = kCells + 4u * (uint32_t)i;
            const int x = *ram(at), y = *ram(at + 1);
            Point to;
            if (!x || !y) { edge = true; continue; }
            const int8_t h = (int8_t)*ram(map.corners(x, y));
            if (camera.see((x << 7) - 0x4040, (y << 7) - 0x4040, -h * 16, to) && to.x >= -50 && to.x <= 370) continue;
            held[i] = (uint8_t)x;
            psx_mod_write_byte(at, 0);
        }
    }
    psx_mod_write_byte(kSceneMode, 0x23);
    func_override_call_original(cpu);
    psx_mod_write_byte(kSceneMode, mode);
    if (split) {
        for (int i = 0; i < kColumns * kRows; i++) if (held[i]) psx_mod_write_byte(kCells + 4u * (uint32_t)i, held[i]);
        if (world && !edge) psx_mod_write_byte(kBackdrop, psx_mod_read_byte(kBackdrop) & 0xFE);
    }
    draw_beyond(cpu, wide, held);
    return 1;
}

/* Area_CellFindQuad. The shadow of a cloud on the world map copies the corners of the tiles it lies on. It stopped at the edge of the
 * old picture, where the tiles are ours. */
int tile_packet(CPUState *cpu) {
    const int x = (int16_t)cpu->gpr[4], y = (int16_t)cpu->gpr[5];
    const uint32_t from = cpu->gpr[31];
    func_override_call_original(cpu);
    if (x < 0 || y < 0 || x > 255 || y > 255) return 1;
    if (psx_mod_widescreen_view_x_margin() > 0)
        if (const uint32_t ours = s_beyond[psx_mod_read_byte(kBuffer) & 1][y][x]) cpu->gpr[2] = ours;
    if (cpu->gpr[2]) bof3_smooth_laid((uint32_t)(y << 8 | x), from);
    return 1;
}

/* The Desert of Death makes its own floor: rows of tiles from the camera's place, by which of 8 ways it looks. The game
 * leaves out those beyond the old picture; here they are drawn. */
void draw_desert(const CPUState *cpu, int32_t wide) {
    if (!bof3_packet_memory()) return;
    const Camera camera(cpu);
    const Map map;
    const int way = ((half(kCameraAngle + 4) + 0x100) >> 9) & 7, slant = way & 1 ? 0 : 12;
    const int8_t *scan = (const int8_t *)ram(kDesertScan + 6u * (uint32_t)way);
    const int a = scan[1], b = scan[2], c = scan[4], d = scan[5], rows = kRows - slant, columns = kColumns + slant;
    const int turn = a * d - b * c;
    if (!turn) return;
    auto cell_at = [](int x, int y) {
        const uint32_t block = *ram(kDesertBlocks + (uint32_t)((y & 0xF0) | (x & 0xF0) >> 4));
        return ((block & 0xF0) | (uint32_t)(y & 0xF)) * 0x60 + ((block & 0xF) << 4 | (uint32_t)(x & 0xF));
    };
    constexpr int kReach = 80, kSpan = 2 * kReach;
    static uint8_t drawn[kSpan][kSpan];
    std::memset(drawn, 0, sizeof drawn);
    /* what the game has drawn just now, by its own rules */
    const int mx = map.ox + columns / 2 * a + rows / 2 * b / 2, my = map.oy + columns / 2 * c + rows / 2 * d / 2;
    const uint32_t buffer = psx_mod_read_byte(kBuffer) & 1;
    bof3_smooth_forget(buffer);
    int left = 1024;
    for (int row = 0; row < rows && left; row++) {
        for (int column = 0; column < columns && left; column++) {
            const int x = map.ox + column * a + row * b / 2, y = map.oy + column * c + (row + 1) * d / 2;
            const int8_t h = (int8_t)*ram(map.cells + 4 * cell_at(x, y));
            int32_t sx, sy;
            camera.chip((x << 7) - 0x4040, (y << 7) - 0x4040, -h * 16, &sx, &sy);
            if (sy >= 0x79 ? sx < -0xC7 || sx >= 0x2CF - 0xC7 : sx < -0x31 || sx >= 0x1A3 - 0x31) continue;
            bof3_smooth_packet(buffer, kFloor + 80u * (uint32_t)(1024 - left) + 40u * buffer, (uint32_t)((y & 0xFF) << 8 | (x & 0xFF)));
            left--;
            const int gx = x - mx + kReach, gy = y - my + kReach;
            if (gx >= 0 && gx < kSpan && gy >= 0 && gy < kSpan) drawn[gy][gx] = 1;
        }
    }
    if (wide <= 0) return;
    Drawer out{arena(buffer), arena(buffer + 1), buffer};
    for (int gy = 0; gy < kSpan; gy++) {
        for (int gx = 0; gx < kSpan; gx++) {
            if (drawn[gy][gx]) continue;
            const int x = gx + mx - kReach, y = gy + my - kReach;
            const int up = 2 * a * (y - map.oy) - 2 * c * (x - map.ox) - a * d;
            const int row = turn > 0 ? up / turn : -up / -turn;
            if (up * turn < 0 || row >= rows) continue;
            const uint32_t cell = cell_at(x, y);
            const int8_t *h = (const int8_t *)ram(map.cells + 4 * cell);
            const int32_t px = (x << 7) - 0x4040, py = (y << 7) - 0x4040;
            Point xy[4];
            if (!camera.see(px, py, -h[0] * 16, xy[0])) continue;
            const int32_t near = xy[0].y >= 0x79 ? 0xC7 : 0x31;
            if (xy[0].x < -near - wide || xy[0].x > 320 + near + wide || xy[0].y > 500) continue;
            if (!camera.see(px + 0x80, py, -h[1] * 16, xy[1]) ||
                !camera.see(px, py + 0x80, -h[2] * 16, xy[2]) ||
                !camera.see(px + 0x80, py + 0x80, -h[3] * 16, xy[3])) continue;
            out.place = (uint32_t)((y & 0xFF) << 8 | (x & 0xFF));
            out.side = kSmoothOwn;
            const uint32_t look = word(map.tiles + 4u * (uint16_t)half(map.grid + 2 * cell));
            out.add((look & 0x0F0000FF) | 0x800000, kRows - 1 - row, 0, xy);
        }
    }
}

/* What stands on the tiles beyond the window: the game's own function draws it, given a row of those instead. */
int draw_layer(CPUState *cpu) {
    const int32_t wide = psx_mod_widescreen_view_x_margin();
    const int layer = (int)cpu->gpr[4];
    if (psx_mod_read_half(kArea) == kDesert) {
        if (layer == 0 && (wide > 0 || psx_mod_draw_interpolation_active())) draw_desert(cpu, wide);
        return 0;
    }
    if (wide <= 0) return 0;
    const uint32_t ra = cpu->gpr[31], sp = cpu->gpr[29];
    func_override_call_original(cpu);
    if (layer < 0 || layer >= kRowLists) return 1;
    const Map map;
    uint16_t found[512];
    int count = 0;
    uint32_t at = map.records;
    for (int i = 0; i < 4000 && count < 512; i++) {
        const uint32_t header = word(at);
        if (!header || !(header >> 16)) break;
        const int x = header >> 8 & 0xFF, y = header & 0xFF, row = x - map.ox + y - map.oy, across = x - map.ox - (y - map.oy);
        const int near = row < 0 ? 0 : row >= kRowLists ? kRowLists - 1 : row;
        if (near == layer && !(row == near && across >= 0 && across < kRows))
            found[count++] = (uint16_t)((at - map.records) / 4 + 1);
        at += (header >> 16) * 4;
    }
    if (!count) return 1;
    int row = half(kGridRow) + layer + 1;
    if (row >= kRows) row -= kRows;
    const uint32_t list = kLists + 0x30u * (uint32_t)layer + 8u * (psx_mod_read_byte(kBuffer) & 1u);
    const uint32_t cells = kGrid + 2u * kColumns * (uint32_t)row, first = psx_mod_read_word(list);
    uint16_t own[kColumns];
    for (int i = 0; i < kColumns; i++) own[i] = psx_mod_read_half(cells + 2u * (uint32_t)i);
    psx_mod_write_word(list, 0);
    for (int done = 0; done < count; done += kColumns) {
        for (int i = 0; i < kColumns; i++)
            psx_mod_write_half(cells + 2u * (uint32_t)i, done + i < count ? found[done + i] : 0);
        cpu->gpr[4] = (uint32_t)layer;
        cpu->gpr[31] = ra;
        cpu->gpr[29] = sp;
        func_override_call_original(cpu);
    }
    psx_mod_write_word(list, first);
    for (int i = 0; i < kColumns; i++) psx_mod_write_half(cells + 2u * (uint32_t)i, own[i]);
    return 1;
}

/* An actor left out for being too far to the side is put back when the wide view shows that place. */
int project_visible(CPUState *cpu) {
    const int32_t wide = psx_mod_widescreen_x_margin();
    if (wide <= 0) return 0;
    func_override_call_original(cpu);
    const uint32_t self = psx_mod_read_word(kSelf);
    const uint8_t flags = psx_mod_read_byte(self);
    if (!(flags & 0x80)) return 1;
    const uint32_t row = kMargins + (psx_mod_read_byte(psx_mod_read_word(self + 0x54) + 3) >> 3 & 1) * 4;
    const int x = (int16_t)psx_mod_read_half(self + 0x2E), y = (int16_t)psx_mod_read_half(self + 0x30);
    const int right = psx_mod_read_byte(row), left = psx_mod_read_byte(row + 1);
    const int bottom = psx_mod_read_byte(row + 2), top = psx_mod_read_byte(row + 3);
    const uint8_t count = psx_mod_read_byte(kActorCount);
    if (x > 320 + right + wide || x < -left - wide || y > 240 + bottom || y < -top) return 1;
    psx_mod_write_byte(self, flags & 0x7F);
    if (count < kMostActors) {
        psx_mod_write_byte(kActorCount, count + 1);
        psx_mod_write_word(kActors + 4 * count, self);
    }
    return 1;
}

/* One more piece of a strip of sky, this far to the side, drawn right after the piece itself. */
void repeat_piece(uint32_t at, int32_t by) {
    static uint32_t next = 0;
    if (!bof3_packet_memory()) return;
    const uint32_t copy = arena(2) + kPacket * (next++ % 64);
    for (uint32_t i = 0; i < kPacket; i += 4) psx_mod_write_word(copy + i, psx_mod_read_word(at + i));
    for (uint32_t i = 8; i < kPacket; i += 8)
        psx_mod_write_half(copy + i, (uint16_t)(psx_mod_read_half(at + i) + (uint32_t)by));
    /* the picture chip knows no place beyond 1023 and leaves such a piece out: it is cut at 1000, far beyond any picture */
    constexpr int32_t kLast = 1000;
    const int32_t left = (int16_t)psx_mod_read_half(copy + 8), right = (int16_t)psx_mod_read_half(copy + 16);
    if (right > kLast && left < kLast) {
        const int32_t u = psx_mod_read_byte(copy + 12), to = psx_mod_read_byte(copy + 20);
        for (uint32_t c = 16; c <= 32; c += 16) {
            psx_mod_write_half(copy + c, kLast);
            psx_mod_write_byte(copy + c + 4, (uint8_t)(u + (to - u) * (kLast - left) / (right - left)));
        }
    }
    psx_mod_write_word(at, (psx_mod_read_word(at) & 0xFF000000u) | (copy & 0xFFFFFF));
}

#if !defined(PSX_NO_DEBUG_TOOLS)
/* For tests, with BOF3_CHECK_LIST=1: is every drawing command sent whole? A link that leads astray, or a packet whose commands do not
 * add up to its length, makes the picture chip draw what is no drawing, and that can stay in the picture memory for good.
 * "bof3.list" answers with the lists looked at, the faulty ones, and fills and copies, which the game does not send this way. */
struct { unsigned lists = 0, faulty = 0, fills = 0, longest = 0; char first[160] = ""; } s_checked;
void check_list(uint32_t node, const char *when) {
    static const bool on = std::getenv("BOF3_CHECK_LIST") != nullptr;
    if (!on) return;
    ++s_checked.lists;
    const auto wrong = [&](uint32_t at, uint32_t c, const char *what) {
        if (!s_checked.faulty++) std::snprintf(s_checked.first, sizeof s_checked.first, "%s: %s, packet %08X tag %08X, word %08X at %08X, area %d", when, what, at, psx_mod_read_word(at), psx_mod_read_word(c), c, psx_mod_read_half(kArea));
        if (s_checked.faulty < 40) std::fprintf(stderr, "[list] %s: %s, packet %08X tag %08X, word %08X at %08X\n", when, what, at, psx_mod_read_word(at), psx_mod_read_word(c), c);
    };
    unsigned n = 0;
    for (; n < 20000; ++n) {
        const uint32_t at = 0x80000000u | (node & 0xFFFFFF), tag = psx_mod_read_word(at & ~3u), next = at + 4 + (tag >> 24) * 4;
        if (at & 3 || (at >= 0x80200000u && (at < arena(0) || at >= arena(0) + 0x200000u))) { wrong(at & ~3u, at & ~3u, "a link to nowhere"); return; }
        for (uint32_t c = at + 4; c < next;) {
            const uint32_t word = psx_mod_read_word(c), kind = word >> 24;
            uint32_t words = 0;
            if (kind <= 1 || (kind >= 0xE1 && kind <= 0xE6)) words = 1;
            else if (kind >= 0x20 && kind < 0x40) words = 1 + (kind & 8 ? 4 : 3) * (1 + (kind >> 2 & 1)) + (kind & 0x10 ? (kind & 8 ? 3 : 2) : 0);
            else if (kind >= 0x40 && kind < 0x60) {
                if (!(kind & 8)) words = kind & 0x10 ? 4 : 3;
                else for (uint32_t w = c + 4; w < next && !words; w += 4) if ((psx_mod_read_word(w) & 0xF000F000u) == 0x50005000u) words = (w - c) / 4 + 1;
            } else if (kind >= 0x60 && kind < 0x80) words = 2 + (kind >> 2 & 1) + (kind >> 3 & 3 ? 0 : 1);
            else if (kind == 2 || (kind >= 0x80 && kind < 0xE0)) { ++s_checked.fills; words = kind == 2 ? 3 : 4; if (kind >= 0xA0) { wrong(at, c, "a picture sent in a list"); break; } }
            if (!words) { wrong(at, c, "no such command"); break; }
            if (c + words * 4 > next) { wrong(at, c, "cut short"); break; }
            c += words * 4;
        }
        if ((tag & 0xFFFFFF) == 0xFFFFFF) break;
        node = tag;
    }
    if (n >= 20000) wrong(0x80000000u | (node & 0xFFFFFC), 0x80000000u | (node & 0xFFFFFC), "a list without an end");
    s_checked.longest = std::max(s_checked.longest, n);
}
int checked(const char *, char *out, int cap) {
    std::snprintf(out, (size_t)cap, "%u %u %u %u %s", s_checked.lists, s_checked.faulty, s_checked.fills, s_checked.longest, s_checked.first);
    s_checked = {};
    return 0;
}
[[maybe_unused]] const int s_checked_command = psx_mod_register_command("bof3.list", checked);
#else
void check_list(uint32_t, const char *) {}
#endif

/* Skies, fades, flashes and dark bars are plain rectangles as wide as the old screen, made in many places of the game.
 * All of them pass here: those are made as wide as the picture. */
int widen_list(CPUState *cpu) {
    bof3_plants_picture();
    bof3_smooth_list();
    bof3_seams_list(cpu->gpr[4]);
    bof3_light_list(map_on_screen());
    bof3_smooth_drawn();
    const int32_t wide = psx_mod_widescreen_view_x_margin();
    if (wide <= 0 || !map_on_screen()) return 0;
    auto x = [](uint32_t at) { return (int32_t)(int16_t)psx_mod_read_half(at); };
    auto set = [](uint32_t at, int32_t v) { psx_mod_write_half(at, (uint16_t)v); };
    const uint16_t area = psx_mod_read_half(kArea);
    const bool own_sky = area == kBridge || area == kDesert;
    uint32_t node = cpu->gpr[4];
    for (int i = 0; i < 20000; i++) {
        const uint32_t at = 0x80000000u | (node & 0xFFFFFC), tag = psx_mod_read_word(at);
        const uint32_t kind = (tag >> 24) ? psx_mod_read_byte(at + 7) & 0xFC : 0;
        if (kind == 0x60) {                              /* a tile: corner, then width and height */
            const int32_t left = x(at + 8), width = x(at + 12);
            if (left <= 0 && left > -wide && left + width >= 319) {
                set(at + 8, -wide);
                set(at + 12, 320 + 2 * wide);
            }
        } else if (kind == 0x28 || kind == 0x38) {       /* four corners, one colour or one each */
            const uint32_t step = kind == 0x28 ? 4 : 8;
            const uint32_t corner[4] = {at + 8, at + 8 + step, at + 8 + 2 * step, at + 8 + 3 * step};
            const int32_t a = x(corner[0]), b = x(corner[1]);
            const int32_t left = a < b ? a : b, right = a < b ? b : a;
            if (left <= 0 && left > -wide && right >= 319 && x(corner[2]) == a && x(corner[3]) == b &&
                x(corner[0] + 2) == x(corner[1] + 2) && x(corner[2] + 2) == x(corner[3] + 2)) {
                for (uint32_t c : corner) set(c, x(c) == left ? -wide : 320 + wide);
            } else if (own_sky && kind == 0x38 && x(corner[0] + 2) == x(corner[1] + 2) && x(corner[2]) == a && x(corner[3]) == b) {
                if (a == 0) { set(corner[0], -wide); set(corner[2], -wide); }     /* haze: four pieces side by side */
                if (b == 320) { set(corner[1], 320 + wide); set(corner[3], 320 + wide); }
                /* The haze gets black behind the sea, and a very wide picture sees past the sea's sides: there it stays white. */
                if (area == kBridge && wide > 270)
                    for (uint32_t c = 0; c < 8; c += 4) psx_mod_write_word(at + 20 + c * 2, psx_mod_read_word(at + 4) & 0xFFFFFF);
            }
        } else if (own_sky && kind == 0x2C) {            /* clouds: 3 pieces of 256; the horizon: 1 of 320 */
            const int32_t a = x(at + 8), b = x(at + 16), by = b - a == 256 ? 768 : b - a == 320 ? 320 : 0;
            if (by && x(at + 24) == a && x(at + 32) == b && x(at + 10) == x(at + 18) && x(at + 26) == x(at + 34)) {
                for (int32_t to = by; a + to < 320 + wide; to += by) repeat_piece(at, to);
                for (int32_t to = by; b - to > -wide; to += by) repeat_piece(at, -to);
            }
        }
        if ((tag & 0xFFFFFF) == 0xFFFFFF) break;
        node = tag;
    }
    return 0;
}

int draw_list(CPUState *cpu) {
    check_list(cpu->gpr[4], "from the game");
    widen_list(cpu);
    check_list(cpu->gpr[4], "sent");
    return 0;
}

/* A closed window of the menus waits right beside the old picture, where a wide one would show its edge. The game draws its
 * windows one by one here: what lies wholly beyond the old picture moves out of the wide one too. */
constexpr uint32_t kPanels = us(0x80158C80), kPanelTasks = us(0x80148330), kPanelNow = us(0x80148648), kPanelLayer = us(0x8014864C);
constexpr uint32_t kPanelHandlers = us(0x80149B0C), kPacketCursor = us(0x8014598C), kPanelSize = 0x24, kPanelCount = 22;

/* The packets of the window being drawn. They do not lie one right behind the other: before the ground of a window the game keeps a
 * rectangle in the same memory. So each is noted when the game hands it over. */
std::vector<uint32_t> s_window;
bool s_in_window = false;

/* Every corner of those packets, by a visitor (address of its x, width to its right). A packet can hold several commands: a letter is
 * often a change of mode with the sprite behind it. */
template <class Visit> void corners(Visit visit) {
    for (const uint32_t at : s_window) {
        const uint32_t next = at + 4 + (psx_mod_read_word(at) >> 24) * 4;
        for (uint32_t c = at + 4; c < next;) {
            const uint32_t kind = psx_mod_read_byte(c + 3);
            if (kind >= 0x20 && kind < 0x40) {
                const uint32_t step = 4 + (kind & 4) + (kind & 0x10 ? 4 : 0), count = kind & 8 ? 4 : 3;
                for (uint32_t i = 0; i < count; ++i) visit(c + 4 + i * step, 0);
                c += count * step + (kind & 0x10 ? 0 : 4);
            } else if (kind >= 0x40 && kind < 0x60) {
                const uint32_t step = kind & 0x10 ? 8 : 4;
                uint32_t left = kind & 8 ? 256 : 2;
                for (c += 4; c < next && left; --left, c += step) {
                    if ((psx_mod_read_word(c) & 0xF000F000u) == 0x50005000u) break;      /* the end of a longer line */
                    visit(c, 0);
                }
                c = kind & 8 ? next : kind & 0x10 ? c - 4 : c;
            } else if (kind >= 0x60 && kind < 0x80) {
                const uint32_t size = kind >> 3 & 3, more = c + 8 + (kind & 4);
                visit(c + 4, size == 0 ? (int32_t)psx_mod_read_half(more) : size == 1 ? 1 : size == 2 ? 8 : 16);
                c = more + (size == 0 ? 4 : 0);
            } else c += 4;
        }
    }
}

int draw_panels(CPUState *cpu) {
    const int32_t wide = psx_mod_widescreen_view_x_margin();
    if (wide <= 0 || !map_on_screen()) return 0;
    for (uint32_t layer = psx_mod_read_byte(kPanelLayer); layer < 3; ++layer)
        for (uint32_t i = 0, task = kPanelTasks; i < kPanelCount; ++i, task += kPanelSize) {
            if (!psx_mod_read_byte(task) || psx_mod_read_byte(task + 15) != layer) continue;
            psx_mod_write_word(kPanelNow, task);
            s_window.clear();
            s_in_window = true;
            psx_mod_call_guest(cpu, psx_mod_read_word(kPanelHandlers + 4 * psx_mod_read_byte(task + 1)), kPanels + 0xDC, 0, 0, 0, 0);
            s_in_window = false;
            const uint32_t end = psx_mod_read_word(kPacketCursor);       /* with its memory full the game leaves a packet out */
            while (!s_window.empty() && s_window.back() >= end) s_window.pop_back();
            int32_t left = 0x7FFF, right = -0x7FFF;
            corners([&](uint32_t at, int32_t width) {
                const int32_t x = (int16_t)psx_mod_read_half(at);
                left = std::min(left, x);
                right = std::max(right, x + width);
            });
            if (left > right || (left < 320 && right > 0)) continue;
            const int32_t by = left >= 320 ? wide : -wide;
            corners([&](uint32_t at, int32_t) { psx_mod_write_half(at, (uint16_t)(psx_mod_read_half(at) + by)); });
        }
    return 1;
}

struct Register {
    Register() {
        func_override_add("bof3.wide.camera", kCameraUpdate, camera_update, FO_CREDIT_SELF);
        func_override_add("bof3.wide.panels", kPanels, draw_panels, FO_CREDIT_SELF);
        func_override_add("bof3.wide.shapes", kDrawOTag, draw_list, FO_CREDIT_SELF);
        func_override_add("bof3.wide.laid", kTilePacket, tile_packet, FO_CREDIT_SELF);
        func_override_add("bof3.wide.tiles", kDrawRing, draw_ring, FO_CREDIT_SELF);
        func_override_add("bof3.wide.things", kDrawLayer, draw_layer, FO_CREDIT_SELF);
        func_override_add("bof3.wide.actors", kProjectVisible, project_visible, FO_CREDIT_SELF);
    }
} s_register;

}  // namespace

void bof3_window_packet(uint32_t at) {
    if (s_in_window && (s_window.empty() || s_window.back() != at)) s_window.push_back(at);
}
Bof3TileTexture bof3_tile_texture(uint32_t part) { return texture_of(part); }
bool bof3_unmade_tile(uint32_t part) { return (part & ~0x40000000u) == 0x01800000; }
