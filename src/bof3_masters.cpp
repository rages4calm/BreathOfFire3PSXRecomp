/* Masters: what Master_Enroll, Master_Quit and Master_LessonGrant do in the game's own master screen, without the walk.
 * A master is on the list once the party has met them in the game. Names and numbers are from bof3-decomp. */
#include "bof3_where.h"
#include "bof3_masters.h"
#include "bof3_ap.h"

#include <algorithm>
#include <cstdint>
#include <iterator>

#include "bof3_music.h"
#include "bof3_options.h"
#include "bof3_rando.h"
#include "cpu_state.h"
#include "func_override.h"
#include "host_osd.h"
#include "mod_plugins.h"

void bof3_fixes_field(CPUState *cpu);                  /* bof3_fixes.cpp */
void bof3_definitive_field(CPUState *cpu);             /* bof3_definitive.cpp */

namespace {

constexpr uint32_t kSave = us(0x801448D8), kCharacters = kSave + 0x90, kSize = 0xA4;
constexpr uint32_t kId = 5, kLevel = 6, kJoined = 7, kMaster = 0x1B, kSince = 0x84, kGrowth = 0x85;   /* in a character */
constexpr uint32_t kTakesPupils = us(0x8014554F);       /* g_MastersApprenticed: one bit for each master */
constexpr uint32_t kLearned = us(0x80144F80);           /* g_LearnedAbilities: what masters have taught already */
constexpr uint32_t kFormations = us(0x80144F59);        /* g_PartyMenuFlags */
constexpr uint32_t kLyre = kSave + 0x5B0 + 160 + 0x6C / 8;            /* event flag 0x6C: Lang gave the Cupid's Lyre */
constexpr uint32_t kAbilities = us(0x801CA70C), kAbilitySize = kNameBytes + 8, kAbilityName = kNameBytes;
constexpr uint32_t kGameMode = us(0x80143B90);          /* 2: walking around, 3: the menu */
constexpr uint32_t kUpdateField = us(0x80197378);       /* Game_UpdateField: every step while walking around */
constexpr uint32_t kAbilityAdd = us(0x801651DC);        /* Char_AbilityAdd(ability, who, 0, 0) */
constexpr uint32_t kItemAdd = us(0x801650B4);           /* Item_Add(kind, item, count, 0) */
constexpr int kNobody = 0xFF;

struct Lesson { uint8_t after, ability; };          /* so many levels with this master */
struct Master {
    const char *name;
    int8_t growth[6];                               /* HP, AP, power, defense, agility, intelligence */
    Lesson lessons[5];
    int8_t formation;                               /* these four teach a formation instead, after three levels: its bit */
};
constexpr int kLangLyre = 8;
constexpr Master kMasters[] = {
    {"Bunyan",    {2, -2, 2, 1, 0, -3},    {{2, 170}, {5, 39}, {8, 3}, {10, 20}}, -1},
    {"Mygas",     {0, 1, -1, -1, 0, 2},    {{1, 196}, {4, 163}, {6, 172}, {8, 203}}, -1},
    {"Yggdrasil", {-1, 1, -2, 1, 0, 2},    {{2, 58}, {5, 36}, {8, 185}}, -1},
    {"D'lonzo",   {-1, -2, 1, 0, 1, 0},    {{2, 166}, {3, 173}, {4, 216}}, -1},
    {"Fahl",      {4, 0, 1, 3, -3, -3},    {{2, 15}, {4, 26}, {6, 153}}, -1},
    {"Durandal",  {0, 0, 0, 0, 0, 0},      {{1, 10}, {2, 164}, {3, 165}}, -1},
    {"Giotto",    {4, 3, -1, -1, -1, -1},  {{2, 140}, {5, 41}, {8, 63}}, -1},
    {"Hondara",   {0, 1, -2, 0, 0, 1},     {{2, 179}, {5, 207}, {8, 169}}, -1},
    {"Emitai",    {0, 4, -2, -2, 0, 4},    {{2, 188}, {4, 6}, {6, 40}}, -1},
    {"Deis",      {-3, 3, 1, -3, 1, 3},    {{2, 195}, {5, 198}, {8, 201}, {11, 206}, {15, 62}}, -1},
    {"Hachio",    {2, -2, 2, 1, -1, -1},   {{2, 154}, {4, 157}}, -1},
    {"Bais",      {0, 0, 1, 0, 0, 0},      {}, 3},
    {"Lang",      {0, 0, 0, 1, 0, 0},      {}, kLangLyre},
    {"Lee",       {0, 0, 0, 0, 0, 1},      {}, 4},
    {"Wynn",      {1, 0, 0, 0, 0, 0},      {}, 5},
    {"Ladon",     {-6, -6, 2, 2, 1, 2},    {{3, 42}, {5, 156}, {7, 43}, {9, 19}}, -1},
    {"Meryleep",  {-1, 0, -1, -1, 2, 0},   {{2, 158}, {5, 171}, {8, 38}}, -1},
};
constexpr int kCount = (int)std::size(kMasters);

uint32_t record(int who) { return kCharacters + kSize * (uint32_t)who; }
bool bit(uint32_t at, int n) { return psx_mod_read_byte(at + n / 8) >> (n % 8) & 1; }
void set_bit(uint32_t at, int n) { psx_mod_write_byte(at + n / 8, (uint8_t)(psx_mod_read_byte(at + n / 8) | 1 << (n % 8))); }
/* Texts of the game are plain letters, ended by a zero or by the end of their field. */
std::string text(uint32_t at, uint32_t size) {
    std::string s;
    for (uint32_t i = 0; i < size; ++i) {
        char c = (char)psx_mod_read_byte(at + i);
        if (!c) break;
        if (c == (char)0xFF) c = ' ';
        if (c == (char)0x8E) c = '\'';
        if (c < 32 || c > 126) return "";
        s += c;
    }
    while (!s.empty() && s.back() == ' ') s.pop_back();
    return s;
}
std::string ability(int n) {
    const std::string s = text(kAbilities + kAbilitySize * n, kAbilityName);
    return s.empty() ? "a skill" : s;
}
int studied(int who) { return (uint8_t)(psx_mod_read_byte(record(who) + kLevel) - psx_mod_read_byte(record(who) + kSince)); }
/* What a lesson is about: with the randomizer, another master's. */
int taught(const Lesson &l) { return bof3_rando_lesson(l.ability); }
/* The next thing this master has not taught anybody yet. */
const Lesson *next_lesson(const Master &m) {
    for (const Lesson &l : m.lessons)
        if (l.ability && !bit(kLearned, taught(l))) return &l;
    return nullptr;
}
bool formation_known(const Master &m) { return m.formation == kLangLyre ? bit(kLyre, 0x6C % 8) : psx_mod_read_byte(kFormations) >> m.formation & 1; }

int s_waiting = 0;                                  /* one bit for each pupil who gets a lesson */

/* Says once that someone can go and get the next lesson. */
void lessons() {
    static int told[7] = {}, wait = 0;
    if (++wait < 30) return;
    wait = 0;
    if (bof3_option_index("comfort.lessons") != 1) return;
    for (int who = 0; who < 7; ++who) {
        const int at = psx_mod_read_byte(record(who) + kMaster), levels = studied(who);
        if (at >= kCount || !(psx_mod_read_byte(record(who) + kJoined) & 1)) { told[who] = 0; continue; }
        const Master &m = kMasters[at];
        const Lesson *l = next_lesson(m);
        const int due = m.formation >= 0 ? levels >= 3 && !formation_known(m) ? 3 : 0 : l && levels >= l->after ? l->after : 0;
        const int mark = due ? at << 8 | due : 0;
        if (mark && mark != told[who]) {
            const std::string name = text(record(who), 5);
            host_osd_push((name + " is ready for a lesson from " + m.name + ".").c_str(), 5000);
        }
        told[who] = mark;
    }
}

int update_field(CPUState *cpu) {
    bof3_fixes_field(cpu);
    bof3_definitive_field(cpu);
    bof3_jukebox_field(cpu);
    bof3_ap_field(cpu);
    lessons();
    if (!s_waiting) return 0;
    const int waiting = s_waiting;
    s_waiting = 0;
    for (int who = 0; who < 7; ++who) {
        const int at = psx_mod_read_byte(record(who) + kMaster);
        if (!(waiting >> who & 1) || at >= kCount) continue;
        const Master &m = kMasters[at];
        const int levels = studied(who);
        if (m.formation < 0) {
            for (const Lesson &l : m.lessons)
                if (l.ability && levels >= l.after && !bit(kLearned, taught(l)) &&
                    psx_mod_call_guest(cpu, kAbilityAdd, kUpdateField, (uint32_t)taught(l), who, 0, 0) & 0xFF)
                    set_bit(kLearned, taught(l));
        } else if (levels >= 3 && !formation_known(m)) {
            if (m.formation != kLangLyre) psx_mod_write_byte(kFormations, (uint8_t)(psx_mod_read_byte(kFormations) | 1 << m.formation));
            else if (psx_mod_call_guest(cpu, kItemAdd, kUpdateField, 3, 22, 1, 0) & 0xFF) set_bit(kLyre, 0x6C % 8);
        }
    }
    return 0;
}

/* The master's own screen has the lessons in a table, which is in memory while the screen is. */
constexpr uint32_t kLessonStart = us(0x801D3960), kLessonTable = us(0x801D4088), kLessonsEach = 6;      /* Master_LessonStart, s_MenuMasterSkills */
int lesson_start(CPUState *) {
    if (!bof3_rando_on()) return 0;
    for (uint32_t m = 0; m < (uint32_t)kCount; ++m)
        for (uint32_t i = 0; i < 5; ++i)                /* is this that screen, and not another one in the same memory? */
            if (const Lesson &l = kMasters[m].lessons[i]; l.ability && psx_mod_read_byte(kLessonTable + (m * kLessonsEach + i) * 2) != l.after) return 0;
    for (uint32_t m = 0; m < (uint32_t)kCount; ++m)
        for (uint32_t i = 0; i < 5; ++i)
            if (const Lesson &l = kMasters[m].lessons[i]; l.ability) psx_mod_write_byte(kLessonTable + (m * kLessonsEach + i) * 2 + 1, (uint8_t)taught(l));
    return 0;
}

struct Register {
    Register() {
        func_override_add("bof3.rando.lesson", kLessonStart, lesson_start, FO_CREDIT_SELF);
        func_override_add("bof3.comfort.masters", kUpdateField, update_field, FO_CREDIT_SELF);
    }
} s_register;

} // namespace

