/* Archipelago, the game's side. The protocol and the socket are bof3_ap_net.c, on a thread of its own.
 *
 * PLACES. Location id = BASE + kind << 12 + number: 1 chest and 2 hiding place (the bit the save keeps for it), 3 dragon gene
 *   that lies somewhere, 4 story item (kKeys). A place shows the name of what lies there and gives nothing: the server sends
 *   every item, ours too. Found places are read from the save's own bits twice a second.
 * ITEMS. BASE + kind << 8 + item (0 item, 1 weapon, 2 armour, 3 accessory), $400 + money / 40, $500 + gene, $600 + story item.
 *   They go into the bag one at a time while the player can walk. A full bag waits.
 * STORY ITEMS. They open the story, and the gates behind them only ask "is it in the bag?" (docs/ARCHIPELAGO.md). One that
 *   arrives before the game itself has come to the point where it hands it over waits until then.
 * WHAT THE SAVE KNOWS. The last 112 bytes of the save block are never used by the game. How many items were taken and which
 *   story items wait stand there, so they are right after any load; an older save gets back what came after it. */
#include "bof3_where.h"
#include "bof3_ap.h"
#include "bof3_ap_net.h"
#include "bof3_options.h"
#include "bof3_port.h"
#include "bof3_rando.h"
#include "cpu_state.h"
#include "func_override.h"
#include "host_osd.h"
#include "mod_plugins.h"

#include <cctype>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <random>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <wincrypt.h>
#endif

