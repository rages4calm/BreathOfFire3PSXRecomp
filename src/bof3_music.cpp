/* Music packs. A pack is a folder with a sound file for each song it replaces, named by the song's number (docs/MUSIC.md).
 *
 * The game goes on playing its own song without the notes, so its fades, its timing and its checks for the end of a song
 * all still work, and this file only has to look at the game's list of running songs, once a step, and play the file
 * that belongs to them at the volume the game asks for. Because everything is read from the game's own memory, save
 * states and rewinding need nothing special. A song without a file is played by the game as always. */
#include "bof3_where.h"
#include "bof3_music.h"
#include "bof3_options.h"
#include "cpu_state.h"
#include "func_override.h"
#include "host_osd.h"
#include "mod_plugins.h"
#include "psx_sdl.h"
#include "spu.h"

#define STB_VORBIS_HEADER_ONLY
#define DR_FLAC_IMPLEMENTATION
#define DRFLAC_API static
#include "../third_party/audio/dr_flac.h"
#include "../third_party/audio/dr_mp3.h"
#include "../third_party/audio/dr_wav.h"
#include "../third_party/audio/stb_vorbis.c"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace {
constexpr uint32_t kSets = us(0x80190308), kSongSize = 0xAC;   /* libsnd: up to 7 open sets of songs, 4 songs in each */
constexpr int kSetCount = 7, kInSet = 4;
constexpr uint32_t kSepPlay = us(0x8016B9CC), kKeyOn = us(0x8017102C);
/* The 24 channels of the sound chip. Each remembers which song plays on it, or 0x21 for a sound effect. */
constexpr uint32_t kChannels = us(0x8018DBF0), kChannelSize = 52, kOwner = 14, kChannelNow = us(0x8018E7F2), kChannelStart = us(0x801721FC);
constexpr int kEffect = 0x21;
enum : uint32_t { PLAYING = 1, PAUSED = 2, ENDED = 0x200 };

struct Song { uint32_t check, size; int loops; };
const Song kSongs[] = {
#include "bof3_songs.inc"
};
constexpr int kSongCount = (int)(sizeof kSongs / sizeof *kSongs);

