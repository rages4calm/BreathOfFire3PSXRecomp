/* The randomizer in the game. Which thing lies where is settled before main() from the seed; the game is only told when it is
 * about to use a chest, a hiding place or a gene. Shops, drops and spells are tables, written by bof3_definitive.cpp together
 * with the changes of that page. Every seed has a save folder of its own. Names and numbers are from bof3-decomp. */
#include "bof3_where.h"
#include "bof3_rando.h"
#include "bof3_ap.h"
#include "bof3_auto.h"
#include "bof3_guide.h"
#include "bof3_masters.h"
#include "bof3_options.h"
#include "cpu_state.h"
#include "func_override.h"
#include "mod_plugins.h"
#include "psx_player_file.h"
#include "psx_sdl.h"
#include "savestate.h"
#include "start_refusal.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <random>
#include <sstream>

namespace {
constexpr uint32_t kMaps = us(0x8017F974), kRuns = 0x2C, kLastRun = 0x31, kArea = us(0x80143F00), kGameMode = us(0x80143B90), kRequest = us(0x80143BB0);
constexpr uint32_t kChest = us(0x801B2FC8);                 /* Actor_LeaderExamineChest */
constexpr uint32_t kGeneFound = us(0x801A83DC);             /* Scene_RunGeneFound */
constexpr uint32_t kEventStep = us(0x801448EC), kEventSelection = us(0x801448ED), kGenes = us(0x801448D8) + 0xC70;
constexpr uint32_t kIsGeneFound = us(0x8015B83C);           /* Game_IsGeneFound */
constexpr uint8_t MESSAGE = 2;

struct Session {
    bool on = false, fresh = false;                     /* fresh: made up at this start, still to be written down */
    std::string seed, hash;
    Bof3RandoChoice choice;
    uint64_t key = 0;
    std::vector<Bof3Thing> things;
    std::vector<Bof3Foe> foes;
    std::vector<uint8_t> genes, lessons, tracks;
    int chest[256], hidden[256];                        /* flag -> place, -1 */
};
Session &session() { static Session s; return s; }

std::filesystem::path in_folder(const std::string &name) { return std::filesystem::u8path(std::string(bof3_folder()) + name); }

/* Fresh seeds are eight letters and digits: short enough to read out to a friend. */
std::string fresh_seed() {
    std::random_device device;
    uint64_t bits = (uint64_t)device() << 32 ^ device() ^ (uint64_t)std::chrono::high_resolution_clock::now().time_since_epoch().count();
    return bof3_rando_hash(bits * 0x9E3779B97F4A7C15u >> 7);
}

/* The save folder of this seed or room; empty: the ordinary one. Set before main(), as bof3_options.cpp starts this: made at first use, because a constructor of this file could still run after it. */
std::string &our_folder() { static std::string folder; return folder; }

/* [memcard] dir of settings.toml: the toolkit keeps cards and save states there. Everything else in the file stays as it is.
 * False when that did not work. */
bool save_folder(const std::string &asked) {
    const std::string sub = kGame == GAME_USA ? asked : BOF3_REGION;
    const auto path = in_folder("settings.toml");
    std::string all;
    if (const auto found = psx::read_player_file(path, all); found != psx::PlayerFile::Read) return found == psx::PlayerFile::Missing && asked.empty();
    std::vector<std::string> lines;
    std::istringstream in(all);
    for (std::string line; std::getline(in, line);) { if (!line.empty() && line.back() == '\r') line.pop_back(); lines.push_back(line); }
    const auto text = [](const std::string &s) { const auto a = s.find_first_not_of(" \t"); return a == std::string::npos ? std::string() : s.substr(a); };
    int section = -1, row = -1;
    bool inside = false;
    for (int i = 0; i < (int)lines.size(); ++i) {
        const std::string line = text(lines[i]);
        if (!line.empty() && line[0] == '[') { inside = line.rfind("[memcard]", 0) == 0; if (inside) section = i; }
        else if (inside && line.rfind("dir", 0) == 0 && text(line.substr(3)).rfind("=", 0) == 0) row = i;
    }
    std::string dir;
    char quote = '"';
    if (row >= 0) {
        const auto a = lines[row].find_first_of("\"'"), b = a == std::string::npos ? a : lines[row].find(lines[row][a], a + 1);
        if (b == std::string::npos) return false;           /* written in a way this does not know: leave it */
        quote = lines[row][a];
        dir = lines[row].substr(a + 1, b - a - 1);
    }
    const std::string before = dir;
    our_folder().clear();
    for (const std::string own : {"/rando/", "/ap/"})
        if (const auto mark = dir.rfind(own); mark != std::string::npos && dir.find('/', mark + own.size()) == std::string::npos) dir.erase(mark);
    /* Save states are named after the place where the program starts, which is the same in all the games: those of other countries have a folder of their own. */
    for (const std::string own : {"/japan", "/france", "/germany", "/britain"})
        if (const auto mark = dir.rfind(own); mark != std::string::npos && mark + own.size() == dir.size()) dir.erase(mark);
    if (kGame != GAME_USA && !bof3_hack_on())
        if (const auto mark = dir.rfind("/hacks/"); mark != std::string::npos && dir.find('/', mark + 7) == std::string::npos) dir.erase(mark);
    if (!sub.empty()) dir = (dir.empty() ? "saves" : dir) + "/" + sub;
    if (dir == before || (before.empty() && dir == "saves")) { our_folder() = sub; return true; }
    if (dir == "saves" && sub.empty()) { if (row >= 0) lines.erase(lines.begin() + row); }
    else {
        const std::string line = std::string("dir = ") + quote + dir + quote;
        if (row >= 0) lines[row] = line;
        else if (section >= 0) lines.insert(lines.begin() + section + 1, line);
        else { lines.push_back("[memcard]"); lines.push_back(line); }
    }
    all.clear();
    for (const auto &line : lines) all += line + "\n";
    if (!psx::write_player_file(path, all)) return false;
    our_folder() = sub;
    return true;
}

/* seed.txt: what lies where in this seed. It is written once and read ever after, so an update of the game never moves
 * anything in a game that has begun. */
bool read_placement(Session &s, const std::filesystem::path &path, bool &old) {
    std::ifstream in(path);
    std::string line;
    if (!std::getline(in, line) || line.rfind("BOF3RANDO/", 0) != 0) return false;
    size_t places = 0, foes = 0, genes = 0, lessons = 0, songs = 0;
    while (std::getline(in, line)) {
        std::istringstream words(line);
        std::string what;
        unsigned a, b, c, d;
        words >> what;
        if ((what == "chest" || what == "hidden") && words >> a >> b >> c && a < 256) {
            const int at = (what == "chest" ? s.chest : s.hidden)[a];
            if (at >= 0) { s.things[at] = {(uint8_t)b, (uint8_t)c}; ++places; }
        } else if (what == "foe" && words >> std::hex >> a >> std::dec >> b >> c >> d) {
            unsigned e = 0;
            words >> e;
            for (Bof3Foe &f : s.foes) if (f.name == a) { f.drops[0] = {(uint8_t)b, (uint8_t)c}; f.drops[1] = {(uint8_t)d, (uint8_t)e}; ++foes; }
        } else if (what == "gene" && words >> a >> b && a < kRandoGenes && b < kRandoGenes) { s.genes[a] = (uint8_t)b; ++genes; }
        else if (what == "lesson" && words >> a >> b && a < 256 && b < 256) { s.lessons[a] = (uint8_t)b; ++lessons; }
        else if (what == "song" && words >> a >> b && a < 256 && b < 256) { s.tracks[a] = (uint8_t)b; ++songs; }
    }
    if (!lessons && !songs && (s.choice.masters || s.choice.music)) {
        /* A file of version 0.1.4 or older. Those left the lessons and the songs where they were on Linux and on phones: a game that began so goes on so. */
#if !defined(_WIN32)
        for (int i = 0; i < 256; ++i) s.lessons[i] = s.tracks[i] = (uint8_t)i;
#endif
        old = true;
    } else if (lessons != (s.choice.masters ? bof3_rando_lesson_list().size() : 0) || songs != (s.choice.music ? bof3_rando_track_list().size() : 0)) return false;
    return places == s.things.size() && foes == s.foes.size() && genes == s.genes.size();
}
void write_placement(const Session &s, const std::filesystem::path &path) {
    std::ostringstream out;
    out << BOF3_RANDO_GENERATOR " " << s.hash << "\n# What lies where in this seed. Do not change it: the game reads it at every start.\n";
    const auto &places = bof3_rando_places();
    for (size_t i = 0; i < places.size(); ++i)
        out << (places[i].hidden ? "hidden " : "chest ") << (int)places[i].flag << " " << (int)s.things[i].type << " " << (int)s.things[i].item << "\n";
    for (const Bof3Foe &f : s.foes)
        out << "foe " << std::hex << f.name << std::dec << " " << (int)f.drops[0].type << " " << (int)f.drops[0].item << " " << (int)f.drops[1].type << " " << (int)f.drops[1].item << "\n";
    for (size_t i = 0; i < s.genes.size(); ++i) out << "gene " << i << " " << (int)s.genes[i] << "\n";
    if (s.choice.masters) for (const int a : bof3_rando_lesson_list()) out << "lesson " << a << " " << (int)s.lessons[a] << "\n";
    if (s.choice.music) for (const int t : bof3_rando_track_list()) out << "song " << t << " " << (int)s.tracks[t] << "\n";
    psx::write_player_file(path, out.str());
}

const Bof3Thing *thing_at(bool hidden, int flag) {
    const Session &s = session();
    const int at = (hidden ? s.hidden : s.chest)[flag];
    return at < 0 ? nullptr : &s.things[at];
}

/* Before a chest is opened, every chest record of the map gets this seed's thing. */
int open_chest(CPUState *cpu) {
    if (!bof3_rando_on() && !bof3_ap_on()) return 0;
    const uint32_t record = psx_mod_read_word(kMaps + 4u * psx_mod_read_half(kArea));
    if (record >> 24 != 0x80) return 0;
    const uint32_t runs = psx_mod_read_word(record + kRuns);
    const int last = (int8_t)psx_mod_read_byte(record + kLastRun);
    if (runs >> 24 != 0x80) return 0;
    for (int i = 0; i <= last; ++i) {
        const uint32_t at = runs + 8u * (uint32_t)i;
        const int item = psx_mod_read_byte(at + 5), type = psx_mod_read_byte(at + 6);
        if (item & 0x80 && type != 0xFF) continue;          /* a text to read */
        if (!(psx_mod_read_byte(at + 4) | item | type)) continue;
        if (bof3_ap_on()) {
            if (const int flag = psx_mod_read_byte(at + 4); bof3_ap_place(false, flag)) { psx_mod_write_byte(at + 5, (uint8_t)flag); psx_mod_write_byte(at + 6, 0); }
        } else if (const Bof3Thing *thing = thing_at(false, psx_mod_read_byte(at + 4))) {
            psx_mod_write_byte(at + 5, thing->item);
            psx_mod_write_byte(at + 6, thing->type);
        }
    }
    return bof3_ap_on() ? bof3_ap_open(cpu) : 0;
}

int gene_found(CPUState *cpu) {
    if (bof3_ap_on()) return bof3_ap_gene_found(cpu);
    if (bof3_rando_on() && !psx_mod_read_byte(kEventStep) && psx_mod_read_byte(kRequest) != MESSAGE)
        psx_mod_write_byte(kEventSelection, (uint8_t)bof3_rando_gene(psx_mod_read_byte(kEventSelection)));
    return 0;
}

/* The maps ask whether the gene that lies there was taken. */
int is_gene_found(CPUState *cpu) {
    if (!bof3_ap_on() && (!bof3_rando_on() || !session().choice.genes)) return 0;
    const int asked = psx_mod_read_byte(psx_mod_read_word(cpu->gpr[4])), gene = bof3_rando_gene(asked);
    if (bof3_ap_on()) {
        const int found = bof3_ap_is_gene_found(asked);
        if (found >= 0) cpu->gpr[2] = (uint32_t)found;
        return found >= 0;
    }
    cpu->gpr[2] = psx_mod_read_word(kGenes) >> (gene & 31) & 1;
    return 1;
}

/* The toolkit reads settings.toml for itself, later. When it could not, it took the ordinary save folder; and a file that
 * nobody can change still names the folder of another seed or room. Better no game than one that saves over the saves of
 * another. */
void check_save_folder() {
    std::string root = savestate_root_dir();
    std::replace(root.begin(), root.end(), '\\', '/');
    while (!root.empty() && root.back() == '/') root.pop_back();
    if (root.empty() || bof3_started_with("--memcard-dir")) return;
    const auto last = root.rfind('/'), above = last && last != std::string::npos ? root.rfind('/', last - 1) : last;
    std::string taken = above == std::string::npos ? "" : root.substr(above + 1);
    const bool seed = taken.rfind("rando/", 0) == 0 && taken.size() == 6 + 8, room = taken.rfind("ap/", 0) == 0 && taken.find('-') != std::string::npos;
    if (!seed && !room) {
        taken = last == std::string::npos ? "" : root.substr(last + 1);
        if (taken != "japan" && taken != "france" && taken != "germany" && taken != "britain") taken.clear();
    }
    if (taken == our_folder()) return;
    const char *title = "Breath of Fire III", *text =
        "The game was closed to keep your saves safe.\n\n"
        "It was about to save among the saves of another game, because the save folder could not be read from settings.toml or not be changed there.\n\n"
        "Start it again. If this comes back, close other programs that use that file, or take away its write protection.";
    psx_start_refusal_set("foreign_saves", title, text);
    std::fprintf(stderr, "[rando] %s\n[rando] saves in \"%s\", wanted \"%s\"\n", text, taken.c_str(), our_folder().c_str());
    if (std::getenv("BOF3_NO_BOXES") == nullptr) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_WARNING, title, text, nullptr);
    bof3_auto_stop();
    SDL_Event quit{};
    quit.type = SDL_QUIT;
    SDL_PushEvent(&quit);
}

