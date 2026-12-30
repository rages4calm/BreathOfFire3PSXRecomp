#pragma once
#include <cstdint>

#include "bof3_smooth.h"

/* Sunlight and shadows on the maps (bof3_light.cpp). */
bool bof3_light_on();
bool bof3_ground_on();                                    /* grass and water with more in them (bof3_ground_shader.inc) */
bool bof3_exact();                                        /* Steady 3D: everything is drawn at its exact place, between the dots too */
inline bool bof3_light_needed() { return bof3_light_on() || bof3_ground_on(); }        /* the distances, the camera and the map */
bool bof3_open_air(uint32_t area);                        /* a place under the open sky, by day */
struct Bof3Foot { double y, depth; };                /* where something stands: how far down on the screen, and how far away */
Bof3Foot bof3_light_above(Bof3Foot base, double y);         /* the place straight above or below this one that is so far down on the screen; depth 0: none */
Bof3Foot bof3_light_foot(int x, int y, int down);          /* of a place on the map, as the game gives it to the GTE */
/* A flat picture that stands upright there: a piece of a character, a tree. actor: the game gave it whole dots, and it belongs this
 * much further (rest). Anything else keeps the exact corners it has, and its top is rest_x further to the right, on the map: wind. */
struct Bof3Box { double left, top, right, low; };        /* the exact edges of a picture the game put on whole dots; name: for a second piece of it, in the pictures in between; of a piece of a character: the character */
struct Bof3Place { double x, y, depth; };                /* on the screen */
struct Bof3Middle { Bof3Place top, foot; };              /* where the pictures of a plant cross */
void bof3_light_sprite(uint32_t packet, Bof3Foot foot, bool actor, double rest_x, double rest_y, Bof3Move move, const Bof3Box *box = nullptr, uint64_t name = 0, const Bof3Middle *middle = nullptr);
void bof3_light_list(bool map);                           /* at every DrawOTag, before the list is sent */
void bof3_light_camera(double centre_down, int width);       /* the GTE's OFY and H, before anything is drawn */
void bof3_light_who(uint32_t actor);                    /* a character that is in the picture */
