/* Things about the game itself that a player may want put right: the Desert of Death and three slips in the game's code.
 * Names and numbers are from bof3-decomp (area189_13.c, area_encounter_check.c, menu_camp_screen.c, battle_round_end.c). */
#include "bof3_where.h"
#include "bof3_memory.h"
#include "bof3_options.h"
#include "func_override.h"
#include "mod_plugins.h"
#include "cpu_state.h"
#include <cmath>
#include <cstdio>
#include <string>

namespace {

constexpr uint32_t kEnterArea = us(0x8019FAA0);            /* Game_EnterArea(area, x, y, facing) */
constexpr uint32_t kText = us(0x8014F800);                 /* UI_TextDraw(x, y, palette, count, text) */
constexpr uint32_t kUpdateField = us(0x80197378);
constexpr uint32_t kGameMode = us(0x80143B90), kArea = us(0x80143F00), kLeader = us(0x80145E90), kDesertFlags = us(0x801448D8) + 0x5B0 + 14 * 8;
constexpr uint32_t kTexts = us(0x80010000);                /* the messages of the area: a table of offsets, then the text */

enum { DESERT = 189, CAMP_DAY = 191, CAMP_NIGHT = 192, CAMP_NOTE = 108 };

/* The desert is a square of 0x1000 to a side of what the walk counts in; one step is 1. Its people start at the first
 * spot, and whoever comes to x 0x16xx or 0x17xx with y under 0x1100 has crossed it. */
constexpr int kStartX = 0x1200, kStartY = 0x17FF, kNearX = 0x1700, kNearY = 0x1118, kGoalX = 0x1700, kGoalY = 0x1080;

/* The note in the tent says west twice where the guide in the first camp, the stars and the Japanese game say east. */
void desert_note() {
    const int area = psx_mod_read_half(kArea);
    if (area != CAMP_DAY && area != CAMP_NIGHT) return;
    const bool right = bof3_option_index("fixes.desert_note") == 1;
    const uint32_t text = kTexts + psx_mod_read_half(kTexts + CAMP_NOTE * 2);
    static const int places[] = {119, 139};
    for (const int place : places) {
        const uint32_t at = text + place;
        const char *from = right ? "west" : "east", *to = right ? "east" : "west";
        int i = 0;
        while (i < 4 && psx_mod_read_byte(at + i) == (uint8_t)from[i]) ++i;
        if (i == 4)
            for (i = 0; i < 4; ++i) psx_mod_write_byte(at + i, (uint8_t)to[i]);
    }
}

/* The short way: the walk begins twenty-odd steps before the end of it. */
int enter_area(CPUState *cpu) {
    if ((cpu->gpr[4] & 0xFFFF) == DESERT && cpu->gpr[5] == (uint32_t)kStartX << 16 && cpu->gpr[6] == (uint32_t)kStartY << 16 &&
        bof3_option_index("fixes.desert_walk") == 1) {
        cpu->gpr[5] = (uint32_t)kNearX << 16;
        cpu->gpr[6] = (uint32_t)kNearY << 16;
    }
    return 0;
}

const char *const kWinds[] = {"NW", "NNW", "N", "NNE", "NE", "ENE", "E", "ESE", "SE", "SSE", "S", "SSW", "SW", "WSW", "W", "WNW"};

void say(CPUState *cpu, int x, int y, const std::string &text) {
    const uint32_t place = bof3_memory(MEMORY_COMPASS);
    if (!place) return;
    for (size_t i = 0; i <= text.size() && i < 48; ++i) psx_mod_write_byte(place + (uint32_t)i, i < text.size() && text[i] != ' ' ? (uint8_t)text[i] : i < text.size() ? 0xFF : 0);
    const uint32_t stack = cpu->gpr[29];
    cpu->gpr[29] = stack - 32;                         /* the fifth value goes over the stack */
    psx_mod_write_word(stack - 32 + 16, place);
    psx_mod_call_guest(cpu, kText, kUpdateField, (uint32_t)(int32_t)x, (uint32_t)y, 0, (uint32_t)text.size());
    cpu->gpr[29] = stack;
}

/* Talking can run one of the area's lists of small steps. Some numbers have no list, and the last of the four guards at the
 * door of McNeil's manor (area 26) asks for number 16 where 0 to 15 exist: the game then reads whatever is there and never comes
 * back. He gets the words of the guard beside him; everywhere else a list that is not there is empty. Always on. */
constexpr uint32_t kRunSteps = us(0x801A3F3C);             /* Area_RunSetupRecords(list) */
constexpr uint32_t kAreaLoads = us(0x8017F974);
enum { MANOR_COURTYARD = 26, GUARDS_LAST_LIST = 15 };

int run_steps(CPUState *cpu) {
    const auto real = [](uint32_t at) { return at >= 0x80010000 && at < 0x80200000; };
    if (real(cpu->gpr[4]) || psx_mod_read_word(kRunSteps) != code(0x801A3F3C, 0, 0x3C028014)) return 0;     /* or something else is loaded there */
    if (cpu->gpr[4] && psx_mod_read_half(kArea) == MANOR_COURTYARD) {
        const uint32_t lists = psx_mod_read_word(psx_mod_read_word(kAreaLoads + MANOR_COURTYARD * 4) + 4);
        const uint32_t list = real(lists) ? psx_mod_read_word(lists + GUARDS_LAST_LIST * 4) : 0;
        if (real(list)) { cpu->gpr[4] = list; return 0; }
    }
    return 1;
}

/* A bent line that changes its colour (Silence, Barrier, Sleep, Iceblast, the sparks of many spells) has a spare byte with every
 * colour after the first. The game never fills it in, and what was there before stays: together with some colours that is the sign
 * for the end of the line. The picture chip then takes the rest of the line for commands, and one that fills or copies can spoil the
 * ground until the area is left. The spare bytes are 0 now. Always on. */
constexpr uint32_t kLine3 = us(0x8017AAC8), kLine4 = us(0x8017AB08);           /* SetLineG3, SetLineG4 */

int plain_line(CPUState *cpu, uint32_t colours) {
    for (uint32_t i = 1; i < colours; ++i) psx_mod_write_byte(cpu->gpr[4] + 7 + 8 * i, 0);
    return 0;
}
int line_3(CPUState *cpu) { return plain_line(cpu, 3); }
int line_4(CPUState *cpu) { return plain_line(cpu, 4); }

/* The steps to the next battle are doubled for the Holy Mantle, but only the lowest eight bits are kept: in the quietest
 * places, which start at 120, some rolls come out as 2 to 46 steps in place of 258 to 302. The Bell Collar halves them. */
constexpr uint32_t kRollSteps = us(0x801B3CCC);            /* Area_EncounterRollThreshold(only shorten) */
constexpr uint32_t kFindZone = us(0x801B3C3C), kCountOrder = us(0x801BDB7C), kCountEquipped = us(0x801C38F4);
constexpr uint32_t kSteps = us(0x80145FB8), kStepTable = us(0x801CD1B8), kMemberSize = 0x140, kCharacter = 0x13C;
enum { ACCESSORIES = 3, BELL_COLLAR = 20, HOLY_MANTLE = 21 };

bool worn(CPUState *cpu, uint32_t item) {
    const int count = (int)(psx_mod_call_guest(cpu, kCountOrder, kRollSteps, 0, 0, 0, 0) & 0xFF);
    for (int i = 0; i < count && i < 3; ++i)
        if (psx_mod_call_guest(cpu, kCountEquipped, kRollSteps, psx_mod_read_byte(kLeader + (uint32_t)i * kMemberSize + kCharacter),
                               ACCESSORIES, item, 0) & 0xFF)
            return true;
    return false;
}

int roll_steps(CPUState *cpu) {
    if (bof3_option_index("fixes.holy_mantle") != 1) return 0;
    if ((cpu->gpr[4] & 0xFF) && psx_mod_read_half(kSteps)) return 0;               /* nothing is rolled this time */
    func_override_call_original(cpu);
    int steps = psx_mod_read_half(kSteps);
    if (!steps || !worn(cpu, HOLY_MANTLE)) return 1;
    const uint32_t zone = psx_mod_call_guest(cpu, kFindZone, kRollSteps, psx_mod_read_half(kLeader + 0x36),
                                             psx_mod_read_half(kLeader + 0x3A), 0, 0);
    const int least = psx_mod_read_byte(kStepTable + psx_mod_read_byte(zone + 4) * 2u);
    const bool halved = worn(cpu, BELL_COLLAR);
    if (steps < (halved ? least : least * 2)) psx_mod_write_half(kSteps, (uint16_t)(steps + (halved ? 128 : 256)));
    return 1;
}

/* The two abilities that heal everyone ask who is drawn on the map. On the world map that is only Ryu, in the first
 * place, so the real leader is left out. The party's own list has them all. */
constexpr uint32_t kHealParty[] = {us(0x801E7A60), us(0x801E7B48)};      /* Menu_Ability_RestoreHPByInt40Party, ...120Party */
constexpr uint32_t kHealFirst[] = {code(0x801E7A60, 0, 0x27BDFFD0), code(0x801E7B48, 0, 0x27BDFFD8)},
                   kHealSecond[] = {code(0x801E7A60, 1, 0xAFB30024), code(0x801E7B48, 1, 0xAFB3001C)};
constexpr uint32_t kRestore = us(0x80165280), kOrder = us(0x80144F5A), kSlots = us(0x80181B10), kCharacters = us(0x801448D8) + 0x90;
constexpr uint32_t kCharacterSize = 0xA4, kIntelligence = 0x26;

int heal_party(CPUState *cpu, int which, int percent) {
    const uint32_t at = kHealParty[which];
    /* Other parts of the game are loaded to the same place at other times. */
    if (bof3_option_index("fixes.group_heal") != 1 || (cpu->gpr[6] & 0xFF) || psx_mod_read_half(kGameMode) != 3 ||
        psx_mod_read_word(at) != kHealFirst[which] || psx_mod_read_word(at + 4) != kHealSecond[which])
        return 0;
    const uint32_t wise = kCharacters + (cpu->gpr[4] & 0xFF) * kCharacterSize + kIntelligence;
    const uint32_t amount = (uint32_t)(psx_mod_read_half(wise) + 100) * (uint32_t)percent / 100;
    bool any = false;
    for (uint32_t i = 0; i < 3; ++i) {
        const uint32_t who = psx_mod_read_byte(kOrder + i);
        if (who > 11) break;
        any |= (psx_mod_call_guest(cpu, kRestore, at, psx_mod_read_byte(kSlots + who), amount, 0, 0) & 0xFF) != 0;
    }
    cpu->gpr[2] = any ? 1 : 4;
    return 1;
}
int heal_40(CPUState *cpu) { return heal_party(cpu, 0, 40); }
int heal_120(CPUState *cpu) { return heal_party(cpu, 1, 120); }

/* After every round the game takes back the extra turns, but only looks at the first two members. */
constexpr uint32_t kRound = us(0x801463D0), kThirdFlags = kLeader + 2 * kMemberSize + 0x128, kExtraTurn = 0x8000;

void extra_turn() {
    static int last = 0;
    const int round = psx_mod_read_half(kGameMode) == 5 ? psx_mod_read_half(kRound) : 0;
    if (round > last && bof3_option_index("fixes.extra_turn") == 1)
        psx_mod_write_word(kThirdFlags, psx_mod_read_word(kThirdFlags) & ~kExtraTurn);
    last = round;
}

}  // namespace

