/* Field Guide. Everything it says is read from the game that is running: story flags, found genes, met masters, caught
 * fish. The hints are our own words for the route tools/robot walks through the whole story. Where things lie comes from
 * the game itself (bof3-decomp names the tables). */
#include "bof3_where.h"
#include "bof3_guide.h"
#include "bof3_map.h"
#include "bof3_ap.h"
#include "bof3_give.h"
#include "bof3_learn.h"
#include "bof3_rando.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <algorithm>
#include <iterator>
#include <map>

#include "bof3_masters.h"
#include "bof3_options.h"
#include "mod_plugins.h"

namespace {

constexpr uint32_t kSave = us(0x801448D8), kFlags = kSave + 0x5B0, kRyuLevel = kSave + 0x90 + 6;
constexpr uint32_t kGenes = kSave + 0xC70, kMet = kSave + 0xC74, kFish = kSave + 0x70C, kBag = kSave + 0x774;
constexpr uint32_t kArea = us(0x80143F00), kFishNames = us(0x801C8D54), kItemSize = kNameBytes + 6, kNameSize = kNameBytes;
constexpr int kFlowerJewel = 89, kDeis = 9, kMeryleep = 16;

enum List { FIRST, GENES, MASTERS, FISH, CLOSING, PLACES = kGuidePlaces, TAUGHT_HERE, SKILLS = kGuideSkills };

struct Step { int16_t flag; bool shy; int16_t map; const char *hint; };
constexpr Step kSteps[] = {
#include "bof3_guide_steps.inc"
};
constexpr int kStepCount = (int)std::size(kSteps);

struct Place { const char *name, *where; };
constexpr Place kGenePlaces[] = {
    {"Flame", "Comes with the story, early on."},
    {"Frost", "Maekyss Gorge: down the slope at the end with the house, right beside it."},
    {"Thunder", "A lonely house by the sea near Rhapala: down the stairs, on the beach behind it."},
    {"Shadow", "Comes with the story, in Dauna Mine."},
    {"Radiance", "The Container Yard. The teleporter at Steel Beach leads there once it works, and so does Caer Xhan later."},
    {"Force", "Under the Plant, once Ryu is grown up: climb on the ventilation duct and walk along it."},
    {"Defender", "Comes with the story, on Mount Boumore."},
    {"Eldritch", "The top of the lighthouse near Rhapala, close to the lamp."},
    {"Miracle", "Mount Zublo: beyond the wide lava field."},
    {"Gross", "The tidal caves: just before the way out at the far end."},
    {"Thorn", "Where the rocket from Momo's tower comes down: at the edge of the field, behind a tree."},
    {"Reverse", "Small woods on the road below the eastern foot of Mount Boumore."},
    {"Mutant", "Steel Beach: at the water, in the farthest corner."},
    {"???", "The master fisherman's hut on the coast beyond Junk Town: behind the hanging cloth."},
    {"Trance", "The big tree across the ocean, near Kombinat: behind the trunk."},
    {"Failure", "The Colony across the ocean: alone in a far corner, outside."},
    {"Fusion", "Comes with the story, in Dauna Mine."},
    {"Infinity", "Comes with the story, in Dragnier."},
};
constexpr Place kMasterPlaces[] = {
    {"Bunyan", "At his house in Cedar Woods, once Ryu travels without Rei and Teepo. He only wants to be asked."},
    {"Mygas", "In his house in the Yraall region, after the beast of Mount Glaus is dealt with. He takes all the zenny you carry: spend it first."},
    {"Yggdrasil", "The big tree by the road near the Plant. Put Peco in front and bring a Wisdom Fruit."},
    {"D'lonzo", "At the coffee shop near Momo's tower. Wants to see 15 different weapons. They must be in the bag, not in someone's hands."},
    {"Fahl", "In Genmel, after the Contest of Champions. Win 30 battles without sleeping in between."},
    {"Durandal", "At the gate out in the hills near Wyndia. He only wants to be asked."},
    {"Giotto", "In his house by the sea near Rhapala. Wants 2000 fishing points. Each kind of fish counts once, with its best size."},
    {"Hondara", "In Urkan Tapa. Learn Durandal's skills first."},
    {"Emitai", "In his house in the hills of Dauna, once Ryu is grown up. Wants 10,000 zenny."},
    {"Deis", "At the shrine by Mount Zublo, after Angel Tower. Be kind when she asks how you like her looks: the wrong answer loses her for good."},
    {"Hachio", "In the kitchen of Wyndia Castle, once Ryu is grown up. Wants Beef Jerky, a Swallow Eye, an Angler and a Martian Squid."},
    {"Bais", "One of the four who play hide and seek in Wyndia. Later: in Dauna Mine, near the giant Chrysm."},
    {"Lang", "One of the four who play hide and seek in Wyndia. Later: in the graveyard under Wyndia, behind a stone."},
    {"Lee", "One of the four who play hide and seek in Wyndia. Later: at the checkpoint near Rhapala, behind the wall."},
    {"Wynn", "One of the four who play hide and seek in Wyndia. Later: at the bottom of Junk Town, behind a building."},
    {"Ladon", "In Dragnier: speak to the wall above the place where you arrive. Wants all 18 dragon genes."},
    {"Meryleep", "At the pond near Wyndia. Wants the Flower Jewel. Peco gets it from the crow's tree near Maekyss Gorge, and there is only one."},
};
/* The 23 kinds, in the order of the catch book. */
constexpr const char *kFishPlaces[] = {
    "By the road from Mount Myrneg to Wyndia, or by Mygas's house in Yraall.",
    "By the farm near McNeil, or by the road between Wyndia and the Dump.",
    "By the farm near McNeil, or by the road south of Maekyss Gorge.",
    "At the second pond near Mygas's house, or near Syn City.",
    "Beyond the thieves' camp near Mount Myrneg, or near Syn City.",
    "Near Ogre Road in Dauna, and nowhere else.",
    "Near Ogre Road in Dauna, or by the road from Mount Myrneg to Wyndia.",
    "Near Ogre Road in Dauna, or by the road from Mount Myrneg to Wyndia.",
    "At the second pond near Mygas's house, or by the road between Wyndia and the Dump.",
    "Near Syn City, and nowhere else.",
    "By the checkpoint near Rhapala, or on the coast across the ocean.",
    "On the coast behind Momo's tower, or by the checkpoint near Rhapala.",
    "On the coast behind Momo's tower, or by the master fisherman's hut.",
    "On the Urkan side of Mount Zublo, or by the checkpoint near Rhapala.",
    "By Steel Beach, or by Giotto's house.",
    "On the Urkan side of Mount Zublo, or on the coast behind Momo's tower.",
    "By the Cliff near the tidal caves, or by Giotto's house.",
    "By the Cliff near the tidal caves, or on the Urkan side of Mount Zublo.",
    "By Steel Beach, or by the Cliff near the tidal caves.",
    "By Steel Beach, or on the coast across the ocean.",
    "On the coast across the ocean, and nowhere else.",
    "By the road south of Maekyss Gorge, and nowhere else.",
    "The merchant with fins. He swims by the farm near McNeil, near Syn City, near Mount Zublo and in some other places. Offer him a coin.",
};

/* Things that are gone later. From one step of the story to another, or for as long as something is true. */
struct Closing { int from, to; const char *name, *why; };
constexpr Closing kClosing[] = {
    {0, 2, "A sword in the mine", "Look at what is left of the first miner you fight. There is a blade."},
    {25, 48, "McNeil Manor", "The manor closes after this night. Look into its cupboards and chests."},
    {48, 52, "What Rei and Teepo wear", "Before you go home to the tree house: take off their gear, and keep Teepo's skills with Skill Ink. Teepo does not come back."},
    {59, 61, "The catacombs of Wyndia", "They close when you leave. Open the chests on the way."},
    {98, 108, "The arena in Genmel", "It closes after the contest. The rooms of the fighters have things in their lockers."},
    {112, 116, "Wyndia Castle at the banquet", "A mouse in the wine cellar gives you cheese, and the queen's room holds a coin. Ask before you leave."},
    {160, 162, "The chest beside the mine cart", "Use the cart as a bridge to the chest before you push it into the wall."},
    {235, 236, "What Gaist leaves behind", "After the fight, look at the ashes before you leave the room."},
    {391, 395, "Three chests in the dream", "Open them while you are there. Nobody comes back to this place."},
};

bool bit(uint32_t at, int n) { return psx_mod_read_byte(at + n / 8) >> (n % 8) & 1; }
bool reached(int i) { return kSteps[i].flag >= 0 && bit(kFlags, kSteps[i].flag); }
bool running() { const int level = psx_mod_read_byte(kRyuLevel); return level > 0 && level < 100; }
bool in_bag(int item) {
    for (uint32_t i = 0; i < 0x80; ++i)
        if (psx_mod_read_byte(kBag + i) == item) return true;
    return false;
}

/* The first step not done yet. A flag far ahead can be set early, so only the next ten are believed. */
int story() {
    int last = -1;
    for (;;) {
        int found = -1;
        for (int i = last + 1; i < kStepCount && i <= last + 10; ++i)
            if ((i == last + 1 || !kSteps[i].shy) && reached(i)) found = i;
        if (found < 0) return last + 1;
        last = found;
    }
}

std::string text(uint32_t at, uint32_t size) {          /* a name out of the game, so it is right in every language */
    std::string s;
    for (uint32_t i = 0; i < size; ++i) {
        const int c = psx_mod_read_byte(at + i);
        if (!c) break;
        if (c == 0xFF) s += ' ';
        else if (c == 0x8E) s += '\'';
        else if (c == '=') s += '-';
        else if (c >= 32 && c <= 126) s += (char)c;
    }
    return s;
}

std::string of(int n, int all) { return std::to_string(n) + " of " + std::to_string(all); }

std::vector<Bof3GuideRow> closing(int at) {
    std::vector<Bof3GuideRow> rows;
    for (const Closing &c : kClosing)
        if (at >= c.from && at <= c.to) rows.push_back({c.name, "now", c.why});
    if (in_bag(kFlowerJewel) && !bit(kMet, kMeryleep))
        rows.push_back({"The Flower Jewel", "keep it", "There is only one, and a master at the pond near Wyndia asks for it. Do not sell it."});
    if (at >= 239 && !bit(kMet, kDeis))
        rows.push_back({"Deis", "be kind", "When she asks how you like her looks, say something nice. The wrong answer loses her as a master for good."});
    return rows;
}

/* Skills that Examine teaches. On the map one is in, a line for each enemy and skill; for the whole game a list of the skills,
 * and each of them opens who uses it. */
std::string odds_of(int skill) { return bof3_skill_learned(skill) ? "learned" : bof3_skill_odds(skill); }
std::string about(const Bof3Teacher &t) {
    std::string s = t.name + " uses it " + t.when + ".";
    const std::string all = bof3_skill_odds(t.skill), peco = bof3_skill_odds(t.skill, true);
    s += all == "always" ? " Examine always teaches it." : " The chance to learn it with Examine is " + all + (peco != all ? ", for Peco " + peco : "") + ".";
    return s + (t.story ? " Only in a fight of the story." : "");
}
std::vector<Bof3GuideRow> taught_here() {
    std::vector<Bof3GuideRow> rows;
    const std::string full = bof3_no_place_for_skills();
    for (const Bof3Teacher &t : bof3_teachers(psx_mod_read_half(kArea))) {
        rows.push_back({bof3_skill_name(t.skill), odds_of(t.skill), about(t) + (bof3_skill_learned(t.skill) || full.empty() ? "" : " " + full)});
        rows.back().middle = t.name;
    }
    std::stable_sort(rows.begin(), rows.end(), [](const Bof3GuideRow &a, const Bof3GuideRow &b) { return a.label < b.label; });
    if (rows.empty()) rows.push_back({"None", "", "No enemy on this map uses a skill that can be learned.", false});
    return rows;
}
std::map<int, std::vector<Bof3Teacher>> by_skill() {   /* each enemy once, where it comes first */
    std::map<int, std::vector<Bof3Teacher>> all;
    for (const Bof3Teacher &t : bof3_all_teachers()) {
        auto &list = all[t.skill];
        const auto same = std::find_if(list.begin(), list.end(), [&](const Bof3Teacher &o) { return o.enemy == t.enemy; });
        if (same == list.end()) list.push_back(t);
        else if (same->story && !t.story) *same = t;
    }
    return all;
}
std::vector<Bof3GuideRow> skills() {
    std::vector<Bof3GuideRow> rows;
    for (const auto &[skill, who] : by_skill()) {
        std::vector<std::string> names;
        for (const Bof3Teacher &t : who) if (std::find(names.begin(), names.end(), t.name) == names.end()) names.push_back(t.name);
        std::string s;
        for (const std::string &n : names) s += (s.empty() ? "" : ", ") + n;
        rows.push_back({bof3_skill_name(skill), odds_of(skill), s + ".", true, kGuideSkill + skill});
    }
    std::stable_sort(rows.begin(), rows.end(), [](const Bof3GuideRow &a, const Bof3GuideRow &b) { return a.label < b.label; });
    return rows;
}
std::vector<Bof3GuideRow> teachers_of(int skill) {
    std::vector<Bof3GuideRow> rows;
    const auto all = by_skill();
    if (const auto found = all.find(skill); found != all.end())
        for (const Bof3Teacher &t : found->second) rows.push_back({t.name, "level " + std::to_string(t.level), about(t) + " Where: " + bof3_teacher_places(t) + "."});
    return rows;
}

/* For tests: "bof3.guide" or "bof3.guide 1" answers with a list as text. */
int command(const char *args, char *out, int cap) {
    std::string all;
    for (const Bof3GuideRow &r : bof3_guide_rows(args ? std::atoi(args) : 0)) all += r.label + " [" + r.value + "] " + r.help + " / ";
    std::snprintf(out, (size_t)cap, "%s", all.c_str());
    return 0;
}
struct Register {
    Register() { psx_mod_register_command("bof3.guide", command); }
} s_register;

} // namespace

