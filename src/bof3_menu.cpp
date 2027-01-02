/* The in-game settings (Esc, or both sticks pressed): save states, restart, and every option of
 * options/options.json. The toolkit pauses the game and keeps the settings; this file only shows them.
 *
 * It is drawn as pixels on a small canvas that is stretched by a whole number, so it is sharp in any window. */
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <mutex>
#include <string>
#include <vector>

#include "bof3_warp.h"
#include "bof3_achievements.h"
#include "bof3_give.h"
#include "bof3_guide.h"
#include "bof3_lifetime.h"
#include "bof3_map.h"
#include "bof3_scene.h"
#include "bof3_masters.h"
#include "bof3_music.h"
#include "bof3_options.h"
#include "bof3_playtest.h"
#include "bof3_press.h"
#include "bof3_ap.h"
#include "bof3_auto.h"
#include "bof3_rando.h"
#include "bof3_where.h"
#include "bof3_touch.h"
#include "bof3_voice.h"
#include "host_keymap.h"
#include "host_osd.h"
#include "mod_plugins.h"
#include "psx_keybinds.h"
#include "psx_menu_host.h"
#include "psx_sdl.h"
#include "savestate.h"
#if defined(PSX_SDL3)
#include <SDL3/SDL_opengl.h>
#else
#include <SDL_opengl.h>
#endif

#include "bof3_font.inc"

extern "C" int psx_savestate_menu_is_open(void);
extern "C" int savestate_slot_compatible(int slot, char *reason, size_t reason_cap);
extern "C" int psx_rewind_is_open(void);
extern "C" int psx_rewind_toggle(void);
extern "C" int replay_host_fast_forward(void);          /* the fast-forward that F9 locks */
extern "C" void replay_host_set_fast_forward(int enabled);

