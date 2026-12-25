#pragma once
#include <cstdint>

/* Before a list is sent: the fillers between tiles in it (see bof3_seams.cpp). */
void bof3_seams_list(uint32_t list);

/* Writes a corner of a tile we draw ourselves: its word, and its exact place (in 1/65536 of a dot) and distance. */
void bof3_seams_corner(uint32_t at, uint32_t word, int32_t x16, int32_t y16, uint16_t z);
