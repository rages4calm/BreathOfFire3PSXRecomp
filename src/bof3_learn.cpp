/* Skills of enemies. An enemy chooses by four rules of its own besides what it starts with: "from round 10 on, these eight skills,
 * and a skill in every turn". A rule that fires replaces the eight skills, and they stay until another one fires. All of it is in
 * the record of the enemy on the disc, so what the guide says is the game's own rule put into words, with the changes of the page
 * Definitive and of a seed. Names and numbers are from bof3-decomp (Battle_RunEnemyEvents, Battle_ChooseEnemyAction,
 * Battle_RollLearn). */
#include "bof3_learn.h"
#include "bof3_give.h"
#include "bof3_map.h"
#include "bof3_options.h"
#include "bof3_rando.h"
#include "bof3_where.h"
#include "mod_plugins.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <iterator>
#include <map>
#include <set>
#include <utility>

std::vector<uint8_t> bof3_enemies_of(int area);        /* bof3_definitive.cpp */
int bof3_learn_odds(int difficulty, bool peco);

namespace {

constexpr uint32_t kAbilities = us(0x801CA70C), kAbilitySize = kNameBytes + 8, kLearned = us(0x80144F80);
constexpr uint32_t kDifficulty = kNameBytes + 1, kCost = kNameBytes + 2, kAbilityFlags = kNameBytes + 5;
constexpr int kSkills = 228, kAreas = 200, kGroups = 8, kGroupSize = 9, kEnemies = 0x48, kEnemySize = 0x88;
constexpr uint8_t EXAMINABLE = 2, NOBODY = 0xFF, USES_SKILLS = 0x20;
constexpr int INFLUENCE = 69, kMind = 0x2A;            /* who leads the others with it makes the dull ones (intelligence below 2) attack and nothing else */
constexpr uint32_t kMembers = us(0x80145E90), kMemberSize = 0x140, kMemberWho = 0x13C, kPartySize = us(0x80146254), kCharacters = us(0x801448D8) + 0x90, kCharacterSize = 0xA4, kSkillList = 0x7A;
constexpr int kNoSkill[] = {25, 147, 214};             /* empty places in the table, called "Noting" */
constexpr int kNoFight = 41;                            /* under Wyndia Castle a group is left over that no scene calls */

/* When a rule fires. Up to 10 after a hit, once in a battle; from 11 on a state, looked at when a round begins. */
enum When { HIT_STATUS = 8, HIT_SKILL, HIT_ATTACK, HP_QUARTER, HP_HALF, AP_FIFTH, SOMEONE_LOW, ONE_DOWN, LAST, HP_OVER_HALF, AP_OVER_HALF, ROUND_2, ROUND_10, OUTLEVELED,
    BLINDED, POISONED, NOTHING_TO_STEAL, EVEN, ODD, THIRD, NOT_THIRD, ONE_LEFT, NOT_ONE_LEFT, NONE_DOWN, NOT_LAST, AGAIN_FIRE, AGAIN_FROST, AGAIN_ELECTRIC, AGAIN_ATTACK,
    LETHAL, ALL_OTHERS, SIGNAL, START = 99 };
enum { SETS_FLAGS = 1, SETS_SIGNAL = 7 };              /* what it does besides */

/* What an enemy does in a turn, four to one: attack, defend, flee, a skill. Two bits each (g_BattleAIActionSlots). */
constexpr uint8_t kTurns[] = {0x00, 0x55, 0xAA, 0xFF, 0x40, 0x80, 0xC0, 0x15, 0x95, 0xD5, 0x2A, 0x6A, 0xEA, 0x3F, 0x7F, 0xBF, 0x50, 0xA0,
                              0xF0, 0xA5, 0xF5, 0xFA, 0x90, 0xD0, 0xE0, 0x45, 0xC5, 0xE5, 0x4A, 0xCA, 0xDA, 0x4F, 0x8F, 0x9F, 0xE4, 0x00};

#ifdef BOF3_JAPAN
struct Name { uint8_t enemy; const char *text; };
constexpr Name kEnglish[] = {
#include "bof3_learn_names.inc"
};
#endif

int byte(uint32_t at) { return psx_mod_read_byte(at); }
uint32_t ability(int skill) { return kAbilities + kAbilitySize * (uint32_t)skill; }
bool teachable(int skill) {
    return skill > 0 && skill < kSkills && std::find(std::begin(kNoSkill), std::end(kNoSkill), skill) == std::end(kNoSkill) && byte(ability(skill) + kAbilityFlags) & EXAMINABLE;
}

std::string name_of(const uint8_t *enemy) {
#ifdef BOF3_JAPAN
    for (const Name &n : kEnglish) if (n.enemy == enemy[8]) return n.text;
    return "Enemy " + std::to_string(enemy[8]);
#else
    return bof3_plain(enemy, 8);
#endif
}

struct Rule { int when, turns, signal; const uint8_t *skills; };      /* turns: how many of four go to a skill */
std::vector<Rule> rules_of(const uint8_t *e) {
    const auto turns = [](int choice, int flags) {
        int n = 0;
        for (int i = 0; flags & USES_SKILLS && choice < (int)std::size(kTurns) && i < 4; ++i) n += (kTurns[choice] >> 2 * i & 3) == 3;
        return n;
    };
    std::vector<Rule> rules{{START, turns(e[0x0A], e[0x0E]), -1, e + 0x18}};
    for (int i = 0; i < 4; ++i) {
        const uint8_t *r = e + 0x34 + 16 * i;
        if (r[0] <= SIGNAL) rules.push_back({r[0], turns(r[4], r[1] == SETS_FLAGS ? r[2] : e[0x0E]), r[1] == SETS_SIGNAL ? r[2] : -1, r + 8});
    }
    return rules;
}

/* Who can lead this enemy with Influence. */
std::string leader_of(const std::vector<uint8_t> &all, int enemy) {
    const uint8_t *e = &all[(size_t)(kEnemies + kEnemySize * enemy)];
    if (e[kMind] >= 2 || e[kMind + 1]) return "";
    for (int g = 0; g < kGroups; ++g) {
        const uint8_t *group = all.data() + kGroupSize * g;
        if (std::find(group, group + 8, enemy) == group + 8) continue;
        for (int i = 0; i < 8; ++i) {
            const size_t at = (size_t)(kEnemies + kEnemySize * group[i]);
            if (group[i] == NOBODY || group[i] == enemy || at + kEnemySize > all.size()) continue;
            for (const Rule &r : rules_of(&all[at])) if (r.turns && std::count(r.skills, r.skills + 8, INFLUENCE)) return name_of(&all[at]);
        }
    }
    return "";
}

/* "once Insector is down to half its HP": what makes the rules of others that wait for a signal fire. */
std::string signal_from(const std::vector<uint8_t> &all, int enemy) {
    std::vector<std::string> ways;
    for (int g = 0; g < kGroups; ++g) {
        const uint8_t *group = all.data() + kGroupSize * g;
        if (std::find(group, group + 8, enemy) == group + 8) continue;
        for (int i = 0; i < 8; ++i) {
            const size_t at = (size_t)(kEnemies + kEnemySize * group[i]);
            if (group[i] == NOBODY || at + kEnemySize > all.size()) continue;
            const std::string who = group[i] == enemy ? "another one of them" : name_of(&all[at]);
            for (const Rule &r : rules_of(&all[at])) {
                if (r.signal != 1) continue;
                const std::string way = r.when == LETHAL ? "once " + who + " falls" : r.when == HP_HALF ? "once " + who + " is down to half its HP" : "when " + who + " fights beside it";
                if (std::find(ways.begin(), ways.end(), way) == ways.end()) ways.push_back(way);
            }
        }
    }
    std::string s;
    for (const std::string &w : ways) s += (s.empty() ? "" : ", or ") + w;
    return s;
}

std::string words(int when, int level, const std::string &signal, const std::set<int> &others) {
    const auto with = [&](int other) { return others.count(other) != 0; };
    static constexpr const char *kFirstHit[] = {"fire", "ice", "lightning", "earth", "wind", "holy power", "psionics", "death magic", "a status spell"};
    if (when <= HIT_STATUS) return std::string("after its first hit by ") + kFirstHit[when];
    switch (when) {
    case HIT_SKILL: return "after the first skill that hurts it";
    case HIT_ATTACK: return "after the first plain attack that hurts it";
    case HP_QUARTER: return "once it is down to a quarter of its HP";
    case HP_HALF: return "once it is down to half its HP";
    case AP_FIFTH: return "once it has hardly any AP left";
    case SOMEONE_LOW: return "once one of the enemies is low on HP";
    case ONE_DOWN: return "once one of the enemies has fallen";
    case LAST: return "once it is the last enemy";
    case ROUND_2: return "from round 2 on";
    case ROUND_10: return "from round 10 on";
    case OUTLEVELED: return "if the first of your party is at least level " + std::to_string(level + 6);
    case BLINDED: return "once it is blinded";
    case POISONED: return "once it is poisoned";
    case NOTHING_TO_STEAL: return "once there is nothing left to steal from it";
    case EVEN: return with(ODD) ? "in even rounds" : "from round 2 on";
    case ODD: return with(EVEN) ? "in odd rounds" : "from the start";
    case THIRD: return with(NOT_THIRD) ? "in every third round" : "from round 3 on";
    case NOT_THIRD: return with(THIRD) ? "in two rounds of three" : "from the start";
    case ONE_LEFT: return "once only one of your party stands";
    case AGAIN_FIRE: return "after a hit by fire";
    case AGAIN_FROST: return "after a hit by ice";
    case AGAIN_ELECTRIC: return "after a hit by lightning";
    case AGAIN_ATTACK: return "after a plain attack that hurts it";
    case ALL_OTHERS: return "once everything else has changed it";
    case SIGNAL: return signal;
    default: return "from the start";                  /* states that hold when a battle begins */
    }
}

std::string often(int of32) {
    if (of32 >= 32) return "every turn";
    int all = 32;
    while (of32 % 2 == 0) { of32 /= 2; all /= 2; }
    return std::to_string(of32) + (of32 == 1 ? " turn in " : " turns in ") + std::to_string(all);
}

/* All of one skill of one enemy in a sentence; "" when it never comes to it. */
std::string sentence(const std::vector<Rule> &rules, int skill, int level, const std::string &signal) {
    struct Phase { int when, of32; };
    std::set<int> others;
    for (const Rule &r : rules) others.insert(r.when);
    const auto paired = [&](int a, int b) { return others.count(a) && others.count(b); };
    bool at_once = false;                              /* something else from the first round on */
    for (const int w : {HP_OVER_HALF, AP_OVER_HALF, ODD, NOT_THIRD, NOT_ONE_LEFT, NONE_DOWN, NOT_LAST}) at_once |= others.count(w) != 0;
    const auto begins = [&](int when) { return words(when, level, signal, others) == "from the start"; };
    std::vector<Phase> phases;
    for (const Rule &r : rules) {
        if (r.when == LETHAL || (r.when == SIGNAL && signal.empty()) || (r.when == START && at_once)) continue;      /* dead then; nobody gives it */
        if (begins(r.when) || r.when == ODD || r.when == NOT_THIRD)      /* of several that fire in the first round the last one counts */
            phases.erase(std::remove_if(phases.begin(), phases.end(), [&](const Phase &p) { return begins(p.when); }), phases.end());
        phases.push_back({r.when, r.turns * (int)std::count(r.skills, r.skills + 8, skill)});
    }
    for (const auto [a, b] : {std::pair{ODD, EVEN}, std::pair{NOT_THIRD, THIRD}}) {      /* the same in both: no matter which */
        const auto at = [&](int when) { return std::find_if(phases.begin(), phases.end(), [&](const Phase &p) { return p.when == when; }); };
        if (at(a) == phases.end() || at(b) == phases.end() || at(a)->of32 != at(b)->of32) continue;
        at(a)->when = START;
        phases.erase(at(b));
    }
    std::stable_sort(phases.begin(), phases.end(), [&](const Phase &a, const Phase &b) { return begins(a.when) > begins(b.when); });
    std::string yes, no;
    bool started = false;
    int chance = 0;                                    /* the one there is, -1: several */
    for (const Phase &p : phases) if (p.of32) chance = !chance || chance == p.of32 ? p.of32 : -1;
    if (!chance) return "";
    for (const Phase &p : phases) {
        const std::string when = words(p.when, level, signal, others);
        if (p.of32) {
            if (started && chance > 0 && begins(phases[0].when)) continue;      /* nothing new */
            const std::string part = when + ", " + often(p.of32);
            if (yes.find(part) == std::string::npos) yes += (yes.empty() ? "" : "; ") + part;
            started = true;
        } else if (started && !begins(p.when) && !(p.when == EVEN && paired(EVEN, ODD)) && !(p.when == ODD && paired(EVEN, ODD)) && !(p.when == THIRD && paired(THIRD, NOT_THIRD)) &&
                   !(p.when == NOT_THIRD && paired(THIRD, NOT_THIRD))) no += (no.empty() ? "" : " or ") + when;
    }
    return yes + (no.empty() ? "" : ". No longer " + no);
}

std::map<int, std::vector<Bof3Teacher>> s_known;       /* by map */
std::vector<Bof3Teacher> s_all;
bool s_all_read = false;
unsigned s_for = ~0u;
std::string s_seed;

void fresh() {                                          /* another choice on a page, or another seed: all over again */
    const std::string seed = bof3_rando_on() ? bof3_rando_seed() : "";
    if (s_for == bof3_options_generation && seed == s_seed) return;
    s_for = bof3_options_generation; s_seed = seed;
    s_known.clear(); s_all.clear(); s_all_read = false;
}

std::vector<Bof3Teacher> read(int area) {
    std::vector<Bof3Teacher> found;
    const std::vector<uint8_t> all = area == kNoFight ? std::vector<uint8_t>() : bof3_enemies_of(area);
    for (int n = 0; (size_t)(kEnemies + kEnemySize * (n + 1)) <= all.size(); ++n) {
        bool met = false, by_chance = false;
        for (int g = 0; g < kGroups; ++g) {
            const uint8_t *group = all.data() + kGroupSize * g;
            if (std::find(group, group + 8, n) != group + 8) { met = true; by_chance |= group[8] != 0; }
        }
        if (!met) continue;
        const uint8_t *e = &all[(size_t)(kEnemies + kEnemySize * n)];
        const std::vector<Rule> rules = rules_of(e);
        std::set<int> skills;
        for (const Rule &r : rules) for (int i = 0; i < 8; ++i) if (teachable(r.skills[i])) skills.insert(r.skills[i]);
        const int ap = e[0x22] | e[0x23] << 8;
        const std::string leader = leader_of(all, n);
        for (const int skill : skills) {
            if (byte(ability(skill) + kCost) > ap) continue;
            std::string when = sentence(rules, skill, e[0x14], signal_from(all, n));
            if (when.empty()) continue;
            if (!leader.empty()) when += ". It only attacks while " + leader + " leads it with Influence";
            Bof3Teacher t{skill, e[8], e[0x14], area, name_of(e), when, !by_chance};
            if (std::none_of(found.begin(), found.end(), [&](const Bof3Teacher &o) { return o.skill == t.skill && o.enemy == t.enemy; })) found.push_back(t);
        }
    }
    return found;
}

}  // namespace