namespace {
constexpr const char *kApGame = "Breath of Fire III";
constexpr int64_t BASE = 0x0B3F0000;                    /* tools/apworld/bof3/__init__.py has the same */
enum Kind { CHEST = 1, HIDDEN = 2, GENE = 3, KEY = 4 };
enum { MONEY = 0x400, GENES = 0x500, KEYS = 0x600 };

constexpr uint32_t kSave = us(0x801448D8), kGameMode = us(0x80143B90), kArea = us(0x80143F00), kClock = kSave + 0x0C, kRequest = us(0x80143BB0), kGame0 = us(0x80145E90);
constexpr uint32_t kHiddenFlags = kSave + 0x6EC, kChestFlags = kSave + 0x72C, kZenny = kSave + 0x678, kVital = kSave + 0xB74, kFoundGenes = kSave + 0xC70;
constexpr uint32_t kName = us(0x801490D8);                  /* g_TextVariables[0]: the name in "You found ..." */
constexpr uint32_t kChest = us(0x801B2FC8), kSearch = us(0x801B3768);           /* Actor_LeaderExamineChest, Area_SearchGive */
constexpr uint32_t kItemAdd = us(0x801650B4), kVitalAdd = us(0x80166180), kMessage = us(0x80150284);
constexpr uint32_t kGivePassport = us(0x801F2F0C);          /* Area_GivePassport, while map 39 is in memory */
constexpr uint32_t kUpdateParty = us(0x801DECE0), kResult = us(0x80146328), kGameOver = us(0x801EEC40);
constexpr uint32_t kFrame6 = us(0x801F7298), kTrigger9 = us(0x801FC91C), kPassportCheck = us(0x801F2CE4), kChapter = us(0x80146870), kSceneFlags = us(0x8014686C), kRequestArea = us(0x8019FA28);
constexpr uint32_t kUpdateField = us(0x80197378), kGeneFound = us(0x801A83DC);
constexpr uint8_t BUSY = 2;                             /* a message is up */
constexpr int kLastFight = 55;                          /* Myria */
constexpr uint32_t kFight = us(0x801462EA), kLastWon = kSave + 0x5B0 + 15 * 8 + 2;      /* story flag 15.19 in bit 3 */

/* In the order of the story. `when` follows "It waits until". */
struct Key { uint8_t id, item; const char *name, *when; };
constexpr Key kKeys[] = {
    {1, 4, "Passport", "Wyndia Castle would give it to you"},
    {2, 5, "Guild Letter", "the guild of Rhapala would give it to you"},
    {3, 4, "New Passport", "Wyndia Castle would give it to you"},
    {4, 10, "Sea Charts", "the people of Parch would give them to you"},
};
constexpr int kCount = (int)std::size(kKeys);
constexpr int kNew = 2;                                 /* the New Passport takes the place of the Old Passport (14) */

constexpr uint32_t kBlock = kSave + 0x1040, kIndex = kBlock + 4, kHeld = kBlock + 6, kReached = kBlock + 7, kGiven = kBlock + 8, kRoom = kBlock + 12, kGenesTaken = kBlock + 16;
constexpr uint32_t kMagic = 0x33504142;                 /* "BAP3" */

struct Place { Kind kind; int number; bool sent = false; };
/* bof3_ap_start() fills them before main(): made at first use, because a constructor of this file could still run after it. */
std::vector<Place> &our_places() { static std::vector<Place> places; return places; }
std::string &our_slot() { static std::string slot; return slot; }
const char *s_off = "Off";
bool s_on = false, s_quiet = true, s_goal = false, s_wrong_room = false;
int s_me = 0;                                           /* our slot, also while the connection is lost */
uint32_t s_room = 0;                                    /* the room the save folder is for; 0 while no server has ever answered */
enum { NOWHERE, AT_CHEST, AT_SPOT } s_here = NOWHERE;
int s_death = 0;                                        /* 1: waits for a battle, 2: the party is falling */
std::string s_death_from;

uint8_t r8(uint32_t a) { return psx_mod_read_byte(a); }
uint32_t r32(uint32_t a) { return psx_mod_read_word(a); }
void w8(uint32_t a, uint32_t v) { psx_mod_write_byte(a, (uint8_t)v); }
void w32(uint32_t a, uint32_t v) { psx_mod_write_word(a, v); }
bool bit(uint32_t at, int n) { return r8(at + n / 8) >> (n % 8) & 1; }

void say(int ms, const char *form, ...) {
    char text[400];
    va_list list;
    va_start(list, form);
    std::vsnprintf(text, sizeof text, form, list);
    va_end(list);
    host_osd_push(text, ms);
    std::fprintf(stderr, "[ap] %s\n", text);
}

/* ---- what the save knows */
int taken() { return r8(kIndex) | r8(kIndex + 1) << 8; }

/* A new game has no block yet: it starts at the first item. False when this save belongs to another room. */
bool save_ready() {
    static uint32_t told = 0;
    if (r32(kBlock) != kMagic) {
        for (uint32_t i = 4; i < 32; i += 4) w32(kBlock + i, 0);
        w32(kBlock, kMagic);
    }
    if (!s_room) return true;
    if (!r32(kRoom)) w32(kRoom, s_room);
    if (r32(kRoom) == s_room) return true;
    if (told != r32(kRoom)) say(8000, "Archipelago: this save belongs to another room, so nothing is sent or received");
    told = r32(kRoom);
    return false;
}

/* ---- places and names */
int64_t id_of(const Place &p) { return BASE + ((int64_t)p.kind << 12) + p.number; }
/* Until the room has told its list, every place is its own but the story items. */
bool in_room(Kind kind, int number) {
    const int r = Bof3ApNetLocationInRoom(BASE + ((int64_t)kind << 12) + number);
    return r < 0 ? kind != KEY : r;
}
bool ours(int64_t item) { return item > BASE && item < BASE + 0x1000; }

std::string own_name(int id) {
    if (id >= KEYS) { for (const Key &k : kKeys) if (k.id == id - KEYS) return k.name; return "?"; }
    if (id >= GENES) return std::string(bof3_guide_gene(id - GENES)) + " Gene";
    if (id >= MONEY) return std::to_string((id - MONEY) * 40) + " Zenny";
    return bof3_rando_name({(uint8_t)(id >> 8), (uint8_t)id});
}
std::string item_name(int64_t item, int player) {
    char text[96];
    if (Bof3ApNetItemName(item, player, text, sizeof text)) return text;
    if (ours(item) && Bof3ApNetPlayerGameIs(player, kApGame)) return own_name((int)(item - BASE));
    return "item " + std::to_string(item);
}
std::string player_name(int player) {
    char text[64];
    return Bof3ApNetPlayerName(player, text, sizeof text) ? text : "player " + std::to_string(player);
}

/* The game's window has room for twelve letters: later words lose their vowels, then the first is cut. */
std::string short_name(const std::string &full) {
    constexpr size_t kRoom12 = 12;
    std::string plain;
    for (const char c : full) if (c >= ' ' && c < 127) plain += c;
    if (plain.size() <= kRoom12) return plain;
    std::vector<std::string> words;
    std::string word;
    for (const char c : plain + " ") {
        if (std::isalnum((unsigned char)c)) word += c;
        else if (c != '\'' && !word.empty()) { word[0] = (char)std::toupper((unsigned char)word[0]); words.push_back(word); word.clear(); }
    }
    if (words.empty()) return "Item";
    size_t rest = 0;
    for (size_t i = 1; i < words.size(); ++i) {
        std::string s(1, words[i][0]);
        for (size_t j = 1; j < words[i].size(); ++j) if (!std::strchr("aeiouAEIOU", words[i][j])) s += words[i][j];
        rest += (words[i] = s).size();
    }
    if (words[0].size() + rest > kRoom12) words[0].resize(rest < 8 ? std::min(words[0].size(), kRoom12 - rest) : std::min<size_t>(words[0].size(), 5));
    std::string out;
    for (const auto &w : words) out += w;
    return out.substr(0, kRoom12);
}
void show_name(Kind kind, int number) {
    Bof3ApNetItem it;
    const std::string name = Bof3ApNetScout(BASE + ((int64_t)kind << 12) + number, &it) ? short_name(item_name(it.item, it.player)) : "a thing";
    for (uint32_t i = 0; i < 13; ++i) {
        const char c = i < name.size() ? name[i] : 0;
        w8(kName + i, c == ' ' ? 0xFF : c == '\'' ? 0x8E : (uint8_t)c);
    }
}

/* Both a chest and a hiding place carry their own number as a plain item: nothing goes into the bag. */
int item_add(CPUState *cpu) {
    if (s_here == NOWHERE || cpu->gpr[4] & 0xFF) return 0;
    const Kind kind = s_here == AT_CHEST ? CHEST : HIDDEN;
    const int number = cpu->gpr[5] & 0xFF;
    if (!bof3_ap_place(kind == HIDDEN, number)) return 0;
    show_name(kind, number);
    cpu->gpr[2] = 1;
    return 1;
}
int search(CPUState *cpu) {
    if (!s_on) return 0;
    s_here = AT_SPOT;
    func_override_call_original(cpu);
    s_here = NOWHERE;
    return 1;
}

/* The game hands over a story item: the place is found, and the item comes from the server. Before any server has answered
 * nobody knows whether the room shuffles them: nothing is given now, and release_key() makes it good. */
bool story_gives(int k) {
    if (!s_on || Bof3ApNetLocationInRoom(BASE + (KEY << 12) + kKeys[k].id) == 0 || !save_ready()) return false;
    w8(kReached, r8(kReached) | 1 << k);
    std::fprintf(stderr, "[ap] the story reached the %s\n", kKeys[k].name);
    return true;
}
int vital_add(CPUState *cpu) {
    for (int k = 0; k < kCount; ++k)
        if (k != kNew && kKeys[k].item == (cpu->gpr[4] & 0xFF) && story_gives(k)) { cpu->gpr[2] = 1; return 1; }
    return 0;
}
int give_passport(CPUState *) { return psx_mod_read_half(kArea) == 39 && r32(kGivePassport + 8) == code(0x801F2F0C, 2, 0x3C038014) && story_gives(kNew); }

/* The checkpoint (map 46) asks for a Passport, but the story's own scenes there lead the party past it without looking: in the
 * game one always has it by then. Without one, the code that starts them sees them as played; the guard and everybody else
 * see the truth, so he turns the party back as he always does. */
bool passport() {
    for (int i = 0; i < 32; ++i) if (r8(kVital + i) == 4) return true;
    return false;
}
int checkpoint(CPUState *cpu, int chapter, int from, int done) {
    if (!s_on || !save_ready() || psx_mod_read_half(kArea) != 46 || r8(kChapter) != chapter) return 0;
    const uint32_t flags = r32(kSceneFlags);
    const auto set = [&](int n) { return r8(flags + n / 8) >> n % 8 & 1; };
    if (!set(from) || set(done)) return 0;
    if (passport()) {
        static int still = 0;               /* it came while they stood here: the scene of chapter 6 starts as one comes in */
        const bool stands = chapter == 6 && psx_mod_read_half(kGameMode) == 2 && !r8(kRequest) && !(psx_mod_read_half(kGame0 + 0x3C8) & 0x100);
        still = stands ? still + 1 : 0;
        if (still == 60) psx_mod_call_guest(cpu, kRequestArea, kFrame6, 46, 0xF8000, 0x2B0000, 1);
        return 0;
    }
    w8(flags + done / 8, r8(flags + done / 8) | 1 << done % 8);
    func_override_call_original(cpu);
    w8(flags + done / 8, r8(flags + done / 8) & ~(1 << done % 8));
    return 1;
}
/* Then only guards who wave people through stand there, so the party goes back out to the world map by itself. */
int passport_check(CPUState *cpu) {
    const int x = (int)cpu->gpr[4] >> 16, y = (int)cpu->gpr[5];
    if (!s_on || !save_ready() || psx_mod_read_half(kArea) != 46 || r32(kPassportCheck + 4) != code(0x801F2CE4, 1, 0x3C020021) || y > 0x218000 || x < 14 || x > 16 || passport()) return 0;
    const uint32_t flags = r32(kSceneFlags);
    const auto set = [&](int n) { return r8(flags + n / 8) >> n % 8 & 1; };
    const int chapter = r8(kChapter);
    if (!(chapter == 6 && set(0x0B) && !set(0x3C)) && !(chapter == 9 && set(0x23) && !set(0x24))) return 0;
    say(8000, "The guards let nobody through without a %s", chapter == 6 ? "Passport" : "New Passport");
    psx_mod_call_guest(cpu, kRequestArea, kPassportCheck, 65, 28 << 16, 30 << 16, 5);
    cpu->gpr[2] = 1;
    return 1;
}
int checkpoint6(CPUState *cpu) { return checkpoint(cpu, 6, 0x0B, 0x3C); }
int checkpoint9(CPUState *cpu) { return checkpoint(cpu, 9, 0x23, 0x24); }

/* ---- found places */
bool found(const Place &p) {
    switch (p.kind) {
    case CHEST: return bit(kChestFlags, p.number);
    case HIDDEN: return bit(kHiddenFlags, p.number);
    case GENE: return bit(kGenesTaken, p.number);
    default: return r8(kReached) >> (p.number - 1) & 1;
    }
}
void scan() {
    if (Bof3ApNetLocationInRoom(BASE) < 0) return;      /* the room's list is not there yet */
    for (const Place &p : our_places())
        if (p.sent && !found(p)) {                      /* an older save was loaded */
            for (Place &q : our_places()) q.sent = false;
            s_quiet = true;
            break;
        }
    std::vector<int64_t> ids;
    for (Place &p : our_places()) {
        if (p.sent || !found(p)) continue;
        p.sent = true;
        if (!in_room(p.kind, p.number)) continue;
        ids.push_back(id_of(p));
        Bof3ApNetItem it;
        if (!s_quiet && Bof3ApNetScout(id_of(p), &it) && it.player != s_me)
            say(5000, "Sent %s to %s", item_name(it.item, it.player).c_str(), player_name(it.player).c_str());
    }
    s_quiet = false;
    if (!ids.empty()) Bof3ApNetCheckLocations(ids.data(), (int)ids.size());
}

/* ---- items coming in */
bool walking() {                                        /* or at the wheel of the ship, which is "member" 12 on the two sea maps */
    static int map = -1, still = 0;
    const int here = psx_mod_read_half(kArea), flags = psx_mod_read_half(kGame0 + 0x3C8), walk = psx_mod_read_half(kGame0 + 0x3CA);
    if (psx_mod_read_half(kGameMode) != 2 || r8(kRequest) || walk & 0x1041 || flags & 0x100 || here != map
        || (r8(kGame0 + 1) != 1 && !(r8(kGame0 + 1) == 12 && (here == 104 || here == 121)))) {
        map = here;
        still = 0;
        return false;
    }
    return ++still >= 20;
}
void give_key(int k) {
    int free = -1;
    for (int i = 0; i < 32; ++i) {
        const uint8_t has = r8(kVital + i);
        if (has == kKeys[k].item) return;
        if (k == kNew && has == 14) { free = i; break; }
        if (!has && free < 0) free = i;
    }
    if (k == kNew) for (int i = 0; i < 32; ++i) if (r8(kVital + i) == 14) free = i;
    if (free >= 0) w8(kVital + free, kKeys[k].item);
}
bool release_key() {
    for (int k = 0; k < kCount; ++k) {
        const int mark = 1 << k;
        if (!(r8(kReached) & mark) || r8(kGiven) & mark) continue;
        /* reached before any server answered, in a room that leaves the story items alone: the game's own */
        const bool own = Bof3ApNetLocationInRoom(BASE + (KEY << 12) + kKeys[k].id) == 0;
        if (!own && !(r8(kHeld) & mark)) continue;
        w8(kHeld, r8(kHeld) & ~mark);
        w8(kGiven, r8(kGiven) | mark);
        give_key(k);
        if (!own) say(6000, "The %s is in your bag now", kKeys[k].name);
        return true;
    }
    return false;
}
void deliver(CPUState *cpu) {
    static int wait = 0, full = -1;
    if (wait > 0) { --wait; return; }
    if (release_key()) { wait = 10; return; }
    const int index = taken();
    Bof3ApNetItem it;
    if (index >= Bof3ApNetReceivedCount() || !Bof3ApNetReceived(index, &it)) return;
    wait = 10;
    const std::string name = item_name(it.item, s_me);
    const std::string from = it.player == s_me ? "" : " from " + player_name(it.player);
    const int id = ours(it.item) ? (int)(it.item - BASE) : -1;
    if (id > 0 && id < MONEY) {
        if (!(psx_mod_call_guest(cpu, kItemAdd, kUpdateField, id >> 8, id & 0xFF, 1, 0) & 0xFF)) {
            if (full != index) say(8000, "Your bag is full. Make room for %s", name.c_str());
            full = index;
            wait = 60;
            return;
        }
        say(5000, "Got %s%s", name.c_str(), from.c_str());
    } else if (id >= MONEY && id < GENES) {
        w32(kZenny, std::min<uint32_t>(r32(kZenny) + (uint32_t)(id - MONEY) * 40, 9999999));
        say(5000, "Got %s%s", name.c_str(), from.c_str());
    } else if (id >= GENES && id < GENES + kRandoGenes) {
        w32(kFoundGenes, r32(kFoundGenes) | 1u << (id - GENES));
        say(6000, "Got the %s%s", name.c_str(), from.c_str());
    } else {
        int k = 0;
        while (k < kCount && id != KEYS + kKeys[k].id) ++k;
        if (k == kCount) std::fprintf(stderr, "[ap] item %lld is not one of this game's; skipped\n", (long long)it.item);
        else {
            w8(kHeld, r8(kHeld) | 1 << k);
            const bool waits = !(r8(kReached) >> k & 1);
            say(waits ? 9000 : 6000, waits ? "Got the %s%s. It waits until %s" : "Got the %s%s", name.c_str(), from.c_str(), kKeys[k].when);
        }
    }
    w8(kIndex, index + 1);
    w8(kIndex + 1, (index + 1) >> 8);
}

/* ---- DeathLink: the battle is marked as lost, and the game ends it as any lost one once the turn is over, also when the
 * last enemy falls in that turn. Outside battle nobody can fall, so it waits for the next. */
int update_party(CPUState *) {
    static int frames = 0;
    if (!s_on || !s_death) { frames = 0; return 0; }
    if (s_death == 1 && !(r8(kResult) & 3) && ++frames >= 90) s_death = 2;
    if (s_death == 2) w8(kResult, (r8(kResult) & ~2) | 1);
    return 0;
}
/* The screen after a lost battle. A fight the story wants lost goes on without it. */
int game_over(CPUState *) {
    if (!s_on || psx_mod_read_half(kGameMode) != 5 || (r8(kResult) & 3) != 1) return 0;
    if (s_death != 2 && Bof3ApNetDeathLink()) {
        Bof3ApNetSendDeath((our_slot() + "'s party fell in battle").c_str());
        say(5000, "DeathLink sent: your party fell");
    }
    return 0;
}
void deaths() {
    char source[64], cause[160];
    if (Bof3ApNetTakeDeath(source, sizeof source, cause, sizeof cause) && !s_death) {
        s_death = 1;
        s_death_from = source;
        say(7000, "DeathLink from %s%s", source, psx_mod_read_half(kGameMode) == 5 ? ": your party falls at the end of this turn" : ": your party falls in the next battle");
    }
    static int wanted = -1;                             /* switched in the menu */
    if (const int now = bof3_option_index("archipelago.deathlink"); now != wanted) { if (wanted >= 0) Bof3ApNetSetDeathLink(now); wanted = now; }
    if (!Bof3ApNetDeathLink() && s_death == 1) s_death = 0;
}

/* ---- the connection */
void hints() {
    Bof3ApNetHint h;
    char place[128];
    if (!Bof3ApNetTakeHint(&h)) return;
    const std::string item = item_name(h.item.item, h.receiver), who = player_name(h.item.player);
    if (!Bof3ApNetLocationName(h.item.location, h.item.player, place, sizeof place)) std::snprintf(place, sizeof place, "place %lld", (long long)h.item.location);
    if (h.receiver != s_me) say(9000, "Hint: %s's %s is at %s", player_name(h.receiver).c_str(), item.c_str(), place);
    else if (h.item.player == s_me) say(9000, "Hint: your %s is at %s", item.c_str(), place);
    else say(9000, "Hint: your %s is with %s at %s", item.c_str(), who.c_str(), place);
}
uint32_t sum(const std::string &seed) {
    uint32_t h = 2166136261u;
    for (const char c : seed) h = (h ^ (uint8_t)c) * 16777619u;
    return h ? h : 1;
}
std::string refusal(const std::string &why) {
    if (why.find("InvalidPassword") != std::string::npos) return "the password is wrong. The launcher takes a new one";
    if (why.find("InvalidSlot") != std::string::npos) return "nobody in this room is called " + our_slot();
    if (why.find("InvalidGame") != std::string::npos) return our_slot() + " plays another game in this room";
    if (why.find("IncompatibleVersion") != std::string::npos) return "the server is too old or too new for this game";
    return why;
}
void first_room(const std::string &room);
void connection() {
    static int last = -1;
    char text[160], seed[96];
    const int state = Bof3ApNetStatus(text, sizeof text);
    if (state == last) return;
    if (state == kBof3ApNet_Connected) {
        s_me = Bof3ApNetSlot();
        if (Bof3ApNetWaitRoom(0, seed, sizeof seed) && seed[0]) {
            if (!s_room) { s_room = sum(seed); first_room(seed); }     /* started without a server: the game played so far goes to this room */
            s_wrong_room = sum(seed) != s_room;
        }
        if (const int link = Bof3ApNetSlotDeathLink(); link >= 0) { bof3_option_set("archipelago.deathlink", link ? "true" : "false"); Bof3ApNetSetDeathLink(link); }
        say(5000, "Archipelago: connected as %s%s", our_slot().c_str(), Bof3ApNetDeathLink() ? ". DeathLink is on" : "");
        if (s_wrong_room) say(9000, "Archipelago: the server has a new room. Restart the game to play in it");
        s_quiet = true;
        for (Place &p : our_places()) p.sent = false;
    } else if (state == kBof3ApNet_Refused) say(9000, "Archipelago: %s", refusal(text).c_str());
    else if (last == kBof3ApNet_Connected) say(5000, "Archipelago: connection lost, trying again");
    last = state;
}

/* ---- the start. This runs before main(): see bof3_rando_start(). */
std::filesystem::path in_folder(const std::string &name) { return std::filesystem::u8path(std::string(bof3_folder()) + name); }
std::string clean(const std::string &s) {
    std::string out;
    for (const char c : s) out += std::isalnum((unsigned char)c) || c == '-' || c == '_' ? c : '_';
    return out.substr(0, 60);
}
std::string first_line(const std::filesystem::path &path) {
    std::string line;
    std::ifstream in(path);
    std::getline(in, line);
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
    return line;
}
void write_line(const std::filesystem::path &path, const std::string &line) { std::ofstream(path, std::ios::binary) << line << "\n"; }
/* What this slot knows of its rooms: "last", the room it played in last, and "offline", the room that took over the saves made
 * before any server had answered. They stay in the folder they are in, ap/offline-<slot>. */
std::filesystem::path room_note(const char *what) { return in_folder(std::string("saves/ap/") + what + "-" + clean(our_slot()) + ".txt"); }
void first_room(const std::string &room) { write_line(room_note("last"), room); write_line(room_note("offline"), room); }

/* archipelago.key beside bof3.ini, written by the launcher: base64 of what Windows encrypted for this user. Elsewhere there is no such
 * thing, and it is base64 of the text: not readable at a glance, no more. Read once, and wiped after. */
void read_password(char *out, size_t size) {
    static const char k[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string raw, text = first_line(in_folder("archipelago.key"));
    unsigned bits = 0, have = 0;
    out[0] = 0;
    for (const char c : text) {
        const char *at = std::strchr(k, c);
        if (!at) break;
        bits = bits << 6 | (unsigned)(at - k);
        if ((have += 6) >= 8) { have -= 8; raw += (char)(bits >> have & 0xFF); }
    }
#ifdef _WIN32
    DATA_BLOB in = {(DWORD)raw.size(), (BYTE *)raw.data()}, plain = {0, nullptr};
    if (raw.empty()) return;
    if (!CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &plain)) {
        std::fprintf(stderr, "[ap] the stored password cannot be read (saved by another Windows user?)\n");
        return;
    }
    if (plain.cbData < size) { std::memcpy(out, plain.pbData, plain.cbData); out[plain.cbData] = 0; }
    SecureZeroMemory(plain.pbData, plain.cbData);
    LocalFree(plain.pbData);
#else
    std::snprintf(out, size, "%s", raw.c_str());
    if (!raw.empty()) SecureZeroMemory(&raw[0], raw.size());
#endif
}

struct Register {
    Register() {
        func_override_add("bof3.ap.item", kItemAdd, item_add, FO_CREDIT_SELF);
        func_override_add("bof3.ap.search", kSearch, search, FO_CREDIT_SELF);
        func_override_add("bof3.ap.story", kVitalAdd, vital_add, FO_CREDIT_SELF);
        func_override_add("bof3.ap.passport", kGivePassport, give_passport, FO_CREDIT_SELF);
        func_override_add("bof3.ap.deathlink", kUpdateParty, update_party, FO_CREDIT_SELF);
        func_override_add("bof3.ap.checkpoint6", kFrame6, checkpoint6, FO_CREDIT_SELF);
        func_override_add("bof3.ap.checkpoint9", kTrigger9, checkpoint9, FO_CREDIT_SELF);
        func_override_add("bof3.ap.passport_check", kPassportCheck, passport_check, FO_CREDIT_SELF);
        func_override_add("bof3.ap.game_over", kGameOver, game_over, FO_CREDIT_SELF);
    }
} s_register;
/* The goal is winning the last battle. The number of the battle is 0 again before it ends, so it is kept, and the story flag
 * that the game sets for the victory counts too: with it a save from after the ending still tells the room. */
void goal() {
    static bool last = false, fresh = false;
    if (s_goal || s_wrong_room) return;
    bool won = false;
    if (psx_mod_read_half(kGameMode) == 5) {
        if (r8(kFight) == kLastFight && !last) { last = true; fresh = false; }
        const int result = r8(kResult) & 3;
        if (!result) fresh = true;                          /* until then it is how the battle before ended */
        else won = last && fresh && result & 2;
    } else {
        last = false;
        won = r32(kBlock) == kMagic && r8(kLastWon) >> 3 & 1;
    }
    if (!won) return;
    s_goal = true;
    Bof3ApNetGoal();
    say(9000, "Your goal is complete");
}

}  // namespace

