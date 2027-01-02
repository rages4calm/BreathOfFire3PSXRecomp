/* Notices: how much is still to be found on a map, and when a master has something new to teach (that one is in
 * bof3_masters.cpp). The one Flower Jewel cannot be sold until its master has it. Names and numbers are from bof3-decomp. */
#include "bof3_where.h"
#include "bof3_guide.h"
#include "bof3_learn.h"
#include "bof3_map.h"
#include "bof3_options.h"
#include "bof3_rando.h"
#include "cpu_state.h"
#include "func_override.h"
#include "host_osd.h"
#include "mod_plugins.h"

#include <cstdio>
#include <iterator>
#include <string>

namespace {

constexpr uint32_t kSpawnSpot = us(0x801A7330);            /* Actor_SpawnSearchSpot(record): a treasure chest, a sack */
constexpr uint32_t kGameMode = us(0x80143B90), kRequest = us(0x80143BB0), kArea = us(0x80143F00), kWorldMap = us(0x80143F02);
constexpr uint32_t kSave = us(0x801448D8);
constexpr uint32_t kMet = kSave + 0xC74;                    /* a bit for every master met */
constexpr uint32_t kItems = us(0x801C8964), kItemSize = kNameBytes + 6, kItemFlags = kNameBytes;           /* g_Items */
constexpr int kPartA = 78, kFlowerJewel = 89, kWaterJug = 91, kMeryleep = 16;

enum { TITLE = 0, FIELD = 2 };
enum { FOR_ENEMIES = 4, UNSELLABLE = 8 };

/* Maps nobody can come back to: the mine at the start, the manor's garden, rooms and roof, Wyndia's catacombs, the
 * arena during the Contest of Champions, and Ryu's dream. */
constexpr int kClosing[] = {4, 26, 27, 28, 56, 78, 79, 80, 81, 141, 142};

int s_quiet = 0, s_told = -1;

int spawn_spot(CPUState *cpu) {
    bof3_rando_spot(cpu->gpr[4]);
    return 0;
}

int left() {
    int n = 0;
    for (const Bof3Spot &s : bof3_things()) n += s.flag != kBof3Again && !bof3_thing_taken(s.kind, s.flag);
    return n;
}

bool closing(int map) {
    for (const int c : kClosing)
        if (c == map) return true;
    return false;
}

/* There is one Flower Jewel, and Meryleep asks for it. Until she has it, it gets the game's own mark for things that
 * cannot be sold: shops show it dark like the rods, and the fairies do not take it to copy, which can go wrong.
 * FOR_ENEMIES says nothing about a thing nobody can use in a battle. With it, our mark is known again in a save state. */
void keep_jewel(bool keep) {
    const auto flags = [](int item) { return kItems + (uint32_t)item * kItemSize + kItemFlags; };
    constexpr int kOurs = UNSELLABLE | FOR_ENEMIES;
    if (psx_mod_read_byte(flags(kPartA)) != UNSELLABLE || psx_mod_read_byte(flags(kWaterJug)) != 0x19) return;     /* not loaded yet */
    const int want = keep ? kOurs : 0, now = psx_mod_read_byte(flags(kFlowerJewel));
    if (now != want && (now == 0 || now == kOurs)) psx_mod_write_byte(flags(kFlowerJewel), (uint8_t)want);
}

struct Register {
    Register() { func_override_add("bof3.comfort.treasure", kSpawnSpot, spawn_spot, FO_CREDIT_SELF); }
} s_register;

} // namespace

int bof3_things_left() {
    return psx_mod_read_byte(kGameMode) == FIELD && !(psx_mod_read_byte(kWorldMap) & 1) ? left() : -1;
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
    keep_jewel(say && !(psx_mod_read_byte(kMet + kMeryleep / 8) >> (kMeryleep % 8) & 1));
    where_was_i(mode, mode == FIELD && !psx_mod_read_byte(kRequest));
    if (mode != FIELD || psx_mod_read_byte(kRequest)) s_quiet = 0;
    else if (map != s_told && ++s_quiet >= 40) {       /* the party has walked freely for a moment */
        s_told = map;
        const bool last_time = closing(map);
        const bool tell = !(psx_mod_read_byte(kWorldMap) & 1) && (say == 2 || (say && last_time));
        const int n = tell ? left() : 0, skills = tell ? bof3_skills_left(map) : 0;
        if (!n && !skills) return;
        const auto count = [](int k, const char *one) { return std::to_string(k) + " " + one + (k == 1 ? "" : "s"); };
        const std::string text = (n ? count(n, "thing") + " left to find" + (skills ? " and " : "") : "") + (skills ? count(skills, "skill") + " to learn" : "") + " here." +
                                 (last_time ? " This place closes for good later." : "");
        host_osd_push(text.c_str(), last_time ? 7000 : 3000);
    }
}
