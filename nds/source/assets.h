#pragma once
#include <stddef.h>
#include "gfx.h"

/* PictoChat Online's own pictures (from github.com/ayunami2000/ayunpictojava), converted by
 * tools/convert_assets.py into the ROM's NitroFS. They are read from there the first time they are drawn, and
 * the ones not drawn for a while are dropped again, because the DS has only 4 MB of RAM. */

enum {
    IMG_BACKGROUND,
    IMG_BOTTOM_SCREEN,
    IMG_INTRO_BG,
    IMG_LOGO,
    IMG_DRAWUI,
    IMG_CHOOSE,
    IMG_CHOOSE_MASK,
    IMG_BOX_BG1,
    IMG_BOX_BG2,
    IMG_BOX_BG3,
    IMG_BOX_BG4,
    IMG_BOX_BG5,
    IMG_BOX_LINES1,
    IMG_BOX_LINES2,
    IMG_BOX_LINES3,
    IMG_BOX_LINES4,
    IMG_BOX_LINES5,
    IMG_BOX_OUTLINE1,
    IMG_BOX_OUTLINE2,
    IMG_BOX_OUTLINE3,
    IMG_BOX_OUTLINE4,
    IMG_BOX_OUTLINE5,
    IMG_BOX_LINES,
    IMG_OPENING_MESSAGE,
    IMG_ENTER_A,
    IMG_ENTER_B,
    IMG_ENTER_C,
    IMG_ENTER_D,
    IMG_ENTER_E,
    IMG_LEAVE_A,
    IMG_LEAVE_B,
    IMG_LEAVE_C,
    IMG_LEAVE_D,
    IMG_LEAVE_E,
    IMG_LETTER_A,
    IMG_LETTER_B,
    IMG_LETTER_C,
    IMG_LETTER_D,
    IMG_LETTER_E,
    IMG_ROOM_A,
    IMG_ROOM_B,
    IMG_ROOM_C,
    IMG_ROOM_D,
    IMG_ROOM_E,
    IMG_SCROLL,
    IMG_SHIFT,
    IMG_CAPS,
    IMG_ACCENTS,
    IMG_SYMBOLS,
    IMG_JAPANESE,
    IMG_JAPANESE2,
    IMG_EMOJIS,
    IMG_CONNECTION,
    IMG_CONNECTION_BAD,
    IMG_CONNECTION_CLOSED,
    IMG_COUNT
};

/* Mount the ROM's NitroFS. Returns 0, or -1 when the pictures are missing. */
int assets_init(void);
/* The picture, loaded on first use (NULL when it can't be). Call once a frame per picture drawn: pictures
 * not asked for in the last few frames are the ones dropped when memory runs short. */
image_t *assets_get(int id);
/* Call once per frame: advances the clock that decides which pictures are old */
void assets_tick(void);
