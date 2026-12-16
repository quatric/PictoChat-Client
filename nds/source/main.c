#include <nds.h>
#include "app.h"
#include "gfx.h"

int main(void)
{
    defaultExceptionHandler();
    gfx_init();
    app_run();
    return 0;
}
