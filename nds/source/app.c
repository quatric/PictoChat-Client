/* The screens: setup (name and colour), captcha pairing, the room list and the chat room itself. The same
 * screens as the 3DS client (3ds/source/app.c), drawn on the DS's own two screens: the top screen is the
 * message log and the touch screen has the drawing box and the keyboards. */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/stat.h>
#include "app.h"
#include "assets.h"
#include "chat.h"
#include "compose.h"
#include "font.h"
#include "gfx.h"
#include "input.h"
#include "msglog.h"
#include "net.h"
#include "pair.h"
#include "qrcodegen.h"
#include "sound.h"
#include "settings.h"
#include <dsupdate.h>
#include "stage.h"
#include "version.h"
#include "ws.h"

/* pict.chat's colour swatches */
static const u32 SWATCHES[16] = {
    0x61829a, 0xba4900, 0xfb0018, 0xfb8afb, 0xfb9200, 0xf3e300, 0xaafb00, 0x00fb00,
    0x00a238, 0x49db8a, 0x30baf3, 0x0059f3, 0x000092, 0x8a00d3, 0xd300eb, 0xfb0092,
};
static const char *const ROOM_IDS[5] = {"room_a", "room_b", "room_c", "room_d", "room_e"};

typedef enum {
    SCR_LOADING,
    SCR_SETUP,
    SCR_NAME,
    SCR_PAIR,
    SCR_CONNECTING,
    SCR_UPDATE,
    SCR_CRASH,
    SCR_LOBBY,
    SCR_ROOM,
    SCR_CLOSED
} screen_t;
/* What SCR_CONNECTING is waiting for, one slow step per state; the screen is drawn before each */
typedef enum { STEP_WIFI, STEP_CRASH, STEP_UPDATE, STEP_CHAT } step_t;


static int dbg_events, dbg_last_ev = -1;
static int dbg_rf __attribute__((unused));
static screen_t screen = SCR_LOADING;
static int frame;
/* What has to be drawn again: the top screen, the touch screen, or just the newest bit of a stroke */
static int d_top = 1, d_bottom = 1, d_stroke;
#define dirty_all() (d_top = d_bottom = 1)
static int quit;
static char status[192]; /* a message on the setup screen */
static step_t step;
static int step_wait; /* frames until the next slow step runs */
static int wifi_ok;

/* the player as pict.chat knows them */
static char my_name[32];
static u32 my_color;

/* lobby and room */
static int counts[4];
static int room_shift, room_shift_target; /* lobby list scroll, 0 or 32 */
static int room_index = -1;               /* 0..4 while in a room */
static int left_room = -1;
static int private_room;
static int closed_y;
static screen_t closed_from;
static int join_wait; /* frames since asking to join */

/* name entry */
static char name_edit[16];
static int name_shift;

/* the stylus */
static int touching;
static int touch_x, touch_y;

/* ── Helpers ─────────────────────────────────────────────────────────────── */

static int valid_name_char(int c)
{
    return isalnum(c) || c == '_';
}

static void sanitize_name(char *s)
{
    char *w = s;
    for (char *r = s; *r; r++)
        if (valid_name_char((unsigned char)*r)) *w++ = *r;
    *w = 0;
    if (strlen(s) > 10) s[10] = 0;
}

static void center(int y, u32 color, const char *text)
{
    ds_text((STAGE_W - ds_width(text)) / 2, y, color, text);
}

static void button(int x, int y, int w, int h, const char *text, u32 color, int pressed)
{
    gfx_fill(x, y, w, h, color);
    gfx_fill(x + 1, y + 1, w - 2, h - 2, pressed ? brighten(color, 40) : 0xFBFBFB);
    ds_text(x + (w - ds_width(text)) / 2, y + (h - 12) / 2, 0x000000, text);
}

static int in_rect(int x, int y, int rx, int ry, int rw, int rh)
{
    return x >= rx && y >= ry && x < rx + rw && y < ry + rh;
}

/* ── Network ─────────────────────────────────────────────────────────────── */

/* Joining takes several slow steps (Wi-Fi, the captcha, a secure connection), each of which stops the screen
 * while it runs. So the screen says what is about to happen, and the step runs a few frames later. */
static void begin_connect(void)
{
    snprintf(my_name, sizeof my_name, "%s", settings.name);
    my_color = settings.color;
    status[0] = 0;
    step = STEP_WIFI;
    step_wait = 3;
    screen = SCR_CONNECTING;
}

static void connection_lost(const char *why)
{
    snprintf(status, sizeof status, "%s", why);
    closed_from = screen;
    closed_y = STAGE_H;
    screen = SCR_CLOSED;
    chat_disconnect();
}

static void enter_lobby(void)
{
    screen = SCR_LOBBY;
    room_index = -1;
}

/* The update prompt: once per run, after the Wi-Fi is up and before joining */
#define UPDATE_OWNER "quatric"
#define UPDATE_REPO  "PictoChat-Client"
#if !defined(AUTOTEST) || defined(AUTOTEST_UPDATE)
static int update_wanted = 1;
#else
static int update_wanted;
#endif
static char update_text[200];

