#include <stdlib.h>
#include <string.h>
#include "gfx.h"

static u16 canvas[STAGE_W * STAGE_H] __attribute__((aligned(32)));
static u16 *vram_top, *vram_bottom;

#define CLIP_DEPTH 6
static int clip_x0, clip_y0, clip_x1 = STAGE_W, clip_y1 = STAGE_H; /* x1, y1 exclusive */
static int clip_stack[CLIP_DEPTH][4], clip_sp;

void gfx_init(void)
{
    videoSetMode(MODE_5_2D | DISPLAY_BG3_ACTIVE);
    videoSetModeSub(MODE_5_2D | DISPLAY_BG3_ACTIVE);
    vramSetBankA(VRAM_A_MAIN_BG);
    vramSetBankC(VRAM_C_SUB_BG);
    int top = bgInit(3, BgType_Bmp16, BgSize_B16_256x256, 0, 0);
    int bottom = bgInitSub(3, BgType_Bmp16, BgSize_B16_256x256, 0, 0);
    vram_top = bgGetGfxPtr(top);
    vram_bottom = bgGetGfxPtr(bottom);
    lcdMainOnTop();
    memset(canvas, 0, sizeof canvas);
    clip_sp = 0;
    clip_x0 = clip_y0 = 0;
    clip_x1 = STAGE_W;
    clip_y1 = STAGE_H;
}

static int invert_present;

void gfx_wait(void)
{
    swiWaitForVBlank();
}

void gfx_present(int top, int bottom)
{
    if (invert_present) {
        /* the page is inverted: a CPU copy that flips the colour bits (the opaque bit stays) */
        swiWaitForVBlank();
        for (int half = 0; half < 2; half++) {
            if (!(half ? bottom : top)) continue;
            const u32 *s = (const u32 *)(canvas + half * STAGE_W * 192);
            u32 *d = (u32 *)(half ? vram_bottom : vram_top);
            for (int i = 0; i < STAGE_W * 192 / 2; i++)
                d[i] = s[i] ^ 0x7FFF7FFF;
        }
        return;
    }
    if (top) DC_FlushRange(canvas, STAGE_W * 192 * 2);
    if (bottom) DC_FlushRange(canvas + STAGE_W * 192, STAGE_W * 192 * 2);
    swiWaitForVBlank();
    if (top) dmaCopyWords(3, canvas, vram_top, STAGE_W * 192 * 2);
    if (bottom) dmaCopyWords(3, canvas + STAGE_W * 192, vram_bottom, STAGE_W * 192 * 2);
}

/* ── Colours ─────────────────────────────────────────────────────────────── */

#define R8(c) (((c) >> 16) & 0xFF)
#define G8(c) (((c) >> 8) & 0xFF)
#define B8(c) ((c) & 0xFF)

static inline u16 px_of(u32 c)
{
    return 0x8000 | (R8(c) >> 3) | ((G8(c) >> 3) << 5) | ((B8(c) >> 3) << 10);
}

/* alpha 0..255 of s over d */
static inline u16 mix(u16 d, u16 s, int a)
{
    int a6 = a >> 2, ia = 64 - a6;
    int r = ((d & 31) * ia + (s & 31) * a6) >> 6;
    int g = (((d >> 5) & 31) * ia + ((s >> 5) & 31) * a6) >> 6;
    int b = (((d >> 10) & 31) * ia + ((s >> 10) & 31) * a6) >> 6;
    return 0x8000 | r | g << 5 | b << 10;
}

/* Tints and multiplies go through lookup tables: the ARM9 has no fast divide. */
static u8 tint_r[32], tint_g[32], tint_b[32];
static u32 tint_for = 0xFFFFFFFF;
static u8 mul31[32][32]; /* a * b / 31 */
static int tables_ready;
static u8 two_thirds[94]; /* (sum of three 5-bit channels) * 2 / 3 */

/* Dark mode: the finished canvas is inverted on its way to the screens (see gfx_present), and sprites that
 * pict.chat loads as textures are hue-flipped first (PIXI's ColorMatrixFilter.hue(180)), so they keep their hues. */
int stage_dark_on;
static int flip_on = 1;
void stage_set_dark(int on)
{
    stage_dark_on = on;
}
void stage_flip(int on)
{
    flip_on = on;
}
void gfx_set_invert(int on)
{
    invert_present = on;
}
#define FLIPPING() (flip_on && stage_dark_on)

static void make_tables(void)
{
    for (int a = 0; a < 32; a++)
        for (int b = 0; b < 32; b++)
            mul31[a][b] = a * b / 31;
    for (int i = 0; i < 94; i++)
        two_thirds[i] = i * 2 / 3;
    tables_ready = 1;
}

static void set_tint(u32 tint)
{
    if (!tables_ready) make_tables();
    if (tint == tint_for) return;
    tint_for = tint;
    int tr = R8(tint) * 31 / 255, tg = G8(tint) * 31 / 255, tb = B8(tint) * 31 / 255;
    for (int v = 0; v < 32; v++) {
        tint_r[v] = mul31[v][tr];
        tint_g[v] = mul31[v][tg];
        tint_b[v] = mul31[v][tb];
    }
}