namespace {

/* ---- colours: the game's own dark plum and sandstone ---- */
constexpr uint32_t rgba(unsigned r, unsigned g, unsigned b, unsigned a = 255) { return a << 24 | b << 16 | g << 8 | r; }
constexpr uint32_t kPanel = rgba(38, 32, 42, 240), kBar = rgba(24, 20, 28, 250), kStone = rgba(168, 156, 128),
                   kStoneDark = rgba(92, 84, 72), kText = rgba(240, 236, 224), kDim = rgba(132, 124, 124),
                   kGold = rgba(248, 200, 96), kSelected = rgba(84, 62, 74), kShade = rgba(0, 0, 0, 110);

enum Act { NONE, UP, DOWN, LEFT, RIGHT, OK, BACK, PREV, NEXT, SAVE, TOGGLE };

struct Row {
    enum Kind { OPTION, ACTION, SLOT, PUPIL, SONG, GUIDE } kind = ACTION;
    const Bof3Option *option = nullptr;
    int number = 0;                     /* what an action does, which slot, or which list of the guide */
    std::string label, value, middle;
    std::string help;
    bool live = true;
    Bof3Pupil pupil;
    int pick = -1;                      /* the master shown for a pupil, not yet chosen */
};
enum Doing { DO_CLOSE = 1, DO_SLOTS, DO_RESTART, DO_QUIT, DO_WARP, DO_BACK, DO_AUTO, DO_TOWN = 100, DO_GIVE = 1000 };    /* DO_GIVE and the kind: a list of things to add */

struct Menu {
    std::mutex mutex;
    const PsxMenuHost *host = nullptr;
    SDL_Window *window = nullptr;
    std::atomic<bool> open{false}, ready{false}, on_saves{false};      /* a phone's own thread asks for these (bof3_touch.cpp) */
    bool dirty = true, restart = false, pad = false;   /* pad: the last input came from a controller */
    int list = 0;                       /* the list of the guide that is open */
    int page = 0, row = 0, top = 0, shown = 1;   /* page 0 is the game page, the last one is the save states */
    std::vector<Row> rows;
    std::string note;
    bool close_up = false;              /* the map page: near the party, and how far it was moved */
    int pan_x = 0, pan_y = 0;
    /* a question over the page */
    std::string question;
    int answer = 0, asked_kind = 0, asked_slot = 0;
    /* signing in: 1 the name, 2 the password */
    int typing = 0;
    std::string typed, user;
    /* a shortcut that is being pressed: which one (-1 none), until when, and why the last try was refused */
    int pressing = -1, on_press = -1;                  /* on_press: its row stands on "Press a button..." */
    Uint64 press_end = 0;
    int press_left = 0;
    std::string press_says;
    Bof3PressCatch caught;
    bool rewind = false;                               /* wanted by a shortcut, once the lock is free */
    /* a held pad button repeats */
    Act held = NONE;
    Uint64 repeat_at = 0;
    int stick_x = 0, stick_y = 0;
    bool finger = false;                               /* one is down, and it went down in this menu */
    /* canvas */
    int w = 0, h = 0, scale = 1;
    std::vector<uint32_t> px;
    std::vector<unsigned> thumb;
    int thumb_slot = -1;
    /* GL */
    GLuint program = 0, vao = 0, texture = 0, clock = 0, caption = 0, map = 0;
    GLint place_of_t = 0;                              /* the picture, in the shader */
};
Menu &m = *new Menu;                    /* never destroyed: a phone still asks while the game ends */

#if defined(__ANDROID__)
constexpr const char *kYes = "OK";
#else
constexpr const char *kYes = "Enter";
#endif

/* A phone in the player's hands: rows that a finger can hit, and letters as large on a screen of many dots as on one of few. */
#if defined(__ANDROID__)
bool by_touch() { return !m.pad; }
bool upright() { return bof3_touch_below() != 0; }     /* the touch buttons lie under the picture; sideways they are gone while this is open (TouchLayout.java) */
float dots() { return m.window ? SDL_GetDisplayContentScale(SDL_GetDisplayForWindow(m.window)) : 0; }      /* in one of Android's own points */
#elif !defined(PSX_NO_DEBUG_TOOLS)
struct { float dots = 0; bool upright = false; } s_phone;      /* the test at the end of this file plays a phone */
bool by_touch() { return s_phone.dots > 0; }
bool upright() { return s_phone.upright; }
float dots() { return s_phone.dots; }
#else
constexpr bool by_touch() { return false; }
constexpr bool upright() { return false; }
constexpr float dots() { return 0; }
#endif
int page_count() { return bof3_page_count() + 3 + bof3_masters_on() + 2 * bof3_guide_on() + bof3_stats_page_on(); }
int slots_page() { return page_count() - 1; }
int jukebox_page() { return slots_page() - 1; }
int stats_page() { return bof3_stats_page_on() ? jukebox_page() - 1 : -1; }
int map_page() { return bof3_guide_on() ? jukebox_page() - 1 - bof3_stats_page_on() : -1; }
int guide_page() { return bof3_guide_on() ? map_page() - 1 : -1; }
int list_above(int list) { return m.page == guide_page() && list >= kGuideSkill && list < kGuidePlace ? kGuideSkills : 0; }     /* where Back leads */
int masters_page() { return bof3_masters_on() ? bof3_page_count() + 1 : -1; }
const char *page_label(int p) {
    return p == 0 ? "Menu" : p == slots_page() ? "Saves" : p == masters_page() ? "Masters" : p == guide_page() ? "Guide" : p == map_page() ? "Map" : p == stats_page() ? "Stats" : p == jukebox_page() ? "Jukebox" : bof3_page_label(p - 1);
}

int page_called(const char *label) {
    for (int p = 0; p < bof3_page_count(); ++p) if (!std::strcmp(bof3_page_label(p), label)) return p + 1;
    return -1;
}
int achievements_page() { return page_called("RetroAchievements"); }
int cheats_page() { return page_called("Cheats"); }

/* ---- values ---- */
std::string value_of(const Bof3Option &o) {
    if (o.own) return bof3_option_get(o.id);
    char text[256] = "";
    if (!m.host->setting_get || !m.host->setting_get(o.id, text, sizeof text)) return o.def;
    if (!std::strcmp(o.id, "video.window_width") && !std::strcmp(text, "0")) return "";
    return text;
}
int percent(const std::string &raw) { return (std::atoi(raw.c_str()) * 100 + 16383) / 32767; }
int choice_of(const Bof3Option &o, const std::string &value) {
    if (o.stick) {                                      /* the launcher and a player's own hand write 20% as 6553 or 6554 */
        for (int i = 0; i < o.count; ++i) if (percent(value) == percent(o.values[i])) return i;
        return -1;
    }
    for (int i = 0; i < o.count; ++i)
        if (value == o.values[i]) return i;
    char *end = nullptr;                                /* 0.50 and 0.5 are the same */
    const double number = std::strtod(value.c_str(), &end);
    if (o.bare && end != value.c_str() && !*end)
        for (int i = 0; i < o.count; ++i)
            if (*o.values[i] && std::strtod(o.values[i], &end) == number && !*end) return i;
    return -1;
}
/* ---- the shortcuts of the controller: a choice of the list, or what was pressed (bof3_press.h) ---- */
enum { SAVES, FAST, REWIND, QUICK_SAVE, QUICK_LOAD, NEXT_STEP, GUIDE, RUN, kShortcuts };        /* the toolkit knows the first three and listens for their lists */
constexpr const char *kShortcut[kShortcuts][2] = {{"hotkeys.save_state_menu_pad", "shortcuts.save_states"}, {"hotkeys.fast_forward_pad", "shortcuts.fast_forward"}, {"hotkeys.rewind_pad", "shortcuts.rewind"},
    {"hotkeys.quick_save_pad", "shortcuts.quick_save"}, {"hotkeys.quick_load_pad", "shortcuts.quick_load"},
    {"hotkeys.next_step_pad", "shortcuts.next_step"}, {"hotkeys.guide_pad", "shortcuts.guide"}, {"hotkeys.run_pad", "shortcuts.run"}};
int shortcut_of(const Bof3Option *o) {
    for (int s = 0; o && s < kShortcuts; ++s) if (!std::strcmp(o->id, kShortcut[s][0])) return s;
    return -1;
}
const Bof3Option &shortcut(int s) { return *bof3_option_find(kShortcut[s][0]); }
/* The line in bof3.ini. It counts while the list says "Off": who chooses something else there, in the launcher too, gets that. */
std::string pressed_line(int s) {
    const std::string line = value_of(shortcut(s)) == "0" ? bof3_note_get(kShortcut[s][1]) : "";
    return bof3_press_read(line).empty() ? "" : line;
}
/* What has to be pressed for it, whoever listens. */
Bof3Presses presses_of(int s) {
    if (const std::string line = pressed_line(s); !line.empty()) return bof3_press_read(line);
    const std::string value = value_of(shortcut(s));
    return value.compare(0, 4, "key ") ? bof3_press_of(std::atoi(value.c_str())) : bof3_press_read("|" + value);
}
bool usable(const Bof3Option &o) {
    if (bof3_hack_blocks(&o)) return false;
    if (!o.when) return true;
    const Bof3Option *other = bof3_option_find(o.when);
    const std::string all = std::string("|") + o.when_values + "|";
    return all.find("|" + value_of(*other) + "|") != std::string::npos;
}
/* "Stretched" is the toolkit's own setting. bof3.ini is what counts, so it follows at the start and after every change. */
void stretch() {
    if (!m.host || !m.host->setting_get || !m.host->setting_set || !m.host->setting_reset) return;
    char text[64] = "";
    const bool now = m.host->setting_get("video.base_aspect", text, sizeof text) && !std::strcmp(text, "16:9"), want = !std::strcmp(bof3_option_get("picture.shape"), "stretch");
    if (want && !now) m.host->setting_set("video.base_aspect", "16:9");
    else if (!want && now) m.host->setting_reset("video.base_aspect");
}
void set_value(const Bof3Option &o, const std::string &value) {
    if (o.own) {
        const int done = bof3_option_set(o.id, value.c_str());
        if (!std::strcmp(o.id, "archipelago.enabled") || !std::strcmp(o.id, "sound.delay")) { m.restart = true; m.note = "Starts working after a restart."; }
        if (!std::strncmp(o.id, "randomizer.", 11)) { m.restart = true; m.note = "Starts a new game when the game restarts."; }
        if (!std::strcmp(o.id, "picture.shape")) stretch();
        if (done == 2) m.note = "Not saved: bof3.ini is in use or write-protected.";
        return;
    }
    const int done = value.empty() ? m.host->setting_reset(o.id) : m.host->setting_set(o.id, value.c_str());
    if (done == PSX_MENU_SETTING_AT_RESTART) { m.restart = true; m.note = "Starts working after a restart."; }
    else if (done == PSX_MENU_SETTING_REFUSED) m.note = "This cannot be changed right now.";
}

/* The master shown for a pupil: what they bring, and the next lesson of the one studied with now. */
void describe(Row &r) {
    bool ready = false;
    const std::string lesson = bof3_master_lesson(r.pupil, &ready);
    r.value = bof3_master_name(r.pick);
    if (r.pick != r.pupil.master) r.help = bof3_master_effect(r.pick) + " " + (m.pad ? "A" : kYes) + ": study here from now on.";
    else if (ready) { r.value += " !"; r.help = lesson + " " + (m.pad ? "A" : kYes) + ": learn it."; }
    else if (bof3_masters_met().empty()) r.help = "You have not met a master yet. Once one takes you as a pupil, you find them here.";
    else r.help = bof3_master_effect(r.pick) + (lesson.empty() ? "" : " " + lesson);
}

void build() {
    m.rows.clear();
    const auto action = [](int what, const char *label, const char *help, bool live = true) {
        Row r; r.number = what; r.label = label; r.help = help; r.live = live; m.rows.push_back(r);
    };
    if (m.page == 0 && m.list) {
        action(DO_BACK, "Back", "");
        for (const Bof3Town &t : bof3_warp_towns()) action(DO_TOWN + t.number, t.name, "Takes the party there.");
    } else if (m.page == 0) {
        action(DO_CLOSE, "Back to the game", "");
        if (bof3_warp_on()) {
            const bool here = bof3_warp_ready(), towns = !bof3_warp_towns().empty();
            action(DO_WARP, "Warp", !here ? "Works while the party walks around on the world map." : !towns
                ? "Not at this point of the story: the towns behind you are closed for now." : "Takes the party to a town it has been to.", here && towns);
        }
        action(DO_SLOTS, "Save states", "Keep a moment and come back to it. The game's own saves at the diary are separate.");
        if (const std::time_t t = (std::time_t)bof3_auto_when()) {
            char text[64] = "";
            if (const std::tm *local = std::localtime(&t)) std::strftime(text, sizeof text, "%d %b %Y  %H:%M", local);
            action(DO_AUTO, "Auto save", "Goes back to where the last auto save was made.");
            m.rows.back().value = text;
        }
        action(DO_RESTART, "Restart the game", m.restart
            ? "Some of your changes start working after a restart. Save first: the game starts from the title."
            : "Starts again from the title. Save first.");
        action(DO_QUIT, "Quit", bof3_auto_ready() ? "Makes an auto save and closes the game." : "Closes the game. Save first.");
    } else if (m.page == masters_page()) {
        for (const Bof3Pupil &p : bof3_masters_ready() ? bof3_pupils() : std::vector<Bof3Pupil>()) {
            Row r; r.kind = Row::PUPIL; r.pupil = p; r.pick = p.master; r.label = p.name;
            describe(r);
            m.rows.push_back(r);
        }
        if (m.rows.empty()) action(0, "Not now", "Masters can be changed while the party walks around, not in battles, scenes or shops.", false);
    } else if (m.page == guide_page() || m.page == stats_page()) {
        const bool guide = m.page == guide_page();
        if (m.list) { Row r; r.kind = Row::GUIDE; r.label = guide ? list_above(m.list) ? "Back to the skills" : "Back to the guide" : "Back to the numbers"; m.rows.push_back(r); }
        for (const Bof3GuideRow &g : guide ? bof3_guide_rows(m.list) : bof3_stats_rows(m.list)) {
            Row r; r.kind = Row::GUIDE; r.number = g.open; r.label = (m.list ? "  " : "") + g.label; r.value = g.value; r.help = g.help; r.live = g.live; r.middle = g.middle;
            m.rows.push_back(r);
        }
    } else if (m.page == map_page()) {                /* a picture, no rows */
    } else if (m.page == jukebox_page()) {
        const int chosen = bof3_jukebox_song(), now = bof3_song_now();
        for (int i = 0; i <= bof3_song_count(); ++i) {
            if (i && !bof3_song_playable(i)) continue;
            Row r; r.kind = Row::SONG; r.number = i; r.live = bof3_jukebox_ready();
            r.label = i ? std::string(i < 10 ? "  " : i < 100 ? " " : "") + std::to_string(i) + "  " + bof3_song_name(i) : "The music of the place";
            r.value = i == chosen ? "chosen" : i && i == now ? "now" : i && bof3_song_in_pack(i) ? "from your pack" : "";
            r.help = !r.live ? "Songs can be chosen while the party walks around, not in battles, scenes or shops."
                   : i ? "Plays when you go back to the game, and goes on in the next places until you stop it here. Battles and scenes keep their own."
                   : "Stops the jukebox.";
            m.rows.push_back(r);
        }
    } else if (m.page == slots_page()) {
        const int count = m.host->state_slot_count ? m.host->state_slot_count() : 0;
        for (int i = 0; i < count; ++i) {
            Row r; r.kind = Row::SLOT; r.number = i; r.label = "Slot " + std::to_string(i + 1);
            long long when = 0;
            if (m.host->state_info(i, &when)) {
                const std::time_t t = (std::time_t)when;
                char text[64] = "Saved";
                if (const std::tm *local = when ? std::localtime(&t) : nullptr) std::strftime(text, sizeof text, "%d %b %Y  %H:%M", local);
                r.value = text;
            } else { r.value = "Empty"; r.live = false; }
            m.rows.push_back(r);
        }
    } else if (m.page == cheats_page() && m.list) {
        action(DO_BACK, "Back", "");
        const int kind = m.list - DO_GIVE;
        for (const Bof3Gift &g : bof3_gifts(kind)) {
            action(g.number, g.name.c_str(), kind == kGiveKinds - 1 ? "Puts it into the Skill Notes. At a camp anyone in the party can learn it from there, for one Skill Ink." : "Puts one into the bag.");
            if (g.has) m.rows.back().value = std::to_string(g.has);
        }
    } else {
        for (int i = 0; i < bof3_option_count(); ++i) {
            const Bof3Option *o = bof3_option(i);
            if (o->page != m.page - 1) continue;
            if (o->not_in & kGame && o->not_in & GAME_USA) continue;       /* made for the disc of another country */
#if defined(__ANDROID__)
            if (o->desktop) continue;
#else
            if (o->desktop && dots() > 0) continue;
#endif
            Row r; r.kind = Row::OPTION; r.option = o; r.label = o->label; r.help = o->help; r.live = usable(*o);
            const std::string value = bof3_hack_blocks(o) ? o->def : value_of(*o);
            const int at = choice_of(*o, value);
            r.value = at >= 0 ? o->labels[at] : o->stick ? std::to_string(percent(value)) + "%" : value;
            if (const int s = shortcut_of(o); s >= 0) {
                if (const std::string line = pressed_line(s); m.on_press == s) r.value = "Press a button...";
                else if (!line.empty()) r.value = bof3_press_label(line);
                r.help = std::string(by_touch() ? "Tap the middle of the value" : m.pad ? "A" : kYes) + ": press the button or key you want, or two together. Left and right: the usual ones. A back button that copies another one counts as that one.";
            }
            if (!o->count) {                            /* the seed: written in the launcher, drawn anew here */
                r.value = value.empty() ? "a new one" : value.size() > 24 ? value.substr(0, 22) + ".." : value;
                r.help = "Left or right makes up a new one. The same seed with the same choices is the same game for everybody. The launcher takes a seed of a friend.";
                if (std::strcmp(o->id, "randomizer.seed")) { r.live = false; r.help = "Set in the launcher."; if (value.empty()) r.value = "not set"; }
            }
            if (!m.list) m.rows.push_back(r);
        }
        if (m.page == cheats_page() && bof3_give_on())
            for (int kind = 0; kind < kGiveKinds; ++kind)
                action(DO_GIVE + kind, bof3_give_label(kind), bof3_give_ready() ? "Opens the list." : "Works while the party walks around, not in battles, scenes or shops.", bof3_give_ready());
        if (m.page == page_called("Archipelago"))
            for (const Bof3GuideRow &g : bof3_ap_rows()) { Row r; r.kind = Row::GUIDE; r.label = g.label; r.value = g.value; r.help = g.help; m.rows.push_back(r); }
        if (m.page == achievements_page()) {
            if (m.list) { Row r; r.kind = Row::GUIDE; r.label = "Back"; m.rows.push_back(r); }
            for (const Bof3GuideRow &g : bof3_achievement_rows(m.list)) {
                Row r; r.kind = Row::GUIDE; r.number = g.open; r.label = (m.list ? "  " : "") + g.label; r.value = g.value; r.help = g.help; r.live = g.live;
                m.rows.push_back(r);
            }
        }
    }
    m.row = std::clamp(m.row, 0, std::max(0, (int)m.rows.size() - 1));
    m.dirty = true;
}

/* ---- drawing ---- */
void fill(int x, int y, int w, int h, uint32_t c) {
    const unsigned a = c >> 24;
    for (int j = std::max(0, y); j < std::min(m.h, y + h); ++j)
        for (int i = std::max(0, x); i < std::min(m.w, x + w); ++i) {
            uint32_t &d = m.px[(size_t)j * m.w + i];
            d = a == 255 || !(d >> 24) ? c : rgba(((c & 255) * a + (d & 255) * (255 - a)) / 255,
                ((c >> 8 & 255) * a + (d >> 8 & 255) * (255 - a)) / 255, ((c >> 16 & 255) * a + (d >> 16 & 255) * (255 - a)) / 255,
                std::max(a, d >> 24));
        }
}
int width(const std::string &s, int size = 1) { return (int)s.size() * 8 * size; }
std::string cut(const std::string &s, int room) { return width(s) <= room ? s : s.substr(0, (size_t)std::max(3, room / 8 - 2)) + ".."; }
#if !defined(PSX_NO_DEBUG_TOOLS)
struct Said { int x, y, w, h; std::string text; };
std::vector<Said> *s_said = nullptr;                   /* a test wants to know what stands where */
#endif
void write(int x, int y, const std::string &s, uint32_t c, int size = 1) {
#if !defined(PSX_NO_DEBUG_TOOLS)
    if (s_said && s.find_first_not_of(' ') != std::string::npos) {
        const int first = (int)s.find_first_not_of(' '), last = (int)s.find_last_not_of(' ');
        s_said->push_back({x + first * 8 * size, y, (last - first + 1) * 8 * size, 8 * size, s});
    }
#endif
    for (const char ch : s) {
        if (ch > 32 && ch < 127)
            for (int row = 0; row < 8; ++row)
                for (int col = 0; col < 8; ++col)
                    if (kFont[ch - 32][row] >> col & 1) fill(x + col * size, y + row * size, size, size, c);
        x += 8 * size;
    }
}
std::vector<std::string> wrap(const std::string &s, size_t across) {
    std::vector<std::string> lines(1);
    size_t at = 0;
    while (at < s.size()) {
        const size_t space = std::min(s.find(' ', at), s.size());
        std::string word = s.substr(at, space - at);
        if (!lines.back().empty() && lines.back().size() + 1 + word.size() > across) lines.emplace_back();
        if (!lines.back().empty()) lines.back() += ' ';
        while (word.size() > across && across) {           /* an address longer than the line goes on behind a dot */
            const size_t dot = word.rfind('.', across - 1), end = dot == std::string::npos ? across : dot + 1;
            lines.back() += word.substr(0, end);
            word.erase(0, end);
            lines.emplace_back();
        }
        lines.back() += word;
        at = space + 1;
    }
    return lines;
}
constexpr int kHelp = 60;
constexpr int kThumbW = 128, kThumbH = 96;     /* the toolkit gives this size only (savestate.h) */
/* Where everything lies. The rows end at `edge`; on a phone held sideways the help has a column of its own beside them. */
struct Shape { int x, w, left, edge, head, foot, row; } shape = {0, 0, 0, 0, 54, 24, 16};     /* asked for before the first picture: the mouse moves while the menu opens */
struct Tab { int x, w; };
std::vector<Tab> g_tabs;
struct Spot { int x, y, w, h; Act act; };              /* the menu's own buttons, for a finger */
std::vector<Spot> g_spots;
struct { int x = 0, y = 0, w = 0, h = 0; } g_map;       /* where the map goes; it is drawn in the dots of the screen, not of the letters */

int scale_for(int fb_w, int fb_h) {
    const int scale = std::max(1, std::min((fb_h + 60) / 300, fb_w / 300));
    /* Many dots on a small screen: letters of twelve points, where there is room for them. */
    return dots() > 0 ? std::max(scale, std::min({(int)(1.5f * dots() + 0.5f), fb_w / 320, fb_h / 236})) : scale;
}

/* The words beside the map, or under it where the panel is narrow. */
void paint_map(int x, int right, int top, int low, int) {
    const Bof3MapText t = bof3_map_text();
    const bool beside = right - x >= 400 && m.w > m.h;
    const int column = beside ? 150 : right - x, text_x = beside ? right - column + 12 : x + 10;
    const int kinds = !!t.chests.all + !!t.bags.all + !!t.cupboards.all + !!t.spots.all + !!t.genes.all + !!t.others.all + !!t.skills.all;
    int y = beside ? top + 10 : low - 22 - 12 * std::max(3, kinds);
    g_map = {x, top, beside ? right - column - x : right - x + 10, (beside ? low : y - 6) - top};
    if (t.empty) { g_map.w = 0; write(x + 10, top + 12, m.host && bof3_map_places().empty() ? "Walk around in a game, and it fills in." : t.soon ? "It starts once you walk around here." : "Nothing to show here.", kDim); return; }
    const auto line = [&](const std::string &s, uint32_t c) { write(text_x, y, s, c); y += 12; };
    for (const auto &s : wrap(t.name, beside ? 17 : 200)) line(s, kGold);
    if (beside) y += 6;
    const auto count = [&](const char *what, const Bof3Found &f) {
        if (!f.all) return;
        const std::string n = std::to_string(f.had) + " of " + std::to_string(f.all);
        write(text_x, y, what, kText);
        write(beside ? right - width(n) : text_x + 120, y, n, f.had == f.all ? kDim : kText);
        y += 12;
    };
    count("Chests", t.chests); count("Bags", t.bags); count("Cupboards", t.cupboards); count("Hidden", t.spots); count("Genes", t.genes); count("Others", t.others); count("Skills", t.skills);
    if (!beside) return;
    y += 8;
    const auto sign = [&](uint32_t c, const char *what) { if (y + 12 > low) return; fill(text_x, y - 1, 9, 9, kBar); fill(text_x + 1, y, 7, 7, c); write(text_x + 16, y, what, kDim); y += 13; };
    if (t.here) sign(rgba(226, 58, 58), "You");
    const auto any = [&](Bof3Kind k) { return t.kinds >> k & 1; };
    if (any(BOF3_CHEST)) sign(rgba(255, 204, 72), "Chest");
    if (any(BOF3_BAG)) sign(rgba(214, 160, 100), "Bag");
    if (any(BOF3_CUPBOARD)) sign(rgba(120, 214, 120), "Cupboard");
    if (any(BOF3_GENE)) sign(rgba(186, 124, 255), "Dragon gene");
    if (any(BOF3_OTHER)) sign(rgba(255, 130, 190), "Other thing");
    if (t.chests.all || t.bags.all || t.cupboards.all || t.genes.all || t.others.all) sign(rgba(150, 142, 130), "Emptied, taken");
    sign(rgba(255, 150, 60), "New way"); sign(rgba(96, 180, 246), "Known way");
}

void paint_press();
void paint(int fb_w, int fb_h) {
    if (m.on_press >= 0 && (m.rows.empty() || shortcut_of(m.rows[m.row].option) != m.on_press)) { m.on_press = -1; build(); }      /* another line was chosen */
    m.scale = scale_for(fb_w, fb_h);
    m.w = fb_w / m.scale; m.h = fb_h / m.scale;
    m.px.assign((size_t)m.w * m.h, kShade);
    const bool slots = m.page == slots_page(), touch = by_touch(), wide = touch && !upright(), split = wide && m.w >= 480;
    const int side = wide && m.w * 10 > m.h * 19 ? 24 : 4;             /* the round corners and the camera of a long phone */
    const bool map = m.page == map_page();
    const int w = std::min(m.w - 2 * side, split || map ? 640 : 440), x = (m.w - w) / 2, left = x + 14, right = x + w - 14;
    const int edge = split ? left + (right - left) * 62 / 100 : right, head = touch ? 28 : 54, foot = wide ? 28 : 24, row = wide ? 22 : touch ? 20 : 16;
    shape = {x, w, left, edge, head, foot, row};
    g_spots.clear();
    const auto button = [](int bx, int by, int bw, int bh, const char *text, Act act, bool lit = false) {
        fill(bx, by, bw, bh, lit ? kGold : kStoneDark); fill(bx + 1, by + 1, bw - 2, bh - 2, kSelected);
        write(bx + (bw - width(text)) / 2, by + (bh - 8) / 2, text, lit ? kGold : kText);
        g_spots.push_back({bx, by, bw, bh, act});
    };
    for (int j = 0; j < m.h; ++j) std::fill_n(m.px.begin() + (size_t)j * m.w + x, w, j < (touch ? head : 30) || j >= m.h - foot ? kBar : kPanel);
    fill(x, 0, 1, m.h, kStoneDark); fill(x + 1, 0, 1, m.h, kStone); fill(x + w - 2, 0, 1, m.h, kStone); fill(x + w - 1, 0, 1, m.h, kStoneDark);
    if (touch) {
        button(x + 4, 3, 32, head - 6, "<", PREV);
        button(x + w - 36, 3, 32, head - 6, ">", NEXT);
    } else {
        write(left, 8, "SETTINGS", kGold, 2);
        if (m.restart) write(right - width("Restart to apply"), 12, "Restart to apply", kDim);
        else if (const std::string playing = (bof3_rando_on() ? "Seed " + bof3_rando_seed() : std::string(bof3_hack_name())).substr(0, (size_t)(right - left - 144) / 8); !playing.empty()) write(right - width(playing), 12, playing, kDim);
        fill(x + 2, 30, w - 4, 1, kStoneDark);
    }
    /* tabs */
    g_tabs.clear();
    const int pages = page_count(), tabs = touch ? x + 44 : left, tabs_end = touch ? x + w - 44 : right, tabs_y = touch ? 9 : 37;
    int total = 0;
    for (int p = 0; p < pages; ++p) total += width(page_label(p));
    int gap = (tabs_end - tabs - total) / std::max(1, pages - 1), first = 0, last = pages - 1;
    if (gap < 8) {                                   /* too many for the panel: the ones around the chosen page */
        gap = 10;
        const int room = tabs_end - tabs - (touch ? 0 : 24);
        int used = width(page_label(m.page));
        for (first = last = m.page;;) {
            const int before = first > 0 ? gap + width(page_label(first - 1)) : 1 << 20, after = last < pages - 1 ? gap + width(page_label(last + 1)) : 1 << 20;
            if (used + after <= room && (last - m.page <= m.page - first || used + before > room)) { used += after; ++last; }
            else if (used + before <= room) { used += before; --first; }
            else break;
        }
        if (first > 0 && !touch) write(left, tabs_y, "<", kDim);
        if (last < pages - 1 && !touch) write(right - 8, tabs_y, ">", kDim);
    }
    int tx = tabs + (first > 0 && !touch ? 14 : 0);
    for (int p = 0; p < pages; ++p) {
        if (p < first || p > last) { g_tabs.push_back({-1000, 0}); continue; }
        const std::string name = page_label(p);
        write(tx, tabs_y, name, p == m.page ? kGold : kText);
        if (p == m.page) fill(tx, tabs_y + 10, width(name), 1, kGold);
        g_tabs.push_back({tx, width(name)});
        tx += width(name) + std::min(gap, 24);
    }
    fill(x + 2, touch ? head - 1 : 50, w - 4, 1, kStoneDark);
    /* rows */
    const int help_x = split ? edge + 22 : left;
    const size_t help_across = (size_t)std::max(8, (right - help_x) / 8);
    std::vector<std::string> help;
    int help_h = split ? 0 : slots ? kThumbH + 12 : kHelp;
    if (map) { paint_map(x + 4, right, head, m.h - foot, help_h = 0); }
    if (!slots && !m.rows.empty()) {                 /* room for the longest text of the page, and for a note under it */
        const Row &r = m.rows[m.row];
        std::string say = r.help;
        if (r.option && bof3_hack_blocks(r.option)) say = (r.option->not_in & kGame) ? "Only in the American game: it needs the English texts or the numbers of that disc." : std::string("Not with ") + bof3_hack_name() + (bof3_rando_on() && r.option->clash == 2 ? "." : r.option->clash == 1 ? ", which brings its own changes." : ": only for the original English game.");
        else if (r.option && !r.live) say = std::string("Needs \"") + bof3_option_find(r.option->when)->label + "\". " + say;
        help = wrap(say, help_across);
        size_t most = help.size();
        for (const Row &other : m.rows) most = std::max(most, wrap(other.help, help_across).size());
        if (!split) help_h = std::max(help_h, std::min(17 + 11 * (int)most, m.h - head - foot - 6 - 4 * row));
    }
    const int count = (int)m.rows.size();
    m.shown = std::max(1, (m.h - head - foot - help_h - 6) / row);
    if (m.row < m.top) m.top = m.row;
    if (m.row >= m.top + m.shown) m.top = m.row - m.shown + 1;
    m.top = std::clamp(m.top, 0, std::max(0, count - m.shown));
    for (int i = m.top; i < std::min(count, m.top + m.shown); ++i) {
        const Row &r = m.rows[i];
        const int y = head + (i - m.top) * row;
        const bool on = i == m.row;
        if (on) fill(left - 6, y, edge - left + 12, row, kSelected);
        if (on) { fill(left - 6, y, edge - left + 12, 1, kGold); fill(left - 6, y + row - 1, edge - left + 12, 1, kGold); }
        const uint32_t c = !r.live ? kDim : on ? kGold : kText;
        const int from = left + (r.option && r.option->when ? 12 : 0), room = edge - from - 8, middle_x = edge - 96 - width(r.middle);
        const std::string arrows = "< " + r.value + " >";
        std::string label = r.label, v = on && (r.kind == Row::OPTION || r.kind == Row::PUPIL) && r.live ? arrows : r.value;
        int label_y = y + (row - 8) / 2, value_y = label_y;
        if (touch && (width(label) + width(v) > room || (!r.middle.empty() && from + width(label) + 8 > middle_x))) {     /* a line of its own for each */
            label_y = y + (row - 18) / 2; value_y = label_y + 10;
            label = cut(label, room); v = cut(v, room);
        } else if (!v.empty()) {                         /* a narrow picture: without the arrows, and then a shorter name */
            if (width(label) + width(v) > room) v = cut(r.value, room - 40);
            label = cut(label, room - width(v));
        }
        if (!r.middle.empty() && label_y == value_y) label = cut(label, middle_x - 8 - from);
        write(from, label_y, label, c);
        write(edge - width(v), value_y, v, c);
        if (!r.middle.empty()) write(middle_x, value_y, r.middle, c);
    }
    if (touch && count > m.shown) {                      /* how much more there is: a finger slides the list */
        const int track = m.shown * row, thumb = std::max(16, track * m.shown / count);
        fill(edge + 8, head, 3, track, kStoneDark); fill(edge + 8, head + (track - thumb) * m.top / (count - m.shown), 3, thumb, kGold);
    } else if (!touch) {
        if (m.top > 0) write(right + 2, head, "^", kStone);
        if (m.top + m.shown < count) write(right + 2, head + (m.shown - 1) * row + 6, "v", kStone);
    }
    /* help */
    int y = split ? head : m.h - foot - help_h;
    if (map) {} else if (split) fill(edge + 15, head, 1, m.h - head - foot, kStoneDark); else fill(left, y, right - left, 1, kStoneDark);
    y += 6;
    if (slots) {
        if (m.thumb_slot != m.row) {
            m.thumb.assign(kThumbW * kThumbH, 0);
            m.thumb_slot = m.row;
            if (!m.host->state_thumb(m.row, m.thumb.data(), kThumbW, kThumbH)) m.thumb.clear();
        }
        fill(help_x, y, kThumbW, kThumbH, kBar);
        for (int j = 0; j < kThumbH && !m.thumb.empty(); ++j)
            for (int i = 0; i < kThumbW; ++i) {
                const unsigned p = m.thumb[j * kThumbW + i];
                if (y + j < m.h && help_x + i < m.w) m.px[(size_t)(y + j) * m.w + help_x + i] = rgba(p >> 16 & 255, p >> 8 & 255, p & 255);
            }
        if (m.thumb.empty()) write(help_x + (kThumbW - 40) / 2, y + (kThumbH - 8) / 2, "Empty", kDim);
        const int text_x = split ? help_x : help_x + kThumbW + 12, across = (right - text_x) / 8;
        int ty = split ? y + kThumbH + 8 : y;
        const auto note = m.note.empty() ? std::vector<std::string>() : wrap(m.note, across);
        if (split && !note.empty()) for (const auto &line : note) { write(text_x, ty, line, kGold); ty += 11; }       /* no room for both */
        else {
            for (const auto &line : wrap(!m.host->state_available() ? "Save states are not available right now." : split ? "The game's own saves are safer to keep for long."
                                         : "A save state keeps the exact moment. The game's own saves at the diary are safer to keep for long.", across))
                { write(text_x, ty, line, kText); ty += 11; }
            for (const auto &line : note) { write(text_x, ty + 8, line, kGold); ty += 9; }
        }
    } else if (!m.rows.empty()) {
        const auto note = m.note.empty() ? std::vector<std::string>() : wrap(m.note, help_across);
        const int end = m.h - foot - 11 * (int)note.size();
        int ty = y;
        for (const auto &line : help) { if (ty + 8 < end) write(help_x, ty, line, kText); ty += 11; }
        for (size_t i = 0; i < note.size(); ++i) write(help_x, end + 11 * (int)i, note[i], kGold);
    }
    /* foot */
    fill(x + 2, m.h - foot, w - 4, 1, kStoneDark);
    if (wide) {
        const Row *r = m.rows.empty() ? nullptr : &m.rows[m.row];
        int bx = right + 8;
        const auto add = [&](const char *text, Act act) { const int bw = width(text) + 24; bx -= bw; button(bx, m.h - foot + 4, bw, foot - 7, text, act); bx -= 8; };
        add(m.list ? "Back" : "Close", m.list ? BACK : TOGGLE);
        if (slots && m.host->state_available()) { add("Save here", SAVE); if (r && r->live) add("Load", OK); }
        else if (r && r->kind == Row::PUPIL && r->live) add(kYes, OK);
        else if (r && r->live && shortcut_of(r->option) >= 0) add("Press a button", OK);
        else if (map) add(m.close_up ? "All of it" : "Closer", OK);
        const std::string hint = m.restart ? "Restart to apply" : count > m.shown ? "Slide for more" : "";
        if (left + width(hint) < bx) write(left, m.h - foot + 10, hint, kDim);
    } else {
        const std::string say = map ? (touch ? "Tap: closer or all of it. Slide to move" : m.pad ? (m.close_up ? "A: all of it   D-pad: move   B: back" : "A: closer   L1/R1: page   B: back") : m.close_up ? "Enter: all of it   Arrows: move   Esc: back" : "Enter: closer   Q/E: page   Esc: back") : touch ? (m.restart ? "Restart to apply" : slots ? "Tap a slot, then Load or Save" : "Tap a line, or use the buttons")
                              : m.pad ? (slots ? "A: load   X: save   L1/R1: page   B: back" : "D-pad: choose   L1/R1: page   B: back") : slots ? "Enter: load   S: save   Q/E: page   Esc: back" : "Arrows: choose   Q/E: page   Esc: back";
        write(left, m.h - foot + 8, say, kDim);
    }
    if (m.pressing >= 0) paint_press();
    /* signing in */
    if (m.typing) {
        const int qw = std::min(330, m.w - 8), qh = 96, qx = (m.w - qw) / 2, qy = touch ? 4 : (m.h - qh) / 2;      /* above the phone's keyboard */
        g_spots.clear();
        fill(qx - 2, qy - 2, qw + 4, qh + 4, kStone); fill(qx, qy, qw, qh, kBar);
        write(qx + 14, qy + 10, m.typing == 1 ? "Your name on retroachievements.org" : "Password", kGold);
        std::string shown = m.typing == 2 ? std::string(m.typed.size(), '*') : m.typed;
        if (m.typing == 2 && m.pad && !m.typed.empty()) shown.back() = m.typed.back();
        if (shown.size() > 34) shown = shown.substr(shown.size() - 34);
        fill(qx + 12, qy + 26, qw - 24, 18, kPanel);
        write(qx + 18, qy + 31, shown + "_", kText);
        int ty = qy + 54;
        for (const auto &line : wrap(m.pad ? "Up and down: change the letter. Right: next letter. B: erase. Start: done."
                                           : m.typing == 1 ? "Enter: go on. Esc: back." : "Sent to retroachievements.org once and never kept. Enter: sign in. Esc: back.", 38)) { write(qx + 14, ty, line, kDim); ty += 11; }
    }
    /* question */
    if (!m.question.empty()) {
        const auto lines = wrap(m.question, 34);
        const int qw = 300, qh = (touch ? 56 : 40) + (int)lines.size() * 11, qx = (m.w - qw) / 2, qy = (m.h - qh) / 2;
        fill(qx - 2, qy - 2, qw + 4, qh + 4, kStone); fill(qx, qy, qw, qh, kBar);
        int ty = qy + 10;
        for (const auto &line : lines) { write(qx + 14, ty, line, kText); ty += 11; }
        if (touch) {
            g_spots.clear();
            button(qx + 14, qy + qh - 34, 128, 26, "No", BACK, !m.answer);
            button(qx + qw - 142, qy + qh - 34, 128, 26, "Yes", OK, m.answer != 0);
        } else {
            write(qx + 70, qy + qh - 16, m.answer ? "  No" : "> No", m.answer ? kText : kGold);
            write(qx + 180, qy + qh - 16, m.answer ? "> Yes" : "  Yes", m.answer ? kGold : kText);
        }
    }
}

std::string name_of(const Bof3Press &p) {
    return bof3_press_name(p, p.kind == Bof3Press::KEY && p.code < kRawKey ? SDL_GetScancodeName((SDL_Scancode)p.code) : "");
}
std::string names_of(const Bof3Presses &all) {
    std::string s;
    for (const auto &p : all) s += (s.empty() ? "" : " + ") + name_of(p);
    return s;
}
/* "Press the button": over the page, until something came or the time is up. */
void paint_press() {
    const int qw = std::min(330, m.w - 8), across = (qw - 28) / 8;
    const auto lines = wrap(m.press_says.empty() ? "Press the button, or two together. Wait to cancel." : m.press_says + " Press something else, or wait to cancel.", (size_t)across);
    const int qh = 46 + 11 * (int)lines.size(), qx = (m.w - qw) / 2, qy = (m.h - qh) / 2;
    g_spots.clear();
    fill(qx - 2, qy - 2, qw + 4, qh + 4, kStone); fill(qx, qy, qw, qh, kBar);
    write(qx + 14, qy + 10, shortcut(m.pressing).label, kGold);
    const std::string left = std::to_string(m.press_left);
    write(qx + qw - 14 - width(left), qy + 10, left, kDim);
    int y = qy + 26;
    for (const auto &line : lines) { write(qx + 14, y, line, kText); y += 11; }
    write(qx + 14, y + 4, cut(names_of(m.caught.result()), qw - 28), kGold);
}

/* Why a saved state does not load, in a player's words; empty when it does. The log has the rest. */
std::string refused(int slot) {
    char why[256] = "";
    if (savestate_slot_compatible(slot, why, sizeof why)) return "";
    std::fprintf(stderr, "bof3: the state in slot %d does not load: %s\n", slot + 1, why);
    const auto says = [&](const char *word) { return std::strstr(why, word) != nullptr; };
    return says("missing") || says("too_large") || says("header") || says("magic") ? "This file is damaged and does not load."
         : says("bios=") ? "Made with another BIOS, does not load." : "From another version, does not load.";
}

/* ---- acting ---- */
void ask(const std::string &text, int kind, int slot = 0) { m.question = text; m.answer = 0; m.asked_kind = kind; m.asked_slot = slot; m.dirty = true; }
void type_in(int what);
int s_page = 0, s_row = 0, s_top = 0;                  /* the page of settings that was open last: it opens again */
void show(bool open) {
    if (open == m.open) return;
    if (!open && m.page <= bof3_page_count()) {        /* the saves, the map and the others leave it as it was */
        s_page = m.page; s_row = m.page && !m.list ? m.row : 0; s_top = m.page && !m.list ? m.top : 0;
    }
    m.note.clear(); m.question.clear(); m.held = NONE; m.pressing = m.on_press = -1; m.stick_x = m.stick_y = 0; m.finger = false;
    if (!open && m.typing) type_in(0);
    if (!open) bof3_mouse_spent();
    if (!open) bof3_map_choose(-1);
    if (open) {
        if (map_page() >= 0) bof3_scene_keep();
        m.page = s_page; m.close_up = false; m.list = 0; m.thumb_slot = -1; build();
        m.row = std::clamp(s_row, 0, std::max(0, (int)m.rows.size() - 1)); m.top = std::min(s_top, m.row);
        if (m.row) build();
    }
    m.open = open;
    m.host->set_paused(open ? 1 : 0);
}
void go_page(int page) { m.page = (page + page_count()) % page_count(); m.close_up = false; m.pan_x = m.pan_y = 0; bof3_map_choose(-1); m.row = m.top = m.list = 0; m.note.clear(); m.thumb_slot = -1; build(); }
void open_list(int list) {
    const int from = m.list;
    m.list = list; m.row = m.top = 0; m.note.clear();
    build();
    if (list && m.rows.size() > 1) m.row = 1;
    for (int i = 0; from && i < (int)m.rows.size(); ++i)
        if (m.rows[i].number == from) m.row = i;
}
enum { ASK_LOAD = 100, ASK_SAVE, ASK_MASTER, ASK_SIGN_OUT };

void turn_master(Row &r, int by) {
    std::vector<int> all = bof3_masters_met();
    all.insert(all.begin(), -1);
    if (std::find(all.begin(), all.end(), r.pupil.master) == all.end()) all.push_back(r.pupil.master);
    const int count = (int)all.size(), at = (int)(std::find(all.begin(), all.end(), r.pick) - all.begin());
    r.pick = all[(at % count + by + count) % count];
    m.note.clear();
    describe(r);
}

/* The name and the password: typed, or picked letter by letter with a controller. */
void type_in(int what) {
    std::fill(m.typed.begin(), m.typed.end(), '\0');
    m.typed.clear();
    m.typing = what;
    m.dirty = true;
#if defined(PSX_SDL3)
    if (what) SDL_StartTextInput(m.window); else SDL_StopTextInput(m.window);
#else
    if (what) SDL_StartTextInput(); else SDL_StopTextInput();
#endif
}
void typed_done() {
    if (m.typed.empty()) return;
    if (m.typing == 1) { m.user = m.typed; type_in(2); return; }
    bof3_achievements_sign_in(m.user, m.typed);
    type_in(0);
    build();
}
void typed_erase() { if (m.typed.empty()) type_in(m.typing == 2 ? 1 : 0); else m.typed.pop_back(); m.dirty = true; }
void typed_letter(int by) {
    static const char kLetters[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-.!?@#$%&*+=,;:/\\()[]{}<>'\"^~`| ";
    if (m.typed.empty()) { m.typed = "a"; m.dirty = true; return; }
    const char *at = std::strchr(kLetters, m.typed.back());
    const int count = (int)sizeof kLetters - 1;
    m.typed.back() = kLetters[((at ? (int)(at - kLetters) : 0) + by + count) % count];
    m.dirty = true;
}
void act_typing(Act a) {
    if (a == UP || a == DOWN) typed_letter(a == UP ? 1 : -1);
    else if ((a == RIGHT || a == OK) && m.typed.size() < 100) { m.typed += 'a'; m.dirty = true; }
    else if (a == LEFT || a == BACK) typed_erase();
}

/* ---- a shortcut by pressing ---- */
struct { Bof3Presses need; bool on = false; } s_own[kShortcuts];       /* what the game listens for itself */
Bof3Presses s_down;                                    /* what is held now */
bool s_fast = false;                                   /* fast-forward runs because its shortcut is held */

bool all_down(const Bof3Presses &need) { return !need.empty() && std::all_of(need.begin(), need.end(), [](const Bof3Press &p) { return std::find(s_down.begin(), s_down.end(), p) != s_down.end(); }); }
void let_go() { if (s_fast) replay_host_set_fast_forward(0); s_fast = false; }
/* Another window, a controller unplugged, the rewind strip, which keeps what is let go in it to itself: nothing is held any more. */
void forget() { s_down.clear(); for (auto &own : s_own) own.on = false; let_go(); }
void listen() {
    let_go();
    for (int s = 0; s < kShortcuts; ++s) {
        if (value_of(shortcut(s)) != "0") bof3_note_set(kShortcut[s][1], "");       /* the launcher of an older version has chosen since */
        s_own[s].need = s >= QUICK_SAVE ? presses_of(s) : bof3_press_read(pressed_line(s));
        s_own[s].on = all_down(s_own[s].need);
    }
}
void keep_shortcut(int s, const std::string &value, const std::string &line) {
    const int done = bof3_note_set(kShortcut[s][1], line.c_str());
    set_value(shortcut(s), value);
    if (done == 2) m.note = "Not saved: bof3.ini is in use or write-protected.";
    listen();
}
void press_start(int s) {
    m.pressing = s; m.on_press = -1; m.caught = {}; m.press_says.clear(); m.note.clear(); m.held = NONE;
    m.press_end = SDL_GetTicks() + kPressWait;
    m.dirty = true;
}
void press_stop(const std::string &note) { m.pressing = -1; build(); if (m.note.empty()) m.note = note; }
void press_again(const std::string &why) { m.press_says = why; m.caught = {}; m.press_end = SDL_GetTicks() + kPressWait; m.dirty = true; }
void press_done() {
    Bof3Presses all = m.caught.result();
    std::sort(all.begin(), all.end(), [](const Bof3Press &a, const Bof3Press &b) { return a.kind != b.kind ? a.kind < b.kind : a.code < b.code; });
    std::vector<std::string> names;
    for (const auto &p : all) names.push_back(name_of(p));
    std::string why = bof3_press_refused(all, names);
    const int map = bof3_option_index("game.map_button"), number = bof3_press_number(all);
    if (why.empty() && all.size() == 1 && all[0].kind == Bof3Press::PAD && ((map == 1 && all[0].code == 7) || (map == 2 && all[0].code == 8))) why = "That stick opens the map (Map button). Take another button.";
    for (int s = 0; why.empty() && s < kShortcuts; ++s) {
        if (s == m.pressing || !usable(shortcut(s))) continue;
        if (presses_of(s) == all) why = std::string("\"") + shortcut(s).label + "\" has that already.";
    }
    if (!why.empty()) { press_again(why); return; }
    const std::string value = number ? std::to_string(number) : bof3_press_text(all), name = names_of(all);
    if (choice_of(shortcut(m.pressing), value) >= 0) keep_shortcut(m.pressing, value, "");
    else keep_shortcut(m.pressing, "0", name + " | " + bof3_press_text(all));
    press_stop("Set to " + name + ".");
}
/* Every picture, because nothing may arrive at all. */
void press_wait() {
    if (m.pressing < 0) return;
    const Uint64 now = SDL_GetTicks();
    if (now >= m.press_end) {
        if (!m.caught.got.empty()) press_done();       /* still held */
        else press_stop(m.press_says.empty() ? "No button came. Some devices keep their back buttons to themselves: look in the device's own settings." : "Nothing changed.");
        return;
    }
    const int left = (int)((m.press_end - now + 999) / 1000);
    if (left != m.press_left) { m.press_left = left; m.dirty = true; }
}

void change(const Row &r, int by) {
    if (!r.live) return;
    m.note.clear();
    const Bof3Option &o = *r.option;
    if (const int s = shortcut_of(&o); s >= 0) {        /* "Press a button..." comes before the list; what was pressed lies between the two */
        const bool own = !pressed_line(s).empty();
        int at = m.on_press == s ? 0 : own ? by < 0 : choice_of(o, value_of(o)) + 1;
        at = (at + by + o.count + 1) % (o.count + 1);
        m.on_press = at ? -1 : s;
        if (at) keep_shortcut(s, o.values[at - 1], "");
        build();
        return;
    }
    if (!o.count) { set_value(o, bof3_rando_new_seed()); build(); return; }
    const std::string now = value_of(o);
    int at = choice_of(o, now);
    if (at < 0 && o.stick) {                            /* from 17% up is 20%, down is 15% */
        for (at = 0; at < o.count && std::atoi(o.values[at]) < std::atoi(now.c_str());) ++at;
        at = (at - (by < 0) + o.count) % o.count;
    } else at = at < 0 ? 0 : (at + by + o.count) % o.count;
    set_value(o, o.values[at]);
    build();
}
/* The map: closer or all of it, moved with the arrows. */
bool act_map(Act a) {
    if (a == OK) { m.close_up = !m.close_up; m.pan_x = m.pan_y = 0; return true; }
    if (a == BACK && m.close_up) { act_map(OK); return true; }
    if (a == BACK && bof3_map_chosen() >= 0) {
        const int area = bof3_map_chosen();
        go_page(guide_page());
        open_list(kGuidePlaces);
        for (int i = 0; i < (int)m.rows.size(); ++i) if (m.rows[i].number == kGuidePlace + area) m.row = i;
        return true;
    }
    if (!m.close_up || a < UP || a > RIGHT) return a == UP || a == DOWN;
    m.pan_x += (a == LEFT ? -40 : a == RIGHT ? 40 : 0) * m.scale;
    m.pan_y += (a == UP ? -28 : a == DOWN ? 28 : 0) * m.scale;
    return true;
}
void act(Act a) {
    m.dirty = true;
    if (m.typing) { act_typing(a); return; }
    if (!m.question.empty()) {
        if (a == LEFT || a == RIGHT || a == UP || a == DOWN) m.answer ^= 1;
        else if (a == BACK) m.question.clear();
        else if (a == OK) {
            const bool yes = m.answer != 0;
            m.question.clear();
            if (!yes) return;
            if (m.asked_kind == DO_QUIT) { show(false); if (!bof3_auto_quit()) m.host->request_exit(PSX_MENU_EXIT_QUIT); }
            else if (m.asked_kind == DO_RESTART) {
                show(false);
                bof3_auto_restart();
                if (m.host->session_set) m.host->session_set(PSX_MENU_SESSION_RESTART_GAME, 1);
                m.host->request_exit(PSX_MENU_EXIT_RELAUNCH);
            } else if (m.asked_kind == ASK_MASTER) {
                if (m.row < (int)m.rows.size() && m.rows[m.row].kind == Row::PUPIL)
                    bof3_master_choose(m.rows[m.row].pupil.who, m.rows[m.row].pick);
                build();
            } else if (m.asked_kind == ASK_SIGN_OUT) { bof3_achievements_sign_out(); build(); }
            else if (m.asked_kind == ASK_LOAD) { if (m.host->state_load(m.asked_slot)) show(false); else m.note = "Could not load."; }
            else if (m.asked_kind == DO_AUTO) { if (bof3_auto_load()) show(false); else m.note = "Could not load."; }
            else if (m.asked_kind == ASK_SAVE) { if (m.host->state_save(m.asked_slot)) show(false); else m.note = "Could not save."; }
        }
        return;
    }
    const int count = (int)m.rows.size();
    if (m.page == map_page() && act_map(a)) return;
    switch (a) {
    case UP: if (count) { m.row = (m.row + count - 1) % count; m.note.clear(); } break;
    case DOWN: if (count) { m.row = (m.row + 1) % count; m.note.clear(); } break;
    case PREV: go_page(m.page - 1); break;
    case NEXT: go_page(m.page + 1); break;
    case BACK: if (m.list) open_list(list_above(m.list)); else if (m.page == 0) show(false); else go_page(0); break;
    case TOGGLE: show(false); break;
    case LEFT: case RIGHT:
        if (m.page == cheats_page() && m.list) { m.row = std::clamp(m.row + (a == LEFT ? -10 : 10), 0, std::max(0, count - 1)); m.note.clear(); break; }
        if (count && m.rows[m.row].kind == Row::OPTION) change(m.rows[m.row], a == LEFT ? -1 : 1);
        else if (count && m.rows[m.row].kind == Row::PUPIL) turn_master(m.rows[m.row], a == LEFT ? -1 : 1);
        else go_page(m.page + (a == LEFT ? -1 : 1));
        break;
    case OK: {
        if (!count) break;
        const Row r = m.rows[m.row];
        if (r.live && shortcut_of(r.option) >= 0) press_start(shortcut_of(r.option));
        else if (r.kind == Row::OPTION) change(r, 1);
        else if (r.kind == Row::PUPIL) {
            if (r.pick == r.pupil.master) {
                if (bof3_master_learn(r.pupil.who)) m.note = "Learned when you go back to the game.";
            } else ask(r.pupil.master < 0 ? "Study with " + bof3_master_name(r.pick) + "?"
                                          : "Leave " + bof3_master_name(r.pupil.master) + "? The levels studied there start over.", ASK_MASTER);
        } else if (r.kind == Row::GUIDE) {
            if (m.list && !m.row) open_list(list_above(m.list));
            else if (r.number < 0) {
                if (!r.live) break;
                if (bof3_achievements_signed_in()) ask("Sign out of RetroAchievements?", ASK_SIGN_OUT);
                else type_in(1);
            } else if (r.number >= kGuidePlace) { go_page(map_page()); bof3_map_choose(r.number - kGuidePlace); }
            else if (r.number) open_list(r.number);
        } else if (r.kind == Row::SONG) {
            if (!r.live) break;
            bof3_jukebox_play(r.number);
            m.note = r.number ? "Plays when you go back to the game." : "The music of the place comes back.";
            build();
        } else if (r.kind == Row::SLOT) {
            if (!m.host->state_available()) break;
            if (std::string no; r.live && !(no = refused(r.number)).empty()) m.note = no;
            else if (r.live) ask("Load slot " + std::to_string(r.number + 1) + "? What you did since your last save is lost.", ASK_LOAD, r.number);
            else if (m.host->state_save(r.number)) show(false);
        } else if (!r.live) break;
        else if (m.page == cheats_page()) {
            if (r.number == DO_BACK && !m.row) open_list(0);
            else if (!m.list) open_list(r.number);
            else {
                const std::string done = bof3_give(m.list - DO_GIVE, r.number);
                build();
                m.note = done;
            }
        }
        else if (r.number == DO_WARP) open_list(DO_WARP);
        else if (r.number == DO_BACK) open_list(0);
        else if (r.number >= DO_TOWN) { show(false); bof3_warp_go(r.number - DO_TOWN); }
        else if (r.number == DO_CLOSE) show(false);
        else if (r.number == DO_SLOTS) go_page(slots_page());
        else if (r.number == DO_RESTART) ask("Restart the game? What you have not saved is lost.", DO_RESTART);
        else if (r.number == DO_QUIT) ask(bof3_auto_ready() ? "Quit the game? It makes an auto save first." : "Quit the game? What you have not saved is lost.", DO_QUIT);
        else if (r.number == DO_AUTO) {
            if (std::string no = bof3_auto_refused(); !no.empty()) m.note = no;
            else ask("Go back to the auto save? What you did since your last save is lost.", DO_AUTO);
        }
        break;
    }
    case SAVE:
        if (m.page == slots_page() && count && m.host->state_available()) {
            const Row &r = m.rows[m.row];
            if (r.live) ask("Save over slot " + std::to_string(r.number + 1) + "?", ASK_SAVE, r.number);
            else if (m.host->state_save(r.number)) show(false);
        }
        break;
    default: break;
    }
}

/* ---- input ---- */
Act from_key(int key) {
    switch (key) {
    case SDLK_UP: return UP;      case SDLK_DOWN: return DOWN;
    case SDLK_LEFT: return LEFT;  case SDLK_RIGHT: return RIGHT;
    case SDLK_RETURN: case SDLK_KP_ENTER: case SDLK_SPACE: return OK;
    case SDLK_ESCAPE: return BACK; case SDLK_BACKSPACE: return BACK;
    case SDLK_PAGEUP: return PREV; case SDLK_PAGEDOWN: case SDLK_TAB: return NEXT;
    default: break;
    }
    const int letter = key >= 'A' && key <= 'Z' ? key + 32 : key;
    return letter == 'q' ? PREV : letter == 'e' ? NEXT : letter == 's' ? SAVE : NONE;
}
#if defined(PSX_SDL3)
#define KEY_OF(e) ((int)(e)->key.key)
#define KEY_MOD(e) ((e)->key.mod)
#define KEY_REPEAT(e) ((e)->key.repeat)
#define KEY_SCAN(e) ((int)(e)->key.scancode)
#define PAD_BUTTON(e) ((int)(e)->gbutton.button)
#define PAD_AXIS(e) ((int)(e)->gaxis.axis)
#define PAD_VALUE(e) ((int)(e)->gaxis.value)
#define PAD_DOWN SDL_EVENT_GAMEPAD_BUTTON_DOWN
#define PAD_UP SDL_EVENT_GAMEPAD_BUTTON_UP
#define PAD_MOVE SDL_EVENT_GAMEPAD_AXIS_MOTION
enum { B_SOUTH = SDL_GAMEPAD_BUTTON_SOUTH, B_EAST = SDL_GAMEPAD_BUTTON_EAST, B_WEST = SDL_GAMEPAD_BUTTON_WEST,
       B_GUIDE = SDL_GAMEPAD_BUTTON_GUIDE, B_START = SDL_GAMEPAD_BUTTON_START, B_L3 = SDL_GAMEPAD_BUTTON_LEFT_STICK, B_R3 = SDL_GAMEPAD_BUTTON_RIGHT_STICK,
       B_L1 = SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, B_R1 = SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, B_UP = SDL_GAMEPAD_BUTTON_DPAD_UP,
       B_DOWN = SDL_GAMEPAD_BUTTON_DPAD_DOWN, B_LEFT = SDL_GAMEPAD_BUTTON_DPAD_LEFT, B_RIGHT = SDL_GAMEPAD_BUTTON_DPAD_RIGHT };
#else
#define KEY_OF(e) ((int)(e)->key.keysym.sym)
#define KEY_MOD(e) ((e)->key.keysym.mod)
#define KEY_REPEAT(e) ((e)->key.repeat)
#define KEY_SCAN(e) ((int)(e)->key.keysym.scancode)
#define PAD_BUTTON(e) ((int)(e)->cbutton.button)
#define PAD_AXIS(e) ((int)(e)->caxis.axis)
#define PAD_VALUE(e) ((int)(e)->caxis.value)
#define PAD_DOWN SDL_CONTROLLERBUTTONDOWN
#define PAD_UP SDL_CONTROLLERBUTTONUP
#define PAD_MOVE SDL_CONTROLLERAXISMOTION
enum { B_SOUTH = SDL_CONTROLLER_BUTTON_A, B_EAST = SDL_CONTROLLER_BUTTON_B, B_WEST = SDL_CONTROLLER_BUTTON_X,
       B_GUIDE = SDL_CONTROLLER_BUTTON_GUIDE, B_START = SDL_CONTROLLER_BUTTON_START, B_L3 = SDL_CONTROLLER_BUTTON_LEFTSTICK, B_R3 = SDL_CONTROLLER_BUTTON_RIGHTSTICK,
       B_L1 = SDL_CONTROLLER_BUTTON_LEFTSHOULDER, B_R1 = SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, B_UP = SDL_CONTROLLER_BUTTON_DPAD_UP,
       B_DOWN = SDL_CONTROLLER_BUTTON_DPAD_DOWN, B_LEFT = SDL_CONTROLLER_BUTTON_DPAD_LEFT, B_RIGHT = SDL_CONTROLLER_BUTTON_DPAD_RIGHT };
#endif

Act from_pad(int b) {
    switch (b) {
    case B_UP: return UP; case B_DOWN: return DOWN; case B_LEFT: return LEFT; case B_RIGHT: return RIGHT;
    case B_SOUTH: return OK; case B_EAST: return BACK; case B_WEST: return SAVE;
    case B_L1: return PREV; case B_R1: return NEXT; case B_GUIDE: return TOGGLE;
    default: return NONE;
    }
}
void hold(Act a) {
    m.held = a >= UP && a <= RIGHT ? a : NONE;
    m.repeat_at = SDL_GetTicks() + 400;
}
/* A click or a tap on the map: closer to that point, or all of it again. */
void press_map(int x, int y) {
    if (!m.close_up && (x < g_map.x || x >= g_map.x + g_map.w || y < g_map.y || y >= g_map.y + g_map.h)) return;
    if (!m.close_up) bof3_map_aim((x - g_map.x) * m.scale, (y - g_map.y) * m.scale);
    act(OK);
}
void click(float px, float py, bool press) {
    if (m.typing) return;
    int ww = 1, wh = 1;
    SDL_GetWindowSize(m.window, &ww, &wh);
    const int x = (int)(px * m.w / std::max(1, ww)), y = (int)(py * m.h / std::max(1, wh));
    if (!m.question.empty()) {
        const int at = x >= m.w / 2;
        if (at != m.answer) { m.answer = at; m.dirty = true; }
        if (press && std::abs(y - m.h / 2) < 60 && std::abs(x - m.w / 2) < 150) act(OK);
        return;
    }
    if (press && y >= 32 && y < 50)
        for (int p = 0; p < (int)g_tabs.size(); ++p)
            if (x >= g_tabs[p].x - 4 && x < g_tabs[p].x + g_tabs[p].w + 4) { go_page(p); return; }
    if (m.page == map_page()) { if (press && y >= shape.head) press_map(x, y); return; }
    const int row = m.top + (y - shape.head) / shape.row;
    if (x < shape.x || x >= shape.x + shape.w || y < shape.head || row >= std::min((int)m.rows.size(), m.top + m.shown)) return;
    if (row != m.row) { m.row = row; m.note.clear(); m.dirty = true; }
    if (press && shortcut_of(m.rows[m.row].option) >= 0 && x >= shape.edge - 16) act(RIGHT);
    else if (press && m.rows[m.row].kind == Row::PUPIL) act(x > shape.x + shape.w / 2 ? RIGHT : OK);
    else if (press) act(m.rows[m.row].kind == Row::OPTION && x < shape.edge - 8 * ((int)m.rows[m.row].value.size() + 2) && x > shape.x + shape.w / 2 ? LEFT : OK);
}

/* A finger that did not slide. A line is chosen first, so its help can be read; its value changes when the value itself is tapped. */
void tap(int x, int y) {
    for (const Spot &s : g_spots)
        if (x >= s.x - 4 && x < s.x + s.w + 4 && y >= s.y - 4 && y < s.y + s.h + 4) {
            if (!m.question.empty()) m.answer = s.act == OK;
            act(s.act);
            return;
        }
    if (!m.question.empty() || m.typing) return;
    if (y < shape.head) {
        for (int p = 0; p < (int)g_tabs.size(); ++p)
            if (x >= g_tabs[p].x - 6 && x < g_tabs[p].x + g_tabs[p].w + 6) { go_page(p); return; }
        return;
    }
    if (m.page == map_page()) { press_map(x, y); return; }
    const int row = m.top + (y - shape.head) / shape.row;
    if (x < shape.x || x > shape.edge + 12 || row >= std::min((int)m.rows.size(), m.top + m.shown)) return;
    m.row = row; m.note.clear(); m.dirty = true;
    const Row &r = m.rows[row];
    if (r.kind == Row::OPTION || r.kind == Row::PUPIL) {
        const int value_x = shape.edge - std::max(56, width(r.value) + 32) - 8;
        if (x >= value_x) act(x < value_x + 32 ? LEFT : shortcut_of(r.option) >= 0 && x < shape.edge - 24 ? OK : RIGHT);
    } else if (r.kind != Row::SLOT) act(OK);           /* a save state has buttons of its own */
}
enum Touch { FINGER_DOWN, FINGER_MOVED, FINGER_UP };
void finger(float px, float py, Touch what) {
    bool &down = m.finger;
    static bool slid = false;
    static int from_x = 0, from_y = 0, from_top = 0, from_pan_x = 0, from_pan_y = 0;
    int ww = 1, wh = 1;
    SDL_GetWindowSize(m.window, &ww, &wh);
    const int x = (int)(px * m.w / std::max(1, ww)), y = (int)(py * m.h / std::max(1, wh));
    if (what == FINGER_DOWN) { down = true; slid = false; from_x = x; from_y = y; from_top = m.top; from_pan_x = m.pan_x; from_pan_y = m.pan_y; return; }
    if (!down) return;
    if (what == FINGER_UP) { down = false; if (!slid) tap(from_x, from_y); return; }
    if (std::abs(y - from_y) > 7 && from_y >= shape.head && m.question.empty() && !m.typing) slid = true;
    if (std::abs(x - from_x) > 24) slid = true;         /* not a tap any more, wherever it goes */
    if (!slid || from_y < shape.head || !m.question.empty() || m.typing) return;
    if (m.page == map_page()) {
        if (m.close_up) { m.pan_x = from_pan_x + (from_x - x) * m.scale; m.pan_y = from_pan_y + (from_y - y) * m.scale; m.dirty = true; }
        return;
    }
    const int top = std::clamp(from_top + (from_y - y) / shape.row, 0, std::max(0, (int)m.rows.size() - m.shown));
    if (top == m.top) return;
    m.top = top; m.row = std::clamp(m.row, top, top + m.shown - 1); m.note.clear(); m.dirty = true;
}

/* The save state key (F7 unless the player chose another) goes straight to the saves, and closes them again. */
bool saves_key(const SDL_Event *e) {
    return e->type == SDL_KEYDOWN && !KEY_REPEAT(e) && host_keymap_match_event(HOST_KEYMAP_SAVE_STATE_MENU, KEY_OF(e), KEY_SCAN(e), (int)KEY_MOD(e));
}
/* M goes straight to the map, and closes it again. Not if the player gave M to a button of the console. */
bool map_key(const SDL_Event *e) {
    if (e->type != SDL_KEYDOWN || KEY_REPEAT(e) || KEY_OF(e) != SDLK_m || KEY_MOD(e) & (KMOD_CTRL | KMOD_ALT) || map_page() < 0) return false;
    for (int b = 0; b < PSX_KB_COUNT; ++b)
        if (psx_keybinds_get_button(1, b) == SDL_SCANCODE_M || psx_keybinds_get_button_alt(1, b) == SDL_SCANCODE_M) return false;
    return true;
}
/* The stick chosen for it does the same when it is let go, unless another button was down with it: those are shortcuts. */
bool map_button(const SDL_Event *e) {
    static bool alone = false;
    static int down = 0;
    const int option = bof3_option_index("game.map_button"), button = option == 1 ? B_L3 : option == 2 ? B_R3 : -1;
    if (e->type == PAD_DOWN) { alone = PAD_BUTTON(e) == button && !down; ++down; return false; }
    if (e->type != PAD_UP) return false;
    if (down) --down;
    const bool now = alone && PAD_BUTTON(e) == button && map_page() >= 0;
    alone = false;
    return now;
}
/* A button without a name in SDL's layout: the back buttons of many handhelds. */
#if defined(PSX_SDL3)
bool unnamed(SDL_JoystickID id, int button) {
    SDL_Gamepad *pad = SDL_GetGamepadFromID(id);
    if (!pad) return true;
    /* Android sends L2 and R2 as 15 and 16 too, beside the trigger itself. */
    if (kPressAndroid && (button == 15 || button == 16) && SDL_GamepadHasAxis(pad, button == 15 ? SDL_GAMEPAD_AXIS_LEFT_TRIGGER : SDL_GAMEPAD_AXIS_RIGHT_TRIGGER)) return false;
    int count = 0;
    bool named = false;
    SDL_GamepadBinding **all = SDL_GetGamepadBindings(pad, &count);
    for (int i = 0; all && i < count; ++i) named |= all[i]->input_type == SDL_GAMEPAD_BINDTYPE_BUTTON && all[i]->input.button == button;
    SDL_free(all);
    return !named;
}
#endif
/* What this event presses or lets go. False: nothing, or nothing new. */
bool pressed_by(const SDL_Event *e, Bof3Press &p, bool &down) {
    if (e->type == PAD_DOWN || e->type == PAD_UP) { p = {Bof3Press::PAD, PAD_BUTTON(e), ""}; down = e->type == PAD_DOWN; }
    else if (e->type == PAD_MOVE && (PAD_AXIS(e) == 4 || PAD_AXIS(e) == 5)) {
        p = {Bof3Press::PULL, PAD_AXIS(e), ""};
        down = PAD_VALUE(e) > (all_down({p}) ? 12000 : 16000);
    }
#if defined(PSX_SDL3)
    else if (e->type == SDL_EVENT_JOYSTICK_BUTTON_DOWN || e->type == SDL_EVENT_JOYSTICK_BUTTON_UP) {
        if (!unnamed(e->jbutton.which, e->jbutton.button)) return false;
        char guid[33] = "";
        SDL_GUIDToString(SDL_GetJoystickGUIDForID(e->jbutton.which), guid, sizeof guid);
        p = {Bof3Press::JOY, e->jbutton.button, guid};
        down = e->jbutton.down;
    }
#endif
    else if (e->type == SDL_KEYDOWN || e->type == SDL_KEYUP) {
        p = {Bof3Press::KEY, KEY_SCAN(e), ""};
#if defined(PSX_SDL3)
        if (!p.code && e->key.raw) p.code = kRawKey + e->key.raw;      /* on Android the number of the key there, as for a back button of a device that is no controller */
#endif
        if (!p.code) return false;
        down = e->type == SDL_KEYDOWN;
    } else return false;
    const auto at = std::find(s_down.begin(), s_down.end(), p);
    if (down == (at != s_down.end())) return false;     /* a key that repeats, a trigger on its way */
    if (down) s_down.push_back(p); else s_down.erase(at);
    return true;
}
bool key_used(const SDL_Event *e) {
    const int k = KEY_OF(e), scan = KEY_SCAN(e);
    if (from_key(k) != NONE || k == SDLK_m || (bof3_playtest_on() && (k == SDLK_b || k == SDLK_n || k == SDLK_COMMA))) return true;
    for (int b = 0; scan && b < PSX_KB_COUNT; ++b)
        if (psx_keybinds_get_button(1, b) == scan || psx_keybinds_get_button_alt(1, b) == scan) return true;
    for (int a = 0; scan && a < HOST_KEYMAP_ACTION_COUNT; ++a)
        if (host_keymap_match_event((HostKeymapAction)a, k, scan, 0)) return true;
    return false;
}
/* While "Press the button" is on the screen everything belongs to it. `p`: what changed, or nothing. */
int press_event(const SDL_Event *e, const Bof3Press *p, bool down) {
    if (e->type == SDL_MOUSEBUTTONDOWN || (e->type == SDL_KEYDOWN && KEY_OF(e) == SDLK_ESCAPE)) { press_stop("Nothing changed."); return 1; }
    if (p && down && p->kind == Bof3Press::KEY && key_used(e)) press_again(name_of(*p) + " already does something in the game.");
    else if (p && down) { m.caught.press(*p, SDL_GetTicks()); m.dirty = true; }
    else if (p && m.caught.ends(*p)) press_done();
    return p || e->type == SDL_KEYDOWN || e->type == SDL_KEYUP || e->type == SDL_TEXTINPUT || e->type == PAD_DOWN || e->type == PAD_UP || e->type == PAD_MOVE
        || e->type == SDL_MOUSEMOTION || e->type == SDL_MOUSEBUTTONUP || e->type == SDL_MOUSEWHEEL;
}
/* The same quick save as F5 and Shift+F5. */
void quick(bool save) {
    if (!m.host->state_available()) host_osd_push("Save states are unavailable in this game mode", 1800);
    else if (!save && !savestate_slot_exists(SAVESTATE_QUICK_SLOT)) host_osd_push("No quick save exists", 1200);
    else if (save) savestate_request_save(SAVESTATE_QUICK_SLOT);
    else savestate_request_load(SAVESTATE_QUICK_SLOT);
}
/* What the Field Guide says after loading, whenever one asks. */
void next_step() {
    if (!bof3_guide_on()) return;
    const std::string next = bof3_guide_next();
    host_osd_push(next.empty() ? "Start or load a game first." : next.c_str(), next.empty() ? 1800 : 9000);
}
/* Between the two ways of running without a button; from holding it, to the fast one. */
void turn_run() {
    const bool fast = std::strcmp(bof3_option_get("comfort.run"), "fast") != 0;
    bof3_option_set("comfort.run", fast ? "fast" : "always");
    host_osd_push(fast ? "Running: always, twice as fast" : "Running: always", 1800);
}
/* The pressed shortcuts at work. True when one opened or closed this menu. */
bool shortcuts_step() {
    bool opened = false;
    for (int s = 0; s < kShortcuts; ++s) {
        const bool now = all_down(s_own[s].need), was = s_own[s].on;
        s_own[s].on = now;
        if (was && !now && s == FAST) let_go();
        const bool longer = std::any_of(std::begin(s_own), std::end(s_own), [&](const auto &o) { return o.need.size() > s_own[s].need.size() && all_down(o.need); });
        if (longer && !was) continue;                       /* L1 held and then M1 is "L1 and M1", not "M1" */
        if (!was && now && s == GUIDE && m.open && m.page == guide_page() && !m.typing && m.question.empty()) { show(false); opened = true; }      /* as M does with the map */
        if (was || !now || m.open || opened || psx_savestate_menu_is_open() || psx_rewind_is_open()) continue;
        if (s == SAVES) { m.pad = true; show(true); go_page(slots_page()); opened = true; }
        else if (s == REWIND) m.rewind = true;
        else if (s == QUICK_SAVE || s == QUICK_LOAD) quick(s == QUICK_SAVE);
        else if (s == NEXT_STEP) next_step();
        else if (s == RUN) turn_run();
        else if (s == GUIDE) {
            if (guide_page() < 0) continue;
            show(true);
            m.pad = s_own[s].need[0].kind != Bof3Press::KEY || s_own[s].need[0].code >= kRawKey;
            go_page(guide_page());
            opened = true;
        }
        else if (value_of(*bof3_option_find("hotkeys.fast_forward_mode")) == "toggle") replay_host_set_fast_forward(!replay_host_fast_forward());
        else { s_fast = true; replay_host_set_fast_forward(1); }
    }
    return opened;
}

int take_event(const SDL_Event *e) {
    if (!m.host) return 0;
    if (e->type == SDL_QUIT) return bof3_auto_quit();
    if (bof3_auto_busy() && (e->type == SDL_KEYDOWN || e->type == PAD_DOWN)) return 1;        /* another save or load now would go to its folder */
#if defined(PSX_SDL3)
    if (e->type == SDL_EVENT_WINDOW_FOCUS_LOST || e->type == SDL_EVENT_DID_ENTER_BACKGROUND || e->type == SDL_EVENT_JOYSTICK_REMOVED || e->type == SDL_EVENT_GAMEPAD_REMOVED) forget();
#endif
    Bof3Press what;
    bool down = false;
    const bool changed = pressed_by(e, what, down);
    static bool l3 = false, r3 = false;
    if (e->type == PAD_DOWN || e->type == PAD_UP) {
        if (PAD_BUTTON(e) == B_L3) l3 = e->type == PAD_DOWN;
        if (PAD_BUTTON(e) == B_R3) r3 = e->type == PAD_DOWN;
    }
    const bool to_map = map_key(e) || map_button(e);
    if (changed && shortcuts_step()) return 1;
    if (m.pressing >= 0) return press_event(e, changed ? &what : nullptr, down);
    if (e->type == SDL_KEYDOWN && !m.typing && !(KEY_MOD(e) & (KMOD_CTRL | KMOD_ALT)) && bof3_playtest_on()) {
        const int k = KEY_OF(e);
        if (k == SDLK_b || k == SDLK_n || k == SDLK_COMMA) {
            const std::string over = m.open ? "menu page " + std::to_string(m.page) + ", row " + std::to_string(m.row) : "";
            return KEY_REPEAT(e) || bof3_playtest_key(k == SDLK_COMMA ? ',' : k == SDLK_b ? 'b' : 'n', m.open ? over.c_str() : nullptr);
        }
    }
    if (to_map && !m.typing && m.question.empty() && !psx_savestate_menu_is_open()) {
        if (m.open && m.page == map_page()) { show(false); return 1; }
        show(true);
        m.pad = e->type != SDL_KEYDOWN;
        go_page(map_page());
        return 1;
    }
    if (!m.open) {
        if (e->type == SDL_MOUSEWHEEL) bof3_mouse_wheel(e->wheel.y > 0 ? 1 : e->wheel.y < 0 ? -1 : 0);
        if (e->type == SDL_MOUSEBUTTONDOWN && e->button.button == SDL_BUTTON_LEFT) bof3_mouse_clicked();
        const bool key = e->type == SDL_KEYDOWN && !KEY_REPEAT(e) && KEY_OF(e) == SDLK_ESCAPE;
        const bool pad = e->type == PAD_DOWN && (PAD_BUTTON(e) == B_GUIDE || (l3 && r3)), saves = saves_key(e);
        if ((!key && !pad && !saves) || psx_savestate_menu_is_open()) return 0;
        m.pad = pad;
        show(true);
        if (saves) go_page(slots_page());
        return 1;
    }
    const bool from_controller = e->type == PAD_DOWN || (e->type == PAD_MOVE && std::abs(PAD_VALUE(e)) > 18000), by_pad = m.pad;
    if (from_controller != m.pad && (from_controller || e->type == SDL_KEYDOWN || e->type == SDL_MOUSEBUTTONDOWN)) {
        m.pad = from_controller;
        m.dirty = true;
        if (!m.rows.empty() && shortcut_of(m.rows[m.row].option) >= 0) build();        /* its help names the button */
    }
    switch (e->type) {
    case SDL_TEXTINPUT:
        if (m.typing && m.typed.size() < 100) { m.typed += e->text.text; m.dirty = true; }
        return m.typing != 0;
    case SDL_KEYDOWN: {
        if (KEY_MOD(e) & KMOD_ALT) return 0;            /* Alt+Enter is the toolkit's */
        if (m.typing) {
            const int k = KEY_OF(e);
            if (k == SDLK_BACKSPACE) { if (!m.typed.empty()) typed_erase(); }
            else if (k == SDLK_ESCAPE) type_in(0);
            else if (k == SDLK_RETURN || k == SDLK_KP_ENTER) typed_done();
            return 1;
        }
        if (saves_key(e)) { if (m.page == slots_page()) show(false); else go_page(slots_page()); return 1; }
        const Act a = from_key(KEY_OF(e));
        if (a != NONE && !(KEY_REPEAT(e) && (a == OK || a == BACK || a == SAVE))) act(a);
        return 1;
    }
    case PAD_DOWN: {
        if (m.typing && PAD_BUTTON(e) == B_START) { typed_done(); return 1; }
        const Act a = l3 && r3 ? TOGGLE : from_pad(PAD_BUTTON(e));
        if (a != NONE) { act(a); hold(a); }
        return 1;
    }
    case PAD_UP: m.held = NONE; return 1;
    case PAD_MOVE: {
        const int axis = PAD_AXIS(e), v = PAD_VALUE(e), now = v > 18000 ? 1 : v < -18000 ? -1 : std::abs(v) < 9000 ? 0 : 2;
        if (axis > 1) return 1;
        int &was = axis ? m.stick_y : m.stick_x;
        if (now == 2 || now == was) return 1;
        was = now;
        if (!now) { m.held = NONE; return 1; }
        const Act a = axis ? (now > 0 ? DOWN : UP) : (now > 0 ? RIGHT : LEFT);
        act(a); hold(a);
        return 1;
    }
    case SDL_MOUSEMOTION: if (by_touch()) finger((float)e->motion.x, (float)e->motion.y, FINGER_MOVED); else click((float)e->motion.x, (float)e->motion.y, false); return 1;
    case SDL_MOUSEBUTTONUP: if (!by_touch()) { m.finger = false; return 0; } finger((float)e->button.x, (float)e->button.y, FINGER_UP); return 1;
    case SDL_MOUSEBUTTONDOWN:
        if (by_touch()) { m.finger = false; if (!by_pad) finger((float)e->button.x, (float)e->button.y, FINGER_DOWN); return 1; }       /* after a controller, the first touch only changes the look */
        if (e->button.button == SDL_BUTTON_LEFT) click((float)e->button.x, (float)e->button.y, true);
        else if (e->button.button == SDL_BUTTON_RIGHT) act(BACK);
        return 1;
    case SDL_MOUSEWHEEL:
        if (m.page == map_page()) { if ((e->wheel.y > 0) != m.close_up) press_map(g_map.x + g_map.w / 2, g_map.y + g_map.h / 2); return 1; }
        act(e->wheel.y > 0 ? UP : DOWN); return 1;
    default: return 0;
    }
}

int on_event(void *, const void *raw) {
    int taken;
    bool rewind = false;
    {
        std::lock_guard<std::mutex> lock(m.mutex);
        taken = take_event(static_cast<const SDL_Event *>(raw));
        std::swap(rewind, m.rewind);
        if (rewind) forget();
    }
    if (rewind) psx_rewind_toggle();
    return taken;
}

/* ---- OpenGL ---- */
#define GL_FUNCTIONS(X) \
    X(PFNGLCREATESHADERPROC, glCreateShader) X(PFNGLSHADERSOURCEPROC, glShaderSource) X(PFNGLCOMPILESHADERPROC, glCompileShader) \
    X(PFNGLCREATEPROGRAMPROC, glCreateProgram) X(PFNGLATTACHSHADERPROC, glAttachShader) X(PFNGLLINKPROGRAMPROC, glLinkProgram) \
    X(PFNGLGETPROGRAMIVPROC, glGetProgramiv) X(PFNGLUSEPROGRAMPROC, glUseProgram) X(PFNGLDELETESHADERPROC, glDeleteShader) \
    X(PFNGLDELETEPROGRAMPROC, glDeleteProgram) X(PFNGLGENVERTEXARRAYSPROC, glGenVertexArrays) X(PFNGLBINDVERTEXARRAYPROC, glBindVertexArray) \
    X(PFNGLDELETEVERTEXARRAYSPROC, glDeleteVertexArrays) X(PFNGLGETUNIFORMLOCATIONPROC, glGetUniformLocation) X(PFNGLUNIFORM1IPROC, glUniform1i) \
    X(PFNGLBLENDFUNCSEPARATEPROC, glBlendFuncSeparate) X(PFNGLBLENDEQUATIONSEPARATEPROC, glBlendEquationSeparate) \
    X(PFNGLBINDBUFFERPROC, glBindBuffer) X(PFNGLACTIVETEXTUREPROC, glActiveTexture) X(PFNGLBINDSAMPLERPROC, glBindSampler)
#if defined(PSX_GL_ES)
#define SHADER_VERSION "#version 300 es\nprecision highp float;\nprecision highp sampler2D;\n"
#else
#define SHADER_VERSION "#version 330 core\n"
#endif
#define DECLARE(type, name) type p_##name = nullptr;
GL_FUNCTIONS(DECLARE)

#if defined(__ANDROID__)
const char *s_no_menu = "";        /* why it did not start: a phone's problem report is all we get to see */
#endif

bool load_gl() {
    bool ok = true;
#define LOAD(type, name) p_##name = (type)SDL_GL_GetProcAddress(#name); ok = ok && p_##name;
    GL_FUNCTIONS(LOAD)
    if (!ok) {
#if defined(__ANDROID__)
#define MISSING(type, name) if (!p_##name) s_no_menu = "the menu misses " #name;
        GL_FUNCTIONS(MISSING)
#endif
        return false;
    }
    const char *vertex = SHADER_VERSION "out vec2 uv;\nvoid main(){vec2 p=vec2((gl_VertexID&1)*2,(gl_VertexID>>1)*2);uv=vec2(p.x,1.0-p.y);gl_Position=vec4(p*2.0-1.0,0.0,1.0);}";
    const char *fragment = SHADER_VERSION "in vec2 uv;\nout vec4 c;\nuniform sampler2D t;\nvoid main(){c=texture(t,uv);}";
    const auto compile = [](GLenum kind, const char *source) {
        const GLuint s = p_glCreateShader(kind);
        p_glShaderSource(s, 1, &source, nullptr);
        p_glCompileShader(s);
        return s;
    };
    const GLuint v = compile(GL_VERTEX_SHADER, vertex), f = compile(GL_FRAGMENT_SHADER, fragment);
    m.program = p_glCreateProgram();
    p_glAttachShader(m.program, v); p_glAttachShader(m.program, f); p_glLinkProgram(m.program);
    p_glDeleteShader(v); p_glDeleteShader(f);
    GLint linked = 0;
    p_glGetProgramiv(m.program, GL_LINK_STATUS, &linked);
    m.place_of_t = p_glGetUniformLocation(m.program, "t");
#if defined(__ANDROID__)
    if (!linked) s_no_menu = "the phone refused the menu's shader";
#endif
    p_glGenVertexArrays(1, &m.vao);
    glGenTextures(1, &m.texture);
    return linked != 0;
}

#if !defined(PSX_NO_DEBUG_TOOLS)
/* Tests only, never in a release: BOF3_MENU_KEYS names a file; the keys written in it are pressed. */
void test_keys() {
    static const char *path = std::getenv("BOF3_MENU_KEYS");
    static Uint64 next = 0;
    if (!path || SDL_GetTicks() < next) return;
    next = SDL_GetTicks() + 50;
    std::vector<std::string> names;
    { std::ifstream in(path); std::string s; while (in >> s) names.push_back(s); }
    if (names.empty()) return;
    std::remove(path);
    for (std::string name : names) {
        SDL_Event e{};
        const char only = name.size() > 1 && (name[0] == '+' || name[0] == '-') ? name[0] : 0;       /* +F13 holds it, -F13 lets it go */
        if (only) name.erase(0, 1);
#if defined(PSX_SDL3)
        if (name.rfind("joy", 0) == 0) {               /* joy17: a button of a made-up controller, which has names for the first 15 only */
            static SDL_Joystick *joy = nullptr;
            if (!joy) {
                SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
                SDL_VirtualJoystickDesc desc;
                SDL_INIT_INTERFACE(&desc);
                desc.type = SDL_JOYSTICK_TYPE_GAMEPAD; desc.naxes = 6; desc.nbuttons = 36; desc.button_mask = 0x7FFF; desc.axis_mask = 0x3F; desc.name = "Test controller";
                joy = SDL_GetGamepadJoystick(SDL_OpenGamepad(SDL_AttachVirtualJoystick(&desc)));
                if (!joy) std::fprintf(stderr, "bof3: no test controller: %s\n", SDL_GetError());
            }
            const int button = std::atoi(name.c_str() + 3);
            if (only != '-') { SDL_SetJoystickVirtualButton(joy, button, true); SDL_UpdateJoysticks(); }
            if (only != '+') { SDL_SetJoystickVirtualButton(joy, button, false); SDL_UpdateJoysticks(); }
            continue;
        }
        if (name.rfind("raw", 0) == 0) {               /* raw188: a key SDL does not know, as an Android back button may come */
            e.type = SDL_KEYDOWN; e.key.raw = (Uint16)std::atoi(name.c_str() + 3); e.key.down = true;
            if (only != '-') SDL_PushEvent(&e);
            e.type = SDL_KEYUP; e.key.down = false;
            if (only != '+') SDL_PushEvent(&e);
            continue;
        }
#endif
        if (name.rfind("pad", 0) == 0) {
            e.type = PAD_DOWN;
#if defined(PSX_SDL3)
            e.gbutton.button = (Uint8)std::atoi(name.c_str() + 3); e.gbutton.down = true;
#else
            e.cbutton.button = (Uint8)std::atoi(name.c_str() + 3); e.cbutton.state = 1;
#endif
            if (only != '-') SDL_PushEvent(&e);
            e.type = PAD_UP;
            if (only != '+') SDL_PushEvent(&e);
            continue;
        }
        if (name.rfind("text:", 0) == 0) {
            const std::string text = name.substr(5);
            e.type = SDL_TEXTINPUT;
#if defined(PSX_SDL3)
            e.text.text = text.c_str();
#else
            std::snprintf(e.text.text, sizeof e.text.text, "%s", text.c_str());
#endif
            on_event(nullptr, &e);
            continue;
        }
        e.type = SDL_KEYDOWN;
#if defined(PSX_SDL3)
        e.key.key = SDL_GetKeyFromName(name.c_str()); e.key.scancode = SDL_GetScancodeFromKey(e.key.key, nullptr); e.key.down = true;
#else
        e.key.keysym.sym = SDL_GetKeyFromName(name.c_str()); e.key.state = SDL_PRESSED;
#endif
        if (only != '-') SDL_PushEvent(&e);
        e.type = SDL_KEYUP;
        if (only != '+') SDL_PushEvent(&e);
    }
}
#endif

/* A picture over the frame; x and y are its lower left corner. Leaves OpenGL as it was. */
void blit(GLuint tex, const std::vector<uint32_t> &px, int w, int h, int scale, int x, int y, bool upload) {
    GLint program, vao, active, texture, sampler, unpack, row, align, view[4], src, dst, src_a, dst_a, eq, eq_a;
    glGetIntegerv(GL_CURRENT_PROGRAM, &program); glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vao);
    glGetIntegerv(GL_ACTIVE_TEXTURE, &active); p_glActiveTexture(GL_TEXTURE0);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &texture); glGetIntegerv(GL_SAMPLER_BINDING, &sampler);
    glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &unpack); glGetIntegerv(GL_UNPACK_ROW_LENGTH, &row);
    glGetIntegerv(GL_UNPACK_ALIGNMENT, &align); glGetIntegerv(GL_VIEWPORT, view);
    glGetIntegerv(GL_BLEND_SRC_RGB, &src); glGetIntegerv(GL_BLEND_DST_RGB, &dst);
    glGetIntegerv(GL_BLEND_SRC_ALPHA, &src_a); glGetIntegerv(GL_BLEND_DST_ALPHA, &dst_a);
    glGetIntegerv(GL_BLEND_EQUATION_RGB, &eq); glGetIntegerv(GL_BLEND_EQUATION_ALPHA, &eq_a);
    const GLenum caps[] = {GL_BLEND, GL_DEPTH_TEST, GL_CULL_FACE, GL_SCISSOR_TEST, GL_STENCIL_TEST,
#if !defined(PSX_GL_ES)
                           GL_FRAMEBUFFER_SRGB,
#endif
    };
    constexpr int kCaps = sizeof caps / sizeof *caps;
    GLboolean was[kCaps], mask[4];
    for (int i = 0; i < kCaps; ++i) { was[i] = glIsEnabled(caps[i]); glDisable(caps[i]); }
    glGetBooleanv(GL_COLOR_WRITEMASK, mask);

    glColorMask(1, 1, 1, 1);
    glEnable(GL_BLEND);
    p_glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE);
    p_glBlendEquationSeparate(GL_FUNC_ADD, GL_FUNC_ADD);
    glBindTexture(GL_TEXTURE_2D, tex); p_glBindSampler(0, 0);
    if (upload) {
        p_glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
        glPixelStorei(GL_UNPACK_ROW_LENGTH, 0); glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    glViewport(x, y, w * scale, h * scale);
    p_glUseProgram(m.program); p_glUniform1i(m.place_of_t, 0);
    p_glBindVertexArray(m.vao);
    glDrawArrays(GL_TRIANGLES, 0, 3);

    p_glBindVertexArray((GLuint)vao); p_glUseProgram((GLuint)program);
    glViewport(view[0], view[1], view[2], view[3]);
    glBindTexture(GL_TEXTURE_2D, (GLuint)texture); p_glBindSampler(0, (GLuint)sampler);
    p_glBindBuffer(GL_PIXEL_UNPACK_BUFFER, (GLuint)unpack);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, row); glPixelStorei(GL_UNPACK_ALIGNMENT, align);
    p_glBlendFuncSeparate(src, dst, src_a, dst_a); p_glBlendEquationSeparate(eq, eq_a);
    for (int i = 0; i < kCaps; ++i) (was[i] ? glEnable : glDisable)(caps[i]);
    glColorMask(mask[0], mask[1], mask[2], mask[3]);
    p_glActiveTexture((GLenum)active);
}

