/* What there is to find on the map the party stands on: chests, sacks, cupboards, dragon genes and a few things only the story
 * puts there. It reads the lists the game itself makes the map from, for all rooms of the map at once, so that it is right after
 * a save state was loaded too. The records and tests are the game's own, named by bof3-decomp (Area_RunSetupStream). */
#include "bof3_where.h"
#include "bof3_ap.h"
#include "bof3_map.h"
#include "bof3_rando.h"
#include "mod_plugins.h"

#include <algorithm>
#include <cstdio>
#include <string>

namespace {

constexpr uint32_t kMaps = us(0x8017F974), kStream = 0x00, kRuns = 0x2C, kLastRun = 0x31;      /* g_AreaLoads[] */
constexpr uint32_t kArea = us(0x80143F00), kWorldMap = us(0x80143F02), kScenario = us(0x80146870), kActors = us(0x80146888), kLeader = us(0x80145E90);
constexpr uint32_t kSave = us(0x801448D8), kStory = kSave + 0x5B0, kSpotFlags = kSave + 0x6EC, kChestFlags = kSave + 0x72C, kKeyItems = kSave + 0xB74, kGenes = kSave + 0xC70;
constexpr int kEvents = 0x500, kKeyItem = 0x700;       /* the numbers of story bits: 20 rows of 64, then those of events; behind them, whether a key item is in the bag */
constexpr int kGeneSprite = 0x279;

int byte(uint32_t at) { return psx_mod_read_byte(at); }
bool bit(uint32_t at, int n) { return byte(at + (uint32_t)n / 8) >> (n % 8) & 1; }
uint32_t pointer(uint32_t at) { const uint32_t p = psx_mod_read_word(at); return p >> 24 == 0x80 ? p : 0; }

/* Lying about at some point of the story, and in neither of the game's two lists: where, the picture it is made of, what it
 * looks like, and the bit that says it was taken. It is only believed where the map puts that picture on that cell. */
struct Extra { uint8_t area, x, y; uint16_t sprite; Bof3Kind kind; uint16_t flag; };
constexpr uint16_t story(int scenario, int n) { return (uint16_t)(scenario * 64 + n); }
constexpr Extra kExtras[] = {
    {62, 25, 27, 720, BOF3_OTHER, kEvents + 104},      /* the Flower Jewel */
    {94, 49, 30, 75, BOF3_CHEST, story(6, 34)}, {94, 51, 30, 75, BOF3_CHEST, story(6, 35)}, {94, 49, 30, 75, BOF3_CHEST, story(7, 34)}, {94, 51, 30, 75, BOF3_CHEST, story(7, 35)},      /* the gear for Beyd */
    {145, 10, 99, 79, BOF3_BAG, kKeyItem + 11}, {170, 36, 44, 258, BOF3_CHEST, kEvents + 121},
    /* the parts of the ship */
    {75, 20, 19, 490, BOF3_OTHER, story(10, 32)}, {75, 41, 54, 490, BOF3_OTHER, story(10, 33)}, {75, 34, 34, 490, BOF3_OTHER, story(10, 34)}, {75, 42, 18, 490, BOF3_OTHER, story(10, 35)},
    {75, 23, 53, 490, BOF3_OTHER, story(10, 36)}, {86, 22, 11, 490, BOF3_OTHER, story(10, 37)}, {86, 52, 30, 490, BOF3_OTHER, story(10, 38)}, {86, 55, 20, 490, BOF3_OTHER, story(10, 39)},
    {86, 41, 33, 490, BOF3_OTHER, story(10, 40)}, {86, 31, 21, 490, BOF3_OTHER, story(10, 41)}, {86, 17, 22, 490, BOF3_OTHER, story(10, 42)}, {86, 22, 30, 490, BOF3_OTHER, story(10, 43)},
    {86, 25, 21, 490, BOF3_OTHER, story(10, 44)}, {86, 29, 25, 490, BOF3_OTHER, story(10, 45)}, {86, 38, 28, 490, BOF3_OTHER, story(10, 46)}, {86, 46, 5, 490, BOF3_OTHER, story(10, 47)},
};
constexpr int kIdCardArea = 135, kIdCardX = 3, kIdCardY = 154, kIdCard = kKeyItem + 6;      /* in a slot of the Black Ship: a thing to examine */

/* Who was made from a record for a chest or a sack (9) with this flag and is still there. In the clearings one sack lies about
 * at each visit, another one at another place every time: it has no bit, and its record does not say where. */
uint32_t standing(int flag) {
    for (uint32_t a = kActors, i = 0; i < 32; ++i, a += 0x98)
        if (byte(a) & 1 && byte(a + 6) == 9 && byte(a + 5) == flag) return a;
    return 0;
}

enum Test { SCENARIO, AREA, SCENE, VARIABLE, STATE = 7, ROOM, QUIET, LEADER = 11, EVENT, KEY_ITEM, UP_TO, PARTY, GENE };

struct Reader {
    /* One test on the way to a record: whether it holds, and which bit it asks for. */
    struct Asked { bool holds; int about; };
    int area, scenario = byte(kScenario);
    std::vector<Asked> asked;
    std::vector<Bof3Spot> &found;
    uint32_t at = 0;
    int left = 20000;                                  /* no list is that long: what is not one ends here */

