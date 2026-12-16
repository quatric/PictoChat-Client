#pragma once
#include <nds.h>

typedef struct {
    char name[16];
    u32 color;          /* 0: none yet, one is picked at random */
    char chat[128];     /* the PictoChat Online WebSocket */
    char site[128];     /* the Origin the chat server expects */
    char pair[128];     /* captcha pairing (pictocard.net) */
    int captcha;        /* 0 for self-hosted servers without a captcha */
    int volume;         /* 0..100 */
    int dark;           /* pict.chat's dark mode */
} settings_t;

extern settings_t settings;
int settings_load(void);  /* from fat:/PictoChat/settings.txt, same format as the 3DS client; 0 without a card */
void settings_save(void); /* does nothing without a card */
