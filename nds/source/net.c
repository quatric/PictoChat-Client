/* Network layer for the Nintendo DS / DSi: DSWiFi (lwIP) sockets with Mbed TLS on top. It follows
 * 3ds/source/net.c, using Mbed TLS's own socket helpers (net_sockets.h) the way BlocksDS's
 * examples/dswifi/get_website_ssl does, so there is no platform socket code of our own. */
#define MBEDTLS_ALLOW_PRIVATE_ACCESS /* to read the handshake state for tracing */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <mbedtls/net_sockets.h>
#include <mbedtls/ssl.h>
#include <mbedtls/entropy.h>
#include <mbedtls/ctr_drbg.h>
#include <mbedtls/x509_crt.h>
#include <dswifi9.h>
#include <nds.h>
#include "net.h"
#include "certs.h"
#include "version.h"

#define TIMEOUT_MS 25000

static int net_ready;
static int tls_ready;
static mbedtls_entropy_context entropy;
static mbedtls_ctr_drbg_context drbg;
static mbedtls_x509_crt cas;
static mbedtls_ssl_config conf;
#ifdef NET_TRACE
static int trace_verify(void *p, mbedtls_x509_crt *crt, int depth, uint32_t *flags);
#endif

/* The proof of concept exists to find out where time goes, so count vblanks (1/59.8 s of console time, which in
 * an emulator is not wall-clock time) and print every handshake step as it starts. */
static volatile unsigned vblanks;
static void on_vblank(void)
{
    vblanks++;
}
unsigned net_frames(void)
{
    return vblanks;
}

int net_start(char *ip, size_t ip_len)
{
    if (!net_ready) {
        irqSet(IRQ_VBLANK, on_vblank);
        irqEnable(IRQ_VBLANK);
        /* Connects with the access point saved in the firmware. WIFI_ATTEMPT_DSI_MODE uses the DSi driver
         * (WPA2) when the app runs in DSi mode, and falls back to DS mode (WEP or open) otherwise. */
        if (!Wifi_InitDefault(WFC_CONNECT | WIFI_ATTEMPT_DSI_MODE)) return -1;
        net_ready = 1;
    }
    if (ip && ip_len) ip[0] = 0;
    return 0;
}

void net_stop(void)
{
    if (!net_ready) return;
    Wifi_DisconnectAP();
    Wifi_DisableWifi();
    net_ready = 0;
}

static int tls_init(char *err, size_t err_len)
{
    if (tls_ready) return 0;
    mbedtls_entropy_init(&entropy);
    mbedtls_ctr_drbg_init(&drbg);
    mbedtls_x509_crt_init(&cas);
    mbedtls_ssl_config_init(&conf);

    char personal[48];
    snprintf(personal, sizeof personal, "PictoChat-NDS %lld", (long long)time(NULL));
    int ret =
        mbedtls_ctr_drbg_seed(&drbg, mbedtls_entropy_func, &entropy, (const unsigned char *)personal, strlen(personal));
    if (!ret) ret = mbedtls_x509_crt_parse(&cas, (const unsigned char *)PICTOCHAT_CA_PEM, sizeof PICTOCHAT_CA_PEM);
    if (ret < 0) {
        snprintf(err, err_len, "Could not start secure connections (%d).", ret);
        return -1;
    }
    mbedtls_ssl_config_defaults(&conf, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT);
    mbedtls_ssl_conf_authmode(&conf, MBEDTLS_SSL_VERIFY_REQUIRED);
    mbedtls_ssl_conf_ca_chain(&conf, &cas, NULL);
#ifdef NET_TRACE
    mbedtls_ssl_conf_verify(&conf, trace_verify, NULL);
#endif
    mbedtls_ssl_conf_rng(&conf, mbedtls_ctr_drbg_random, &drbg);
    mbedtls_ssl_conf_read_timeout(&conf, TIMEOUT_MS);
    tls_ready = 1;
    return 0;
}

struct net_conn {
    mbedtls_net_context net;
    int open;
    int tls;
    mbedtls_ssl_context ssl;
    char info[96];
};
typedef struct net_conn conn_t;

