#pragma once
#include <nds.h>
#include <stddef.h>

/* pict.chat's NintendoDSBIOS font at 10 px, drawn from the bitmap table in fontdata.h. Strings are UTF-8;
 * y is the top of a 12 px line. */
int ds_text(int x, int y, u32 color, const char *s);
int ds_text_n(int x, int y, u32 color, const char *s, int bytes);
int ds_width(const char *s);
int ds_width_n(const char *s, int bytes);

/* Word-wrap into at most max_lines; starts[i]/lens[i] are byte ranges. Returns the number of lines. */
int text_wrap(const char *s, int max_w, int *starts, int *lens, int max_lines);

u32 utf8_next(const char **s);
int utf8_prev(const char *s, int pos);
int utf8_encode(u32 cp, char *out);