bool bof3_ap_on() { return s_on; }
void bof3_ap_off() {
    s_on = false;
    s_off = "Off: the game could not switch to the saves of this room.";
    Bof3ApNetStop();
}

std::string bof3_ap_start() {
    if (bof3_ini_row("archipelago.enabled") != "true") return "";
    our_slot() = bof3_ini_row("archipelago.slot");
    if (our_slot().empty() || bof3_hack_blocks(bof3_option_find("archipelago.enabled"))) { std::fprintf(stderr, "[ap] off: %s\n", our_slot().empty() ? "no slot name" : "not with this hack"); return ""; }
    for (const Bof3Place &p : bof3_rando_places()) our_places().push_back({p.hidden ? HIDDEN : CHEST, p.flag});
    for (int g = 0; g < kRandoGenes; ++g) if (bof3_rando_gene_moves(g)) our_places().push_back({GENE, g});
    for (const Key &k : kKeys) our_places().push_back({KEY, k.id});
    std::vector<int64_t> ids;
    for (const Place &p : our_places()) ids.push_back(id_of(p));

    Bof3ApNetConfig net{};
    std::error_code error;
    std::filesystem::create_directories(in_folder("saves/ap"), error);
    const auto uuid = in_folder("saves/ap/uuid.txt"), last = room_note("last");
    if (first_line(uuid).empty()) {
        std::random_device device;
        std::string made;
        for (int i = 0; i < 32; ++i) made += "0123456789abcdef"[device() & 15];
        write_line(uuid, made);
    }
    std::snprintf(net.uuid, sizeof net.uuid, "%s", first_line(uuid).c_str());
    std::snprintf(net.host, sizeof net.host, "%s", bof3_ini_row("archipelago.server").c_str());
    std::snprintf(net.slot, sizeof net.slot, "%s", our_slot().c_str());
    std::snprintf(net.game, sizeof net.game, "%s", kApGame);
    net.port = 38281;
    net.version[1] = 6; net.version[2] = 8;
    net.deathlink = bof3_ini_row("archipelago.deathlink") == "true";
    read_password(net.password, sizeof net.password);
    Bof3ApNetSetScoutList(ids.data(), (int)ids.size());
    Bof3ApNetStart(&net);
    SecureZeroMemory(net.password, sizeof net.password);

    /* The save folder belongs to the room. Without an answer the last room of this slot goes on. */
    char seed[96] = "";
    std::string room;
    if (Bof3ApNetWaitRoom(5000, seed, sizeof seed) && seed[0]) {
        room = seed;
        if (first_line(last).empty() && std::filesystem::exists(in_folder("saves/ap/offline-" + clean(our_slot())), error)) first_room(room);
        else write_line(last, room);
    } else {
        room = first_line(last);
        std::fprintf(stderr, "[ap] no answer from the server yet: %s\n", room.empty() ? "a room without a name" : "going on with the last room");
    }
    if (!room.empty()) s_room = sum(room);
    s_on = true;
    const bool offline = room.empty() || first_line(room_note("offline")) == room;
    const std::string folder = "ap/" + clean(offline ? "offline" : room) + "-" + clean(our_slot());
    std::fprintf(stderr, "[ap] %d places, saves in %s\n", (int)our_places().size(), folder.c_str());
    return folder;
}