static int parse_url(const char *url, int *tls, char *host, size_t host_len, int *port, const char **path)
{
    const char *p;
    if (!strncmp(url, "https://", 8)) {
        *tls = 1;
        *port = 443;
        p = url + 8;
    } else if (!strncmp(url, "http://", 7)) {
        *tls = 0;
        *port = 80;
        p = url + 7;
    } else if (!strncmp(url, "wss://", 6)) {
        *tls = 1;
        *port = 443;
        p = url + 6;
    } else if (!strncmp(url, "ws://", 5)) {
        *tls = 0;
        *port = 80;
        p = url + 5;
    } else
        return -1;
    const char *end = p + strcspn(p, ":/");
    if ((size_t)(end - p) >= host_len || end == p) return -1;
    memcpy(host, p, end - p);
    host[end - p] = 0;
    if (*end == ':') {
        *port = atoi(end + 1);
        end += strcspn(end, "/");
    }
    *path = *end ? end : "/";
    return 0;
}

#ifdef NET_TRACE
/* Called once per certificate in the server's chain, after its signature was checked. */
static int trace_verify(void *p, mbedtls_x509_crt *crt, int depth, uint32_t *flags)
{
    (void)p;
    (void)crt;
    printf("  cert %d flags %x @%u\n", depth, (unsigned)*flags, vblanks);
    return 0;
}
#endif

/* Socket calls with optional tracing (build with -DNET_TRACE_IO), to see which one the handshake is in. */
static int trace_send(void *ctx, const unsigned char *buf, size_t len)
{
#ifdef NET_TRACE_IO
    printf("  tx %u..", (unsigned)len);
#endif
    int r = mbedtls_net_send(ctx, buf, len);
#ifdef NET_TRACE_IO
    printf("%d @%u\n", r, vblanks);
#endif
    return r;
}

static int trace_recv_timeout(void *ctx, unsigned char *buf, size_t len, uint32_t timeout)
{
#ifdef NET_TRACE_IO
    printf("  rx %u..", (unsigned)len);
#endif
    int r = mbedtls_net_recv_timeout(ctx, buf, len, timeout);
#ifdef NET_TRACE_IO
    printf("%d @%u\n", r, vblanks);
#endif
    return r;
}

/* Resolve, connect and (for https/wss) finish the TLS handshake. */
static int conn_open(conn_t *c, int tls, const char *host, int port, char *err, size_t err_len)
{
    memset(c, 0, sizeof *c);
    c->tls = tls;
    mbedtls_net_init(&c->net);
    if (!net_ready) {
        snprintf(err, err_len, "The console is not connected to the Internet.");
        return -1;
    }
    if (tls && tls_init(err, err_len) < 0) return -1;

    char port_str[8];
    snprintf(port_str, sizeof port_str, "%d", port);
    int ret = mbedtls_net_connect(&c->net, host, port_str, MBEDTLS_NET_PROTO_TCP);
    if (ret != 0) {
        snprintf(err, err_len, "Could not connect to %s (%d).", host, ret);
        return -1;
    }
    c->open = 1;

    if (tls) {
        mbedtls_ssl_init(&c->ssl);
        if ((ret = mbedtls_ssl_setup(&c->ssl, &conf)) || (ret = mbedtls_ssl_set_hostname(&c->ssl, host))) {
            snprintf(err, err_len, "Could not start a secure connection (%d).", ret);
            goto fail;
        }
        mbedtls_ssl_set_bio(&c->ssl, &c->net, trace_send, NULL, trace_recv_timeout);
        /* States: 1 ClientHello, 2 ServerHello, 3 Certificate, 4 ServerKeyExchange, 6 ServerHelloDone,
         * 8 ClientKeyExchange, 11 ClientFinished, 13 ServerFinished, 16 done. */
        int shown = -1;
        while (c->ssl.MBEDTLS_PRIVATE(state) != MBEDTLS_SSL_HANDSHAKE_OVER) {
            int st = c->ssl.MBEDTLS_PRIVATE(state);
            if (st != shown) {
#ifdef NET_TRACE
                printf("  hs %d @%u\n", st, vblanks);
#endif
                shown = st;
            }
            ret = mbedtls_ssl_handshake_step(&c->ssl);
            if (ret == 0) continue;
            if (ret == MBEDTLS_ERR_SSL_WANT_READ || ret == MBEDTLS_ERR_SSL_WANT_WRITE) continue;
            if (ret == MBEDTLS_ERR_X509_CERT_VERIFY_FAILED)
                snprintf(err, err_len,
                         "The server's certificate could not be verified (is the console's clock right?).");
            else
                snprintf(err, err_len, "The secure connection failed (-0x%04X).", (unsigned)-ret);
            goto fail;
        }
        snprintf(c->info, sizeof c->info, "%s %s", mbedtls_ssl_get_version(&c->ssl),
                 mbedtls_ssl_get_ciphersuite(&c->ssl));
    } else {
        snprintf(c->info, sizeof c->info, "plain");
    }
    return 0;

fail:
    mbedtls_ssl_free(&c->ssl);
    mbedtls_net_free(&c->net);
    c->open = 0;
    return -1;
}

