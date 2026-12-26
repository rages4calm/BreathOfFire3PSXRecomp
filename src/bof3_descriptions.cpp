/* Clear descriptions: our own lines for items, equipment and abilities, which say what each one really does, in numbers.
 * The words are in bof3_descriptions.inc. Without the option the game's own lines show. Names are from bof3-decomp. */
#include "bof3_where.h"
#include "bof3_memory.h"
#include "bof3_options.h"
#include "func_override.h"
#include "mod_plugins.h"
#include "cpu_state.h"
#include <map>
#include <string>

bool bof3_definitive_skills();                         /* bof3_definitive.cpp: is "New skills" on? */

namespace {

constexpr uint32_t kGetText = us(0x801502D0);              /* UI_MessageGetText(id): where a line of text is */
constexpr uint32_t kGetDescription = us(0x801666C8);       /* Item_GetDescription(kind, item): the id of its line */
constexpr uint32_t kOwn = 0x7000;                      /* ids from here on are not in the game: our line for one item */

constexpr uint32_t kAbilities = us(0x801CA70C), kAbilitySize = kNameBytes + 8, kAbilityLine = kNameBytes + 6;    /* g_Abilities */

enum Kind { ID = -1, ITEM, WEAPON, ARMOR, ACCESSORY, VITAL, ABILITY, NEW_SKILL };    /* NEW_SKILL: an ability, with the option of that name */
struct Line {
    int kind;                                          /* ID: for the game's line `number`; else for one item of a kind */
    int number;
    const char *text;
    int line = 0;                                      /* an ability's own line, shared with another one */
};
const Line kLines[] = {
#include "bof3_descriptions.inc"
};

std::map<int, uint32_t> s_by_id;                       /* id -> where our line is in the game's memory */
std::map<int, int> s_by_item;                          /* kind * 256 + item -> our id */

bool on() {
    static unsigned seen = 0;
    static bool clear = false;
    if (seen != bof3_options_generation) {
        seen = bof3_options_generation;
        clear = bof3_option_index("comfort.descriptions") == 1;
    }
    return clear;
}

/* The game's letters are plain ones except for the signs. */
uint8_t letter(char c) {
    switch (c) {
        case ' ': return 0xFF;
        case '(': return 0x3A;
        case ')': return 0x3B;
        case ',': return 0x3C;
        case '-': return 0x3D;
        case '.': return 0x3E;
        case '!': return 0x5D;
        case '+': return 0x8B;
        case '\'': return 0x8E;
        case ':': return 0x8F;
        case '%': return 0x93;
        default: return (uint8_t)c;
    }
}

/* A number for all the lines together, which changes with any of them. */
uint32_t version() {
    static const uint32_t s_version = [] {
        uint32_t sum = 2166136261u;
        for (const Line &l : kLines)
            for (const char *c = l.text;; ++c) {
                sum = (sum ^ (uint8_t)*c) * 16777619u;
                if (!*c) break;
            }
        return sum | 1;
    }();
    return s_version;
}

/* Every line goes into memory that the game itself never uses, before the first one is asked for, and again after a
 * loaded save state brought back a time when they were not there, or the lines of an older version of this program. */
void write_lines() {
    const uint32_t start = bof3_memory(MEMORY_DESCRIPTIONS);
    if (!start || (!s_by_id.empty() && psx_mod_memory_data_version() == version())) return;
    psx_mod_set_memory_data_version(version());
    uint32_t at = start;
    int own = kOwn;
    for (const Line &l : kLines) {
        int id = l.kind == ID ? l.number : own;
        if (l.kind != ID) s_by_item[l.kind * 256 + l.number] = own++;
        s_by_id[id] = at;
        for (const char *c = l.text; *c; ++c) psx_mod_write_byte(at++, letter(*c));
        psx_mod_write_byte(at++, 0);
    }
}

int get_text(CPUState *cpu) {
    int id = cpu->gpr[4] & 0xFFFF;
    if (id < kOwn && !on()) return 0;
    write_lines();
    auto line = s_by_id.find(id);
    if (line == s_by_id.end()) return 0;
    cpu->gpr[2] = line->second;
    return 1;
}

int get_description(CPUState *cpu) {
    if (!on()) return 0;
    write_lines();
    int kind = cpu->gpr[4] & 0xFF;
    auto own = s_by_item.find((kind > VITAL ? ITEM : kind) * 256 + (int)(cpu->gpr[5] & 0xFF));
    if (own == s_by_item.end()) return 0;
    cpu->gpr[2] = own->second;
    return 1;
}

struct Register {
    Register() {
        func_override_add("bof3.descriptions.text", kGetText, get_text, FO_CREDIT_SELF);
        func_override_add("bof3.descriptions.item", kGetDescription, get_description, FO_CREDIT_SELF);
    }
} s_register;

}  // namespace

/* Every step of the game. Abilities have no function that hands out their line, so the few that share one get our id
 * in the game's own table. */
void bof3_descriptions_step() {
    write_lines();
    for (const Line &l : kLines) {
        if (l.kind != ABILITY && l.kind != NEW_SKILL) continue;
        const bool ours = l.kind == ABILITY ? on() : bof3_definitive_skills();
        uint32_t at = kAbilities + l.number * kAbilitySize + kAbilityLine;
        int now = psx_mod_read_half(at), own = s_by_item[l.kind * 256 + l.number];
        if (now == (ours ? l.line : own)) psx_mod_write_half(at, (uint16_t)(ours ? own : l.line));
    }
}
