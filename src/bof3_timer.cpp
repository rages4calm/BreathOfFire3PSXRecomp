/* Speedrun timer (docs/STATS.md). Off by default; it only watches.
 *
 * Game time counts the console's own picture frames, waiting for the disc included, the settings menu not. Real time is
 * the clock on the wall. A run starts when a new game begins, or when any save is loaded. A split is a boss won, a map
 * entered or a step of the story; the built-in list is every boss of the story in any order and ends with the last one.
 * A runner's own list is speedrun/splits.json, in the shape of speedrun/splits.example.json. A save state,
 * rewinding, a warp from the settings or the page Cheats makes the run practice: it still times, but sets no record. Written: speedrun/current.json,
 * speedrun/pb.json, and speedrun/pb-own.json for the runner's own list. Runs with the console's own loading times and runs
 * with faster ones cannot be compared, so the latter have files of their own: pb-fast.json and pb-own-fast.json. */
#include "bof3_lifetime.h"
#include "bof3_options.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <sstream>

namespace {

double rate() { return bof3_pictures_50() ? 49.75 : 59.94; }           /* as the toolkit runs the console's picture */

struct Boss { uint8_t number; const char *name; };
/* The fights of the story by the number the game gives them, in the order of the story. */
constexpr Boss kBosses[] = {
    {2, "Nue"}, {3, "Nue, in the cave"}, {15, "Pooch"}, {14, "Rocky"}, {8, "Torast"}, {9, "Kassen"}, {10, "Galtel"}, {11, "Doksen"},
    {12, "Amalgam"}, {17, "Mutant"}, {18, "Claw"}, {19, "Cawer"}, {20, "Patrio"}, {21, "Emitai"}, {23, "The bullies"}, {24, "Stallion"},
    {27, "Zig"}, {28, "Gazer"}, {29, "Dolphin"}, {30, "Gisshan"}, {31, "Garr"}, {32, "Dragon Zombie"}, {33, "Weretiger"}, {34, "Mikba"},
    {53, "Huge Slug"}, {54, "Shroom"}, {35, "Gaist"}, {36, "Angler"}, {38, "Ammonite"}, {37, "Elder"}, {49, "Manmo"}, {50, "Chimera"},
    {52, "Dragon Lord"}, {51, "Arwan"}, {55, "Myria"}};

struct Split {
    std::string name, event;
    uint32_t frames = 0, best = 0, gold = 0;            /* game time in this run; in the best run; the shortest stretch. 0: none */
    double real = 0;
    bool late = false;                                  /* out of order */
};

enum { OFF, WAITING, RUNNING, FINISHED };
std::mutex t_lock;
std::vector<Split> t_split;
int t_state = OFF;
bool t_own = false, t_ordered = false, t_practice = false, t_fast = false;
uint32_t t_frames = 0, t_best = 0;
std::chrono::steady_clock::time_point t_from, t_to;
unsigned t_seen = ~0u;
int t_show = 0, t_start = 0, t_list = -1, t_corner = 0;  /* the options */

double real_time() {
    if (t_state != RUNNING && t_state != FINISHED) return 0;
    return std::chrono::duration<double>((t_state == RUNNING ? std::chrono::steady_clock::now() : t_to) - t_from).count();
}
std::string clock_text(double seconds) {
    const unsigned c = (unsigned)(seconds * 100 + 0.5), s = c / 100;
    char out[32];
    if (s >= 3600) std::snprintf(out, sizeof out, "%u:%02u:%02u.%02u", s / 3600, s / 60 % 60, s % 60, c % 100);
    else std::snprintf(out, sizeof out, "%u:%02u.%02u", s / 60, s % 60, c % 100);
    return out;
}
int reached() { int n = 0; for (const Split &s : t_split) n += s.frames != 0; return n; }

/* --- lists and files ---------------------------------------------------------------------------------------------- */
std::string read_text(const char *name) {
    std::ifstream in(std::filesystem::u8path(std::string(bof3_folder()) + name), std::ios::binary);
    std::ostringstream all;
    all << in.rdbuf();
    return all.str();
}
/* The value of "key" between two places of a text: enough for the small files this module knows. */
std::string value_of(const std::string &t, size_t from, size_t to, const char *key) {
    size_t at = t.find(std::string("\"") + key + "\"", from);
    if (at == std::string::npos || at >= to || (at = t.find(':', at)) == std::string::npos) return "";
    at = t.find_first_not_of(" \t\r\n", at + 1);
    if (at == std::string::npos) return "";
    if (t[at] == '"') { const size_t end = t.find('"', at + 1); return end == std::string::npos ? "" : t.substr(at + 1, end - at - 1); }
    return t.substr(at, t.find_first_of(",}\r\n", at) - at);
}
template <class Each> void each_split(const std::string &t, Each each) {
    size_t at = t.find("\"splits\"");
    while (at != std::string::npos && (at = t.find('{', at)) != std::string::npos) {
        const size_t end = std::min(t.find('}', at), t.size());
        each(at, end);
        at = end;
    }
}
std::string plain(std::string s) {
    std::string out;
    for (const char c : s) if (c >= ' ' && c < 127 && c != '"' && c != '\\') out += c;
    return out.substr(0, 40);
}
std::string boss_event(int number) { char e[16]; std::snprintf(e, sizeof e, "boss:%d", number); return e; }

void builtin_list() {
    t_split.clear(); t_ordered = false;
    for (const Boss &b : kBosses) { Split s; s.name = b.name; s.event = boss_event(b.number); t_split.push_back(s); }
}
bool own_list() {
    const std::string t = read_text("speedrun/splits.json");
    if (t.empty()) return false;
    std::vector<Split> list;
    each_split(t, [&](size_t from, size_t to) {
        Split s; s.name = plain(value_of(t, from, to, "name")); s.event = plain(value_of(t, from, to, "event"));
        if (!s.name.empty() && !s.event.empty() && list.size() < 200) list.push_back(s);
    });
    if (list.empty()) return false;
    t_split = list;
    t_ordered = value_of(t, 0, t.find("\"splits\""), "ordered") == "true";
    return true;
}
bool fast_now() { return bof3_option_index("comfort.loading") || bof3_option_index("comfort.transitions"); }
std::string best_file() { return std::string("speedrun/pb") + (t_own ? "-own" : "") + (t_fast ? "-fast" : "") + ".json"; }
void read_best() {
    t_best = 0;
    for (Split &s : t_split) s.best = s.gold = 0;
    std::string t = read_text("speedrun/pb.json");       /* up to version 0.1.2 either list was kept there: out of the way of the other one's runs */
    if (value_of(t, 0, t.size(), "list") == "own" && read_text("speedrun/pb-own.json").empty()) bof3_write_file("speedrun/pb-own.json", t);
    if (t_own || t_fast) t = read_text(best_file().c_str());
    if (value_of(t, 0, t.size(), "list") != (t_own ? "own" : "bosses")) return;
    t_best = (uint32_t)std::strtoul(value_of(t, 0, t.size(), "best_total").c_str(), nullptr, 10);
    each_split(t, [&](size_t from, size_t to) {
        const std::string event = value_of(t, from, to, "event");
        for (Split &s : t_split)
            if (s.event == event) {
                s.best = (uint32_t)std::strtoul(value_of(t, from, to, "best").c_str(), nullptr, 10);
                s.gold = (uint32_t)std::strtoul(value_of(t, from, to, "shortest").c_str(), nullptr, 10);
            }
    });
}
void write_best() {
    std::ostringstream o;
    o << "{\n  \"timing\": \"game time, frames at " << (bof3_pictures_50() ? "49.75" : "59.94") << " a second\",\n  \"list\": \"" << (t_own ? "own" : "bosses") << "\",\n  \"best_total\": " << t_best << ",\n  \"splits\": [\n";
    for (size_t i = 0; i < t_split.size(); ++i)
        o << "    {\"name\": \"" << t_split[i].name << "\", \"event\": \"" << t_split[i].event << "\", \"best\": " << t_split[i].best << ", \"shortest\": " << t_split[i].gold
          << (i + 1 < t_split.size() ? "},\n" : "}\n");
    o << "  ]\n}\n";
    bof3_write_file(best_file().c_str(), o.str());
}
void write_current() {
    static const char *const state[] = {"off", "waiting", "running", "finished"};
    std::ostringstream o;
    char n[64];
    std::snprintf(n, sizeof n, "%.3f,\n  \"real_seconds\": %.3f", t_frames / rate(), real_time());
    o << "{\n  \"state\": \"" << state[t_state] << "\",\n  \"practice\": " << (t_practice ? "true" : "false") << ",\n  \"loading\": \"" << (t_fast ? "fast" : "original") << "\",\n  \"game_frames\": " << t_frames << ",\n  \"game_seconds\": " << n
      << ",\n  \"splits\": [\n";
    for (size_t i = 0; i < t_split.size(); ++i) {
        const Split &s = t_split[i];
        std::snprintf(n, sizeof n, "%u, \"real_seconds\": %.3f", s.frames, s.real);
        o << "    {\"name\": \"" << s.name << "\", \"event\": \"" << s.event << "\", \"game_frames\": " << n << ", \"out_of_order\": " << (s.late ? "true" : "false")
          << (i + 1 < t_split.size() ? "},\n" : "}\n");
    }
    o << "  ]\n}\n";
    bof3_write_file("speedrun/current.json", o.str());
}
void write_example() {
    std::ostringstream o;
    o << "{\n  \"ordered\": false,\n  \"splits\": [\n    {\"name\": \"McNeil\", \"event\": \"map:0\"},\n    {\"name\": \"Into chapter 3\", \"event\": \"flag:3.0\"},\n";
    for (size_t i = 0; i < std::size(kBosses); ++i)
        o << "    {\"name\": \"" << kBosses[i].name << "\", \"event\": \"" << boss_event(kBosses[i].number) << (i + 1 < std::size(kBosses) ? "\"},\n" : "\"}\n");
    o << "  ]\n}\n";
    bof3_write_file("speedrun/splits.example.json", o.str());
}

/* --- the run ------------------------------------------------------------------------------------------------------ */
void clear_run() {
    for (Split &s : t_split) { s.frames = 0; s.real = 0; s.late = false; }
    t_practice = false; t_frames = 0;
    t_state = t_show ? WAITING : OFF;
}
void finish() {
    t_state = FINISHED;
    t_to = std::chrono::steady_clock::now();
    if (!t_practice) {
        for (Split &s : t_split) {                      /* a stretch is the time since the split reached just before it */
            uint32_t before = 0;
            if (!s.frames) continue;
            for (const Split &o : t_split) if (o.frames < s.frames && o.frames > before) before = o.frames;
            if (!s.gold || s.frames - before < s.gold) s.gold = s.frames - before;
        }
        if (!t_best || t_frames < t_best) { t_best = t_frames; for (Split &s : t_split) s.best = s.frames; }
        write_best();
    }
    write_current();
}
std::string state_text() {
    if (t_state == OFF) return "off";
    if (t_state == WAITING) return t_start ? "waits for a save" : "waits for a new game";
    return clock_text(t_show == 2 ? t_frames / rate() : real_time()) + "  " + std::to_string(reached()) + " of " + std::to_string(t_split.size());
}

} // namespace

