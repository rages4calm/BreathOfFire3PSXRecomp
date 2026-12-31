/* Comfort: faster text and battles, more or fewer random battles, enemy HP, more experience and money. All of it is off as
 * shipped, and then every function here lets the game's own code run untouched. Names are from bof3-decomp. */
#include "bof3_where.h"
#include "bof3_achievements.h"
#include "bof3_lifetime.h"
#include "bof3_map.h"
#include "bof3_voice.h"
#include "bof3_music.h"
#include "bof3_memory.h"
#include "bof3_options.h"
#include "bof3_plants.h"
#include "bof3_playtest.h"
#include "bof3_quick.h"
#include "bof3_rando.h"
#include "bof3_ap.h"
#include "bof3_auto.h"
#include "func_override.h"
#include "mod_plugins.h"
#include "cpu_state.h"
#include <algorithm>
#include <bitset>
#include <cstdio>
#include <iterator>

bool bof3_definitive_quiet(CPUState *cpu);             /* bof3_definitive.cpp */
void bof3_cheats_step(CPUState *cpu);                  /* bof3_cheats.cpp */

namespace {

constexpr uint32_t kGameMode = us(0x80143B90);             /* 5: a battle */
constexpr uint32_t kVSync = us(0x80174700);                /* VSync(2) in SYS_Main paces the game: 30 steps a second */
constexpr uint32_t kMain = us(0x8014AAC8), kMainEnd = us(0x8014ACA0);
constexpr uint32_t kRunText = us(0x8015083C);              /* UI_MessageRunScript: writes one letter */
constexpr uint32_t kWaitPage = us(0x80150F8C), kWaitEnd = us(0x80150E98);   /* UI_MessageWaitInput, UI_MessageWaitEndInput: a page is full, a talk is over */
constexpr uint32_t kMessage = us(0x801490A0);              /* g_UIMessageState: state, ..., flags at 4, count at 6 */
constexpr uint32_t kCounterIs = us(0x8015BA50);            /* Game_ScriptVarIsEqual: a script waits for a counter of the scene */
constexpr uint32_t kCounterUp = us(0x8015BA84);            /* Game_ScriptVarInc */
constexpr uint32_t kCounters = us(0x80146864), kArea = us(0x80143F00);      /* g_ScriptVars, four of them; g_GameAreaId */
constexpr uint32_t kCanStart = us(0x801B3EB0);             /* Area_EncounterCanStart: asked after every step */
constexpr uint32_t kThreshold = us(0x80145FB8);            /* g_EncounterStepThreshold: steps until the next battle */
constexpr uint32_t kBattle = us(0x801462E0);               /* g_Battle: the first byte is the part of the battle */
constexpr uint32_t kExpSplit = us(0x801EECD0);             /* Battle_VictoryExpSplit: once, before anything is paid out */
constexpr uint32_t kRewardExp = kBattle + 0x4C, kRewardZenny = kBattle + 0x50;

constexpr uint32_t kEnemyPanel = us(0x801D8690);           /* Battle_DrawEnemyPanel(x, y, slot), beside an enemy */
constexpr uint32_t kEnemyRow = us(0x801D8AE4);             /* Battle_DrawEnemyNamePanel(x, y, slot), at the bottom */
constexpr uint32_t kSmallNumber = us(0x801D94D4);          /* Battle_DrawSmallNumber(x, y, colours, number; 65535 is "?") */
constexpr uint32_t kEnemies = us(0x801EB630), kEnemySize = 0x118, kKnown = 0x7F, kHp = 0x94;

constexpr uint32_t kPreviewOne = us(0x80164D2C);           /* Char_PreviewEquip(who, slot, item, flags, values): shops */
constexpr uint32_t kPreviewAll = us(0x80164EF8);           /* Char_PreviewEquipStats(who, six items, flags, values): menus */
constexpr uint32_t kGlyphs = us(0x80150098);               /* UI_TextDrawGlyphString(x, y, colours, text) */
constexpr uint32_t kCharacters = us(0x801448D8) + 0x90, kCharacterSize = 0xA4, kStats = 0x1C;

constexpr uint32_t kAreaFlags = us(0x80143F02);            /* g_GameRequestFlags: bit 0 on the world map */
constexpr uint32_t kPartyCommand = us(0x801D98BC);         /* Menu_ChoosePartyCommand: "Change" only answers on the world map */
constexpr uint32_t kCommandRow = us(0x801DDC74);           /* Menu_DrawCommandRow: and is grey elsewhere */

constexpr uint32_t kMenuReturn = us(0x801976EC), kMenuReturnEnd = us(0x801979D4);  /* Game_MenuReturn: closes the menu */
constexpr uint32_t kSetMode = us(0x8014ECAC);              /* UI_ModeSet(3): fade in */
constexpr uint32_t kPartyChanged = us(0x80148661), kRequest = us(0x80143BB0);
constexpr uint32_t kBuildParty = us(0x801C1400), kLoadPalettes = us(0x801C1630), kSelectScript = us(0x8014D6B8);
constexpr uint32_t kMembers = us(0x80145E90), kMemberSize = 0x140, kPartySize = us(0x80146254), kSelf = 0x1F800044;

constexpr uint32_t kSetupParty = us(0x801BE1B0);           /* Scene_SetupParty(list): everyone gets their part in the scene */
constexpr uint32_t kLoadParty = us(0x80166E88);            /* EMI_PartyLoadArchives(who, who, who, 0) */
constexpr uint32_t kSpareRoom = us(0x8018B41C);            /* 52 bytes between two sound variables that nothing uses */
constexpr uint32_t kAreaLoads = us(0x8017F974), kPartyLists = 0x14, kPartySets = us(0x80181B34), kPartySetCount = 19;
constexpr uint32_t kOrder = us(0x80144F5A), kSlots = us(0x80181B10);        /* the party on the map and then in battle; whose record */

constexpr uint32_t kWalkSpeed = us(0x801B0C88);            /* Party_UpdateWalkSpeed: before every step of the leader */
constexpr uint32_t kSave = us(0x801448D8), kAutoRun = kSave + 0x7E, kBag = kSave + 0x774, kBagCounts = kSave + 0x974;
constexpr uint32_t kGiveExp = us(0x801DD59C), kGetsExp = us(0x801DD704);    /* Battle_GivePartyExp and what it asks */
constexpr uint32_t kLevelUp = us(0x801ADDD4);              /* Char_ApplyLevelUps(who) */
constexpr uint32_t kMemberWho = 0x13C, kMemberSpeed = 0x11C;    /* whose record; 3 walks, 4 runs, 5 is twice that */

/* The place of an option's value in its list, asked again only when something changed. */
struct Choice {
    const char *id;
    unsigned seen = 0;
    int at = 0;
    int now() {
        if (seen != bof3_options_generation) {
            seen = bof3_options_generation;
            at = bof3_option_index(id);
        }
        return at;
    }
};
Choice s_battle_speed{"comfort.battle_speed"}, s_text{"comfort.text_speed"}, s_encounters{"comfort.encounters"},
    s_enemy_hp{"comfort.enemy_hp"}, s_equip{"comfort.equipment"}, s_party{"comfort.party"}, s_exp{"comfort.exp"}, s_zenny{"comfort.zenny"},
    s_run{"comfort.run"}, s_bag{"comfort.bag"}, s_share{"comfort.share"}, s_camp{"comfort.camp"}, s_advance{"comfort.auto_advance"};

/* The bag in order: things in the game's own order, weapons and armour by strength, armour and accessories by kind.
 * Done as the menu, a shop or a battle opens, before anything points at a place in the bag. */
void sort_bag() {
    struct Table { uint32_t at, size, kind, power; };
    static const Table kTables[] = {{0, 0, 0, 0}, {us(0x801C90DC), kNameBytes + 12, 0, kNameBytes + 6},
        {us(0x801C98A4), kNameBytes + 10, kNameBytes + 2, kNameBytes + 4}, {us(0x801C9E7C), kNameBytes + 8, kNameBytes + 2, 0}};
    for (uint32_t bag = 0; bag < 4; ++bag) {
        const Table &table = kTables[bag];
        struct Thing { uint8_t id, count; int kind, power; } things[128];
        int n = 0;
        for (uint32_t i = 0; i < 128; ++i) {
            const uint8_t id = psx_mod_read_byte(kBag + bag * 128 + i);
            if (!id) continue;
            Thing &thing = things[n++];
            thing = {id, psx_mod_read_byte(kBagCounts + bag * 128 + i), 0, 0};
            if (table.kind) thing.kind = psx_mod_read_byte(table.at + id * table.size + table.kind) & 15;
            if (table.power) thing.power = psx_mod_read_byte(table.at + id * table.size + table.power);
        }
        std::stable_sort(things, things + n, [](const Thing &a, const Thing &b) {
            return a.kind != b.kind ? a.kind < b.kind : a.power != b.power ? a.power > b.power : a.id < b.id;
        });
        for (int i = 0; i < 128; ++i) {
            psx_mod_write_byte(kBag + bag * 128 + i, i < n ? things[i].id : 0);
            psx_mod_write_byte(kBagCounts + bag * 128 + i, i < n ? things[i].count : 0);
        }
    }
}

/* Shared experience: whoever would get nothing, because they sat out or have fallen, gets a part too. The game pays in
 * small sums while the number runs down, so halves are kept over. Those who sat out rise in level after the battle. */
const Bof3Kept s_shared{Bof3Kept::EXP_SHARED}, s_half{Bof3Kept::EXP_HALF};   /* a bit for everyone who got some; what the halves left over */
int give_exp(CPUState *cpu) {
    const int share = s_share.now();
    if (!share || psx_mod_read_byte(kGameMode) != 5) return 0;
    const uint32_t exp = cpu->gpr[4], back = cpu->gpr[31];
    uint32_t gets = 0, fought = 0;
    func_override_call_original(cpu);
    const uint32_t result = cpu->gpr[2];
    for (uint32_t i = 0; i < psx_mod_read_byte(kPartySize) && i < 3; ++i) {
        const uint32_t record = psx_mod_read_byte(kMembers + i * kMemberSize + kMemberWho) & 7;
        const uint32_t who = 1u << (record == 7 ? 0 : record);    /* 7: Ryu as a whelp, who learns as Ryu */
        fought |= who;
        if (psx_mod_call_guest(cpu, kGetsExp, back, i, 0, 0, 0) & 0xFF) gets |= who;
    }
    const uint32_t both = exp + (uint32_t)(int)s_half, part = share == 2 ? exp : both / 2;
    s_half = share == 2 ? 0 : both & 1;
    for (uint32_t i = 0; i < 7; ++i) {
        const uint32_t one = kCharacters + i * kCharacterSize;
        if ((gets >> i & 1) || !(psx_mod_read_byte(one + 7) & 1)) continue;
        psx_mod_write_word(one + 8, std::min<uint32_t>(psx_mod_read_word(one + 8) + part, 9999999));
        if (!(fought >> i & 1)) s_shared = s_shared | 1 << i;
    }
    cpu->gpr[2] = result;
    return 1;
}

/* Running without a button. The game has this in its own settings ("Auto run"); here it holds without changing the save,
 * and can be twice as fast. The button walks, as with the game's own. */
int walk_speed(CPUState *cpu) {
    const int run = s_run.now();
    if (!run) return 0;
    const uint8_t was = psx_mod_read_byte(kAutoRun);
    psx_mod_write_byte(kAutoRun, 1);
    func_override_call_original(cpu);
    psx_mod_write_byte(kAutoRun, was);
    const uint32_t speed = kMembers + kMemberSpeed;
    if (run == 2 && psx_mod_read_byte(speed) == 4) psx_mod_write_byte(speed, 5);
    return 1;
}

/* Faster battles: the game takes more steps in the same time. Music and sound keep their speed. Choosing commands and
 * the screens after a battle, where one reads and presses, stay as they are. */
int vsync(CPUState *cpu) {
    const uint8_t mode = psx_mod_read_byte(kGameMode);
    if (s_shared && mode == 2) {                       /* before the Definitive page looks whether level and experience agree */
        for (uint32_t i = 0; i < 7; ++i)
            if (s_shared >> i & 1) psx_mod_call_guest(cpu, kLevelUp, cpu->gpr[31], i, 0, 0, 0);
        s_shared = 0;
    }
    bof3_descriptions_step();
    bof3_screen_step();
    bof3_pictures_step();
    bof3_plants_step();
    bof3_music_step();
    bof3_fixes_step();
    bof3_definitive_step();
    bof3_cheats_step(cpu);
    bof3_rando_step();
    bof3_auto_step();                                  /* after the look at the save folder */
    bof3_ap_step();
    bof3_notices_step();
    bof3_lifetime_step();
    bof3_map_step();
    for (const uint32_t shortcut : {PSX_MOD_SHORTCUT_REWIND, PSX_MOD_SHORTCUT_SAVE_STATE_MENU, PSX_MOD_SHORTCUT_FAST_FORWARD, PSX_MOD_SHORTCUT_FAST_FORWARD_TOGGLE})
        psx_mod_allow_direct_shortcut(shortcut);       /* one button alone, if the player chose that; each session forgets it */
    bof3_playtest_step();
    bof3_voice_step();
    bof3_achievements_step();
    static uint8_t was = 0;
    if (mode != was && (mode == 3 || mode == 5 || mode == 7) && s_bag.now()) sort_bag();
    was = mode;
    if (cpu->gpr[4] != 2 || cpu->gpr[31] < kMain || cpu->gpr[31] >= kMainEnd) return 0;
    if (bof3_quick_hurry()) {
        cpu->gpr[4] = 0;                               /* only until the next blank */
        return 0;
    }
    static uint32_t turn = 0;
    const int faster = s_battle_speed.now();
    if (!faster) return 0;
    const uint8_t part = psx_mod_read_byte(kBattle);
    if (psx_mod_read_byte(kGameMode) != 5 || part == 1 || part > 4) return 0;
    ++turn;                                            /* twice: a step every blank; 3x: 3 in 2; 4x: 2 in 1 */
    if ((faster == 2 && turn % 3 == 0) || (faster == 3 && turn % 2 == 0)) {
        cpu->gpr[2] = 0;
        return 1;
    }
    cpu->gpr[4] = 0;
    return 0;
}

int s_page_full = 0;                                   /* steps this page has been waiting for a button */

/* Faster text: more letters at once. Pauses, questions and page ends are the script's own and stay. */
int run_text(CPUState *cpu) {
    bof3_voice_script();
    s_page_full = 0;
    const int fast = s_text.now();
    if (!fast) return 0;
    for (int letters = fast == 1 ? 4 : 400; letters > 0; --letters) {
        func_override_call_original(cpu);
        const uint8_t state = psx_mod_read_byte(kMessage);
        const bool slow = psx_mod_read_byte(kMessage + 5) & 1;  /* text the script itself slows down */
        if (state == 1 && !slow && psx_mod_read_byte(kMessage + 6) <= 2) psx_mod_write_byte(kMessage, 0);
        else if (state != 0) break;
    }
    return 1;
}

/* Text that goes on by itself: the game has a request for that beside the button, so everything after it is the same.
 * A question opens its answers this way and then waits for the player. */
int page_full(CPUState *cpu) {
    static const int kSteps[] = {0, 30, 60, 90, 150};      /* 30 steps a second */
    const int wait = kSteps[s_advance.now()];
    if (!wait || bof3_voice_talking() || ++s_page_full < wait) return 0;
    constexpr uint16_t kGoOn = 0x40;
    const uint16_t flags = psx_mod_read_half(kMessage + 4);
    psx_mod_write_half(kMessage + 4, flags | kGoOn);
    func_override_call_original(cpu);
    if (!(flags & kGoOn)) psx_mod_write_half(kMessage + 4, psx_mod_read_half(kMessage + 4) & (uint16_t)~kGoOn);
    s_page_full = 0;
    return 1;
}

/* A scene is played by many small scripts, one for each person and one for the camera. They keep step by a counter: one
 * says "I am done" and adds 1, another waits until it is exactly 11. With faster text the talking can add 1 again while
 * the camera is still on its way. It then waits for a number that has passed, and the scene never goes on (the lift of
 * Mount Boumore). So with faster text a script that was there for an earlier number, and finds that the one it waits
 * for has been and gone, goes on. */
struct Counter {
    uint8_t now = 0;
    uint32_t round = 1;                                    /* a new one each time the counter goes back */
    std::bitset<256> been;
} counters[4];
struct Follower { uint32_t script = 0, text = 0, round = 0; uint8_t at = 0; };
Follower followers[4][48];
unsigned next_follower;
uint32_t counters_area = ~0u;

Counter &look(unsigned which) {
    if (const uint32_t area = psx_mod_read_half(kArea); area != counters_area) {
        counters_area = area;
        for (auto &c : counters) ++c.round, c.been.reset();
    }
    Counter &c = counters[which];
    const uint8_t now = psx_mod_read_byte(kCounters + which);
    if (now < c.now) ++c.round, c.been.reset();
    c.been.set(c.now = now);
    return c;
}

/* The script that is asking: where it is kept, and its text. 0 if this was not called by a script at all. */
Follower *follower(CPUState *cpu, unsigned which, uint32_t at, bool add) {
    const uint32_t script = cpu->gpr[16], text = cpu->gpr[18];
    if ((script >> 21) != (0x80000000u >> 21) || text + psx_mod_read_half(script + 10) != at) return nullptr;
    for (auto &f : followers[which]) if (f.script == script && f.text == text) return &f;
    if (!add) return nullptr;
    Follower &f = followers[which][next_follower++ % std::size(followers[which])];
    f = {script, text, 0, 0};
    return &f;
}

int counter_is(CPUState *cpu) {
    if (!s_text.now()) return 0;
    const uint32_t at = cpu->gpr[4];
    const unsigned which = psx_mod_read_byte(at) >> 2 & 3;
    const uint8_t wanted = psx_mod_read_byte(at + 1);
    const Counter &c = look(which);
    if (Follower *f = follower(cpu, which, at, c.now == wanted)) {
        const bool late = c.now > wanted && c.been[wanted] && f->round == c.round && f->at < wanted;
        if (c.now == wanted || late) f->round = c.round, f->at = wanted;
        if (late) {
            std::fprintf(stderr, "[bof3] scene: a script came late for %u, the counter is at %u\n", wanted, c.now);
            cpu->gpr[2] = 1;                               /* what the game answers when it is that number */
            return 1;
        }
    }
    return 0;
}

int counter_up(CPUState *cpu) {
    if (!s_text.now()) return 0;
    const uint32_t at = cpu->gpr[4];
    const unsigned which = psx_mod_read_byte(at) >> 2 & 3;
    look(which);
    Follower *f = follower(cpu, which, at, true);
    func_override_call_original(cpu);
    const Counter &c = look(which);
    if (f) f->round = c.round, f->at = c.now;
    return 1;
}

/* Random battles: the game counts steps up to a number it has rolled. That number is changed while it looks. */
int can_start(CPUState *cpu) {
    if (bof3_definitive_quiet(cpu)) {
        cpu->gpr[2] = 0;
        return 1;
    }
    static const int kPercent[] = {0, 25, 50, 100, 200, 400};
    const int percent = kPercent[s_encounters.now()];
    if (percent == 100) return 0;
    if (percent == 0) {
        cpu->gpr[2] = 0;
        return 1;
    }
    const uint32_t rolled = psx_mod_read_half(kThreshold);
    if (!rolled) return 0;
    uint32_t steps = rolled * 100 / percent;
    if (!steps) steps = 1;
    psx_mod_write_half(kThreshold, (uint16_t)steps);
    func_override_call_original(cpu);
    if (psx_mod_read_half(kThreshold) == steps) psx_mod_write_half(kThreshold, (uint16_t)rolled);
    return 1;
}

/* What a battle pays. Magic is loaded to the same place at other times, so make sure the battle is over. */
int exp_split(CPUState *) {
    static const uint32_t kTimes[] = {0, 1, 2, 4, 8, 16};
    if (psx_mod_read_byte(kGameMode) != 5 || psx_mod_read_byte(kBattle) != 5) return 0;
    const uint32_t exp = kTimes[s_exp.now()], zenny = kTimes[s_zenny.now()];
    if (exp != 1) psx_mod_write_word(kRewardExp, psx_mod_read_word(kRewardExp) * exp);
    if (zenny != 1) psx_mod_write_word(kRewardZenny, psx_mod_read_word(kRewardZenny) * zenny);
    return 0;
}

/* Enemy HP: the game draws a "?" in place of the bar until this kind has been beaten once. While a panel is drawn the
 * enemy passes for known, or for unknown with its number in place of the "?". */
int32_t s_number = -1;
int enemy_panel(CPUState *cpu) {
    const int show = s_enemy_hp.now();
    const uint32_t slot = (cpu->gpr[6] & 0xFF) - 3;
    if (!show || slot >= 8) return 0;
    const uint32_t enemy = kEnemies + slot * kEnemySize;
    const uint8_t known = psx_mod_read_byte(enemy + kKnown);
    const uint16_t hp = psx_mod_read_half(enemy + kHp);
    s_number = show == 2 && hp < 10000 ? hp : -1;      /* more than four figures do not fit: the bar then */
    psx_mod_write_byte(enemy + kKnown, s_number < 0);
    func_override_call_original(cpu);
    psx_mod_write_byte(enemy + kKnown, known);
    s_number = -1;
    return 1;
}
int small_number(CPUState *cpu) {
    if (s_number >= 0 && (cpu->gpr[7] & 0xFFFF) == 0xFFFF) {
        cpu->gpr[7] = (uint32_t)s_number;
        cpu->gpr[4] -= 9;                              /* four figures, in the middle where the "?" was */
    }
    return 0;
}

/* Equipment: the game shows what a value would become. For the difference instead, the preview hands out 20000 plus the
 * difference, which nothing else is, and the text is put right as it is drawn. */
int s_differences = 0;
int preview(CPUState *cpu, uint32_t values) {
    static const uint32_t kAt[] = {4, 6, 10, 8};       /* attack, defence, intelligence, agility */
    if (!s_equip.now()) return 0;
    const uint32_t now = kCharacters + (cpu->gpr[4] & 0xFF) * kCharacterSize + kStats;
    func_override_call_original(cpu);
    for (int i = 0; i < 4; ++i)
        psx_mod_write_half(values + 2 * i, (uint16_t)(20000 + psx_mod_read_half(values + 2 * i) - psx_mod_read_half(now + kAt[i])));
    s_differences = 4;
    return 1;
}
int preview_one(CPUState *cpu) { return preview(cpu, psx_mod_read_word(cpu->gpr[29] + 16)); }
int preview_all(CPUState *cpu) { return preview(cpu, cpu->gpr[7]); }
int glyphs(CPUState *cpu) {
    if (!s_differences) return 0;
    const uint32_t text = cpu->gpr[7];
    int value = 0, digits = 0;
    while (digits < 5) {
        const uint8_t c = psx_mod_read_byte(text + digits);
        if (c < '0' || c > '9') return 0;
        value = value * 10 + c - '0';
        ++digits;
    }
    if (psx_mod_read_byte(text + 5) || value < 19000 || value > 21000) return 0;
    --s_differences;
    char shown[8] = {};
    std::snprintf(shown, sizeof shown, value == 20000 ? "  0" : "%+3d", value - 20000);
    for (int i = 0; i < 6; ++i) psx_mod_write_byte(text + i, (uint8_t)shown[i]);
    return 0;
}

/* A night at camp like one at an inn. Both end in Shop_RestoreParty(inn?), and only the inn takes away the fatigue that
 * every fall in battle leaves: a tenth less of the maximum HP each time. The routine works the numbers out anew right after.
 * On the way through the Desert of Death the fatigue is the story's own: people talk about it, so those camps are left alone. */
constexpr uint32_t kRestoreParty = us(0x801D68D0);
constexpr uint32_t kRestorePartyCode[] = {code(0x801D68D0, 0, 0x27BDFFD8), code(0x801D68D0, 1, 0xAFB40020), code(0x801D68D0, 2, 0x0080A021), code(0x801D68D0, 3, 0xAFB20018)};
constexpr uint32_t kFatigue = 0x1A, kEveryone = 8;
int restore_party(CPUState *cpu) {
    const int area = psx_mod_read_half(kArea);
    if (cpu->gpr[4] & 0xFF || !s_camp.now() || area == 189 || (area >= 191 && area <= 193)) return 0;
    for (uint32_t who = 0; who < kEveryone; ++who) psx_mod_write_byte(kCharacters + who * kCharacterSize + kFatigue, 0);
    return 0;
}

/* Party change anywhere: the menu itself can do it everywhere, and the game loads the new members when the menu closes.
 * It only asks first whether this is the world map. Members the story holds on to stay put as always. */
int party_command(CPUState *cpu) {
    if (!s_party.now() || psx_mod_read_byte(kGameMode) != 3) return 0;
    const uint8_t flags = psx_mod_read_byte(kAreaFlags);
    psx_mod_write_byte(kAreaFlags, flags | 1);
    func_override_call_original(cpu);
    psx_mod_write_byte(kAreaFlags, flags);
    return 1;
}

/* On the map only the leader is seen, so the menu does not dress the others again. Elsewhere it takes what the game does
 * when a swap is made at an inn: build the party, then give every member their sprite, colours and stance. */
bool s_changed = false;
int menu_return(CPUState *) {
    s_changed = s_party.now() && psx_mod_read_byte(kPartyChanged) && !(psx_mod_read_byte(kAreaFlags) & 1);
    return 0;
}
/* The files of the party are other ones now: everybody gets their pictures from them, and begins their movement again, which
 * otherwise goes on being drawn from where the old pictures were. */
void dress(CPUState *cpu, uint32_t back) {
    const auto call = [&](uint32_t function, uint32_t a0) { psx_mod_call_guest(cpu, function, back, a0, 0, 0, 0); };
    const uint8_t request = psx_mod_read_byte(kRequest);
    const uint32_t self = psx_mod_read_word(kSelf);
    psx_mod_write_byte(kRequest, 6);                   /* as in a shop: everybody stays where they stand */
    call(kBuildParty, 0);
    psx_mod_write_byte(kRequest, request);
    for (uint32_t i = 0; i < psx_mod_read_byte(kPartySize) && i < 3; ++i) {
        psx_mod_write_word(kSelf, kMembers + i * kMemberSize);
        call(kSelectScript, psx_mod_read_byte(kMembers + i * kMemberSize + 8));
    }
    call(kLoadPalettes, 0);
    psx_mod_write_word(kSelf, self);
}
int set_mode(CPUState *cpu) {
    const uint32_t from = cpu->gpr[31];
    bof3_quick_fade(from);
    if (!s_changed || (cpu->gpr[4] & 0xFF) != 3 || from < kMenuReturn || from >= kMenuReturnEnd) return 0;
    s_changed = false;
    dress(cpu, kSetMode);
    return 0;
}

/* A scene has a list of the people it needs. With somebody else along nobody gets a part, and it waits for ever: the morning
 * after the dump, at the plant, with Peco in place of Momo or Nina. The game relies on the party only changing on the world
 * map, which such scenes keep shut. With "Change the party: Anywhere" it can be another one, so whoever is missing takes the
 * place of somebody the scene does not ask for. Always on: a save made with that party has to go on without the option too. */
int setup_party(CPUState *cpu) {
    enum { ANYBODY = 0x80, NOBODY = 0xFF, LAST_CHAPTER = 15 };
    if (psx_mod_read_word(kSetupParty) != code(0x801BE1B0, 0, 0x3C028014) ||
        psx_mod_read_word(kSetupParty + 8) != code(0x801BE1B0, 2, 0x27BDFFA8))
        return 0;                                          /* something else is loaded there */
    if (cpu->gpr[31] == kSpareRoom + 5 * 4) {              /* the second time, see below: their files are there now */
        dress(cpu, cpu->gpr[31]);
        return 0;
    }
    const auto real = [](uint32_t at) { return at >= 0x80010000 && at < 0x80200000; };
    const uint32_t scene = cpu->gpr[4] & 0xFF, area = psx_mod_read_word(kAreaLoads + psx_mod_read_half(kArea) * 4);
    if (!real(area) || (psx_mod_read_byte(kSave) == LAST_CHAPTER && scene >= 5 && scene < 8)) return 0;    /* tries 5 to 8 in turn */
    const uint32_t lists = psx_mod_read_word(area + kPartyLists), list = real(lists) ? psx_mod_read_word(lists + scene * 4) : 0;
    if (!real(list)) return 0;
    const uint32_t size = psx_mod_read_byte(kPartySize), head = psx_mod_read_byte(list);
    if ((head & 0xC0) || (head & 15) != size || size > 3) return 0;
    uint8_t party[3] = {NOBODY, NOBODY, NOBODY};
    for (uint32_t i = 0; i < size; ++i) party[i] = psx_mod_read_byte(kOrder + i);
    const auto needs = [&](uint8_t who) {
        for (uint32_t i = 0; i < size; ++i)
            if (psx_mod_read_byte(list + 1 + i) == who) return true;
        return false;
    };
    bool changed = false;
    for (uint32_t i = 0; i < size; ++i) {
        const uint8_t who = psx_mod_read_byte(list + 1 + i);
        if (who == ANYBODY || std::find(party, party + size, who) != party + size) continue;
        if (who > 11 || !(psx_mod_read_byte(kCharacters + psx_mod_read_byte(kSlots + who) * kCharacterSize + 7) & 1)) return 0;
        uint8_t *leaves = std::find_if(party, party + size, [&](uint8_t one) { return !needs(one); });
        if (leaves == party + size) return 0;
        *leaves = who;
        changed = true;
    }
    if (!changed) return 0;
    /* The disc has a file for each three that can walk together. */
    uint8_t sorted[3] = {party[0], party[1], party[2]};
    std::sort(sorted, sorted + 3);
    bool known = false;
    for (uint32_t set = 0; set < kPartySetCount && !known; ++set) {
        known = true;
        for (uint32_t i = 0; i < size; ++i) {
            bool in = false;
            for (uint32_t k = 0; k < 3; ++k) in |= psx_mod_read_byte(kPartySets + set * 3 + k) == sorted[i];
            known &= in;
        }
    }
    if (!known) return 0;
    /* Loading waits for the disc, and after a wait the game goes on in its own code, never in ours. So it gets a small piece of
     * that, in room it has no use for: load them, then ask for this scene again. The rest is done up there. */
    const uint32_t piece[] = {0x0C000000 | (kLoadParty >> 2 & 0x3FFFFFF), 0,               /* jal kLoadParty */
                              0x8FA40014,                                                  /* lw a0, 20(sp) */
                              0x0C000000 | (kSetupParty >> 2 & 0x3FFFFFF), 0,              /* jal kSetupParty */
                              0x8FBF0010, 0, 0x03E00008, 0x27BD0020};                      /* lw ra, 16(sp); jr ra; sp += 32 */
    bool empty = true, there = true;
    for (uint32_t i = 0; i < std::size(piece); ++i) {
        const uint32_t word = psx_mod_read_word(kSpareRoom + i * 4);
        empty &= word == 0;
        there &= word == piece[i];
    }
    if (!empty && !there) return 0;
    for (uint32_t i = 0; i < std::size(piece); ++i) psx_mod_write_code_word(kSpareRoom + i * 4, piece[i]);
    for (uint32_t i = 0; i < size; ++i) {
        psx_mod_write_byte(kOrder + i, party[i]);
        psx_mod_write_byte(kOrder + 3 + i, party[i]);
    }
    cpu->gpr[29] -= 32;
    psx_mod_write_word(cpu->gpr[29] + 16, cpu->gpr[31]);
    psx_mod_write_word(cpu->gpr[29] + 20, scene);
    for (int i = 0; i < 3; ++i) cpu->gpr[4 + i] = party[i];
    cpu->gpr[7] = 0;
    cpu->gpr[31] = cpu->pc = kSpareRoom;
    return 1;
}

struct Register {
    Register() {
        func_override_add("bof3.comfort.battle", kVSync, vsync, FO_CREDIT_SELF);
        func_override_add("bof3.comfort.text", kRunText, run_text, FO_CREDIT_SELF);
        func_override_add("bof3.comfort.page", kWaitPage, page_full, FO_CREDIT_SELF);
        func_override_add("bof3.comfort.page.end", kWaitEnd, page_full, FO_CREDIT_SELF);
        func_override_add("bof3.comfort.counter.is", kCounterIs, counter_is, FO_CREDIT_SELF);
        func_override_add("bof3.comfort.counter.up", kCounterUp, counter_up, FO_CREDIT_SELF);
        func_override_add("bof3.comfort.encounters", kCanStart, can_start, FO_CREDIT_SELF);
        func_override_add("bof3.comfort.enemy.panel", kEnemyPanel, enemy_panel, FO_CREDIT_SELF);
        func_override_add("bof3.comfort.enemy.row", kEnemyRow, enemy_panel, FO_CREDIT_SELF);
        func_override_add("bof3.comfort.enemy.number", kSmallNumber, small_number, FO_CREDIT_SELF);
        func_override_add("bof3.comfort.equip.one", kPreviewOne, preview_one, FO_CREDIT_SELF);
        func_override_add("bof3.comfort.equip.all", kPreviewAll, preview_all, FO_CREDIT_SELF);
        func_override_add("bof3.comfort.equip.text", kGlyphs, glyphs, FO_CREDIT_SELF);
        func_override_add("bof3.comfort.party.change", kPartyCommand, party_command, FO_CREDIT_SELF);
        func_override_add("bof3.comfort.party.button", kCommandRow, party_command, FO_CREDIT_SELF);
        func_override_add("bof3.comfort.party.menu", kMenuReturn, menu_return, FO_CREDIT_SELF);
        func_override_add("bof3.comfort.party.dress", kSetMode, set_mode, FO_CREDIT_SELF);
        func_override_add("bof3.comfort.party.scene", kSetupParty, setup_party, FO_CREDIT_SELF);
        func_override_add_guarded("bof3.comfort.camp", kRestoreParty, restore_party, kRestorePartyCode, 4, FO_CREDIT_SELF);
        func_override_add("bof3.comfort.run", kWalkSpeed, walk_speed, FO_CREDIT_SELF);
        func_override_add("bof3.comfort.share", kGiveExp, give_exp, FO_CREDIT_SELF);
        func_override_add("bof3.comfort.rewards", kExpSplit, exp_split, FO_CREDIT_SELF);
    }
} s_register;

}  // namespace
