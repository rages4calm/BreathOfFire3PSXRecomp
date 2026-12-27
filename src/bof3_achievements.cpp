/* RetroAchievements, Casual mode only (see the header). The client is the one of the Breath of Fire II port, on the
 * official rcheevos library (third_party/rcheevos).
 *
 * The set reads the memory of a PlayStation, and the port keeps the game's memory as it is there, so the library looks at
 * it once for every picture. Nothing is changed in the game. Requests run on a thread of their own and never hold it up.
 *
 * What is kept: the name and the sign-in token, in retroachievements.token beside the program. The password is sent once,
 * over HTTPS, and is never written or logged. Without that file the game never contacts the site.
 *
 * Tests only, never in a release: BOF3_RA_HOST names a stand-in server. */
#include "bof3_where.h"
#include "bof3_achievements.h"
#include "bof3_options.h"
extern "C" {
#include "achievements/ra_http.h"
}
#include "host_osd.h"
#include "mod_plugins.h"
#include "rc_client.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <mutex>

namespace {
/* The one disc this port runs, as RetroAchievements knows it: game 11269. The sum of the program on the disc and its name. */
constexpr const char *kDisc = "2f598d7acd95c461ffe66b7faeceb7c7";
constexpr uint32_t kBlanks = us(0x801856C4);
constexpr uint32_t kNotAnUnlock = 101000001;             /* the site's own notes to a client start here */

rc_client_t *s_client = nullptr;
bool s_game = false;                                      /* the set is loaded */
bool s_missing = false;                                   /* tried, and did not get it */
std::mutex s_lock;                                        /* these are written by the network thread */
std::string s_status, s_set, s_message;
int s_message_ms = 0;

void status(const std::string &text) { std::lock_guard<std::mutex> lock(s_lock); s_status = text; }
void set_line(const std::string &text) { std::lock_guard<std::mutex> lock(s_lock); s_set = text; }
void message(const std::string &text, int ms) { std::lock_guard<std::mutex> lock(s_lock); s_message = text; s_message_ms = ms; }
void show_message() {
    std::string text;
    int ms;
    { std::lock_guard<std::mutex> lock(s_lock); text.swap(s_message); ms = s_message_ms; s_message_ms = 0; }
    if (ms) host_osd_push(text.c_str(), ms);
}

std::string token_path() { return std::string(bof3_folder()) + "retroachievements.token"; }
bool load_token(std::string &user, std::string &token) {
    std::ifstream in(token_path());
    std::getline(in, user); std::getline(in, token);
    for (auto *s : {&user, &token}) while (!s->empty() && (s->back() == '\r' || s->back() == ' ')) s->pop_back();
    return !user.empty() && !token.empty();
}

uint32_t RC_CCONV read_memory(uint32_t address, uint8_t *buffer, uint32_t count, rc_client_t *) {
    uint32_t n = 0;
    for (; n < count; ++n) {
        const uint32_t at = address + n;
        if (at < 0x200000) buffer[n] = psx_mod_read_byte(0x80000000u | at);
        else if (at < 0x200400) buffer[n] = psx_mod_read_byte(0x1F800000u + (at - 0x200000));
        else break;
    }
    return n;
}

struct Pending { rc_client_server_callback_t done; void *data; };
void answered(int code, const char *body, size_t length, void *data) {
    const Pending *p = static_cast<Pending *>(data);
    rc_api_server_response_t answer{};
    answer.body = body;
    answer.body_length = length;
    answer.http_status_code = code > 0 ? code : RC_API_SERVER_RESPONSE_RETRYABLE_CLIENT_ERROR;   /* tried again later */
    p->done(&answer, p->data);
    delete p;
}
void RC_CCONV call_server(const rc_api_request_t *request, rc_client_server_callback_t done, void *data, rc_client_t *) {
    RaHttp_Request(request->url, request->post_data && *request->post_data ? request->post_data : nullptr, request->content_type,
                   answered, new Pending{done, data});
}
void RC_CCONV log_line(const char *text, const rc_client_t *) { std::fprintf(stderr, "[ra] %s\n", text); }

void count_set() {
    rc_client_user_game_summary_t sum{};
    rc_client_get_user_game_summary(s_client, &sum);
    set_line(std::to_string(sum.num_unlocked_achievements) + " of " + std::to_string(sum.num_promoted_achievements));
}

void RC_CCONV on_event(const rc_client_event_t *event, rc_client_t *) {
    switch (event->type) {
    case RC_CLIENT_EVENT_ACHIEVEMENT_TRIGGERED:
        if (!event->achievement || event->achievement->id >= kNotAnUnlock) break;
        std::fprintf(stderr, "[ra] unlocked %u: %s\n", event->achievement->id, event->achievement->title);
        message(std::string("Achievement: ") + event->achievement->title + " (" + std::to_string(event->achievement->points) + ")", 6000);
        count_set();
        break;
    case RC_CLIENT_EVENT_GAME_COMPLETED: message("Every achievement unlocked!", 8000); break;
    case RC_CLIENT_EVENT_SERVER_ERROR:
        if (event->server_error) std::fprintf(stderr, "[ra] server: %s\n", event->server_error->error_message ? event->server_error->error_message : "?");
        break;
    case RC_CLIENT_EVENT_DISCONNECTED: message("RetroAchievements: no connection. It keeps trying.", 4000); break;
    case RC_CLIENT_EVENT_RECONNECTED: message("RetroAchievements: connected again.", 3000); break;
    default: break;
    }
}

void RC_CCONV set_loaded(int result, const char *error, rc_client_t *, void *) {
    if (result != RC_OK) {
        s_missing = true;
        set_line("not loaded");
        status(std::string("The achievements could not be loaded: ") + (error ? error : "no answer"));
        std::fprintf(stderr, "[ra] no set (%d): %s\n", result, error ? error : "");
        return;
    }
    s_game = true;
    count_set();
    std::string text;
    { std::lock_guard<std::mutex> lock(s_lock); text = s_set; }
    message("RetroAchievements: " + text + " unlocked", 4000);
    std::fprintf(stderr, "[ra] set loaded, %s\n", text.c_str());
}

void RC_CCONV signed_in(int result, const char *error, rc_client_t *client, void *) {
    if (result != RC_OK) {
        status(std::string("Not signed in: ") + (error ? error : "no answer from the site"));
        std::fprintf(stderr, "[ra] sign-in failed (%d)\n", result);
        return;
    }
    const rc_client_user_t *user = rc_client_get_user_info(client);
    std::ofstream(token_path(), std::ios::trunc) << user->username << "\n" << user->token << "\n";
    status("");
    set_line("loading");
    rc_client_begin_load_game(client, kDisc, set_loaded, nullptr);
}

bool start() {
    if (s_client) return true;
    if (!RaHttp_Available()) { status("This version of the game cannot reach the internet."); return false; }
    s_client = rc_client_create(read_memory, call_server);
    if (!s_client) return false;
    char clause[128], agent[256];
    rc_client_get_user_agent_clause(s_client, clause, sizeof clause);
#if defined(_WIN32)
    const char *system = "Windows";
#elif defined(__ANDROID__)
    const char *system = "Android";
#elif defined(__APPLE__)
    const char *system = "macOS";
#else
    const char *system = "Linux";
#endif
    std::snprintf(agent, sizeof agent, "BreathOfFireIIIRecomp/%s (%s) %s", BOF3_VERSION, system, clause);
    if (!RaHttp_Init(agent)) { rc_client_destroy(s_client); s_client = nullptr; status("No network."); return false; }
    rc_client_enable_logging(s_client, RC_CLIENT_LOG_LEVEL_WARN, log_line);
    rc_client_set_hardcore_enabled(s_client, 0);          /* never: see the header */
    rc_client_set_event_handler(s_client, on_event);
    rc_client_set_allow_background_memory_reads(s_client, 0);
#if !defined(PSX_NO_DEBUG_TOOLS)
    if (const char *host = std::getenv("BOF3_RA_HOST")) rc_client_set_host(s_client, host);
#endif
    s_game = s_missing = false;
    return true;
}
void stop(int wait_ms) {
    if (!s_client) return;
    RaHttp_ShutdownWithin(wait_ms);                      /* an unlock from a moment ago still goes out */
    rc_client_destroy(s_client);
    s_client = nullptr;
    s_game = s_missing = false;
    set_line("");
}

/* Follows the switch and the token file; the launcher may have written one. */
void follow() {
    static unsigned seen = ~0u;
    static bool first = true;
    if (seen == bof3_options_generation) return;
    seen = bof3_options_generation;
    const bool on = bof3_option_index("retroachievements.enabled") != 0;
    std::string user, token;
    if (!on) { stop(0); status(""); first = false; return; }
    if (s_client || !load_token(user, token) || !start()) return;
    (void)first;
    status("Signing in.");
    rc_client_begin_login_with_token(s_client, user.c_str(), token.c_str(), signed_in, nullptr);
}
}  // namespace

