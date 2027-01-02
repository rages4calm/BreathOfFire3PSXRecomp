/* Adding items and skills (docs/CHEATS.md). The lists are the game's own tables, so they are in the language of the disc; the
 * Japanese letters are not in our font, so there the names are the American ones. Names are from bof3-decomp.
 *
 * Left out: the things the game itself does not let one sell. Those are the story's (the parts for the ship, the Water Jug,
 * the Faerie Tiara), and one too early would lead it astray. Key items are kept elsewhere and are not offered at all.
 * A skill goes into the Skill Notes and not into the list of what the party has learned: masters and enemies still teach it. */
#include "bof3_give.h"
#include "bof3_options.h"
#include "bof3_where.h"
#include "mod_plugins.h"

#include <iterator>

/* A name of the game in the letters our font has. */
std::string bof3_plain(const uint8_t *letters, int most) {
    std::string s;
    for (int i = 0; i < most && letters[i]; ++i) {
        const uint8_t c = letters[i];
        static constexpr const char *kGerman[] = {"ae", "oe", "ue", "ss"};      /* 0x97 to 0x9A; our font has no such letters */
        if (c >= 0x97 && c <= 0x9A) { s += kGerman[c - 0x97]; continue; }
        static constexpr char kPlain[] = "caaeeeeiiou";      /* 0x9D to 0xA7, the French letters */
        s += c == 0xFF ? ' ' : c == 0x8E ? '\'' : c == 0x3E ? '.' : c == 0x3D ? '-' : c >= 0x9D && c <= 0xA7 ? kPlain[c - 0x9D] : c > 32 && c < 127 ? (char)c : '?';
    }
    while (!s.empty() && s.back() == ' ') s.pop_back();
    return s;
}

namespace {
constexpr uint32_t kSave = us(0x801448D8), kGameMode = us(0x80143B90);
constexpr uint32_t kBag = kSave + 0x774, kBagCounts = kSave + 0x974, kNotes = kSave + 0xB94;    /* four bags, and the Skill Notes */
constexpr int kPlaces = 128, kMost = 99, kSkill = 4;

struct Table { uint32_t at, size; int count; const char *button, *one; };
constexpr Table kTables[kGiveKinds] = {
    {us(0x801C8964), kNameBytes + 6, 92, "Add an item", "item"},
    {us(0x801C90DC), kNameBytes + 12, 83, "Add a weapon", "weapon"},
    {us(0x801C98A4), kNameBytes + 10, 68, "Add armor", "armor"},
    {us(0x801C9E7C), kNameBytes + 8, 52, "Add an accessory", "accessory"},
    {us(0x801CA70C), kNameBytes + 8, 228, "Add a skill to the Skill Notes", "skill"},
};
constexpr uint32_t kAbilityFlags = kNameBytes + 5;
constexpr uint8_t EXAMINABLE = 2;                       /* one can learn it by watching */
constexpr uint8_t kFromMasters[] = {62, 63};            /* the two that only masters teach */
constexpr uint8_t kNoSkill[] = {25, 147, 214};          /* empty places in the table, called "Noting" */

#ifdef BOF3_JAPAN
struct Name { uint8_t kind, number; const char *text; };
constexpr Name kEnglish[] = {
#include "bof3_give_names.inc"
};
#endif

uint8_t r8(uint32_t at) { return psx_mod_read_byte(at); }

std::string name_of(int kind, int number) {
#ifdef BOF3_JAPAN
    for (const Name &n : kEnglish) if (n.kind == kind && n.number == number) return n.text;
    return "";
#else
    uint8_t letters[kNameBytes];
    for (uint32_t i = 0; i < kNameBytes; ++i) letters[i] = r8(kTables[kind].at + (uint32_t)number * kTables[kind].size + i);
    return bof3_plain(letters, kNameBytes);
#endif
}

bool offered(int kind, int number) {
    if (kind == 0) return !(number >= 78 && number <= 85) && number != 87 && number != 91;
    if (kind != kSkill) return true;
    for (const uint8_t n : kNoSkill) if (n == number) return false;
    for (const uint8_t n : kFromMasters) if (n == number) return true;
    return r8(kTables[kSkill].at + (uint32_t)number * kTables[kSkill].size + kAbilityFlags) & EXAMINABLE;
}

int has(int kind, int number) {
    int n = 0;
    for (uint32_t i = 0; i < kPlaces; ++i) {
        if (kind == kSkill) n += r8(kNotes + i) == number;
        else if (r8(kBag + (uint32_t)kind * kPlaces + i) == number) n += r8(kBagCounts + (uint32_t)kind * kPlaces + i);
    }
    return n;
}
}  // namespace

std::string bof3_skill_name(int number) { return name_of(kSkill, number); }
bool bof3_give_on() { return bof3_option_index("cheats.give") != 0; }
bool bof3_give_ready() { return r8(kGameMode) == 2 && (r8(kSave + 0x90 + 7) & 1); }
const char *bof3_give_label(int kind) { return kTables[kind].button; }

std::vector<Bof3Gift> bof3_gifts(int kind) {
    std::vector<Bof3Gift> all;
    for (int i = 1; i < kTables[kind].count; ++i)
        if (offered(kind, i))
            if (std::string name = name_of(kind, i); !name.empty()) all.push_back({i, name, has(kind, i)});
    return all;
}

/* As Item_Add and Char_AbilityAdd do it. */
std::string bof3_give(int kind, int number) {
    if (kind < 0 || kind >= kGiveKinds || number < 1 || number >= kTables[kind].count || !offered(kind, number)) return "";
    if (!bof3_give_ready()) return "Not now.";
    const std::string name = name_of(kind, number);
    if (kind == kSkill) {
        for (uint32_t i = 0; i < kPlaces; ++i)
            if (!r8(kNotes + i)) {
                psx_mod_write_byte(kNotes + i, (uint8_t)number);
                return name + " is in the Skill Notes now.";
            }
        return "The Skill Notes are full.";
    }
    const uint32_t ids = kBag + (uint32_t)kind * kPlaces, counts = kBagCounts + (uint32_t)kind * kPlaces;
    for (uint32_t i = 0; i < kPlaces; ++i)
        if (r8(ids + i) == number && r8(counts + i)) {
            const int now = r8(counts + i);
            if (now >= kMost) return "No more than 99 of one kind.";
            psx_mod_write_byte(counts + i, (uint8_t)(now + 1));
            return name + ": you have " + std::to_string(now + 1) + " now.";
        }
    for (uint32_t i = 0; i < kPlaces; ++i)
        if (!r8(ids + i) || !r8(counts + i)) {
            psx_mod_write_byte(ids + i, (uint8_t)number);
            psx_mod_write_byte(counts + i, 1);
            return name + " is in your bag now.";
        }
    return "The bag is full.";
}
