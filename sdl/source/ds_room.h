#pragma once
#include "chat.h"

/* A local PictoChat room for Nintendo DS consoles: hosted over the DS
 * wireless protocol on a second Wi-Fi adapter in monitor mode (Linux, see
 * wd_linux.c), and talked to through the same events as PictoChat Online. */

/* room 0..3 (A..D); color_index is the DS colour 0..15. 0, or -1 with
 * the reason in *why. */
int ds_room_start(int room, const char *name, int color_index, char *why, int why_len);
void ds_room_stop(void);
int ds_room_active(void);
int ds_room_used(void);

int ds_room_poll(chat_event *ev);   /* like chat_poll */
void ds_room_send(const pc_msg *msg);
