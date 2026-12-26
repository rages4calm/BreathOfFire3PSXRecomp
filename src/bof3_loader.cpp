/* Loading without the wait for the disc drive.
 *
 * The game has one loader for everything except voices: it sends the drive to a file, takes every sector as it comes in,
 * unpacks it and sends pictures and sounds on. Here the game's own code does all of that as ever and gets the very same
 * sectors, only at once: from the disc image, without a drive that has to turn, seek and read at double speed. So a hack,
 * a translation or a randomized game loads as it always did. Names are from bof3-decomp.
 *
 * Between two steps of the game everything stands as if the drive were about to start at the next sector. A save state
 * made there, or the option switched off in the middle of a file, simply goes on with the drive. */
#include "bof3_where.h"
#include "bof3_loader.h"
#include "bof3_options.h"
#include "cpu_state.h"
#include "func_override.h"
#include "mod_disc_read_session.h"
#include "mod_plugins.h"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>

extern "C" {                                           /* the toolkit's iso_reader_c.cpp: its drive reads with these */
void *iso_open(const char *path);
int iso_read_raw_sector(void *disc, uint32_t lba, uint8_t *buffer, int size);
int iso_read_sector(void *disc, uint32_t lba, uint8_t *buffer, int size);
}

namespace {

constexpr uint32_t kLoad = us(0x80161FDC);                 /* EMI_ArchiveLoad(file) */
constexpr uint32_t kUpdate = us(0x80163010);               /* EMI_Update: once every step */
constexpr uint32_t kOnReady = us(0x80162230);              /* CD_OnReady: takes one sector */
constexpr uint32_t kUnpackOn = us(0x8016327C), kUnpackFirst = us(0x80163238), kSendSound = us(0x80163418);
constexpr uint32_t kCode = us(0x80161FDC), kCodeEnd = us(0x80163634), kCodeSum = kJapan ? 0x3E14A2A6 : kFrance ? 0x7FC113E3 : 0xC6B6E998;
constexpr uint32_t kCdSync = us(0x80175640), kCdReady = us(0x80175660), kCdReadyCallback = us(0x80175698), kCdGetSector = us(0x80175A78);
constexpr uint32_t kDrawSync = us(0x8017B3CC);
constexpr uint32_t kColours = us(0x80145988), kSendColours = us(0x8014E22C);  /* g_GfxPalettePending, GFX_PaletteUpload */
constexpr uint32_t kPutAside = us(0x80145A00), kSendPutAside = us(0x8014E6D0);  /* g_GfxTransferCount, GFX_UpdateTransferQueue */
constexpr uint32_t kSpuWrite = us(0x80168BF0), kSpuSent = us(0x80174598);     /* _spu_write(from, bytes), SsVabTransCompleted */
constexpr uint32_t kSpuTo = us(0x80183AC8), kSpuUnit = us(0x80183AD8), kSpuDone = us(0x80183AE4);
constexpr uint32_t kBanks = us(0x8014677C), kBankSize = 0x14, kTunes = us(0x80148FC0);  /* g_EmiBanks; by bank: the song that plays from it, or -1 */
constexpr uint32_t kAskedFor = us(0x8018DB50);             /* _svm_okon1, _svm_okon2: sounds that begin with the next picture */
constexpr uint32_t kVoices = us(0x8018E140);               /* g_SndVoiceStatus: 24 words, not 0 while one sounds; the last 8 are for effects */

constexpr uint32_t kGameMode = us(0x80143B90), kSpell = us(0x801EEC00);        /* where the code of a spell goes */
constexpr uint32_t kEffects = us(0x801EC330), kEffectSize = 0x78;          /* g_BattleEffects: 48; bit 0 in use, at 6: 1 = the spell's own */
constexpr uint32_t kOutcome = us(0x80146328);              /* g_Battle.outcome.result: not 0 when the battle is over */
constexpr uint32_t kRoundEnd = us(0x801D656C);             /* Battle_WaitVoiceSlots */
constexpr uint32_t kRoundEndCode[] = {code(0x801D656C, 0, 0x27BDFFE0), code(0x801D656C, 1, 0xAFB10014), code(0x801D656C, 2, 0x24110010), code(0x801D656C, 3, 0x3C038019)};

constexpr uint32_t kStream = us(0x80146450);               /* g_EmiStream */
constexpr uint32_t kRing = kStream + 0x14, kFile = kStream + 0x18, kFailed = kStream + 0x30, kSlot = kStream + 0x38;
constexpr uint32_t kDrive = kStream + 0x3A, kPause = kStream + 0x3B, kIdle = kStream + 0x40, kState = kStream + 0x44;
constexpr uint32_t kResult = kStream + 0x48, kStates = kStream + 0x50, kArgs = kStream + 0x68, kFrom = kStream + 0x228;
constexpr uint32_t kTarget = kStream + 0x328, kSector = us(0x80146808), kMode = us(0x80146840), kFlags = us(0x80146854);
constexpr uint32_t kVoice = us(0x8014682D);                /* g_SndXA.emi_service_state: not 0 while a voice or a melody of the disc plays; kMode is 2 as long */
enum { START = 1, PAUSE = 6, DONE = 8 };               /* g_EmiStream.cd_state */
constexpr uint32_t kBudget = 2000000;                  /* cycles a call may take without taking time; one takes 100,000 at most */

struct Choice {
    unsigned seen = 0;
    int at = 0;
    int now() {
        if (seen != bof3_options_generation) {
            seen = bof3_options_generation;
            at = bof3_option_index("comfort.loading");
        }
        return at;
    }
} s_choice;

/* The disc as the drive reads it, with whatever hack or translation is switched on. */
void *disc() {
    static void *s_disc = nullptr;
    static bool s_asked = false;
    if (!s_asked) {
        s_asked = true;
        const PSXRecompV4::ModDiscReadSession session;
        uint32_t lba = 0, size = 0;
        if (psx_mod_disc_file_extent("SYSTEM.CNF", &lba, &size))
            s_disc = iso_open(PSXRecompV4::mod_disc_read_session_state().mount.c_str());
    }
    return s_disc;
}

/* One sector as the library sees it: place, kind and 2048 bytes of the file. */
struct Sector {
    uint8_t bytes[12 + 2048];
    uint32_t lba = 0, at = 0;
    bool read(uint32_t from) {
        uint8_t raw[2352];
        lba = from;
        at = 0;
        if (iso_read_raw_sector(disc(), from, raw, sizeof raw)) {
            std::memcpy(bytes, raw + 12, sizeof bytes);
            return true;
        }
        if (!iso_read_sector(disc(), from, raw, 2048)) return false;
        const uint8_t head[12] = {bcd((from + 150) / 4500), bcd((from + 150) / 75 % 60), bcd((from + 150) % 75), 2, 0, 0, 8, 0, 0, 0, 8, 0};
        std::memcpy(bytes, head, sizeof head);
        std::memcpy(bytes + 12, raw, 2048);
        return true;
    }
    static uint8_t bcd(uint32_t v) { return (uint8_t)(v / 10 * 16 + v % 10); }
} s_sector;
bool s_serving = false;

int cd_ready(CPUState *cpu) {
    if (!s_serving) return 0;
    cpu->gpr[2] = 1;                                   /* CdlDataReady */
    return 1;
}
int cd_get_sector(CPUState *cpu) {
    if (!s_serving) return 0;
    const uint32_t bytes = cpu->gpr[5] * 4;
    if (bytes <= sizeof s_sector.bytes - s_sector.at) {
        psx_mod_dma_write_ram(cpu->gpr[4], s_sector.bytes + s_sector.at, bytes, (int)s_sector.lba);
        s_sector.at += bytes;
    }
    cpu->gpr[2] = 1;
    return 1;
}

/* The same for sounds: the library sends them and then waits for the sound chip to say it has them. What still sounds
 * from there goes on as it was: the drive took longer than any sound lasts. */
bool s_sending = false;
int spu_write(CPUState *cpu) {
    if (!s_sending) return 0;
    const uint32_t to = (uint32_t)psx_mod_read_half(kSpuTo) << psx_mod_read_word(kSpuUnit), bytes = cpu->gpr[5];
    psx_mod_spu_keep_playing(to, (bytes + 63) & ~63u);
    if (!psx_mod_spu_upload(to, cpu->gpr[4], (bytes + 63) & ~63u, 1)) return 0;
    cpu->gpr[2] = bytes;
    return 1;
}
int spu_sent(CPUState *cpu) {
    if (!s_sending) return 0;
    psx_mod_write_word(kSpuDone, 1);
    cpu->gpr[2] = 1;
    return 1;
}

/* The loader's own code as it is on the disc. A hack that changed it keeps the drive. */
bool known_code() {
    uint32_t sum = 2166136261u;
    for (uint32_t at = kCode; at < kCodeEnd; at += 4) sum = (sum ^ psx_mod_read_word(at)) * 16777619u;
    return sum == kCodeSum;
}

/* The drive took so long to get to a file that the game never had to look what is still going on. A file has to wait, but
 * never longer than it took the drive, if it brings
 *  - pictures: the list that is drawn next is made up already, with the old ones in mind. Maps, the menu and what comes
 *    before the title load in the dark, so they need not;
 *  - sounds, while one that was asked for in this step has not begun: it would begin with what is there then;
 *  - a new song: the old one ends, and the game silences everything with it, a door or a step just heard as well;
 *  - the code of a spell, while the one before is still clearing away its last sparks. */
bool too_soon(uint32_t file, uint32_t held) {
    if (held >= 26 || !s_sector.read(psx_mod_read_word(kSector))) return false;
    const uint8_t *head = s_sector.bytes + 12;
    bool pictures = false, sounds = false, song = false, spell = false;
    for (uint32_t i = 0; i < head[0] && i < 127; ++i) {
        const uint8_t *row = head + 16 + 16 * i, type = row[12];
        const uint32_t to = row[4] | row[5] << 8 | row[6] << 16 | (uint32_t)row[7] << 24;
        if (type == 3) pictures = true;
        if (type >= 6) sounds = true;
        if (type == 6 && to < 7 && psx_mod_read_half(kBanks + to * kBankSize + 0x10) < 7)
            song |= psx_mod_read_byte(kTunes + psx_mod_read_half(kBanks + to * kBankSize + 0x10)) != 0xFF;
        if (type <= 2 && to == kSpell) spell = psx_mod_read_byte(kGameMode) == 5;
    }
    if (file >= 683 || (file >= 607 && file <= 610) || file == 616 || file == 617) pictures = false;
    if ((pictures || song) && !held) return true;
    const bool asked = psx_mod_read_word(kAskedFor) != 0;
    if (sounds && asked && held < 3) return true;
    bool heard = asked;
    for (uint32_t i = 16; i < 24; ++i) heard |= psx_mod_read_word(kVoices + 4 * i) != 0;
    if (song && heard && held < 9) return true;
    if (spell)
        for (uint32_t i = 0; i < 48; ++i)
            if (psx_mod_read_byte(kEffects + i * kEffectSize) & 1 && psx_mod_read_byte(kEffects + i * kEffectSize + 6) == 1) return true;
    return false;
}

/* What the game does as its next step begins, with the picture before it drawn: it sends the colours that changed and the
 * pictures that were put aside in this step. They lie where the file may go, so they are sent before it. */
void send_put_aside(CPUState *cpu) {
    psx_mod_call_guest(cpu, kDrawSync, kUpdate, 0, 0, 0, 0);
    if (!psx_mod_read_byte(kColours) && !psx_mod_read_byte(kPutAside)) return;
    psx_mod_call_guest(cpu, kSendColours, kUpdate, 0, 0, 0, 0);
    psx_mod_call_guest(cpu, kSendPutAside, kUpdate, 0, 0, 0, 0);
    psx_mod_call_guest(cpu, kDrawSync, kUpdate, 0, 0, 0, 0);
}

/* After every round the game waits until all sounds have died away, for the next ones go to the same place. Here they go on
 * (see spu_write), so only the last round waits. */
int round_end(CPUState *cpu) {
    if (!bof3_loading_fast() || psx_mod_read_byte(kOutcome)) return 0;
    uint32_t was[8];
    for (uint32_t i = 0; i < 8; ++i) {
        was[i] = psx_mod_read_word(kVoices + 4 * (16 + i));
        psx_mod_write_word(kVoices + 4 * (16 + i), 0);
    }
    func_override_call_original(cpu);
    for (uint32_t i = 0; i < 8; ++i) psx_mod_write_word(kVoices + 4 * (16 + i), was[i]);
    return 1;
}

struct Log { uint32_t file, sectors, steps, waited, held, micros; } s_log[64];
uint32_t s_logged = 0;
int s_limit = 128;                                     /* sectors in one step */
bool s_refused = false;

/* For the log and the problem report. */
struct Tally { uint32_t files, left, longest, worst; } s_tally;
int leave(uint32_t file, const char *why) {
    static const char *s_said = nullptr;
    if (why != s_said) std::printf("[loading] file %u is left to the disc drive: %s\n", file, why);
    s_said = why;
    ++s_tally.left;
    s_refused = true;
    return 0;
}

int load(CPUState *) {
    s_refused = false;
    s_log[s_logged++ % 64] = Log{};
    /* A voice still on the drive. While one plays, the game asks the drive for its place on the disc and takes that answer
     * for the drive's state. Any reading ends the voice all the same; without one, the drive has to be stopped. */
    if (bof3_loading_fast() && psx_mod_read_byte(kMode) == 2 && psx_mod_read_byte(kVoice)) psx_mod_write_byte(kPause, 1);
    return 0;
}

/* What the game does with the sectors it has put aside: see EMI_UpdateStream. */
void consume(CPUState *cpu) {
    for (;;) {
        const uint8_t slot = psx_mod_read_byte(kSlot), state = psx_mod_read_byte(kStates + slot);
        if (slot >= 24 || state & 0x80) return;
        if (state == 1 || state == 2) {
            psx_mod_call_guest_uncharged(cpu, state == 1 ? kUnpackOn : kUnpackFirst, kUpdate, 0, 0, 0, 0, kBudget, nullptr);
        } else if (state == 3) {                       /* 32 by 32 dots, of which the place says where */
            const uint32_t place = psx_mod_read_word(kArgs + 4 * slot), x = (place >> 24) * 32, y = (place >> 16 & 0x3F) * 32;
            if (x < 0x3E9 && y < 0x1F5) {
                psx_mod_psyq_load_image(x, y, 32, 32, psx_mod_read_word(kRing) + slot * 2048u);
            }
        } else if (state == 4) {
            s_sending = true;
            psx_mod_call_guest_uncharged(cpu, kSendSound, kUpdate, 0, 0, 0, 0, kBudget, nullptr);
            s_sending = false;
            psx_mod_write_word(kSpuDone, 1);           /* nothing is on its way, should the drive take the next part */
        }
        psx_mod_write_byte(kStates + slot, 0xFF);
        psx_mod_write_byte(kSlot, slot + 1 == 24 ? 1 : slot + 1);
        psx_mod_write_half(kIdle, 0);
    }
}

int update(CPUState *cpu) {
    if (!bof3_loading_fast() || s_refused || psx_mod_read_byte(kMode) != 1 || psx_mod_read_byte(kDrive) != START ||
        psx_mod_read_byte(kFailed)) return 0;
    Log &log = s_log[(s_logged - 1) % 64];
    log.file = psx_mod_read_word(kFile);
    if (!known_code()) return leave(log.file, "the game's own loader is not the one we know");
    if (!disc()) return leave(log.file, "the disc cannot be opened a second time");
    if (psx_mod_read_word(kSector) == psx_mod_read_word(kFrom)) {      /* the first step of a file */
        /* A film still on the drive: the game stops it, as it does before any file. */
        if (!psx_mod_call_guest_uncharged(cpu, kCdSync, kUpdate, 1, kResult, 0, 0, kBudget, nullptr)) return ++log.waited < 30;
        if (psx_mod_read_byte(kResult) & 0xE0) {
            psx_mod_write_byte(kPause, 1);
            psx_mod_write_byte(kDrive, PAUSE);
            return 0;
        }
        if (too_soon(log.file, log.held)) {
            ++log.held;
            return 1;
        }
    }
    const auto start = std::chrono::steady_clock::now();
    bool done = false;
    ++log.steps;
    send_put_aside(cpu);
    psx_mod_write_byte(kState, 1);
    for (int n = 0; n < s_limit && !done; ++n) {
        if (!s_sector.read(psx_mod_read_word(kSector))) psx_mod_write_byte(kFailed, 1);
        else {
            s_serving = true;
            psx_mod_call_guest_uncharged(cpu, kOnReady, kUpdate, 1, kResult, 0, 0, kBudget, nullptr);
            s_serving = false;
            ++log.sectors;
            consume(cpu);
        }
        if (psx_mod_read_byte(kFailed)) return leave(log.file, "a sector was not taken");      /* the game starts the drive by itself */
        done = psx_mod_read_byte(kDrive) == PAUSE;     /* EMI_ArchiveEnd: that was the last sector */
    }
    if (done) {
        psx_mod_call_guest_uncharged(cpu, kCdReadyCallback, kUpdate, 0, 0, 0, 0, kBudget, nullptr);
        psx_mod_write_byte(kDrive, DONE);
        psx_mod_write_byte(kFlags, 0);
        psx_mod_write_byte(kState, 3);                 /* EMI_IsReady */
    } else {
        const uint32_t at = psx_mod_read_word(kSector) + 150;
        const uint8_t place[4] = {Sector::bcd(at / 4500), Sector::bcd(at / 75 % 60), Sector::bcd(at % 75), 0};
        psx_mod_host_write_ram(kTarget, place, 4);
        psx_mod_write_byte(kState, 0);
    }
    const uint32_t micros = (uint32_t)std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - start).count();
    log.micros += micros;
    s_tally.files += done;
    if (micros > s_tally.longest) s_tally.longest = micros, s_tally.worst = log.file;
    return 1;
}

