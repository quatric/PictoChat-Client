/* The Wii's WD (DS wireless driver) done in software on Linux, over a Wi-Fi
 * adapter in monitor mode that can inject frames. A DS talks plain 802.11b
 * at 2 Mbit/s (GBATEK, "DS Wifi"):
 *   beacons with a Nintendo tag (DDh, OUI 00:09:BF) announce the room;
 *   a DS authenticates and associates, and gets its AID (1..15);
 *   the parent sends MP CMD frames to 03:09:BF:00:00:00 (FC 0228h) naming the
 *   children to poll, each polled child answers in its time slot to the
 *   parent (FC 0118h, or 0158h with nothing to say, DA 03:09:BF:00:00:10),
 *   and the parent closes with a CMD ACK to 03:09:BF:00:00:03 (FC 0218h)
 *   listing the children that didn't answer.
 * The DS hardware sends the ACK microseconds after the replies; from user
 * space it goes out a little later, which the DS tolerates as a late ACK.
 * Unicast frames to us (authentication, association) need the adapter to
 * acknowledge them itself: use an "active" monitor interface (mac80211's
 * "flags active", e.g. mt76 and ath9k adapters), which acks frames sent to
 * its own MAC, the room's BSSID. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <time.h>
#include <unistd.h>
#include <poll.h>
#include <pthread.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <arpa/inet.h>
#include <net/if.h>
#include <linux/if_packet.h>
#include <linux/if_ether.h>
#include <linux/if_arp.h>
#include <linux/wireless.h>
#include "wd.h"
#include "settings.h"

#define MAX_AID           15
#define NOTE_QUEUE        32
#define FRAME_QUEUE       8
#define FRAME_MAX         0x2000
#define REPLY_MAX         0x200
#define MP_MAX            0x400

/* radiotap */
#define RT_SHORT_PREAMBLE 0x02
#define RT_FCS_AT_END     0x10
#define RT_BAD_FCS        0x40
#define RT_TX_NOACK       0x0008

