#pragma once
/* Sound effects: not on the DS client yet. The calls are here so the code shared with the 3DS client builds. */
enum {
    SND_START_APP, SND_JOIN_ROOM, SND_LEAVE_ROOM, SND_KEY_DOWN, SND_KEY_UP, SND_DROP_LETTER, SND_SEND,
    SND_BIG_PEN, SND_SMALL_PEN, SND_CLEAR, SND_DRAW, SND_DRAW_DOWN, SND_ERASER, SND_ERROR, SND_PEN,
    SND_PLAYER_JOIN, SND_PLAYER_LEAVE, SND_RECEIVE, SND_RETRIEVE, SND_SCROLL,
    SND_COUNT
};
static inline void sound_play(int id) { (void)id; }
