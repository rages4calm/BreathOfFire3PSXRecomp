/* The "Definitive Edition" page: what TheGreatBen's hack of that name changes, each as its own switch, rebuilt for this
 * port. The levels are RoSoDude's Faster Learning. The numbers are in bof3_definitive.inc.
 *
 * Nearly all of it is numbers in tables the game loads from the disc. A table is only touched while it is really there:
 * everything in it has to be the disc's own value or ours. Switching off puts back what the player's disc says, so a
 * saved state made with a switch on is no trouble either. Names are from bof3-decomp. */
#include "bof3_where.h"
#include "bof3_ap.h"
#include "bof3_lifetime.h"
#include "bof3_masters.h"
#include "bof3_memory.h"
#include "bof3_warp.h"
#include "bof3_options.h"
#include "bof3_rando.h"
#include "cpu_state.h"
#include "func_override.h"
#include "mod_disc_read_session.h"
#include "mod_plugins.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>
#include <iterator>
#include <string>
#include <vector>

namespace {

struct LevelRow { uint8_t who, level; uint16_t exp; uint8_t hp, ap, power, defence, agility, wisdom; };
struct SkillRow { uint8_t who, level, first, second, fresh; };
struct SpellRow { uint8_t id, cost, power; };
struct Place { uint8_t area, at; };
struct Field { uint8_t offset, bytes; uint16_t value; };
struct EnemyRow { Place places[6]; Field fields[15]; };
struct GroupRow { uint8_t area, at, bytes[9]; int option; };
enum { ZENNY = 0x10, EXP = 0x12, HP = 0x20, AP = 0x22, POWER = 0x24, DEFENCE = 0x26, AGILITY = 0x28, WISDOM = 0x2A };

enum Option { LEVELS, MAGIC, BREATH, SWORDS, LEARNING, SKILLS, QUIET, RARE, LATE, DROPS, BOSSES, MASTERS, FAIRIES, SHOP, OPTIONS,
    SEED, SEED_FOR };                                               /* the randomizer: always, or only in place of `was` */
const char *const kOptions[OPTIONS] = {"definitive.levels", "definitive.magic", "definitive.breath", "definitive.swords",
    "definitive.learning", "definitive.skills", "definitive.quiet", "definitive.rare", "definitive.late",
    "definitive.drops", "definitive.bosses", "definitive.masters", "definitive.fairies", "definitive.shop"};
bool s_on[OPTIONS];

#include "bof3_definitive.inc"

constexpr uint32_t kGameMode = us(0x80143B90), kArea = us(0x80143F00), kFrameCount = us(0x80143E6C);

/* --- tables ------------------------------------------------------------------------------------------------------ */

struct Change { uint32_t at; uint8_t was, now; int option; };       /* one byte; `was` is the disc's, or what SEED_FOR replaces */
struct Table {
    uint32_t start = 0, size = 0;                                   /* what has to be there, byte for byte */
    std::vector<uint8_t> disc;
    std::vector<Change> changes;
};

/* Part `slot` of one of the game's archives: sixteen bytes of heading, then size and address of every part; the parts
 * follow from 0x800 on, each at the start of a sector. */
bool archive_part(const std::string &path, uint32_t slot, std::vector<uint8_t> &out, uint32_t &load) {
    const PSXRecompV4::ModDiscReadSession one_file;                 /* both reads from the same open disc */
    std::vector<uint8_t> head(0x800);
    uint32_t lba = 0, size = 0;
    if (!psx_mod_disc_file_extent(path.c_str(), &lba, &size) || size < 0x800 ||
        !psx_mod_read_disc_file_span(path.c_str(), lba, head.data(), 0x800)) return false;
    const auto word = [&](uint32_t at) { uint32_t v; std::memcpy(&v, &head[at], 4); return v; };
    if (std::memcmp(&head[8], "MATH_TBL", 8) || slot >= word(0) || slot > 126) return false;
    uint32_t at = 0x800;
    for (uint32_t i = 0; i < slot; ++i) at += (word(16 + 16 * i) + 0x7FF) & ~0x7FFu;
    const uint32_t length = word(16 + 16 * slot), whole = (length + 0x7FF) & ~0x7FFu;
    load = word(20 + 16 * slot);
    if (at > size || length > size - at) return false;
    if (whole <= size - at) {                                       /* only the part itself, sector by sector */
        out.resize(whole);
        if (!length || !psx_mod_read_disc_file_span(path.c_str(), lba + at / 0x800, out.data(), whole)) return false;
        out.resize(length);
        return true;
    }
    std::vector<uint8_t> file(size);                                /* the last part of a file that ends inside a sector */
    if (!psx_mod_read_disc_file(path.c_str(), file.data(), size, &size)) return false;
    out.assign(file.begin() + at, file.begin() + at + length);
    return true;
}

struct Maker {
    std::vector<uint8_t> part;
    uint32_t load = 0;
    Table table;
    void open(uint32_t start, uint32_t size) {
        table = Table{};
        if (start < load || start - load + size > part.size()) return;
        table.start = start;
        table.size = size;
        table.disc.assign(part.begin() + (start - load), part.begin() + (start - load + size));
    }
    void set(uint32_t at, uint32_t value, int bytes, int option) {
        for (int i = 0; i < bytes; ++i, ++at, value >>= 8) {
            if (at < table.start || at - table.start >= table.size) return;
            const uint8_t was = table.disc[at - table.start];
            if (was != (uint8_t)value) table.changes.push_back({at, was, (uint8_t)value, option});
        }
    }
};

/* The game's own tables: always in memory from the title on. */
constexpr uint32_t kLevelTable = us(0x801CB8DC), kAbilities = us(0x801CA70C), kWeapons = us(0x801C90DC), kShops = us(0x801CA28C);
constexpr uint32_t kLevelTableSize = 7 * 99 * 8, kAbilitiesSize = 228 * 20, kWeaponsSize = 82 * 24, kShopsSize = 40 * 23;
constexpr uint32_t kParchShelf = 0x348;                /* two of the things on sale in Parch */
/* And two of a battle's: the effect every ability has, and how hard the abilities of an enemy are to learn. */
constexpr uint32_t kEffects = us(0x800B44F8), kEffectsSize = 0xE0, kOdds = us(0x800B50DC), kOddsSize = 16;
enum { SMOKE = 80, WARP = 111, DOUBLE_BLOW = 119, SCRAMASAX = 6, FLARE_SWORD = 9, ROYAL_SWORD = 24 };

std::vector<Table> s_tables;

/* What the randomizer sells and teaches. A spell is swapped for its partner wherever "Levels" may have moved it to. */
void seed_tables() {
    Table *levels = nullptr, *abilities = nullptr, *shops = nullptr, *other = nullptr;
    for (Table &t : s_tables) (t.start == kLevelTable ? levels : t.start == kAbilities ? abilities : t.start == kShops ? shops : other) = &t;
    std::vector<uint8_t> made;
    if (shops && bof3_rando_table_shops(made = shops->disc))
        for (uint32_t i = 0; i < shops->size; ++i)
            if (made[i] != shops->disc[i]) shops->changes.push_back({shops->start + i, shops->disc[i], made[i], SEED});
    if (levels && abilities && bof3_rando_table_spells(levels->disc, abilities->disc, made)) {
        const std::vector<Change> moved = levels->changes;
        const auto swap = [&](uint32_t at, uint8_t from) {
            const uint32_t row = (at - kLevelTable) / 8, who = row / 99, column = (at - kLevelTable) % 8;
            if (column < 6 || row % 99 == 0 || !from || made[who * 256 + from] == from) return;
            levels->changes.push_back({at, from, made[who * 256 + from], SEED_FOR});
        };
        for (uint32_t i = 0; i < levels->size; ++i) swap(kLevelTable + i, levels->disc[i]);
        for (const Change &c : moved) swap(c.at, c.now);
    }
}

void make_tables() {
    Maker m;
    if (archive_part("BIN/ETC/GAME.EMI", 0, m.part, m.load)) {
        m.open(kLevelTable, kLevelTableSize);
        for (const LevelRow &r : kLevels) {
            const uint32_t at = kLevelTable + (r.who * 99u + r.level) * 8;
            m.set(at, r.exp, 2, LEVELS);
            m.set(at + 2, r.hp, 1, LEVELS);
            m.set(at + 3, r.ap, 1, LEVELS);
            m.set(at + 4, (uint32_t)(r.power << 4 | r.defence), 1, LEVELS);
            m.set(at + 5, (uint32_t)(r.agility << 4 | r.wisdom), 1, LEVELS);
        }
        for (const SkillRow &r : kSkills) {
            const uint32_t at = kLevelTable + (r.who * 99u + r.level) * 8;
            m.set(at + 6, r.first, 1, r.fresh ? SKILLS : LEVELS);
            m.set(at + 7, r.second, 1, r.fresh ? SKILLS : LEVELS);
        }
        s_tables.push_back(m.table);
        m.open(kAbilities, kAbilitiesSize);
        for (const SpellRow &r : kSpells) {
            m.set(kAbilities + r.id * 20u + 14, r.cost, 1, MAGIC);
            m.set(kAbilities + r.id * 20u + 15, r.power, 1, MAGIC);
        }
        const char smoke[13] = "Smoke", warp[13] = "Warp";
        for (uint32_t i = 0; i < 12; ++i) {
            m.set(kAbilities + SMOKE * 20u + i, (uint8_t)smoke[i], 1, SKILLS);
            m.set(kAbilities + WARP * 20u + i, (uint8_t)warp[i], 1, SKILLS);
        }
        m.set(kAbilities + WARP * 20u + 12, 0x19, 1, SKILLS);       /* for use outside a battle, on nobody */
        m.set(kAbilities + SMOKE * 20u + 14, 6, 1, SKILLS);
        s_tables.push_back(m.table);
        m.open(kWeapons, kWeaponsSize);
        m.set(kWeapons + SCRAMASAX * 24 + 18, 13, 1, SWORDS);
        m.set(kWeapons + FLARE_SWORD * 24 + 18, 35, 1, SWORDS);
        m.set(kWeapons + ROYAL_SWORD * 24 + 18, 96, 1, SWORDS);
        m.set(kWeapons + ROYAL_SWORD * 24 + 15, 0, 1, SWORDS);
        m.set(kWeapons + ROYAL_SWORD * 24 + 16, 6, 1, SWORDS);
        s_tables.push_back(m.table);
        m.open(kShops, kShopsSize);
        m.set(kShops + kParchShelf, 0x4D, 1, SHOP);
        m.set(kShops + kParchShelf + 2, 0x24, 1, SHOP);
        s_tables.push_back(m.table);
        seed_tables();
    }
    if (archive_part("BIN/BATTLE/BATTLE.EMI", 15, m.part, m.load)) {
        m.open(kEffects, kEffectsSize);
        static const uint8_t breath[][2] = {{46, 0x7C}, {47, 0x7C}, {120, 0x40}, {121, 0x42}, {122, 0x7C}, {123, 0x7C}, {124, 0x7C}, {125, 0x7C}};
        for (const auto &b : breath) m.set(kEffects + b[0], b[1], 1, BREATH);
        m.set(kEffects + DOUBLE_BLOW, 0x27, 1, SWORDS);
        s_tables.push_back(m.table);
        m.open(kOdds, kOddsSize);
        for (uint32_t i = 0; i < 16; ++i) m.set(kOdds + i, i % 8 + 1, 1, LEARNING);     /* one in so many tries */
        s_tables.push_back(m.table);
    }
}

/* The checks below walk through table and changes side by side. */
void in_order(Table &t) {
    std::stable_sort(t.changes.begin(), t.changes.end(), [](const Change &a, const Change &b) { return a.at < b.at; });
}

/* Is the whole table there, with nothing in it but the disc's values and ours? */
bool present(const Table &t) {
    if (!t.size) return false;
    size_t next = 0;
    for (uint32_t i = 0; i < t.size; ++i) {
        const uint8_t now = psx_mod_read_byte(t.start + i);
        while (next < t.changes.size() && t.changes[next].at < t.start + i) ++next;
        if (now == t.disc[i] || (t.start == kAbilities && i % 20 >= 18)) continue;   /* 18: a line of text, which bof3_descriptions.cpp may change */
        if (t.start == kShops && i % 23 == 0) continue;              /* how many things: the fairies' shop grows */
        bool ours = false;
        for (size_t k = next; k < t.changes.size() && t.changes[k].at == t.start + i; ++k) ours |= now == t.changes[k].now;
        if (!ours) return false;
    }
    return true;
}

/* What every changed byte should be now: put(address, value). */
template <class F> void each(const Table &t, F put) {
    for (size_t i = 0, end; i < t.changes.size(); i = end) {        /* all changes of one byte, the randomizer's last */
        const uint32_t at = t.changes[i].at;
        uint8_t want = t.disc[at - t.start];
        for (end = i; end < t.changes.size() && t.changes[end].at == at; ++end)
            if (const Change &c = t.changes[end]; c.option < OPTIONS && s_on[c.option]) want = c.now;
        const uint8_t before = want;
        for (size_t k = i; k < end; ++k)
            if (const Change &c = t.changes[k]; c.option == SEED || (c.option == SEED_FOR && c.was == before)) want = c.now;
        put(at, want);
    }
}
void put(const Table &t) { each(t, [](uint32_t at, uint8_t want) { if (psx_mod_read_byte(at) != want) psx_mod_write_byte(at, want); }); }

std::vector<uint8_t> as_played(const Table &t) {
    std::vector<uint8_t> all = t.disc;
    each(t, [&](uint32_t at, uint8_t want) { all[at - t.start] = want; });
    return all;
}

/* --- the enemies of a map ---------------------------------------------------------------------------------------- */

constexpr uint32_t kGroupsAt = us(0x800E4000), kEnemies = kGroupsAt + 0x48, kEnemySize = 0x88;

void change_enemies(Maker &m, const EnemyRow *rows, size_t count, int area, int option) {
    for (size_t r = 0; r < count; ++r)
        for (const Place &p : rows[r].places)
            if (p.area == area)
                for (const Field &f : rows[r].fields)
                    if (f.bytes) m.set(kEnemies + p.at * kEnemySize + f.offset, f.value, f.bytes, option);
}

Table s_enemies;
int s_enemies_of = -1;

Table enemies_of(int area) {
    Maker m;
    char path[40];
    static const int first[] = {0, 38, 78, 115, 153};
    int folder = 0;
    while (folder < 4 && area >= first[folder + 1]) ++folder;
    for (int i = 0; i < 5; ++i) {                                   /* the likely folder first */
        std::snprintf(path, sizeof path, "BIN/WORLD%02d/AREA%03d.EMI", (folder + i) % 5, area);
        if (archive_part(path, 10, m.part, m.load)) break;
    }
    if (m.load != kGroupsAt || m.part.size() < 0x48) return Table{};
    m.open(kGroupsAt, (uint32_t)m.part.size());
    change_enemies(m, kEnemyMagic, std::size(kEnemyMagic), area, MAGIC);
    change_enemies(m, kEnemyLate, std::size(kEnemyLate), area, LATE);
    change_enemies(m, kEnemyDrops, std::size(kEnemyDrops), area, DROPS);
    for (const GroupRow &g : kGroups)
        if (g.area == area)
            for (uint32_t i = 0; i < 9; ++i) m.set(kGroupsAt + g.at * 9u + i, g.bytes[i], 1, g.option);
    std::vector<uint8_t> groups(m.table.disc.begin(), m.table.disc.begin() + 0x48);
    if (bof3_rando_map_groups(area, groups.data()))
        for (uint32_t i = 0; i < 0x48; ++i) if (i % 9 != 8 && groups[i] != 0xFF) m.table.changes.push_back({kGroupsAt + i, m.table.disc[i], groups[i], SEED});
    Bof3Thing drops[2];
    for (uint32_t at = 0x48; at + kEnemySize <= m.table.size; at += kEnemySize)
        if (bof3_rando_foe(&m.table.disc[at], drops))
            for (uint32_t i = 0; i < 2; ++i)
                if (drops[i].item) {
                    const uint32_t to = at + 0x2C + 4 * i;
                    m.table.changes.push_back({kGroupsAt + to, m.table.disc[to], drops[i].item, SEED});
                    m.table.changes.push_back({kGroupsAt + to + 1, m.table.disc[to + 1], drops[i].type, SEED});
                }
    in_order(m.table);
    return m.table;
}

/* A fight may mark a drop, so of this table only the names and what we change are compared. */
bool enemies_present() {
    if (s_enemies.changes.empty()) return false;
    for (uint32_t at = 0x48; at + kEnemySize <= s_enemies.size; at += kEnemySize)
        for (uint32_t i = 0; i < 9; ++i)
            if (psx_mod_read_byte(kGroupsAt + at + i) != s_enemies.disc[at + i]) return false;
    for (const Change &c : s_enemies.changes) {
        const uint8_t now = psx_mod_read_byte(c.at);
        bool ours = now == s_enemies.disc[c.at - s_enemies.start];
        for (const Change &other : s_enemies.changes) ours |= other.at == c.at && now == other.now;
        if (!ours) return false;
    }
    return true;
}

/* --- what is not a number ---------------------------------------------------------------------------------------- */

constexpr uint32_t kTurnStart = us(0x801D2FC0), kActive = us(0x80146374), kActionType = us(0x80146375), kAction = us(0x80146380);
constexpr uint32_t kMembers = us(0x80145E90), kMemberSize = 0x140, kWeapon = 0x82, kCost = us(0x80166A10);
enum { MODE_MENU = 3, MODE_BATTLE = 5, ATTACK = 1, ABILITY = 4 };

bool twice(uint32_t member) {
    if (member > 2) return false;
    const int weapon = psx_mod_read_byte(kMembers + member * kMemberSize + kWeapon);
    return weapon == SCRAMASAX || weapon == FLARE_SWORD || weapon == ROYAL_SWORD;
}

/* An attack with one of the three swords becomes the game's own Double Blow, for nothing. */
int turn_start(CPUState *) {
    if (s_on[SWORDS] && psx_mod_read_byte(kGameMode) == MODE_BATTLE && psx_mod_read_byte(kActionType) == ATTACK &&
        psx_mod_read_word(kTurnStart + 4) == code(0x801D2FC0, 1, 0x904262EA) && twice(psx_mod_read_byte(kActive))) {
        psx_mod_write_byte(kActionType, ABILITY);
        psx_mod_write_half(psx_mod_read_word(kAction) + 2, DOUBLE_BLOW);
    }
    return 0;
}

int ability_cost(CPUState *cpu) {                      /* (member or character, ability, from the battle?) */
    if (!s_on[SWORDS] || psx_mod_read_byte(kGameMode) != MODE_BATTLE || !(cpu->gpr[6] & 0xFF) ||
        (cpu->gpr[5] & 0xFF) != DOUBLE_BLOW || !twice(cpu->gpr[4] & 0xFF))
        return 0;
    cpu->gpr[2] = 0;
    return 1;
}

/* Smoke is on the disc under the name "Noting", with a price but nothing behind it. */
constexpr uint32_t kNoEffect = us(0x801E7C70), kCanStart = us(0x801B3EB0), kEncounterSteps = us(0x80143F22), kPlaySound = us(0x8015DF18);
constexpr int kSmokeSteps = 128;
enum { BUNYANS_WOODS = 3, BUNYANS_HOUSE = 12, MOMOS_TOWER_BASE = 40, MOMOS_TOWER_YARD = 42 };
const Bof3Kept s_smoke{Bof3Kept::SMOKE};              /* steps left without a battle */

int no_effect(CPUState *cpu) {
    if (!s_on[SKILLS] || psx_mod_read_word(kNoEffect) != code(0x801E7C70, 0, 0x03E00008) || psx_mod_read_word(kNoEffect + 4) != code(0x801E7C70, 1, 0x24020004)) return 0;
    s_smoke = kSmokeSteps;
    cpu->gpr[2] = 1;
    return 1;
}

}  // namespace

