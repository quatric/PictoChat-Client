#pragma once
/* pict.chat's sound effects, played by the ARM7's sound hardware (16 kHz mono, loaded from NitroFS on first use) */
enum {
    SND_START_APP,
    SND_JOIN_ROOM,
    SND_LEAVE_ROOM,
    SND_KEY_DOWN,
    SND_KEY_UP,
    SND_DROP_LETTER,
    SND_SEND,
    SND_BIG_PEN,
    SND_SMALL_PEN,
    SND_CLEAR,
    SND_DRAW,
    SND_DRAW_DOWN,
    SND_ERASER,
    SND_ERROR,
    SND_PEN,
    SND_PLAYER_JOIN,
    SND_PLAYER_LEAVE,
    SND_RECEIVE,
    SND_RETRIEVE,
    SND_SCROLL,
    SND_COUNT
};
void sound_init(void);
void sound_play(int id);
void sound_volume(int volume); /* 0..127 */
