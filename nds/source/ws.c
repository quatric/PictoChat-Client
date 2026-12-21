#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>
#include "ws.h"
#include "net.h"
#include "util.h"
#include "version.h"

#define MAX_MESSAGE (256 * 1024)

typedef struct msg {
    struct msg *next;
    size_t len;
    char data[];
} msg_t;

static net_conn *conn;
static ws_state_t state = WS_IDLE;
static char error[192];
static char url[256], origin[128];
static unsigned char *buf;
static size_t cap, len;
static char *frag; /* a fragmented message being put together */
static size_t frag_len;
static unsigned char frag_op;
static msg_t *in_head, *in_tail;

static void set_error(const char *text)
{
    if (!error[0]) snprintf(error, sizeof error, "%s", text);
}

static void push_in(const char *data, size_t n)
{
    msg_t *m = malloc(sizeof(msg_t) + n + 1);
    if (!m) return;
    m->next = NULL;
    m->len = n;
    memcpy(m->data, data, n);
    m->data[n] = 0;
    if (in_tail)
        in_tail->next = m;
    else
        in_head = m;
    in_tail = m;
}

/* Client frames are always masked. */
static int send_frame(unsigned char opcode, const char *data, size_t n)
{
    unsigned char head[14];
    size_t k = 0;
    head[k++] = 0x80 | opcode;
    if (n < 126) {
        head[k++] = 0x80 | n;
    } else if (n < 65536) {
        head[k++] = 0x80 | 126;
        head[k++] = n >> 8;
        head[k++] = n & 255;
    } else {
        head[k++] = 0x80 | 127;
        for (int i = 7; i >= 0; i--)
            head[k++] = i >= 4 ? 0 : (n >> (i * 8)) & 255;
    }
    unsigned char mask[4];
    for (int i = 0; i < 4; i++)
        mask[i] = rand() & 255;
    memcpy(head + k, mask, 4);
    k += 4;
    /* one write for the header and the first part of the payload keeps small messages in one TLS record */
    unsigned char chunk[1024];
    size_t first = n < sizeof chunk - 14 ? n : sizeof chunk - 14;
    memcpy(chunk, head, k);
    for (size_t i = 0; i < first; i++)
        chunk[k + i] = data[i] ^ mask[i & 3];
    if (net_conn_write(conn, chunk, k + first) < 0) return -1;
    for (size_t done = first; done < n;) {
        size_t m = n - done < sizeof chunk ? n - done : sizeof chunk;
        for (size_t i = 0; i < m; i++)
            chunk[i] = data[done + i] ^ mask[(done + i) & 3];
        if (net_conn_write(conn, chunk, m) < 0) return -1;
        done += m;
    }
    return 0;
}

static int handshake(const char *host, const char *path)
{
    unsigned char key_raw[16];
    for (int i = 0; i < 16; i++)
        key_raw[i] = rand() & 255;
    char *key = base64_encode(key_raw, 16);
    char req[768];
    int n = snprintf(req, sizeof req,
                     "GET %s HTTP/1.1\r\nHost: %s\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
                     "Sec-WebSocket-Key: %s\r\nSec-WebSocket-Version: 13\r\nOrigin: %s\r\n"
                     "User-Agent: PictoChatNDS/" APP_VERSION "\r\n\r\n",
                     path, host, key ? key : "", origin);
    free(key);
    if (net_conn_write(conn, req, n) < 0) {
        set_error("The connection was lost while joining.");
        return -1;
    }
    len = 0;
    for (;;) {
        if (len >= cap - 1) {
            set_error("The chat server sent an unexpected answer.");
            return -1;
        }
        int r = net_conn_read(conn, buf + len, cap - 1 - len);
        if (r <= 0) {
            set_error("The chat server closed the connection.");
            return -1;
        }
        len += r;
        buf[len] = 0;
        char *end = strstr((char *)buf, "\r\n\r\n");
        if (!end) continue;
        if (strncmp((char *)buf, "HTTP/1.1 101", 12) && strncmp((char *)buf, "HTTP/1.0 101", 12)) {
            snprintf(error, sizeof error, "The chat server refused the connection (HTTP %d).", atoi((char *)buf + 9));
            return -1;
        }
        size_t used = end + 4 - (char *)buf;
        memmove(buf, buf + used, len - used);
        len -= used;
        return 0;
    }
}

static void shutdown_conn(void)
{
    net_conn_close(conn);
    conn = NULL;
    free(frag);
    frag = NULL;
    frag_len = 0;
    state = WS_CLOSED;
}