struct Register {
    Register() {
        func_override_add("bof3.rando.chest", kChest, open_chest, FO_CREDIT_SELF);
        func_override_add("bof3.rando.gene", kGeneFound, gene_found, FO_CREDIT_SELF);
        func_override_add("bof3.rando.gene_here", kIsGeneFound, is_gene_found, FO_CREDIT_SELF);
    }
} s_register;
}  // namespace

/* Whichever language is in the player's game. */
std::string bof3_rando_name(const Bof3Thing &thing) {
    if (thing.type == 0xFF) return std::to_string(thing.item * 40) + " zenny";
    static const uint32_t tables[][2] = {{us(0x801C8964), kNameBytes + 6}, {us(0x801C90DC), kNameBytes + 12}, {us(0x801C98A4), kNameBytes + 10}, {us(0x801C9E7C), kNameBytes + 8}};
    if (thing.type > 3) return "?";
    std::string out;
    for (uint32_t i = 0; i < kNameBytes; ++i) {
        const uint8_t c = psx_mod_read_byte(tables[thing.type][0] + thing.item * tables[thing.type][1] + i);
        if (!c) break;
        out += c == 0x8E ? '\'' : c == 0x3E ? '.' : c == 0x3D ? '-' : c >= 0x20 && c < 0x7F ? (char)c : ' ';
    }
    return out;
}

