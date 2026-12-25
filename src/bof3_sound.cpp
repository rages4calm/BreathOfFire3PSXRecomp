/* Sound delay: how long a sound waits between the game and the loudspeaker. The toolkit's own 180 ms never run dry, but a sword
 * is heard well after it has hit. Set anew at every start, before the sound is opened. Automatic starts short and grows where the
 * sound does run dry; a delay the player chose stays. */
#include "audio_sync.h"
#include "bof3_options.h"
#include "mod_plugins.h"

namespace {
#if defined(__ANDROID__)
constexpr int kAutomatic = 120;                        /* a phone stops a program for longer than a computer does */
#else
constexpr int kAutomatic = 80;
#endif

void start() {
    static const int kDelay[] = {kAutomatic, 40, 60, 80, 120, 180};      /* the choices of sound.delay */
    psx_audio_sync_set_enabled(1);
    const int choice = bof3_option_index("sound.delay");
    psx_audio_sync_set_target(kDelay[choice]);
    if (!choice) psx_audio_sync_set_growth(20, 240);
}

struct Register {
    Register() { psx_mod_register_session_start(start); }
} s_register;
}  // namespace
