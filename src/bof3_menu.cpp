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

#include "bof3_achievements.h"
#include "bof3_guide.h"
#include "bof3_lifetime.h"
#include "bof3_masters.h"
#include "bof3_music.h"
#include "bof3_options.h"
#include "bof3_playtest.h"
#include "bof3_ap.h"
#include "bof3_rando.h"
#include "bof3_touch.h"
#include "bof3_voice.h"
#include "host_keymap.h"
#include "psx_menu_host.h"
#include "psx_sdl.h"
#if defined(PSX_SDL3)
#include <SDL3/SDL_opengl.h>
#else
#include <SDL_opengl.h>
#endif

#include "bof3_font.inc"

extern "C" int psx_savestate_menu_is_open(void);
extern "C" int savestate_slot_compatible(int slot, char *reason, size_t reason_cap);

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
enum Doing { DO_CLOSE = 1, DO_SLOTS, DO_RESTART, DO_QUIT };

struct Menu {
    std::mutex mutex;
    const PsxMenuHost *host = nullptr;
    SDL_Window *window = nullptr;
    std::atomic<bool> open{false};
    bool dirty = true, restart = false, pad = false;   /* pad: the last input came from a controller */
    int list = 0;                       /* the list of the guide that is open */
    int page = 0, row = 0, top = 0, shown = 1;   /* page 0 is the game page, the last one is the save states */
    std::vector<Row> rows;
    std::string note;
    /* a question over the page */
    std::string question;
    int answer = 0, asked_kind = 0, asked_slot = 0;
    /* signing in: 1 the name, 2 the password */
    int typing = 0;
    std::string typed, user;
    /* a held pad button repeats */
    Act held = NONE;
    Uint64 repeat_at = 0;
    int stick_x = 0, stick_y = 0;
    /* canvas */
    int w = 0, h = 0, scale = 1;
    std::vector<uint32_t> px;
    std::vector<unsigned> thumb;
    int thumb_slot = -1;
    /* GL */
    GLuint program = 0, vao = 0, texture = 0, clock = 0, caption = 0;
    int tex_w = 0, tex_h = 0;
} m;

#if defined(__ANDROID__)
constexpr const char *kYes = "OK";
#else
constexpr const char *kYes = "Enter";
#endif
int page_count() { return bof3_page_count() + 3 + bof3_masters_on() + bof3_guide_on() + bof3_stats_page_on(); }
int slots_page() { return page_count() - 1; }
int jukebox_page() { return slots_page() - 1; }
int stats_page() { return bof3_stats_page_on() ? jukebox_page() - 1 : -1; }
int guide_page() { return bof3_guide_on() ? jukebox_page() - 1 - bof3_stats_page_on() : -1; }
int masters_page() { return bof3_masters_on() ? bof3_page_count() + 1 : -1; }
const char *page_label(int p) {
    return p == 0 ? "Menu" : p == slots_page() ? "Saves" : p == masters_page() ? "Masters" : p == guide_page() ? "Guide" : p == stats_page() ? "Stats" : p == jukebox_page() ? "Jukebox" : bof3_page_label(p - 1);
}