bool bof3_guide_on() { return bof3_option_index("game.guide") != 0; }

const char *bof3_guide_gene(int gene) { return kGenePlaces[gene].name; }
std::string bof3_guide_next() {
    if (!running()) return "";
    int i = story();
    while (i < kStepCount && kSteps[i].flag < 0 && kSteps[i].map == psx_mod_read_half(kArea)) ++i;
    for (; i < kStepCount; ++i)
        if (kSteps[i].hint) return kSteps[i].hint;
    return "The story is told. What is left are the masters, the fish and the dragon genes.";
}

std::vector<Bof3GuideRow> bof3_guide_rows(int list) {
    std::vector<Bof3GuideRow> rows;
    if (!running()) { rows.push_back({"Not now", "", "Start or load a game first.", false}); return rows; }
    if (list == TAUGHT_HERE) return taught_here();
    if (list == SKILLS) return skills();
    if (list >= kGuideSkill && list < kGuidePlace) return teachers_of(list - kGuideSkill);
    int genes = 0, masters = 0, fish = 0;
    for (int i = 0; i < (int)std::size(kGenePlaces); ++i) {
        const bool found = bit(kGenes, i);
        genes += found;
        if (list == GENES) rows.push_back({kGenePlaces[i].name, found ? "found" : "",
            bof3_ap_is_gene_found(i) >= 0 ? "In this room it can be anywhere, and something else lies where it used to be." : bof3_rando_on() && bof3_rando_gene(i) != i ? "Somewhere else in this seed: where another gene used to lie." : kGenePlaces[i].where});
    }
    const std::vector<int> take = bof3_masters_met();
    for (int i = 0; i < (int)std::size(kMasterPlaces); ++i) {
        bool teaches = false;
        for (const int n : take) teaches |= n == i;
        masters += teaches;
        if (list == MASTERS) rows.push_back({kMasterPlaces[i].name, teaches ? "takes pupils" : bit(kMet, i) ? "met" : "", kMasterPlaces[i].where});
    }
    for (int i = 0; i < (int)std::size(kFishPlaces); ++i) {
        const int size = psx_mod_read_byte(kFish + i);
        fish += size > 0;
        if (list != FISH) continue;
        const std::string name = i == 22 ? "Manillo" : text(kFishNames + kItemSize * i, kNameSize);
        rows.push_back({name, size ? "size " + std::to_string(size) : "", kFishPlaces[i]});
    }
    const std::vector<Bof3GuideRow> soon = closing(story());
    if (list == CLOSING) return soon;
    const std::vector<int> been = bof3_map_places();
    if (list == PLACES)
        for (const int area : been) {
            const Bof3MapText t = bof3_map_text(area);
            const int all = t.chests.all + t.bags.all + t.cupboards.all + t.spots.all + t.genes.all + t.others.all, had = t.chests.had + t.bags.had + t.cupboards.had + t.spots.had + t.genes.had + t.others.had;
            std::string learn;
            for (const Bof3Teacher &s : bof3_teachers(area))
                if (const std::string name = bof3_skill_name(s.skill); !bof3_skill_learned(s.skill) && learn.find(name) == std::string::npos) learn += (learn.empty() ? "" : ", ") + name;
            rows.push_back({t.name, !all ? "" : had == all ? "all found" : std::to_string(all - had) + " left", "Shows its map." + (learn.empty() ? "" : " Skills left to learn here: " + learn + "."), true, kGuidePlace + area});
        }
    if (list != FIRST) return rows;
    const int left = bof3_things_left();
    rows.push_back({"What to do next", "", bof3_guide_next()});
    if (!soon.empty()) rows.push_back({"Before it is gone", std::to_string(soon.size()), "Things you can lose for good at this point of the story.", true, CLOSING});
    if (left >= 0) rows.push_back({"Things left on this map", left ? std::to_string(left) : "none", "Chests, bags, cupboards and dragon genes you have not found yet."});
    int taught = 0;
    const int unlearned = bof3_skills_left(psx_mod_read_half(kArea), &taught);
    if (taught) rows.push_back({"Skills to learn on this map", unlearned ? std::to_string(unlearned) : "all learned", "What the enemies here can teach someone who uses Examine on them: which enemy, when it uses the skill, and how likely one learns it.", true, TAUGHT_HERE});
    if (!been.empty()) rows.push_back({"Places you have been", std::to_string(been.size()), "Their maps, and where chests, bags and cupboards are still left. The place you are in is on the page Map.", true, PLACES});
    rows.push_back({"Dragon genes", of(genes, (int)std::size(kGenePlaces)), "Where they lie. No gene can be missed for good.", true, GENES});
    rows.push_back({"Masters", of(masters, (int)std::size(kMasterPlaces)), "Where they live and what they ask for.", true, MASTERS});
    rows.push_back({"Fish", of(fish, (int)std::size(kFishPlaces)), "Every kind of fish, your best size and where it lives.", true, FISH});
    rows.push_back({"Skills of enemies", "", "Every skill that Examine can teach: which enemies use it, when, where they are and how likely one learns it. A skill is only learned once, and whoever examines needs a free place among their skills.", true, SKILLS});
    return rows;
}