bool bof3_rando_on() { return session().on; }
const std::string &bof3_rando_seed() { return session().seed; }
int bof3_rando_gene(int gene) { return bof3_rando_on() && gene >= 0 && gene < kRandoGenes ? session().genes[gene] : gene; }

int bof3_rando_lesson(int ability) { return bof3_rando_on() && ability >= 0 && ability < 256 ? session().lessons[ability] : ability; }
int bof3_rando_track(int track) { return bof3_rando_on() && track >= 0 && track < 256 ? session().tracks[track] : track; }
bool bof3_rando_map_groups(int map, uint8_t *groups) { return bof3_rando_on() && bof3_rando_groups(session().key, session().choice, map, groups); }

std::string bof3_rando_new_seed() {
    const std::string seed = fresh_seed();
    bof3_option_set("randomizer.seed", seed.c_str());
    return seed;
}

/* This runs before main(), when the lists of voices and packs that bof3_option_get() reads first are not to be had yet. So
 * the few rows of the page are read here. */
std::string bof3_ini_row(const char *id) {
    static std::map<std::string, std::string> rows;
    static bool read = false;
    std::string text, line, section;
    if (!read) psx::read_player_file(in_folder("bof3.ini"), text);
    for (std::istringstream in(text); std::getline(in, line);) {
        const auto trim = [](const std::string &t) { const auto a = t.find_first_not_of(" \t\r"); return a == std::string::npos ? std::string() : t.substr(a, t.find_last_not_of(" \t\r") - a + 1); };
        line = trim(line);
        if (!line.empty() && line[0] == '[') section = line.substr(1, line.find(']') - 1);
        else if (const auto eq = line.find('='); eq != std::string::npos) rows[section + "." + trim(line.substr(0, eq))] = trim(line.substr(eq + 1));
    }
    read = true;
    const auto it = rows.find(id);
    const Bof3Option *o = bof3_option_find(id);
    return it != rows.end() ? it->second : std::string(o ? o->def : "");
}
void bof3_rando_start() {
    Session &s = session();
    const auto get = bof3_ini_row;
    const auto on = [&](const char *id) { return get(id) == "true"; };
    const auto saves_in = [](const std::string &sub) {
        if (save_folder(sub)) return true;
        std::fprintf(stderr, "[rando] settings.toml could not be changed for the saves in \"%s\"\n", sub.c_str());
        return false;
    };
    if (const std::string folder = bof3_ap_start(); !folder.empty()) {
        if (!saves_in(folder)) { bof3_ap_off(); return; }
        std::error_code error;
        std::filesystem::create_directories(in_folder("saves/" + folder), error);
        return;
    }
    if (!on("randomizer.enabled") || bof3_hack_blocks(bof3_option_find("randomizer.enabled"))) { saves_in(""); return; }
    s.seed = get("randomizer.seed").substr(0, 64);
    if (s.seed.empty()) { s.seed = fresh_seed(); s.fresh = true; }
    s.choice = {on("randomizer.chests"), on("randomizer.hidden"), on("randomizer.shops"), on("randomizer.drops"), on("randomizer.genes"), on("randomizer.spells"),
                on("randomizer.masters"), on("randomizer.groups"), on("randomizer.music")};
    s.key = bof3_rando_key(s.seed, s.choice);
    s.hash = bof3_rando_hash(s.key);
    s.things = bof3_rando_things(s.key, s.choice);
    s.foes = bof3_rando_drops(s.key, s.choice);
    s.genes = bof3_rando_genes(s.key, s.choice);
    s.lessons = bof3_rando_lessons(s.key, s.choice);
    s.tracks = bof3_rando_tracks(s.key, s.choice);
    std::fill(std::begin(s.chest), std::end(s.chest), -1);
    std::fill(std::begin(s.hidden), std::end(s.hidden), -1);
    const auto &places = bof3_rando_places();
    for (size_t i = 0; i < places.size(); ++i) (places[i].hidden ? s.hidden : s.chest)[places[i].flag] = (int)i;
    if (!saves_in("rando/" + s.hash)) return;
    std::error_code error;
    std::filesystem::create_directories(in_folder("saves/rando/" + s.hash), error);
    const auto path = in_folder("saves/rando/" + s.hash + "/seed.txt");
    if (std::filesystem::exists(path, error)) {
        Session kept = s;
        bool old = false;
        if (!read_placement(kept, path, old)) std::fprintf(stderr, "[rando] %s is damaged; made again from the seed\n", s.hash.c_str());
        else { s = kept; if (old) write_placement(s, path); }
    } else write_placement(s, path);
    s.on = true;
    std::fprintf(stderr, "[rando] on, saves in rando/%s\n", s.hash.c_str());
}