void bof3_fixes_step() {
    desert_note();
    extra_turn();
}

/* Every picture of the map, before the game draws it. */
void bof3_fixes_field(CPUState *cpu) {
    if (psx_mod_read_half(kArea) != DESERT || psx_mod_read_byte(kGameMode) != 2) return;
    const int compass = bof3_option_index("fixes.desert_compass");
    if (compass <= 0) return;
    std::string text = std::string("Facing ") + kWinds[psx_mod_read_byte(kLeader + 8) & 15];
    if (compass == 2) {
        const double x = psx_mod_read_half(kLeader + 0x36), y = psx_mod_read_half(kLeader + 0x3A);
        const double angle = std::atan2(kGoalX - x, y - kGoalY);                    /* 0 is north, east is more */
        text += std::string("  Oasis ") + kWinds[(int)std::lround(angle / 3.14159265358979 * 8 + 2 + 16) & 15];
    }
    say(cpu, 160 - (int)text.size() * 4, 222, text);
}

namespace {
struct Register {
    Register() {
        func_override_add("bof3.fixes.desert.walk", kEnterArea, enter_area, FO_CREDIT_SELF);
        func_override_add("bof3.fixes.missing_steps", kRunSteps, run_steps, FO_CREDIT_SELF);
        func_override_add("bof3.fixes.line_3", kLine3, line_3, FO_CREDIT_SELF);
        func_override_add("bof3.fixes.line_4", kLine4, line_4, FO_CREDIT_SELF);
        func_override_add("bof3.fixes.holy_mantle", kRollSteps, roll_steps, FO_CREDIT_SELF);
        func_override_add("bof3.fixes.group_heal.40", kHealParty[0], heal_40, FO_CREDIT_SELF);
        func_override_add("bof3.fixes.group_heal.120", kHealParty[1], heal_120, FO_CREDIT_SELF);
    }
} s_register;
}  // namespace
