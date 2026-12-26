/* Notices: how much is still to be found on a map, a word before the one Flower Jewel is sold, and when a master has
 * something new to teach (that one is in bof3_masters.cpp). Names and numbers are from bof3-decomp. */
#include "bof3_where.h"
#include "bof3_guide.h"
#include "bof3_map.h"
#include "bof3_options.h"
#include "bof3_rando.h"
#include "cpu_state.h"
#include "func_override.h"
#include "host_osd.h"
#include "mod_plugins.h"

#include <cstdio>
#include <iterator>

namespace {

constexpr uint32_t kSpawnSpot = us(0x801A7330);            /* Actor_SpawnSearchSpot(record): a treasure chest, a sack */
constexpr uint32_t kMaps = us(0x8017F974), kRuns = 0x2C, kLastRun = 0x31;  /* g_AreaLoads[]; the things to examine on a map */
constexpr uint32_t kGameMode = us(0x80143B90), kRequest = us(0x80143BB0), kArea = us(0x80143F00), kWorldMap = us(0x80143F02);
constexpr uint32_t kSave = us(0x801448D8), kSpotFlags = kSave + 0x6EC, kChestFlags = kSave + 0x72C;
constexpr uint32_t kBag = kSave + 0x774, kBagSize = 0x80;                 /* the numbers of the items; 0 = empty */
constexpr int kAlways = 0xFF;                          /* never marked as taken: fills up again */
constexpr int kFlowerJewel = 89;

enum { TITLE = 0, FIELD = 2, SHOP = 7 };

/* Maps nobody can come back to: the mine at the start, the manor's garden, rooms and roof, Wyndia's catacombs, the
 * arena during the Contest of Champions, and Ryu's dream. */
constexpr int kClosing[] = {4, 26, 27, 28, 56, 78, 79, 80, 81, 141, 142};

std::vector<Bof3Spot> s_spots;
int s_map = -1;
int s_quiet = 0, s_told = -1;
bool s_shop = false;

bool bit(uint32_t at, int n) { return psx_mod_read_byte(at + n / 8) >> (n % 8) & 1; }

int spawn_spot(CPUState *cpu) {
    bof3_rando_spot(cpu->gpr[4]);
    const int map = psx_mod_read_half(kArea), n = psx_mod_read_byte(cpu->gpr[4] + 8);
    if (map != s_map) s_spots.clear();
    s_map = map;
    for (const Bof3Spot &s : s_spots)
        if (s.flag == n) return 0;
    /* The record: how it starts (bit 0: out of sight) at 11, whether it is gone once taken at 12. A chest stays, open. */
    const Bof3Kind kind = psx_mod_read_byte(cpu->gpr[4] + 11) & 1 ? BOF3_UNSEEN : psx_mod_read_byte(cpu->gpr[4] + 12) & 1 ? BOF3_BAG : BOF3_CHEST;
    if (n != kAlways && s_spots.size() < 32) s_spots.push_back({psx_mod_read_byte(cpu->gpr[4] + 5), psx_mod_read_byte(cpu->gpr[4] + 7), n, kind});
    return 0;
}

int left(int map) {
    int n = 0;
    if (map == s_map)
        for (const Bof3Spot &s : s_spots) n += !bit(kSpotFlags, s.flag);
    const uint32_t record = psx_mod_read_word(kMaps + 4 * (uint32_t)map), runs = psx_mod_read_word(record + kRuns);
    const int last = (int8_t)psx_mod_read_byte(record + kLastRun);
    if (record >> 24 != 0x80 || runs >> 24 != 0x80) return n;
    bool seen[256] = {};
    for (int i = 0; i <= last; ++i) {
        const uint32_t at = runs + 8 * (uint32_t)i;
        const int flag = psx_mod_read_byte(at + 4), item = psx_mod_read_byte(at + 5), kind = psx_mod_read_byte(at + 6);
        if (item & 0x80 || !(flag | item | kind) || flag == kAlways || seen[flag]) continue;   /* a text to read, a chest that fills up */
        seen[flag] = true;
        n += !bit(kChestFlags, flag);
    }
    return n;
}

bool closing(int map) {
    for (const int c : kClosing)
        if (c == map) return true;
    return false;
}

struct Register {
    Register() { func_override_add("bof3.comfort.treasure", kSpawnSpot, spawn_spot, FO_CREDIT_SELF); }
} s_register;

} // namespace

const std::vector<Bof3Spot> &bof3_spots() {
    static const std::vector<Bof3Spot> none;
    return psx_mod_read_half(kArea) == s_map ? s_spots : none;
}

int bof3_things_left() {
    return psx_mod_read_byte(kGameMode) == FIELD && !(psx_mod_read_byte(kWorldMap) & 1) ? left(psx_mod_read_half(kArea)) : -1;
}

/* A word on what to do, once the party stands on a map after the game was started or loaded. */
static void where_was_i(int mode, bool walking) {
    static int quiet = 0;
    static bool told = false;
    if (mode == TITLE) told = false;
    quiet = walking ? quiet + 1 : 0;
    if (told || quiet < 60) return;
    told = true;
    if (bof3_option_index("game.guide") != 2) return;
    const std::string next = bof3_guide_next();
    if (!next.empty()) host_osd_push(next.c_str(), 9000);
}

void bof3_notices_step() {
    const int mode = psx_mod_read_byte(kGameMode), map = psx_mod_read_half(kArea), say = bof3_option_index("comfort.treasure");
    if (mode == SHOP && !s_shop && say)
        for (uint32_t i = 0; i < kBagSize; ++i)
            if (psx_mod_read_byte(kBag + i) == kFlowerJewel) {
                host_osd_push("Keep the Flower Jewel: there is only one, and a master will ask for it.", 7000);
                break;
            }
    s_shop = mode == SHOP;
    where_was_i(mode, mode == FIELD && !psx_mod_read_half(kRequest));
    if (mode != FIELD || psx_mod_read_half(kRequest)) s_quiet = 0;
    else if (map != s_told && ++s_quiet >= 40) {       /* the party has walked freely for a moment */
        s_told = map;
        const bool last_time = closing(map);
        const int n = !(psx_mod_read_byte(kWorldMap) & 1) && (say == 2 || (say && last_time)) ? left(map) : 0;
        if (!n) return;
        char text[160];
        std::snprintf(text, sizeof text, "%d thing%s left to find here.%s", n, n == 1 ? "" : "s", last_time ? " This place closes for good later." : "");
        host_osd_push(text, last_time ? 7000 : 3000);
    }
}