/* One open sound file, read piece by piece. */
struct Source {
    int rate = 44100;
    int channels = 2;
    int64_t loop = 0, end = 0;                             /* where it goes back to, and where from (0: the end) */
    virtual ~Source() = default;
    virtual int64_t read(int16_t *out, int64_t frames) = 0;
    virtual bool seek(int64_t frame) = 0;
    void tag(const std::string &text) {
        const auto eq = text.find('=');
        if (eq == std::string::npos) return;
        std::string name = text.substr(0, eq);
        for (auto &c : name) c = (char)std::toupper((unsigned char)c);
        const int64_t value = std::atoll(text.c_str() + eq + 1);
        if (name == "LOOPSTART" || name == "LOOP_START") loop = value;
        else if (name == "LOOPEND" || name == "LOOP_END") end = value;
        else if (name == "LOOPLENGTH") length = value;
    }
    void tags_done() { if (length > 0 && !end) end = loop + length; if (end && end <= loop) loop = end = 0; }
    int64_t length = 0;
};
std::FILE *open_file(const std::filesystem::path &path) {
#ifdef _WIN32
    return _wfopen(path.c_str(), L"rb");
#else
    return std::fopen(path.c_str(), "rb");
#endif
}
struct Flac : Source {
    drflac *d = nullptr;
    ~Flac() override { if (d) drflac_close(d); }
    static void meta(void *user, drflac_metadata *m) {
        if (m->type != DRFLAC_METADATA_BLOCK_TYPE_VORBIS_COMMENT) return;
        drflac_vorbis_comment_iterator it;
        drflac_init_vorbis_comment_iterator(&it, m->data.vorbis_comment.commentCount, m->data.vorbis_comment.pComments);
        drflac_uint32 n = 0;
        while (const char *text = drflac_next_vorbis_comment(&it, &n)) static_cast<Flac *>(user)->tag(std::string(text, n));
    }
    bool open(const std::filesystem::path &path) {
#ifdef _WIN32
        d = drflac_open_file_with_metadata_w(path.c_str(), meta, this, nullptr);
#else
        d = drflac_open_file_with_metadata(path.c_str(), meta, this, nullptr);
#endif
        if (d) { rate = (int)d->sampleRate; channels = d->channels; }
        return d != nullptr;
    }
    int64_t read(int16_t *out, int64_t n) override { return (int64_t)drflac_read_pcm_frames_s16(d, n, out); }
    bool seek(int64_t at) override { return drflac_seek_to_pcm_frame(d, at); }
};
struct Mp3 : Source {
    drmp3 d{};
    bool on = false;
    ~Mp3() override { if (on) drmp3_uninit(&d); }
    bool open(const std::filesystem::path &path) {
#ifdef _WIN32
        on = drmp3_init_file_w(&d, path.c_str(), nullptr);
#else
        on = drmp3_init_file(&d, path.c_str(), nullptr);
#endif
        if (on) { rate = (int)d.sampleRate; channels = (int)d.channels; }
        return on;
    }
    int64_t read(int16_t *out, int64_t n) override { return (int64_t)drmp3_read_pcm_frames_s16(&d, n, out); }
    bool seek(int64_t at) override { return drmp3_seek_to_pcm_frame(&d, at); }
};
struct Wav : Source {
    drwav d{};
    bool on = false;
    ~Wav() override { if (on) drwav_uninit(&d); }
    bool open(const std::filesystem::path &path) {
#ifdef _WIN32
        on = drwav_init_file_with_metadata_w(&d, path.c_str(), 0, nullptr);
#else
        on = drwav_init_file_with_metadata(&d, path.c_str(), 0, nullptr);
#endif
        if (!on) return false;
        rate = (int)d.sampleRate; channels = d.channels;
        for (drwav_uint32 i = 0; i < d.metadataCount; ++i)
            if (d.pMetadata[i].type == drwav_metadata_type_smpl && d.pMetadata[i].data.smpl.sampleLoopCount > 0) {
                loop = d.pMetadata[i].data.smpl.pLoops[0].firstSampleOffset;
                end = (int64_t)d.pMetadata[i].data.smpl.pLoops[0].lastSampleOffset + 1;
            }
        return true;
    }
    int64_t read(int16_t *out, int64_t n) override { return (int64_t)drwav_read_pcm_frames_s16(&d, n, out); }
    bool seek(int64_t at) override { return drwav_seek_to_pcm_frame(&d, at); }
};
struct Ogg : Source {
    stb_vorbis *d = nullptr;
    ~Ogg() override { if (d) stb_vorbis_close(d); }
    bool open(const std::filesystem::path &path) {
        std::FILE *file = open_file(path);
        int error = 0;
        if (file) d = stb_vorbis_open_file(file, 1, &error, nullptr);
        if (!d) return false;
        rate = (int)stb_vorbis_get_info(d).sample_rate;
        const stb_vorbis_comment c = stb_vorbis_get_comment(d);
        for (int i = 0; i < c.comment_list_length; ++i) tag(c.comment_list[i]);
        return true;
    }
    int64_t read(int16_t *out, int64_t n) override { return stb_vorbis_get_samples_short_interleaved(d, 2, out, (int)n * 2); }
    bool seek(int64_t at) override { return stb_vorbis_seek(d, (unsigned)at); }
};
/* The files made for the MSU-1 of the Super Nintendo: a mark, the loop, then plain 44.1 kHz stereo. */
struct Msu : Source {
    std::FILE *file = nullptr;
    ~Msu() override { if (file) std::fclose(file); }
    bool open(const std::filesystem::path &path) {
        file = open_file(path);
        unsigned char head[8];
        if (!file || std::fread(head, 1, 8, file) != 8 || std::memcmp(head, "MSU1", 4)) return false;
        loop = head[4] | head[5] << 8 | head[6] << 16 | (int64_t)head[7] << 24;
        return true;
    }
    int64_t read(int16_t *out, int64_t n) override { return (int64_t)std::fread(out, 4, (size_t)n, file); }
    bool seek(int64_t at) override { return std::fseek(file, (long)(8 + at * 4), SEEK_SET) == 0; }
};
std::string ending(const std::filesystem::path &path) {
    const auto e = path.extension().u8string();
    std::string s(e.begin(), e.end());
    for (auto &c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}
template <class T> std::unique_ptr<Source> try_open(const std::filesystem::path &path) {
    auto s = std::make_unique<T>();
    if (!s->open(path) || s->channels < 1 || s->channels > 8 || s->rate < 8000 || s->rate > 192000) return nullptr;
    s->tags_done();
    return s;
}
std::unique_ptr<Source> open_source(const std::filesystem::path &path) {
    const std::string e = ending(path);
    return e == ".flac" ? try_open<Flac>(path) : e == ".mp3" ? try_open<Mp3>(path) : e == ".ogg" ? try_open<Ogg>(path)
         : e == ".wav" ? try_open<Wav>(path) : e == ".pcm" ? try_open<Msu>(path) : nullptr;
}

/* A song being played from a file. */
struct Player {
    int song = 0;
    std::unique_ptr<Source> source;
    std::vector<int16_t> in;
    int64_t at = 0;                                        /* the next frame the source gives */
    double part = 0;                                       /* between frame `now` and `now + 1` of `in` */
    size_t now = 0, have = 0;
    float gain = 0, wish = 0;
    bool active = false, over = false, last_time = false;
    unsigned used = 0;

    void rewind() { if (source->seek(0)) { at = 0; now = have = 0; part = 0; over = false; } }
    bool fill() {
        constexpr int64_t kPiece = 2048;
        const int ch = source->channels;
        /* keep the last two frames for the step between pieces */
        const size_t keep = std::min<size_t>(have - std::min(have, now), 2);
        if (in.empty()) in.resize((size_t)(kPiece + 4) * 8);
        for (size_t i = 0; i < keep * ch; ++i) in[i] = in[(have - keep) * ch + i];
        have = keep; now = 0;
        for (int tries = 0; tries < 3; ++tries) {
            int64_t want = kPiece;
            if (source->end && !last_time) want = std::min(want, source->end - at);
            const int64_t got = want > 0 ? source->read(in.data() + have * ch, want) : 0;
            if (got > 0) { at += got; have += (size_t)got; return true; }
            if (last_time || !source->seek(source->loop)) break;
            at = source->loop;
        }
        over = true;
        return false;
    }
    void mix(float *out, int frames, int rate) {
        const double step = (double)source->rate / rate;
        const int ch = source->channels;
        for (int i = 0; i < frames && !over; ++i) {
            while (now + 1 >= have) if (!fill()) return;
            const int16_t *a = &in[now * ch], *b = a + ch;
            gain += std::clamp(wish - gain, -0.0006f, 0.0006f);
            const float f = (float)part, l = a[0] + (b[0] - a[0]) * f, r = ch > 1 ? a[1] + (b[1] - a[1]) * f : l;
            out[2 * i] += l * gain;
            out[2 * i + 1] += r * gain;
            for (part += step; part >= 1; part -= 1) ++now;
        }
    }
};

std::map<int, std::filesystem::path> s_files;              /* song number -> file */
std::vector<std::unique_ptr<Player>> s_players;
bool s_silent[kSetCount][kInSet], s_again[kSetCount][kInSet];
int s_song[kSetCount][kInSet];                             /* the numbers of the songs that are playing now, 0 none */
struct { uint32_t start = 0, size = 0, first = 0; int song = 0; } s_known[kSetCount][kInSet];
constexpr int s_rate = 48000;

/* A way to the speakers of its own, beside the one the toolkit has for the console's sound. */
#if defined(PSX_SDL3)
SDL_AudioStream *s_device = nullptr;
bool speakers() {
    if (s_device) return true;
    const SDL_AudioSpec want = {SDL_AUDIO_S16, 2, s_rate};
    s_device = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &want, nullptr, nullptr);
    if (s_device) SDL_ResumeAudioStreamDevice(s_device);
    return s_device != nullptr;
}
int waiting() { return std::max(0, SDL_GetAudioStreamQueued(s_device)) / 4; }
void send(const std::vector<int16_t> &out) { SDL_PutAudioStreamData(s_device, out.data(), (int)out.size() * 2); }
#else
SDL_AudioDeviceID s_device = 0;
bool speakers() {
    if (s_device) return true;
    SDL_AudioSpec want{};
    want.freq = s_rate; want.format = AUDIO_S16SYS; want.channels = 2; want.samples = 512;
    s_device = SDL_OpenAudioDevice(nullptr, 0, &want, nullptr, 0);
    if (s_device) SDL_PauseAudioDevice(s_device, 0);
    return s_device != 0;
}
int waiting() { return (int)SDL_GetQueuedAudioSize(s_device) / 4; }
void send(const std::vector<int16_t> &out) { SDL_QueueAudio(s_device, out.data(), (Uint32)out.size() * 2); }
#endif
unsigned s_clock = 0;
float s_loudest = 0;
int s_rises = 0, s_counted = 0, s_left_out = 0;                          /* for the test robot: how high the tone is */

