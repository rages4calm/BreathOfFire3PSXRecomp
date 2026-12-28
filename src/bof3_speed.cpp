/* How fast the game really runs, for the log and the problem report: "it is slow" can be the phone, the heat or one place on
 * the map, and these numbers tell them apart. Nothing is written while all is well, but for two lines every ten minutes.
 *
 * And smooth motion waits while the game is behind: a picture in between that nobody has time for would hold up the game, and
 * with it the sound. Without it the game catches up at once, so the music plays on and only the motion is less smooth. */
#include "bof3_where.h"
#include "bof3_loader.h"
#include "bof3_options.h"
#include "bof3_touch.h"
#include "mod_plugins.h"
#include "psx_sdl.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

extern "C" int psx_audio_out_stats(double *fill_ms, double *target_ms, uint64_t *underruns, uint64_t *overflow_drops, double *correction, int *legacy, int *host_rate);      /* main.cpp of the toolkit */

namespace {
constexpr uint32_t kPictures = us(0x801856C4);             /* Vcount: the PlayStation's own count of pictures, about 59.8 a second */
constexpr uint32_t kGameMode = us(0x80143B90), kArea = us(0x80143F00), kTitleStep = us(0x80143C10);
double rate() { return bof3_pictures_50() ? 49.75 : 59.82; }
constexpr int kSlow = 96, kFast = 110;                 /* per cent; above it the player is fast-forwarding */

struct Count { int seconds = 0, slow = 0, worst = 100, mode = 0, area = 0, dry = 0; double sum = 0, longest = 0; };
Count s_long, s_minute;
double s_last = 0, s_time = 0, s_gap = 0, s_behind = 0;
int s_left_out = 0;                                    /* pictures in between that were left out, this minute */
uint32_t s_seen = 0, s_made = 0;
uint64_t s_dry = 0;

/* How often the sound ran dry since the start: each time one hears a gap. */
uint64_t dry() {
    double fill, target, correction;
    uint64_t times = 0, lost;
    int old, rate;
    psx_audio_out_stats(&fill, &target, &times, &lost, &correction, &old, &rate);
    return times;
}

void say(const Count &c, const char *what) {
    std::printf("[speed] %s: %d seconds at %.0f%%, slowest %d%%, longest step %.0f ms, %d slow", what, c.seconds, c.sum / std::max(1, c.seconds), c.worst, c.longest, c.slow);
    if (c.slow) std::printf(" (worst: map %d, mode %d)", c.area, c.mode);
    if (c.dry) std::printf(", %d gaps in the sound", c.dry);
    if (s_left_out) std::printf(", %d pictures in between left out", s_left_out);
    std::printf("\n");
    std::fflush(stdout);
}
void add(Count &c, int speed, double longest) {
    ++c.seconds; c.sum += speed; c.longest = std::max(c.longest, longest);
    c.slow += speed < kSlow;
    if (speed < c.worst) { c.worst = speed; c.mode = psx_mod_read_half(kGameMode); c.area = psx_mod_read_half(kArea); }
}
}  // namespace

/* How far the game is behind its own time, in ms. Ahead does not count. Six steps, all with or all without the picture in between,
 * that together took as long as they should mean that the toolkit waits for the time again: nothing is owed any more. One step alone
 * says little, because a 144 Hz screen moves it by up to 7 ms. */
static void late(double gap, uint32_t pictures) {
    static double last[6] = {};
    static unsigned n = 0, alike = 0;
    static bool left = false, before = false;          /* this step and the one before had no picture in between */
    const double off = gap - pictures * 1000.0 / rate();
    last[n++ % 6] = off;
    s_behind = std::clamp(s_behind + off, 0.0, 150.0);
    alike = left == before ? alike + 1 : 1;
    before = left;
    double sum = 0;
    for (double x : last) sum += x;
    if (alike >= 6 && std::abs(sum) < 4) s_behind = 0;
    left = s_behind >= 1000.0 / rate() && psx_mod_draw_interpolation_active();
    if (!left) return;
    psx_mod_draw_interpolation_cut();
    ++s_left_out;
}

/* Once for every step of the game. */
void bof3_speed_step(void) {
    const double now = (double)SDL_GetPerformanceCounter() * 1000.0 / (double)SDL_GetPerformanceFrequency();
    const uint32_t made = psx_mod_read_word(kPictures);
    const double gap = now - s_last;
    const uint32_t pictures = made - s_seen;
    const uint64_t gaps = dry(), more = gaps - s_dry;
    s_dry = gaps;
    const bool logo = !psx_mod_read_half(kGameMode) && !psx_mod_read_byte(kTitleStep);      /* the first movie runs without that count */
    const bool goes_on = s_last > 0 && gap < 1500 && pictures < 120 && !logo;       /* else a menu, the home screen or a loaded state lies between */
    s_last = now; s_seen = made;
    if (!goes_on) { s_time = 0; s_made = 0; s_gap = 0; s_behind = 0; return; }
    late(gap, pictures);
    s_time += gap; s_made += pictures; s_gap = std::max(s_gap, gap);
    s_long.dry += (int)more; s_minute.dry += (int)more;
    if (s_time < 1000) return;
    const int speed = (int)(s_made * 100000.0 / (s_time * rate()) + 0.5);
    const double longest = s_gap;
    s_time = 0; s_made = 0; s_gap = 0;
    if (speed > kFast) return;
    add(s_long, speed, longest); add(s_minute, speed, longest);
    if (s_minute.seconds >= 60) { if (s_minute.slow >= 3 || s_minute.dry >= 3) say(s_minute, "slow"); s_minute = {}; s_left_out = 0; }
    if (s_long.seconds >= 600) { bof3_loading_say(); bof3_sprites_say(); say(s_long, "ten minutes"); s_long = {}; }
}