net_conn *net_conn_open(const char *url, char *host_out, size_t host_len, const char **path, char *err, size_t err_len)
{
    int tls, port;
    if (parse_url(url, &tls, host_out, host_len, &port, path) < 0) {
        snprintf(err, err_len, "The chat server address is not valid.");
        return NULL;
    }
    conn_t *c = malloc(sizeof *c);
    if (!c) return NULL;
    if (conn_open(c, tls, host_out, port, err, err_len) < 0) {
        free(c);
        return NULL;
    }
    return c;
}

int net_conn_write(net_conn *c, const void *data, size_t len)
{
    const unsigned char *p = data;
    while (len) {
        int ret = c->tls ? mbedtls_ssl_write(&c->ssl, p, len) : mbedtls_net_send(&c->net, p, len);
        if (ret == MBEDTLS_ERR_SSL_WANT_READ || ret == MBEDTLS_ERR_SSL_WANT_WRITE) continue;
        if (ret <= 0) return -1;
        p += ret;
        len -= ret;
    }
    return 0;
}

int net_conn_read(net_conn *c, void *buf, size_t len)
{
    for (;;) {
        int ret =
            c->tls ? mbedtls_ssl_read(&c->ssl, buf, len) : mbedtls_net_recv_timeout(&c->net, buf, len, TIMEOUT_MS);
        if (ret == MBEDTLS_ERR_SSL_WANT_READ || ret == MBEDTLS_ERR_SSL_WANT_WRITE) continue;
        if (ret == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY || ret == 0) return 0;
        return ret;
    }
}

int net_conn_wait(net_conn *c, int timeout_ms)
{
    if (c->tls && mbedtls_ssl_get_bytes_avail(&c->ssl) > 0) return 1;
    int ret = mbedtls_net_poll(&c->net, MBEDTLS_NET_POLL_READ, timeout_ms);
    if (ret < 0) return ret;
    return ret & MBEDTLS_NET_POLL_READ ? 1 : 0;
}

void net_conn_close(net_conn *c)
{
    if (!c) return;
    if (c->open) {
        if (c->tls) {
            mbedtls_ssl_close_notify(&c->ssl);
            mbedtls_ssl_free(&c->ssl);
        }
        mbedtls_net_free(&c->net);
    }
    free(c);
}

const char *net_conn_info(net_conn *c)
{
    return c->info;
}

/* ── HTTP ────────────────────────────────────────────────────────────────── */

void http_response_free(http_response *res)
{
    free(res->body);
    res->body = NULL;
}

static void http_fail(http_response *res, const char *text)
{
    snprintf(res->error, sizeof res->error, "%s", text);
    res->status = 0;
}

/* The body of a "Transfer-Encoding: chunked" answer, in place. Returns -1 when it is cut off. */
static int dechunk(char *data, size_t len, size_t *out_len)
{
    size_t r = 0, w = 0;
    for (;;) {
        char *end;
        unsigned long n = strtoul(data + r, &end, 16);
        if (end == data + r) return -1;
        char *line = strstr(end, "\r\n");
        if (!line || (size_t)(line + 2 - data) > len) return -1;
        r = line + 2 - data;
        if (n == 0) break;
        if (n > len - r || len - r - n < 2) return -1; /* this way round, so a huge size can't wrap */
        memmove(data + w, data + r, n);
        w += n;
        r += n + 2;
    }
    data[w] = 0;
    *out_len = w;
    return 0;
}

/* 1 when the header value up to the line end says "close" */
static int has_close(const char *v)
{
    const char *end = strstr(v, "\r\n");
    size_t n = end ? (size_t)(end - v) : strlen(v);
    for (size_t i = 0; i + 5 <= n; i++)
        if (!strncasecmp(v + i, "close", 5)) return 1;
    return 0;
}