/* The clock of the speedrun timer, in its corner of the picture. */
void draw_clock(int fb_w, int fb_h) {
    static std::string was;
    static int cw = 0, ch = 0;
    static std::vector<uint32_t> px;
    const auto lines = bof3_timer_lines();
    if (lines.empty()) return;
    const int scale = dots() > 0 ? scale_for(fb_w, fb_h) : std::max(1, (fb_h + 60) / 300), corner = bof3_timer_corner();
    std::string now;
    for (const auto &l : lines) now += l.text + (char)('0' + l.tone);
    const bool fresh = now != was || !m.clock;
    if (fresh) {
        was = now;
        if (!m.clock) glGenTextures(1, &m.clock);
        cw = 0; ch = (int)lines.size() * 11 + 7;
        for (const auto &l : lines) cw = std::max(cw, width(l.text) + 12);
        std::swap(px, m.px); std::swap(cw, m.w); std::swap(ch, m.h);
        m.px.assign((size_t)m.w * m.h, rgba(0, 0, 0, 176));
        static constexpr uint32_t kTones[] = {kText, kDim, kGold, rgba(112, 224, 128), rgba(255, 136, 104)};
        for (size_t i = 0; i < lines.size(); ++i) write(m.w - 6 - width(lines[i].text), 5 + 11 * (int)i, lines[i].text, kTones[lines[i].tone]);
        std::swap(px, m.px); std::swap(cw, m.w); std::swap(ch, m.h);
    }
    const int gap = 6 * scale;
    blit(m.clock, px, cw, ch, scale, corner & 1 ? gap : fb_w - gap - cw * scale, corner & 2 ? gap : fb_h - gap - ch * scale, fresh);
}

