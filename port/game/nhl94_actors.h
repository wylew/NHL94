/* Players, puck and markers drawn from the game's memory instead of its hardware sprites. Never writes to the game. */
#pragma once
#include <stdint.h>
struct GVDP;

typedef struct { int16_t x, y, w, h; uint8_t px[]; } NHL94Image;    /* x, y: offset from the object; pixels are palette indexes */

typedef struct {
    int address;                /* which object, in work RAM */
    int x, y;                   /* native screen position */
    int priority;               /* above the glass and score boxes */
    int slot;                   /* hardware sprite it takes the place of, or -1 for one the game left out */
    const NHL94Image *image;
} NHL94Actor;

#define NHL94_ACTORS 24
typedef struct {
    int count; NHL94Actor a[NHL94_ACTORS];
    uint8_t hide[80];           /* hardware sprites not to draw */
    int rink_top;               /* row of the whole rink picture at the top of the screen, or below -256 if unknown */
} NHL94Actors;

/* Call when the game starts building its sprite list. Only reads. */
void nhl94_actors_built(void);
/* Call once per rink frame. `pad` is how many extra pixels show on each side; `smooth` turns on in-between drawings. */
void nhl94_actors_frame(const struct GVDP *v, int pad, int smooth, NHL94Actors *out);
/* Palette index of the real crowd art, `depth` pixels out from the edge of the original rink picture. */
int nhl94_crowd_pixel(const struct GVDP *v, int depth, int row);
/* The same crowd, and the dark steps in front of it, as console colours read straight from the ROM. For the menus. */
int nhl94_crowd_colour(int depth, int row);
int nhl94_steps_colour(int depth, int row);
