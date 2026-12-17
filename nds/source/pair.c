#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pair.h"
#include "cJSON.h"
#include "net.h"

#define POLL_FRAMES 120 /* between asking whether the captcha is solved */

static net_conn *conn;
static pair_state_t state = PAIR_IDLE;
static char server[128], code[16], url[192], error[192];
static char *token;
static int wait_frames, failures;

static const char *json_error(const http_response *res, const char *fallback)
{
    static char msg[192];
    cJSON *o = res->body ? cJSON_Parse(res->body) : NULL;
    cJSON *e = cJSON_GetObjectItemCaseSensitive(o, "error");
    snprintf(msg, sizeof msg, "%s", cJSON_IsString(e) ? e->valuestring : res->error[0] ? res->error : fallback);
    cJSON_Delete(o);
    return msg;
}

static void fail(const char *text)
{
    snprintf(error, sizeof error, "%s", text);
    state = PAIR_FAILED;
    net_conn_close(conn);
    conn = NULL;
}

void pair_start(const char *srv)
{
    pair_cancel();
    snprintf(server, sizeof server, "%s", srv);
    code[0] = url[0] = error[0] = 0;
    free(token);
    token = NULL;
    failures = 0;
    wait_frames = 3; /* let the screen show "Getting a code" before the connection blocks it */
    state = PAIR_REQUESTING;
}

void pair_tick(void)
{
    if (state != PAIR_REQUESTING && state != PAIR_WAITING) return;
    if (wait_frames > 0 && --wait_frames > 0) return;
    char endpoint[256];
    http_response res;
    if (state == PAIR_REQUESTING) {
        snprintf(endpoint, sizeof endpoint, "%s/api/v1/pictochat/pair", server);
        if (http_request(&conn, "POST", endpoint, "application/json", "{}", 2, &res) < 0 || res.status != 200) {
            fail(json_error(&res, "Could not get a pairing code from PictoCard."));
            http_response_free(&res);
            return;
        }
        cJSON *o = cJSON_Parse(res.body);
        cJSON *c = cJSON_GetObjectItemCaseSensitive(o, "code"), *u = cJSON_GetObjectItemCaseSensitive(o, "url");
        if (!cJSON_IsString(c)) {
            cJSON_Delete(o);
            http_response_free(&res);
            fail("PictoCard sent an unexpected answer.");
            return;
        }
        snprintf(code, sizeof code, "%s", c->valuestring);
        snprintf(url, sizeof url, "%s", cJSON_IsString(u) ? u->valuestring : "");
        cJSON_Delete(o);
        http_response_free(&res);
        state = PAIR_WAITING;
        wait_frames = POLL_FRAMES;
        return;
    }
    snprintf(endpoint, sizeof endpoint, "%s/api/v1/pictochat/pair/%s", server, code);
    wait_frames = POLL_FRAMES;
    if (http_request(&conn, "GET", endpoint, NULL, NULL, 0, &res) < 0) {
        /* keep trying through short network hiccups */
        if (++failures >= 5) fail(res.error);
        return;
    }
    failures = 0;
    if (res.status == 200) {
        cJSON *o = cJSON_Parse(res.body);
        cJSON *t = cJSON_GetObjectItemCaseSensitive(o, "token");
        if (cJSON_IsString(t)) {
            token = strdup(t->valuestring);
            state = PAIR_DONE;
            net_conn_close(conn);
            conn = NULL;
        } else {
            fail("PictoCard sent an unexpected answer.");
        }
        cJSON_Delete(o);
    } else if (res.status != 202 && res.status != 429) {
        fail(json_error(&res, "The pairing code has expired."));
    }
    http_response_free(&res);
}

void pair_cancel(void)
{
    net_conn_close(conn);
    conn = NULL;
    state = PAIR_IDLE;
}

pair_state_t pair_state(void)
{
    return state;
}
const char *pair_code(void)
{
    return code;
}
const char *pair_url(void)
{
    return url;
}
const char *pair_token(void)
{
    return token ? token : "";
}
const char *pair_error(void)
{
    return error[0] ? error : "Pairing failed.";
}