/* A report of an earlier crash is asked about once per run, as soon as the Wi-Fi is up; only a yes sends it */
#define CRASH_DSN "https://fbb48e3d80ed758975b10a475f836507@o107347.ingest.us.sentry.io/4512624652124160"
#if !defined(AUTOTEST) || defined(AUTOTEST_UPDATE)
static int crash_wanted = 1;
#else
static int crash_wanted;
#endif

static void after_update(void)
{
    if (settings.captcha) {
        pair_start(settings.pair);
        screen = SCR_PAIR;
    } else {
        step = STEP_CHAT;
        step_wait = 3;
        screen = SCR_CONNECTING;
    }
}

/* The Wi-Fi is up: the crash report prompt, then the update check, then the chat */
static void after_wifi(void)
{
    if (crash_wanted && DSUPDATE_CrashPending()) {
        crash_wanted = 0;
        screen = SCR_CRASH;
        return;
    }
    crash_wanted = 0;
    screen = SCR_CONNECTING;
    if (update_wanted) {
        step = STEP_UPDATE;
        step_wait = 3;
    } else
        after_update();
}

static void crash_answer(int send)
{
    if (send) {
        step = STEP_CRASH; /* the screen shows "Sending..." before the blocking send */
        step_wait = 3;
        screen = SCR_CONNECTING;
    } else {
        DSUPDATE_CrashDiscard();
        after_wifi();
    }
}

static void run_step(void)
{
    if (step == STEP_WIFI) {
        if (!wifi_ok) {
            char ip[16];
            wifi_ok = net_start(ip, sizeof ip) == 0;
        }
        if (!wifi_ok) {
            snprintf(status, sizeof status,
                     "Could not join Wi-Fi. Set up a connection in the console's settings, then try again.");
            sound_play(SND_ERROR);
            screen = SCR_SETUP;
            return;
        }
        after_wifi();
    } else if (step == STEP_CRASH) {
        DSUPDATE_CrashSend(); /* a failure keeps the record for the next run */
        after_wifi();
    } else if (step == STEP_UPDATE) {
        char latest[24];
        update_wanted = 0;
        int found = DSUPDATE_Check(UPDATE_OWNER, UPDATE_REPO, "PictoChat", APP_VERSION, (long)time(NULL), latest,
                                   sizeof latest);
#ifdef AUTOTEST_UPDATE /* what the library says went wrong, for looking at in the emulator's SD card image */
        {
            mkdir("fat:/shots", 0777);
            FILE *f = fopen("fat:/shots/update_err.txt", "w");
            if (f) {
                fprintf(f, "%d %s\n", found, DSUPDATE_LastError() ? DSUPDATE_LastError() : "no error");
                fclose(f);
            }
        }
#endif
        if (found == DSUPDATE_NEWER) {
            snprintf(update_text, sizeof update_text,
                     "Version %s is available (you have %s). Download it from github.com/" UPDATE_OWNER "/" UPDATE_REPO
                     ".",
                     latest, APP_VERSION);
            sound_play(SND_ERROR);
            screen = SCR_UPDATE;
        } else
            after_update();
    } else {
        chat_connect(settings.chat, settings.site); /* returns once the WebSocket is open (or has failed) */
    }
}

static void handle_events(void)
{
    chat_event ev;
    while (chat_poll(&ev)) {
        if (screen == SCR_ROOM && (ev.type == EV_MESSAGE || ev.type == EV_PLAYER_JOINED || ev.type == EV_PLAYER_LEFT))
            d_top = 1;
        else
            dirty_all();
        dbg_events++;
        dbg_last_ev = ev.type;
        switch (ev.type) {
        case EV_OPEN:
            chat_verify(my_name, my_color, settings.captcha ? pair_token() : "");
            break;
        case EV_NAME_VERIFIED:
            snprintf(my_name, sizeof my_name, "%s", ev.name);
            my_color = ev.color;
            snprintf(settings.name, sizeof settings.name, "%.15s", ev.name);
            settings.color = ev.color;
            settings_save();
            sound_play(SND_START_APP);
            enter_lobby();
            break;
        case EV_ROOMS:
            memcpy(counts, ev.counts, sizeof counts);
            break;
        case EV_ROOM_DATA: {
            int idx = ev.room[5] >= 'a' && ev.room[5] <= 'e' ? ev.room[5] - 'a' : 0;
            room_index = idx;
            private_room = ev.private_room;
            compose_reset(my_name, my_color);
            screen = SCR_ROOM;
            join_wait = 0;
            sound_play(SND_JOIN_ROOM);
            break;
        }
        case EV_PLAYER_JOINED:
            if (room_index >= 0) {
                log_add_banner(IMG_ENTER_A + room_index, ev.name, 89);
                sound_play(SND_PLAYER_JOIN);
            }
            break;
        case EV_PLAYER_LEFT:
            if (room_index >= 0) {
                log_add_banner(IMG_LEAVE_A + room_index, ev.name, 82);
                sound_play(SND_PLAYER_LEAVE);
            }
            break;
        case EV_MESSAGE:
            log_add_message(&ev.msg);
            pc_msg_free(&ev.msg);
            sound_play(SND_RECEIVE);
            break;
        case EV_LEFT_ROOM: /* the server moved us out */
            if (room_index >= 0 || left_room >= 0)
                log_add_banner(IMG_LEAVE_A + (room_index >= 0 ? room_index : left_room), my_name, 82);
            if (screen == SCR_ROOM) enter_lobby();
            break;
        case EV_CLOSED:
            if (screen == SCR_CONNECTING || screen == SCR_PAIR) {
                if (ev.text[0] && strcmp(ev.text, "The connection to PictoChat closed."))
                    snprintf(status, sizeof status, "%s", ev.text);
                else /* pict.chat hangs up when it does not accept the captcha */
                    snprintf(status, sizeof status,
                             "PictoChat didn't let you in. The captcha may have expired, so please try again.");
                chat_disconnect();
                screen = SCR_SETUP;
                sound_play(SND_ERROR);
            } else if (screen != SCR_CLOSED && screen != SCR_SETUP) {
                connection_lost(ev.text);
            }
            break;
        }
    }
}

