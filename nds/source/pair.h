#pragma once

/* Captcha pairing with PictoCard: the console gets a code to type in on a phone or computer, where the captcha
 * is solved, and then collects the token that lets it into pict.chat. The network work is done a step at a
 * time from pair_tick(), once a frame; a step that has to open a secure connection takes several seconds. */
typedef enum { PAIR_IDLE, PAIR_REQUESTING, PAIR_WAITING, PAIR_DONE, PAIR_FAILED } pair_state_t;

void pair_start(const char *server);
void pair_tick(void);
void pair_cancel(void);
pair_state_t pair_state(void);
const char *pair_code(void);
const char *pair_url(void);     /* what the QR code points at */
const char *pair_token(void);
const char *pair_error(void);