void bof3_rando_spot(uint32_t record) {
    if (const int flag = psx_mod_read_byte(record + 8); bof3_ap_place(true, flag)) { psx_mod_write_byte(record + 9, (uint8_t)flag); psx_mod_write_byte(record + 10, 0); }
    if (!bof3_rando_on()) return;
    const Bof3Thing *thing = thing_at(true, psx_mod_read_byte(record + 8));
    if (!thing) return;
    psx_mod_write_byte(record + 9, thing->item);
    psx_mod_write_byte(record + 10, thing->type);
}

bool bof3_rando_table_shops(std::vector<uint8_t> &table) {
    const Session &s = session();
    if (!s.on || !s.choice.shops || table.size() < kRandoShops * kRandoShopSize) return false;
    bof3_rando_shops(s.key, s.choice, table.data());
    return true;
}
bool bof3_rando_table_spells(const std::vector<uint8_t> &levels, const std::vector<uint8_t> &abilities, std::vector<uint8_t> &swap) {
    const Session &s = session();
    if (!s.on || !s.choice.spells || levels.size() < kRandoWho * kRandoLevels * 8 || abilities.size() < 228 * 20) return false;
    uint8_t kind[256] = {};
    for (int i = 0; i < 228; ++i) kind[i] = abilities[(size_t)i * 20 + 13];
    swap = bof3_rando_spells(s.key, s.choice, levels.data(), kind);
    return true;
}
bool bof3_rando_foe(const uint8_t *nine, Bof3Thing (&drops)[2]) {
    const Session &s = session();
    if (!s.on || !s.choice.drops) return false;
    const uint32_t name = bof3_rando_foe_name(nine);
    for (const Bof3Foe &f : s.foes)
        if (f.name == name) { drops[0] = f.drops[0]; drops[1] = f.drops[1]; return true; }
    return false;
}