static void leave_room(void)
{
    chat_leave();
    sound_play(SND_LEAVE_ROOM);
    left_room = room_index;
    enter_lobby();
}

/* ── Touch handling per screen ───────────────────────────────────────────── */

#define NAME_BOX_X 20
#define NAME_BOX_Y 222
#define SWATCH_Y   262
#define DARK_Y     298
#define JOIN_Y     322
static void toggle_dark(void)
{
    settings.dark = !settings.dark;
    stage_set_dark(settings.dark);
    settings_save();
    sound_play(SND_PEN);
    dirty_all();
}

static void setup_touch(int phase, int x, int y)
{
    if (phase != TOUCH_UP) return;
    if (in_rect(x, y, NAME_BOX_X, NAME_BOX_Y, 216, 18)) {
        snprintf(name_edit, sizeof name_edit, "%s", settings.name);
        name_shift = 0;
        screen = SCR_NAME;
        sound_play(SND_KEY_UP);
        return;
    }
    for (int i = 0; i < 16; i++) {
        int sx = 20 + (i % 8) * 27, sy = SWATCH_Y + (i / 8) * 17;
        if (in_rect(x, y, sx, sy, 24, 14)) {
            settings.color = SWATCHES[i];
            sound_play(SND_PEN);
            return;
        }
    }
    if (in_rect(x, y, 16, DARK_Y - 3, 100, 18)) {
        toggle_dark();
        return;
    }
    if (in_rect(x, y, 64, JOIN_Y, 128, 26)) {
        if (!settings.name[0]) {
            sound_play(SND_ERROR);
            snprintf(status, sizeof status, "Choose a name first.");
            return;
        }
        settings_save();
        begin_connect();
    }
}

static void name_finish(int keep)
{
    if (keep) {
        sanitize_name(name_edit);
        snprintf(settings.name, sizeof settings.name, "%s", name_edit);
        settings_save();
    }
    screen = SCR_SETUP;
    sound_play(SND_SCROLL);
}

static void name_type(int c)
{
    if (!valid_name_char(c)) {
        sound_play(SND_ERROR);
        return;
    }
    size_t n = strlen(name_edit);
    if (n >= 10) {
        sound_play(SND_ERROR);
        return;
    }
    name_edit[n] = c;
    name_edit[n + 1] = 0;
    sound_play(SND_KEY_UP);
}

static void name_backspace(void)
{
    size_t n = strlen(name_edit);
    if (n) name_edit[n - 1] = 0;
    sound_play(SND_KEY_UP);
}

static int name_pressed = -1;

static void name_touch(int phase, int x, int y)
{
    int key = keyboard_key_at(x, y);
    if (phase == TOUCH_DOWN) {
        name_pressed = key;
        if (key >= 0)
            sound_play(SND_KEY_DOWN);
        else if (in_rect(x, y, 225, 296, 31, 30))
            name_pressed = 100;
        return;
    }
    if (phase != TOUCH_UP) return;
    int was = name_pressed;
    name_pressed = -1;
    if (was == 100 && in_rect(x, y, 225, 296, 31, 30)) {
        name_finish(1);
        return;
    }
    if (was < 0 || was != key) return;
    const char *label = keyboard_label(name_shift, key);
    if (!strcmp(label, "BACKSPACE"))
        name_backspace();
    else if (!strcmp(label, "ENTER"))
        name_finish(1);
    else if (!strcmp(label, "SHIFT"))
        name_shift = name_shift == 1 ? 0 : 1;
    else if (!strcmp(label, "CAPS"))
        name_shift = name_shift == 2 ? 0 : 2;
    else if (label[0] && !label[1]) {
        name_type(label[0] == '-' && name_shift == 1 ? '_' : label[0]);
        if (name_shift == 1) name_shift = 0;
    } else {
        sound_play(SND_ERROR);
    }
}

