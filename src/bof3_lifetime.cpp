/* Lifetime numbers (docs/STATS.md). They only watch the game.
 *
 * The numbers of a save live in bytes of the save that the game never uses, so they follow the save wherever it goes:
 * other slots, save states and rewinding keep them right by themselves. The numbers of everything ever played are in
 * stats.json beside the game. Addresses and names are from bof3-decomp. */
#include "bof3_where.h"
#include "bof3_lifetime.h"
#include "bof3_ap.h"
#include "bof3_map.h"
#include "bof3_options.h"
#include "cpu_state.h"
#include "func_override.h"
#include "mod_plugins.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <random>
#include <sstream>

namespace {

constexpr uint32_t kGameMode = us(0x80143B90), kArea = us(0x80143F00), kBlanks = us(0x801856C4);
constexpr uint32_t kSave = us(0x801448D8), kFree = kSave + 0x38, kStory = kSave + 0x5B0, kClock = kSave + 0x6E8;
constexpr uint32_t kNumber = us(0x801462EA), kOutcome = us(0x80146324), kResult = kOutcome + 4, kReward = kOutcome + 8;
constexpr uint32_t kMembers = us(0x80145E90), kMemberSize = 0x140, kPartySize = us(0x80146254), kHp = 0x94, kMaxHp = 0x9C;
constexpr uint32_t kEnemies = us(0x801EB630), kEnemySize = 0x118, kEnemyNumber = 0x7C, kEnemyName = 0x74;
constexpr uint32_t kCatchRecord = us(0x801DB554), kCatchMode = us(0x80143FC8) + 4 * 0x74 + 1;
constexpr uint32_t kMark = 0x31544C42;                  /* "BLT1" */
enum { TITLE = 0, LOAD = 1, FIELD = 2, BATTLE = 5, FISHING = 8 };

/* What is counted. The first nine are kept with the save too; `at` and `bytes`: where in its free bytes. */
enum Number { WON, FLED, LOST, BOSSES, KILLS, HIT, TAKEN, FALLEN, FISH, STEPS, EXP, FRAMES, KEPT, ZENNY = KEPT, CHESTS, SPOTS, NUMBERS };
struct Kept { uint8_t at, bytes; };
constexpr Kept kKept[KEPT] = {{4, 2}, {6, 2}, {8, 2}, {10, 2}, {12, 4}, {16, 2}, {18, 2}, {20, 2}, {22, 2}, {24, 4}, {28, 4}, {32, 4}};
constexpr const char *kKeys[NUMBERS] = {"battles_won", "battles_fled", "battles_lost", "bosses_won", "enemies_defeated", "biggest_hit", "biggest_hit_taken",
                                        "knock_outs", "fish_caught", "steps", "experience", "frames", "zenny", "chests", "hiding_places"};
constexpr uint32_t kOwnCounters[] = {kSave + 0x758, kSave + 0x75C, kSave + 0x760};   /* the game counts these itself */

struct Watch {                                         /* an option, read again only after a change */
    const char *id;
    int value = 0;
    unsigned seen = ~0u;
    int now() {
        if (seen != bof3_options_generation) { seen = bof3_options_generation; value = bof3_option_index(id); }
        return value;
    }
};

std::mutex s_lock;
uint64_t s_all[NUMBERS];
uint32_t s_kills[256];
char s_names[256][12];
bool s_read = false, s_changed = false;

Watch s_stats{"game.stats"};

/* --- the file ----------------------------------------------------------------------------------------------------- */
void read_file() {
    if (s_read) return;
    s_read = true;
    std::ifstream in(std::filesystem::u8path(std::string(bof3_folder()) + "stats.json"));
    std::string line;
    while (std::getline(in, line)) {
        const auto a = line.find('"'), b = line.find("\": ");
        if (a == std::string::npos || b == std::string::npos) continue;
        const std::string key = line.substr(a + 1, b - a - 1);
        const uint64_t value = std::strtoull(line.c_str() + b + 3, nullptr, 10);
        for (int i = 0; i < NUMBERS; ++i) if (key == kKeys[i]) s_all[i] = value;
        if (key.rfind("enemy ", 0) == 0 && key.size() > 9) {
            const int n = (int)std::strtol(key.substr(6, 2).c_str(), nullptr, 16) & 255;
            s_kills[n] = (uint32_t)value;
            std::snprintf(s_names[n], sizeof s_names[n], "%s", key.c_str() + 9);
        }
    }
}
void write_file() {
    if (!s_changed) return;
    s_changed = false;
    std::ostringstream out;
    out << "{\n";
    for (int i = 0; i < NUMBERS; ++i) out << "  \"" << kKeys[i] << "\": " << s_all[i] << (i + 1 < NUMBERS || std::any_of(s_kills, s_kills + 256, [](uint32_t k) { return k; }) ? ",\n" : "\n");
    int left = (int)std::count_if(s_kills, s_kills + 256, [](uint32_t k) { return k != 0; });
    for (int i = 0; i < 256; ++i) {
        char number[4];
        std::snprintf(number, sizeof number, "%02X", i);
        if (s_kills[i]) out << "  \"enemy " << number << ' ' << s_names[i] << "\": " << s_kills[i] << (--left ? ",\n" : "\n");
    }
    out << "}\n";
    bof3_write_file("stats.json", out.str());
}

/* --- counting ------------------------------------------------------------------------------------------------------ */
uint32_t kept(int n) {
    if (psx_mod_read_word(kFree) != kMark) return 0;
    return kKept[n].bytes == 2 ? psx_mod_read_half(kFree + kKept[n].at) : psx_mod_read_word(kFree + kKept[n].at);
}
void take_room() {
    if (psx_mod_read_word(kFree) == kMark) return;
    psx_mod_write_word(kFree, kMark);
    for (uint32_t i = 4; i < 0x38; i += 4) psx_mod_write_word(kFree + i, 0);
}
void keep(int n, uint64_t value) {
    take_room();
    if (kKept[n].bytes == 2) psx_mod_write_half(kFree + kKept[n].at, (uint16_t)std::min<uint64_t>(value, 0xFFFF));
    else psx_mod_write_word(kFree + kKept[n].at, (uint32_t)std::min<uint64_t>(value, 0xFFFFFFFFu));
}
void add(int n, uint32_t by) {
    if (!s_stats.now() || !by) return;
    s_all[n] += by; s_changed = true;
    if (n < KEPT) keep(n, (uint64_t)kept(n) + by);
}
void most(int n, uint32_t value) {
    if (!s_stats.now()) return;
    if (value > s_all[n]) { s_all[n] = value; s_changed = true; }
    if (value > kept(n)) keep(n, value);
}

struct Fighter { bool here = false; int number = 0; uint32_t hp = 0, max = 0; };
struct Fight {
    bool on = false;
    Fighter enemy[5], friends[3];
    bool fresh = false;
    uint8_t result = 0;
    uint32_t reward = 0;
    int number = 0;                                     /* 0: met by chance, else one of the fights of the story */
} s_fight;

void fight_step() {
    if (const int number = psx_mod_read_byte(kNumber)) s_fight.number = number;      /* the last fight clears it before its end */
    const uint8_t result = psx_mod_read_byte(kResult) & 3;
    if (!result) s_fight.fresh = true;                  /* until then it is how the last one ended */
    else if (s_fight.fresh) { s_fight.result = result; s_fight.reward = std::max(s_fight.reward, psx_mod_read_word(kReward)); }
    for (uint32_t i = 0; i < 5; ++i) {
        const uint32_t at = kEnemies + i * kEnemySize;
        Fighter &f = s_fight.enemy[i], now;
        now.here = psx_mod_read_byte(at) != 0;
        now.number = psx_mod_read_byte(at + kEnemyNumber);
        now.hp = psx_mod_read_half(at + kHp);
        now.max = psx_mod_read_half(at + kMaxHp);
        if (now.here && now.hp) {
            char *name = s_names[now.number];
            for (uint32_t k = 0; k < 8; ++k) { const char c = (char)psx_mod_read_byte(at + kEnemyName + k); name[k] = c == '>' ? '.' : c >= ' ' && c < 127 && c != '"' && c != '\\' ? c : 0; }
            name[8] = 0;
        }
        if (now.here && f.here && now.number == f.number && now.max == f.max && now.hp < f.hp) {
            most(HIT, f.hp - now.hp);
            if (!now.hp) { add(KILLS, 1); if (s_stats.now()) ++s_kills[now.number]; }
        }
        f = now;
    }
    for (uint32_t i = 0; i < 3; ++i) {
        const uint32_t at = kMembers + i * kMemberSize;
        Fighter &f = s_fight.friends[i], now;
        now.here = i < psx_mod_read_byte(kPartySize);
        now.hp = psx_mod_read_half(at + kHp);
        now.max = psx_mod_read_half(at + kMaxHp);
        if (now.here && f.here && now.max == f.max && now.hp < f.hp) {      /* another maximum: a dragon, or a dragon no more */
            most(TAKEN, f.hp - now.hp);
            if (!now.hp) add(FALLEN, 1);
        }
        f = now;
    }
}
void fight_over() {
    const bool won = s_fight.result & 2, lost = !won && s_fight.result & 1;
    add(won ? WON : lost ? LOST : FLED, 1);
    if (won) add(EXP, s_fight.reward);
    if (won && s_fight.number) {
        add(BOSSES, 1);
        char event[16];
        std::snprintf(event, sizeof event, "boss:%d", s_fight.number);
        bof3_timer_event(event);
    }
    s_fight = Fight{};
    write_file();
}

bool s_playing = false;
uint32_t s_blanks = 0, s_own[3], s_x = 0, s_y = 0, s_since = 0;
int s_map = -1;
uint8_t s_story[20 * 8];

void look_again() {                                     /* another moment of the game: nothing in between happened */
    s_fight = Fight{};
    s_map = -1;
    for (int i = 0; i < 3; ++i) s_own[i] = psx_mod_read_word(kOwnCounters[i]);
    for (uint32_t i = 0; i < sizeof s_story; ++i) s_story[i] = psx_mod_read_byte(kStory + i);
    s_x = psx_mod_read_word(kMembers + 0x34) >> 16; s_y = psx_mod_read_word(kMembers + 0x38) >> 16;
}

int caught(CPUState *) {
    if (psx_mod_read_byte(kGameMode) == FISHING && psx_mod_read_byte(kCatchMode) == 4) { std::lock_guard<std::mutex> lock(s_lock); add(FISH, 1); }
    return 0;
}

struct Register { Register() { func_override_add("bof3.game.stats", kCatchRecord, caught, FO_CREDIT_SELF); } } s_register;

int test(const char *, char *reply, int cap) {
    std::lock_guard<std::mutex> lock(s_lock);
    std::ostringstream out;
    for (int i = 0; i < NUMBERS; ++i) out << kKeys[i] << ' ' << (i < KEPT ? kept(i) : psx_mod_read_word(kOwnCounters[i - KEPT])) << ' ' << s_all[i] << ", ";
    std::snprintf(reply, (size_t)cap, "%s%s", out.str().c_str(), bof3_timer_state().c_str());
    return 1;
}
[[maybe_unused]] const int s_command = psx_mod_register_command("bof3.stats", test);

std::string amount(int n, uint64_t v) {
    char text[32];
    if (n == FRAMES) { const unsigned long long minutes = v / 3600; std::snprintf(text, sizeof text, "%lluh %02llum", minutes / 60, minutes % 60); return text; }
    std::string s = std::to_string(v);
    for (int i = (int)s.size() - 3; i > 0; i -= 3) s.insert((size_t)i, ",");
    return s;
}

} // namespace