static inline u16 hue_px(u16 c)
{
    int r = c & 31, g = (c >> 5) & 31, b = (c >> 10) & 31, s = two_thirds[r + g + b];
    r = s - r;
    g = s - g;
    b = s - b;
    r = r < 0 ? 0 : r > 31 ? 31 : r;
    g = g < 0 ? 0 : g > 31 ? 31 : g;
    b = b < 0 ? 0 : b > 31 ? 31 : b;
    return 0x8000 | r | g << 5 | b << 10;
}

static inline u16 tint_px(u16 c)
{
    return 0x8000 | tint_r[c & 31] | tint_g[(c >> 5) & 31] << 5 | tint_b[(c >> 10) & 31] << 10;
}

u32 brighten(u32 c, int percent)
{
    int r = R8(c), g = G8(c), b = B8(c);
    r += (255 - r) * percent / 100;
    g += (255 - g) * percent / 100;
    b += (255 - b) * percent / 100;
    return r << 16 | g << 8 | b;
}

u32 rainbow(int h)
{
    /* hsl2rgb2dec(h, 1, 0.5) from pict.chat, in integers: each channel is a trapezoid over the hue */
    static const int N[3] = {0, 240, 120};
    u32 out = 0;
    h = ((h % 360) + 360) % 360;
    for (int c = 0; c < 3; c++) {
        int kk = (N[c] + h) % 360;
        int u = kk - 90 < 270 - kk ? kk - 90 : 270 - kk;
        u = u < -30 ? -30 : u > 30 ? 30 : u;
        out |= (u32)(255 * (30 - u) / 60) << (16 - 8 * c);
    }
    return out;
}

/* ── Clipping and fills ──────────────────────────────────────────────────── */

void gfx_clip(int x, int y, int w, int h)
{
    if (clip_sp < CLIP_DEPTH) {
        clip_stack[clip_sp][0] = clip_x0;
        clip_stack[clip_sp][1] = clip_y0;
        clip_stack[clip_sp][2] = clip_x1;
        clip_stack[clip_sp][3] = clip_y1;
        clip_sp++;
    }
    if (x > clip_x0) clip_x0 = x;
    if (y > clip_y0) clip_y0 = y;
    if (x + w < clip_x1) clip_x1 = x + w;
    if (y + h < clip_y1) clip_y1 = y + h;
}

void gfx_noclip(void)
{
    if (clip_sp > 0) {
        clip_sp--;
        clip_x0 = clip_stack[clip_sp][0];
        clip_y0 = clip_stack[clip_sp][1];
        clip_x1 = clip_stack[clip_sp][2];
        clip_y1 = clip_stack[clip_sp][3];
    } else {
        clip_x0 = clip_y0 = 0;
        clip_x1 = STAGE_W;
        clip_y1 = STAGE_H;
    }
}

/* Clips x..x+w, y..y+h to the clip rectangle; 0 when nothing is left */
static int clip_rect(int *x, int *y, int *w, int *h)
{
    int x1 = *x + *w, y1 = *y + *h;
    if (*x < clip_x0) *x = clip_x0;
    if (*y < clip_y0) *y = clip_y0;
    if (x1 > clip_x1) x1 = clip_x1;
    if (y1 > clip_y1) y1 = clip_y1;
    *w = x1 - *x;
    *h = y1 - *y;
    return *w > 0 && *h > 0;
}

void gfx_fill(int x, int y, int w, int h, u32 color)
{
    if (!clip_rect(&x, &y, &w, &h)) return;
    u16 p = px_of(color);
    for (int j = 0; j < h; j++) {
        u16 *row = canvas + (y + j) * STAGE_W + x;
        for (int i = 0; i < w; i++)
            row[i] = p;
    }
}

void gfx_fill_alpha(int x, int y, int w, int h, u32 color, int alpha)
{
    if (alpha >= 255) {
        gfx_fill(x, y, w, h, color);
        return;
    }
    if (alpha <= 0 || !clip_rect(&x, &y, &w, &h)) return;
    u16 p = px_of(color);
    for (int j = 0; j < h; j++) {
        u16 *row = canvas + (y + j) * STAGE_W + x;
        for (int i = 0; i < w; i++)
            row[i] = mix(row[i], p, alpha);
    }
}

void gfx_glyph(int x, int y, const u16 *rows, int w, int h, u32 color)
{
    u16 p = px_of(color);
    for (int j = 0; j < h; j++) {
        int yy = y + j;
        if (yy < clip_y0 || yy >= clip_y1) continue;
        u16 bits = rows[j];
        for (int i = 0; i < w; i++) {
            int xx = x + i;
            if ((bits & (0x8000 >> i)) && xx >= clip_x0 && xx < clip_x1) canvas[yy * STAGE_W + xx] = p;
        }
    }
}