bool bof3_timer_on() { std::lock_guard<std::mutex> lock(t_lock); return t_show != 0; }

void bof3_timer_apply() {
    if (t_seen == bof3_options_generation) return;
    t_seen = bof3_options_generation;
    std::lock_guard<std::mutex> lock(t_lock);
    const int show = bof3_option_index("game.timer"), list = bof3_option_index("game.timer_list");
    t_start = bof3_option_index("game.timer_start");
    t_corner = bof3_option_index("game.timer_corner");
    const bool other = fast_now() != t_fast && (!t_fast || t_state != RUNNING);     /* a run that was fast for a while stays one */
    if (other) t_fast = !t_fast;
    if (show && (!t_show || list != t_list)) {
        t_list = list;
        t_own = list && own_list();
        if (!t_own) builtin_list();
        read_best();
        if (!t_show) write_example();
        t_show = show;
        clear_run();
    } else if (show && other) read_best();
    if (!show && t_state == RUNNING) write_current();
    t_show = show;
    if (!show) t_state = OFF;
}

void bof3_timer_started(bool new_game) {
    std::lock_guard<std::mutex> lock(t_lock);
    if (!t_show || (!new_game && (!t_start || t_state == RUNNING))) return;     /* loading goes on with the run */
    clear_run();
    if (fast_now() != t_fast) { t_fast = !t_fast; read_best(); }
    t_state = RUNNING;
    t_from = std::chrono::steady_clock::now();
    write_current();
}
void bof3_timer_frames(uint32_t frames) { std::lock_guard<std::mutex> lock(t_lock); if (t_state == RUNNING) t_frames += frames; }
void bof3_timer_jump() {
    std::lock_guard<std::mutex> lock(t_lock);
    if (t_state == RUNNING && !t_practice) { t_practice = true; write_current(); }
}
void bof3_timer_event(const char *event) {
    std::lock_guard<std::mutex> lock(t_lock);
    if (t_state != RUNNING) return;
    size_t next = 0;
    while (next < t_split.size() && t_split[next].frames) ++next;
    for (size_t i = 0; i < t_split.size(); ++i) {
        Split &s = t_split[i];
        if (s.frames || s.event != event) continue;
        s.frames = t_frames ? t_frames : 1;
        s.real = real_time();
        s.late = t_ordered && i != next;
        if (i + 1 == t_split.size()) finish(); else write_current();
        return;
    }
}
void bof3_timer_close() { std::lock_guard<std::mutex> lock(t_lock); if (t_state == RUNNING) write_current(); }
std::string bof3_timer_state() { std::lock_guard<std::mutex> lock(t_lock); return state_text() + (t_practice && t_state >= RUNNING ? ", practice" : ""); }
int bof3_timer_corner() { std::lock_guard<std::mutex> lock(t_lock); return t_corner; }