bool bof3_ap_place(bool hidden, int flag) {
    if (!s_on) return false;
    const Kind kind = hidden ? HIDDEN : CHEST;
    for (const Place &p : our_places()) if (p.kind == kind && p.number == flag) return in_room(kind, flag);
    return false;
}
int bof3_ap_open(CPUState *cpu) {
    s_here = AT_CHEST;
    func_override_call_original(cpu);
    s_here = NOWHERE;
    return 1;
}

/* The game writes the gene down and says its name; then the gene is taken back and the name of what lies there shown. */
int bof3_ap_gene_found(CPUState *cpu) {
    const int gene = r8(kSave + 0x15);
    if (r8(kSave + 0x14) || r8(kRequest) == BUSY || !bof3_rando_gene_moves(gene) || !in_room(GENE, gene) || !save_ready()) return 0;
    const uint32_t had = r32(kFoundGenes);
    func_override_call_original(cpu);
    w32(kFoundGenes, had);
    w32(kGenesTaken, r32(kGenesTaken) | 1u << gene);
    show_name(GENE, gene);
    psx_mod_call_guest(cpu, kMessage, kGeneFound, 2, 0, 0, 0);
    return 1;
}
int bof3_ap_is_gene_found(int gene) {
    return s_on && bof3_rando_gene_moves(gene) && in_room(GENE, gene) ? r32(kBlock) == kMagic && r32(kGenesTaken) >> gene & 1 : -1;
}

