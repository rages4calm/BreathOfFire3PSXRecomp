/* The memory card without the wait.
 *
 * The console moves one sector of 128 bytes every other picture, and before anything it does with a card this game reads
 * the card's whole list of files again: eleven of the seventeen seconds from the title to a loaded game. Here the card is
 * a file the program has in memory. So the game's own two ways to a card (save_card.c in bof3-decomp) are answered at
 * once, with what they would have said. A card nobody formatted, a damaged one, or a file that is not one block long like
 * this game's own still goes through the BIOS as it always did. */
#include "bof3_where.h"
#include "bof3_loader.h"
#include "bof3_memory.h"
#include "cpu_state.h"
#include "func_override.h"
#include "memcard.h"
#include "mod_plugins.h"
#include <cstring>

namespace {

constexpr uint32_t kAccess = us(0x801EEC30);               /* SAVE_AccessFile(blocks, name, mode, size, offset) */
constexpr uint32_t kScan = us(0x801EFCA8);                 /* SAVE_ScanDirectory(prefix, its length): how many */
constexpr uint32_t kAccessCode[] = {code(0x801EEC30, 0, 0x27BDFFC8), code(0x801EEC30, 1, 0xAFB50024), code(0x801EEC30, 2, 0x00A0A821), code(0x801EEC30, 3, 0xAFB3001C)};
constexpr uint32_t kScanCode[] = {code(0x801EFCA8, 0, 0x27BDFF30), code(0x801EFCA8, 1, 0xAFB200C0), code(0x801EFCA8, 2, 0x00809021), code(0x801EFCA8, 3, 0xAFB300C4)};
constexpr uint32_t kInit = us(0x8017DFA0);                 /* _bu_init: the BIOS reads the lists of both cards, 2.5 seconds */

constexpr uint32_t kStatus = us(0x8018E228), kPort = us(0x8018E260);
constexpr uint32_t kList = us(0x8018E990), kListed = 0x18; /* 15 of them: a name of 20 bytes and the size */
constexpr uint32_t kFile = us(0x800C1800);                 /* where the game keeps the file it reads or writes */
enum { OK = 0, NO_CARD = 1, FAILED = 3, NOT_WRITTEN = 12 };    /* g_SaveCardStatus; 12 reads "Error: please try again" */
enum { LIST = 0, READ = 1, WRITE = 2, CREATE = 0x200 };

constexpr uint32_t kSector = MEMCARD_SECTOR_SIZE, kBlock = MEMCARD_BLOCK_BYTES;
struct Entry { uint8_t state, zero[3], size[4], next[2], name[20], rest[97], sum; };
static_assert(sizeof(Entry) == kSector);

struct Card {
    int port;
    Entry entry[16];                                   /* 0 is the heading */