bool bof3_definitive_quiet(CPUState *cpu) {            /* no battle at this step? From bof3_comfort.cpp, at every step */
    const int area = psx_mod_read_half(kArea);
    const bool quiet = s_on[QUIET] && (area == BUNYANS_WOODS || area == BUNYANS_HOUSE || area == MOMOS_TOWER_BASE || area == MOMOS_TOWER_YARD);
    if (!quiet && !s_smoke) return false;
    if (s_smoke) {
        s_smoke = s_smoke - 1;
        if (!s_smoke) psx_mod_call_guest(cpu, kPlaySound, kCanStart, 0x10C, 0, 0, 0);
    }
    psx_mod_write_half(kEncounterSteps, 0);
    return true;
}

namespace {

/* D'Lonzo asks for ten kinds of weapon in place of fifteen, and Meryleep no longer for the thing from the fairies. */
constexpr uint32_t kCount = us(0x8016628C), kCountHeld = us(0x80166438), kMeryleepAsks = us(0x801F2E04), kDLonzoAsks = us(0x801F38E4);
enum { SCRAMASAX_WOODS = 91, CAFE = 68 };

int item_count(CPUState *cpu) {
    if (!s_on[MASTERS] || cpu->gpr[31] != kMeryleepAsks || psx_mod_read_half(kArea) != SCRAMASAX_WOODS || (cpu->gpr[5] & 0xFF) != 0x57) return 0;
    cpu->gpr[2] = 1;
    return 1;
}

int item_count_held(CPUState *cpu) {
    if (!s_on[MASTERS] || cpu->gpr[31] != kDLonzoAsks || psx_mod_read_half(kArea) != CAFE) return 0;
    func_override_call_original(cpu);
    const uint32_t have = cpu->gpr[2] & 0xFF;
    if (have >= 10 && have < 15) cpu->gpr[2] = 15;
    return 1;
}

/* Weaken and its like: the hit is rolled against the psionic resistance, and most bosses have the highest. A miss on an
 * enemy gets a second try at even odds. The hack's own text promises this; its version 1.5 doesn't have it. */
constexpr uint32_t kRollHit = us(0x800A3A10), kStatChanges = us(0x800A403C), kStatChangesEnd = us(0x800A41F0), kRand = us(0x8017E3D4);

int roll_hit(CPUState *cpu) {                          /* returns whether it missed */
    const uint32_t from = cpu->gpr[31], active = cpu->gpr[4] & 0xFF, target = cpu->gpr[5] & 0xFF;
    if (!s_on[BOSSES] || from < kStatChanges || from >= kStatChangesEnd || active > 2 || target < 3) return 0;
    func_override_call_original(cpu);
    if (cpu->gpr[2] & 0xFF) cpu->gpr[2] = psx_mod_call_guest(cpu, kRand, kRollHit, 0, 0, 0, 0) & 1;
    return 1;
}

/* Warp: on the world map Nina goes to any town the party has been to since the grown-up Rei is back. The hack does the
 * same, and keeps the towns in the same bits at the end of the save. */
struct Town { uint16_t area, facing; uint32_t x, y; const char *name; };
constexpr Town kTowns[] = {                            /* where one comes in from the world map, in 1/65536 of a cell */
    {1, 7, 0x330000, 0x278000, "Dauna Mine"},   {0, 5, 0x158000, 0x020000, "McNeil Village"}, {37, 1, 0x218000, 0x420000, "Wyndia"},
    {50, 7, 0x2F0000, 0x268000, "Genmel"},      {21, 5, 0x298000, 0x0A0000, "Syn City"},      {57, 1, 0x280000, 0x520000, "Rhapala"},
    {74, 7, 0x340000, 0x148000, "Urkan Tapa"},  {58, 1, 0x1D8000, 0x340000, "Junk Town"},     {155, 3, 0x030000, 0x308000, "Kombinat"},
    {143, 7, 0x3B0000, 0x208000, "Dragnier"},   {147, 7, 0x3B0000, 0x228000, "Caer Xhan"}};
constexpr int kTownCount = (int)std::size(kTowns), kPage = 4;
constexpr uint32_t kBeenTo = us(0x80145984), kRiseOfRei = 0x80000000;
constexpr uint32_t kCharacters = us(0x80144968), kCharacterSize = 0xA4, kLevelOf = 6, kJoinedOf = 7, kSkillsOf = 0x5C, kApOf = 0x16, kExpOf = 8;
constexpr uint32_t kUse = us(0x801E7D20), kAddAbility = us(0x801651DC), kAreaFlags = us(0x80143F02), kRequest = us(0x80143BB0);
constexpr uint32_t kMessageRequest = us(0x801490A8), kMessageScript = us(0x801490AC), kMessageCursor = us(0x801490B0), kMessageStep = us(0x801490A1);
constexpr uint32_t kMessagePhase = us(0x801490B8), kMessageChoice = us(0x801490C7), kChoicePanel = us(0x80148357);
constexpr uint32_t kMessageOpen = us(0x80150304), kAnswer = us(0x8015136C), kHoldParty = us(0x8015C088), kFreeParty = us(0x8015C058);
constexpr uint32_t kPressed = us(0x80145AA8), TRIANGLE = 0x10, kStory = us(0x80144E88);
constexpr uint32_t kGoTo = us(0x8019FA28), kUpdateField = us(0x80197378), kEntryKind = us(0x80143F1E), kFade = 0x1F800001;
enum { RYU, NINA, GARR, TEEPO, REI, WERETIGER = 64, NOT_USED = 4, USED = 1 };

struct Fresh { uint8_t who, level, ability; };
constexpr Fresh kFresh[] = {{RYU, 12, SMOKE}, {GARR, 18, 18}, {NINA, 14, WARP}};

uint32_t character(int who) { return kCharacters + kCharacterSize * (uint32_t)who; }
uint32_t find_skill(int who, uint8_t ability) {
    for (uint32_t i = 0; i < 40; ++i)
        if (psx_mod_read_byte(character(who) + kSkillsOf + i) == ability) return character(who) + kSkillsOf + i;
    return 0;
}
bool on_world_map() { return (psx_mod_read_byte(kAreaFlags) & 0x21) == 1; }

enum { DESERT_OF_DEATH = 189 };
enum { NOTHING, CAST, ASKING };
enum { NOWHERE = -1, NEXT_PAGE = -2 };                 /* choices that are no town */
const Bof3Kept s_warp{Bof3Kept::WARP}, s_page{Bof3Kept::WARP_PAGE}, s_pick{Bof3Kept::WARP_PICK, NOWHERE};
const Bof3Kept s_who{Bof3Kept::WARP_WHO}, s_price{Bof3Kept::WARP_PRICE};     /* who paid for it, and how much */

/* Whether a scene of the story is over; numbers as in bof3-decomp. */
bool over(int scenario, int scene) { return psx_mod_read_byte(kStory + (uint32_t)scenario * 8 + (uint32_t)scene / 8) >> scene % 8 & 1; }

/* The towns one can go to now: those the party has been to, but for the times when the game itself blocks the road. */
std::vector<int> towns() {
    enum { WYNDIA = 2, KOMBINAT = 8 };
    std::vector<int> all;
    const uint32_t been = psx_mod_read_word(kBeenTo);
    const int area = psx_mod_read_half(kArea);
    const bool overseas = area == 151 || area == 152;
    for (int i = 0; i < kTownCount && been & kRiseOfRei; ++i)
        if (been >> i & 1 && (i != WYNDIA || !over(9, 35) || over(9, 33))      /* from Durandal to the great stone nobody gets in */
            && ((i >= KOMBINAT) == overseas || over(13, 15))) all.push_back(i);    /* there is no way back over the sea before that */
    return all;
}

/* The same without the magic, for the option Warp. It works for the children too, from the fight at the gorge until Angel
 * Tower: before that every road closes behind them. By then the story has led them through these towns. */
std::vector<int> towns_for_all() {
    enum { WYNDIA = 2, GENMEL, RHAPALA = 5, URKAN_TAPA };
    if (psx_mod_read_word(kBeenTo) & kRiseOfRei) return towns();
    std::vector<int> all;
    if (!over(6, 1) || over(8, 0)) return all;
    if (over(6, 3)) all.push_back(WYNDIA);
    all.push_back(GENMEL);
    if (over(6, 12)) all.push_back(RHAPALA);
    if (over(7, 4)) all.push_back(URKAN_TAPA);
    return all;
}
int s_go = NOWHERE;                                    /* chosen in the settings menu, for the next step on the world map */

std::vector<int> choices() {                           /* what the box offers now */
    const std::vector<int> all = towns();
    const size_t from = std::min<size_t>(all.size(), s_page * kPage), to = std::min<size_t>(all.size(), from + kPage);
    std::vector<int> shown(all.begin() + from, all.begin() + to);
    if ((int)all.size() > kPage) shown.push_back(NEXT_PAGE);
    shown.push_back(NOWHERE);
    return shown;
}

int use_ability(CPUState *cpu) {                       /* (who, on whom, ability, in battle?) from the camp menu */
    if (!s_on[SKILLS] || (cpu->gpr[6] & 0xFF) != WARP) return 0;
    const uint32_t ap = character(cpu->gpr[4] & 0xFF) + kApOf;
    const uint32_t cost = psx_mod_read_byte(kAbilities + WARP * 20u + 14), have = psx_mod_read_half(ap);
    cpu->gpr[2] = NOT_USED;
    if (s_warp != NOTHING || have < cost || !on_world_map() || towns().empty()) return 1;
    psx_mod_write_half(ap, (uint16_t)(have - cost));
    s_who = cpu->gpr[4] & 0xFF;
    s_price = cost;
    s_warp = CAST;
    s_page = 0;
    cpu->gpr[2] = USED;
    return 1;
}

/* The game's own box with choices. Its script is letters, with a few signs: 1 a new line, 0x14 the choices. */
void ask(CPUState *cpu) {
    const uint32_t text = bof3_memory(MEMORY_WARP);
    if (!text) { s_warp = NOTHING; return; }
    if (s_page * kPage >= (int)towns().size()) s_page = 0;
    const std::vector<int> shown = choices();
    std::string s = "Where do you want\1to warp\\\x14\1\x0c";
    s += (char)(0x10 | shown.size());
    for (const int t : shown) (s += t == NEXT_PAGE ? "More" : t == NOWHERE ? "Cancel" : kTowns[t].name) += '\0';
    for (size_t i = 0; i < s.size(); ++i) psx_mod_write_byte(text + (uint32_t)i, s[i] == ' ' ? 0xFF : (uint8_t)s[i]);
    psx_mod_call_guest(cpu, kHoldParty, kUpdateField, 0, 0, 0, 0);
    psx_mod_write_word(kMessageScript, text);
    psx_mod_write_word(kMessageCursor, text);
    psx_mod_write_half(kMessageRequest, 0);
    psx_mod_call_guest(cpu, kMessageOpen, kUpdateField, 0, 0, 0, 0);
    psx_mod_write_byte(kRequest, 2);
    s_pick = NOWHERE;
    s_warp = ASKING;
}

int answer(CPUState *cpu) {                            /* what follows a choice in the box: ours belongs to no map */
    if (s_warp != ASKING) return 0;
    const int at = (int8_t)psx_mod_read_byte(kMessageChoice);
    const std::vector<int> shown = choices();
    s_pick = at >= 0 && at < (int)shown.size() ? shown[at] : NOWHERE;
    psx_mod_write_half(kMessageRequest, 0xFFFF);
    psx_mod_write_byte(kChoicePanel, 3);
    psx_mod_write_byte(kMessageStep, 7);
    psx_mod_write_byte(kMessagePhase, 0);
    cpu->gpr[2] = 0;
    return 1;
}

void go_to(CPUState *cpu, const Town &t) {
    psx_mod_write_byte(kFade, 0);
    psx_mod_call_guest(cpu, kGoTo, kUpdateField, t.area, t.x, t.y, t.facing);
    psx_mod_write_byte(kEntryKind, 0);
}

void warp(CPUState *cpu) {
    const uint8_t request = psx_mod_read_byte(kRequest);
    if (s_warp == CAST) {
        if (!on_world_map()) s_warp = NOTHING;
        else if (!request) ask(cpu);
    } else if (s_warp == ASKING && request != 2) {
        if (s_pick == NEXT_PAGE) {
            s_page = s_page + 1;
            ask(cpu);
            return;
        }
        s_warp = NOTHING;
        psx_mod_call_guest(cpu, kFreeParty, kUpdateField, 0, 0, 0, 0);
        if (s_pick < 0) {                              /* not going after all: the price back */
            const uint32_t ap = character(s_who) + kApOf;
            psx_mod_write_half(ap, (uint16_t)(psx_mod_read_half(ap) + s_price));
            return;
        }
        go_to(cpu, kTowns[s_pick]);
    }
}

/* Which towns the party has been to, and the new skills for whoever is past their level already. */
void learn(CPUState *cpu) {
    uint32_t been = psx_mod_read_word(kBeenTo);
    const bool grown = find_skill(REI, WERETIGER) != 0;
    const uint32_t before = been;
    if (grown && !(been & kRiseOfRei)) been = kRiseOfRei;
    const int area = psx_mod_read_half(kArea);
    if (been & kRiseOfRei && !(psx_mod_read_byte(kAreaFlags) & 1))
        for (int i = 0; i < kTownCount; ++i)
            if (kTowns[i].area == area) been |= 1u << i;
    /* A save from before this was counted: the scenes of the story say where the grown-up party has been for sure. */
    struct Scene { int scenario, scene; };
    constexpr Scene kSeen[kTownCount] = {{8, 7}, {8, 10}, {9, 47}, {13, 15}, {8, 17}, {10, 18}, {13, 15}, {10, 9}, {13, 2}, {13, 17}, {14, 53}};
    if (been & kRiseOfRei)
        for (int i = 0; i < kTownCount; ++i)
            if (over(kSeen[i].scenario, kSeen[i].scene)) been |= 1u << i;
    if (been != before) psx_mod_write_word(kBeenTo, been);
    for (const Fresh &f : kFresh) {
        const uint32_t at = character(f.who);
        const bool due = s_on[SKILLS] && psx_mod_read_byte(at + kLevelOf) >= f.level && (f.ability != WARP || been & kRiseOfRei);
        const uint32_t has = find_skill(f.who, f.ability);
        if (due && !has) psx_mod_call_guest(cpu, kAddAbility, kUpdateField, f.ability, (uint32_t)f.who, 0, 0);
        else if (!s_on[SKILLS] && has && (f.ability == SMOKE || f.ability == WARP)) {       /* nobody has these without it */
            uint32_t i = has;
            for (const uint32_t end = has + 9 - (has - character(f.who) - kSkillsOf) % 10; i < end; ++i)
                psx_mod_write_byte(i, psx_mod_read_byte(i + 1));
            psx_mod_write_byte(i, 0);
        }
    }
}

/* A character has the experience of all levels together, so after a switch of the table, or with a save from before it,
 * it is far off for the level. Then the level stays, and how far it is to the next one. */
uint32_t s_reach[2][7][100];                           /* what a level starts at: on the disc and ours */

void make_reach(const Table &levels) {
    std::vector<uint8_t> ours = levels.disc;
    for (const Change &c : levels.changes) ours[c.at - levels.start] = c.now;
    for (int set = 0; set < 2; ++set)
        for (uint32_t who = 0; who < 7; ++who)
            for (uint32_t level = 1, sum = 0; level < 99; ++level) {
                const uint8_t *row = &(set ? ours : levels.disc)[(who * 99 + level) * 8];
                s_reach[set][who][level + 1] = sum += row[0] | row[1] << 8;
            }
}

void keep_levels() {
    if (!s_reach[0][0][2]) return;
    for (uint32_t who = 0; who < 7; ++who) {
        const uint32_t at = kCharacters + who * kCharacterSize, level = psx_mod_read_byte(at + kLevelOf), exp = psx_mod_read_word(at + kExpOf);
        if (level < 1 || level > 98) continue;
        const uint32_t *now = &s_reach[s_on[LEVELS]][who][level], *before = &s_reach[!s_on[LEVELS]][who][level];
        if ((exp >= now[0] && exp < now[1]) || exp < before[0] || exp >= before[1]) continue;
        psx_mod_write_word(at + kExpOf, now[0] + (uint32_t)((uint64_t)(exp - before[0]) * (now[1] - now[0]) / (before[1] - before[0])));
    }
}

/* The fairies count half minutes; with this they count tenths of those. */
constexpr uint32_t kFairyClocks[] = {us(0x80145557), us(0x8014555B)};

}  // namespace

