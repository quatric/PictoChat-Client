#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <filesystem.h>
#include "assets.h"

static const char *const FILES[IMG_COUNT] = {
    "background",
    "bottom_screen",
    "intro_bg",
    "logo",
    "drawui",
    "choose",
    "choose_mask",
    "box_bg1",
    "box_bg2",
    "box_bg3",
    "box_bg4",
    "box_bg5",
    "box_lines1",
    "box_lines2",
    "box_lines3",
    "box_lines4",
    "box_lines5",
    "box_outline1",
    "box_outline2",
    "box_outline3",
    "box_outline4",
    "box_outline5",
    "box_lines",
    "opening_message",
    "enter_room_a",
    "enter_room_b",
    "enter_room_c",
    "enter_room_d",
    "enter_room_e",
    "leave_room_a",
    "leave_room_b",
    "leave_room_c",
    "leave_room_d",
    "leave_room_e",
    "letter_room_a",
    "letter_room_b",
    "letter_room_c",
    "letter_room_d",
    "letter_room_e",
    "room_a",
    "room_b",
    "room_c",
    "room_d",
    "room_e",
    "scroll",
    "shift",
    "caps",
    "accents",
    "symbols",
    "japanese",
    "japanese2",
    "emojis",
    "connection",
    "connection_bad",
    "connection_closed",
};

/* Pictures stay in memory up to this much, then the ones not drawn recently go. */
#define BUDGET (900 * 1024)

static image_t *imgs[IMG_COUNT];
static unsigned last_used[IMG_COUNT];
static unsigned clock_ticks = 1;
static size_t loaded_bytes;
static int ready;

int assets_init(void)
{
    ready = nitroFSInit(NULL);
    return ready ? 0 : -1;
}

void assets_tick(void)
{
    clock_ticks++;
}

static void drop(int id)
{
    if (!imgs[id]) return;
    loaded_bytes -= imgs[id]->bytes;
    free(imgs[id]->row_kind);
    free(imgs[id]->px);
    free(imgs[id]);
    imgs[id] = NULL;
}

/* Frees the least recently drawn picture that was not drawn this frame; 0 when there is none */
static int drop_oldest(void)
{
    int best = -1;
    for (int i = 0; i < IMG_COUNT; i++)
        if (imgs[i] && last_used[i] != clock_ticks && (best < 0 || last_used[i] < last_used[best])) best = i;
    if (best < 0) return 0;
    drop(best);
    return 1;
}

static image_t *load(int id)
{
    char path[64];
    snprintf(path, sizeof path, "nitro:/img/%s.bin", FILES[id]);
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    unsigned short hdr[2];
    if (fread(hdr, 2, 2, f) != 2) {
        fclose(f);
        return NULL;
    }
    size_t bytes = (size_t)hdr[0] * hdr[1] * 2;
    while (loaded_bytes + bytes > BUDGET && drop_oldest()) {
    }
    image_t *im = calloc(1, sizeof *im);
    u16 *px = im ? malloc(bytes) : NULL;
    while (!px && drop_oldest())
        px = malloc(bytes);
    if (!px || fread(px, 1, bytes, f) != bytes) {
        free(px);
        free(im);
        fclose(f);
        return NULL;
    }
    fclose(f);
    im->w = hdr[0];
    im->h = hdr[1];
    im->px = px;
    im->bytes = bytes;
    loaded_bytes += bytes;
    return im;
}

image_t *assets_get(int id)
{
    if (id < 0 || id >= IMG_COUNT || !ready) return NULL;
    if (!imgs[id]) imgs[id] = load(id);
    last_used[id] = clock_ticks;
    return imgs[id];
}
