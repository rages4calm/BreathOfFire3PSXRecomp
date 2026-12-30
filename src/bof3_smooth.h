#pragma once
#include <cstdint>

/* Before a list is sent: names what is in it (see bof3_smooth.cpp). */
void bof3_smooth_list();
void bof3_smooth_drawn();                                  /* after all changes to the list: the log for the tests */

/* A packet that stays in the lists of one of the two pictures until that picture's tiles are drawn anew, and its name. */
enum { kSmoothOwn, kSmoothTile, kSmoothSouth, kSmoothEast };      /* name: one of these << 16 | y << 8 | x. A tile of the map and its walls
                                                                    * have the names that they have when the game draws them. */
void bof3_smooth_packet(uint32_t buffer, uint32_t at, uint32_t name);
void bof3_smooth_forget(uint32_t buffer);

/* The next piece the game asks for is laid onto this tile of the map (y << 8 | x): the shadow of a cloud. */
void bof3_smooth_laid(uint32_t tile, uint32_t from);       /* from: where in the game's code it asked for the tile */

/* These packets belong to a character that came this far since the last picture. */
struct Bof3Move { double x, y, depth; };
void bof3_smooth_moved(uint32_t first, uint32_t end, const Bof3Move &by);
/* bof3_picture.cpp: the game hands over this packet. */
void bof3_window_packet(uint32_t at);