void bof3_definitive_field(CPUState *cpu) {            /* from bof3_masters.cpp: every step while walking around */
    static unsigned steps = 0;
    if (++steps % 32 == 0) learn(cpu);
    if (s_warp != NOTHING) warp(cpu);
    if (s_go == NOWHERE) return;
    const std::vector<int> open = towns_for_all();
    const int to = s_go;
    s_go = NOWHERE;
    if (bof3_warp_ready() && std::find(open.begin(), open.end(), to) != open.end()) {
        bof3_timer_jump();                             /* no record with it */
        go_to(cpu, kTowns[to]);
    }
}

bool bof3_warp_on() { return bof3_option_index("comfort.warp") == 1; }
bool bof3_warp_ready() { return bof3_masters_ready() && s_warp == NOTHING && on_world_map() && psx_mod_read_half(kArea) != DESERT_OF_DEATH && !psx_mod_read_byte(kRequest); }
std::vector<Bof3Town> bof3_warp_towns() {
    std::vector<Bof3Town> all;
    for (const int i : towns_for_all()) all.push_back({i, kTowns[i].name});
    return all;
}
void bof3_warp_go(int town) { s_go = town; }

/* From bof3_minigames.cpp, right after the buttons are read: once Warp is cast, the menu closes by itself. */
void bof3_definitive_buttons() {
    static unsigned steps = 0;
    if (s_warp == CAST && psx_mod_read_half(kGameMode) == MODE_MENU && ++steps % 8 == 0)
        psx_mod_write_half(kPressed, psx_mod_read_half(kPressed) | TRIANGLE);
}

