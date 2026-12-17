#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL2/SDL.h>
#include "platform.h"
#include "settings.h"
#include "stage.h"
#include "version.h"

settings_t settings;
char app_dir[512];

static void trim_slash(char *s)
{
    size_t n = strlen(s);
    while (n && (s[n - 1] == '/' || s[n - 1] == '\\'))
        s[--n] = 0;
}

void settings_load(const char *argv0)
{
    snprintf(settings.chat, sizeof settings.chat, "%s", DEFAULT_CHAT);
    snprintf(settings.site, sizeof settings.site, "%s", DEFAULT_SITE);
    snprintf(settings.pair, sizeof settings.pair, "%s", DEFAULT_PAIR);
    settings.captcha = 1;
    settings.volume = 80;
    settings.color = 0xFFFFFFFF; /* none yet: pick one at random */
    (void)argv0;
    /* the OS's per-user app folder (created by SDL), e.g. ~/Library/Application Support/PictoChat */
    char *pref = SDL_GetPrefPath(NULL, "PictoChat");
    snprintf(app_dir, sizeof app_dir, "%s", pref ? pref : ".");
    /* shortcut: fopen takes this UTF-8 path as ANSI on Windows, so a profile folder with
     * non-ASCII letters loses settings there; switch to SDL_RWFromFile if that comes up */
    SDL_free(pref);
    trim_slash(app_dir);
    char path[600];
    snprintf(path, sizeof path, "%s/settings.txt", app_dir);
    FILE *f = fopen(path, "r");
    if (!f) return;
    char line[256];
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = 0;
        const char *v = eq + 1;
        if (!strcmp(line, "name"))
            snprintf(settings.name, sizeof settings.name, "%s", v);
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
        else if (!strcmp(line, "layout"))
            settings.layout = stage_view_from_key(v);
        else if (!strcmp(line, "ds_iface"))
            snprintf(settings.ds_iface, sizeof settings.ds_iface, "%s", v);
    }
    fclose(f);
    trim_slash(settings.site);
    trim_slash(settings.pair);
    if (settings.volume < 0) settings.volume = 0;
    if (settings.volume > 100) settings.volume = 100;
}

void settings_save(void)
{
    char path[600];
    snprintf(path, sizeof path, "%s/settings.txt", app_dir);
    FILE *f = fopen(path, "w");
    if (!f) return;
    fprintf(f, "name=%s\ncolor=#%06x\nvolume=%d\n", settings.name, (unsigned)settings.color & 0xFFFFFF,
            settings.volume);
    if (strcmp(settings.chat, DEFAULT_CHAT)) fprintf(f, "chat=%s\n", settings.chat);
    if (strcmp(settings.site, DEFAULT_SITE)) fprintf(f, "site=%s\n", settings.site);
    if (strcmp(settings.pair, DEFAULT_PAIR)) fprintf(f, "pair=%s\n", settings.pair);
    if (!settings.captcha) fprintf(f, "captcha=0\n");
    if (settings.dark) fprintf(f, "dark=1\n");
    if (settings.ds_iface[0]) fprintf(f, "ds_iface=%s\n", settings.ds_iface);
    if (settings.layout != VIEW_BOTH) fprintf(f, "layout=%s\n", stage_view_key(settings.layout));
    fclose(f);
}
