#pragma once

/* A WebSocket client (RFC 6455) for ws:// and wss:// URLs. The DS has no threads to spare, so ws_open() waits
 * for the connection (several seconds for TLS) and everything after that is polled from the frame loop. */

typedef enum { WS_IDLE, WS_CONNECTING, WS_OPEN, WS_CLOSED } ws_state_t;

void ws_open(const char *url, const char *origin);   /* blocks until open or failed */
void ws_close(void);
ws_state_t ws_state(void);
const char *ws_error(void);       /* why the connection closed, for the user */
void ws_poll(void);               /* once per frame: read what arrived */
int ws_send(const char *text);    /* send a text frame; -1 when not open */
char *ws_recv(void);              /* next text message (malloc'd), or NULL */
