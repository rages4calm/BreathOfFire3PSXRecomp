#pragma once
#include <cstdint>

enum Bof3Memory { MEMORY_DESCRIPTIONS, MEMORY_COMPASS, MEMORY_WARP, MEMORY_KEPT };    /* 32 KB, 256 bytes, 1 KB, the rest */

/* Where a use has its memory. */
uint32_t bof3_memory(Bof3Memory use);
uint32_t bof3_packet_memory();                          /* 12064 packets of 40 bytes that the picture chip can read */

/* A number of ours that belongs to the game. It lies in the game's memory, so a saved state and the way back in time
 * bring it back. A state from before there was such a number gives the one it starts with. New ones go to the end. */
class Bof3Kept {
public:
    enum Place { CARD_SKIPPED, WARP, WARP_PAGE, WARP_PICK, WARP_WHO, WARP_PRICE, SMOKE, SONG, SONG_PLACE, SONG_LOOKED, SONG_NEXT, SONG_LOADING, EXP_SHARED, EXP_HALF };
    constexpr explicit Bof3Kept(Place place, int start = 0) : place_(place), start_(start) {}
    operator int() const;
    int operator=(int value) const;

private:
    Place place_;
    int start_;
};
