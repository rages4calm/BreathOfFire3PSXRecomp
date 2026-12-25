#include "bof3_rando_gen.h"
#include <algorithm>
#include <cstdio>
#include <iterator>

namespace {
#include "bof3_places.inc"

/* Genes that lie somewhere. The other five come with the story and stay there. */
constexpr uint8_t kLying[] = {1, 2, 4, 5, 7, 8, 9, 10, 11, 12, 13, 14, 15};

/* Shops that stay: 17 to 22 are the fairies', who put things on sale one after the other; 38 is the bread in Wyndia, 39 has
 * two things made to be rare. */
bool shop_stays(int shop) { return (shop >= 17 && shop <= 22) || shop >= 38; }

uint64_t fnv(const std::string &text, uint64_t h = 0xCBF29CE484222325u) {
    for (const char c : text) h = (h ^ (uint8_t)c) * 0x100000001B3u;
    return h;
}

struct Stream {
    uint64_t state;
    Stream(uint64_t key, const char *what) : state(fnv(what, key)) {}
    uint64_t next() {
        uint64_t z = state += 0x9E3779B97F4A7C15u;
        z = (z ^ z >> 30) * 0xBF58476D1CE4E5B9u;
        z = (z ^ z >> 27) * 0x94D049BB133111EBu;
        return z ^ z >> 31;
    }
    uint32_t below(uint32_t n) { return (uint32_t)(((next() >> 32) * n) >> 32); }
    template <class T> void shuffle(std::vector<T> &all) {
        for (uint32_t i = (uint32_t)all.size(); i > 1; --i) std::swap(all[i - 1], all[below(i)]);
    }
};

/* Swaps until no group holds the same thing twice. group[i] is where slot i is, value[i] what is in it now. */
void no_twins(Stream &random, const std::vector<int> &group, std::vector<int> &value, const std::vector<std::vector<bool>> &has) {
    const auto twin = [&](size_t i, int v) {
        if (has[group[i]][v]) return true;
        for (size_t k = 0; k < group.size(); ++k)
            if (k != i && group[k] == group[i] && value[k] == v) return true;
        return false;
    };
    for (int round = 0; round < 200; ++round) {
        bool good = true;
        for (size_t i = 0; i < value.size(); ++i) {
            if (!twin(i, value[i])) continue;
            good = false;
            const size_t n = value.size(), from = random.below((uint32_t)n);
            size_t k = from;
            for (size_t step = 0; step < n; ++step, k = (from + step) % n)
                if (group[k] != group[i] && !twin(i, value[k]) && !twin(k, value[i])) break;
            std::swap(value[i], value[k]);              /* no good partner: any, and once more */
        }
        if (good) return;
    }
}
}  // namespace

const std::vector<Bof3Place> &bof3_rando_places() { static const std::vector<Bof3Place> all(std::begin(kPlaces), std::end(kPlaces)); return all; }
const std::vector<Bof3Foe> &bof3_rando_foes() { static const std::vector<Bof3Foe> all(std::begin(kFoes), std::end(kFoes)); return all; }

const char *bof3_rando_map(int map) {
    for (const Bof3Map &m : kMapNames) if (m.map == map) return m.name;
    return "somewhere";
}

uint32_t bof3_rando_foe_name(const uint8_t *nine) {
    uint32_t h = 0;
    for (int i = 0; i < 9; ++i) h = h * 31 + nine[i];
    return h;
}

uint64_t bof3_rando_key(const std::string &seed, const Bof3RandoChoice &c) {
    char tail[48];
    std::snprintf(tail, sizeof tail, "|c%dh%ds%dd%dg%dl%dm%df%dt%d", c.chests, c.hidden, c.shops, c.drops, c.genes, c.spells, c.masters, c.groups, c.music);
    return fnv(BOF3_RANDO_GENERATOR "|" + seed + tail);
}