/* The save folder, at the first step. The spoiler file, once the names are in memory. */
void bof3_rando_step() {
    static bool looked = false, done = false;
    if (!looked) { looked = true; check_save_folder(); }
    if (session().fresh) { session().fresh = false; bof3_option_set("randomizer.seed", session().seed.c_str()); }
    const int mode = psx_mod_read_byte(kGameMode);
    if (done || !bof3_rando_on() || mode < 2 || mode > 6) return;
    done = true;
    if (bof3_option_index("randomizer.spoiler") != 1) return;
    const Session &s = session();
    std::ofstream out(in_folder("saves/rando/" + s.hash + "/spoiler.txt"), std::ios::binary);
    out << "Breath of Fire III, seed " << s.seed << " (" << s.hash << ")\n\n";
    const auto &places = bof3_rando_places();
    for (int map = 0; map < 200; ++map) {
        bool head = false;
        for (size_t i = 0; i < places.size(); ++i) {
            if (places[i].map != map) continue;
            if (!head) out << bof3_rando_map(map) << "\n";
            head = true;
            out << (places[i].hidden ? "  hidden: " : "  chest:  ") << bof3_rando_name(s.things[i]) << "\n";
        }
    }
    if (s.choice.genes) {
        out << "\nDragon genes: where one used to lie, and what lies there now\n";
        for (int i = 0; i < kRandoGenes; ++i) if (s.genes[i] != i) out << "  " << bof3_guide_gene(i) << ": " << bof3_guide_gene(s.genes[i]) << "\n";
    }
    if (s.choice.masters) out << "\nWhat the masters teach, in order\n" << bof3_masters_lessons();
}