/* Captions: the page on the screen once more, in large plain letters at the top of the picture. */
void draw_caption(int fb_w, int fb_h) {
    static unsigned was = 0;
    static int w = 0, h = 0, columns_was = 0;
    static std::vector<uint32_t> px;
    const int scale = std::max(1, fb_h / 220), columns = std::min(48, fb_w / scale / 8 - 4);
    const unsigned now = bof3_caption_number();
    const bool fresh = now != was || columns != columns_was || !m.caption;
    if (fresh) {
        was = now; columns_was = columns;
        const auto lines = bof3_caption_lines(columns);
        w = h = 0;
        if (!lines.empty()) {
            if (!m.caption) glGenTextures(1, &m.caption);
            for (const auto &l : lines) w = std::max(w, width(l) + 16);
            h = (int)lines.size() * 12 + 12;
            std::swap(px, m.px); std::swap(w, m.w); std::swap(h, m.h);
            m.px.assign((size_t)m.w * m.h, rgba(0, 0, 0, 216));
            for (size_t i = 0; i < lines.size(); ++i) write((m.w - width(lines[i])) / 2, 8 + 12 * (int)i, lines[i], rgba(255, 255, 255));
            std::swap(px, m.px); std::swap(w, m.w); std::swap(h, m.h);
        }
    }
    if (h) blit(m.caption, px, w, h, scale, (fb_w - w * scale) / 2, bof3_caption_low() ? 6 * scale : fb_h - 6 * scale - h * scale, fresh);
}