bool bof3_write_file(const std::string &name, const std::string &text) {
    namespace fs = std::filesystem;
    const fs::path path = fs::u8path(std::string(bof3_folder()) + name), next = fs::u8path(std::string(bof3_folder()) + name + ".new");
    std::error_code e;
    fs::create_directories(path.parent_path(), e);
    { std::ofstream file(next, std::ios::binary); file << text; if (!file.good()) return false; }
    if (fs::exists(path, e)) { const fs::path old = fs::u8path(std::string(bof3_folder()) + name + ".bak"); fs::remove(old, e); fs::rename(path, old, e); }
    fs::rename(next, path, e);
    return !e;
}

void bof3_lifetime_step() {
    bof3_timer_apply();
    if (!s_stats.now() && !bof3_timer_on()) { s_playing = false; return; }
    const uint8_t mode = psx_mod_read_byte(kGameMode);
    const uint32_t blanks = psx_mod_read_word(kBlanks), passed = blanks - s_blanks;
    s_blanks = blanks;
    std::lock_guard<std::mutex> lock(s_lock);
    read_file();
    if (mode == TITLE || (mode == LOAD && !s_playing)) { s_playing = false; return; }
    if (!s_playing) {
        if (mode != FIELD && mode != BATTLE) return;
        s_playing = true;
        look_again();
        const uint32_t clock = psx_mod_read_word(kClock);               /* hours, minutes, seconds, thirtieths */
        bof3_timer_started(!(clock & 0xFFFF) && (clock >> 16 & 255) < 5);
        return;
    }
    if (passed > 900) { look_again(); bof3_timer_jump(); return; }      /* the console's own count went back, or far ahead */
    if (passed) {
        add(FRAMES, passed);
        static uint32_t s_slower = 0;                      /* the page and the file count sixtieths of a second */
        if (bof3_pictures_50() && (s_slower += passed) >= 5) { add(FRAMES, s_slower / 5); s_slower %= 5; }
        bof3_timer_frames(passed);
        s_since += passed;
        if (s_since > 3600) { s_since = 0; write_file(); }
    }
    if (mode == BATTLE) { s_fight.on = true; fight_step(); return; }
    if (s_fight.on) fight_over();
    for (int i = 0; i < 3; ++i) {
        const uint32_t now = psx_mod_read_word(kOwnCounters[i]);
        if (now > s_own[i] && s_stats.now()) { s_all[KEPT + i] += now - s_own[i]; s_changed = true; }
        s_own[i] = now;
    }
    char event[16];
    for (uint32_t i = 0; i < sizeof s_story; ++i) {
        const uint8_t now = psx_mod_read_byte(kStory + i);
        for (int b = 0; b < 8; ++b)
            if ((now & ~s_story[i]) >> b & 1) { std::snprintf(event, sizeof event, "flag:%u.%u", i / 8, i % 8 * 8 + (unsigned)b); bof3_timer_event(event); }
        s_story[i] = now;
    }
    if (mode != FIELD) return;
    const int map = psx_mod_read_half(kArea);
    const uint32_t x = psx_mod_read_word(kMembers + 0x34) >> 16, y = psx_mod_read_word(kMembers + 0x38) >> 16;
    if (map != s_map) { s_map = map; std::snprintf(event, sizeof event, "map:%d", map); bof3_timer_event(event); }
    else if (x != s_x || y != s_y) add(STEPS, 1);
    s_x = x; s_y = y;
}