/* For the test robot: "limit N", or the files loaded so far. */
int command(const char *args, char *reply, int cap) {
    int n = 0;
    if (std::sscanf(args ? args : "", "limit %d", &n) == 1) s_limit = n;
    std::string out = std::to_string(s_logged) + ":";
    for (uint32_t i = s_logged > 24 ? s_logged - 24 : 0; i < s_logged; ++i) {
        const Log &l = s_log[i % 64];
        out += " " + std::to_string(l.file) + "/" + std::to_string(l.sectors) + "/" + std::to_string(l.steps) + "/" + std::to_string(l.micros) + "/" + std::to_string(l.held);
    }
    std::snprintf(reply, (size_t)cap, "%s", out.c_str());
    return 1;
}

struct Register {
    Register() {
        func_override_add("bof3.loader.load", kLoad, load, FO_CREDIT_SELF);
        func_override_add("bof3.loader.step", kUpdate, update, FO_CREDIT_SELF);
        func_override_add("bof3.loader.ready", kCdReady, cd_ready, FO_CREDIT_SELF);
        func_override_add("bof3.loader.sector", kCdGetSector, cd_get_sector, FO_CREDIT_SELF);
        func_override_add("bof3.loader.sound", kSpuWrite, spu_write, FO_CREDIT_SELF);
        func_override_add("bof3.loader.sent", kSpuSent, spu_sent, FO_CREDIT_SELF);
        func_override_add_guarded("bof3.loader.round", kRoundEnd, round_end, kRoundEndCode, 4, FO_CREDIT_SELF);
        psx_mod_register_command("bof3.loader", command);
    }
} s_register;

}  // namespace

void bof3_loading_say(void) {
    const Tally t = s_tally;
    s_tally = {};
    if (t.files || t.left) std::printf("[loading] %u files at once, longest step %.1f ms (file %u), %u left to the disc drive\n", t.files, t.longest / 1000.0, t.worst, t.left);
}

int bof3_loading_fast(void) { return s_choice.now(); }
