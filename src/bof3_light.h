#pragma once
#include <cstdint>

/* Sunlight and shadows on the maps (bof3_light.cpp). */
bool bof3_light_on();
bool bof3_ground_on();                                    /* grass and water with more in them (bof3_ground_shader.inc) */
inline bool bof3_light_needed() { return bof3_light_on() || bof3_ground_on(); }        /* the distances, the camera and the map */
bool bof3_open_air(uint32_t area);                        /* a place under the open sky, by day */
struct Bof3Foot { int y; uint32_t depth; };                /* where something stands: how far down on the screen, and how far away */
Bof3Foot bof3_light_foot(int x, int y, int down);          /* of a place on the map, as the game gives it to the GTE */
void bof3_light_sprite(uint32_t packet, Bof3Foot foot);   /* a flat picture that stands upright there: a piece of a character, a tree */
void bof3_light_list(bool map);                           /* at every DrawOTag, before the list is sent */
void bof3_light_camera(double centre_down, int width);       /* the GTE's OFY and H, before anything is drawn */
void bof3_light_who(uint32_t actor);                    /* a character that is in the picture */