    Reader(int area, std::vector<Bof3Spot> &found) : area(area), found(found) {}

    /* Which room the party is in changes from one door to the next, and the rest of such things from one second to the next:
     * those count as fulfilled, `about` -2. A gene is a gene whether it was taken or not. */
    Asked ask(int test, int n, bool wanted) const {
        const auto say = [&](bool is, int about) { return Asked{is == wanted, about}; };
        switch (test) {
        case SCENARIO: return say(scenario == n, -1);
        case AREA: return say(area == n, -1);
        case SCENE: return say(bit(kStory + 8 * (uint32_t)scenario, n), scenario * 64 + n);
        case EVENT: return say(bit(kStory + kEvents / 8, n), kEvents + n);
        case KEY_ITEM: return say(bof3_thing_taken(BOF3_OTHER, kKeyItem + n), kKeyItem + n);
        case UP_TO: return say(scenario <= n, -1);
        case GENE: return {true, -1000 - n};
        default: return {true, -2};
        }
    }
    bool there(int own = -1) const { return std::all_of(asked.begin(), asked.end(), [&](const Asked &a) { return a.holds || a.about == own; }); }

    void put(int x, int y, int flag, Bof3Kind kind) {
        for (const Bof3Spot &s : found)
            if (s.kind == kind && (flag == kBof3Again ? s.x == x && s.y == y : s.flag == flag)) return;
        found.push_back({x, y, flag, kind});
    }

    void record() {
        static constexpr uint8_t kSize[] = {17, 16, 19, 18, 17, 18, 16, 17, 12, 13, 14, 14, 2, 4, 7};       /* s_ScriptOpcodeLengths */
        const int type = byte(at) >> 4;
        /* or it was there when the map was loaded, and what happened since stands for the next visit (Eden) */
        if (const uint32_t a = type == 9 ? standing(byte(at + 8)) : 0; type == 9 && (a || there())) {
            /* How it starts (bit 0: out of sight) at 11, whether it is gone once taken at 12. A chest stays, open. */
            const int x = byte(at + 5), y = byte(at + 7), flag = byte(at + 8);
            const Bof3Kind kind = byte(at + 11) & 1 ? BOF3_UNSEEN : byte(at + 12) & 1 ? BOF3_BAG : BOF3_CHEST;
            if (flag != kBof3Again) put(x, y, flag, kind);
            else if (a) put(psx_mod_read_half(a + 0x36), psx_mod_read_half(a + 0x3A), flag, kind);
        } else if (type <= 5) {
            const int sprite = byte(at + 1) << 8 | byte(at + 2), x = byte(at + 7), y = byte(at + 9);
            if (sprite == kGeneSprite)
                for (const Asked &a : asked) if (a.about <= -1000 && there()) put(x, y, -1000 - a.about, BOF3_GENE);
            for (const Extra &e : kExtras)
                if (e.area == area && e.sprite == sprite && e.x == x && e.y == y && there(e.flag)) put(x, y, e.flag, e.kind);
        }
        at += kSize[type];
    }

