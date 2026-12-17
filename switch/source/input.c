#include <stdlib.h>
#include <math.h>
#include <SDL2/SDL.h>
#include <switch.h>
#include <input_switch.h>
#include "input.h"

#define REPEAT_DELAY 22 /* frames before a held direction repeats */
#define REPEAT_RATE  5

static int canvas_w = 852, canvas_h = 480;
static int last_px = -1000, last_py = -1000;
static u32 prev_dirs;
static int dir_frames;
static int quit_requested;

/* the touch screen (handheld mode), which is the stylus */
static u32 prev_held;
static int touch_down, touch_x, touch_y, touch_mode;

/* ── Controller mapping ──────────────────────────────────────────────────── */

static u32 map_pad(u64 b)
{
    u32 out = 0;
    if (b & (HidNpadButton_R | HidNpadButton_ZR | HidNpadButton_Plus)) out |= BTN_PLUS;
    if (b & (HidNpadButton_L | HidNpadButton_ZL)) out |= BTN_MINUS;
    if (b & HidNpadButton_A) out |= BTN_A;
    if (b & HidNpadButton_B) out |= BTN_B;
    if (b & HidNpadButton_X) out |= BTN_2;
    if (b & HidNpadButton_Y) out |= BTN_1;
    if (b & HidNpadButton_Minus) out |= BTN_HOME; /* the Home button belongs to the system */
    if (b & (HidNpadButton_Up | HidNpadButton_StickLUp)) out |= BTN_UP;
    if (b & (HidNpadButton_Down | HidNpadButton_StickLDown)) out |= BTN_DOWN;
    if (b & (HidNpadButton_Left | HidNpadButton_StickLLeft)) out |= BTN_LEFT;
    if (b & (HidNpadButton_Right | HidNpadButton_StickLRight)) out |= BTN_RIGHT;
    return out;
}

/* ── USB keyboard (through libswitchinput) ───────────────────────────────── */

int input_key(key_event *ev)
{
    input_key_event k;
    if (!INPUT_KeyPop(&k)) return 0;
    ev->code = k.code;
    ev->shift = (k.mods & INPUT_MOD_SHIFT) != 0;
    ev->ctrl = (k.mods & INPUT_MOD_CTRL) != 0;
    ev->ch = ev->ctrl ? 0 : k.ch;
    return 1;
}

int input_keyboard_connected(void)
{
    return INPUT_KeyboardConnected();
}

#ifdef AUTOTEST
void autotest_push_key(u8 code, char ch)
{
    (void)code;
    (void)ch;
}
void autotest_apply(input_t *in);
#endif

int input_quit_requested(void)
{
    return quit_requested;
}

/* ── Setup and polling ───────────────────────────────────────────────────── */

void input_init(void)
{
    INPUT_Init();
    INPUT_SetScreenSize(canvas_w, canvas_h);
}

void input_set_canvas(int width, int height)
{
    canvas_w = width;
    canvas_h = height;
    INPUT_SetScreenSize(width, height);
}

void input_set_gamepad_turn(int degrees)
{
    (void)degrees; /* one screen, never turned */
}

void input_shutdown(void)
{
    INPUT_Shutdown();
}

void input_poll(input_t *in)
{
    u32 down = 0, held = 0;

    SDL_Event e;
    while (SDL_PollEvent(&e))
        if (e.type == SDL_QUIT) quit_requested = 1;
    if (!appletMainLoop()) quit_requested = 1; /* the system asked the app to close */

    INPUT_Update();

    in->pointer = 0;
    in->touch = 0;

    /* Every controller at once: handheld Joy-Cons, a Pro Controller, a pair of detached Joy-Con,
     * GameCube adapter pads. libswitchinput folds + with R and - with L, so the device's own
     * bits are mapped here. */
    for (int i = 0, n = INPUT_DeviceCount(); i < n; i++) {
        input_device d;
        if (!INPUT_DeviceGet(i, &d)) continue;
        held |= map_pad(d.raw);
    }
    down = held & ~prev_held;
    prev_held = held;

    /* The touch screen is the stylus: a tap is A, a drag draws */
    int tx, ty;
    if (INPUT_Touch(&tx, &ty)) {
        touch_x = tx;
        touch_y = ty;
        if (!touch_down) down |= BTN_A;
        touch_down = 1;
        touch_mode = 1;
    } else {
        touch_down = 0;
    }
    if (touch_down) {
        held |= BTN_A;
        in->pointer = 1;
        in->touch = 1;
        in->px = touch_x;
        in->py = touch_y;
    }

    in->touch_mode = touch_mode;

    /* Directions: a new press fires at once, then repeats while held. */
    u32 dirs = held & BTN_DIRS;
    u32 fresh = (dirs & ~prev_dirs) | (down & BTN_DIRS);
    if (dirs && dirs == prev_dirs)
        dir_frames++;
    else
        dir_frames = 0;
    if (dir_frames >= REPEAT_DELAY && (dir_frames - REPEAT_DELAY) % REPEAT_RATE == 0) fresh |= dirs;
    prev_dirs = dirs;

    in->down = (down & ~BTN_DIRS) | fresh;
    in->held = held;

    if (in->pointer) {
        if (in->px < 0) in->px = 0;
        if (in->py < 0) in->py = 0;
        if (in->px >= canvas_w) in->px = canvas_w - 1;
        if (in->py >= canvas_h) in->py = canvas_h - 1;
        in->moved = in->touch || abs(in->px - last_px) > 3 || abs(in->py - last_py) > 3; /* ignore IR jitter */
        if (in->moved) {
            last_px = in->px;
            last_py = in->py;
        }
    } else {
        in->moved = 0;
    }
#ifdef AUTOTEST
    autotest_apply(in);
#endif
}
