#undef NDEBUG /* the asserts hold calls with side effects, so they must stay in Release builds */
/* Checks wd_linux.c's frames against the layouts ds_room.c / ds_awc.c and a DS
 * expect, with send() captured instead of going to a Wi-Fi adapter. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <sys/types.h>

static unsigned char sent[8][512];
static size_t sent_len[8];
static int nsent;
static void (*on_send)(void);
static ssize_t fake_send(int fd, const void *buf, size_t len, int flags);
#define send fake_send
#include "../source/wd_linux.c"
#undef send

settings_t settings;

static ssize_t fake_send(int fd, const void *buf, size_t len, int flags)
{
    (void)fd;
    (void)flags;
    memcpy(sent[nsent % 8], buf, len < 512 ? len : 512);
    sent_len[nsent++ % 8] = len;
    if (on_send) on_send();
    return (ssize_t)len;
}

static const u8 DS_MAC[6] = {0x00, 0x09, 0xBF, 0x11, 0x22, 0x33};

/* a DS's frame to us, as the adapter hands it over (radiotap stripped) */
static void ds_frame(u8 fc0, u8 fc1, const u8 *a3, const u8 *body, int body_len)
{
    u8 f[256] = {fc0, fc1};
    memcpy(f + 4, own, 6);
    memcpy(f + 10, DS_MAC, 6);
    memcpy(f + 16, a3, 6);
    memcpy(f + 24, body, body_len);
    on_frame(f, 24 + body_len);
}

static void reply_now(void)
{
    static const u8 reply[] = {0x04, 0x1E, 1, 2, 3, 4, 5, 6, 7, 8}; /* 4 halfwords, port 14 */
    on_send = NULL;
    ds_frame(0x18, 0x01, MP_REPLY, reply, sizeof reply);
}

int main(void)
{
    static const u8 parent[6] = {0x02, 0xAA, 0xBB, 0xCC, 0xDD, 0xEE};
    memcpy(own, parent, 6);
    sock = 99;
    is_open = 1;
    config.mpParent.channel = 7;
    config.mpParent.beaconPeriod = 200;
    config.mpParent.connectionTimeout = 4;

    /* beacon: the game info from ds_room.c's struct, in the DS's byte order */
    struct {
        u32 header, id;
        u16 timer, unk0;
        u32 id_2;
        u16 status, random_id;
        u8 room, users;
        u16 unk1;
    } b = {0x01000108, 0, 0x1234, 0x0801, 0xc000c000, 0x4823, 0xBEEF, 2, 1, 0x0400};
    link_up = 1;
    WD_ChangeBeacon(0, (u8 *)&b, sizeof b);
    const u8 *bf = sent[(nsent - 1) % 8] + 12;
    size_t blen = sent_len[(nsent - 1) % 8] - 12;
    assert(bf[0] == 0x80 && !memcmp(bf + 10, parent, 6));
    const u8 *tag = memchr(bf + 36, 0xDD, blen - 36);
    assert(tag && tag[1] == 0x20);
    static const u8 want[] = {0x00, 0x09, 0xBF, 0x00, 0x0A, 0x00, 0x00, 0x00, 0x01, 0x00, 0x01, 0x08, 0, 0, 0,    0,
                              0x12, 0x34, 0x08, 0x01, 0xC0, 0x00, 0xC0, 0x00, 0x48, 0x23, 0xBE, 0xEF, 2, 1, 0x04, 0x00};
    assert(!memcmp(tag + 2, want, sizeof want));
    assert(tag + 2 + sizeof want == bf + blen);

    /* a DS joins: authentication, then association gives it AID 1 */
    static const u8 auth[] = {0, 0, 1, 0, 0, 0};
    ds_frame(0xB0, 0x00, parent, auth, sizeof auth);
    const u8 *af = sent[(nsent - 1) % 8] + 12;
    assert(af[0] == 0xB0 && !memcmp(af + 4, DS_MAC, 6) && af[26] == 2 && af[28] == 0);
    static const u8 assoc[] = {0x21, 0x00, 0x01, 0x00};
    ds_frame(0x00, 0x00, parent, assoc, sizeof assoc);
    af = sent[(nsent - 1) % 8] + 12;
    assert(af[0] == 0x10 && af[26] == 0 && af[28] == 1 && af[29] == 0xC0);
    u8 note_buf[0x94];
    assert(WD_RecvNotification(note_buf, sizeof note_buf) == 0);
    s32 type;
    memcpy(&type, note_buf, 4);
    assert(type == 0 && !memcmp(note_buf + 8, DS_MAC, 6) && note_buf[0xE] == 0 && note_buf[0xF] == 1);

    /* an MP frame polling AID 1, which answers as soon as it goes out */
    u8 data[] = {0x1E, 0x02, 0xAA, 0xBB, 0x01, 0x00, 0x02, 0x00}; /* port 14, 2 halfwords, seq, bitmap */
    u8 conf[0x10] = {0};
    conf[7] = 0xC8;
    conf[9] = 0x02;
    int before = nsent;
    on_send = reply_now;
    assert(WD_MpSendFrame(data, sizeof data, conf, sizeof conf) == 0);
    assert(nsent == before + 2); /* the CMD and its ACK */
    const u8 *cmd = sent[before % 8] + 12;
    assert(cmd[0] == 0x28 && cmd[1] == 0x02 && !memcmp(cmd + 4, MP_CMD, 6));
    assert(cmd[26] == 0x02 && cmd[27] == 0x00); /* poll bitmap */
    assert(cmd[28] == 0x02 && cmd[29] == 0x1E); /* WM header, now little endian */
    assert(!memcmp(cmd + 30, data + 2, sizeof data - 2));
    const u8 *ack = sent[(before + 1) % 8] + 12;
    assert(ack[0] == 0x18 && ack[1] == 0x02 && !memcmp(ack + 4, MP_ACK, 6) && ack[26] == 0 && ack[27] == 0);
    assert(((ack[22] | ack[23] << 8) >> 4) == ((cmd[22] | cmd[23] << 8) >> 4) + 1);

    /* what ds_awc.c's awc_on_frame gets: nobody missing, one record for AID 1 */
    u8 rx[FRAME_MAX];
    int len = WD_ReceiveFrame(rx, sizeof rx);
    assert(len >= 0x14 && rx[0] == 0 && rx[1] == 0 && rx[5] == 1 && rx[0xE] == 0 && rx[0xF] == 1);
    assert(rx[0x12] == 0x04 && (rx[0x13] & 0xF) == 14 && rx[0x14] == 1);

    /* a DS that leaves */
    ds_frame(0xC0, 0x00, parent, (const u8 *)"\x03\x00", 2);
    assert(WD_RecvNotification(note_buf, sizeof note_buf) == 0);
    memcpy(&type, note_buf, 4);
    assert(type == 1 && note_buf[0xF] == 1);

    puts("wd_test: ok");
    return 0;
}