bool bof3_masters_on() { return bof3_option_index("comfort.masters") > 0; }
bool bof3_masters_ready() { return psx_mod_read_byte(kGameMode) == 2 && psx_mod_read_byte(kCharacters + kJoined) & 1; }

std::vector<Bof3Pupil> bof3_pupils() {
    static const char *const names[] = {"Ryu", "Nina", "Garr", "Teepo", "Rei", "Momo", "Peco"};
    std::vector<Bof3Pupil> all;
    for (int who = 0; who < 7; ++who) {
        if (!(psx_mod_read_byte(record(who) + kJoined) & 1)) continue;
        Bof3Pupil p;
        p.who = who;
        p.name = text(record(who), 5);
        if (p.name.empty()) p.name = names[who];
        const int master = psx_mod_read_byte(record(who) + kMaster);
        p.master = master < kCount ? master : -1;
        all.push_back(p);
    }
    return all;
}
std::vector<int> bof3_masters_met() {
    std::vector<int> met;
    for (int i = 0; i < kCount; ++i)
        if (bit(kTakesPupils, i)) met.push_back(i);
    return met;
}
std::string bof3_master_name(int master) { return master < 0 ? "Nobody" : kMasters[master].name; }

std::string bof3_master_effect(int master) {
    static const char *const names[] = {"HP", "AP", "power", "defense", "agility", "intelligence"};
    if (master < 0) return "Level-ups as usual.";
    std::string s;
    for (int i = 0; i < 6; ++i)
        if (const int n = kMasters[master].growth[i]) s += (s.empty() ? "" : ", ") + std::string(names[i]) + (n > 0 ? " +" : " ") + std::to_string(n);
    return s.empty() ? "Level-ups as usual." : "Each level-up: " + s + ".";
}
std::string bof3_master_lesson(const Bof3Pupil &p, bool *ready) {
    if (ready) *ready = false;
    if (p.master < 0) return "";
    const Master &m = kMasters[p.master];
    const int levels = studied(p.who);
    int after = 3;
    std::string what = m.formation == kLangLyre ? "the Cupid's Lyre" : "a formation";
    if (m.formation >= 0) {
        if (formation_known(m)) return "Has nothing more to teach.";
    } else {
        const Lesson *l = next_lesson(m);
        if (!l) return "Has nothing more to teach.";
        after = l->after;
        what = ability(taught(*l));
    }
    if (levels >= after) {
        if (ready) *ready = true;
        return "Ready to teach " + what + ".";
    }
    const int left = after - levels;
    return "Teaches " + what + " in " + std::to_string(left) + (left == 1 ? " level." : " levels.");
}
std::string bof3_masters_lessons() {
    std::string s;
    for (const Master &m : kMasters) {
        std::string line;
        for (const Lesson &l : m.lessons) if (l.ability) line += (line.empty() ? "" : ", ") + ability(taught(l));
        if (!line.empty()) s += std::string("  ") + m.name + ": " + line + "\n";
    }
    return s;
}
void bof3_master_choose(int who, int master) {
    const uint32_t at = record(who);
    psx_mod_write_byte(at + kMaster, (uint8_t)(master < 0 ? kNobody : master));
    psx_mod_write_byte(at + kSince, master < 0 ? 0 : psx_mod_read_byte(at + kLevel));
    for (int i = 0; i < 6; ++i) psx_mod_write_byte(at + kGrowth + i, master < 0 ? 0 : (uint8_t)kMasters[master].growth[i]);
}
bool bof3_master_learn(int who) {
    for (const Bof3Pupil &p : bof3_pupils()) {
        bool ready = false;
        if (p.who == who) { bof3_master_lesson(p, &ready); if (ready) { s_waiting |= 1 << who; return true; } }
    }
    return false;
}