void bof3_achievements_step() {
    follow();
    if (!s_client) return;
    show_message();
    static uint32_t last = 0;
    const uint32_t now = psx_mod_read_word(kBlanks);
    if (now == last) return;
    static bool rested = false;
    const bool rests = bof3_cheats_on() != 0;
    /* A save state, a rewind or the page Cheats: what counts up starts over, so that the jump itself unlocks nothing. */
    if (s_game && !rests && (rested || now < last || now - last > 60)) rc_client_reset(s_client);
    last = now;
    rested = rests;
    if (rests) rc_client_idle(s_client); else rc_client_do_frame(s_client);
}
void bof3_achievements_idle() { follow(); if (s_client) rc_client_idle(s_client); }
void bof3_achievements_close() { stop(3000); }

bool bof3_achievements_signed_in() { return s_client && rc_client_get_user_info(s_client); }

void bof3_achievements_sign_in(const std::string &user, std::string password) {
    if (start()) {
        status("Signing in.");
        rc_client_begin_login_with_password(s_client, user.c_str(), password.c_str(), signed_in, nullptr);
    }
    std::fill(password.begin(), password.end(), '\0');
}
void bof3_achievements_sign_out() {
    if (s_client) rc_client_logout(s_client);
    std::remove(token_path().c_str());
    stop(0);
    status("");
}

