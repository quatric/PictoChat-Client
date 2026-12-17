#include <stdio.h>
#include <stdlib.h>
#include <nds.h>
#include "sound.h"

static const char *const FILES[SND_COUNT] = {
    "start_app", "join_room",   "leave_room",   "key_down", "key_up",    "drop_letter", "send",
    "big_pen",   "small_pen",   "clear",        "draw",     "draw_down", "eraser",      "error",
    "pen",       "player_join", "player_leave", "receive",  "retrieve",  "scroll",
};

#define RATE 16000

static void *data[SND_COUNT];
static u32 bytes[SND_COUNT];
static int playing[SND_COUNT]; /* libnds sound id, -1 when none */
static int volume = 100;
static int ready;

void sound_init(void)
{
    soundEnable();
    for (int i = 0; i < SND_COUNT; i++)
        playing[i] = -1;
    ready = 1;
}

void sound_volume(int v)
{
    volume = v < 0 ? 0 : v > 127 ? 127 : v;
}

static int load(int id)
{
    if (data[id]) return 1;
    char path[64];
    snprintf(path, sizeof path, "nitro:/snd/%s.raw", FILES[id]);
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    void *p = n > 0 ? malloc(n) : NULL;
    if (!p || fread(p, 1, n, f) != (size_t)n) {
        free(p);
        fclose(f);
        return 0;
    }
    fclose(f);
    /* The ARM7 plays the sample straight from main RAM, so what fread left in the ARM9's write-back data cache
       has to be pushed out first (melonDS has no cache, which hides this; on a console it is noise). */
    DC_FlushRange(p, n);
    data[id] = p;
    bytes[id] = n;
    return 1;
}

/* One sound per effect: playing it again restarts it instead of stacking copies. */
void sound_play(int id)
{
    if (!ready || !volume || id < 0 || id >= SND_COUNT || !load(id)) return;
    if (playing[id] >= 0) soundKill(playing[id]);
    playing[id] = soundPlaySample(data[id], SoundFormat_16Bit, bytes[id], RATE, volume, 64, false, 0);
}
