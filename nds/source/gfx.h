#pragma once
#include <nds.h>
#include <stddef.h>

/* The two DS screens, stacked as on pict.chat: one 256x384 canvas in RGB555, drawn with the gfx_* and stage_*
 * calls and copied to the LCDs by gfx_present(). The top half is the top screen, the bottom half the touch
 * screen. Colours are 0xRRGGBB. The names follow the 3DS client's stage.h so its message and compose code can
 * be used here as it is. */
#define STAGE_W 256
#define STAGE_H 384

typedef struct image {
    int w, h;
    u16 *px;         /* BGR555, bit 15 set for opaque pixels, 0 for transparent ones */
    u8 *row_kind;    /* per row: 0 transparent, 1 opaque, 2 mixed (made when first needed) */
    size_t bytes;
} image_t;

void gfx_init(void);
/* Wait for the vblank and copy the top and/or the bottom half of the canvas to its LCD. */
void gfx_present(int top, int bottom);
/* Wait for the vblank only */
void gfx_wait(void);

/* gfx_clip pushes a clip rectangle (nested inside the current one); gfx_noclip pops it */
void gfx_clip(int x, int y, int w, int h);
void gfx_noclip(void);

void gfx_fill(int x, int y, int w, int h, u32 color);
void gfx_fill_alpha(int x, int y, int w, int h, u32 color, int alpha);

/* A 1-bit glyph: h rows of w <= 16 bits, the leftmost pixel in bit 15 */
void gfx_glyph(int x, int y, const u16 *rows, int w, int h, u32 color);

/* Sprites at 1:1 with a tint (multiply, 0xFFFFFF for none) and alpha 0..255 */
void stage_blit(const image_t *img, int x, int y, u32 tint, int alpha);
void stage_blit_region(const image_t *img, int sx, int sy, int w, int h, int x, int y, u32 tint, int alpha);
void stage_blit_multiply(const image_t *img, int x, int y, u32 tint, int alpha);
void stage_line(int x0, int y0, int x1, int y1, int width, u32 color);

/* pict.chat's dark mode: the page is inverted when it goes to the screens (gfx_set_invert says whether),
 * sprites it loads as textures are hue-flipped first (stage_flip turns that on and off), and the colours it
 * passes through darkIt() go through dk(). */
extern int stage_dark_on;
void stage_set_dark(int on);
void stage_flip(int on);
void gfx_set_invert(int on);
static inline int stage_dark(void) { return stage_dark_on; }
static inline u32 dk(u32 c) { return stage_dark_on ? c ^ 0xFFFFFF : c; }

u32 brighten(u32 color, int percent);   /* pict.chat's increase_brightness */
u32 rainbow(int degrees);                /* hsl(deg, 100%, 50%) */