static void lobby_touch(int phase, int x, int y)
{
    if (phase != TOUCH_UP || join_wait > 0) return;
    if (in_rect(x, y, 233, 337, 21, 21)) {
        room_shift_target = room_shift_target ? 0 : 32;
        sound_play(SND_SCROLL);
        return;
    }
    for (int i = 0; i < 5; i++) {
        int ry = 224 + i * 32 - room_shift;
        if (ry < 224 || ry + 32 > 352) continue;
        if (in_rect(x, y, 31, ry, 192, 32)) {
            if (i < 4 && counts[i] >= 16) {
                sound_play(SND_ERROR);
                return;
            }
            chat_join(ROOM_IDS[i]);
            join_wait = 1;
            sound_play(SND_KEY_UP);
            return;
        }
    }
}

static void send_composed(void)
{
    chat_send(compose_last_sent());
    log_add_message(compose_last_sent());
    log_scroll_end();
}

static void room_touch(int phase, int x, int y)
{
    int r = compose_touch(phase, x, y);
    if (r != COMPOSE_NOTHING) d_top = 1;
    switch (r) {
    case COMPOSE_EXIT:
        leave_room();
        break;
    case COMPOSE_SCROLL_UP:
        log_scroll(-1);
        break;
    case COMPOSE_SCROLL_DOWN:
        log_scroll(1);
        break;
    case COMPOSE_SCROLL_END:
        log_scroll_end();
        break;
    case COMPOSE_SENT:
        send_composed();
        break;
    case COMPOSE_RENEW:
        compose_renew(log_current());
        break;
    }
}

static void touch(int phase, int x, int y)
{
    switch (screen) {
    case SCR_SETUP:
        setup_touch(phase, x, y);
        break;
    case SCR_NAME:
        name_touch(phase, x, y);
        break;
    case SCR_LOBBY:
        lobby_touch(phase, x, y);
        break;
    case SCR_ROOM:
        room_touch(phase, x, y);
        break;
    case SCR_CLOSED:
        if (phase == TOUCH_UP) screen = SCR_SETUP;
        break;
    case SCR_UPDATE:
        if (phase == TOUCH_UP) after_update();
        break;
    case SCR_CRASH:
        if (phase == TOUCH_UP && x >= 30 && x < STAGE_W - 30) {
            if (y >= 192 + 84 && y < 192 + 118) crash_answer(1);
            if (y >= 192 + 126 && y < 192 + 160) crash_answer(0);
        }
        break;
    default:
        break;
    }
}

/* ── Input ───────────────────────────────────────────────────────────────── */

static void handle_input(const input_t *in)
{
    /* the stylus is always on the DS's bottom screen, the lower half of the stage */
    int sx = in->tx, sy = 192 + in->ty;
    int was_touching = touching;
    if (in->touch && !touching) {
        touching = 1;
        touch_x = sx;
        touch_y = sy;
        touch(TOUCH_DOWN, sx, sy);
    } else if (touching && in->touch) {
        touch_x = sx;
        touch_y = sy;
        touch(TOUCH_HELD, sx, sy);
    } else if (touching) {
        touching = 0;
        touch(TOUCH_UP, touch_x, touch_y);
    }
    if (in->down)
        dirty_all();
    else if (was_touching || touching) {
        /* a stroke in the drawing box only adds to what is already drawn */
        if (screen == SCR_ROOM && touching && in->touch && compose_stroking())
            d_stroke = 1;
        else if (screen == SCR_ROOM)
            d_bottom = 1;
        else
            dirty_all();
    }

    switch (screen) {
    case SCR_SETUP:
        if (in->down & BTN_A) setup_touch(TOUCH_UP, 70, JOIN_Y + 5);
        if (in->down & BTN_X) toggle_dark();
        if (in->down & BTN_START) quit = 1;
        break;
    case SCR_NAME:
        if (in->down & BTN_B) name_backspace();
        if (in->down & (BTN_A | BTN_START)) name_finish(1);
        break;
    case SCR_PAIR:
    case SCR_CONNECTING:
        if (in->down & (BTN_B | BTN_START)) {
            pair_cancel();
            chat_disconnect();
            screen = SCR_SETUP;
        }
        break;
    case SCR_UPDATE:
        if (in->down & (BTN_A | BTN_B | BTN_START)) after_update();
        break;
    case SCR_CRASH:
        if (in->down & BTN_A) crash_answer(1);
        if (in->down & BTN_B) crash_answer(0);
        break;
    case SCR_LOBBY:
        if (in->down & (BTN_B | BTN_START)) {
            chat_disconnect();
            screen = SCR_SETUP;
        }
        if (in->down & (BTN_UP | BTN_DOWN)) {
            room_shift_target = (in->down & BTN_DOWN) ? 32 : 0;
            sound_play(SND_SCROLL);
        }
        break;
    case SCR_ROOM:
        if (in->down & BTN_START) {
            leave_room();
            break;
        }
        if (in->down & BTN_A) {
            if (compose_send() == COMPOSE_SENT) send_composed();
        }
        if (in->down & BTN_B) {
            compose_backspace();
            sound_play(SND_KEY_UP);
        }
        if (in->down & BTN_X) {
            compose_clear();
            sound_play(SND_CLEAR);
        }
        if (in->down & BTN_L) compose_next_keyboard();
        if (in->down & BTN_R) compose_renew(log_current());
        if (in->down & BTN_UP) log_scroll(-1), sound_play(SND_SCROLL);
        if (in->down & BTN_DOWN) log_scroll(1), sound_play(SND_SCROLL);
        if (in->down & BTN_LEFT) compose_toggle_pen_size();
        if (in->down & BTN_RIGHT) compose_toggle_pen_mode();
        break;
    case SCR_CLOSED:
        if (in->down & (BTN_A | BTN_B | BTN_START)) screen = SCR_SETUP;
        break;
    default:
        break;
    }
}

