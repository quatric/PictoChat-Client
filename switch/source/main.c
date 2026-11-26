/* PictoChat for Switch — a Nintendo Switch homebrew client for PictoChat Online (https://pict.chat). */
#include <stdlib.h>
#include <SDL2/SDL.h>
#include <nxupdate.h>
#include "platform.h"
#include "app.h"
#include "font.h"
#include "gfx.h"
#include "input.h"
#include "settings.h"
#include "sound.h"

int main(int argc, char **argv)
{
    /* SDL runs the screen, audio and the USB keyboard; the controllers and the
     * touch screen are read directly (input.c) */
    SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO);
    gfx_init();
    input_init();
    input_set_canvas(SW, SH);
    settings_load(NULL);
    NXUPDATE_SetAppPath(argc > 0 ? argv[0] : NULL);
    NXUPDATE_Start("quatric", "PictoChat-Client", APP_VERSION);
    font_init();
    sound_init();
    srand((unsigned)gettime());

    app_run();

    /* let the update check thread finish before the network and video go away */
    NXUPDATE_Cancel();
    NXUPDATE_Wait(5000);

    sound_shutdown();
    input_shutdown();
    gfx_shutdown();
    SDL_Quit(); /* back to the Homebrew Menu */
    return 0;
}
