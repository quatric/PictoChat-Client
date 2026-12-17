#include "update.h"
#include "cJSON.h"
#include "net.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

/* Up to three numbers separated by dots: 1.4.0. Returns how many were read, 0 if it is not a version. */
static int parse_version(const char *s, long v[3])
{
    if (*s == 'v' || *s == 'V') s++;
    int n = 0;
    v[0] = v[1] = v[2] = 0;
    while (n < 3 && isdigit((unsigned char)*s)) {
        v[n++] = strtol(s, (char **)&s, 10);
        if (*s != '.') break;
        s++;
    }
    return n;
}

int update_newer(const char *a, const char *b)
{
    long x[3], y[3];
    if (!parse_version(a, x) || !parse_version(b, y)) return 0;
    for (int i = 0; i < 3; i++)
        if (x[i] != y[i]) return x[i] > y[i];
    return 0;
}

static void cache_path(char *out, size_t len, const char *dir) { snprintf(out, len, "fat:/%s/update.txt", dir); }

/* update.txt: "checked=<days since 1970>" and "latest=<version>" */
static int cache_read(const char *dir, long *day, char *latest, size_t latest_len)
{
    char path[96], line[64];
    cache_path(path, sizeof path, dir);
    FILE *f = fopen(path, "r");
    if (!f) return 0;
    *day = -1;
    latest[0] = 0;
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        if (!strncmp(line, "checked=", 8)) *day = atol(line + 8);
        else if (!strncmp(line, "latest=", 7)) snprintf(latest, latest_len, "%.*s", (int)latest_len - 1, line + 7);
    }
    fclose(f);
    return *day >= 0;
}

static void cache_write(const char *dir, long day, const char *latest)
{
    char path[96];
    snprintf(path, sizeof path, "fat:/%s", dir);
    mkdir(path, 0777);
    cache_path(path, sizeof path, dir);
    FILE *f = fopen(path, "w");
    if (!f) return;
    fprintf(f, "checked=%ld\nlatest=%s\n", day, latest);
    fclose(f);
}

/* GitHub's "Latest" release is the highest numbered one that is not a draft or prerelease; rolling tags
 * such as "latest" are never it. Returns 0 and fills latest, or -1. */
static int ask_github(const char *owner, const char *repo, char *latest, size_t latest_len)
{
    char url[192];
    snprintf(url, sizeof url, "https://api.github.com/repos/%s/%s/releases/latest", owner, repo);
    net_conn *conn = NULL;
    http_response res;
    int r = http_request(&conn, "GET", url, NULL, NULL, 0, &res);
    if (conn) net_conn_close(conn);
    int ret = -1;
    if (r >= 0 && res.status == 404) {
        latest[0] = 0; /* no release yet */
        ret = 0;
    } else if (r >= 0 && res.status == 200 && res.body) {
        cJSON *json = cJSON_Parse(res.body);
        const cJSON *tag = cJSON_GetObjectItemCaseSensitive(json, "tag_name");
        if (cJSON_IsString(tag) && tag->valuestring) {
            long v[3];
            const char *t = tag->valuestring;
            if (parse_version(t, v)) {
                snprintf(latest, latest_len, "%s", *t == 'v' || *t == 'V' ? t + 1 : t);
                ret = 0;
            }
        }
        cJSON_Delete(json);
    }
    http_response_free(&res);
    return ret;
}

int update_check(const char *owner, const char *repo, const char *dir, const char *current, long now,
                 char *latest, size_t latest_len)
{
    long day = now / 86400, checked = -1;
    char cached[24] = "";
    int have = cache_read(dir, &checked, cached, sizeof cached);
    /* asked today already: the answer is on the card */
    if (have && checked == day && now > 1600000000) {
        snprintf(latest, latest_len, "%s", cached);
        return update_newer(cached, current);
    }
    char found[24];
    if (ask_github(owner, repo, found, sizeof found) < 0) {
        if (!have) return -1;
        snprintf(latest, latest_len, "%s", cached); /* offline: go by what was heard last time */
        return update_newer(cached, current) ? 1 : -1;
    }
    cache_write(dir, now > 1600000000 ? day : 0, found);
    snprintf(latest, latest_len, "%s", found);
    return update_newer(found, current);
}