int number_in(const std::filesystem::path &path) {
    const auto u = path.stem().u8string();
    const std::string s(u.begin(), u.end());
    if (ending(path) == ".pcm") {                          /* name-12.pcm */
        const auto dash = s.rfind('-');
        return std::atoi(s.c_str() + (dash == std::string::npos ? 0 : dash + 1));
    }
    const auto digit = s.find_first_of("0123456789");
    return digit == std::string::npos ? 0 : std::atoi(s.c_str() + digit);
}

void choose_pack() {
    static std::string shown = "off";
    const std::string pack = bof3_option_get("packs.music");
    if (pack == shown) return;
    shown = pack;
    s_players.clear();
    s_files.clear();
    if (pack == "off") return;
    std::error_code error;
    const auto folder = std::filesystem::u8path(std::string(bof3_folder()) + "music/" + pack);
    for (const auto &entry : std::filesystem::recursive_directory_iterator(folder, error)) {
        const std::string e = ending(entry.path());
        if (e != ".flac" && e != ".mp3" && e != ".ogg" && e != ".wav" && e != ".pcm") continue;
        const int n = number_in(entry.path());
        if (n >= 1 && n <= kSongCount) s_files.emplace(n, entry.path());
    }
}

int recognise(int set, int in, uint32_t start) {
    auto &known = s_known[set][in];
    if (start < 0x80010000 || start >= 0x80200000 - 256) return 0;
    const uint32_t size = (uint32_t)psx_mod_read_byte(start - 4) << 24 | (uint32_t)psx_mod_read_byte(start - 3) << 16
                        | (uint32_t)psx_mod_read_byte(start - 2) << 8 | psx_mod_read_byte(start - 1);
    const uint32_t first = psx_mod_read_byte(start + 40) | (uint32_t)psx_mod_read_byte(start + 41) << 8 | (uint32_t)psx_mod_read_byte(start + 97) << 16;
    if (known.start == start && known.size == size && known.first == first) return known.song;
    known.start = start; known.size = size; known.first = first; known.song = 0;
    uint32_t check = 0x811C9DC5;
    for (uint32_t i = 0; i < std::min<uint32_t>(size, 256); ++i) check = (check ^ psx_mod_read_byte(start + i)) * 0x01000193u;
    for (int i = 0; i < kSongCount; ++i) if (kSongs[i].size == size && kSongs[i].check == check) known.song = i + 1;
    return known.song;
}

