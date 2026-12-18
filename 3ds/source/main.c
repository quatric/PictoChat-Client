/* PictoChat for 3DS — a 3DS homebrew client for PictoChat Online (https://pict.chat). */
#include <stdlib.h>
#include <3ds.h>
#include <3dsupdate.h>
#include "app.h"
#include "font.h"
#include "gfx.h"
#include "net.h"
#include "settings.h"
#include "sound.h"

/* Crash reports go here, only if the user presses A after a crash */
#define CRASH_DSN "https://fbb48e3d80ed758975b10a475f836507@o107347.ingest.us.sentry.io/4512624652124160"

int main(int argc, char **argv)
{
    osSetSpeedupEnable(true); /* the New 3DS's faster clock and L2 cache */
    gfx_init();
    settings_load();
    CTRUPDATE_SetAppPath(argc > 0 ? argv[0] : NULL);
    CTRUPDATE_Start("quatric", "PictoChat-Client", APP_VERSION);
    CTRUPDATE_CrashInit("PictoChat-Client", APP_VERSION, CRASH_DSN, NULL); /* the update popup asks first */
    font_init();
    sound_init();
    srand(osGetTime());

    app_run();

    /* let the update check thread finish before the network goes away */
    CTRUPDATE_Cancel();
    CTRUPDATE_Wait(5000);

    sound_shutdown();
    net_stop();
    gfx_shutdown();
    return 0;
}