std::vector<Bof3GuideRow> bof3_achievement_rows(int list) {
    std::vector<Bof3GuideRow> rows;
    if (list == 0) {
        std::string state, set;
        { std::lock_guard<std::mutex> lock(s_lock); state = s_status; set = s_set; }
        const bool on = bof3_option_index("retroachievements.enabled") != 0, in = bof3_achievements_signed_in();
        Bof3GuideRow account;
        account.live = on;
        if (in) {
            const rc_client_user_t *user = rc_client_get_user_info(s_client);
            account.label = "Sign out";
            account.open = -1;
            account.value = user->display_name;
            account.help = state.empty() ? "Forgets the sign-in on this computer. What you unlocked stays on the site." : state;
        } else {
            account.label = "Sign in";
            account.open = -1;
            account.value = "not signed in";
            account.help = !state.empty() ? state : "With your name and password from retroachievements.org. The password is sent there once and never kept; only a sign-in token stays.";
        }
        rows.push_back(account);
        Bof3GuideRow all;
        all.label = "Achievements";
        const bool rests = in && s_game && bof3_cheats_on();
        all.value = rests ? "resting" : in ? set : "";
        all.live = s_game;
        all.open = s_game ? 1 : 0;
        all.help = rests ? "Nothing unlocks while Party health, AP, Max stats, Enemies or Add items and skills on the page Cheats is changed. " + set + " unlocked so far." : s_game ? "All of them, with what they ask for." : in ? state : "Sign in to see them.";
        rows.push_back(all);
        return rows;
    }
    if (!s_game) return rows;
    rc_client_achievement_list_t *all = rc_client_create_achievement_list(s_client, RC_CLIENT_ACHIEVEMENT_CATEGORY_PROMOTED,
                                                                          RC_CLIENT_ACHIEVEMENT_LIST_GROUPING_LOCK_STATE);
    if (!all) return rows;
    for (uint32_t b = 0; b < all->num_buckets; ++b)
        for (uint32_t i = 0; i < all->buckets[b].num_achievements; ++i) {
            const rc_client_achievement_t *a = all->buckets[b].achievements[i];
            if (a->id >= kNotAnUnlock) continue;
            Bof3GuideRow row;
            const bool earned = a->unlocked != RC_CLIENT_ACHIEVEMENT_UNLOCKED_NONE;
            row.label = a->title;
            row.value = earned ? "unlocked" : *a->measured_progress ? a->measured_progress : std::to_string(a->points);
            row.live = !earned;
            row.help = std::string(a->description) + (earned ? "" : " " + std::to_string(a->points) + (a->points == 1 ? " point." : " points."));
            rows.push_back(row);
        }
    rc_client_destroy_achievement_list(all);
    return rows;
}