Player *player_of(int song) {
    for (auto &p : s_players) if (p->song == song) return p.get();
    const auto file = s_files.find(song);
    if (file == s_files.end()) return nullptr;
    auto source = open_source(file->second);
    if (!source) {
        std::fprintf(stderr, "bof3: cannot play song %d of the music pack\n", song);
        s_files.erase(file);                               /* the game plays this one itself */
        return nullptr;
    }
    if (s_players.size() >= 4)
        s_players.erase(std::min_element(s_players.begin(), s_players.end(), [](const auto &a, const auto &b) { return a->used < b->used; }));
    s_players.push_back(std::make_unique<Player>());
    s_players.back()->song = song;
    s_players.back()->source = std::move(source);
    return s_players.back().get();
}

int sep_play(CPUState *cpu) {
    const uint32_t set = cpu->gpr[4] & 0xFFFF, in = cpu->gpr[5] & 0xFFFF;
    if (set < kSetCount && in < kInSet) s_again[set][in] = true;
    return 0;
}

int key_on(CPUState *cpu) {
    const uint32_t set = cpu->gpr[4] & 0xFF, in = cpu->gpr[4] >> 8 & 0xFF;
    if (set >= kSetCount || in >= kInSet || !s_silent[set][in]) return 0;
    cpu->gpr[2] = 0;
    ++s_left_out;
    return 1;
}

/* Music and sound effects have a volume each. It is set on the way out of the sound chip, so the game never notices. */
unsigned s_part[2] = {4096, 4096};                          /* effects, music: 4096 is all of it */
void loudness(unsigned channel) {
    if (channel < 24) spu_set_voice_gain(channel, s_part[(int16_t)psx_mod_read_half(kChannels + kChannelSize * channel + kOwner) != kEffect]);
}
int channel_start(CPUState *) {
    loudness(psx_mod_read_half(kChannelNow));
    return 0;
}