bool bof3_definitive_skills() { return s_on[SKILLS]; }

namespace {
bool read_choices() {
    const bool all = bof3_option_index("definitive.all") == 1;
    bool any = false;
    for (int i = 0; i < OPTIONS; ++i) any |= s_on[i] = all || bof3_option_index(kOptions[i]) == 1;
    return any;
}
}  // namespace

void bof3_definitive_step() {
    static unsigned seen = ~0u, steps = 0;
    static uint32_t was = ~0u, count = 0;
    static bool any = false;
    const uint32_t place = (uint32_t)psx_mod_read_half(kGameMode) << 16 | psx_mod_read_half(kArea);
    const uint32_t now = psx_mod_read_word(kFrameCount);
    ++steps;
    const bool news = seen != bof3_options_generation || place != was || (now != count && now != count + 1);      /* the last: a saved state, or rewind */
    count = now;
    if (seen != bof3_options_generation) {
        seen = bof3_options_generation;
        any = read_choices() || bof3_rando_on() || bof3_ap_on();
        if (!s_on[SKILLS]) s_smoke = 0;
    }
    was = place;
    const uint32_t mode = place >> 16;
    if (s_on[FAIRIES] && mode >= 2 && mode <= 6)
        for (const uint32_t clock : kFairyClocks) {
            const int left = (int8_t)psx_mod_read_byte(clock);
            if (left > 3) psx_mod_write_byte(clock, 3);
        }
    if (!news && (!any || steps % 16)) return;                      /* with nothing on, only to undo what an older save brought along */
    static bool made = false;
    if (!made) {
        if (mode < 2 || mode > 6) return;                           /* the disc is mounted and the game runs */
        made = true;
        make_tables();
        for (Table &t : s_tables) in_order(t);
        if (!s_tables.empty() && s_tables[0].size) make_reach(s_tables[0]);
    }
    for (const Table &t : s_tables)
        if (present(t)) put(t);
    if (mode == 2 || mode == 3) keep_levels();
    const int area = (int)(place & 0xFFFF);
    if (mode >= 2 && mode <= 6 && area < 200) {
        if (area != s_enemies_of) { s_enemies = enemies_of(area); s_enemies_of = area; }
        if (enemies_present()) put(s_enemies);
    }
}