std::string bof3_rando_hash(uint64_t key) {
    static const char letters[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";    /* no I, L, O, U: easy to read out */
    std::string out;
    for (int i = 0; i < 8; ++i, key >>= 5) out += letters[key & 31];
    return out;
}

std::vector<Bof3Thing> bof3_rando_things(uint64_t key, const Bof3RandoChoice &c) {
    const auto &places = bof3_rando_places();
    std::vector<Bof3Thing> out, moving;
    for (const Bof3Place &p : places) {
        out.push_back({p.type, p.item});
        if (p.hidden ? c.hidden : c.chests) moving.push_back(out.back());
    }
    Stream(key, "places").shuffle(moving);
    size_t next = 0;
    for (size_t i = 0; i < places.size(); ++i)
        if (places[i].hidden ? c.hidden : c.chests) out[i] = moving[next++];
    return out;
}

std::vector<Bof3Foe> bof3_rando_drops(uint64_t key, const Bof3RandoChoice &c) {
    std::vector<Bof3Foe> out = bof3_rando_foes();
    if (!c.drops) return out;
    std::vector<Bof3Thing> all;
    for (const Bof3Foe &f : out) for (const Bof3Thing &d : f.drops) if (d.item) all.push_back(d);
    Stream(key, "drops").shuffle(all);
    size_t next = 0;
    for (Bof3Foe &f : out) for (Bof3Thing &d : f.drops) if (d.item) d = all[next++];
    return out;
}

bool bof3_rando_gene_moves(int gene) { return std::find(std::begin(kLying), std::end(kLying), gene) != std::end(kLying); }

std::vector<uint8_t> bof3_rando_genes(uint64_t key, const Bof3RandoChoice &c) {
    std::vector<uint8_t> out(kRandoGenes), all(std::begin(kLying), std::end(kLying));
    for (int i = 0; i < kRandoGenes; ++i) out[i] = (uint8_t)i;
    if (!c.genes) return out;
    Stream(key, "genes").shuffle(all);
    for (size_t i = 0; i < all.size(); ++i) out[kLying[i]] = all[i];
    return out;
}

/* Functions: a seed is made before main(), when a table of another file may still be empty. */
const std::vector<uint8_t> &bof3_rando_lesson_list() {
    static const std::vector<uint8_t> all = {170, 39, 3, 20, 196, 163, 172, 203, 58, 36, 185, 166, 173, 216, 15, 26, 153, 10, 164, 165, 140, 41, 63,
    179, 207, 169, 188, 6, 40, 195, 198, 201, 206, 62, 154, 157, 42, 156, 43, 19, 158, 171, 38};
    return all;
}

/* Track numbers as in bof3_song_names.inc. */
const std::vector<uint8_t> &bof3_rando_track_list() {
    static const std::vector<uint8_t> all = {0, 5, 7, 8, 11, 15, 16, 19, 20, 126, 100, 23, 116, 24, 27, 33, 34, 40,
    45, 46, 48, 63, 64, 50, 85, 54, 55, 56, 59, 66, 103, 69, 91, 51, 80, 70,
    121, 123, 90, 107, 108, 131, 132, 134, 139, 111, 140, 112, 142, 98, 114, 145};
    return all;
}

static std::vector<uint8_t> among(uint64_t key, bool on, const char *what, const std::vector<uint8_t> &all) {
    std::vector<uint8_t> out(256), mixed = all;
    for (int i = 0; i < 256; ++i) out[i] = (uint8_t)i;
    if (!on) return out;
    Stream(key, what).shuffle(mixed);
    for (size_t i = 0; i < all.size(); ++i) out[all[i]] = mixed[i];
    return out;
}
std::vector<uint8_t> bof3_rando_lessons(uint64_t key, const Bof3RandoChoice &c) { return among(key, c.masters, "lessons", bof3_rando_lesson_list()); }
std::vector<uint8_t> bof3_rando_tracks(uint64_t key, const Bof3RandoChoice &c) { return among(key, c.music, "tracks", bof3_rando_track_list()); }

bool bof3_rando_groups(uint64_t key, const Bof3RandoChoice &c, int map, uint8_t *groups) {
    if (!c.groups) return false;
    std::vector<uint8_t> who;
    for (int i = 0; i < 72; ++i) if (i % 9 != 8 && groups[i / 9 * 9 + 8] && groups[i] != 0xFF) who.push_back(groups[i]);
    Stream(key, ("groups " + std::to_string(map)).c_str()).shuffle(who);
    size_t next = 0;
    for (int i = 0; i < 72; ++i) if (i % 9 != 8 && groups[i / 9 * 9 + 8] && groups[i] != 0xFF) groups[i] = who[next++];
    return next != 0;
}

void bof3_rando_shops(uint64_t key, const Bof3RandoChoice &c, uint8_t *table) {
    if (!c.shops) return;
    Stream random(key, "shops");
    for (int type = 0; type < 4; ++type) {                  /* a shop keeps its kind: weapons for weapons, and so on */
        std::vector<int> at, shop, value;
        for (int s = 0; s < kRandoShops; ++s) {
            const uint8_t *row = table + s * kRandoShopSize;
            for (int i = 0; i < row[0] && i < 11 && !shop_stays(s); ++i)
                if (row[1 + 2 * i] == type) { at.push_back(s * kRandoShopSize + 2 + 2 * i); shop.push_back(s); value.push_back(row[2 + 2 * i]); }
        }
        random.shuffle(value);
        no_twins(random, shop, value, std::vector<std::vector<bool>>(kRandoShops, std::vector<bool>(256)));
        for (size_t i = 0; i < at.size(); ++i) table[at[i]] = (uint8_t)value[i];
    }
}

std::vector<uint8_t> bof3_rando_spells(uint64_t key, const Bof3RandoChoice &c, const uint8_t *levels, const uint8_t *kind) {
    std::vector<uint8_t> out(kRandoWho * 256);
    for (size_t i = 0; i < out.size(); ++i) out[i] = (uint8_t)i;
    if (!c.spells) return out;
    constexpr int TEEPO = 3;                                /* leaves early: a rare spell would leave with him */
    Stream random(key, "spells");
    std::vector<std::vector<bool>> has(kRandoWho, std::vector<bool>(256));
    for (int who = 0; who < kRandoWho; ++who)               /* what they can do from the start stays */
        for (int i = 6; i < 8; ++i) has[who][levels[who * kRandoLevels * 8 + i]] = true;
    for (int k = 0; k < 4; ++k) {                           /* healing for healing: a list has room for ten */
        std::vector<int> person, value, before;
        for (int who = 0; who < kRandoWho; ++who)
            for (int level = 1; level < kRandoLevels && who != TEEPO; ++level)
                for (int i = 6; i < 8; ++i) {
                    const uint8_t ability = levels[(who * kRandoLevels + level) * 8 + i];
                    if (ability && (kind[ability] & 3) == k) { person.push_back(who); before.push_back(ability); value.push_back(ability); }
                }
        random.shuffle(value);
        no_twins(random, person, value, has);
        for (size_t i = 0; i < value.size(); ++i) out[person[i] * 256 + before[i]] = (uint8_t)value[i];
    }
    return out;
}