void bof3_ap_step() {
    if (!s_on) return;
    connection();
    hints();
    deaths();
    goal();
    const int mode = psx_mod_read_half(kGameMode);
    if (mode != 5 && s_death == 2) s_death = 0;
    if (!mode && r32(kBlock) == kMagic && !r32(kClock)) {       /* a new game, not a loaded one: not with the last one's numbers */
        w32(kBlock, 0);
        s_quiet = true;
        for (Place &p : our_places()) p.sent = false;
    }
}
void bof3_ap_field(CPUState *cpu) {
    static int wait = 0;
    if (!s_on || s_wrong_room || !walking() || !save_ready()) return;
    if (++wait % 15 == 0) scan();
    deliver(cpu);
}
std::vector<Bof3GuideRow> bof3_ap_rows() {
    std::vector<Bof3GuideRow> rows;
    char text[160];
    std::snprintf(text, sizeof text, "%s", s_off);
    if (s_on && Bof3ApNetStatus(text, sizeof text) == kBof3ApNet_Refused) std::snprintf(text, sizeof text, "%s", refusal(text).c_str());
    rows.push_back({"Now", text, "Server and slot name are set in the launcher."});
    if (s_on) {
        int places = 0, all = 0;
        for (const Place &p : our_places()) if (in_room(p.kind, p.number)) { ++all; places += found(p); }
        const int came = Bof3ApNetReceivedCount();
        rows.push_back({"Items taken", std::to_string(std::min(taken(), came)) + " of " + std::to_string(came), "They come one at a time while you can walk or sail."});
        rows.push_back({"Places searched", std::to_string(places) + " of " + std::to_string(all), "Chests, bags, cupboards, dragon genes and story items."});
    }
    return rows;
}
