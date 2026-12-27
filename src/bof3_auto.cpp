/* Auto save: a save state of this moment when the game closes, or when a phone puts it into the background, and with
 * "Save and resume" straight back there at the next start.
 *
 * It is an ordinary save state of the toolkit in a folder of its own, "auto" inside the folder of the others. So the file is
 * complete or not there at all, a hack, a seed, a room and the disc of another country each have their own, and none of the
 * player's slots, not even the quick save, can be touched. Memory cards are not part of a save state: what is on the card
 * stays. "..._quick.cards" beside it remembers what was on the cards; when that changed since, the card has a newer save
 * than the auto save, and going back to the older moment would invite saving over it. */
#include "bof3_auto.h"
#include "bof3_lifetime.h"
#include "bof3_map.h"
#include "bof3_options.h"
#include "bof3_where.h"
#include "host_osd.h"
#include "host_overlay.h"
#include "input_replay.h"
#include "mod_plugins.h"
#include "psx_rewind.h"
#include "psx_savestate_menu.h"
#include "psx_sdl.h"
#include "savestate.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <thread>

namespace {
namespace fs = std::filesystem;

constexpr uint32_t kGameMode = us(0x80143B90), kChapter = us(0x80146870);
constexpr int kTitleChapter = 16;                      /* the demo and the title after it (bof3_touch.cpp) */
enum { TITLE = 0, LOAD = 1, FIELD = 2, BATTLE = 5 };       /* above LOAD everything is play: talks, shops, menus, fishing */
enum { OFF, SAVE, RESUME };                            /* the choices of the option */
enum { IDLE, ASKED, SAVING, LOADING };
constexpr const char *kSkip = "game.auto_skip";        /* in bof3.ini after "Restart the game": once, the title */
constexpr int kLongest = 4000;                         /* a save waits for the memory card; then the game closes without */

std::atomic<int> s_do{IDLE};
std::atomic<bool> s_playing{false}, s_ended{false}, s_away{false}, s_unpaused{false};
std::atomic<long long> s_stepped{0};
bool s_closing = false, s_practice = false;
uint32_t s_was = 0;                                    /* the toolkit's count of finished saves and loads */
std::string s_folder;                                  /* the one of the player's own states, while the other is in use */

long long now() { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
int wish() { return bof3_option_index("game.auto_save"); }

/* The toolkit keeps its states in one folder; this lends it another. Between the two nothing else may save or load. */
void enter() {
    uint32_t sum = 0, entry = 0;
    savestate_get_integrity(&sum, &entry);
    s_folder = savestate_dir();
    savestate_configure((s_folder + "/auto").c_str(), sum, entry, nullptr, 0);
}
void leave() {
    uint32_t sum = 0, entry = 0;
    savestate_get_integrity(&sum, &entry);
    savestate_configure(s_folder.c_str(), sum, entry, nullptr, 0);
}
bool any() {                                           /* looks without making the folder */
    std::error_code e;
    return *savestate_dir() && fs::is_directory(fs::u8path(std::string(savestate_dir()) + "/auto"), e);
}

/* --- what was on the memory cards. All of these inside enter() and leave(). --- */
fs::path cards_file() {
    char path[600] = "";
    if (!savestate_slot_path(SAVESTATE_QUICK_SLOT, path, sizeof path)) return {};
    return fs::u8path(path).replace_extension(".cards");
}
unsigned long long sum_of_state() {
    uint8_t *data = nullptr;
    size_t size = 0;
    if (!savestate_read_slot(SAVESTATE_QUICK_SLOT, &data, &size) || !data) return 0;
    unsigned long long sum = 0xCBF29CE484222325ull;
    for (size_t i = 0; i < size; ++i) sum = (sum ^ data[i]) * 0x100000001B3ull;
    std::free(data);
    return sum;
}
void keep_cards() {
    const fs::path path = cards_file();
    if (path.empty()) return;
    uint64_t cards[2];
    savestate_cards_now(cards);
    char line[80];
    std::snprintf(line, sizeof line, "%016llx %016llx %016llx\n", sum_of_state(), (unsigned long long)cards[0], (unsigned long long)cards[1]);
    fs::path next = path;
    next += ".new";
    { std::ofstream file(next, std::ios::binary); file << line; if (!file.good()) return; }
    std::error_code e;
    fs::rename(next, path, e);
}
/* False as well when nothing is known: then the state itself tells the game to read the card again. */
bool cards_changed() {
    std::ifstream file(cards_file(), std::ios::binary);
    std::string line;
    unsigned long long state = 0, one = 0, two = 0;
    if (!std::getline(file, line) || std::sscanf(line.c_str(), "%llx %llx %llx", &state, &one, &two) != 3 || state != sum_of_state()) return false;
    uint64_t cards[2];
    savestate_cards_now(cards);
    return cards[0] != one || cards[1] != two;
}

std::string date(long long when) {
    const std::time_t t = (std::time_t)when;
    char text[64] = "";
    if (const std::tm *local = when ? std::localtime(&t) : nullptr) std::strftime(text, sizeof text, "%d %b %Y %H:%M", local);
    return text;
}
long long when() {
    int64_t t = 0;
    return savestate_slot_exists(SAVESTATE_QUICK_SLOT) && savestate_slot_mtime(SAVESTATE_QUICK_SLOT, &t) ? t : 0;
}
std::string refused() {
    char why[256] = "";
    if (savestate_slot_compatible(SAVESTATE_QUICK_SLOT, why, sizeof why)) return "";
    std::fprintf(stderr, "bof3: the auto save does not load: %s\n", why);
    const auto says = [&](const char *word) { return std::strstr(why, word) != nullptr; };
    return says("missing") || says("too_large") || says("header") || says("magic") ? "The auto save is damaged and does not load." : "The auto save is from another version and does not load.";
}

/* Begins at once, in this step; the toolkit does it at the next moment that can be saved. */
bool begin(int what) {
    PSXSavestateStatus status;
    savestate_get_status(&status);
    s_was = status.generation;
    enter();
    if (!(what == SAVING ? savestate_request_save(SAVESTATE_QUICK_SLOT) : savestate_request_load(SAVESTATE_QUICK_SLOT))) { leave(); return false; }
    s_do = what;
    return true;
}
void end() {
    PSXSavestateStatus status;
    savestate_get_status(&status);
    if (status.generation == s_was && status.pending) return;
    const bool ok = status.generation != s_was && status.last_ok, save = s_do == SAVING;
    if (save && ok) keep_cards();
    const std::string from = save ? "" : date(when());
    leave();
    if (save) {
        std::fprintf(stderr, "bof3: auto save %s\n", ok ? "written" : "failed");
        host_osd_push(ok ? "Auto saved" : "The auto save did not work", ok ? 1200 : 4000);
        if (s_away) { bof3_lifetime_close(); bof3_map_close(); }        /* a phone may end the game without another word */
    } else {
        const std::string say = ok ? "Back at your auto save, " + from : std::string("The auto save is damaged and does not load.") + (s_playing ? "" : " The game starts normally.");
        std::fprintf(stderr, "bof3: auto save %s: %s\n", ok ? "loaded" : "not loaded", say.c_str());
        s_practice = ok;
        if (ok) s_playing = true;                      /* it can be in the middle of a conversation, long before the party walks again */
        host_osd_push(say.c_str(), 5000);
    }
    if (s_unpaused.exchange(false)) psx_host_pause_request(1);
    s_do = IDLE;
}

/* The first step of the game. */
void start() {
    if (wish() != RESUME || s_ended) return;
    if (*bof3_note_get(kSkip)) { bof3_note_set(kSkip, ""); return; }
    if (savestate_pending() || g_input_replay_on) return;            /* somebody else already decides where it starts */
    std::string why = "No auto save for this game yet.";
    bool there = false;
    if (any()) {
        enter();
        there = when() != 0;
        if (there) why = refused();
        if (there && why.empty() && cards_changed()) why = "Your memory card has changed since the auto save, so the game starts normally. The settings menu still goes back to the auto save.";
        else if (there && !why.empty()) why += " The game starts normally.";
        leave();
    }
    if (why.empty() && begin(LOADING)) return;
    if (why.empty()) why = "The auto save cannot be loaded right now.";
    std::fprintf(stderr, "bof3: no auto load: %s\n", why.c_str());
    host_osd_push(why.c_str(), 7000);
}

bool ask() {
    if (!bof3_auto_ready() || s_ended || psx_rewind_is_open() || psx_savestate_menu_is_open()) return false;
    if (!psx_host_pause_depth() && now() - s_stepped > 1000) return false;            /* a movie, or the game hangs: it would only wait */
    int idle = IDLE;
    if (!s_do.compare_exchange_strong(idle, ASKED)) return idle != LOADING;
    if (psx_host_pause_request_held()) { s_unpaused = true; psx_host_pause_request(0); }        /* the phone's own panel */
    return true;
}
void forget() {
    int asked = ASKED;
    if (s_do.compare_exchange_strong(asked, IDLE) && s_unpaused.exchange(false)) psx_host_pause_request(1);
}
} // namespace

bool bof3_auto_busy() { return s_do != IDLE; }
bool bof3_auto_ready() { return wish() != OFF && s_playing && !g_input_replay_on; }

void bof3_auto_step() {
    static bool first = true;
    static bool counted = false;
    const uint8_t mode = psx_mod_read_byte(kGameMode);
    s_stepped = now();
    if (first) { first = false; start(); }
    if (mode == TITLE) s_playing = false;
    else if (mode > LOAD) s_playing = psx_mod_read_byte(kChapter) != kTitleChapter;      /* a save state can begin in any of them */
    if (s_do == SAVING || s_do == LOADING) end();
    if (s_do == ASKED && (!s_playing || (!savestate_pending() && !begin(SAVING)))) forget();
    if (!s_practice) return;
    if (counted) { bof3_timer_jump(); s_practice = counted = false; }     /* a save state makes a run practice, once the timer has seen it start */
    else counted = mode == FIELD || mode == BATTLE;
}

bool bof3_auto_quit() {
    static long long from = 0;
    static std::atomic<bool> done{false};
    if (s_closing && !done && now() - from < 1000) return true;      /* a double click on the X */
    if (s_closing || s_away || !ask()) { s_ended = true; return false; }  /* saved, the player insists, or nothing to save: close */
    s_closing = true;
    from = now();
    std::thread([] {
        while (bof3_auto_busy() && now() - from < kLongest) std::this_thread::sleep_for(std::chrono::milliseconds(10));
        if (s_ended) return;
        done = true;
        SDL_Event quit{};
        quit.type = SDL_QUIT;
        SDL_PushEvent(&quit);
    }).detach();
    return true;
}
void bof3_auto_stop() { s_ended = true; }
void bof3_auto_restart() { bof3_auto_stop(); if (wish() == RESUME) bof3_note_set(kSkip, "1"); }

long long bof3_auto_when() {
    if (wish() == OFF || bof3_auto_busy() || !any()) return 0;
    enter();
    const long long t = when();
    leave();
    return t;
}
std::string bof3_auto_refused() {
    if (bof3_auto_busy() || !any()) return "The auto save cannot be loaded right now.";
    enter();
    const std::string why = refused();
    leave();
    return why;
}
bool bof3_auto_load() { return !bof3_auto_busy() && !savestate_pending() && any() && begin(LOADING); }

/* A phone's app is no longer in front: save while the game still runs. Once it is out of sight SDL stops the game, and from then on
 * Android may end it at any time; so the app waits for the file, but never long. Both are called by Android's own thread. */
void bof3_auto_away(bool away) {
    s_away = away;
    if (away) ask();
}
void bof3_auto_wait(int longest) {
    const long long from = now();
    while (bof3_auto_busy() && !s_ended && now() - from < longest) std::this_thread::sleep_for(std::chrono::milliseconds(5));
    forget();
}

#if defined(__ANDROID__)
#include <jni.h>
extern "C" JNIEXPORT void JNICALL Java_org_breathoffire3_companion_GameActivity_nativeAway(JNIEnv *, jclass, jboolean away) { bof3_auto_away(away); }
extern "C" JNIEXPORT void JNICALL Java_org_breathoffire3_companion_GameActivity_nativeSaved(JNIEnv *, jclass, jint longest) { bof3_auto_wait(longest); }
#endif

#if !defined(PSX_NO_DEBUG_TOOLS)
/* Tests only: "away" does what a phone does when the player leaves the app, on a thread of its own; "back" is coming back; anything else
 * answers how long the last "away" waited, -1 while it still does. */
static std::atomic<int> s_waited{0};
static int command(const char *args, char *reply, int cap) {
    if (!std::strcmp(args, "away")) {
        s_waited = -1;
        std::thread([] { const long long from = now(); bof3_auto_away(true); bof3_auto_wait(1500); s_waited = (int)(now() - from); }).detach();
    } else if (!std::strcmp(args, "back")) bof3_auto_away(false);
    std::snprintf(reply, (size_t)cap, "waited %d, busy %d, ready %d", (int)s_waited, bof3_auto_busy(), bof3_auto_ready());
    return 0;
}
static struct Register { Register() { psx_mod_register_command("bof3.auto", command); } } s_register;
#endif
