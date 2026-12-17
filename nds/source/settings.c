#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <fat.h>
#include "settings.h"
#include "version.h"

settings_t settings;

#define DIR_PATH  "fat:/PictoChat"
#define FILE_PATH DIR_PATH "/settings.txt"

static int card;

static void trim_slash(char *s)
{
    size_t n = strlen(s);
    while (n && s[n - 1] == '/')
        s[--n] = 0;
}

int settings_load(void)
{
    snprintf(settings.chat, sizeof settings.chat, "%s", DEFAULT_CHAT);
    snprintf(settings.site, sizeof settings.site, "%s", DEFAULT_SITE);
    snprintf(settings.pair, sizeof settings.pair, "%s", DEFAULT_PAIR);
    settings.captcha = 1;
    settings.volume = 80;
    card = fatInitDefault();
    if (!card) return 0;
    FILE *f = fopen(FILE_PATH, "r");
    if (!f) return 1;
    char line[256];
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = 0;
        const char *v = eq + 1;
        if (!strcmp(line, "name"))
            snprintf(settings.name, sizeof settings.name, "%.10s", v);
        else if (!strcmp(line, "color") && *v)
            settings.color = strtoul(v[0] == '#' ? v + 1 : v, NULL, 16) & 0xFFFFFF;
        else if (!strcmp(line, "chat") && *v)
            snprintf(settings.chat, sizeof settings.chat, "%s", v);
        else if (!strcmp(line, "site") && *v)
            snprintf(settings.site, sizeof settings.site, "%s", v);
        else if (!strcmp(line, "pair") && *v)
            snprintf(settings.pair, sizeof settings.pair, "%s", v);
        else if (!strcmp(line, "captcha"))
            settings.captcha = atoi(v) != 0;
        else if (!strcmp(line, "volume"))
            settings.volume = atoi(v);
        else if (!strcmp(line, "dark"))
            settings.dark = atoi(v) != 0;
    }
    fclose(f);
    trim_slash(settings.site);
    trim_slash(settings.pair);
    if (settings.volume < 0) settings.volume = 0;
    if (settings.volume > 100) settings.volume = 100;
    return 1;
}

void settings_save(void)
{
    if (!card) return;
    mkdir(DIR_PATH, 0777);
    FILE *f = fopen(FILE_PATH, "w");
    if (!f) return;
    fprintf(f, "name=%s\ncolor=#%06x\nvolume=%d\n", settings.name, (unsigned)settings.color & 0xFFFFFF,
            settings.volume);
    if (strcmp(settings.chat, DEFAULT_CHAT)) fprintf(f, "chat=%s\n", settings.chat);
    if (strcmp(settings.site, DEFAULT_SITE)) fprintf(f, "site=%s\n", settings.site);
    if (strcmp(settings.pair, DEFAULT_PAIR)) fprintf(f, "pair=%s\n", settings.pair);
    if (!settings.captcha) fprintf(f, "captcha=0\n");
    if (settings.dark) fprintf(f, "dark=1\n");
    fclose(f);
}
