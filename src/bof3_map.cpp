/* The map of the Field Guide. It watches where the party walks and remembers what could be seen from there: the
 * game's own tiles, walls and things of every cell that was on the screen, doors and what there is to find. Whether a chest
 * is open is read from the game itself.
 *
 * Every playthrough has a folder of its own in saves/maps, named by a number in bytes of the save that the game never
 * uses; every place is one small file in it. Addresses and names are from bof3-decomp. */
#include "bof3_where.h"
#include "bof3_map.h"
#include "bof3_learn.h"
#include "bof3_scene.h"
#include "bof3_guide.h"
#include "bof3_options.h"
#include "bof3_rando_gen.h"
#include "mod_plugins.h"

#include <algorithm>
#include <bitset>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <chrono>
#include <cstdlib>
#include <iterator>
#include <mutex>
#include <zlib.h>

namespace {

/* The request is one byte. The one behind it is the camera's: 1 for good once the view was turned to the left. */
constexpr uint32_t kGameMode = us(0x80143B90), kRequest = us(0x80143BB0), kArea = us(0x80143F00), kWorldMap = us(0x80143F02);
constexpr uint32_t kCodes = us(0x8014931C), kMap = us(0x80104000);                  /* g_AreaMapBundle: width and height come first */
constexpr uint32_t kLeader = us(0x80145E90), kX = kLeader + 0x36, kY = kLeader + 0x3A;
constexpr uint32_t kMaps = us(0x8017F974), kExits = 0x20, kExitLists = 0x24, kExitCounts = 0x28, kLastExit = 0x30;
constexpr uint32_t kSave = us(0x801448D8), kStory = kSave + 0x5B0, kRyuLevel = kSave + 0x90 + 6;
constexpr int FIELD = 2, kAreas = 200, kNowhere = 0xFFFF;

struct Door { uint8_t x, y; uint16_t to; uint8_t to_x, to_y; bool operator==(const Door &) const = default; };
struct Thing { uint8_t x, y; uint16_t flag; uint8_t kind; bool operator==(const Thing &) const = default; bool open() const { return kind != BOF3_UNSEEN; } };       /* open: in plain sight */
struct Place {
    int area = -1, w = 0, h = 0;
    bool world = false, changed = false;
    std::vector<uint8_t> seen;                         /* of every cell */
    Bof3Scene scene;                                   /* what there is to draw on them */
    std::vector<Door> doors;
    std::vector<Thing> things;
};

std::mutex s_lock;
uint32_t s_game = 0;                                   /* the playthrough s_been belongs to */
std::bitset<kAreas> s_been;
Place s_here, s_other;                                 /* where the party is, and a place somebody looks up */
double s_view_x = 0, s_view_y = 0, s_view_k = 1, s_aim_x = 0, s_aim_y = 0;       /* the part of the picture shown last; where to look closer */
bool s_aimed = false;
struct Frame { int x = 0, y = 0, w = 0, h = 0; };
struct Shown { int area = -1, x = -1, y = -1; bool operator==(const Shown &) const = default; };
Bof3Picture s_picture;                                 /* of the place shown, kept while somebody looks at it */
Shown s_pictured;                                      /* what it is of: the place, and where the party stood */
Frame s_frame;                                         /* the part of it that is shown when nobody looks closer */
int s_chosen = -1, s_x = -1, s_y = -1, s_still = 0, s_since = 0;

bool bit(uint32_t at, int n) { return psx_mod_read_byte(at + n / 8) >> (n % 8) & 1; }
bool taken(const Thing &t) { return bof3_thing_taken((Bof3Kind)t.kind, t.flag); }

/* --- files --------------------------------------------------------------------------------------------------------- */
std::filesystem::path file_of(uint32_t game, int area) {
    char name[48];
    std::snprintf(name, sizeof name, "saves/maps/%08x/%03d.map", game, area);
    return std::filesystem::u8path(std::string(bof3_folder()) + name);
}
void write_place(Place &p) {
    if (!p.changed || p.area < 0 || !s_game) return;
    p.changed = false;
    std::string raw;
    const auto put = [&raw](unsigned v) { raw += (char)(v & 255); raw += (char)(v >> 8 & 255); };
    const auto bytes = [&raw](const void *at, size_t n) { raw.append(static_cast<const char *>(at), n); };
    std::vector<Thing> things;                         /* without what will lie somewhere else at the next visit */
    std::copy_if(p.things.begin(), p.things.end(), std::back_inserter(things), [](const Thing &t) { return t.flag != kBof3Again || t.kind == BOF3_CUPBOARD; });
    put((unsigned)p.w); put((unsigned)p.h); put(p.world); put((unsigned)p.doors.size()); put((unsigned)things.size());
    put((unsigned)p.scene.textures.size()); put((unsigned)p.scene.pieces.size() & 0xFFFF); put((unsigned)p.scene.pieces.size() >> 16);
    bytes(p.seen.data(), p.seen.size());
    for (const Door &d : p.doors) { put(d.x | d.y << 8); put(d.to); put(d.to_x | d.to_y << 8); }
    for (const Thing &t : things) { put(t.x | t.y << 8); put((t.flag & 0xFF) | (t.kind & 7) << 8 | (t.flag >> 8) << 11); }
    for (const Bof3Texture &t : p.scene.textures) { put(t.w | t.h << 8); bytes(t.px.data(), t.px.size() * 2); }
    bytes(p.scene.pieces.data(), p.scene.pieces.size() * sizeof(Bof3Piece));
    uLongf size = compressBound((uLong)raw.size());
    std::string out = "BM2\n" + std::string(4 + size, 0);
    for (int i = 0; i < 4; ++i) out[4 + (size_t)i] = (char)(raw.size() >> 8 * i);
    if (compress2(reinterpret_cast<Bytef *>(&out[8]), &size, reinterpret_cast<const Bytef *>(raw.data()), (uLong)raw.size(), 6) != Z_OK) return;
    out.resize(8 + size);
    std::error_code e;
    const auto path = file_of(s_game, p.area);
    auto next = path; next += ".new";
    std::filesystem::create_directories(path.parent_path(), e);
    { std::ofstream file(next, std::ios::binary); file << out; if (!file.good()) return; }
    std::filesystem::rename(next, path, e);
}
bool read_place(Place &p, int area) {
    p = Place();
    std::ifstream file(file_of(s_game, area), std::ios::binary);
    const std::string packed((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    if (packed.size() < 8 || packed.compare(0, 4, "BM2\n")) return false;
    uLongf size = 0;
    for (int i = 0; i < 4; ++i) size |= (uLongf)(uint8_t)packed[4 + (size_t)i] << 8 * i;
    if (size > 64u << 20) return false;
    std::string in(size, 0);
    if (uncompress(reinterpret_cast<Bytef *>(in.data()), &size, reinterpret_cast<const Bytef *>(packed.data()) + 8, (uLong)packed.size() - 8) != Z_OK || size != in.size()) return false;
    size_t at = 0;
    bool whole = true;                                 /* a file cut short is as good as none */
    const auto bytes = [&](void *to, size_t n) { if (at + n > in.size()) { whole = false; std::memset(to, 0, n); } else { std::memcpy(to, in.data() + at, n); at += n; } };
    const auto get = [&]() -> unsigned { uint8_t two[2]; bytes(two, 2); return two[0] | (unsigned)two[1] << 8; };
    p.w = (int)get(); p.h = (int)get(); p.world = get() != 0;
    const unsigned doors = get(), things = get(), textures = get();
    unsigned pieces = get(); pieces |= get() << 16;
    if (p.w > 255 || p.h > 255 || pieces > in.size() / sizeof(Bof3Piece)) { p = Place(); return false; }
    p.seen.resize((size_t)(p.w * p.h));
    bytes(p.seen.data(), p.seen.size());
    for (unsigned i = 0; i < doors && whole; ++i) { const unsigned a = get(), b = get(), c = get(); p.doors.push_back({(uint8_t)a, (uint8_t)(a >> 8), (uint16_t)b, (uint8_t)c, (uint8_t)(c >> 8)}); }
    for (unsigned i = 0; i < things && whole; ++i) { const unsigned a = get(), b = get(); p.things.push_back({(uint8_t)a, (uint8_t)(a >> 8), (uint16_t)((b & 0xFF) | (b >> 11) << 8), (uint8_t)(b >> 8 & 7)}); }
    for (unsigned i = 0; i < textures && whole; ++i) {
        const unsigned a = get();
        Bof3Texture t; t.w = (uint8_t)a; t.h = (uint8_t)(a >> 8); t.px.resize((size_t)t.w * t.h);
        bytes(t.px.data(), t.px.size() * 2);
        whole = whole && t.w && t.h;
        p.scene.textures.push_back(std::move(t));
    }
    p.scene.pieces.resize(pieces);
    bytes(p.scene.pieces.data(), pieces * sizeof(Bof3Piece));
    for (const Bof3Piece &q : p.scene.pieces) whole = whole && q.texture < textures;
    if (!whole || at != in.size()) { p = Place(); return false; }
    p.area = area;
    return true;
}
void take_game(uint32_t game) {
    if (game == s_game) return;
    write_place(s_here);
    s_game = game;
    s_here = Place(); s_other = Place(); s_been.reset(); s_chosen = -1;
    std::error_code e;
    for (int i = 0; i < kAreas && game; ++i)
        if (std::filesystem::exists(file_of(game, i), e)) s_been.set((size_t)i);
}

/* --- looking ------------------------------------------------------------------------------------------------------- */
uint32_t pointer(uint32_t at) { const uint32_t p = psx_mod_read_word(at); return p >> 24 == 0x80 ? p : 0; }

void enter(int area) {
    const int w = psx_mod_read_byte(kMap), h = psx_mod_read_byte(kMap + 1);
    const auto fits = [&] { return s_here.area == area && s_here.w == w && s_here.h == h; };
    if (!fits()) {
        write_place(s_here);
        read_place(s_here, area);
        if (!fits()) {
            s_here = Place();
            s_here.w = w; s_here.h = h;
            s_here.seen.assign((size_t)(w * h), 0);
        }
    }
    s_here.area = area;
    s_here.world = psx_mod_read_byte(kWorldMap) & 1;
    const auto doors = std::move(s_here.doors);
    const auto things = std::move(s_here.things);
    s_here.doors.clear(); s_here.things.clear();
    s_been.set((size_t)area);
    const uint32_t record = pointer(kMaps + 4 * (uint32_t)area);
    if (!record) return;
    const uint32_t codes = pointer(kCodes);
    if (const uint32_t rows = pointer(record + kExits))
        for (int i = 0, last = (int8_t)psx_mod_read_byte(record + kLastExit); i <= last; ++i) {
            const uint32_t at = rows + 12 * (uint32_t)i;
            const bool tall = psx_mod_read_byte(at + 8) != 0;
            const int half = std::max<int>(1, psx_mod_read_byte(at + 9)) / 2;       /* a mark in its middle */
            int x = psx_mod_read_byte(at) + (tall ? 0 : half), y = psx_mod_read_byte(at + 1) + (tall ? half : 0);
            for (const int side : {1, -1}) {           /* where one stands in front of it */
                const int fx = x + (tall ? side : 0), fy = y + (tall ? 0 : side);
                if (codes && fx >= 0 && fy >= 0 && fx < w && fy < h && (psx_mod_read_byte(codes + (uint32_t)(fy * w + fx)) & 0xF0) == 0xC0) { x = fx; y = fy; break; }
            }
            Door d{(uint8_t)x, (uint8_t)y, psx_mod_read_half(at + 2), psx_mod_read_byte(at + 5), psx_mod_read_byte(at + 7)};
            if (const int list = psx_mod_read_half(at + 4); d.to == kNowhere) {      /* leads somewhere else as the story goes on: Area_RequestLinkAtCell */
                const uint32_t counts = pointer(record + kExitCounts), lists = pointer(record + kExitLists);
                uint32_t row = lists ? pointer(lists + 4 * (uint32_t)list) : 0;
                for (int n = counts && row ? psx_mod_read_byte(counts + (uint32_t)list) : 0; n > 0 && !bit(kStory + 8u * psx_mod_read_byte(row + 6), psx_mod_read_byte(row + 7)); --n) row += 10;
                if (row) { d.to = psx_mod_read_half(row); d.to_x = psx_mod_read_byte(row + 3); d.to_y = psx_mod_read_byte(row + 5); }
            }
            if (std::none_of(s_here.doors.begin(), s_here.doors.end(), [&](const Door &o) { return o.x == d.x && o.y == d.y; })) s_here.doors.push_back(d);
        }
    if (!s_here.world)
        for (const Bof3Spot &s : bof3_things()) s_here.things.push_back({(uint8_t)s.x, (uint8_t)s.y, (uint16_t)s.flag, s.kind});
    s_here.changed = s_here.changed || s_here.doors != doors || s_here.things != things;
}

#if !defined(PSX_NO_DEBUG_TOOLS)
bool everything() { static const bool all = std::getenv("BOF3_MAP_ALL") != nullptr; return all; }       /* tests only, never in a release */
#else
constexpr bool everything() { return false; }
#endif

/* Everything that is on the screen now, on every screen shape alike. */
void look(int px, int py) {
    Place &p = s_here;
    if (psx_mod_read_byte(kMap) != p.w || psx_mod_read_byte(kMap + 1) != p.h) return;
    const auto high = [&](int x, int y) { return (int8_t)psx_mod_read_byte(kMap + 0x30 + 4u * (uint32_t)(y * p.w + x)); };
    const int here = high(px, py);
    const int kFar = everything() ? 255 : 20;
    for (int y = std::max(0, py - kFar); y <= std::min(p.h - 1, py + kFar); ++y)
        for (int x = std::max(0, px - kFar); x <= std::min(p.w - 1, px + kFar); ++x) {
            const int side = (x - px) - (y - py), down = (x - px) + (y - py);
            uint8_t &seen = p.seen[(size_t)(y * p.w + x)];
            /* a cell is 39 dots wide and 19 high in the old picture of 320 by 240, and rises 3 for each step up */
            if (seen || (!everything() && (std::abs(side) * 39 / 2 > 170 || std::abs(down * 19 / 2 - (high(x, y) - here) * 3) > 130))) continue;
            seen = 1;
            p.changed = true;
            bof3_scene_take(p.scene, x, y);
        }
}

/* The place the party stands in may have changed since a cell was first seen: an open door, an empty chest. */
void look_again() {
    Place &p = s_here;
    if (p.area < 0 || psx_mod_read_byte(kGameMode) != FIELD || psx_mod_read_byte(kRequest) || psx_mod_read_half(kArea) != p.area || s_still < 12 ||
        psx_mod_read_byte(kMap) != p.w || psx_mod_read_byte(kMap + 1) != p.h) return;
    if (!bof3_scene_from_kept(true)) return;           /* the menu is being drawn: see bof3_scene.cpp */
    p.scene = Bof3Scene();
    for (int y = 0; y < p.h; ++y)
        for (int x = 0; x < p.w; ++x)
            if (p.seen[(size_t)(y * p.w + x)]) bof3_scene_take(p.scene, x, y);
    bof3_scene_from_kept(false);
    p.changed = true;
}

const Place &shown() { return s_chosen >= 0 && s_chosen != s_here.area ? s_other : s_here; }
/* Not at a camp or a fishing spot, nor in the first moments of the next place: s_here is still the one before. */
bool present() { return s_here.area >= 0 && s_x >= 0 && psx_mod_read_half(kArea) == s_here.area; }
bool seen(const Place &p, int x, int y) { return x >= 0 && y >= 0 && x < p.w && y < p.h && p.seen[(size_t)(y * p.w + x)]; }

/* Places without a chest, which the randomizer does not name. */
const Bof3Map kMoreNames[] = {
    /* the randomizer calls these otherwise (its names stay as they are, Archipelago games know them) */
    {6, "Cedar Woods"}, {36, "Yraall Region: the house with the portal"}, {71, "Mount Boumore: the eastern side"}, {99, "Mount Boumore: the quarry side"},
    {100, "Rhapala Region: the hut by the sea"}, {104, "The shallows before the Legendary Mariner"}, {147, "Caer Xhan: the entrance"},
    {157, "Station Myria: the way to the sample rooms"}, {170, "Station Myria: HE Shells"},
    {2, "Dauna Mine: the miners"}, {7, "McNeil Village, the beginning"}, {8, "Bunyan's house, the beginning"}, {9, "Cedar Woods, the beginning"},
    {10, "Rei's house, the beginning"}, {11, "Cedar Woods: Balio and Sunder"}, {12, "Rei's house, burnt down"}, {13, "The farm"}, {14, "The farm, the beginning"},
    {16, "Yraall Region"}, {17, "McNeil Manor: the grounds, the beginning"}, {19, "Yraall Road, the beginning"}, {20, "Yraall Region: a clearing"},
    {29, "Yraall Region: a clearing"}, {32, "Dauna Mine, with Garr"}, {33, "Yraall Region, the beginning"}, {45, "Central Wyndia"}, {54, "Eastern Wyndia: where the rocket landed"}, {55, "Yggdrasil in Eastern Wyndia"},
    {59, "Durandal"}, {60, "The checkpoint bridge"}, {61, "Mygas"}, {63, "Central Wyndia: a clearing"}, {64, "Eastern Wyndia: a clearing"}, {65, "Eastern Wyndia"},
    {66, "Garr and Deis"}, {72, "Rhapala Region: a clearing"}, {73, "Urkan Region: a clearing"}, {74, "Urkan Tapa"}, {75, "Steel Beach"},
    {78, "Contest of Champions"}, {85, "Angel Tower: the bottom"}, {87, "Rhapala Region"}, {88, "Urkan Region"}, {92, "Beyd's training"}, {93, "Eastern Wyndia: the road below the mountains"},
    {94, "Rhapala: the dock"}, {96, "Foot of Mount Glaus, the beginning"}, {98, "Deis's room"}, {110, "Dauna Hills: a clearing"}, {113, "Giotto"},
    {115, "Dauna Hills"}, {116, "Emitai's house"}, {121, "The Middle Sea"}, {122, "Yggdrasil in Central Wyndia"}, {123, "Yggdrasil on the Lost Shore"},
    {124, "Lost Shore: a clearing"}, {126, "Kombinat: the arrival"}, {128, "Machine Guild: the dock"}, {131, "Zig's boat"}, {132, "The boat from Junk Town"},
    {133, "The boat after the Black Ship"}, {134, "The Black Ship: the ammonite"}, {142, "Ryu's dream: the end"}, {146, "The container yard"},
    {149, "Caer Xhan: riding the lift"}, {151, "Lost Shore"}, {152, "The desert"}, {155, "Kombinat"}, {156, "Zig's boat: the arrival"},
    {158, "Station Myria: first sample room"}, {159, "Station Myria: second sample room"}, {160, "Station Myria: third sample room"},
    {162, "Station Myria: sample rooms five and six"}, {164, "Station Myria: eighth sample room"}, {165, "Station Myria: ninth sample room"},
    {173, "Station Myria: after the samples"}, {174, "Station Myria: Myria's room"}, {186, "The elevator"}, {188, "The Black Ship"}, {189, "Desert of Death"},
    {195, "Mount Zublo: the entrance, later"}, {196, "Desert of Death: Manmo"}, {197, "Station Myria: the chimera"}, {198, "Station Myria: Myria"},
};
/* camps, fishing spots, the title and the like: nothing to explore */
constexpr uint8_t kNoMap[] = {25, 30, 31, 53, 89, 90, 129, 153, 154, 187, 191, 192, 193, 194, 199};

bool no_map(int area) { return std::find(std::begin(kNoMap), std::end(kNoMap), area) != std::end(kNoMap); }

/* Rooms, cellars and grounds of one place lie far apart on its map. The part the party stands in is what hangs together with
 * their cell; without this a room was a speck beside the woods one had just left. */
Frame part_of(const Place &p, const Bof3Picture &all, int x, int y) {
    const Frame whole{0, 0, all.w, all.h};
    std::vector<uint8_t> cells((size_t)(p.w * p.h), 0);
    for (const Bof3Piece &q : p.scene.pieces) if (q.x < p.w && q.y < p.h) cells[(size_t)(q.y * p.w + q.x)] = 1;
    if (x < 0 || y < 0 || x >= p.w || y >= p.h || !cells[(size_t)(y * p.w + x)]) return whole;
    std::vector<int> next{y * p.w + x};
    cells[(size_t)next[0]] = 2;
    while (!next.empty()) {
        const int cx = next.back() % p.w, cy = next.back() / p.w;
        next.pop_back();
        for (int j = std::max(0, cy - 1); j <= std::min(p.h - 1, cy + 1); ++j)
            for (int i = std::max(0, cx - 1); i <= std::min(p.w - 1, cx + 1); ++i)
                if (uint8_t &c = cells[(size_t)(j * p.w + i)]; c == 1) { c = 2; next.push_back(j * p.w + i); }
    }
    int left = all.w, top = all.h, right = 0, low = 0;
    for (const Bof3Piece &q : p.scene.pieces) {
        if (q.x >= p.w || q.y >= p.h || cells[(size_t)(q.y * p.w + q.x)] != 2) continue;
        for (const auto &c : q.at) {
            int sx, sy;
            all.place(c[0] / 128.0 + 0.5, c[1] / 128.0 + 0.5, c[2], &sx, &sy);
            left = std::min(left, sx); right = std::max(right, sx); top = std::min(top, sy); low = std::max(low, sy);
        }
    }
    left = std::max(0, left - 4); top = std::max(0, top - 4); right = std::min(all.w, right + 4); low = std::min(all.h, low + 4);
    return right > left && low > top ? Frame{left, top, right - left, low - top} : whole;
}

} // namespace

const char *bof3_map_name(int area) {
    for (const Bof3Map &m : kMoreNames) if (m.map == area) return m.name;
    if (area >= 175 && area <= 185) return "The fairies' village";
    return bof3_rando_map(area);
}

void bof3_map_step() {
    const int area = psx_mod_read_half(kArea), level = psx_mod_read_byte(kRyuLevel);
    if (psx_mod_read_byte(kGameMode) != FIELD || psx_mod_read_byte(kRequest) || !level || level >= 100 || area >= kAreas || !bof3_guide_on()) { s_still = 0; return; }
    if (++s_still < 12) return;                        /* the map is there and lit */
    if (no_map(area)) return;
    std::lock_guard<std::mutex> lock(s_lock);
    const uint32_t game = bof3_playthrough(true);
    if (game != s_game) take_game(game);
    if (s_here.area != area || s_still == 12) { enter(area); s_x = s_y = -1; }
    if (++s_since > 3600) { s_since = 0; write_place(s_here); }
    const int x = psx_mod_read_half(kX), y = psx_mod_read_half(kY);
    if (x == s_x && y == s_y) return;
    s_x = x; s_y = y;
    look(x, y);
}
void bof3_map_close() { std::lock_guard<std::mutex> lock(s_lock); write_place(s_here); }

void bof3_map_choose(int area) {
    std::lock_guard<std::mutex> lock(s_lock);
    s_chosen = area;
    s_picture = Bof3Picture();
    if (area >= 0 && area != s_here.area) read_place(s_other, area);
}
int bof3_map_chosen() { return s_chosen; }

std::vector<int> bof3_map_places() {
    std::lock_guard<std::mutex> lock(s_lock);
    std::vector<int> all;
    if (bof3_playthrough(false) != s_game || !s_game) return all;
    for (int i = 0; i < kAreas; ++i) if (s_been[(size_t)i]) all.push_back(i);
    return all;
}

Bof3MapText bof3_map_text(int area) {
    std::lock_guard<std::mutex> lock(s_lock);
    Bof3MapText t;
    Place other;
    if (!s_game || bof3_playthrough(false) != s_game) return t;
    if (area >= 0 && area != s_here.area) read_place(other, area);
    const Place &p = area == -2 ? shown() : area == s_here.area ? s_here : other;
    if (area == -2 && s_chosen < 0 && !present()) { t.soon = !no_map(psx_mod_read_half(kArea)); return t; }
    if (p.area < 0) return t;
    t.name = bof3_map_name(p.area); t.world = p.world; t.here = p.area == s_here.area && present(); t.empty = false;
    for (const Thing &g : p.things) {
        t.kinds |= 1u << g.kind;
        if (g.flag == kBof3Again) continue;            /* marked, but nobody is ever done with it */
        Bof3Found &f = g.kind == BOF3_CHEST ? t.chests : g.kind == BOF3_BAG ? t.bags : g.kind == BOF3_CUPBOARD ? t.cupboards : g.kind == BOF3_GENE ? t.genes : g.kind == BOF3_OTHER ? t.others : t.spots;
        ++f.all; f.had += taken(g);
    }
    t.skills.had = -bof3_skills_left(p.area, &t.skills.all);
    t.skills.had += t.skills.all;
    return t;
}

void bof3_map_aim(int x, int y) {
    std::lock_guard<std::mutex> lock(s_lock);
    s_aim_x = s_view_x + x / s_view_k; s_aim_y = s_view_y + y / s_view_k;
    s_aimed = true;
}

void bof3_map_draw(std::vector<uint32_t> &px, int w, int h, int size, bool close, int *pan_x, int *pan_y) {
    px.assign((size_t)w * h, 0xFF000000);
    std::lock_guard<std::mutex> lock(s_lock);
    const Place &p = shown();
    const bool here = &p == &s_here && present();
    if (p.area < 0 || (s_chosen < 0 && !here)) return;
    const Shown now{p.area, here ? s_x : -1, here ? s_y : -1};
    if (s_picture.px.empty() || s_pictured != now) {
        const auto from = std::chrono::steady_clock::now();
        if (here) look_again();
        s_picture = bof3_scene_draw(p.scene);
        s_pictured = now;
        s_frame = here && s_chosen < 0 ? part_of(p, s_picture, s_x, s_y) : Frame{0, 0, s_picture.w, s_picture.h};
        if (everything()) std::fprintf(stderr, "[map] area %d: %zu pieces, %zu pictures, %d by %d, %.1f ms\n", p.area, p.scene.pieces.size(), p.scene.textures.size(), s_picture.w, s_picture.h,
                                       std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count());
    }
    const Bof3Picture &all = s_picture;
    if (all.px.empty()) return;
    /* The whole place, or the part of it where the party is, or so close that a dot of the game is a few dots of the screen. */
    const double fit = std::min((double)w / s_frame.w, (double)h / s_frame.h), k = close ? std::max(2.0, std::ceil(fit)) * std::max(1, size / 3) : std::min(fit, (double)std::max(2, size));
    int sx, sy;
    const auto dots = [&](double x, double y, int up, int *to_x, int *to_y) { all.place(x, y, up, to_x, to_y); };
    double mid_x = s_frame.x + s_frame.w / 2.0, mid_y = s_frame.y + s_frame.h / 2.0;
    const auto ground = [&](int x, int y) { return p.scene.height(x, y); };
    double party_x = mid_x, party_y = mid_y;
    if (here) { dots(s_x + 0.5, s_y + 0.5, ground(s_x, s_y), &sx, &sy); party_x = sx; party_y = sy; }
    if (close && s_aimed) {                            /* round the point that was clicked */
        *pan_x = (int)std::lround((s_aim_x - (here ? party_x : mid_x)) * k); *pan_y = (int)std::lround((s_aim_y - (here ? party_y : mid_y)) * k);
        s_aimed = false;
    }
    if (close) { mid_x = party_x; mid_y = party_y; }
    const auto keep = [](double at, double all, double part) { return all <= part ? all / 2 : std::clamp(at, part / 2, all - part / 2); };
    const double at_x = close ? keep(mid_x + *pan_x / k, all.w, w / k) : mid_x, at_y = close ? keep(mid_y + *pan_y / k, all.h, h / k) : mid_y;
    *pan_x = close ? (int)std::lround((at_x - mid_x) * k) : 0; *pan_y = close ? (int)std::lround((at_y - mid_y) * k) : 0;
    const double x0 = at_x - w / k / 2, y0 = at_y - h / k / 2;
    s_view_x = x0; s_view_y = y0; s_view_k = k;
    const int steps = std::clamp((int)std::ceil(1 / k), 1, 6);                          /* made smaller, a dot is the middle of several */
    for (int j = 0; j < h; ++j)
        for (int i = 0; i < w; ++i) {
            unsigned r = 0, g = 0, b = 0, n = 0;
            for (int v = 0; v < steps; ++v)
                for (int u = 0; u < steps; ++u) {
                    const int x = (int)std::floor(x0 + (i + (u + 0.5) / steps) / k), y = (int)std::floor(y0 + (j + (v + 0.5) / steps) / k);
                    if (x < 0 || y < 0 || x >= all.w || y >= all.h) continue;
                    const uint32_t c = all.px[(size_t)y * all.w + x];
                    if (!(c >> 24)) continue;
                    r += c & 255; g += c >> 8 & 255; b += c >> 16 & 255; ++n;
                }
            const unsigned full = (unsigned)(steps * steps);
            if (n) px[(size_t)j * w + i] = 0xFF000000u | b / full << 16 | g / full << 8 | r / full;
        }
    /* The marks, in dots of the menu's letters. */
    const auto box = [&](int x, int y, int bw, int bh, uint32_t c) {
        for (int j = std::max(0, y); j < std::min(h, y + bh); ++j) for (int i = std::max(0, x); i < std::min(w, x + bw); ++i) px[(size_t)j * w + i] = c;
    };
    const auto rgb = [](unsigned r, unsigned g, unsigned b) { return 0xFF000000u | b << 16 | g << 8 | r; };
    const auto mark = [&](int cx, int cy, const char *const *rows, int across, int down) {
        for (int j = 0; j < down; ++j)
            for (int i = 0; i < across; ++i) {
                const char c = rows[j][i];
                if (c == ' ') continue;
                const uint32_t to = c == '#' ? rgb(14, 10, 14) : c == 'g' ? rgb(255, 204, 72) : c == 'b' ? rgb(158, 96, 28) : c == 'w' ? rgb(255, 255, 255) : c == 's' ? rgb(150, 142, 130) : c == 'r' ? rgb(226, 58, 58) : c == 'o' ? rgb(255, 150, 60) : c == 't' ? rgb(214, 160, 100) : c == 'm' ? rgb(120, 214, 120) : c == 'p' ? rgb(186, 124, 255) : c == 'q' ? rgb(236, 214, 255) : c == 'y' ? rgb(255, 130, 190) : rgb(96, 180, 246);
                box(cx - across * size / 2 + i * size, cy - down * size / 2 + j * size, size, size, to);
            }
    };
    const auto spot = [&](int x, int y) {
        dots(x + 0.5, y + 0.5, ground(x, y), &sx, &sy);
        sx = (int)std::lround((sx - x0) * k); sy = (int)std::lround((sy - y0) * k);
    };
    static const char *const kNew[] = {"   #   ", "  #o#  ", " #ooo# ", "#ooooo#", " #ooo# ", "  #o#  ", "   #   "},
                      *const kKnown[] = {"   #   ", "  #k#  ", " #kkk# ", "#kkkkk#", " #kkk# ", "  #k#  ", "   #   "};
    static const char *const kShut[] = {"#########", "#ggggggg#", "#gggwggg#", "#bbbwbbb#", "#ggggggg#", "#ggggggg#", "#########"};
    static const char *const kOpen[] = {"#########", "#s#####s#", "#s#####s#", "#sssssss#", "#s#####s#", "#sssssss#", "#########"};
    static const char *const kFull[] = {"  ###  ", " #t#t# ", "  #g#  ", " #ttt# ", "#ttwtt#", "#ttttt#", " ##### "},
                      *const kGone[] = {"  ###  ", " #s#s# ", "  ###  ", " #   # ", "#     #", "#     #", " ##### "};
    static const char *const kDrawers[] = {"#######", "#mmmmm#", "#mmwmm#", "#######", "#mmwmm#", "#mmmmm#", "#######"},
                      *const kEmpty[] = {"#######", "#sssss#", "#ss#ss#", "#######", "#ss#ss#", "#sssss#", "#######"};
    static const char *const kGene[] = {"   #   ", "  #q#  ", "  #q#  ", " #qpp# ", " #qpp# ", "#qpppp#", "#######"},      /* a crystal, as it stands in the game */
                      *const kNoGene[] = {"   #   ", "  #s#  ", "  #s#  ", " #s#s# ", " #s#s# ", "#s###s#", "#######"};
    static const char *const kOther[] = {"   #   ", "  #y#  ", "###y###", "#yywyy#", "###y###", "  #y#  ", "   #   "},
                      *const kNoOther[] = {"   #   ", "  #s#  ", "###s###", "#ss#ss#", "###s###", "  #s#  ", "   #   "};
    static const char *const kFound[] = {"###", "#s#", "###"};
    static const char *const kParty[] = {"  ###  ", " #www# ", "#wrrrw#", "#wrrrw#", "#wrrrw#", " #www# ", "  ###  "};
    for (const Door &d : p.doors)
        if (seen(p, d.x, d.y)) { spot(d.x, d.y); mark(sx, sy, (d.to == p.area ? seen(p, d.to_x, d.to_y) : d.to < kAreas && s_been[d.to]) ? kKnown : kNew, 7, 7); }
    for (const Thing &t : p.things) {
        const bool had = taken(t);
        if (!seen(p, t.x, t.y) || (!t.open() && !had)) continue;       /* what the game itself keeps out of sight is shown once it was found */
        spot(t.x, t.y);
        if (t.kind == BOF3_CHEST) mark(sx, sy, had ? kOpen : kShut, 9, 7);
        else if (t.kind == BOF3_BAG) mark(sx, sy, had ? kGone : kFull, 7, 7);
        else if (t.kind == BOF3_CUPBOARD) mark(sx, sy, had ? kEmpty : kDrawers, 7, 7);
        else if (t.kind == BOF3_GENE) mark(sx, sy, had ? kNoGene : kGene, 7, 7);
        else if (t.kind == BOF3_OTHER) mark(sx, sy, had ? kNoOther : kOther, 7, 7);
        else mark(sx, sy, kFound, 3, 3);
    }
    if (here) { spot(s_x, s_y); mark(sx, sy, kParty, 7, 7); }
}

#if !defined(PSX_NO_DEBUG_TOOLS)
/* For tests: "bof3.map" answers with the place it is in, where the party stands and how long it has stood still there, then its
 * doors (x,y,where to,known) and things (x,y,flag,kind,taken). "bof3.map FILE" also writes what the page shows as a picture
 * with its marks, a dot of the game one dot large, "bof3.map *FILE" the whole place. */
static int command(const char *file, char *out, int cap) {
    if (file && *file) {
        std::vector<uint32_t> px;
        int w = 0, h = 0, x = 0, y = 0;
        bof3_map_draw(px, 8, 8, 1, false, &x, &y);     /* so that it is known how large it is */
        {
            std::lock_guard<std::mutex> lock(s_lock);
            if (*file == '*') { ++file; s_frame = {0, 0, s_picture.w, s_picture.h}; }
            w = s_frame.w; h = s_frame.h;
        }
        bof3_map_draw(px, std::max(w, 1), std::max(h, 1), 1, false, &x, &y);
        std::ofstream to(std::filesystem::u8path(file), std::ios::binary);
        to << "P6\n" << std::max(w, 1) << " " << std::max(h, 1) << "\n255\n";
        for (const uint32_t c : px) to << (char)(c & 255) << (char)(c >> 8 & 255) << (char)(c >> 16 & 255);
    }
    std::lock_guard<std::mutex> lock(s_lock);
    std::string say = std::to_string(s_here.area) + " " + std::to_string(s_x) + " " + std::to_string(s_y) + " " + std::to_string(s_still) + " " + std::to_string(present()) + " |";
    for (const Door &d : s_here.doors) say += " " + std::to_string(d.x) + "," + std::to_string(d.y) + "," + std::to_string(d.to) + "," + std::to_string(d.to == s_here.area ? seen(s_here, d.to_x, d.to_y) : d.to < kAreas && s_been[d.to]);
    say += " |";
    for (const Thing &t : s_here.things) say += " " + std::to_string(t.x) + "," + std::to_string(t.y) + "," + std::to_string(t.flag) + "," + std::to_string(t.kind) + "," + std::to_string(taken(t));
    std::snprintf(out, (size_t)cap, "%s", say.c_str());
    return 0;
}
[[maybe_unused]] static const int s_command = psx_mod_register_command("bof3.map", command);
#endif