/* Handle every complete frame in the buffer. Returns -1 when the connection is over. */
static int parse_frames(void)
{
    for (;;) {
        if (len < 2) return 0;
        unsigned char op = buf[0] & 0x0F;
        int fin = buf[0] & 0x80, masked = buf[1] & 0x80;
        size_t plen = buf[1] & 0x7F, hl = 2;
        if (plen == 126) {
            if (len < 4) return 0;
            plen = buf[2] << 8 | buf[3];
            hl = 4;
        } else if (plen == 127) {
            if (len < 10) return 0;
            plen = 0;
            for (int i = 2; i < 10; i++)
                plen = plen << 8 | buf[i];
            /* size_t is 32-bit: a length above 4 GiB would wrap to a small one */
            if (buf[2] | buf[3] | buf[4] | buf[5]) plen = MAX_MESSAGE + 1;
            hl = 10;
        }
        if (masked) hl += 4;
        if (plen > MAX_MESSAGE) {
            set_error("PictoChat sent a message that was too big for the DS.");
            return -1;
        }
        if (len < hl + plen) {
            if (hl + plen > cap) {
                unsigned char *grown = realloc(buf, hl + plen + 4096);
                if (!grown) return -1;
                buf = grown;
                cap = hl + plen + 4096;
            }
            return 0;
        }
        unsigned char *payload = buf + hl;
        if (masked)
            for (size_t i = 0; i < plen; i++)
                payload[i] ^= buf[hl - 4 + (i & 3)];
        if (op == 0x8) { /* close */
            if (plen >= 2) {
                int code = payload[0] << 8 | payload[1];
                if (code != 1000) snprintf(error, sizeof error, "PictoChat closed the connection (%d).", code);
            }
            send_frame(0x8, (const char *)payload, plen >= 2 ? 2 : 0);
            return -1;
        } else if (op == 0x9) { /* ping */
            send_frame(0xA, (const char *)payload, plen);
        } else if (op == 0x1 || op == 0x2 || op == 0x0) {
            if (op != 0) {
                free(frag);
                frag = NULL;
                frag_len = 0;
                frag_op = op;
            }
            if (frag_len + plen > MAX_MESSAGE) return -1;
            char *grown = realloc(frag, frag_len + plen + 1);
            if (!grown) return -1;
            frag = grown;
            memcpy(frag + frag_len, payload, plen);
            frag_len += plen;
            if (fin) {
                if (frag_op == 0x1) push_in(frag, frag_len);
                free(frag);
                frag = NULL;
                frag_len = 0;
            }
        }
        memmove(buf, buf + hl + plen, len - hl - plen);
        len -= hl + plen;
    }
}

void ws_open(const char *u, const char *o)
{
    ws_close();
    snprintf(url, sizeof url, "%s", u);
    snprintf(origin, sizeof origin, "%s", o);
    error[0] = 0;
    srand(time(NULL) ^ (unsigned)(uintptr_t)url);
    state = WS_CONNECTING;
    char host[128];
    const char *path;
    conn = net_conn_open(url, host, sizeof host, &path, error, sizeof error);
    if (!conn) {
        state = WS_CLOSED;
        return;
    }
    cap = 16 * 1024;
    len = 0;
    buf = malloc(cap);
    if (!buf || handshake(host, path) < 0) {
        shutdown_conn();
        return;
    }
    state = WS_OPEN;
}

void ws_close(void)
{
    if (conn) shutdown_conn();
    free(buf);
    buf = NULL;
    cap = len = 0;
    while (in_head) {
        msg_t *m = in_head;
        in_head = m->next;
        free(m);
    }
    in_tail = NULL;
    state = WS_IDLE;
}

ws_state_t ws_state(void)
{
    return state;
}
const char *ws_error(void)
{
    return error[0] ? error : "The connection to PictoChat closed.";
}

void ws_poll(void)
{
    if (state != WS_OPEN) return;
    if (parse_frames() < 0) {
        shutdown_conn();
        return;
    }
    /* a few reads per frame at most, so a flood of messages can't stall the screen */
    for (int i = 0; i < 6; i++) {
        int w = net_conn_wait(conn, 0);
        if (w < 0) {
            set_error("The connection to PictoChat was lost.");
            shutdown_conn();
            return;
        }
        if (w == 0) break;
        if (len == cap) {
            unsigned char *grown = realloc(buf, cap * 2);
            if (!grown) {
                shutdown_conn();
                return;
            }
            buf = grown;
            cap *= 2;
        }
        int r = net_conn_read(conn, buf + len, cap - len);
        if (r <= 0) {
            set_error(r == 0 ? "PictoChat closed the connection." : "The connection to PictoChat was lost.");
            shutdown_conn();
            return;
        }
        len += r;
        if (parse_frames() < 0) {
            shutdown_conn();
            return;
        }
    }
}

int ws_send(const char *text)
{
    if (state != WS_OPEN) return -1;
    if (send_frame(0x1, text, strlen(text)) < 0) {
        set_error("The connection to PictoChat was lost.");
        shutdown_conn();
        return -1;
    }
    return 0;
}

char *ws_recv(void)
{
    msg_t *m = in_head;
    if (!m) return NULL;
    in_head = m->next;
    if (!in_head) in_tail = NULL;
    char *text = malloc(m->len + 1);
    if (text) memcpy(text, m->data, m->len + 1);
    free(m);
    return text;
}