/* "MARK 3", for whoever marks bugs (bof3_playtest.cpp). */
void draw_banner(int fb_w, int fb_h) {
    static GLuint tex = 0;
    const std::string text = bof3_playtest_banner();
    if (text.empty()) return;
    std::vector<uint32_t> px;
    const int scale = std::max(2, fb_h / 220);
    int w = width(text) + 16, h = 21;
    const int bw = w, bh = h;
    std::swap(px, m.px); std::swap(w, m.w); std::swap(h, m.h);
    m.px.assign((size_t)m.w * m.h, rgba(0, 0, 0, 232));
    write(8, 7, text, kGold);
    std::swap(px, m.px); std::swap(w, m.w); std::swap(h, m.h);
    glGenTextures(1, &tex);
    blit(tex, px, bw, bh, scale, (fb_w - bw * scale) / 2, fb_h - (bh + 6) * scale, true);
    glDeleteTextures(1, &tex);
}

void draw_ours(int fb_w, int fb_h) {
    if (!m.open) { draw_clock(fb_w, fb_h); draw_caption(fb_w, fb_h); return; }
    press_wait();
    bof3_achievements_idle();
    if (static Uint64 next = 0; m.page == achievements_page() && !m.list && SDL_GetTicks() >= next) { next = SDL_GetTicks() + 500; build(); }   /* the answer of the site */
    if (m.held != NONE && SDL_GetTicks() >= m.repeat_at) { act(m.held); m.repeat_at = SDL_GetTicks() + 90; }
    static int last_w = 0, last_h = 0;
    static bool last_upright = false;
    const bool redraw = m.dirty || fb_w != last_w || fb_h != last_h || last_upright != upright();
    if (redraw) { last_upright = upright(); paint(fb_w, fb_h); last_w = fb_w; last_h = fb_h; m.dirty = false; }

    blit(m.texture, m.px, m.w, m.h, m.scale, 0, fb_h - m.h * m.scale, redraw);
    if (m.page != map_page() || g_map.w <= 0 || g_map.h <= 0) return;
    static std::vector<uint32_t> px;
    const int w = g_map.w * m.scale, h = g_map.h * m.scale;
    if (!m.map) glGenTextures(1, &m.map);
    if (redraw || px.size() != (size_t)w * h) bof3_map_draw(px, w, h, m.scale, m.close_up, &m.pan_x, &m.pan_y);
    blit(m.map, px, w, h, 1, g_map.x * m.scale, fb_h - (g_map.y + g_map.h) * m.scale, redraw);
}