static int http_read(net_conn *c, http_response *res, int *close_after)
{
    size_t cap = 4096, len = 0, head_end = 0;
    char *buf = malloc(cap + 1);
    if (!buf) return -1;
    long content_len = -1;
    int chunked = 0;
    *close_after = 0;
    for (;;) {
        if (len == cap) {
            if (cap >= 64 * 1024) break; /* the DS has no room for more; PictoCard's answers are tiny */
            char *grown = realloc(buf, cap * 2 + 1);
            if (!grown) break;
            buf = grown;
            cap *= 2;
        }
        int r = net_conn_read(c, buf + len, cap - len);
        if (r <= 0) {
            if (!head_end || (content_len >= 0 && len - head_end < (size_t)content_len) || chunked) {
                if (r == 0 && head_end && content_len < 0 && !chunked) {
                    *close_after = 1; /* no length: the body runs until the server closes */
                    break;
                }
                free(buf);
                http_fail(res, r < 0 ? "The server took too long to answer." : "The server hung up.");
                return -1;
            }
            break;
        }
        len += r;
        buf[len] = 0;
        if (!head_end) {
            char *sep = strstr(buf, "\r\n\r\n");
            if (!sep) continue;
            head_end = sep + 4 - buf;
            if (strncmp(buf, "HTTP/1.", 7)) {
                free(buf);
                http_fail(res, "The server sent an unexpected answer.");
                return -1;
            }
            res->status = atoi(buf + 9);
            for (char *line = strstr(buf, "\r\n"); line && line < sep + 2; line = strstr(line + 2, "\r\n")) {
                if (!strncasecmp(line + 2, "Content-Length:", 15))
                    content_len = atol(line + 17);
                else if (!strncasecmp(line + 2, "Transfer-Encoding:", 18) && strstr(line + 20, "chunked"))
                    chunked = 1;
                else if (!strncasecmp(line + 2, "Connection:", 11) && has_close(line + 13))
                    *close_after = 1;
            }
            if (res->status == 204 || res->status == 304) content_len = 0;
        }
        if (content_len >= 0 && len - head_end >= (size_t)content_len) break;
        if (chunked && len >= 5 && !strcmp(buf + len - 5, "0\r\n\r\n")) break;
        if (len >= cap - 1 && cap >= 64 * 1024) break;
    }
    buf[len] = 0;
    size_t body_len = len - head_end;
    memmove(buf, buf + head_end, body_len + 1);
    if (chunked && dechunk(buf, body_len, &body_len) < 0) {
        free(buf);
        http_fail(res, "The server's answer was cut off.");
        return -1;
    }
    if (content_len >= 0 && body_len > (size_t)content_len) body_len = content_len, buf[body_len] = 0;
    res->body = buf;
    res->len = body_len;
    return 0;
}

int http_request(net_conn **conn, const char *method, const char *url, const char *content_type, const char *body,
                 size_t body_len, http_response *res)
{
    memset(res, 0, sizeof *res);
    char host[128];
    const char *path;
    for (int attempt = 0; attempt < 2; attempt++) {
        int fresh = !*conn;
        if (!*conn) {
            *conn = net_conn_open(url, host, sizeof host, &path, res->error, sizeof res->error);
            if (!*conn) {
                if (!res->error[0]) http_fail(res, "Could not connect.");
                return -1;
            }
        } else {
            int tls, port;
            if (parse_url(url, &tls, host, sizeof host, &port, &path) < 0) {
                http_fail(res, "The server address is not valid.");
                return -1;
            }
        }
        char head[512];
        int n = snprintf(head, sizeof head,
                         "%s %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: PictoChatNDS/" APP_VERSION
                         "\r\nAccept: application/json\r\nConnection: keep-alive\r\n",
                         method, path, host);
        if (body && (size_t)n < sizeof head)
            n += snprintf(head + n, sizeof head - n, "Content-Type: %s\r\nContent-Length: %u\r\n",
                          content_type ? content_type : "application/json", (unsigned)body_len);
        if ((size_t)n < sizeof head) n += snprintf(head + n, sizeof head - n, "\r\n");
        if ((size_t)n >= sizeof head) {
            http_fail(res, "The request header is too long.");
            return -1;
        }
        int sent = net_conn_write(*conn, head, n) == 0 && (!body || net_conn_write(*conn, body, body_len) == 0);
        int close_after = 0;
        if (sent && http_read(*conn, res, &close_after) == 0) {
            if (close_after) {
                net_conn_close(*conn);
                *conn = NULL;
            }
            return 0;
        }
        /* A connection the server had closed in the meantime: open a new one and ask again */
        net_conn_close(*conn);
        *conn = NULL;
        if (fresh) break;
        res->error[0] = 0;
    }
    if (!res->error[0]) http_fail(res, "The connection was lost.");
    return -1;
}