std::vector<Bof3GuideRow> bof3_timer_rows() {
    std::lock_guard<std::mutex> lock(t_lock);
    std::vector<Bof3GuideRow> rows;
    Bof3GuideRow head; head.value = "this run"; head.middle = "best run"; head.live = false;
    rows.push_back(head);
    for (const Split &s : t_split) {
        Bof3GuideRow r; r.label = s.name;
        r.middle = s.best ? clock_text(s.best / rate()) : "-";
        r.value = s.frames ? clock_text(s.frames / rate()) : "-";
        r.help = "Game time." + (s.gold ? " The shortest stretch to here: " + clock_text(s.gold / rate()) + "." : std::string()) + (s.late ? " Out of order in this run." : "");
        rows.push_back(r);
    }
    return rows;
}

/* The box on the picture: the clock or clocks, then the last split and how far ahead or behind the best run it was. */
std::vector<Bof3TimerLine> bof3_timer_lines() {
    std::lock_guard<std::mutex> lock(t_lock);
    std::vector<Bof3TimerLine> lines;
    if (t_state < RUNNING || t_corner == 4) return lines;
    const std::string real = clock_text(real_time()), game = clock_text(t_frames / rate());
    lines.push_back({t_show == 2 ? game : real, t_state == FINISHED ? 2 : 0});
    if (t_show == 3) lines.push_back({"game " + game, 1});
    const Split *last = nullptr;
    for (const Split &s : t_split) if (s.frames && (!last || s.frames >= last->frames)) last = &s;
    if (last) {
        lines.push_back({last->name.substr(0, 18), 1});
        if (last->best && !t_practice) {
            const bool behind = last->frames > last->best;
            lines.push_back({(behind ? "+" : "-") + clock_text((behind ? last->frames - last->best : last->best - last->frames) / rate()), behind ? 4 : 3});
        }
    }
    if (t_practice) lines.push_back({"practice", 4});
    return lines;
}