void on_draw(void *, int fb_w, int fb_h) {
#if !defined(PSX_NO_DEBUG_TOOLS)
    test_keys();
#endif
    if (fb_w <= 0 || fb_h <= 0) return;
    std::lock_guard<std::mutex> lock(m.mutex);
    if (psx_rewind_is_open()) forget();
    if (psx_rewind_is_open() || psx_savestate_menu_is_open()) bof3_mouse_elsewhere();
    m.on_saves = m.open && m.page == slots_page() && m.question.empty();
    bof3_playtest_before_menu(fb_w, fb_h);
    draw_ours(fb_w, fb_h);
    bof3_playtest_after_menu(fb_w, fb_h);
    draw_banner(fb_w, fb_h);
}

int on_attach(void *, void *window, void *, const PsxMenuHost *host) {
    if (!load_gl()) {
#if defined(__ANDROID__)
        std::fprintf(stdout, "psxrecomp: in-game menu not started: %s\n", s_no_menu);
        std::fflush(stdout);
#endif
        return 0;
    }
    std::lock_guard<std::mutex> lock(m.mutex);
    m.window = static_cast<SDL_Window *>(window);
    m.host = host;
    m.dirty = m.ready = true;
    stretch();
    listen();
    return 1;
}
/* The game ends, or a phone took back what lay in its graphics chip while the game was in the background. Then on_attach
 * comes next, and everything but the pictures stays: the page that is open, the voice, the site's session. */