void play() {
    static std::vector<float> mix;
    static std::vector<int16_t> out;
    if (!speakers()) return;
    const int frames = s_rate / 12 - waiting();
    if (frames <= 0) return;
    mix.assign((size_t)frames * 2, 0.0f);
    out.resize(mix.size());
    for (auto &p : s_players) if (p->active || p->gain > 0.002f || (p->last_time && !p->over)) p->mix(mix.data(), frames, s_rate);
    const float volume = host_volume_get() / 100.0f * s_part[1] / 4096.0f;
    for (size_t i = 0; i < mix.size(); ++i) {
        s_loudest = std::max(s_loudest, std::fabs(mix[i]));
        if (i >= 2 && !(i & 1)) { s_rises += mix[i - 2] < 0 && mix[i] >= 0; ++s_counted; }
        out[i] = (int16_t)std::clamp(mix[i] * volume, -32768.0f, 32767.0f);
    }
    send(out);
}

/* For the test robot: the songs that are playing, and how the player is doing. */
int command(const char *, char *reply, int cap) {
    std::string text = "songs";
    for (int set = 0; set < kSetCount; ++set) for (int in = 0; in < kInSet; ++in) if (s_song[set][in]) text += " " + std::to_string(s_song[set][in]);
    text += " files " + std::to_string(s_files.size());
    for (const auto &p : s_players)
        text += " | " + std::to_string(p->song) + (p->active ? " on" : " off") + (p->last_time ? " last" : "") + (p->over ? " over" : "") + " at " + std::to_string(p->at) + " gain " + std::to_string(p->gain);
    text += " loudest " + std::to_string((int)s_loudest);
    text += " hertz " + std::to_string(s_counted ? (int)((int64_t)s_rises * s_rate / s_counted) : 0) + " left out " + std::to_string(s_left_out);
    s_loudest = 0; s_rises = s_counted = s_left_out = 0;
    std::snprintf(reply, (size_t)cap, "%s", text.c_str());
    return 0;
}

struct Register {
    Register() {
        func_override_add("bof3.music.play", kSepPlay, sep_play, FO_CREDIT_SELF);
        func_override_add("bof3.music.note", kKeyOn, key_on, FO_CREDIT_SELF);
        func_override_add("bof3.music.channel", kChannelStart, channel_start, FO_CREDIT_SELF);
        psx_mod_register_command("bof3.music", command);
    }
} s_register;
}  // namespace

int bof3_song_count(void) { return kSongCount; }
int bof3_song_now(void) {
    for (int set = 0; set < kSetCount; ++set) for (int in = 0; in < kInSet; ++in) if (s_song[set][in]) return s_song[set][in];
    return 0;
}
bool bof3_song_in_pack(int song) { return s_files.count(song) != 0; }

void bof3_music_step(void) {
    static unsigned seen = ~0u;
    if (seen != bof3_options_generation) {
        seen = bof3_options_generation;
        choose_pack();
        s_part[0] = std::clamp(std::atoi(bof3_option_get("sound.effects")), 0, 100) * 4096 / 100;
        s_part[1] = std::clamp(std::atoi(bof3_option_get("sound.music")), 0, 100) * 4096 / 100;
    }
    for (unsigned channel = 0; channel < 24; ++channel) loudness(channel);
    ++s_clock;
    for (auto &p : s_players) p->active = false;
    bool another = false;
    for (int set = 0; set < kSetCount; ++set) {
        const uint32_t songs = psx_mod_read_word(kSets + 4 * set);
        for (int in = 0; in < kInSet; ++in) {
            const bool again = s_again[set][in];
            s_silent[set][in] = s_again[set][in] = false;
            s_song[set][in] = 0;
            if (songs < 0x80010000 || songs > 0x80200000 - kSongSize * kInSet) continue;
            const uint32_t at = songs + kSongSize * in, flags = psx_mod_read_word(at + 0x90);
            if (!(flags & PLAYING)) continue;
            const int song = recognise(set, in, psx_mod_read_word(at + 8) - 1);    /* the first wait of a song has been read */
            if (!song) continue;
            if (!(flags & PAUSED)) s_song[set][in] = song;
            Player *p = s_files.empty() ? nullptr : player_of(song);
            if (!p) continue;
            s_silent[set][in] = true;
            if (again) { p->rewind(); p->gain = 0; }
            p->last_time = !kSongs[song - 1].loops;
            p->used = s_clock;
            if (flags & PAUSED) { p->wish = 0; continue; }
            if (!p->active) another = true;
            p->active = true;
            p->wish = std::min<int>(127, std::max(psx_mod_read_half(at + 0x78), psx_mod_read_half(at + 0x7A))) / 110.0f;
        }
    }
    /* A song that does not go round may end later here than the game's own: let it, until the next one starts. */
    for (auto &p : s_players) if (!p->active && (!p->last_time || another || p->over)) { p->wish = 0; p->last_time = p->last_time && !another; }
    if (!s_players.empty()) play();
}
