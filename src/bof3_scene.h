/* Pieces of a map as the game has them: the ground, the walls and what stands on every cell, with their pictures, and a
 * drawing of them all from the side the game looks from. Used by the map of the Field Guide. */
#pragma once
#include <cstdint>
#include <map>
#include <vector>

struct Bof3Texture { uint8_t w = 0, h = 0; std::vector<uint16_t> px; };       /* 0: nothing there; bit 15: may be seen through */
struct Bof3Piece {                      /* four corners in the order of the console: across, then down */
    int16_t at[4][3];                   /* 128 to a cell; the third is how high */
    uint16_t texture;
    uint8_t x, y, order, light, look, plant = 0;        /* look: bit 0 see-through, bits 1 and 2 how; plant: a flat picture of something round */
};
struct Bof3Scene {
    std::vector<Bof3Piece> pieces;
    std::vector<Bof3Texture> textures;
    std::map<uint64_t, uint16_t> known;                 /* a picture's place in video memory -> its number */
    int height(int x, int y) const;                     /* of the ground on a cell */
};
struct Bof3Picture {
    int w = 0, h = 0, left = 0, top = 0;
    std::vector<uint32_t> px;                           /* 0 where nothing is */
    void place(double x, double y, int up, int *to_x, int *to_y) const;       /* where a point of the map lies in it */
};
void bof3_scene_take(Bof3Scene &scene, int x, int y);   /* one cell, from the map that is loaded */
void bof3_scene_keep();                                 /* the picture memory, for later: only between two drawings */
bool bof3_scene_from_kept(bool on);                     /* bof3_scene_take uses what was kept; false if there is nothing */
Bof3Picture bof3_scene_draw(const Bof3Scene &scene);

/* The picture of a tile, from its word in the map (bof3_picture.cpp). */
struct Bof3TileTexture { uint32_t uv[4], clut, page; };
Bof3TileTexture bof3_tile_texture(uint32_t part);
bool bof3_unmade_tile(uint32_t part);                   /* the empty one round the edge of some world maps */
