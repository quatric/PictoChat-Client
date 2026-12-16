#pragma once
#include <nds.h>

/* The DS buttons (libnds KEY_* bits), with the directions repeating while held. The touch screen is the stylus. */
#define BTN_UP     KEY_UP
#define BTN_DOWN   KEY_DOWN
#define BTN_LEFT   KEY_LEFT
#define BTN_RIGHT  KEY_RIGHT
#define BTN_A      KEY_A
#define BTN_B      KEY_B
#define BTN_X      KEY_X
#define BTN_Y      KEY_Y
#define BTN_L      KEY_L
#define BTN_R      KEY_R
#define BTN_START  KEY_START
#define BTN_SELECT KEY_SELECT
#define BTN_DIRS   (BTN_UP | BTN_DOWN | BTN_LEFT | BTN_RIGHT)

typedef struct {
    u32 down;     /* pressed this frame (directions include auto-repeat) */
    u32 held;
    int touch;    /* the stylus is on the touch screen */
    int tx, ty;   /* where, in touch screen pixels (256x192) */
} input_t;

void input_poll(input_t *in);