/* ── Sprites ─────────────────────────────────────────────────────────────── */

/* Which rows of a sprite are fully opaque: those are copied, not tested pixel by pixel */
static const u8 *row_kinds(image_t *img)
{
    if (!img->row_kind && (img->row_kind = malloc(img->h))) {
        for (int y = 0; y < img->h; y++) {
            const u16 *p = img->px + y * img->w;
            int opaque = 1, clear = 1;
            for (int x = 0; x < img->w; x++) {
                if (p[x] & 0x8000)
                    clear = 0;
                else
                    opaque = 0;
            }
            img->row_kind[y] = clear ? 0 : opaque ? 1 : 2;
        }
    }
    return img->row_kind;
}

void stage_blit_region(const image_t *cimg, int sx, int sy, int w, int h, int x, int y, u32 tint, int alpha)
{
    image_t *img = (image_t *)cimg;
    if (!img || !img->px || alpha <= 0) return;
    /* clip to the image, then to the canvas */
    if (sx < 0) w += sx, x -= sx, sx = 0;
    if (sy < 0) h += sy, y -= sy, sy = 0;
    if (sx + w > img->w) w = img->w - sx;
    if (sy + h > img->h) h = img->h - sy;
    if (w <= 0 || h <= 0) return;
    int cx = x, cy = y, cw = w, ch = h;
    if (!clip_rect(&cx, &cy, &cw, &ch)) return;
    sx += cx - x;
    sy += cy - y;
    x = cx;
    y = cy;
    w = cw;
    h = ch;

    int flipping = FLIPPING();
    int plain = alpha >= 255 && tint == 0xFFFFFF && !flipping;
    const u8 *kind = plain ? row_kinds(img) : NULL;
    int tinted = tint != 0xFFFFFF;
    if (tinted) set_tint(tint);
    for (int j = 0; j < h; j++) {
        const u16 *src = img->px + (sy + j) * img->w + sx;
        u16 *row = canvas + (y + j) * STAGE_W + x;
        if (kind) {
            int k = kind[sy + j];
            if (k == 0) continue;
            if (k == 1) {
                memcpy(row, src, w * 2);
                continue;
            }
            for (int i = 0; i < w; i++)
                if (src[i] & 0x8000) row[i] = src[i];
            continue;
        }
        for (int i = 0; i < w; i++) {
            u16 c = src[i];
            if (!(c & 0x8000)) continue;
            if (flipping) c = hue_px(c);
            if (tinted) c = tint_px(c);
            row[i] = alpha >= 255 ? c : mix(row[i], c, alpha);
        }
    }
}

void stage_blit(const image_t *img, int x, int y, u32 tint, int alpha)
{
    if (img) stage_blit_region(img, 0, 0, img->w, img->h, x, y, tint, alpha);
}

/* pict.chat's box_lines sprite is multiplied with the page: the tint darkens what is under it */
void stage_blit_multiply(const image_t *img, int x, int y, u32 tint, int alpha)
{
    if (!img || !img->px || alpha <= 0) return;
    set_tint(tint);
    for (int j = 0; j < img->h; j++) {
        int yy = y + j;
        if (yy < clip_y0 || yy >= clip_y1) continue;
        const u16 *src = img->px + j * img->w;
        u16 *row = canvas + yy * STAGE_W;
        for (int i = 0; i < img->w; i++) {
            int xx = x + i;
            if (xx < clip_x0 || xx >= clip_x1) continue;
            u16 c = src[i];
            if (!(c & 0x8000)) continue;
            u16 s = tint_px(FLIPPING() ? hue_px(c) : c), d = row[xx];
            u16 m = 0x8000 | mul31[s & 31][d & 31] | mul31[(s >> 5) & 31][(d >> 5) & 31] << 5 |
                    mul31[(s >> 10) & 31][(d >> 10) & 31] << 10;
            row[xx] = alpha >= 255 ? m : mix(d, m, alpha);
        }
    }
}

/* ── Strokes ─────────────────────────────────────────────────────────────── */

void stage_line(int x0, int y0, int x1, int y1, int width, u32 color)
{
    u16 p = px_of(color);
    int dx = x1 - x0, dy = y1 - y0;
    int adx = dx < 0 ? -dx : dx, ady = dy < 0 ? -dy : dy;
    int steps = adx > ady ? adx : ady;
    if (steps < 1) steps = 1;
    int off = width / 2;
    for (int i = 0; i <= steps; i++) {
        int x = x0 + dx * i / steps - off, y = y0 + dy * i / steps - off;
        if (width == 1) {
            if (x >= clip_x0 && x < clip_x1 && y >= clip_y0 && y < clip_y1) canvas[y * STAGE_W + x] = p;
        } else {
            int w = width, h = width, cx = x, cy = y;
            if (clip_rect(&cx, &cy, &w, &h))
                for (int j = 0; j < h; j++)
                    for (int k = 0; k < w; k++)
                        canvas[(cy + j) * STAGE_W + cx + k] = p;
        }
    }
}