/* For the Field Guide (bof3_learn.cpp): the groups and enemies of any map as this game has them, and how hard a skill is to learn. */
std::vector<uint8_t> bof3_enemies_of(int area) { read_choices(); return as_played(enemies_of(area)); }
int bof3_learn_odds(int difficulty, bool peco) {
    read_choices();
    for (const Table &t : s_tables)
        if (t.start == kOdds && t.size) return as_played(t)[(size_t)(difficulty & 7) + 8 * peco];
    return 0;
}

namespace {
struct Register {
    Register() {
        func_override_add("bof3.definitive.turn", kTurnStart, turn_start, FO_CREDIT_SELF);
        func_override_add("bof3.definitive.cost", kCost, ability_cost, FO_CREDIT_SELF);
        func_override_add("bof3.definitive.smoke", kNoEffect, no_effect, FO_CREDIT_SELF);
        func_override_add("bof3.definitive.stat_down", kRollHit, roll_hit, FO_CREDIT_SELF);
        func_override_add("bof3.definitive.use", kUse, use_ability, FO_CREDIT_SELF);
        func_override_add("bof3.definitive.answer", kAnswer, answer, FO_CREDIT_SELF);
        func_override_add("bof3.definitive.count", kCount, item_count, FO_CREDIT_SELF);
        func_override_add("bof3.definitive.held", kCountHeld, item_count_held, FO_CREDIT_SELF);
    }
} s_register;
}  // namespace
