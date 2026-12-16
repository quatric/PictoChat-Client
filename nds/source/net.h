#pragma once
#include <stddef.h>

/* The same connection API as the 3DS and Wii clients (3ds/source/net.h). */

/* Start Wi-Fi with the connection saved in the firmware (WFC settings) and wait for it. In DSi mode this also
 * allows WPA and WPA2 networks. Returns 0 on success; safe to call again. ip is left empty for now. */
int net_start(char *ip, size_t ip_len);
void net_stop(void);
/* Vblanks counted since net_start(): console time, 59.8 per second. */
unsigned net_frames(void);

typedef struct {
    int status;            /* HTTP status, or 0 when the request failed */
    char *body;            /* NUL-terminated, malloc'd */
    size_t len;
    char error[192];       /* why it failed, for the user */
} http_response;

/* A persistent connection to http(s):// or ws(s):// URLs, for the WebSocket client.
 * host_out receives the host name and *path points into url. */
typedef struct net_conn net_conn;
net_conn *net_conn_open(const char *url, char *host_out, size_t host_len, const char **path, char *err, size_t err_len);
int net_conn_write(net_conn *c, const void *data, size_t len);  /* 0, or -1 when the connection broke */
int net_conn_read(net_conn *c, void *buf, size_t len);          /* bytes, 0 when closed, <0 on errors */
int net_conn_wait(net_conn *c, int timeout_ms);                 /* 1 when there is something to read */
void net_conn_close(net_conn *c);
/* "TLSv1.2 TLS-ECDHE-ECDSA-WITH-AES-128-GCM-SHA256", or "plain" for ws:// and http://. Valid until the connection closes. */
const char *net_conn_info(net_conn *c);

/* GET or POST to http:// or https:// URLs, on a connection that stays open for the next call: *conn is the
 * connection to use (NULL to open one) and is left open for more requests, or NULL when the server hung up.
 * A secure connection costs seconds on the DS, so anything that asks more than once should do it this way.
 * Close it with net_conn_close(). */
int http_request(net_conn **conn, const char *method, const char *url, const char *content_type, const char *body,
                 size_t body_len, http_response *res);
void http_response_free(http_response *res);
