/* Proves the shuffle: python tools/rando/check.py builds and runs this for thousands of seeds.
 * Nothing lost, nothing doubled, nothing moved that must stay, no table with a twin in it, the same seed twice the same. */
#include "../../src/bof3_rando_gen.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <map>
#include <set>

static int s_seed;
static void need(bool good, const char *what) {
    if (good) return;
    std::printf("FAILED at seed %d: %s\n", s_seed, what);
    std::exit(1);
}
static int id(const Bof3Thing &t) { return t.type << 8 | t.item; }

int main(int argc, char **argv) {
    const int seeds = argc > 2 ? std::atoi(argv[2]) : 2000;
    std::vector<uint8_t> tables;                        /* shops (920), levels (5544), abilities (4560), from the player's disc */
    if (argc > 1) { std::ifstream in(argv[1], std::ios::binary); tables.assign(std::istreambuf_iterator<char>(in), {}); }
    need(tables.size() == 920 + 5544 + 4560, "the tables are not there");
    const uint8_t *levels = &tables[920];
    uint8_t kind[256] = {};
    for (int i = 0; i < 228; ++i) kind[i] = tables[920 + 5544 + i * 20 + 13];
    const auto &places = bof3_rando_places();
    long moved = 0, all = 0;
    for (s_seed = 0; s_seed < seeds; ++s_seed) {
        const int bits = s_seed % 512;
        const Bof3RandoChoice c{(bits & 1) != 0, (bits & 2) != 0, (bits & 4) != 0, (bits & 8) != 0, (bits & 16) != 0, (bits & 32) != 0, (bits & 64) != 0, (bits & 128) != 0, (bits & 256) != 0};
        const uint64_t key = bof3_rando_key("check " + std::to_string(s_seed), c);
        const auto things = bof3_rando_things(key, c);
        need(things.size() == places.size(), "as many things as places");
        std::vector<int> before, after;
        for (size_t i = 0; i < places.size(); ++i) {
            const Bof3Thing was{places[i].type, places[i].item};
            before.push_back(id(was)); after.push_back(id(things[i]));
            if (!(places[i].hidden ? c.hidden : c.chests)) need(id(was) == id(things[i]), "a place that stays");
            else { ++all; moved += id(was) != id(things[i]); }
        }
        std::sort(before.begin(), before.end()); std::sort(after.begin(), after.end());
        need(before == after, "nothing lost, nothing doubled in chests and hiding places");
        const auto again = bof3_rando_things(key, c);
        for (size_t i = 0; i < again.size(); ++i) need(id(again[i]) == id(things[i]), "the same seed gives the same game");
        Bof3RandoChoice more = c; more.shops = !c.shops;
        need(bof3_rando_key("check " + std::to_string(s_seed), more) != key, "another choice is another key");

        const auto foes = bof3_rando_drops(key, c);
        before.clear(); after.clear();
        for (size_t i = 0; i < foes.size(); ++i)
            for (int d = 0; d < 2; ++d) {
                const Bof3Thing was = bof3_rando_foes()[i].drops[d];
                need((was.item != 0) == (foes[i].drops[d].item != 0), "what drops nothing drops nothing");
                before.push_back(id(was)); after.push_back(id(foes[i].drops[d]));
                need(c.drops || id(was) == id(foes[i].drops[d]), "drops stay");
            }
        std::sort(before.begin(), before.end()); std::sort(after.begin(), after.end());
        need(before == after, "nothing lost, nothing doubled in the drops");

        const auto genes = bof3_rando_genes(key, c);
        std::set<int> found(genes.begin(), genes.end());
        need(found.size() == kRandoGenes, "every gene once");
        for (int g = 0; g < kRandoGenes; ++g) need(genes[g] == g || (c.genes && bof3_rando_gene_moves(g)), "the story's genes stay");

        const auto lessons = bof3_rando_lessons(key, c);
        found.clear();
        for (const uint8_t a : bof3_rando_lesson_list()) { found.insert(lessons[a]); need(c.masters || lessons[a] == a, "lessons stay"); }
        need(found == std::set<int>(bof3_rando_lesson_list().begin(), bof3_rando_lesson_list().end()), "every lesson once");

        const auto tracks = bof3_rando_tracks(key, c);
        found.clear();
        for (const uint8_t t : bof3_rando_track_list()) { found.insert(tracks[t]); need(c.music || tracks[t] == t, "songs stay"); }
        need(found == std::set<int>(bof3_rando_track_list().begin(), bof3_rando_track_list().end()), "every song once");

        uint8_t groups[72], made[72];
        for (int i = 0; i < 72; ++i) groups[i] = made[i] = i % 9 == 8 ? (uint8_t)(i / 9 % 4) : (s_seed + i * 7) % 3 ? 0xFF : (uint8_t)((s_seed * 31 + i * i) % 8);
        bof3_rando_groups(key, c, s_seed % 200, made);
        int count[256] = {};
        for (int i = 0; i < 72; ++i) {
            need((groups[i] == 0xFF) == (made[i] == 0xFF), "as many enemies in every group");
            need(groups[i] == made[i] || (c.groups && i % 9 != 8 && groups[i / 9 * 9 + 8]), "a group for a scene stays");
            ++count[groups[i]]; --count[made[i]];
        }
        for (const int n : count) need(!n, "the same enemies on the map");

        std::vector<uint8_t> shops(tables.begin(), tables.begin() + 920);
        bof3_rando_shops(key, c, shops.data());
        std::map<int, int> sold;
        for (int s = 0; s < kRandoShops; ++s) {
            const uint8_t *a = &tables[s * 23], *b = &shops[s * 23];
            need(a[0] == b[0], "as many things in every shop");
            std::set<int> once;
            for (int i = 0; i < 11; ++i) {
                need(a[1 + 2 * i] == b[1 + 2 * i], "a shop keeps its kind");
                if (i >= a[0] || !c.shops || (s >= 17 && s <= 22) || s >= 38) need(a[2 + 2 * i] == b[2 + 2 * i], "a shop that stays");
                else need(once.insert(b[1 + 2 * i] << 8 | b[2 + 2 * i]).second, "no shop sells a thing twice");
                ++sold[a[1 + 2 * i] << 8 | a[2 + 2 * i]]; --sold[b[1 + 2 * i] << 8 | b[2 + 2 * i]];
            }
        }
        for (const auto &[thing, n] : sold) need(!n, "nothing lost, nothing doubled in the shops");

        const auto spells = bof3_rando_spells(key, c, levels, kind);
        std::map<int, int> learned;
        for (int who = 0; who < 7; ++who) {
            std::multiset<int> has;
            for (int level = 0; level < 99; ++level)
                for (int i = 6; i < 8; ++i) {
                    const int was = levels[(who * 99 + level) * 8 + i], now = level ? spells[who * 256 + was] : was;
                    if (!was) { need(!now, "no spell from nothing"); continue; }
                    need((kind[was] & 3) == (kind[now] & 3), "healing for healing");
                    need(was == now || (c.spells && who != 3), "spells stay");
                    has.insert(now); ++learned[was]; --learned[now];
                }
            for (const int a : has) need(has.count(a) == 1, "nobody learns a spell twice");
        }
        for (const auto &[spell, n] : learned) need(!n, "nothing lost, nothing doubled in the spells");
    }
    std::printf("%d seeds passed; %.1f%% of what may move lies somewhere else\n", seeds, all ? 100.0 * moved / all : 0);
}