void on_detach(void *) {
    {
        std::lock_guard<std::mutex> lock(m.mutex);
        if (m.program) p_glDeleteProgram(m.program);
        if (m.vao) p_glDeleteVertexArrays(1, &m.vao);
        if (m.texture) glDeleteTextures(1, &m.texture);
        if (m.clock) glDeleteTextures(1, &m.clock);
        if (m.caption) glDeleteTextures(1, &m.caption);
        if (m.map) glDeleteTextures(1, &m.map);
        m.program = m.vao = m.texture = m.clock = m.caption = m.map = 0;
        m.dirty = true;
        bof3_playtest_detach();
        if (m.host && !m.host->session_ending) return;
        m.host = nullptr;
        m.open = m.ready = m.on_saves = false;
    }
    /* What is quick and matters most comes first: a phone does not wait long. */
    bof3_map_close();
    bof3_lifetime_close();
    bof3_voice_close();
    bof3_achievements_close();
}
int is_open(void *) { return m.open && !bof3_auto_busy(); }     /* the pause ends for the moment an auto save takes */
void set_open(void *, int open) { std::lock_guard<std::mutex> lock(m.mutex); if (m.host) show(open != 0); }

#if !defined(PSX_NO_DEBUG_TOOLS)
/* Tests only. "check W H DOTS UPRIGHT" draws every line of every page for that screen and answers which texts touch each other or leave
 * the window; "paint W H DOTS UPRIGHT PAGE ROW FILE" writes one as RGBA; "tap X Y" is a finger on the last one,
 * "pad BUTTON DOWN" a button of a controller. DOTS 0 is a computer. */