/* ── Drawing ─────────────────────────────────────────────────────────────── */

static void draw_top_screen(void)
{
    stage_blit_region(assets_get(IMG_BACKGROUND), 0, 0, 256, 192, 0, 0, 0xFFFFFF, 255);
    log_draw();
}

static void draw_setup(void)
{
    /* the intro is pict.chat's HTML page: inverted, but not hue-flipped */
    stage_flip(0);
    stage_blit(assets_get(IMG_INTRO_BG), 0, 0, 0xFFFFFF, 255);
    image_t *logo = assets_get(IMG_LOGO);
    if (logo) stage_blit(logo, (STAGE_W - logo->w) / 2, 22, 0xFFFFFF, 255);
    stage_flip(1);
    center(76, 0x000000, "PictoChat Online for DS");
    center(100, 0x404040, "Public rooms are public and logged.");
    center(114, 0x404040, "Flagged messages go to moderators.");
    center(128, 0x404040, "Don't share private info. Be kind!");
    center(162, 0x707070, "pict.chat by ayunami2000");

    u32 c = dk(settings.color);
    ds_text(NAME_BOX_X, NAME_BOX_Y - 14, 0x000000, "Username:");
    gfx_fill(NAME_BOX_X, NAME_BOX_Y, 216, 18, c);
    gfx_fill(NAME_BOX_X + 1, NAME_BOX_Y + 1, 214, 16, 0xFBFBFB);
    ds_text(NAME_BOX_X + 5, NAME_BOX_Y + 3, settings.name[0] ? c : 0x9A9A9A,
            settings.name[0] ? settings.name : "Choose a name");
    ds_text(20, SWATCH_Y - 14, 0x000000, "Color:");
    for (int i = 0; i < 16; i++) {
        int sx = 20 + (i % 8) * 27, sy = SWATCH_Y + (i / 8) * 17;
        if (SWATCHES[i] == settings.color) gfx_fill(sx - 2, sy - 2, 28, 18, 0x000000);
        gfx_fill(sx, sy, 24, 14, dk(SWATCHES[i]));
    }
    gfx_fill(20, DARK_Y, 11, 11, 0x000000);
    gfx_fill(21, DARK_Y + 1, 9, 9, 0xFBFBFB);
    if (settings.dark) gfx_fill(23, DARK_Y + 3, 5, 5, 0x000000);
    ds_text(36, DARK_Y, 0x000000, "Dark Mode");
    button(64, JOIN_Y, 128, 26, "Join PictoChat", c, touching && in_rect(touch_x, touch_y, 64, JOIN_Y, 128, 26));
    if (status[0]) {
        int starts[3], lens[3];
        int n = text_wrap(status, 230, starts, lens, 3);
        for (int i = 0; i < n; i++)
            ds_text_n(13, 352 + i * 12, 0xC00000, status + starts[i], lens[i]);
    }
}

static void draw_name(void)
{
    stage_flip(0);
    stage_blit(assets_get(IMG_INTRO_BG), 0, 0, 0xFFFFFF, 255);
    stage_flip(1);
    center(70, 0x000000, "Type your name:");
    u32 c = dk(settings.color);
    gfx_fill(48, 88, 160, 22, c);
    gfx_fill(49, 89, 158, 20, 0xFBFBFB);
    int w = ds_width(name_edit);
    ds_text(128 - w / 2, 94, c, name_edit);
    if ((frame / 30) % 2 == 0) gfx_fill(128 - w / 2 + w + 1, 93, 1, 12, c);
    center(124, 0x404040, "Letters, numbers and _ (up to 10)");
    stage_blit(assets_get(IMG_BOTTOM_SCREEN), 0, 192, 0xFFFFFF, 255);
    /* just the keyboard part of the room screen */
    stage_blit_region(assets_get(IMG_DRAWUI), 18, 100, 238, 92, 18, 292, 0xFFFFFF, 255);
    if (name_shift)
        stage_blit_region(assets_get(name_shift == 1 ? IMG_SHIFT : IMG_CAPS), 18, 100, 202, 92, 18, 292, 0xFFFFFF, 255);
    ds_text(14, 212, 0x000000, "Press SEND or START when you're done.");
    if (name_pressed == 100) gfx_fill_alpha(225, 296, 31, 30, c, 102);
}

