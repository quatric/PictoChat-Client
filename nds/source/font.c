#include <string.h>
#include "font.h"
#include "gfx.h"
#include "fontdata.h"

#define DS_BASELINE 9

u32 utf8_next(const char **sp)
{
    const unsigned char *s = (const unsigned char *)*sp;
    u32 c = *s++;
    if (c < 0x80) {
        /* one byte */
    } else if ((c & 0xE0) == 0xC0 && (s[0] & 0xC0) == 0x80) {
        c = (c & 0x1F) << 6 | (s[0] & 0x3F);
        s += 1;
    } else if ((c & 0xF0) == 0xE0 && (s[0] & 0xC0) == 0x80 && (s[1] & 0xC0) == 0x80) {
        c = (c & 0x0F) << 12 | (s[0] & 0x3F) << 6 | (s[1] & 0x3F);
        s += 2;
    } else if ((c & 0xF8) == 0xF0 && (s[0] & 0xC0) == 0x80 && (s[1] & 0xC0) == 0x80 && (s[2] & 0xC0) == 0x80) {
        c = (c & 0x07) << 18 | (s[0] & 0x3F) << 12 | (s[1] & 0x3F) << 6 | (s[2] & 0x3F);
        s += 3;
    } else {
        c = 0xFFFD;
    }
    *sp = (const char *)s;
    return c;
}

int utf8_prev(const char *s, int pos)
{
    if (pos <= 0) return 0;
    pos--;
    while (pos > 0 && ((unsigned char)s[pos] & 0xC0) == 0x80)
        pos--;
    return pos;
}

int utf8_encode(u32 cp, char *out)
{
    if (cp < 0x80) {
        out[0] = cp;
        return 1;
    }
    if (cp < 0x800) {
        out[0] = 0xC0 | cp >> 6;
        out[1] = 0x80 | (cp & 0x3F);
        return 2;
    }
    if (cp < 0x10000) {
        out[0] = 0xE0 | cp >> 12;
        out[1] = 0x80 | ((cp >> 6) & 0x3F);
        out[2] = 0x80 | (cp & 0x3F);
        return 3;
    }
    out[0] = 0xF0 | cp >> 18;
    out[1] = 0x80 | ((cp >> 12) & 0x3F);
    out[2] = 0x80 | ((cp >> 6) & 0x3F);
    out[3] = 0x80 | (cp & 0x3F);
    return 4;
}

static const ds_glyph_t *glyph(u32 cp)
{
    int lo = 0, hi = DS_GLYPH_COUNT - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (DS_GLYPHS[mid].cp == cp) return &DS_GLYPHS[mid];
        if (DS_GLYPHS[mid].cp < cp)
            lo = mid + 1;
        else
            hi = mid - 1;
    }
    return NULL;
}

/* The glyph for cp, or the "?" one when the font has none */
static const ds_glyph_t *glyph_or_fallback(u32 cp)
{
    const ds_glyph_t *g = glyph(cp);
    return g ? g : glyph('?');
}

int ds_text_n(int x, int y, u32 color, const char *s, int bytes)
{
    const char *end = s + bytes;
    int base = y + DS_BASELINE;
    while (s < end && *s) {
        const ds_glyph_t *g = glyph_or_fallback(utf8_next(&s));
        if (!g) continue;
        if (g->w) gfx_glyph(x + g->x, base + g->y, DS_ROWS + g->first, g->w, g->h, color);
        x += g->adv;
    }
    return x;
}

int ds_text(int x, int y, u32 color, const char *s)
{
    return ds_text_n(x, y, color, s, strlen(s));
}

int ds_width_n(const char *s, int bytes)
{
    const char *end = s + bytes;
    int w = 0;
    while (s < end && *s) {
        const ds_glyph_t *g = glyph_or_fallback(utf8_next(&s));
        if (g) w += g->adv;
    }
    return w;
}

int ds_width(const char *s)
{
    return ds_width_n(s, strlen(s));
}

int text_wrap(const char *s, int max_w, int *starts, int *lens, int max_lines)
{
    int n = 0, len = strlen(s), pos = 0;
    while (pos < len && n < max_lines) {
        int start = pos, w = 0, last_space = -1, p = pos;
        while (p < len) {
            const char *q = s + p;
            u32 cp = utf8_next(&q);
            const ds_glyph_t *g = glyph_or_fallback(cp);
            int cw = g ? g->adv : 0;
            if (cp == '\n') break;
            if (w + cw > max_w && p > start) break;
            if (cp == ' ') last_space = p;
            w += cw;
            p = q - s;
        }
        int line_end = p;
        if (p < len && s[p] != '\n' && last_space > start) line_end = last_space;
        starts[n] = start;
        lens[n] = line_end - start;
        n++;
        pos = line_end;
        if (pos < len && (s[pos] == ' ' || s[pos] == '\n')) pos++;
    }
    return n;
}