    /* Up to one of the codes that end this piece; says which. 0xFF ends everything. */
    int read(bool cases) {
        while (left-- > 0) {
            const int op = byte(at);
            if (op < 0xF0) record();
            else if (op == 0xF0 || op == 0xF1) {
                const int test = byte(at + 1) & 31, n = byte(at + 2);
                at += 3;
                asked.push_back(ask(test, n, op == 0xF0));
                int end = read(false);
                while (end == 0xFD) { asked.back() = ask(test, n, op != 0xF0); end = read(false); }
                asked.pop_back();
                if (end != 0xFE) return 0xFF;
            } else if (op == 0xF4) {                   /* one of several: the first that fits */
                const int test = byte(at + 1);
                bool before = false;
                at += 2;
                while (byte(at) != 0xF5) {
                    if (byte(at) == 0xF6) {
                        const Asked a = ask(test, byte(at + 1), true);
                        asked.push_back({a.about == -2 || (a.holds && !before), a.about});
                        before = before || (a.holds && a.about != -2);
                        at += 2;
                    } else if (byte(at) == 0xF7) { asked.push_back({!before, -1}); at += 1; }
                    else return 0xFF;
                    const int end = read(true);
                    asked.pop_back();
                    if (end != 0xF8) return 0xFF;
                }
                ++at;
            } else {
                at += op == 0xF9 || (op == 0xF6 && cases) ? 2 : op == 0xFF ? 0 : 1;
                if (op == 0xFF || (cases ? op == 0xF8 : op == 0xFD || op == 0xFE)) return op;
            }
        }
        return 0xFF;
    }
};

} // namespace

bool bof3_thing_taken(Bof3Kind kind, int flag) {
    if (flag == kBof3Again) return kind != BOF3_CUPBOARD && !standing(flag);
    if (kind == BOF3_GENE) {                           /* what the map itself is told: see is_gene_found in bof3_rando.cpp */
        if (const int found = bof3_ap_is_gene_found(flag); found >= 0) return found;
        return bit(kGenes, bof3_rando_gene(flag));
    }
    if (flag >= kKeyItem) {
        for (uint32_t i = 0; i < 32; ++i) if (byte(kKeyItems + i) == flag - kKeyItem) return true;
        return false;
    }
    if (kind == BOF3_OTHER || flag > 0xFF) return bit(kStory, flag);
    return bit(kind == BOF3_CUPBOARD ? kChestFlags : kSpotFlags, flag);
}

std::vector<Bof3Spot> bof3_things() {
    std::vector<Bof3Spot> all;
    const int area = psx_mod_read_half(kArea);
    const uint32_t record = area < 200 && !(byte(kWorldMap) & 1) ? pointer(kMaps + 4 * (uint32_t)area) : 0;
    if (!record) return all;
    if (const uint32_t rows = pointer(record + kRuns))
        for (int i = 0, last = (int8_t)byte(record + kLastRun); i <= last; ++i) {
            const uint32_t at = rows + 8 * (uint32_t)i;
            const int x = byte(at), y = byte(at + 1), flag = byte(at + 4), item = byte(at + 5), kind = byte(at + 6);
            if (area == kIdCardArea && x == kIdCardX && y == kIdCardY) all.push_back({x, y, kIdCard, BOF3_OTHER});
            if (item & 0x80 || !(flag | item | kind)) continue;        /* a text to read, a switch */
            if (std::none_of(all.begin(), all.end(), [&](const Bof3Spot &s) { return s.kind == BOF3_CUPBOARD && s.flag == flag && (flag != kBof3Again || (s.x == x && s.y == y)); }))
                all.push_back({x, y, flag, BOF3_CUPBOARD});
        }
    if (const uint32_t stream = pointer(record + kStream)) {
        Reader reader(area, all);
        reader.at = stream;
        reader.read(false);
    }
    return all;
}

#if !defined(PSX_NO_DEBUG_TOOLS)
/* For tests: "bof3.things" answers with what lies here at this point of the story: x,y,flag,kind,taken. */
static int command(const char *, char *out, int cap) {
    std::string say;
    for (const Bof3Spot &s : bof3_things())
        say += (say.empty() ? "" : " ") + std::to_string(s.x) + "," + std::to_string(s.y) + "," + std::to_string(s.flag) + "," + std::to_string(s.kind) + "," + std::to_string(bof3_thing_taken(s.kind, s.flag));
    std::snprintf(out, (size_t)cap, "%s", say.c_str());
    return 0;
}
[[maybe_unused]] static const int s_command = psx_mod_register_command("bof3.things", command);
#endif
