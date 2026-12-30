/* The French, the German and the British disc at the speed of the American game.
 *
 * European televisions showed 50 pictures a second. Capcom switched the game to that, moved the picture 24 lines down and
 * changed little else, so everything that counts pictures ran a sixth slower. With the option "Speed of the European disc" on
 * Full the video chip is told 60 again, the picture sits where the American one does, and the music counts by 60. The clocks of
 * the game were made for 25 steps a second and now get 30: they leave every sixth out. Names are from bof3-decomp. */
#include "bof3_options.h"
#include "bof3_where.h"

#ifdef BOF3_EUROPE
#include "cpu_state.h"
#include "func_override.h"
#include "mod_plugins.h"

namespace {

constexpr uint32_t kSetVideoMode = us(0x801753C4), kPutDispEnv = us(0x8017BC98), kSetTickMode = us(0x8016D9CC);
constexpr uint32_t kMovieSetVideoMode = us(0x801CFBD8), kMoviePutDispEnv = us(0x801D4ADC);     /* the movie is a program of its own */
constexpr uint32_t kMovieSetVideoModeCode[] = {code(0x801CFBD8, 0, 0x3C02801E), code(0x801CFBD8, 1, 0x8C429CC8)};
constexpr uint32_t kMoviePutDispEnvCode[] = {code(0x801D4ADC, 0, 0x3C02801E), code(0x801D4ADC, 1, 0x9042A1C2)};
constexpr uint32_t kVideoMode = us(0x801856F4);          /* what SetVideoMode was told last */
constexpr uint32_t kClock = us(0x80198CAC);                /* Game_UpdateClock: the time played and two clocks that run down */
constexpr uint32_t kClockCode[] = {code(0x80198CAC, 0, 0x3C038014), code(0x80198CAC, 1, 0x90633BB0)};
enum { NTSC = 0, TICK_60 = 1, TICK_50 = 4, LINES_DOWN = 24 };

/* Read once: the game sets all this up as it starts. */
bool full() {
    static const bool on = bof3_option_index("comfort.europe_speed") == 1;
    return on;
}

/* A save state keeps the speed it was made at, whatever the option says by now: the clock and the picture go with it. */
bool runs_full() { return psx_mod_read_word(kVideoMode) == NTSC; }

int set_video_mode(CPUState *cpu) {
    if (full()) cpu->gpr[4] = NTSC;
    return 0;
}

int put_disp_env(CPUState *cpu) {
    const uint32_t top = cpu->gpr[4] + 10;                 /* screen.y */
    if (runs_full() && psx_mod_read_half(top) == LINES_DOWN) psx_mod_write_half(top, 0);
    return 0;
}

int set_tick_mode(CPUState *cpu) {
    if (full() && cpu->gpr[4] == TICK_50) cpu->gpr[4] = TICK_60;
    return 0;
}

int clock(CPUState *) {
    static int s_step = 0;
    if (!runs_full() || ++s_step < 6) return 0;
    s_step = 0;
    return 1;
}

struct Register {
    Register() {
        func_override_add("bof3.europe.mode", kSetVideoMode, set_video_mode, FO_CREDIT_SELF);
        func_override_add("bof3.europe.picture", kPutDispEnv, put_disp_env, FO_CREDIT_SELF);
        func_override_add("bof3.europe.music", kSetTickMode, set_tick_mode, FO_CREDIT_SELF);
        func_override_add_guarded("bof3.europe.movie_mode", kMovieSetVideoMode, set_video_mode, kMovieSetVideoModeCode, 2, FO_CREDIT_SELF);
        func_override_add_guarded("bof3.europe.movie_picture", kMoviePutDispEnv, put_disp_env, kMoviePutDispEnvCode, 2, FO_CREDIT_SELF);
        func_override_add_guarded("bof3.europe.clock", kClock, clock, kClockCode, 2, FO_CREDIT_SELF);
    }
} s_register;

}  // namespace

int bof3_pictures_50(void) { return !runs_full(); }
#else
int bof3_pictures_50(void) { return 0; }
#endif