int page_called(const char *label) {
    for (int p = 0; p < bof3_page_count(); ++p) if (!std::strcmp(bof3_page_label(p), label)) return p + 1;
    return -1;
}
int achievements_page() { return page_called("RetroAchievements"); }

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
bool usable(const Bof3Option &o) {
    if (bof3_hack_blocks(&o)) return false;
    if (!o.when) return true;
    const Bof3Option *other = bof3_option_find(o.when);
    const std::string all = std::string("|") + o.when_values + "|";
    return all.find("|" + value_of(*other) + "|") != std::string::npos;
}
void set_value(const Bof3Option &o, const std::string &value) {
    if (o.own) {
        bof3_option_set(o.id, value.c_str());
        if (!std::strcmp(o.id, "archipelago.enabled")) { m.restart = true; m.note = "Starts working after a restart."; }
        if (!std::strncmp(o.id, "randomizer.", 11)) { m.restart = true; m.note = "Starts a new game when the game restarts."; }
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
    if (m.page == 0) {
        action(DO_CLOSE, "Back to the game", "");
        action(DO_SLOTS, "Save states", "Keep a moment and come back to it. The game's own saves at the diary are separate.");
        action(DO_RESTART, "Restart the game", m.restart
            ? "Some of your changes start working after a restart. Save first: the game starts from the title."
            : "Starts again from the title. Save first.");
        action(DO_QUIT, "Quit", "Closes the game. Save first.");
    } else if (m.page == masters_page()) {
        for (const Bof3Pupil &p : bof3_masters_ready() ? bof3_pupils() : std::vector<Bof3Pupil>()) {
            Row r; r.kind = Row::PUPIL; r.pupil = p; r.pick = p.master; r.label = p.name;
            describe(r);
            m.rows.push_back(r);
        }
        if (m.rows.empty()) action(0, "Not now", "Masters can be changed while the party walks around, not in battles, scenes or shops.", false);
    } else if (m.page == guide_page() || m.page == stats_page()) {
        const bool guide = m.page == guide_page();
        if (m.list) { Row r; r.kind = Row::GUIDE; r.label = guide ? "Back to the guide" : "Back to the numbers"; m.rows.push_back(r); }
        for (const Bof3GuideRow &g : guide ? bof3_guide_rows(m.list) : bof3_stats_rows(m.list)) {
            Row r; r.kind = Row::GUIDE; r.number = g.open; r.label = (m.list ? "  " : "") + g.label; r.value = g.value; r.help = g.help; r.live = g.live; r.middle = g.middle;
            m.rows.push_back(r);
        }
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
    } else {
        for (int i = 0; i < bof3_option_count(); ++i) {
            const Bof3Option *o = bof3_option(i);
            if (o->page != m.page - 1) continue;
#if defined(__ANDROID__)
            if (o->desktop) continue;
#endif
            Row r; r.kind = Row::OPTION; r.option = o; r.label = o->label; r.help = o->help; r.live = usable(*o);
            const std::string value = bof3_hack_blocks(o) ? o->def : value_of(*o);
            const int at = choice_of(*o, value);
            r.value = at >= 0 ? o->labels[at] : o->stick ? std::to_string(percent(value)) + "%" : value;
            if (!o->count) {                            /* the seed: written in the launcher, drawn anew here */
                r.value = value.empty() ? "a new one" : value.size() > 24 ? value.substr(0, 22) + ".." : value;
                r.help = "Left or right makes up a new one. The same seed with the same choices is the same game for everybody. The launcher takes a seed of a friend.";
                if (std::strcmp(o->id, "randomizer.seed")) { r.live = false; r.help = "Set in the launcher."; if (value.empty()) r.value = "not set"; }
            }
            if (!m.list) m.rows.push_back(r);
        }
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
void write(int x, int y, const std::string &s, uint32_t c, int size = 1) {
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
        const std::string word = s.substr(at, space - at);
        if (!lines.back().empty() && lines.back().size() + 1 + word.size() > across) lines.emplace_back();
        if (!lines.back().empty()) lines.back() += ' ';
        lines.back() += word;
        at = space + 1;
    }
    return lines;
}
constexpr int kRowHeight = 16, kHead = 54, kFoot = 24, kHelp = 60;
constexpr int kThumbW = 128, kThumbH = 96;     /* the toolkit gives this size only (savestate.h) */
struct Box { int x, w, tabs_y; } box;
struct Tab { int x, w; };
std::vector<Tab> g_tabs;

void paint(int fb_w, int fb_h) {
    m.scale = std::max(1, (fb_h + 60) / 300);
    m.scale = std::max(1, std::min(m.scale, fb_w / 300));
    m.w = fb_w / m.scale; m.h = fb_h / m.scale;
    m.px.assign((size_t)m.w * m.h, kShade);
    box.w = std::min(m.w - 8, 440); box.x = (m.w - box.w) / 2;
    const int x = box.x, w = box.w, left = x + 14, right = x + w - 14;
#if defined(__ANDROID__)
    const bool touch = !m.pad, beside = touch && !bof3_touch_below();
#else
    const bool touch = false, beside = false;
#endif
    /* On a narrow screen the direction pad and the Back button lie over the lower corners: the text there keeps between them. */
    const int text_left = beside ? std::max(left, 104) : left, text_right = beside ? std::min(right, m.w - 112) : right;
    for (int j = 0; j < m.h; ++j) std::fill_n(m.px.begin() + (size_t)j * m.w + x, w, j < 30 || j >= m.h - kFoot ? kBar : kPanel);
    fill(x, 0, 1, m.h, kStoneDark); fill(x + 1, 0, 1, m.h, kStone); fill(x + w - 2, 0, 1, m.h, kStone); fill(x + w - 1, 0, 1, m.h, kStoneDark);
    write(left, 8, "SETTINGS", kGold, 2);
    if (m.restart) write(right - width("Restart to apply"), 12, "Restart to apply", kDim);
    else if (const std::string playing = (bof3_rando_on() ? "Seed " + bof3_rando_seed() : std::string(bof3_hack_name())).substr(0, (size_t)(right - left - 144) / 8); !playing.empty()) write(right - width(playing), 12, playing, kDim);
    fill(x + 2, 30, w - 4, 1, kStoneDark);
    /* tabs */
    g_tabs.clear();
    const int pages = page_count();
    int total = 0;
    for (int p = 0; p < pages; ++p) total += width(page_label(p));
    int gap = (right - left - total) / std::max(1, pages - 1), first = 0, last = pages - 1;
    if (gap < 8) {                                   /* too many for the panel: the ones around the chosen page */
        gap = 10;
        const int room = right - left - 24;
        int used = width(page_label(m.page));
        for (first = last = m.page;;) {
            const int before = first > 0 ? gap + width(page_label(first - 1)) : 1 << 20, after = last < pages - 1 ? gap + width(page_label(last + 1)) : 1 << 20;
            if (used + after <= room && (last - m.page <= m.page - first || used + before > room)) { used += after; ++last; }
            else if (used + before <= room) { used += before; --first; }
            else break;
        }
        if (first > 0) write(left, 37, "<", kDim);
        if (last < pages - 1) write(right - 8, 37, ">", kDim);
    }
    int tx = left + (first > 0 ? 14 : 0);
    box.tabs_y = 36;
    for (int p = 0; p < pages; ++p) {
        if (p < first || p > last) { g_tabs.push_back({-1000, 0}); continue; }
        const std::string name = page_label(p);
        write(tx, 37, name, p == m.page ? kGold : kText);
        if (p == m.page) fill(tx, 47, width(name), 1, kGold);
        g_tabs.push_back({tx, width(name)});
        tx += width(name) + std::min(gap, 24);
    }
    fill(x + 2, 50, w - 4, 1, kStoneDark);
    /* rows */
    const bool slots = m.page == slots_page();
    const size_t help_across = (size_t)std::max(8, (text_right - text_left) / 8);
    std::vector<std::string> help;
    int help_h = slots ? kThumbH + 12 : touch ? kHelp + 12 : kHelp;
    if (!slots && !m.rows.empty()) {                 /* room for the longest text of the page, and for a note under it */
        const Row &r = m.rows[m.row];
        std::string say = r.help;
        if (r.option && bof3_hack_blocks(r.option)) say = std::string("Not with ") + bof3_hack_name() + (bof3_rando_on() && r.option->clash == 2 ? "." : r.option->clash == 1 ? ", which brings its own changes." : ": only for the original English game.");
        else if (r.option && !r.live) say = std::string("Needs \"") + bof3_option_find(r.option->when)->label + "\". " + say;
        help = wrap(say, help_across);
        size_t most = help.size();
        for (const Row &other : m.rows) most = std::max(most, wrap(other.help, help_across).size());
        help_h = std::max(help_h, std::min(17 + 11 * (int)most, m.h - kHead - kFoot - 6 - 4 * kRowHeight));
    }
    m.shown = std::max(1, (m.h - kHead - kFoot - help_h - 6) / kRowHeight);
    if (m.row < m.top) m.top = m.row;
    if (m.row >= m.top + m.shown) m.top = m.row - m.shown + 1;
    m.top = std::clamp(m.top, 0, std::max(0, (int)m.rows.size() - m.shown));
    for (int i = m.top; i < std::min((int)m.rows.size(), m.top + m.shown); ++i) {
        const Row &r = m.rows[i];
        const int y = kHead + (i - m.top) * kRowHeight;
        const bool on = i == m.row;
        if (on) fill(left - 6, y, right - left + 12, kRowHeight, kSelected);
        if (on) { fill(left - 6, y, right - left + 12, 1, kGold); fill(left - 6, y + kRowHeight - 1, right - left + 12, 1, kGold); }
        const uint32_t c = !r.live ? kDim : on ? kGold : kText;
        const int from = left + (r.option && r.option->when ? 12 : 0);
        std::string label = r.label, v = on && (r.kind == Row::OPTION || r.kind == Row::PUPIL) && r.live ? "< " + r.value + " >" : r.value;
        if (!v.empty()) {                                /* a narrow picture: without the arrows, and then a shorter name */
            const int room = right - from - 8;
            if (width(label) + width(v) > room) v = r.value;
            if (width(label) + width(v) > room) label = label.substr(0, (size_t)std::max(3, (room - width(v)) / 8 - 2)) + "..";
        }
        write(from, y + 4, label, c);
        write(right - width(v), y + 4, v, c);
        if (!r.middle.empty()) write(right - 96 - width(r.middle), y + 4, r.middle, c);
    }
    if (m.top > 0) write(right + 2, kHead, "^", kStone);
    if (m.top + m.shown < (int)m.rows.size()) write(right + 2, kHead + (m.shown - 1) * kRowHeight + 6, "v", kStone);
    /* help */
    int y = m.h - kFoot - help_h;
    fill(left, y, right - left, 1, kStoneDark);
    y += 6;
    if (slots) {
        if (m.thumb_slot != m.row) {
            m.thumb.assign(kThumbW * kThumbH, 0);
            m.thumb_slot = m.row;
            if (!m.host->state_thumb(m.row, m.thumb.data(), kThumbW, kThumbH)) m.thumb.clear();
        }
        fill(text_left, y, kThumbW, kThumbH, kBar);
        for (int j = 0; j < kThumbH && !m.thumb.empty(); ++j)
            for (int i = 0; i < kThumbW; ++i) {
                const unsigned p = m.thumb[j * kThumbW + i];
                if (y + j < m.h && text_left + i < m.w) m.px[(size_t)(y + j) * m.w + text_left + i] = rgba(p >> 16 & 255, p >> 8 & 255, p & 255);
            }
        if (m.thumb.empty()) write(text_left + (kThumbW - 40) / 2, y + (kThumbH - 8) / 2, "Empty", kDim);
        int ty = y;
        for (const auto &line : wrap(m.host->state_available() ? "A save state keeps the exact moment. The game's own saves at the diary are safer to keep for long." : "Save states are not available right now.", (right - text_left - kThumbW - 12) / 8))
            { write(text_left + kThumbW + 12, ty, line, kText); ty += 11; }
        if (!m.note.empty()) for (const auto &line : wrap(m.note, (right - text_left - kThumbW - 12) / 8)) { write(text_left + kThumbW + 12, ty + 8, line, kGold); ty += 9; }
    } else if (!m.rows.empty()) {
        int ty = y;
        for (const auto &line : help) { if (ty + 8 < m.h - kFoot - (m.note.empty() ? 0 : 11)) write(text_left, ty, line, kText); ty += 11; }
        if (!m.note.empty()) write(text_left, m.h - kFoot - 11, m.note, kGold);
    }
    /* foot */
    fill(x + 2, m.h - kFoot, w - 4, 1, kStoneDark);
    const std::string foot = touch ? (slots ? "Tap: load   Save: save here   Back: close" : "Tap a line, or use the buttons") : m.pad ? (slots ? "A: load   X: save   L1/R1: page   B: back" : "D-pad: choose   L1/R1: page   B: back") : slots ? "Enter: load   S: save   Q/E: page   Esc: back" : "Arrows: choose   Q/E: page   Esc: back";
    write(left, m.h - kFoot + 8, foot, kDim);
    /* signing in */
    if (m.typing) {
        const int qw = 330, qh = 96, qx = (m.w - qw) / 2, qy = (m.h - qh) / 2;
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
        const int qw = 300, qh = 40 + (int)lines.size() * 11, qx = (m.w - qw) / 2, qy = (m.h - qh) / 2;
        fill(qx - 2, qy - 2, qw + 4, qh + 4, kStone); fill(qx, qy, qw, qh, kBar);
        int ty = qy + 10;
        for (const auto &line : lines) { write(qx + 14, ty, line, kText); ty += 11; }
        write(qx + 70, qy + qh - 16, m.answer ? "  No" : "> No", m.answer ? kText : kGold);
        write(qx + 180, qy + qh - 16, m.answer ? "> Yes" : "  Yes", m.answer ? kGold : kText);
    }
}

/* ---- acting ---- */
void ask(const std::string &text, int kind, int slot = 0) { m.question = text; m.answer = 0; m.asked_kind = kind; m.asked_slot = slot; m.dirty = true; }
void type_in(int what);
void show(bool open) {
    if (open == m.open) return;
    m.note.clear(); m.question.clear(); m.held = NONE; m.stick_x = m.stick_y = 0;
    if (!open && m.typing) type_in(0);
    if (open) { m.page = 0; m.row = m.top = m.list = 0; m.thumb_slot = -1; build(); }
    m.open = open;
    m.host->set_paused(open ? 1 : 0);
}
void go_page(int page) { m.page = (page + page_count()) % page_count(); m.row = m.top = m.list = 0; m.note.clear(); m.thumb_slot = -1; build(); }
void open_list(int list) {
    const int from = m.list;
    m.list = list; m.row = m.top = 0; m.note.clear();
    build();
    for (int i = 0; !list && i < (int)m.rows.size(); ++i)
        if (m.rows[i].number == from) m.row = i;
    if (list && m.rows.size() > 1) m.row = 1;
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

void change(const Row &r, int by) {
    if (!r.live) return;
    m.note.clear();
    const Bof3Option &o = *r.option;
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
            if (m.asked_kind == DO_QUIT) { show(false); m.host->request_exit(PSX_MENU_EXIT_QUIT); }
            else if (m.asked_kind == DO_RESTART) {
                show(false);
                if (m.host->session_set) m.host->session_set(PSX_MENU_SESSION_RESTART_GAME, 1);
                m.host->request_exit(PSX_MENU_EXIT_RELAUNCH);
            } else if (m.asked_kind == ASK_MASTER) {
                if (m.row < (int)m.rows.size() && m.rows[m.row].kind == Row::PUPIL)
                    bof3_master_choose(m.rows[m.row].pupil.who, m.rows[m.row].pick);
                build();
            } else if (m.asked_kind == ASK_SIGN_OUT) { bof3_achievements_sign_out(); build(); }
            else if (m.asked_kind == ASK_LOAD) { if (m.host->state_load(m.asked_slot)) show(false); else m.note = "Could not load."; }
            else if (m.asked_kind == ASK_SAVE) { if (m.host->state_save(m.asked_slot)) show(false); else m.note = "Could not save."; }
        }
        return;
    }
    const int count = (int)m.rows.size();
    switch (a) {
    case UP: if (count) { m.row = (m.row + count - 1) % count; m.note.clear(); } break;
    case DOWN: if (count) { m.row = (m.row + 1) % count; m.note.clear(); } break;
    case PREV: go_page(m.page - 1); break;
    case NEXT: go_page(m.page + 1); break;
    case BACK: if (m.list) open_list(0); else if (m.page == 0) show(false); else go_page(0); break;
    case TOGGLE: show(false); break;
    case LEFT: case RIGHT:
        if (count && m.rows[m.row].kind == Row::OPTION) change(m.rows[m.row], a == LEFT ? -1 : 1);
        else if (count && m.rows[m.row].kind == Row::PUPIL) turn_master(m.rows[m.row], a == LEFT ? -1 : 1);
        else go_page(m.page + (a == LEFT ? -1 : 1));
        break;
    case OK: {
        if (!count) break;
        const Row r = m.rows[m.row];
        if (r.kind == Row::OPTION) change(r, 1);
        else if (r.kind == Row::PUPIL) {
            if (r.pick == r.pupil.master) {
                if (bof3_master_learn(r.pupil.who)) m.note = "Learned when you go back to the game.";
            } else ask(r.pupil.master < 0 ? "Study with " + bof3_master_name(r.pick) + "?"
                                          : "Leave " + bof3_master_name(r.pupil.master) + "? The levels studied there start over.", ASK_MASTER);
        } else if (r.kind == Row::GUIDE) {
            if (m.list && !m.row) open_list(0);
            else if (r.number < 0) {
                if (!r.live) break;
                if (bof3_achievements_signed_in()) ask("Sign out of RetroAchievements?", ASK_SIGN_OUT);
                else type_in(1);
            } else if (r.number) open_list(r.number);
        } else if (r.kind == Row::SONG) {
            if (!r.live) break;
            bof3_jukebox_play(r.number);
            m.note = r.number ? "Plays when you go back to the game." : "The music of the place comes back.";
            build();
        } else if (r.kind == Row::SLOT) {
            if (!m.host->state_available()) break;
            if (r.live && !savestate_slot_compatible(r.number, nullptr, 0)) m.note = "From another version, does not load.";
            else if (r.live) ask("Load slot " + std::to_string(r.number + 1) + "? What you did since your last save is lost.", ASK_LOAD, r.number);
            else if (m.host->state_save(r.number)) show(false);
        } else if (r.number == DO_CLOSE) show(false);
        else if (r.number == DO_SLOTS) go_page(slots_page());
        else if (r.number == DO_RESTART) ask("Restart the game? What you have not saved is lost.", DO_RESTART);
        else if (r.number == DO_QUIT) ask("Quit the game? What you have not saved is lost.", DO_QUIT);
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
    if (press && y >= box.tabs_y - 4 && y < box.tabs_y + 14)
        for (int p = 0; p < (int)g_tabs.size(); ++p)
            if (x >= g_tabs[p].x - 4 && x < g_tabs[p].x + g_tabs[p].w + 4) { go_page(p); return; }
    const int row = m.top + (y - kHead) / kRowHeight;
    if (x < box.x || x >= box.x + box.w || y < kHead || row >= std::min((int)m.rows.size(), m.top + m.shown)) return;
    if (row != m.row) { m.row = row; m.note.clear(); m.dirty = true; }
    if (press && m.rows[m.row].kind == Row::PUPIL) act(x > box.x + box.w / 2 ? RIGHT : OK);
    else if (press) act(m.rows[m.row].kind == Row::OPTION && x < box.x + box.w - 14 - 8 * ((int)m.rows[m.row].value.size() + 2) && x > box.x + box.w / 2 ? LEFT : OK);
}

/* The save state key (F7 unless the player chose another) goes straight to the saves, and closes them again. */
bool saves_key(const SDL_Event *e) {
    return e->type == SDL_KEYDOWN && !KEY_REPEAT(e) && host_keymap_match_event(HOST_KEYMAP_SAVE_STATE_MENU, KEY_OF(e), KEY_SCAN(e), (int)KEY_MOD(e));
}
int take_event(const SDL_Event *e) {
    if (!m.host) return 0;
    if (e->type == SDL_KEYDOWN && !m.typing && !(KEY_MOD(e) & (KMOD_CTRL | KMOD_ALT)) && bof3_playtest_on()) {
        const int k = KEY_OF(e);
        if (k == SDLK_b || k == SDLK_n || k == SDLK_COMMA) {
            const std::string over = m.open ? "menu page " + std::to_string(m.page) + ", row " + std::to_string(m.row) : "";
            return KEY_REPEAT(e) || bof3_playtest_key(k == SDLK_COMMA ? ',' : k == SDLK_b ? 'b' : 'n', m.open ? over.c_str() : nullptr);
        }
    }
    static bool l3 = false, r3 = false;
    if (e->type == PAD_DOWN || e->type == PAD_UP) {
        if (PAD_BUTTON(e) == B_L3) l3 = e->type == PAD_DOWN;
        if (PAD_BUTTON(e) == B_R3) r3 = e->type == PAD_DOWN;
    }
    if (!m.open) {
        if (e->type == SDL_MOUSEWHEEL) bof3_mouse_wheel(e->wheel.y > 0 ? 1 : e->wheel.y < 0 ? -1 : 0);
        const bool key = e->type == SDL_KEYDOWN && !KEY_REPEAT(e) && KEY_OF(e) == SDLK_ESCAPE;
        const bool pad = e->type == PAD_DOWN && (PAD_BUTTON(e) == B_GUIDE || (l3 && r3)), saves = saves_key(e);
        if ((!key && !pad && !saves) || psx_savestate_menu_is_open()) return 0;
        m.pad = pad;
        show(true);
        if (saves) go_page(slots_page());
        return 1;
    }
    const bool from_controller = e->type == PAD_DOWN || (e->type == PAD_MOVE && std::abs(PAD_VALUE(e)) > 18000);
    if (from_controller != m.pad && (from_controller || e->type == SDL_KEYDOWN || e->type == SDL_MOUSEBUTTONDOWN)) {
        m.pad = from_controller;
        m.dirty = true;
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
    case SDL_MOUSEMOTION: click((float)e->motion.x, (float)e->motion.y, false); return 1;
    case SDL_MOUSEBUTTONDOWN:
        if (e->button.button == SDL_BUTTON_LEFT) click((float)e->button.x, (float)e->button.y, true);
        else if (e->button.button == SDL_BUTTON_RIGHT) act(BACK);
        return 1;
    case SDL_MOUSEWHEEL: act(e->wheel.y > 0 ? UP : DOWN); return 1;
    default: return 0;
    }
}

int on_event(void *, const void *raw) {
    std::lock_guard<std::mutex> lock(m.mutex);
    return take_event(static_cast<const SDL_Event *>(raw));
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
#if defined(__ANDROID__)
#define SHADER_VERSION "#version 300 es\nprecision highp float;\nprecision highp sampler2D;\n"
#else
#define SHADER_VERSION "#version 330 core\n"
#endif
#define DECLARE(type, name) type p_##name = nullptr;
GL_FUNCTIONS(DECLARE)

constexpr GLfloat kMark = 123.25f;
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
#if defined(__ANDROID__)
    if (!linked) s_no_menu = "the phone refused the menu's shader";
#endif
    p_glGenVertexArrays(1, &m.vao);
    glGenTextures(1, &m.texture);
    m.tex_w = m.tex_h = 0;
    GLint bound = 0;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &bound);
    glBindTexture(GL_TEXTURE_2D, m.texture);
    glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAX_LOD, kMark);
    glBindTexture(GL_TEXTURE_2D, (GLuint)bound);
    return linked != 0;
}

/* A phone may throw everything in the graphics chip away while the game is in the background, and the engine then starts
 * afresh. Our own picture carries a mark nobody else uses, so a stranger with the same number is not mistaken for it. */
void keep_gl() {
    GLfloat mark = 0;
    if (glIsTexture(m.texture)) {
        GLint bound = 0;
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &bound);
        glBindTexture(GL_TEXTURE_2D, m.texture);
        glGetTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_MAX_LOD, &mark);
        glBindTexture(GL_TEXTURE_2D, (GLuint)bound);
    }
    if (mark == kMark) return;
    m.program = m.vao = m.texture = m.clock = m.caption = 0;
    m.dirty = true;
    load_gl();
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
    for (const auto &name : names) {
        SDL_Event e{};
        if (name.rfind("pad", 0) == 0) {
            e.type = PAD_DOWN;
#if defined(PSX_SDL3)
            e.gbutton.button = (Uint8)std::atoi(name.c_str() + 3); e.gbutton.down = true;
#else
            e.cbutton.button = (Uint8)std::atoi(name.c_str() + 3); e.cbutton.state = 1;
#endif
            SDL_PushEvent(&e); e.type = PAD_UP; SDL_PushEvent(&e);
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
        e.key.key = SDL_GetKeyFromName(name.c_str()); e.key.down = true;
#else
        e.key.keysym.sym = SDL_GetKeyFromName(name.c_str()); e.key.state = SDL_PRESSED;
#endif
        SDL_PushEvent(&e); e.type = SDL_KEYUP; SDL_PushEvent(&e);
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
#if !defined(__ANDROID__)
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
    p_glUseProgram(m.program); p_glUniform1i(p_glGetUniformLocation(m.program, "t"), 0);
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
    const int scale = std::max(1, (fb_h + 60) / 300), corner = bof3_timer_corner();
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
    bof3_achievements_idle();
    if (static Uint64 next = 0; m.page == achievements_page() && !m.list && SDL_GetTicks() >= next) { next = SDL_GetTicks() + 500; build(); }   /* the answer of the site */
    if (m.held != NONE && SDL_GetTicks() >= m.repeat_at) { act(m.held); m.repeat_at = SDL_GetTicks() + 90; }
    static int last_w = 0, last_h = 0;
    const bool redraw = m.dirty || fb_w != last_w || fb_h != last_h;
    if (redraw) { paint(fb_w, fb_h); last_w = fb_w; last_h = fb_h; m.dirty = false; }

    blit(m.texture, m.px, m.w, m.h, m.scale, 0, fb_h - m.h * m.scale, redraw);
}

void on_draw(void *, int fb_w, int fb_h) {
#if !defined(PSX_NO_DEBUG_TOOLS)
    test_keys();
#endif
    if (fb_w <= 0 || fb_h <= 0) return;
    std::lock_guard<std::mutex> lock(m.mutex);
    keep_gl();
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
    m.dirty = true;
    return 1;
}
void on_detach(void *) {
    std::lock_guard<std::mutex> lock(m.mutex);
    if (m.program) p_glDeleteProgram(m.program);
    if (m.vao) p_glDeleteVertexArrays(1, &m.vao);
    if (m.texture) glDeleteTextures(1, &m.texture);
    if (m.clock) glDeleteTextures(1, &m.clock);
    if (m.caption) glDeleteTextures(1, &m.caption);
    m.program = m.vao = m.texture = m.clock = m.caption = 0;
    bof3_playtest_detach();
    bof3_lifetime_close();
    bof3_voice_close();
    bof3_achievements_close();
    m.host = nullptr; m.open = false;
}
int is_open(void *) { return m.open || bof3_touch_paused(); }
void set_open(void *, int open) { std::lock_guard<std::mutex> lock(m.mutex); if (m.host) show(open != 0); }

const PsxMenuProvider kProvider = {PSX_MENU_ABI_VERSION, "bof3", nullptr, on_attach, on_event, is_open, set_open, on_draw, on_detach};
const int g_registered = psx_menu_set_provider(&kProvider);
}  // namespace

int bof3_menu_is_open(void) { return m.open; }
int bof3_menu_on_saves(void) { std::lock_guard<std::mutex> lock(m.mutex); return m.open && m.page == slots_page() && m.question.empty(); }
int bof3_menu_is_ready(void) { std::lock_guard<std::mutex> lock(m.mutex); return m.host != nullptr; }
#if defined(__ANDROID__)
const char *bof3_menu_missing(void) { return s_no_menu; }
#endif
void bof3_menu_pause(void) {
    std::lock_guard<std::mutex> lock(m.mutex);
    if (m.host && !m.open) m.host->set_paused(bof3_touch_paused());
}
