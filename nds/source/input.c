#include "input.h"

#define REPEAT_DELAY 22 /* frames before a held direction repeats */
#define REPEAT_RATE  5

static u32 prev_dirs;
static int dir_frames;

void input_poll(input_t *in)
{
    scanKeys();
    u32 down = keysDown(), held = keysHeld();
    /* Directions: a new press fires at once, then repeats while held. */
    u32 dirs = held & BTN_DIRS;
    u32 fresh = (dirs & ~prev_dirs) | (down & BTN_DIRS);
    if (dirs && dirs == prev_dirs)
        dir_frames++;
    else
        dir_frames = 0;
    if (dir_frames >= REPEAT_DELAY && (dir_frames - REPEAT_DELAY) % REPEAT_RATE == 0) fresh |= dirs;
    prev_dirs = dirs;
    in->down = (down & ~BTN_DIRS) | fresh;
    in->held = held;
    in->touch = (held & KEY_TOUCH) != 0;
    if (in->touch) {
        touchPosition t;
        touchRead(&t);
        in->tx = t.px;
        in->ty = t.py;
    }
}
