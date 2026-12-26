/* The page Cheats: health, AP, stats, enemies that fall at once, items that stay and sure finds (docs/CHEATS.md). All of it
 * is off as shipped, and then the game's own code runs untouched. Names are from bof3-decomp.
 *
 * Nothing here writes more into a save than a night at an inn would: HP and AP that are full. (What one adds by hand is in bof3_give.cpp.) "Max stats" lives in the
 * copy a battle works with, which the game throws away afterwards.
 *
 * Some fights only end when the party falls, and a few others count what happens in them. There health, stats and "Fall at
 * one hit" rest: see resting(). */
#include "bof3_where.h"
#include "bof3_give.h"
#include "bof3_lifetime.h"
#include "bof3_options.h"
#include "func_override.h"
#include "mod_plugins.h"
#include "cpu_state.h"
#include <algorithm>
#include <cstdio>

namespace {

constexpr uint32_t kGameMode = us(0x80143B90);             /* 3: the menu, 5: a battle */
constexpr uint32_t kBattle = us(0x801462E0);               /* g_Battle: the first byte is the part of the battle, 5 the result */
constexpr uint32_t kEncounter = kBattle + 0x0A, kPartyCount = kBattle + 0x10, kActive = kBattle + 0x94, kTarget = kBattle + 0xB4;
constexpr uint32_t kCurrent = us(0x80146250);              /* g_Game.current: the member whose turn it is to be looked at */
constexpr uint32_t kCurrentEnemy = us(0x801EB4E8);         /* g_BattleCurrentEnemy */

constexpr uint32_t kSave = us(0x801448D8), kCharacters = kSave + 0x90, kCharacterSize = 0xA4, kJoined = 7;
constexpr uint32_t kThings = kSave + 0x774, kThingCounts = kSave + 0x974;    /* the first of the four bags */
constexpr uint32_t kMembers = us(0x80145E90), kMemberSize = 0x140, kRecord = 0x74, kMemberWho = 0x13C;
constexpr uint32_t kStatus = 0x0C, kHp = 0x14, kAp = 0x16, kStats = 0x1C, kBase = 0x3C;    /* in a record */
constexpr uint32_t kMaxHp = kStats, kMaxAp = kStats + 2, kPower = 4;    /* attack, defence, agility, intelligence from here */
constexpr uint32_t kMemberTurn = 0x118, kEnemyTurn = 0xF4;
constexpr uint32_t kCommandType = 1, kCommandId = 2, kHpChange = 4, kChoice = 10, kDamageFlags = 12;    /* in a turn */
constexpr uint32_t kEnemies = us(0x801EB630), kEnemySize = 0x118, kEnemyId = 0x7C, kEnemyHp = 0x94, kEnemyDrops = 0x98, kEnemyMaxHp = 0xA0;

constexpr uint16_t PARALYZED = 1 << 2, LOW_HP = 1 << 13, KO = 1 << 14;
constexpr uint32_t WILLPOWER_SURVIVED = 1 << 2, USES_ITEM = 5;
constexpr int kHighest = 999;                          /* Char_ApplyLevelUps and Battle_ScaleStat stop here */
constexpr int kNeverFalls = 60000;                     /* the story's own fights use 65535 HP */
enum { CAPTURE = 13, CLAW = 18, PATRIO = 20, CONTEST_GARR = 22, TRAINING_1 = 25, TRAINING_2 = 26, DUEL = 27 };
enum { BEYD = 0x58, BEYD_ALT = 0x59, ZIG = 0x5A, OWN_PLATFORM = 5 };

/* Other code is loaded to the same places at other times, so each hook knows the first two instructions of its function. */
struct Spot {
    uint32_t at, first, second;
    bool there() const { return psx_mod_read_word(at) == first && psx_mod_read_word(at + 4) == second; }
};
constexpr Spot kApplyDamage{us(0x801DBB78), code(0x801DBB78, 0, 0x27BDFFD0), code(0x801DBB78, 1, 0xAFB30024)};        /* Battle_ApplyDamage(attacker, target): a blow */
constexpr Spot kApplyQueuedHit{us(0x8009D198), code(0x8009D198, 0, 0x3C048014), code(0x8009D198, 1, 0x90846394)};     /* Battle_ApplyQueuedHit(): magic, skills and items */
constexpr Spot kApplyHPChange{us(0x801E1494), code(0x801E1494, 0, 0x3C038014), code(0x801E1494, 1, 0x8C636250)};      /* Battle_PartyApplyHPChange(): poison and the like */
constexpr Spot kPartyDefeated{us(0x801E0E0C), code(0x801E0E0C, 0, 0x00002821), code(0x801E0E0C, 1, 0x24060018)};      /* Battle_IsPartyDefeated(): fallen or paralysed */
constexpr Spot kCureStatus{us(0x800A36F0), code(0x800A36F0, 0, 0x27BDFFD8), code(0x800A36F0, 1, 0xAFB00010)};         /* Battle_CureStatus(slot, status) */
constexpr Spot kWriteBack{us(0x801D7350), code(0x801D7350, 0, 0x27BDFFE0), code(0x801D7350, 1, 0xAFBF0018)};          /* Battle_WriteBackParty(): the battle is over */
constexpr Spot kRescale{us(0x800A9BD8), code(0x800A9BD8, 0, 0x27BDFFE0), code(0x800A9BD8, 1, 0xAFB10014)};            /* Battle_RescaleStats(slot): from the base stats */
constexpr Spot kPayAP{us(0x801E1A14), code(0x801E1A14, 0, 0x3C048014), code(0x801E1A14, 1, 0x8C846250)};              /* Battle_PartyPayCommandAP(): the turn is being used */
constexpr Spot kRollDrops{us(0x801E531C), code(0x801E531C, 0, 0x27BDFFD0), code(0x801E531C, 1, 0xAFBF002C)};          /* Battle_RollEnemyDrops() */
constexpr Spot kUseItem{us(0x801E8C9C), code(0x801E8C9C, 0, 0x27BDFFE8), code(0x801E8C9C, 1, 0x30A500FF)};            /* Menu_Item_Use(who, item, record) */
constexpr Spot kPilfer{us(0x801EEC90), code(0x801EEC90, 0, 0x3C02801F), code(0x801EEC90, 1, 0x8C42B4E0)};             /* BMagic_PilferStart(): on everyone */
constexpr Spot kSteal{us(0x801EECDC), code(0x801EECDC, 0, 0x3C028014), code(0x801EECDC, 1, 0x90426374)};              /* BMagic_StealRoll(): on one */
constexpr uint32_t kPilferOdds = us(0x801EF508), kStealOdds = us(0x801EF078);    /* eight bytes, by the rate of the find */
constexpr uint32_t kCanUse = us(0x801AF5B0);                                /* Char_CanUseAbility(where, who, ability) */
constexpr uint32_t IN_BATTLE = 2, TRUMP = 140;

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
Choice s_health{"cheats.health"}, s_ap{"cheats.ap"}, s_stats{"cheats.stats"}, s_enemies{"cheats.enemies"}, s_items{"cheats.items"}, s_drops{"cheats.drops"}, s_steal{"cheats.steal"};
enum { AFTER_BATTLES = 1, NOBODY_FALLS = 2 };

uint16_t half(uint32_t at) { return psx_mod_read_half(at); }
uint32_t member(uint32_t slot) { return kMembers + slot * kMemberSize; }
uint32_t enemy(uint32_t slot) { return kEnemies + (slot - 3) * kEnemySize; }    /* 3 to 10, after the party */
bool in_use(uint32_t actor) { return psx_mod_read_byte(actor) & 1; }
bool in_battle() { return psx_mod_read_byte(kGameMode) == 5; }
bool fighting() { const int part = psx_mod_read_byte(kBattle); return in_battle() && part >= 1 && part <= 4; }
bool is_beyd(uint32_t slot) { const int id = psx_mod_read_byte(enemy(slot) + kEnemyId); return id == BEYD || id == BEYD_ALT; }

/* Fights where survival and stats keep the game's own rules:
 *  - 13, Balio and Sunder at the tree house: their HP are set to 65535 and put back to 1 at 0, so the party has to fall;
 *  - 22, Garr in the arena: 65535 HP, and however it ends the same scene follows;
 *  - 25 and 26, training Beyd: the lesson is counted, and Beyd grows by what is dealt, taken and guarded;
 *  - every other fight with someone of 60000 HP or more in it: the first ones in the mine, where the breath ends it, and
 *    Balio and Sunder under Wyndia, where Nina's 65535 HP stand among them. The story goes on after losing there too. */
bool resting() {
    const int fight = psx_mod_read_byte(kEncounter);
    if (fight == CAPTURE || fight == CONTEST_GARR || fight == TRAINING_1 || fight == TRAINING_2) return true;
    for (uint32_t slot = 3; slot < 11; ++slot)
        if (in_use(enemy(slot)) && half(enemy(slot) + kEnemyMaxHp) >= kNeverFalls) return true;
    return false;
}
bool nobody_falls() { return s_health.now() == NOBODY_FALLS && in_battle() && !resting(); }

/* Whether a blow that hurt finishes this enemy. Not the ones the story keeps standing, not Beyd, not the platform the party
 * itself stands on in the contest. In Beyd's duel the party must not help; there it is Beyd's own blow that does it. */
bool falls(uint32_t by, uint32_t slot) {
    const int fight = psx_mod_read_byte(kEncounter);
    if (!s_enemies.now() || slot < 3 || slot > 10 || fight == TRAINING_1 || fight == TRAINING_2 || is_beyd(slot)) return false;
    if (half(enemy(slot) + kEnemyHp) >= kNeverFalls || half(enemy(slot) + kEnemyMaxHp) >= kNeverFalls) return false;
    if (fight == DUEL) return by >= 3 && by <= 10 && is_beyd(by) && psx_mod_read_byte(enemy(slot) + kEnemyId) == ZIG;
    return by < 3 && !(fight >= CLAW && fight <= PATRIO && slot == OWN_PLATFORM);
}

/* After the game took the HP and before it looks who has fallen. The number shown is the real damage. */
bool standing(uint32_t slot) { return slot < 3 && !(half(member(slot) + kRecord + kStatus) & KO) && half(member(slot) + kRecord + kHp); }
void after_hit(uint32_t by, uint32_t slot, int damage, bool stood) {
    if (damage <= 0) return;
    if (slot < 3) {
        if (!stood || !nobody_falls()) return;
        const uint32_t record = member(slot) + kRecord, flags = member(slot) + kMemberTurn + kDamageFlags;
        psx_mod_write_half(record + kHp, std::max<uint16_t>(half(record + kMaxHp), 1));
        psx_mod_write_word(flags, psx_mod_read_word(flags) & ~WILLPOWER_SURVIVED);
    } else if (falls(by, slot)) {
        psx_mod_write_half(enemy(slot) + kEnemyHp, 0);
    }
}
int apply_damage(CPUState *cpu) {
    if ((s_health.now() != NOBODY_FALLS && !s_enemies.now()) || !in_battle() || !kApplyDamage.there()) return 0;
    const uint32_t by = cpu->gpr[4] & 0xFF, slot = cpu->gpr[5] & 0xFF;
    const bool stood = standing(slot);
    func_override_call_original(cpu);
    after_hit(by, slot, (int16_t)cpu->gpr[2], stood);
    return 1;
}
int apply_queued_hit(CPUState *cpu) {
    if ((s_health.now() != NOBODY_FALLS && !s_enemies.now()) || !in_battle() || !kApplyQueuedHit.there()) return 0;
    const uint32_t by = psx_mod_read_byte(kActive), slot = psx_mod_read_byte(kTarget);
    const bool stood = standing(slot);
    func_override_call_original(cpu);
    if (slot > 10) return 1;
    const uint32_t turn = slot < 3 ? member(slot) + kMemberTurn : enemy(slot) + kEnemyTurn;
    after_hit(by, slot, (int16_t)half(turn + kHpChange), stood);
    return 1;
}
int apply_hp_change(CPUState *cpu) {
    if (s_health.now() != NOBODY_FALLS || !in_battle() || !kApplyHPChange.there() || resting()) return 0;
    const uint32_t who = psx_mod_read_word(kCurrent), hp = who + kRecord + kHp;
    const int change = (int16_t)half(who + kMemberTurn + kHpChange);
    if (change <= 0 || !half(hp)) return 0;
    if (half(hp) <= change) psx_mod_write_half(hp, (uint16_t)(change + 1));
    func_override_call_original(cpu);
    psx_mod_write_half(hp, std::max<uint16_t>(half(who + kRecord + kMaxHp), 1));
    return 1;
}
/* Everyone paralysed counts as fallen, because nothing in the battle would end it. So that is cured instead. */
int party_defeated(CPUState *cpu) {
    if (!kPartyDefeated.there() || !kCureStatus.there() || !nobody_falls()) return 0;
    const uint32_t back = cpu->gpr[31];
    func_override_call_original(cpu);
    uint32_t defeated = cpu->gpr[2] & 0xFF;
    for (uint32_t slot = 0; defeated && slot < 3; ++slot) {
        if (!in_use(member(slot)) || (half(member(slot) + kRecord + kStatus) & (KO | PARALYZED)) != PARALYZED) continue;
        for (uint32_t i = 0; i < 3; ++i)
            if (in_use(member(i)) && !(half(member(i) + kRecord + kStatus) & KO)) psx_mod_call_guest(cpu, kCureStatus.at, back, i, PARALYZED, 0, 0);
        defeated = 0;
    }
    cpu->gpr[2] = defeated;
    return 1;
}

/* Full HP once a battle has been written back into the party's records. */
int write_back(CPUState *cpu) {
    if (!s_health.now() || !in_battle() || !kWriteBack.there()) return 0;
    const uint32_t count = std::min<uint32_t>(psx_mod_read_byte(kPartyCount), 3);
    func_override_call_original(cpu);
    for (uint32_t slot = 0; slot < count; ++slot) {
        const uint32_t who = kCharacters + (psx_mod_read_byte(member(slot) + kMemberWho) & 7) * kCharacterSize;
        const uint16_t top = half(who + kMaxHp);
        if (!top) continue;
        for (const uint32_t record : {who, member(slot) + kRecord}) {
            psx_mod_write_half(record + kHp, top);
            psx_mod_write_half(record + kStatus, half(record + kStatus) & ~LOW_HP);
        }
    }
    return 1;
}

/* AP: topped up at every step. In a battle that is the battle's own copy, a dragon's too. */
void ap_step() {
    if (!s_ap.now()) return;
    const auto fill = [](uint32_t record) {
        const uint16_t top = half(record + kMaxAp);
        if (top && top <= kHighest && half(record + kAp) < top) psx_mod_write_half(record + kAp, top);
    };
    if (in_battle()) {
        for (uint32_t slot = 0; fighting() && slot < 3; ++slot)
            if (in_use(member(slot))) fill(member(slot) + kRecord);
        return;
    }
    for (uint32_t i = 0; i < 7; ++i)                   /* the eighth is the whelp, whose place later holds Beyd's numbers */
        if (psx_mod_read_byte(kCharacters + i * kCharacterSize + kJoined) & 1) fill(kCharacters + i * kCharacterSize);
}
/* Trump asks for 0 AP, which nobody would ever have. */
int can_use(CPUState *cpu) {
    const uint32_t who = cpu->gpr[5] & 0xFF;
    if (!s_ap.now() || (cpu->gpr[4] & 0xFF) != IN_BATTLE || (cpu->gpr[6] & 0xFF) != TRUMP || who > 2 || !in_battle()) return 0;
    const uint32_t ap = member(who) + kRecord + kAp;
    const uint16_t was = half(ap);
    psx_mod_write_half(ap, 0);
    func_override_call_original(cpu);
    psx_mod_write_half(ap, was);
    return 1;
}

/* Stats: the game works a member's stats out from the base ones whenever something changes. Only the outcome is raised, so
 * asking the game to do it again brings the real ones back, with whatever magic is on them. */
bool raised(uint32_t stats) {
    for (uint32_t i = 0; i < 4; ++i) if (half(stats + kPower + 2 * i) != kHighest) return false;
    return true;
}
void stats_step(CPUState *cpu) {
    static bool mine = false;                          /* a save state may bring raised ones too: those are all at the top */
    if (!fighting()) return;
    if (s_stats.now() && !resting()) {
        mine = true;
        for (uint32_t slot = 0; slot < 3; ++slot)
            for (uint32_t i = 0; in_use(member(slot)) && i < 4; ++i) psx_mod_write_half(member(slot) + kRecord + kStats + kPower + 2 * i, kHighest);
        return;
    }
    if (!kRescale.there()) return;
    for (uint32_t slot = 0; slot < 3; ++slot)
        if (in_use(member(slot)) && (mine || (raised(member(slot) + kRecord + kStats) && !raised(member(slot) + kRecord + kBase))))
            psx_mod_call_guest(cpu, kRescale.at, cpu->gpr[31], slot, 0, 0, 0);
    mine = false;
}

/* Items: in a battle one leaves the bag when it is chosen (and the game gives it back when the turn is cancelled), so it goes
 * back once it is used. In the menu it is counted down after its use, so one is added first. Equipment used as an item is
 * never taken by the game, and its number has a kind in the upper byte. */
void give_back(uint8_t item, uint32_t place) {
    const auto id = [](uint32_t i) { return psx_mod_read_byte(kThings + i); };
    if (place >= 128 || (id(place) != item && id(place))) {
        for (place = 0; place < 128 && id(place) != item; ++place) {}
        if (place == 128) for (place = 0; place < 128 && id(place); ++place) {}
        if (place == 128) return;
    }
    const int count = id(place) ? psx_mod_read_byte(kThingCounts + place) : 0;
    psx_mod_write_byte(kThings + place, item);
    psx_mod_write_byte(kThingCounts + place, (uint8_t)(count + 1));
}
int pay_ap(CPUState *) {
    if (!s_items.now() || !in_battle() || !kPayAP.there()) return 0;
    const uint32_t turn = psx_mod_read_word(kCurrent) + kMemberTurn, item = half(turn + kCommandId);
    if (psx_mod_read_byte(turn + kCommandType) == USES_ITEM && item && item < 0x100) give_back((uint8_t)item, psx_mod_read_byte(turn + kChoice));
    return 0;
}
int use_item(CPUState *cpu) {
    if (!s_items.now() || psx_mod_read_byte(kGameMode) != 3 || !kUseItem.there()) return 0;
    const uint8_t item = (uint8_t)cpu->gpr[5];
    func_override_call_original(cpu);
    const uint32_t answer = cpu->gpr[2] & 0xFF;
    if (item && (answer == 0 || answer == 4)) give_back(item, 128);     /* those two mean that it was used */
    return 1;
}

/* What enemies leave: each find has a rate from 1 to 7, and 7 always comes true. 0 means there is nothing. */
int roll_drops(CPUState *) {
    if (!s_drops.now() || !in_battle() || !kRollDrops.there()) return 0;
    const uint32_t drops = psx_mod_read_word(kCurrentEnemy) + kEnemyDrops;
    for (uint32_t i = 0; i < 2; ++i)
        if (half(drops + 4 * i) && psx_mod_read_byte(drops + 4 * i + 2)) psx_mod_write_byte(drops + 4 * i + 2, 7);
    return 0;
}

/* Steal and Pilfer: a throw of 0 to 255 has to be below the odds of the find times 4 to 12, by how well one steals. 127 is
 * always enough. A rate of 0, an enemy with nothing to take, stays 0. */
int sure_theft(CPUState *cpu, const Spot &spot, uint32_t odds) {
    if (!s_steal.now() || !in_battle() || !spot.there()) return 0;
    uint8_t was[8];
    for (uint32_t i = 1; i < 8; ++i) { was[i] = psx_mod_read_byte(odds + i); psx_mod_write_byte(odds + i, 127); }
    func_override_call_original(cpu);
    for (uint32_t i = 1; i < 8; ++i) psx_mod_write_byte(odds + i, was[i]);
    return 1;
}
int pilfer(CPUState *cpu) { return sure_theft(cpu, kPilfer, kPilferOdds); }
int steal(CPUState *cpu) { return sure_theft(cpu, kSteal, kStealOdds); }

int command(const char *, char *reply, int cap) {
    std::snprintf(reply, (size_t)cap, "health %d ap %d stats %d enemies %d items %d drops %d steal %d, fight %d%s", s_health.now(), s_ap.now(), s_stats.now(),
                  s_enemies.now(), s_items.now(), s_drops.now(), s_steal.now(), fighting() ? psx_mod_read_byte(kEncounter) : -1, fighting() && resting() ? ", resting" : "");
    return 1;
}

struct Register {
    Register() {
        func_override_add("bof3.cheats.blow", kApplyDamage.at, apply_damage, FO_CREDIT_SELF);
        func_override_add("bof3.cheats.hit", kApplyQueuedHit.at, apply_queued_hit, FO_CREDIT_SELF);
        func_override_add("bof3.cheats.poison", kApplyHPChange.at, apply_hp_change, FO_CREDIT_SELF);
        func_override_add("bof3.cheats.defeated", kPartyDefeated.at, party_defeated, FO_CREDIT_SELF);
        func_override_add("bof3.cheats.after", kWriteBack.at, write_back, FO_CREDIT_SELF);
        func_override_add("bof3.cheats.trump", kCanUse, can_use, FO_CREDIT_SELF);
        func_override_add("bof3.cheats.item", kPayAP.at, pay_ap, FO_CREDIT_SELF);
        func_override_add("bof3.cheats.item.menu", kUseItem.at, use_item, FO_CREDIT_SELF);
        func_override_add("bof3.cheats.drops", kRollDrops.at, roll_drops, FO_CREDIT_SELF);
        func_override_add("bof3.cheats.pilfer", kPilfer.at, pilfer, FO_CREDIT_SELF);
        func_override_add("bof3.cheats.steal", kSteal.at, steal, FO_CREDIT_SELF);
        psx_mod_register_command("bof3.cheats", command);
    }
} s_register;

}  // namespace

int bof3_cheats_on(void) { return s_health.now() || s_ap.now() || s_stats.now() || s_enemies.now() || bof3_give_on(); }

void bof3_cheats_step(CPUState *cpu) {
    ap_step();
    stats_step(cpu);
    if (bof3_cheats_on()) bof3_timer_jump();           /* the run is practice from here on; said once */
}