static void draw_lobby(int top, int bottom)
{
    if (top) draw_top_screen();
    if (!bottom) return;
    stage_blit(assets_get(IMG_BOTTOM_SCREEN), 0, 192, 0xFFFFFF, 255);
    for (int i = 0; i < 5; i++) {
        int ry = 224 + i * 32 - room_shift;
        stage_blit(assets_get(IMG_ROOM_A + i), 31, ry, 0xFFFFFF, 255);
        if (i < 4) {
            char n[8];
            snprintf(n, sizeof n, "%d/16", counts[i]);
            ds_text(161, 234 + i * 32 - room_shift, 0x000000, n);
        }
    }
    stage_blit(assets_get(IMG_CHOOSE), 0, 192, 0xFFFFFF, 255);
    stage_blit(assets_get(IMG_CHOOSE_MASK), 0, 192, dk(my_color), 255);
    image_t *s = assets_get(IMG_SCROLL);
    if (s) {
        /* the arrow flips once the list has scrolled */
        for (int y = 0; y < s->h; y++)
            stage_blit_region(s, 0, room_shift_target ? s->h - 1 - y : y, s->w, 1, 240, 344 + y, 0xFFFFFF, 255);
    }
    if (join_wait > 0) center(366, 0x404040, "Joining...");
}

static void draw_room(int top, int bottom)
{
    if (top) draw_top_screen();
    if (!bottom) return;
    stage_blit(assets_get(IMG_BOTTOM_SCREEN), 0, 192, 0xFFFFFF, 255);
    compose_draw(255);
    stage_blit(assets_get(IMG_CONNECTION), 1, 1, 0xFFFFFF, 255);
    if (room_index >= 0) stage_blit(assets_get(IMG_LETTER_A + room_index), 1, 175, 0xFFFFFF, 255);
}

static void draw_closed(void)
{
    if (closed_from == SCR_ROOM)
        draw_room(1, 1);
    else
        draw_lobby(1, 1);
    stage_blit(assets_get(IMG_CONNECTION_BAD), 1, 1, 0xFFFFFF, 255);
    stage_blit(assets_get(IMG_CONNECTION_CLOSED), 24, closed_y, 0xFFFFFF, 255);
}

/* A small activity line: the text and a row of dots */
static void spinner_text(int y, const char *text)
{
    int tw = ds_width(text);
    int dots = 6, gap = 6, total = tw + gap + dots * 6;
    int sx = (STAGE_W - total) / 2;
    ds_text(sx, y, 0x505050, text);
    for (int i = 0; i < dots; i++) {
        int on = (frame / 6) % dots == i;
        gfx_fill(sx + tw + gap + i * 6, y + 4, 3, 3, on ? dk(settings.color) : 0xC0C0C0);
    }
}

/* Captcha pairing: the code on the top screen, the QR code on the touch screen. */
static void draw_pairing(void)
{
    gfx_fill(0, 0, STAGE_W, STAGE_H, 0xFBFBFB);
    int cx = 10, cw = STAGE_W - 20, ty = 8;
    center(ty, 0x202020, "Join PictoChat");
    ty += 22;
    pair_state_t st = pair_state();
    if (st == PAIR_REQUESTING) {
        center(80, 0x404040, "Getting a code...");
    } else if (st == PAIR_FAILED) {
        int starts[6], lens[6];
        int n = text_wrap(pair_error(), cw, starts, lens, 6);
        for (int i = 0; i < n; i++)
            ds_text_n(cx, ty + i * 14, 0xC00000, pair_error() + starts[i], lens[i]);
    } else {
        const char *intro = "PictoChat asks for a captcha. On your phone or computer, open";
        int starts[3], lens[3];
        int n = text_wrap(intro, cw, starts, lens, 3);
        for (int i = 0; i < n; i++)
            ds_text_n(cx, ty + i * 14, 0x303030, intro + starts[i], lens[i]);
        ty += n * 14 + 6;
        const char *host = settings.pair;
        if (!strncmp(host, "https://", 8))
            host += 8;
        else if (!strncmp(host, "http://", 7))
            host += 7;
        char where[160];
        snprintf(where, sizeof where, "%s/pictochat", host);
        center(ty, 0x0059F3, where);
        ty += 22;
        center(ty, 0x303030, "and enter this code:");
        ty += 20;
        char spaced[32] = "";
        for (const char *c = pair_code(); *c; c++) {
            size_t l = strlen(spaced);
            spaced[l] = *c;
            spaced[l + 1] = *(c + 1) ? ' ' : 0;
            spaced[l + 2] = 0;
        }
        /* the code is drawn twice as big: each letter as 2x2 pixel blocks would need a second font, so the
         * letters are spread out and drawn in the player's colour instead */
        int cwid = ds_width(spaced);
        ds_text((STAGE_W - cwid) / 2, ty, settings.color, spaced);
        ds_text((STAGE_W - cwid) / 2 + 1, ty, settings.color, spaced);
        center(174, 0x707070, "Or scan the QR code below.");

        static uint8_t qr[qrcodegen_BUFFER_LEN_FOR_VERSION(6)], tmp[qrcodegen_BUFFER_LEN_FOR_VERSION(6)];
        static char qr_for[192];
        static int qr_ok;
        if (strcmp(qr_for, pair_url())) {
            snprintf(qr_for, sizeof qr_for, "%s", pair_url());
            qr_ok =
                qr_for[0] && qrcodegen_encodeText(qr_for, tmp, qr, qrcodegen_Ecc_LOW, 1, 6, qrcodegen_Mask_AUTO, true);
        }
        if (qr_ok) {
            int size = qrcodegen_getSize(qr), room = 192 - 50;
            int m = room / (size + 4);
            if (m > 5) m = 5;
            if (m >= 2) {
                int qw = (size + 4) * m, qx = (STAGE_W - qw) / 2, qy = 192 + 6 + (room - qw) / 2;
                gfx_fill(qx, qy, qw, qw, 0xFFFFFF);
                for (int j = 0; j < size; j++)
                    for (int i = 0; i < size; i++)
                        if (qrcodegen_getModule(qr, i, j)) gfx_fill(qx + (i + 2) * m, qy + (j + 2) * m, m, m, 0x000000);
            }
        }
        spinner_text(STAGE_H - 40, st == PAIR_DONE ? "Joining..." : "Waiting for the captcha...");
    }
    center(STAGE_H - 20, 0x707070, "B: Back");
}

