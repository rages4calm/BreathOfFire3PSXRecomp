/* Memory of our own, next to the game's. A saved state only loads where exactly as much has been taken, so it is one
 * block of a fixed size, taken when the game starts, whatever the options say. New uses get a place inside it. */
#include "bof3_memory.h"
#include "mod_plugins.h"

namespace {
constexpr uint32_t kBytes = 0x10000, kPacketBytes = 40 * (2 * 6000 + 64);
constexpr uint32_t kStart[] = {0, 0x8000, 0x8100, 0x8500};     /* by Bof3Memory */
uint32_t s_block, s_packets;

/* Before the game's first step, and before a saved state is looked at. A restart keeps what was taken. */
void take(void) {
    if (s_block) return;
    s_block = psx_mod_alloc_guest_memory(kBytes, 16);
    s_packets = psx_mod_alloc_gpu_dma_memory(kPacketBytes, 16);
}

struct Register {
    Register() { psx_mod_register_session_start(take); }
} s_register;
}  // namespace

uint32_t bof3_memory(Bof3Memory use) { return s_block ? s_block + kStart[use] : 0; }
uint32_t bof3_packet_memory() { return s_packets; }

Bof3Kept::operator int() const { return s_block ? start_ + (int)psx_mod_read_word(s_block + kStart[MEMORY_KEPT] + 4 * place_) : start_; }
int Bof3Kept::operator=(int value) const {
    if (s_block) psx_mod_write_word(s_block + kStart[MEMORY_KEPT] + 4 * place_, (uint32_t)(value - start_));
    return value;
}