std::string judge(const std::vector<Said> &all) {
    std::string found;
    for (size_t i = 0; i < all.size(); ++i) {
        const Said &a = all[i];
        if (a.x < shape.x + 2 || a.x + a.w > shape.x + shape.w - 2 || a.y < 0 || a.y + a.h > m.h) found += " [leaves: " + a.text + "]";
        for (size_t k = i + 1; k < all.size(); ++k) {
            const Said &b = all[k];
            if (a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h) found += " [" + a.text + " x " + b.text + "]";
        }
    }
    return found;
}
int command(const char *args, char *reply, int cap) {
    std::lock_guard<std::mutex> lock(m.mutex);
    char what[16] = "", file[260] = "";
    int w = 0, h = 0, up = 0, page = 0, row = 0;
    float d = 0;
    if (!m.host || std::sscanf(args, "%15s", what) != 1) { std::snprintf(reply, (size_t)cap, "not ready"); return 0; }
    std::vector<Said> all;
    if (!std::strcmp(what, "tap") && std::sscanf(args, "%*s %d %d", &w, &h) == 2) {
        tap(w, h);
        std::snprintf(reply, (size_t)cap, "page %d list %d row %d top %d of %d, note %s, question %s", m.page, m.list, m.row, m.top, (int)m.rows.size(), m.note.c_str(), m.question.c_str());
        return 0;
    }
#if defined(PSX_SDL3)
    if (!std::strcmp(what, "pad") && std::sscanf(args, "%*s %d %d", &w, &h) == 2) {
        SDL_Event e{};
        e.type = h ? PAD_DOWN : PAD_UP; e.gbutton.button = (Uint8)w; e.gbutton.down = h != 0;
        const int taken = take_event(&e);
        std::snprintf(reply, (size_t)cap, "taken %d, open %d page %d row %d", taken, (int)m.open, m.page, m.row);
        return 0;
    }
#endif
    if (std::sscanf(args, "%*s %d %d %f %d %d %d %259s", &w, &h, &d, &up, &page, &row, file) < 4 || w < 100 || h < 100) { std::snprintf(reply, (size_t)cap, "check W H DOTS UPRIGHT | paint W H DOTS UPRIGHT PAGE ROW FILE | tap X Y"); return 0; }
    s_phone.dots = d; s_phone.upright = up != 0;
    if (!std::strcmp(what, "paint")) {
        if (page != m.page) go_page(page);
        m.row = std::clamp(row, 0, std::max(0, (int)m.rows.size() - 1));
        s_said = &all; paint(w, h); s_said = nullptr;
        if (std::ofstream out(file, std::ios::binary); *file && out) out.write((const char *)m.px.data(), (std::streamsize)(m.px.size() * 4));
        std::snprintf(reply, (size_t)cap, "%d %d %d shown %d of %d%s", m.w, m.h, m.scale, m.shown, (int)m.rows.size(), judge(all).c_str());
        return 0;                                       /* the phone stays, for a tap */
    }
    std::string found;
    int drawn = 0;
    const int was = m.page;
    for (int p = 0; p < page_count(); ++p) {
        go_page(p);
        for (int r = 0; r < (int)m.rows.size(); ++r) {
            all.clear(); m.row = r;
            s_said = &all; paint(w, h); s_said = nullptr;
            ++drawn;
            const std::string bad = judge(all);
            if (!bad.empty() && found.size() < 600) found += std::string("\\n") + page_label(p) + " " + std::to_string(r) + bad;
        }
    }
    s_phone = {};
    go_page(was);
    std::snprintf(reply, (size_t)cap, "%d x %d, %d dots each, %d pictures: %s", m.w, m.h, m.scale, drawn, found.empty() ? "nothing touches" : found.c_str());
    return 0;
}
struct Register { Register() { psx_mod_register_command("bof3.menu", command); } } s_register;
#endif

const PsxMenuProvider kProvider = {PSX_MENU_ABI_VERSION, "bof3", nullptr, on_attach, on_event, is_open, set_open, on_draw, on_detach};
const int g_registered = psx_menu_set_provider(&kProvider);
}  // namespace

int bof3_menu_is_open(void) { return m.open; }
int bof3_menu_on_saves(void) { return m.on_saves; }
int bof3_menu_is_ready(void) { return m.ready; }
#if defined(__ANDROID__)
const char *bof3_menu_missing(void) { return s_no_menu; }
#endif
