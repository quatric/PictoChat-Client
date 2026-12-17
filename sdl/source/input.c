#include <stdlib.h>
#include <SDL2/SDL.h>
#include "input.h"

#define REPEAT_DELAY 22 /* frames before a held direction repeats */
#define REPEAT_RATE  5
#define KEY_QUEUE    64
#define STICK_DEAD   16000

static int canvas_w = 852, canvas_h = 480;
static u32 prev_dirs, prev_held;
static int dir_frames;
static int quit_requested;

/* the mouse, or a finger (SDL turns touches into mouse events), is the stylus */
static int stylus_down, stylus_x, stylus_y, touch_mode;

static key_event keys[KEY_QUEUE];
static int key_rd, key_wr;

static void push_key(u8 code, char ch, int shift, int ctrl)
{
    if (key_wr - key_rd >= KEY_QUEUE) return;
    key_event *k = &keys[key_wr++ % KEY_QUEUE];
    k->code = code;
    k->ch = ch;
    k->shift = shift;
    k->ctrl = ctrl;
}

int input_key(key_event *ev)
{
    if (key_rd == key_wr) return 0;
    *ev = keys[key_rd++ % KEY_QUEUE];
    return 1;
}

/* With a touch screen the DS keyboards on the bottom screen are the keyboard */
int input_keyboard_connected(void)
{
    return !SDL_HasScreenKeyboardSupport();
}
int input_quit_requested(void)
{
    return quit_requested;
}

void input_init(void)
{
    SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER);
    SDL_StartTextInput();
}

void input_set_canvas(int width, int height)
{
    canvas_w = width;
    canvas_h = height;
}

void input_set_gamepad_turn(int degrees)
{
    (void)degrees; /* one screen, never turned */
}

void input_shutdown(void)
{
    SDL_QuitSubSystem(SDL_INIT_GAMECONTROLLER);
}

/* Controllers in the Switch's layout: A, B, X = 2, Y = 1, Start/shoulders = +, Back = Home */
static u32 pad_buttons(SDL_GameController *c)
{
    static const struct {
        SDL_GameControllerButton b;
        u32 btn;
    } map[] = {
        {SDL_CONTROLLER_BUTTON_A, BTN_A},
        {SDL_CONTROLLER_BUTTON_B, BTN_B},
        {SDL_CONTROLLER_BUTTON_X, BTN_2},
        {SDL_CONTROLLER_BUTTON_Y, BTN_1},
        {SDL_CONTROLLER_BUTTON_START, BTN_PLUS},
        {SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, BTN_PLUS},
        {SDL_CONTROLLER_BUTTON_LEFTSHOULDER, BTN_MINUS},
        {SDL_CONTROLLER_BUTTON_BACK, BTN_HOME},
        {SDL_CONTROLLER_BUTTON_DPAD_UP, BTN_UP},
        {SDL_CONTROLLER_BUTTON_DPAD_DOWN, BTN_DOWN},
        {SDL_CONTROLLER_BUTTON_DPAD_LEFT, BTN_LEFT},
        {SDL_CONTROLLER_BUTTON_DPAD_RIGHT, BTN_RIGHT},
    };
    u32 out = 0;
    for (size_t i = 0; i < sizeof map / sizeof map[0]; i++)
        if (SDL_GameControllerGetButton(c, map[i].b)) out |= map[i].btn;
    int x = SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_LEFTX);
    int y = SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_LEFTY);
    if (x < -STICK_DEAD) out |= BTN_LEFT;
    if (x > STICK_DEAD) out |= BTN_RIGHT;
    if (y < -STICK_DEAD) out |= BTN_UP;
    if (y > STICK_DEAD) out |= BTN_DOWN;
    if (SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > STICK_DEAD) out |= BTN_PLUS;
    if (SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_TRIGGERLEFT) > STICK_DEAD) out |= BTN_MINUS;
    return out;
}

void input_poll(input_t *in)
{
    u32 down = 0, held = 0;
    int pressed = 0;

    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        switch (e.type) {
        case SDL_QUIT:
            quit_requested = 1;
            break;
        case SDL_CONTROLLERDEVICEADDED:
            SDL_GameControllerOpen(e.cdevice.which);
            break;
        case SDL_CONTROLLERDEVICEREMOVED: {
            SDL_GameController *c = SDL_GameControllerFromInstanceID(e.cdevice.which);
            if (c) SDL_GameControllerClose(c);
            break;
        }
        case SDL_MOUSEBUTTONDOWN:
            if (e.button.button != SDL_BUTTON_LEFT) break;
            stylus_down = pressed = touch_mode = 1;
            stylus_x = e.button.x;
            stylus_y = e.button.y;
            break;
        case SDL_MOUSEBUTTONUP:
            if (e.button.button == SDL_BUTTON_LEFT) stylus_down = 0;
            break;
        case SDL_MOUSEMOTION:
            stylus_x = e.motion.x;
            stylus_y = e.motion.y;
            break;
        case SDL_TEXTINPUT:
            /* printable ASCII only, as a USB keyboard on the consoles gives */
            for (const char *t = e.text.text; *t; t++)
                if ((unsigned char)*t >= 0x20 && (unsigned char)*t < 0x7F) push_key(0, *t, 0, 0);
            break;
        case SDL_KEYDOWN: {
            SDL_Scancode sc = e.key.keysym.scancode;
            int ctrl = (e.key.keysym.mod & (KMOD_CTRL | KMOD_GUI)) != 0;
            if (sc == SDL_SCANCODE_AC_BACK) sc = SDL_SCANCODE_ESCAPE; /* Android's Back button */
            /* letters and digits arrive as text; send the rest (Enter, arrows, ...) by code */
            if (ctrl || sc >= SDL_SCANCODE_RETURN)
                push_key((u8)(sc < 256 ? sc : 0), 0, (e.key.keysym.mod & KMOD_SHIFT) != 0, ctrl);
            break;
        }
        }
    }

    for (int i = 0, n = SDL_NumJoysticks(); i < n; i++) {
        SDL_GameController *c =
            SDL_IsGameController(i) ? SDL_GameControllerFromInstanceID(SDL_JoystickGetDeviceInstanceID(i)) : NULL;
        if (c) held |= pad_buttons(c);
    }
    down = held & ~prev_held;
    prev_held = held;

    in->pointer = in->touch = 0;
    if (pressed) down |= BTN_A;
    if (stylus_down || pressed) {
        held |= BTN_A;
        in->pointer = in->touch = 1;
        in->px = stylus_x;
        in->py = stylus_y;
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
    }
    in->moved = in->pointer;
}