    static uint8_t sum(const Entry &e) {
        uint8_t all = 0;
        for (uint32_t i = 0; i + 1 < kSector; ++i) all ^= ((const uint8_t *)&e)[i];
        return all;
    }
    /* False for a card on which the BIOS would find something to put right. */
    bool read() {
        static const uint8_t kGood[4] = {0xFF, 0xFF, 0xFF, 0xFF};
        for (int i = 0; i < 36; ++i) {
            Entry e;
            if (memcard_read_sector(port, i, (uint8_t *)&e) != 0 || sum(e) != e.sum) return false;
            if (i < 16) entry[i] = e;
            else if (std::memcmp(&e, kGood, 4)) return false;      /* a worn sector, which lies somewhere else */
        }
        return !std::memcmp(&entry[0], "MC", 2);
    }
    /* The block of a file, 0 for none, -1 for one that is not a single block. */
    int find(const uint8_t name[20]) const {
        for (int i = 1; i < 16; ++i) {
            const Entry &e = entry[i];
            if (e.state != 0x51 || std::strncmp((const char *)e.name, (const char *)name, 20)) continue;
            return e.size[0] || e.size[1] != kBlock >> 8 || e.size[2] || e.size[3] || e.next[0] != 0xFF || e.next[1] != 0xFF ? -1 : i;
        }
        return 0;
    }
    /* 1: made. 0: no room. -1: the card cannot be written, and is as it was. */
    int create(const uint8_t name[20]) {
        for (int i = 1; i < 16; ++i) {
            if ((entry[i].state & 0xF0) != 0xA0) continue;
            const Entry before = entry[i];
            Entry &e = entry[i] = Entry{};
            e.state = 0x51;
            e.size[1] = kBlock >> 8;
            e.next[0] = e.next[1] = 0xFF;
            std::memcpy(e.name, name, 20);
            e.sum = sum(e);
            if (memcard_write_sector(port, i, (const uint8_t *)&e) == 0 && keep()) return 1;
            memcard_write_sector(port, i, (const uint8_t *)&before);
            return -1;
        }
        return 0;
    }
    bool keep() const {
        memcard_flush(port);
        return memcard_last_flush_result(port) == 0;
    }
};

const Bof3Kept s_skipped{Bof3Kept::CARD_SKIPPED};      /* the BIOS has not looked at the cards yet */

bool s_wanted = false;                                 /* by_bios asks */

int init(CPUState *cpu) {
    s_skipped = bof3_loading_fast() && !s_wanted;
    cpu->gpr[2] = 1;
    return s_skipped;
}

/* The game's own way, after what was skipped. The option may have been switched since. */
int by_bios(CPUState *cpu) {
    if (s_skipped) {
        s_wanted = true;
        psx_mod_call_guest(cpu, kInit, cpu->gpr[31], 0, 0, 0, 0);
        s_wanted = false;
    }
    return 0;
}

int access(CPUState *cpu) {
    const uint32_t port = psx_mod_read_word(kPort), mode = cpu->gpr[6];
    if (!bof3_loading_fast() || port > 1) return by_bios(cpu);
    const auto answer = [cpu](uint32_t status) {
        psx_mod_write_word(kStatus, status);
        cpu->gpr[2] = status == OK ? 0 : ~0u;
        return 1;
    };
    if (!memcard_is_present((int)port)) return answer(NO_CARD);
    Card card{(int)port, {}};
    if (!card.read()) return by_bios(cpu);
    if (mode == LIST) return answer(OK);

    uint8_t name[21] = {};
    for (int i = 0; i < 21; ++i)
        if (!(name[i] = psx_mod_read_byte(cpu->gpr[5] + i))) break;
    if (name[20] || !name[0]) return by_bios(cpu);
    const int block = card.find(name);
    if (mode == CREATE && !block && (cpu->gpr[4] & 0xFF) == 1)
        if (const int made = card.create(name)) return answer(made > 0 ? OK : NOT_WRITTEN);
    if (block < 0 || (mode != READ && mode != WRITE)) return by_bios(cpu);
    if (!block) return answer(FAILED);

    const uint32_t size = (cpu->gpr[7] + kSector - 1) & ~(kSector - 1), offset = psx_mod_read_word(cpu->gpr[29] + 16) & ~(kSector - 1);
    if (size > kBlock || offset > kBlock - size) return by_bios(cpu);
    for (uint32_t at = offset; at < offset + size; at += kSector) {
        uint8_t bytes[kSector];
        const int sector = (int)((block * kBlock + at) / kSector);
        if (mode == READ) {
            if (memcard_read_sector((int)port, sector, bytes) != 0) return answer(FAILED);
            psx_mod_host_write_ram(kFile + at, bytes, kSector);
        } else {
            for (uint32_t i = 0; i < kSector; ++i) bytes[i] = psx_mod_read_byte(kFile + at + i);
            if (memcard_write_sector((int)port, sector, bytes) != 0) return answer(NOT_WRITTEN);
        }
    }
    return answer(mode == READ || card.keep() ? OK : NOT_WRITTEN);
}

int scan(CPUState *cpu) {
    const uint32_t port = psx_mod_read_word(kPort), length = cpu->gpr[5] & 0xFF;
    Card card{(int)port, {}};
    if (!bof3_loading_fast() || port > 1 || !memcard_is_present((int)port) || !card.read()) return by_bios(cpu);
    char prefix[20] = {};
    for (uint32_t i = 0; i < length && i < sizeof prefix; ++i)
        if (!(prefix[i] = (char)psx_mod_read_byte(cpu->gpr[4] + i))) break;
    uint8_t list[15 * kListed] = {};
    uint32_t count = 0;
    for (int i = 1; i < 16; ++i) {
        const Entry &e = card.entry[i];
        if (e.state != 0x51) continue;
        if (prefix[0] != '*' && std::strncmp((const char *)e.name, prefix, length < 20 ? length : 20)) continue;
        std::memcpy(list + count * kListed, e.name, 20);
        std::memcpy(list + count * kListed + 20, e.size, 4);
        ++count;
    }
    psx_mod_host_write_ram(kList, list, sizeof list);
    cpu->gpr[2] = count;
    return 1;
}

struct Register {
    Register() {
        func_override_add("bof3.card.init", kInit, init, FO_CREDIT_SELF);
        func_override_add_guarded("bof3.card.file", kAccess, access, kAccessCode, 4, FO_CREDIT_SELF);
        func_override_add_guarded("bof3.card.list", kScan, scan, kScanCode, 4, FO_CREDIT_SELF);
    }
} s_register;

}  // namespace
