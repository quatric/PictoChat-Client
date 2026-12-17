/* PictoChat for Nintendo DS / DSi: a proof of concept for the network path.
 * It joins Wi-Fi, opens a TLS connection to PictoChat Online (wss://pict.chat/), upgrades it to a WebSocket,
 * reads the first message and prints what happened on the screens, including how long the TLS handshake took.
 * That is the part of the port with the most unknowns (CPU time, RAM, certificate and clock handling). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <nds.h>
#include "net.h"
#include "version.h"

static PrintConsole topScreen, bottomScreen;

__attribute__((noreturn)) static void wait_start(void)
{
    printf("\nPress START to exit\n");
    for (;;) {
        scanKeys();
        if (keysDown() & KEY_START) exit(0);
        swiWaitForVBlank();
    }
}

__attribute__((noreturn)) static void fail(const char *what, const char *why)
{
    printf("\n%s failed:\n%s\n", what, why && *why ? why : "(no details)");
    wait_start();
}

static void base64(const unsigned char *in, int n, char *out)
{
    static const char t[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    int o = 0;
    for (int i = 0; i < n; i += 3) {
        unsigned v = in[i] << 16 | (i + 1 < n ? in[i + 1] << 8 : 0) | (i + 2 < n ? in[i + 2] : 0);
        out[o++] = t[v >> 18 & 63];
        out[o++] = t[v >> 12 & 63];
        out[o++] = i + 1 < n ? t[v >> 6 & 63] : '=';
        out[o++] = i + 2 < n ? t[v & 63] : '=';
    }
    out[o] = 0;
}

/* Read until the buffer holds a full HTTP header. Returns the header's length, or -1. *total is how many bytes
 * were read in all: anything past the header already belongs to the first WebSocket frame. */
static int read_header(net_conn *c, unsigned char *buf, int cap, int *total)
{
    int len = 0;
    while (len < cap - 1) {
        if (net_conn_wait(c, 15000) <= 0) return -1;
        int r = net_conn_read(c, buf + len, cap - 1 - len);
        if (r <= 0) return -1;
        len += r;
        buf[len] = 0;
        char *end = strstr((char *)buf, "\r\n\r\n");
        if (end) {
            *total = len;
            return (int)(end - (char *)buf) + 4;
        }
    }
    return -1;
}

int main(void)
{
    defaultExceptionHandler();
    videoSetMode(MODE_0_2D);
    videoSetModeSub(MODE_0_2D);
    vramSetBankA(VRAM_A_MAIN_BG);
    vramSetBankC(VRAM_C_SUB_BG);
    consoleInit(&topScreen, 3, BgType_Text4bpp, BgSize_T_256x256, 31, 0, true, true);
    consoleInit(&bottomScreen, 3, BgType_Text4bpp, BgSize_T_256x256, 31, 0, false, true);
    consoleSelect(&topScreen);

    printf("PictoChat NDS " APP_VERSION " (proof of concept)\n");
    printf("%s mode\n\n", isDSiMode() ? "DSi" : "DS");

    printf("Wi-Fi...\n");
    if (net_start(NULL, 0) < 0)
        fail("Wi-Fi", "Could not connect with the saved settings.\nIn DS mode only WEP or open networks work.");
    printf("  connected\n\n");

    char host[64], err[160] = "";
    const char *path = "/";
    printf("TLS to %s\n", DEFAULT_CHAT);
    unsigned f0 = net_frames();
    net_conn *c = net_conn_open(DEFAULT_CHAT, host, sizeof host, &path, err, sizeof err);
    unsigned frames = net_frames() - f0;
    if (!c) fail("Secure connection", err);
    unsigned tenths = frames * 100 / 598; /* 59.8 frames per second */
    printf("  %s\n  took %u frames (%u.%u s)\n\n", net_conn_info(c), frames, tenths / 10, tenths % 10);

    unsigned char key_raw[16], buf[1024];
    char key[32], req[512];
    for (int i = 0; i < 16; i++)
        key_raw[i] = rand() & 255;
    base64(key_raw, 16, key);
    int n = snprintf(req, sizeof req,
                     "GET %s HTTP/1.1\r\nHost: %s\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
                     "Sec-WebSocket-Key: %s\r\nSec-WebSocket-Version: 13\r\nOrigin: %s\r\n"
                     "User-Agent: PictoChatNDS/" APP_VERSION "\r\n\r\n",
                     path, host, key, DEFAULT_SITE);

    printf("WebSocket upgrade...\n");
    if (net_conn_write(c, req, n) < 0) fail("WebSocket upgrade", "The connection broke while sending.");
    int total = 0;
    int hl = read_header(c, buf, sizeof buf, &total);
    if (hl < 0) fail("WebSocket upgrade", "No answer from the server.");
    int is_101 = !strncmp((char *)buf, "HTTP/1.1 101", 12);
    char *eol = strstr((char *)buf, "\r\n");
    if (eol) *eol = 0;
    printf("  %s\n", (char *)buf);
    if (!is_101) fail("WebSocket upgrade", "The server did not switch protocols.");

    /* The first frame: start with whatever came in after the header, then read more if it is incomplete. */
    unsigned char frame[1030];
    int fl = total - hl;
    if (fl > 0)
        memcpy(frame, buf + hl, fl < (int)sizeof frame - 1 ? fl : (int)sizeof frame - 1);
    else
        fl = 0;
    if (fl < 2 && net_conn_wait(c, 10000) > 0) {
        int r = net_conn_read(c, frame + fl, sizeof frame - 1 - fl);
        if (r > 0) fl += r;
    }

    consoleSelect(&bottomScreen);
    printf("First message from the server:\n\n");
    if (fl >= 2 && (frame[0] & 0x0F) == 1) {
        int plen = frame[1] & 0x7F, off = 2;
        if (plen == 126 && fl >= 4) {
            plen = frame[2] << 8 | frame[3];
            off = 4;
        }
        int avail = fl - off < plen ? fl - off : plen;
        if (avail > 0) {
            frame[off + avail] = 0;
            printf("%.200s%s\n", (char *)frame + off, avail > 200 ? "..." : "");
        }
    } else if (fl >= 2) {
        printf("(frame opcode %d, %d bytes)\n", frame[0] & 0x0F, fl);
    } else {
        printf("(none yet: the server waits for the client to speak first)\n");
    }

    /* A masked close frame with status 1000. */
    unsigned char close_frame[8] = {0x88, 0x82, 0x12, 0x34, 0x56, 0x78, 0x03 ^ 0x12, 0xE8 ^ 0x34};
    net_conn_write(c, close_frame, sizeof close_frame);
    net_conn_close(c);
    net_stop();

    consoleSelect(&topScreen);
    printf("\nDone. TLS and WebSocket work.\n");
    wait_start();
    return 0;
}
