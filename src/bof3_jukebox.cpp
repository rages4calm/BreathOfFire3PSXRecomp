/* The jukebox: plays any song of the game while the party walks around. The game does the work itself, with the calls its
 * own music room in the fairy village makes. A chosen song goes on in the next places too, until it is stopped here; a
 * scene that asks for a song of its own still gets it. */
#include "bof3_where.h"
#include "bof3_memory.h"
#include "bof3_music.h"
#include "bof3_options.h"
#include "bof3_rando.h"

#include "cpu_state.h"
#include "func_override.h"
#include "mod_plugins.h"

#include <cstdlib>
#include <cstdio>
#include <string>

namespace {
constexpr uint32_t kGameMode = us(0x80143B90), kNowPlaying = us(0x80145029), kTracks = us(0x80181EB8);
constexpr uint32_t kEnterArea = us(0x8019FAA0), kEnterAreaEnd = kEnterArea + 0x400, kStart = us(0x80161B24);
constexpr uint32_t kRequest = us(0x80161BBC), kPlay = us(0x80161C20), kStop = us(0x8015D404), kLoaded = us(0x80162D00);
constexpr uint32_t kSelectEntryMusic = us(0x801A0380), kEntryMusic = us(0x80143F1F), kUpdateField = us(0x80197378);
constexpr uint32_t kFlags = us(0x80145E90) + 0x3C8;     /* of g_Game */
constexpr int kNone = 0xFF;

const struct { const char *name; int track; } kNames[] = {
#include "bof3_song_names.inc"
};
constexpr int kCount = (int)(sizeof kNames / sizeof *kNames);

const Bof3Kept s_song{Bof3Kept::SONG};                 /* the song chosen here, 0: the game's own choice */
const Bof3Kept s_place{Bof3Kept::SONG_PLACE, kNone};   /* the track the place would play */
const Bof3Kept s_looked{Bof3Kept::SONG_LOOKED, -1};    /* the track of the door looked at last */
const Bof3Kept s_next{Bof3Kept::SONG_NEXT, -1};        /* the track to put on, -1 none */
const Bof3Kept s_loading{Bof3Kept::SONG_LOADING};

/* The party leaves for another place, and the game looks up its song: the chosen one stays on instead. */
int entry_music(CPUState *cpu) {
    if (!s_song && !bof3_rando_on()) return 0;
    func_override_call_original(cpu);
    int track = psx_mod_read_byte(kEntryMusic);
    if (!(psx_mod_read_half(kFlags) & 0x80)) track = bof3_rando_track(track);       /* the flag: what plays now goes on */
    if (!s_song) { psx_mod_write_byte(kEntryMusic, (uint8_t)track); return 1; }
    const int chosen = kNames[s_song - 1].track;
    s_looked = track;
    if (track != kNone) psx_mod_write_byte(kEntryMusic, (uint8_t)chosen);
    return 1;
}

/* The game also looks up doors the party only stands near; this is where it really goes in. */
int start(CPUState *cpu) {
    const uint32_t from = cpu->gpr[31];
    if (s_song && from >= kEnterArea && from < kEnterAreaEnd && s_looked >= 0 && s_looked != kNames[s_song - 1].track) s_place = s_looked;
    return 0;
}

int command(const char *args, char *reply, int cap) {
    if (args && *args) bof3_jukebox_play(std::atoi(args));
    std::snprintf(reply, (size_t)cap, "song %d place %d next %d loading %d now %d", (int)s_song, (int)s_place, (int)s_next, (int)s_loading, psx_mod_read_byte(kNowPlaying));
    return 0;
}
struct Register {
    Register() {
        func_override_add("bof3.jukebox.entry", kSelectEntryMusic, entry_music, FO_CREDIT_SELF);
        func_override_add("bof3.jukebox.start", kStart, start, FO_CREDIT_SELF);
        psx_mod_register_command("bof3.jukebox", command);
    }
} s_register;
}  // namespace

const char *bof3_song_name(int song) { return song >= 1 && song <= kCount ? kNames[song - 1].name : ""; }
bool bof3_song_playable(int song) { return song >= 1 && song <= kCount && kNames[song - 1].track >= 0; }
int bof3_jukebox_song(void) { return s_song; }
bool bof3_jukebox_ready(void) { return psx_mod_read_byte(kGameMode) == 2; }

void bof3_jukebox_play(int song) {
    if (song && !bof3_song_playable(song)) return;
    if (!s_song) { s_place = psx_mod_read_byte(kNowPlaying); s_looked = -1; }
    s_song = song;
    s_next = song ? kNames[song - 1].track : s_place;
}

/* Once per step while the party walks around. */
void bof3_jukebox_field(CPUState *cpu) {
    if (s_next < 0) return;
    const auto call = [cpu](uint32_t function, uint32_t a, uint32_t b = 0, uint32_t c = 0) {
        return psx_mod_call_guest(cpu, function, kUpdateField, a, b, c, 0) & 0xFF;
    };
    if (!call(kLoaded, 0)) return;
    const int now = psx_mod_read_byte(kNowPlaying);
    if (!s_loading) {
        if (now == s_next) { s_next = -1; return; }
        if (now != kNone) call(kStop, psx_mod_read_byte(kTracks + 4 * now + 2), psx_mod_read_byte(kTracks + 4 * now + 3));
        if (s_next == kNone) { psx_mod_write_byte(kNowPlaying, kNone); s_next = -1; return; }
        if (call(kRequest, s_next)) { s_loading = true; return; }
    }
    s_loading = false;
    call(kPlay, s_next, 100, 8);
    s_next = -1;
}
