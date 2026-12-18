/* PictoChat for Wii U — a Wii U homebrew client for PictoChat Online (https://pict.chat). */
#include <stdlib.h>
#include <SDL2/SDL.h>
#include <wiiuupdate.h>
#include "platform.h"
#include "app.h"
#include "font.h"
#include "gfx.h"
#include "input.h"
#include "settings.h"
#include "sound.h"

/* Crash reports go here, only if the user presses A after a crash */
#define CRASH_DSN "https://fbb48e3d80ed758975b10a475f836507@o107347.ingest.us.sentry.io/4512624652124160"

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    /* SDL runs ProcUI, the TV and GamePad pictures, audio and the USB keyboard;
     * controllers are read directly (input.c), so its joystick driver stays off */
    SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO);
    gfx_init();
    input_init();
    input_set_canvas(SW, SH);
    settings_load(NULL);
    WIIUUPDATE_Start("quatric", "PictoChat-Client", APP_VERSION);
    WIIUUPDATE_CrashInit("PictoChat-Client", APP_VERSION, CRASH_DSN, NULL); /* the update popup asks first */
    font_init();
    sound_init();
    srand((unsigned)gettime());

    app_run();

    /* let the update check thread finish before the network and video go away */
    WIIUUPDATE_Cancel();
    WIIUUPDATE_Wait(5000);

    sound_shutdown();
    input_shutdown();
    gfx_shutdown();
    SDL_Quit(); /* back to the Wii U Menu */
    return 0;
}