static void draw_connecting(void)
{
    gfx_fill_alpha(0, 192 + 66, STAGE_W, 60, 0xFFFFFF, 220);
    const char *text = step == STEP_WIFI     ? "Connecting to Wi-Fi..."
                       : step == STEP_CRASH  ? "Sending the crash report..."
                       : step == STEP_UPDATE ? "Checking for updates..."
                                             : "Connecting to PictoChat...";
    spinner_text(192 + 86, text);
    center(192 + 104, 0x707070, "This takes a few seconds.");
}

static void draw_update(void)
{
    gfx_fill(0, 192, STAGE_W, 192, 0xFBFBFB);
    int starts[8], lens[8];
    int n = text_wrap(update_text, STAGE_W - 40, starts, lens, 8);
    int y = 192 + 60;
    center(y - 26, 0x202020, "Update available");
    for (int i = 0; i < n; i++, y += 14)
        ds_text_n(20, y, 0x404040, update_text + starts[i], lens[i]);
    center(192 + 150, 0x707070, "Tap to continue");
}

static void draw_crash(void)
{
    gfx_fill(0, 192, STAGE_W, 192, 0xFBFBFB);
    center(192 + 16, 0x202020, "PictoChat crashed last time");
    center(192 + 34, 0x404040, "Send a crash report to help fix it?");
    center(192 + 50, 0x707070, "The error and call stack, and your IP address.");
    center(192 + 64, 0x707070, "No chat, names or files.");
    button(30, 192 + 84, STAGE_W - 60, 34, "Send (A)", 0x2E8B57, 0);
    button(30, 192 + 126, STAGE_W - 60, 34, "Don't send (B)", 0x808080, 0);
}

static void draw_loading(void)
{
    gfx_fill(0, 0, STAGE_W, STAGE_H, 0xE8E8E8);
    center(80, 0x202020, "PictoChat for DS");
    center(100, 0x404040, "Loading...");
}

static input_t last_in;
static void draw(void)
{
    assets_tick();
    gfx_noclip();
    /* the room and the lobby draw each screen only when it changed; the other screens use both as one */
    int top = 1, bottom = 1;
    if (screen == SCR_ROOM || screen == SCR_LOBBY) top = d_top, bottom = d_bottom;
    if (screen == SCR_ROOM && !top && !bottom && d_stroke) {
        if (compose_draw_new()) {
            gfx_present(0, 1);
            d_stroke = 0;
            return;
        }
        bottom = 1;
    }
#ifdef DEBUG_INPUT
    cpuStartTiming(0);
#endif
    switch (screen) {
    case SCR_LOADING:
        draw_loading();
        break;
    case SCR_SETUP:
        draw_setup();
        break;
    case SCR_NAME:
        draw_name();
        break;
    case SCR_PAIR:
        draw_pairing();
        break;
    case SCR_CONNECTING:
        draw_setup(), draw_connecting();
        break;
    case SCR_UPDATE:
        draw_setup(), draw_update();
        break;
    case SCR_CRASH:
        draw_setup(), draw_crash();
        break;
    case SCR_LOBBY:
        draw_lobby(top, bottom);
        break;
    case SCR_ROOM:
        draw_room(top, bottom);
        break;
    case SCR_CLOSED:
        draw_closed();
        break;
    }
#ifdef DEBUG_INPUT
    {
        char d[64];
        snprintf(d, sizeof d, "d%lums s%d f%d rf%d ws%d ev%d", (unsigned long)(cpuEndTiming() / 33514), screen, frame,
                 dbg_rf, (int)ws_state(), dbg_events);
        gfx_fill(0, 0, 256, 12, 0xFFFFFF);
        ds_text(0, 0, 0xFF0000, d);
    }
#endif
    gfx_set_invert(stage_dark() && screen != SCR_PAIR); /* the QR code stays dark on light for phones */
    gfx_present(top, bottom);
    d_top = d_bottom = d_stroke = 0;
}