std::vector<Bof3Teacher> bof3_teachers(int area) {
    fresh();
    if (area < 0 || area >= kAreas) return {};
    const auto known = s_known.find(area);
    return known != s_known.end() ? known->second : s_known[area] = read(area);
}

const std::vector<Bof3Teacher> &bof3_all_teachers() {
    fresh();
    if (!s_all_read) {
        s_all_read = true;
        for (int a = 0; a < kAreas; ++a)
            for (const Bof3Teacher &t : bof3_teachers(a)) s_all.push_back(t);
    }
    return s_all;
}

std::string bof3_teacher_places(const Bof3Teacher &t) {
    std::vector<std::string> places;
    std::string only;
    for (const Bof3Teacher &o : bof3_all_teachers()) {
        if (o.skill != t.skill || o.enemy != t.enemy) continue;
        std::string name = bof3_map_name(o.area);
        only = only.empty() || only == name ? name : " ";
        name = name.substr(0, name.find_first_of(":,"));
        if (std::find(places.begin(), places.end(), name) == places.end()) places.push_back(name);
    }
    if (only.size() > 1) return only;
    std::string s;
    for (const std::string &p : places) s += (s.empty() ? "" : ", ") + p;
    return s;
}

std::string bof3_no_place_for_skills() {
    std::string names;
    int n = 0;
    for (uint32_t i = 0; i < 3 && i < (uint32_t)byte(kPartySize); ++i) {
        const uint32_t who = kCharacters + (uint32_t)(byte(kMembers + i * kMemberSize + kMemberWho) & 7) * kCharacterSize;
        bool free = false;
        for (uint32_t k = 0; k < 10; ++k) free |= !byte(who + kSkillList + k);
        uint8_t letters[5];
        for (uint32_t k = 0; k < sizeof letters; ++k) letters[k] = (uint8_t)byte(who + k);
        if (const std::string name = bof3_plain(letters, sizeof letters); !free && !name.empty()) { names += (names.empty() ? "" : ", ") + name; ++n; }
    }
    return n ? names + (n == 1 ? " has" : " have") + " no free place for another skill." : "";
}

bool bof3_skill_learned(int skill) { return byte(kLearned + (uint32_t)skill / 8) >> skill % 8 & 1; }

std::string bof3_skill_odds(int skill, bool peco) {
    const int n = bof3_learn_odds(byte(ability(skill) + kDifficulty) >> 4, peco);
    return n == 1 ? "always" : n ? "1 in " + std::to_string(n) : "";
}

int bof3_skills_left(int area, int *all) {
    std::set<int> skills, left;
    for (const Bof3Teacher &t : bof3_teachers(area)) { skills.insert(t.skill); if (!bof3_skill_learned(t.skill)) left.insert(t.skill); }
    if (all) *all = (int)skills.size();
    return (int)left.size();
}