static const u8 BROADCAST[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
static const u8 MP_CMD[6] = {0x03, 0x09, 0xBF, 0x00, 0x00, 0x00};
static const u8 MP_ACK[6] = {0x03, 0x09, 0xBF, 0x00, 0x00, 0x03};
static const u8 MP_REPLY[6] = {0x03, 0x09, 0xBF, 0x00, 0x00, 0x10};

static int sock = -1;
static char ifname[IFNAMSIZ];
static u8 own[6];
static volatile int is_open, link_up;
static pthread_t rx_thread;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cond = PTHREAD_COND_INITIALIZER; /* any change below */
static WD_Config config;
static u8 game_info[0x18];
static u16 seqno;
static u64 start_time;

static struct {
    int used;
    u8 mac[6];
    u64 last; /* when it last answered or joined */
} kids[MAX_AID + 1];

typedef struct {
    s32 type;
    u8 mac[6];
    u16 aid;
} note_t;
static note_t notes[NOTE_QUEUE];
static int note_rd, note_wr;

static u8 frames[FRAME_QUEUE][FRAME_MAX];
static int frame_len[FRAME_QUEUE];
static int frame_rd, frame_wr;

/* the MP exchange in progress */
static u16 polling, replied;
static int nrec;
static u16 rec_aid[MAX_AID], rec_len[MAX_AID];
static u8 rec_body[MAX_AID][REPLY_MAX];

static inline void put16(u8 *p, u16 v)
{
    p[0] = v;
    p[1] = v >> 8;
}
static inline void put16be(u8 *p, u16 v)
{
    p[0] = v >> 8;
    p[1] = v;
}
static inline u32 le32(const u8 *p)
{
    return p[0] | p[1] << 8 | p[2] << 16 | (u32)p[3] << 24;
}

const char *wd_error(int code)
{
    switch (code) {
    case -1:
        return "No DS adapter is set up. Add ds_iface=<monitor interface> to settings.txt.";
    case -2:
        return "PictoChat needs permission to use the DS adapter (run it with sudo, or setcap cap_net_raw,cap_net_admin+ep).";
    case -4:
        return "The DS adapter named in settings.txt was not found.";
    case -5:
        return "The DS adapter is not in monitor mode.";
    case -6:
        return "The DS adapter is down and could not be brought up.";
    default:
        return "The DS adapter could not be opened.";
    }
}

/* ── Sending ─────────────────────────────────────────────────────────────── */

static void tx(const u8 *frame, size_t len, int mp)
{
    u8 buf[12 + 24 + 4 + MP_MAX];
    if (sock < 0 || len > sizeof buf - 12) return;
    /* radiotap: flags, rate (2 Mbit/s), TX flags */
    static const u8 rt[12] = {0, 0, 12, 0, 0x06, 0x80, 0, 0, 0, 4, 0, 0};
    memcpy(buf, rt, sizeof rt);
    buf[8] = mp ? RT_SHORT_PREAMBLE : 0;
    put16(buf + 10, mp ? RT_TX_NOACK : 0); /* unicast replies are retried until acked */
    memcpy(buf + 12, frame, len);
    if (send(sock, buf, 12 + len, 0) < 0 && errno != ENOBUFS) fprintf(stderr, "DS adapter: send failed (%d)\n", errno);
}

/* The 24 byte header; returns its length */
static int header(u8 *f, u8 fc0, u8 fc1, u16 duration, const u8 *a1, const u8 *a2, const u8 *a3)
{
    f[0] = fc0;
    f[1] = fc1;
    put16(f + 2, duration);
    memcpy(f + 4, a1, 6);
    memcpy(f + 10, a2, 6);
    memcpy(f + 16, a3, 6);
    put16(f + 22, (seqno++ & 0xFFF) << 4);
    return 24;
}

static void send_beacon(void)
{
    u8 f[128];
    int n = header(f, 0x80, 0x00, 0, BROADCAST, own, own);
    u64 ts = gettime() - start_time;
    for (int i = 0; i < 8; i++)
        f[n++] = ts >> (8 * i);
    put16(f + n, config.mpParent.beaconPeriod);
    put16(f + n + 2, 0x0021); /* ESS, short preamble */
    n += 4;
    static const u8 rates[] = {0x01, 0x02, 0x82, 0x84};
    memcpy(f + n, rates, sizeof rates);
    n += sizeof rates;
    f[n++] = 0x03;
    f[n++] = 1;
    f[n++] = (u8)config.mpParent.channel;
    static const u8 tim[] = {0x05, 0x05, 0x00, 0x02, 0x00, 0x00, 0x00};
    memcpy(f + n, tim, sizeof tim);
    n += sizeof tim;
    /* Nintendo tag: OUI, stepping offset 000Ah, LCD sync, then the game info */
    static const u8 tag[] = {0xDD, 8 + sizeof game_info, 0x00, 0x09, 0xBF, 0x00, 0x0A, 0x00, 0x00, 0x00};
    memcpy(f + n, tag, sizeof tag);
    n += sizeof tag;
    pthread_mutex_lock(&lock);
    memcpy(f + n, game_info, sizeof game_info);
    pthread_mutex_unlock(&lock);
    n += sizeof game_info;
    tx(f, n, 1);
}

static void send_deauth(const u8 *mac)
{
    u8 f[26];
    int n = header(f, 0xC0, 0x00, 0, mac, own, own);
    put16(f + n, 1); /* unspecified */
    tx(f, n + 2, 0);
}

/* ── Children ────────────────────────────────────────────────────────────── */

static void note(s32 type, const u8 *mac, u16 aid) /* lock held */
{
    if (note_wr - note_rd >= NOTE_QUEUE) return;
    note_t *n = &notes[note_wr++ % NOTE_QUEUE];
    n->type = type;
    memcpy(n->mac, mac, 6);
    n->aid = aid;
    pthread_cond_broadcast(&cond);
}

static int find_aid(const u8 *mac) /* lock held */
{
    for (int i = 1; i <= MAX_AID; i++)
        if (kids[i].used && !memcmp(kids[i].mac, mac, 6)) return i;
    return 0;
}

static void on_auth(const u8 *mac)
{
    u8 f[30];
    int n = header(f, 0xB0, 0x00, 0, mac, own, own);
    put16(f + n, 0);     /* open system */
    put16(f + n + 2, 2); /* transaction 2 */
    put16(f + n + 4, 0); /* success */
    tx(f, n + 6, 0);
}

static void on_assoc(const u8 *mac)
{
    pthread_mutex_lock(&lock);
    int aid = find_aid(mac);
    int max = config.mpParent.maxNodes && config.mpParent.maxNodes < MAX_AID ? config.mpParent.maxNodes : MAX_AID;
    for (int i = 1; !aid && i <= max; i++)
        if (!kids[i].used) aid = i;
    if (aid) {
        kids[aid].used = 1;
        memcpy(kids[aid].mac, mac, 6);
        kids[aid].last = gettime();
        note(0, mac, aid); /* again on a rejoin: the room starts that DS over */
    }
    pthread_mutex_unlock(&lock);

    u8 f[40];
    int n = header(f, 0x10, 0x00, 0, mac, own, own);
    put16(f + n, 0x0021);
    put16(f + n + 2, aid ? 0 : 17); /* 17: too many stations */
    put16(f + n + 4, aid | 0xC000);
    n += 6;
    static const u8 rates[] = {0x01, 0x02, 0x82, 0x84};
    memcpy(f + n, rates, sizeof rates);
    tx(f, n + sizeof rates, 0);
}

static void on_leave(const u8 *mac)
{
    pthread_mutex_lock(&lock);
    int aid = find_aid(mac);
    if (aid) {
        kids[aid].used = 0;
        note(1, mac, aid);
    }
    pthread_mutex_unlock(&lock);
}

static void on_reply(const u8 *mac, const u8 *body, int len)
{
    pthread_mutex_lock(&lock);
    int aid = find_aid(mac);
    if (aid) {
        u16 bit = 1 << aid;
        kids[aid].last = gettime();
        if ((polling & bit) && !(replied & bit)) {
            replied |= bit;
            if (len > 0 && nrec < MAX_AID) {
                if (len > REPLY_MAX) len = REPLY_MAX;
                rec_aid[nrec] = aid;
                rec_len[nrec] = len;
                memcpy(rec_body[nrec], body, len);
                nrec++;
            }
            pthread_cond_broadcast(&cond);
        }
    }
    pthread_mutex_unlock(&lock);
}

static void on_frame(const u8 *f, int len)
{
    int type = (f[0] >> 2) & 3, sub = f[0] >> 4;
    const u8 *a1 = f + 4, *a2 = f + 10, *a3 = f + 16;
    if (!memcmp(a2, own, 6) || memcmp(a1, own, 6)) return; /* ours, or not to us */
    if (type == 0) {
        if (sub == 0xB)
            on_auth(a2);
        else if (sub == 0x0)
            on_assoc(a2);
        else if (sub == 0xA || sub == 0xC)
            on_leave(a2); /* disassociation, deauthentication */
    } else if (type == 2 && (f[1] & 3) == 1 && !memcmp(a3, MP_REPLY, 6)) {
        on_reply(a2, f + 24, len - 24);
    }
}

static void *rx_main(void *arg)
{
    static u8 buf[4096];
    while (is_open) {
        struct pollfd p = {.fd = sock, .events = POLLIN, .revents = 0};
        if (poll(&p, 1, 100) <= 0) continue;
        ssize_t n = recv(sock, buf, sizeof buf, 0);
        if (n < 8) continue;
        int rt_len = buf[2] | buf[3] << 8;
        if (rt_len < 8 || rt_len >= n) continue;
        /* radiotap: skip extra presence words, then TSFT (aligned to 8) to the flags */
        u32 present = le32(buf + 4);
        int off = 8;
        for (u32 p = present; (p & 0x80000000u) && off + 4 <= rt_len; off += 4)
            p = le32(buf + off);
        int flags = 0;
        if (present & 1) off = ((off + 7) & ~7) + 8;
        if ((present & 2) && off < rt_len) flags = buf[off];
        if (flags & RT_BAD_FCS) continue;
        int len = (int)n - rt_len - ((flags & RT_FCS_AT_END) ? 4 : 0);
        if (len >= 24) on_frame(buf + rt_len, len);
    }
    return arg;
}

/* ── The WD calls ────────────────────────────────────────────────────────── */

int WD_Init(int mode)
{
    (void)mode;
    if (!settings.ds_iface[0]) return -1;
    snprintf(ifname, sizeof ifname, "%s", settings.ds_iface);
    sock = socket(AF_PACKET, SOCK_RAW, htons(ETH_P_ALL));
    if (sock < 0) return errno == EPERM || errno == EACCES ? -2 : -3;
    struct ifreq ifr;
    memset(&ifr, 0, sizeof ifr);
    snprintf(ifr.ifr_name, sizeof ifr.ifr_name, "%s", ifname);
    int err = 0;
    if (ioctl(sock, SIOCGIFINDEX, &ifr) < 0) err = -4;
    int index = ifr.ifr_ifindex;
    if (!err && (ioctl(sock, SIOCGIFHWADDR, &ifr) < 0 || ifr.ifr_hwaddr.sa_family != ARPHRD_IEEE80211_RADIOTAP))
        err = -5;
    if (!err) memcpy(own, ifr.ifr_hwaddr.sa_data, 6);
    if (!err && ioctl(sock, SIOCGIFFLAGS, &ifr) == 0 && !(ifr.ifr_flags & IFF_UP)) {
        ifr.ifr_flags |= IFF_UP;
        if (ioctl(sock, SIOCSIFFLAGS, &ifr) < 0) err = -6;
    }
    struct sockaddr_ll sll;
    memset(&sll, 0, sizeof sll);
    sll.sll_family = AF_PACKET;
    sll.sll_protocol = htons(ETH_P_ALL);
    sll.sll_ifindex = index;
    if (!err && bind(sock, (struct sockaddr *)&sll, sizeof sll) < 0) err = -3;
    if (err) {
        close(sock);
        sock = -1;
        return err;
    }
    memset(kids, 0, sizeof kids);
    note_rd = note_wr = frame_rd = frame_wr = 0;
    polling = replied = 0;
    start_time = gettime();
    config.mpParent.beaconPeriod = 200;
    config.mpParent.connectionTimeout = 4;
    is_open = 1;
    if (pthread_create(&rx_thread, NULL, rx_main, NULL)) {
        is_open = 0;
        close(sock);
        sock = -1;
        return -3;
    }
    return 0;
}

int WD_Deinit(void)
{
    if (!is_open) return 0;
    pthread_mutex_lock(&lock);
    for (int i = 1; i <= MAX_AID; i++)
        if (kids[i].used) send_deauth(kids[i].mac);
    is_open = link_up = 0;
    pthread_cond_broadcast(&cond);
    pthread_mutex_unlock(&lock);
    pthread_join(rx_thread, NULL);
    close(sock);
    sock = -1;
    return 0;
}

int WD_GetInfo(WDInfo *info)
{
    memcpy(info->MAC, own, 6);
    return 0;
}

int WD_SetConfig(WD_Config *conf, u64 mask)
{
    (void)mask;
    config = *conf;
    /* through wireless extensions, which cfg80211 still takes; iw otherwise */
    struct iwreq w;
    memset(&w, 0, sizeof w);
    snprintf(w.ifr_name, sizeof w.ifr_name, "%s", ifname);
    w.u.freq.m = conf->mpParent.channel;
    w.u.freq.flags = IW_FREQ_FIXED;
    if (ioctl(sock, SIOCSIWFREQ, &w) < 0) {
        char ch_str[16];
        snprintf(ch_str, sizeof ch_str, "%d", conf->mpParent.channel);
        pid_t pid = fork();
        int status = -1;
        if (pid == 0) {
            char *argv[] = {"iw", "dev", ifname, "set", "channel", ch_str, NULL};
            execvp("iw", argv);
            _exit(127);
        }
        if (pid < 0 || waitpid(pid, &status, 0) < 0 || !WIFEXITED(status) || WEXITSTATUS(status) != 0) {
            fprintf(stderr, "DS adapter: could not switch to channel %d\n", conf->mpParent.channel);
            return -1;
        }
    }
    return 0;
}

int WD_ChangeBeacon(u32 vtsf, u8 *data, u32 size)
{
    (void)vtsf;
    /* ds_room.c's ds_beacon holds the Wii's (big endian) view of each field */
    static const u8 sizes[] = {4, 4, 2, 2, 4, 2, 2, 1, 1, 2};
    u8 out[sizeof game_info];
    u32 off = 0;
    for (size_t i = 0; i < sizeof sizes && off + sizes[i] <= size; off += sizes[i++]) {
        u32 v = 0;
        if (sizes[i] == 4) {
            u32 x;
            memcpy(&x, data + off, 4);
            v = x;
        } else if (sizes[i] == 2) {
            u16 x;
            memcpy(&x, data + off, 2);
            v = x;
        } else
            v = data[off];
        for (int b = 0; b < sizes[i]; b++)
            out[off + b] = v >> (8 * (sizes[i] - 1 - b));
    }
    pthread_mutex_lock(&lock);
    memcpy(game_info, out, off);
    /* ds_room.c calls this every beacon period: also the time to drop silent DSes */
    u64 now = gettime(),
        limit = (u64)(config.mpParent.connectionTimeout ? config.mpParent.connectionTimeout : 4) * 1000000;
    for (int i = 1; i <= MAX_AID; i++)
        if (kids[i].used && now - kids[i].last > limit) {
            kids[i].used = 0;
            send_deauth(kids[i].mac);
            note(1, kids[i].mac, i);
        }
    pthread_mutex_unlock(&lock);
    if (link_up) send_beacon();
    return 0;
}

int WD_ChangeVTSF(u16 vtsf)
{
    (void)vtsf;
    return 0;
}

int WD_SetLinkState(u32 state)
{
    link_up = state && is_open;
    if (link_up) send_beacon();
    return 0;
}

int WD_GetLinkState(void)
{
    return link_up;
}

int WD_MpSendFrame(u8 *data, u32 size, u8 *conf, u32 conf_size)
{
    if (!is_open || size > MP_MAX || conf_size < 10) return -1;
    u16 slot = conf[6] << 8 | conf[7], poll_bits = (conf[8] << 8 | conf[9]) & 0xFFFE;
    if (slot > REPLY_MAX) slot = REPLY_MAX;
    int children = __builtin_popcount(poll_bits);
    /* GBATEK's timing at 2 Mbit/s: 4 us a byte plus the preamble */
    u16 reply_us = 0x60 + (slot + 30) * 4 + 0x10;
    u16 all_us = 0xF0 + (reply_us + 10) * children;

    u8 f[24 + 4 + MP_MAX];
    int n = header(f, 0x28, 0x02, all_us, MP_CMD, own, own);
    put16(f + n, reply_us);
    put16(f + n + 2, poll_bits);
    n += 4;
    memcpy(f + n, data, size);
    if (size >= 2) { /* the WM header comes as a big endian u16, like Wii WD takes it */
        u8 t = f[n];
        f[n] = f[n + 1];
        f[n + 1] = t;
    }
    n += size;

    pthread_mutex_lock(&lock);
    polling = poll_bits;
    replied = 0;
    nrec = 0;
    pthread_mutex_unlock(&lock);
    tx(f, n, 1);
    if (!poll_bits) return 0;

    /* the replies, with room for a scheduler or two */
    struct timespec until;
    clock_gettime(CLOCK_REALTIME, &until);
    long wait_ns = (long)(n * 4 + 96 + all_us + 3000) * 1000;
    until.tv_nsec += wait_ns;
    while (until.tv_nsec >= 1000000000L) {
        until.tv_nsec -= 1000000000L;
        until.tv_sec++;
    }
    pthread_mutex_lock(&lock);
    while (is_open && (replied & poll_bits) != poll_bits)
        if (pthread_cond_timedwait(&cond, &lock, &until) == ETIMEDOUT) break;
    u16 missing = poll_bits & ~replied;
    polling = 0;
    /* what WD hands over: missing bitmap, ?, count, stride (all big endian),
     * then one record per reply: length at 0xA, AID at 0xE, body from 0x12 */
    if (frame_wr - frame_rd < FRAME_QUEUE) {
        u8 *b = frames[frame_wr % FRAME_QUEUE];
        int stride = slot + 10, count = 0;
        memset(b, 0, FRAME_MAX);
        put16be(b, missing);
        for (int k = 0; k < nrec && k * stride + 0x12 + slot <= FRAME_MAX; k++, count++) {
            u8 *r = b + k * stride;
            put16be(r + 0xA, rec_len[k]);
            put16be(r + 0xE, rec_aid[k]);
            memcpy(r + 0x12, rec_body[k], rec_len[k] < slot ? rec_len[k] : slot);
        }
        put16be(b + 4, count);
        put16be(b + 6, stride);
        frame_len[frame_wr % FRAME_QUEUE] = count ? (count - 1) * stride + 0x12 + slot : 0xA;
        frame_wr++;
        pthread_cond_broadcast(&cond);
    }
    pthread_mutex_unlock(&lock);

    u8 ack[28];
    n = header(ack, 0x18, 0x02, 0, MP_ACK, own, own); /* its sequence number is the CMD's + 1 */
    put16(ack + n, 0);
    put16(ack + n + 2, missing);
    tx(ack, n + 4, 1);
    return 0;
}

int WD_ReceiveFrame(u8 *data, u32 size)
{
    pthread_mutex_lock(&lock);
    while (is_open && frame_rd == frame_wr)
        pthread_cond_wait(&cond, &lock);
    int len = -1;
    if (is_open) {
        len = frame_len[frame_rd % FRAME_QUEUE];
        if ((u32)len > size) len = size;
        memcpy(data, frames[frame_rd % FRAME_QUEUE], len);
        frame_rd++;
    }
    pthread_mutex_unlock(&lock);
    return len;
}

int WD_RecvNotification(u8 *data, u32 size)
{
    if (size < 0x10) return -1;
    pthread_mutex_lock(&lock);
    while (is_open && note_rd == note_wr)
        pthread_cond_wait(&cond, &lock);
    int ret = -1;
    if (is_open) {
        note_t *n = &notes[note_rd++ % NOTE_QUEUE];
        memcpy(data, &n->type, 4);
        memcpy(data + 8, n->mac, 6);
        put16be(data + 0xE, n->aid);
        ret = 0;
    }
    pthread_mutex_unlock(&lock);
    return ret;
}