#ifdef AUTOTEST
/* A scripted run for trying the client in an emulator against tools/mock_server.py: pick a name, join the
 * first room, then write a message and a stroke and send it. -DAUTOTEST_MOCK for the mock server. */
static void autotest(void)
{
    static int t, room_frames;
    t++;
#ifdef AUTOTEST_UPDATE
    static int update_frames;
    if (screen == SCR_UPDATE && ++update_frames == 90) touch(TOUCH_UP, 128, 300); /* tap to continue */
#endif
#ifdef AUTOTEST_DARK
    if (screen == SCR_SETUP && t == 5) setup_touch(TOUCH_UP, 40, DARK_Y + 5);
#endif
    if (screen == SCR_SETUP && t == 10) {
        snprintf(settings.name, sizeof settings.name, "Tester");
#ifdef AUTOTEST_MOCK
        settings.captcha = 0; /* the mock server has none */
#endif
        setup_touch(TOUCH_UP, 70, JOIN_Y + 5);
        dirty_all();
    } else if (screen == SCR_LOBBY && join_wait == 0 && t > 20) {
        lobby_touch(TOUCH_UP, 40, 230);
        dirty_all();
    } else if (screen == SCR_ROOM) {
        room_frames++;
        dbg_rf = room_frames;
        if (room_frames == 100) {
            for (const char *p = "hi there!"; *p; p++) {
                char ch[2] = {*p, 0};
                compose_type(ch);
            }
            d_bottom = 1;
        }
        if (room_frames >= 120 && room_frames < 124) {
            /* a stroke, a few points per frame like the stylus gives, to try the incremental drawing */
            int i = room_frames - 120;
            if (i == 0) compose_touch(TOUCH_DOWN, 120, 240);
            for (int k = 1; k <= 8; k++)
                compose_touch(TOUCH_HELD, 120 + (i * 8 + k) * 3, 240 + ((i * 8 + k) % 6) * 6);
            if (compose_stroking()) d_stroke = 1;
        }
        if (room_frames == 124) {
            compose_touch(TOUCH_UP, 210, 246);
            d_bottom = 1;
        }
        if (room_frames == 800) {
            room_touch(TOUCH_DOWN, 240, 310);
            room_touch(TOUCH_UP, 240, 310);
            d_top = d_bottom = 1;
        }
    }
}
#endif

/* ── Main loop ───────────────────────────────────────────────────────────── */

static void update(void)
{
    frame++;
    switch (screen) {
    case SCR_LOADING:
        if (frame == 2) {
            if (assets_init() < 0) {
                snprintf(status, sizeof status, "The pictures are missing from this ROM.");
            } else {
                sound_init();
                log_reset();
                log_add_image(IMG_OPENING_MESSAGE);
                screen = SCR_SETUP;
            }
            dirty_all();
        }
        break;
    case SCR_PAIR:
        pair_tick();
        if (pair_state() == PAIR_DONE) {
            step = STEP_CHAT;
            step_wait = 3;
            screen = SCR_CONNECTING;
        }
        dirty_all();
        break;
    case SCR_UPDATE:
    case SCR_CRASH:
        dirty_all();
        break;
    case SCR_CONNECTING:
        if (step_wait > 0 && --step_wait == 0) run_step();
        dirty_all();
        break;
    case SCR_LOBBY:
        if (room_shift < room_shift_target) room_shift += 4, dirty_all();
        if (room_shift > room_shift_target) room_shift -= 4, dirty_all();
        if (join_wait > 0 && ++join_wait > 60 * 6) {
            join_wait = 0; /* the server ignores joins into full rooms or with a taken name */
            sound_play(SND_ERROR);
            dirty_all();
        }
        break;
    case SCR_ROOM:
        compose_update();
        if (frame % 30 == 0) d_bottom = 1; /* the cursor blinks */
        break;
    case SCR_CLOSED:
        if (closed_y > 254) closed_y -= 6, dirty_all();
        if (closed_y < 254) closed_y = 254;
        break;
    case SCR_NAME:
        if (frame % 30 == 0) dirty_all();
        break;
    default:
        break;
    }
    if (log_moving()) d_top = 1;
    log_update();
    if (screen != SCR_LOADING && screen != SCR_SETUP && screen != SCR_NAME) handle_events();
}

void app_run(void)
{
    srand(time(NULL));
    settings_load();
    mkdir("fat:/PictoChat", 0777);
    DSUPDATE_CrashInit("PictoChat", APP_VERSION, CRASH_DSN, "fat:/PictoChat/crash.bin");
    stage_set_dark(settings.dark);
    sound_volume(settings.volume * 127 / 100);
    if (!settings.color) settings.color = SWATCHES[rand() % 16];
    input_t in;
    while (!quit) {
        input_poll(&in);
        last_in = in;
#ifdef AUTOTEST
        autotest();
#endif
        handle_input(&in);
        update();
#ifdef DEBUG_INPUT
        if (frame % 20 == 0) d_top = 1;
#endif
        if (d_top || d_bottom || d_stroke)
            draw();
        else
            gfx_wait();
    }
    pair_cancel();
    chat_disconnect();
}
