#include <string.h>
#include "dsmsg.h"
#include "gfx.h"
#include "msglog.h"
#include "stage.h"

/* The rainbow pen steps through 13 values; on a DS they go round the hue
 * circle from violet through red, yellow and green to blue. */
#define RAINBOW_FIRST 3
#define RAINBOW_STEP  28
#define RAINBOW_ZERO  6 /* the value that is red (hue 0) */

/* The DS rows sit one pixel under the box's top edge: stage row 208 */
#define DS_TOP        208

u32 dsmsg_color(int v)
{
    return PEN_COLORS[v < 0 || v > 15 ? 0 : v];
}

void dsmsg_tiles_to_pixels(const u8 *tiles, int rows, u8 *pixels)
{
    int tile_rows = rows / 8;
    for (int t = 0; t < tile_rows * 32; t++) {
        int tx = t % 32, ty = t / 32;
        const u8 *tile = tiles + t * 32;
        for (int i = 0; i < 32; i++) {
            u8 *p = pixels + (ty * 8 + i / 4) * DSMSG_W + tx * 8 + (i % 4) * 2;
            p[0] = tile[i] & 0xF;
            p[1] = tile[i] >> 4;
        }
    }
}

void dsmsg_pixels_to_tiles(const u8 *pixels, int rows, u8 *tiles)
{
    int tile_rows = rows / 8;
    for (int t = 0; t < tile_rows * 32; t++) {
        int tx = t % 32, ty = t / 32;
        u8 *tile = tiles + t * 32;
        for (int i = 0; i < 32; i++) {
            const u8 *p = pixels + (ty * 8 + i / 4) * DSMSG_W + tx * 8 + (i % 4) * 2;
            tile[i] = (p[0] & 0xF) | (p[1] << 4);
        }
    }
}

/* Each pixel becomes the palette colour nearest to it: the paper and the
 * eraser are 0, black the pen, and the DS's colours their own numbers */
static u8 quantize(u32 c)
{
    int r = (c >> 16) & 0xFF, g = (c >> 8) & 0xFF, b = c & 0xFF;
    int best = 0, best_d = 0x7FFFFFFF;
    for (int i = 0; i < 16; i++) {
        int dr = r - (int)((PEN_COLORS[i] >> 16) & 0xFF), dg = g - (int)((PEN_COLORS[i] >> 8) & 0xFF),
            db = b - (int)(PEN_COLORS[i] & 0xFF);
        int d = dr * dr + dg * dg + db * db;
        if (d < best_d) {
            best_d = d;
            best = i;
        }
    }
    return best;
}

int dsmsg_render(const pc_msg *m, u8 *pixels)
{
    static u32 buf[DSMSG_W * DSMSG_MAX_ROWS];
    int rows = m->lines * 16;
    if (rows < 16) rows = 16;
    if (rows > DSMSG_MAX_ROWS) rows = DSMSG_MAX_ROWS;

    /* draw into our own small canvas, in light mode */
    u32 *saved = canvas;
    int saved_w = SW, saved_h = SH, dark = stage_dark();
    stage_set_dark(0);
    canvas = buf;
    SW = DSMSG_W;
    SH = rows;
    gfx_noclip();
    gfx_fill(0, 0, DSMSG_W, rows, 0xFBFBFB);
    msg_draw_content(m, 0, -DS_TOP);
    canvas = saved;
    SW = saved_w;
    SH = saved_h;
    gfx_noclip();
    stage_set_dark(dark);

    for (int i = 0; i < DSMSG_W * rows; i++)
        pixels[i] = quantize(buf[i]);
    return rows;
}