uint32_t bof3_playthrough(bool begin) {
    constexpr uint32_t kGame = kFree + 36;                 /* behind the numbers */
    const uint32_t game = psx_mod_read_word(kFree) == kMark ? psx_mod_read_word(kGame) : 0;
    if (game || !begin) return game;
    take_room();
    const uint32_t made = std::random_device()() | 1;
    psx_mod_write_word(kGame, made);
    return made;
}

void bof3_lifetime_close() { bof3_timer_close(); std::lock_guard<std::mutex> lock(s_lock); write_file(); }
bool bof3_stats_page_on() { return s_stats.now() || bof3_timer_on(); }

std::vector<Bof3GuideRow> bof3_stats_rows(int list) {
    if (list == 2) return bof3_timer_rows();
    std::vector<Bof3GuideRow> rows;
    const auto row = [&](const std::string &label, const std::string &value, const std::string &help) -> Bof3GuideRow & {
        rows.push_back({label, value, help}); return rows.back();
    };
    if (list == 0 && bof3_timer_on()) row("This run", bof3_timer_state(), "The splits of the run, with the best run beside them.").open = 2;
    if (!s_stats.now()) return rows;
    std::lock_guard<std::mutex> lock(s_lock);
    read_file();
    if (list == 1) {
        std::vector<int> order;
        for (int i = 0; i < 256; ++i) if (s_kills[i]) order.push_back(i);
        std::sort(order.begin(), order.end(), [](int a, int b) { return s_kills[a] != s_kills[b] ? s_kills[a] > s_kills[b] : a < b; });
        for (const int i : order) row(s_names[i], amount(KILLS, s_kills[i]), "");
        return rows;
    }
    Bof3GuideRow &head = row("", "all play", "");
    head.middle = "this save"; head.live = false;
    static const struct { int n; const char *label, *help; } kRows[] = {
        {FRAMES, "Time played", ""}, {WON, "Battles won", ""}, {BOSSES, "  of them bosses", "The fights that belong to the story."}, {FLED, "Battles escaped", ""},
        {LOST, "Battles lost", "Some fights of the story cannot be won. They count here too."}, {KILLS, "Enemies defeated", "Which ones, the most often defeated first."},
        {HIT, "Biggest hit", "The most one enemy lost at once."}, {TAKEN, "Biggest hit taken", ""}, {FALLEN, "Knock-outs", ""},
        {EXP, "Experience won", ""}, {ZENNY, "Zenny earned", ""}, {STEPS, "Steps", ""}, {SPOTS, "Chests and bags taken", ""}, {CHESTS, "Cupboards and drawers emptied", "And crates and other things you search, with something in them."},
        {FISH, "Fish caught", ""}};
    for (const auto &k : kRows) {
        Bof3GuideRow &r = row(k.label, amount(k.n, s_all[k.n]), k.help);
        r.middle = !s_playing ? "-" : amount(k.n, k.n < KEPT ? kept(k.n) : psx_mod_read_word(kOwnCounters[k.n - KEPT]));
        if (k.n == KILLS) r.open = 1;
    }
    return rows;
}
