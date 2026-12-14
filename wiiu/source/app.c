/* The screens: loading, setup (name and colour), captcha pairing, the room
 * list and the chat room itself. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <vpad/input.h>
#include <wiiuupdate.h>
#include "platform.h"
#include "app.h"
#include "assets.h"
#include "chat.h"
#include "compose.h"
#include "ds_room.h"
#include "font.h"
#include "gfx.h"
#include "input.h"
#include "msglog.h"
#include "net.h"
#include "pair.h"
#include "qrcodegen.h"
#include "settings.h"
#include "sound.h"
#include "stage.h"

#ifdef AUTOTEST
extern int autotest_quit;
void autotest_log(const char *fmt, ...);
#define TLOG(...) autotest_log(__VA_ARGS__)
#else
#define TLOG(...) ((void)0)
#endif

/* pict.chat's colour swatches */
static const u32 SWATCHES[16] = {
    0x61829a, 0xba4900, 0xfb0018, 0xfb8afb, 0xfb9200, 0xf3e300, 0xaafb00, 0x00fb00,
    0x00a238, 0x49db8a, 0x30baf3, 0x0059f3, 0x000092, 0x8a00d3, 0xd300eb, 0xfb0092,
};
static const char *const ROOM_IDS[5] = { "room_a", "room_b", "room_c", "room_d", "room_e" };

typedef enum { SCR_LOADING, SCR_SETUP, SCR_NAME, SCR_PAIR, SCR_CONNECTING, SCR_LOBBY, SCR_ROOM, SCR_CLOSED } screen_t;

static screen_t screen = SCR_LOADING;
static int frame;
static int quit;
static char status[192];        /* a message on the setup screen */
static char net_ip[16];
static int net_ok = -1;

/* the player as pict.chat knows them */
static char my_name[32];
static u32 my_color;

/* lobby and room */
static int counts[4];
static int room_shift, room_shift_target; /* lobby list scroll, 0 or 32 */
static int room_index = -1;               /* 0..4 while in a room */
static int left_room = -1;
static int layout = VIEW_BOTH;            /* the screen layout chosen with X / 2 */
static int unread;                        /* messages that arrived while the top screen was hidden */
static int private_room;
static int fade;                          /* 0..255 */
static int closed_y;
static screen_t closed_from;
static int ds_mode;  /* a local room for DS consoles, instead of pict.chat */
static int join_wait;                     /* frames since asking to join */

/* name entry */
static char name_edit[16];
static int name_shift;

/* pointer and touch */
static int cur_x, cur_y, cursor_visible, virtual_cursor;
static int touching, touch_pane, touch_screen;
static float touch_x, touch_y;

/* ── Helpers ─────────────────────────────────────────────────────────────── */

static void draw_side_panels(int which);
static void cycle_layout(void);
void ui_spinner_text(int x, int y, int w, int f, const char *text);

static int valid_name_char(int c) { return isalnum(c) || c == '_'; }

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

static int in_rect(float x, float y, int rx, int ry, int rw, int rh)
{
    return x >= rx && y >= ry && x < rx + rw && y < ry + rh;
}

/* ── Network ─────────────────────────────────────────────────────────────── */

static void begin_connect(void)
{
    if (ds_room_used()) {
        /* WD keeps the WiFi chip until the next boot */
        snprintf(status, sizeof status, "Please restart PictoChat to go online after a DS room.");
        sound_play(SND_ERROR);
        screen = SCR_SETUP;
        return;
    }
    ds_mode = 0;
    box_ds_tab(0);
    if (net_ok != 0) net_ok = net_start(net_ip, sizeof net_ip);
    if (net_ok != 0) {
        snprintf(status, sizeof status, "The Wii U is not connected to the Internet.");
        sound_play(SND_ERROR);
        screen = SCR_SETUP;
        return;
    }
    snprintf(my_name, sizeof my_name, "%s", settings.name);
    my_color = settings.color;
    status[0] = 0;
    if (settings.captcha) {
        pair_start(settings.pair);
        screen = SCR_PAIR;
    } else {
        chat_connect(settings.chat, settings.site);
        screen = SCR_CONNECTING;
    }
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
    fade = 0;
    room_index = -1;
    join_wait = 0;
}

/* ── DS Room: PictoChat for DS and 3DS consoles, over the WD wireless driver ── */

static int swatch_index(u32 color)
{
    for (int i = 0; i < 16; i++)
        if (SWATCHES[i] == color) return i;
    return 0;
}

/* The DS room: the lobby lists rooms A to D, and joining one starts hosting it */
static void begin_ds_room(void)
{
    chat_disconnect();
    snprintf(my_name, sizeof my_name, "%s", settings.name);
    my_color = settings.color;
    status[0] = 0;
    ds_mode = 1;
    box_ds_tab(1);
    room_shift = room_shift_target = 0;
    sound_play(SND_START_APP);
    enter_lobby();
}

#ifdef NETTEST
#include "libogc_compat.h"
/* The LAN bridge test: pict.chat stays online over a LAN adapter while a DS
 * Room runs. nt_main probes the Internet and counts the replies; DS Room A
 * starts once they come back. Logs go to OSReport, which only a dev tool reads. */
#include <stdarg.h>
#include <coreinit/debug.h>
static void nlog(const char *fmt, ...)
{
    char b[240];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    OSReport("nettest %u %s\n", (unsigned)(ticks_to_millisecs(gettime()) % 1000000), b);
}
static volatile int nt_ok;
static lwp_t nt_thread;
static u8 nt_stack[0x10000] __attribute__((aligned(32)));
static void *nt_main(void *arg)
{
    char ip[32] = "";
    int r = net_start(ip, sizeof ip);
    nlog("net_start %d ip %s", r, ip);
    for (int i = 0;; i++) {
        const char *url = i & 1 ? "https://pict.chat/" : "http://www.msftconnecttest.com/connecttest.txt";
        http_response res;
        memset(&res, 0, sizeof res);
        u64 t = gettime();
        int ret = http_request("GET", url, NULL, NULL, 0, &res, NULL);
        nlog("probe %d %s ret %d status %d %u ms %s | ds %d", i, i & 1 ? "https" : "http", ret, res.status,
             (unsigned)ticks_to_millisecs(gettime() - t), res.error, ds_room_active());
        if (res.status) nt_ok++;
        http_response_free(&res);
        ds_sleep_us(3000 * 1000);
    }
    return arg;
}

static int from_ds;
static int bridging(void) { return !ds_mode && ds_room_active(); }

static void nettest_step(void)
{
    static int started;
    if (!started) {
        started = 1;
        nlog("start");
        LWP_CreateThread(&nt_thread, nt_main, NULL, nt_stack, sizeof nt_stack, 40);
    }
    /* Once pict.chat is connected, host DS Room A next to it without leaving
     * pict.chat. The screen stays on pict.chat; both sides see each other. */
    static int tries;
    int online = !ds_mode && (screen == SCR_LOBBY || screen == SCR_ROOM);
    if (online && !ds_room_active() && nt_ok >= 2 && tries < 5 && frame % 300 == 0) {
        char why[96] = "";
        tries++;
        int r = ds_room_start(0, settings.name, swatch_index(settings.color), why, sizeof why);
        nlog("DS room A start (try %d, screen %d) -> %d active %d '%s'", tries, screen, r, ds_room_active(), why);
    }
    /* While bridged, this Wii U and the DSes get the DS-sized name tab */
    box_ds_tab(ds_mode || bridging());
}
#endif

static int poll_event(chat_event *ev)
{
#ifdef NETTEST
    from_ds = 0;
    while (bridging() && ds_room_poll(ev)) {
        if (ev->type == EV_PLAYER_JOINED || ev->type == EV_PLAYER_LEFT || ev->type == EV_MESSAGE) {
            from_ds = 1;
            return 1;
        }
    }
#endif
    return ds_mode ? ds_room_poll(ev) : chat_poll(ev);
}

static void send_message(const pc_msg *m)
{
    if (ds_mode) ds_room_send(m);
    else chat_send(m);
#ifdef NETTEST
    if (bridging()) ds_room_send(m);
#endif
}

static void handle_events(void)
{
    chat_event ev;
    while (poll_event(&ev)) {
        TLOG("event %d %s", ev.type, ev.name);
        switch (ev.type) {
        case EV_OPEN:
            chat_verify(my_name, my_color, settings.captcha ? pair_token() : "");
            break;
        case EV_NAME_VERIFIED:
            snprintf(my_name, sizeof my_name, "%s", ev.name);
            my_color = ev.color;
            snprintf(settings.name, sizeof settings.name, "%s", ev.name);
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
            fade = 0;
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
            if (stage_view() == VIEW_BOTTOM) unread++;
#ifdef NETTEST
            if (bridging() && !from_ds) ds_room_send(&ev.msg);
            if (!ds_mode && !from_ds) log_add_web_message(&ev.msg);
            else
#endif
            log_add_message(&ev.msg);
            pc_msg_free(&ev.msg);
            sound_play(SND_RECEIVE);
            break;
        case EV_LEFT_ROOM: /* the server moved us out */
            if (room_index >= 0 || left_room >= 0)
                log_add_banner(IMG_LEAVE_A + (room_index >= 0 ? room_index : left_room), my_name, 82);
            left_room = -1;
            if (screen == SCR_ROOM) enter_lobby();
            break;
        case EV_CLOSED:
            if (screen == SCR_CONNECTING || screen == SCR_PAIR) {
                /* pict.chat hangs up when it does not accept the captcha */
                snprintf(status, sizeof status, "PictoChat didn't let you in. The captcha may have expired, so please try again.");
                TLOG("refused: %s", ev.text);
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
    if (ds_mode) {
        ds_room_stop();
        log_add_banner(IMG_LEAVE_A + room_index, my_name, 82);
    } else {
        chat_leave();
    }
    sound_play(SND_LEAVE_ROOM);
    left_room = room_index;
    enter_lobby();
}

/* ── Touch handling per screen ───────────────────────────────────────────── */

#define NAME_BOX_X 20
#define NAME_BOX_Y 222
#define SWATCH_Y 262
#define DARK_Y 298
#define JOIN_Y 322
#define JOIN_X 14
#define DS_X 132
#define JOIN_W 110

static void toggle_dark(void)
{
    settings.dark = !settings.dark;
    stage_set_dark(settings.dark);
    settings_save();
    sound_play(SND_PEN);
}

static void setup_touch(int phase, float x, float y)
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
    if (in_rect(x, y, DS_X, JOIN_Y, JOIN_W, 26)) {
        begin_ds_room();
        return;
    }
    if (in_rect(x, y, JOIN_X, JOIN_Y, JOIN_W, 26)) {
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

static void name_touch(int phase, float x, float y)
{
    int key = keyboard_key_at(x, y);
    if (phase == TOUCH_DOWN) {
        name_pressed = key;
        if (key >= 0) sound_play(SND_KEY_DOWN);
        else if (in_rect(x, y, 225, 296, 31, 30)) name_pressed = 100;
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
    if (!strcmp(label, "BACKSPACE")) name_backspace();
    else if (!strcmp(label, "ENTER")) name_finish(1);
    else if (!strcmp(label, "SHIFT")) name_shift = name_shift == 1 ? 0 : 1;
    else if (!strcmp(label, "CAPS")) name_shift = name_shift == 2 ? 0 : 2;
    else if (label[0] && !label[1]) {
        name_type(label[0] == '-' && name_shift == 1 ? '_' : label[0]);
        if (name_shift == 1) name_shift = 0;
    } else {
        sound_play(SND_ERROR);
    }
}

static void lobby_touch(int phase, float x, float y)
{
    if (phase != TOUCH_UP || fade < 255 || join_wait > 0) return;
    if (!ds_mode && in_rect(x, y, 233, 337, 21, 21)) {
        room_shift_target = room_shift_target ? 0 : 32;
        sound_play(SND_SCROLL);
        return;
    }
    for (int i = 0; i < 5; i++) {
        int ry = 224 + i * 32 - room_shift;
        if (ry < 224 || ry + 32 > 352) continue;
        if (in_rect(x, y, 31, ry, 192, 32)) {
            if (ds_mode) {
                if (i == 4) return;
                if (ds_room_start(i, my_name, swatch_index(my_color), status, sizeof status) < 0) {
                    sound_play(SND_ERROR);
                    screen = SCR_SETUP;
                    return;
                }
                join_wait = 1;
                sound_play(SND_KEY_UP);
                return;
            }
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

static void room_touch(int phase, float x, float y)
{
    if (fade < 255) return;
    switch (compose_touch(phase, x, y)) {
    case COMPOSE_EXIT: leave_room(); break;
    case COMPOSE_SCROLL_UP: log_scroll(-1); break;
    case COMPOSE_SCROLL_DOWN: log_scroll(1); break;
    case COMPOSE_SCROLL_END: log_scroll_end(); break;
    case COMPOSE_SENT:
        chat_send(compose_last_sent());
        log_add_message(compose_last_sent());
        log_scroll_end();
        break;
    case COMPOSE_RENEW: compose_renew(log_current()); break;
    }
}

static void send_now(void)
{
    if (compose_send() == COMPOSE_SENT) {
        send_message(compose_last_sent());
        log_add_message(compose_last_sent());
        log_scroll_end();
    }
}

static void touch(int phase, float x, float y)
{
    switch (screen) {
    case SCR_SETUP: setup_touch(phase, x, y); break;
    case SCR_NAME: name_touch(phase, x, y); break;
    case SCR_LOBBY: lobby_touch(phase, x, y); break;
    case SCR_ROOM: room_touch(phase, x, y); break;
    case SCR_CLOSED:
        if (phase == TOUCH_UP) screen = SCR_SETUP;
        break;
    default: break;
    }
}

/* ── Input ───────────────────────────────────────────────────────────────── */

static void handle_keyboard(void)
{
    key_event k;
    while (input_key(&k)) {
        if (screen == SCR_NAME) {
            if (k.code == KEY_ENTER || k.code == KEY_KP_ENTER) name_finish(1);
            else if (k.code == KEY_ESC) name_finish(0);
            else if (k.code == KEY_BACKSPACE) name_backspace();
            else if (k.ch) name_type(k.ch);
        } else if (screen == SCR_ROOM && fade >= 255) {
            if (k.code == KEY_ENTER || k.code == KEY_KP_ENTER) {
                if (k.shift) compose_enter();
                else send_now();
            } else if (k.code == KEY_BACKSPACE) compose_backspace();
            else if (k.code == KEY_ESC) leave_room();
            else if (k.code == KEY_DELETE) {
                compose_clear();
                sound_play(SND_CLEAR);
            }
            else if (k.code == KEY_UP) send_now();
            else if (k.code == KEY_DOWN) compose_renew(log_current());
            else if (k.code == KEY_LEFT) compose_toggle_pen_size();
            else if (k.code == KEY_RIGHT) compose_toggle_pen_mode();
            else if (k.code == KEY_PAGEUP) log_scroll(-1);
            else if (k.code == KEY_PAGEDOWN) log_scroll(1);
            else if (k.code == KEY_END) log_scroll_end();
            else if (k.code == KEY_TAB) compose_next_keyboard();
            else if (k.code == KEY_F1) cycle_layout();
            else if (k.ch && k.ch != '\n' && k.ch != '\t' && k.ch != '\b' && k.ch != 0x1b) {
                char s[2] = { k.ch, 0 };
                compose_type(s);
                sound_play(SND_KEY_UP);
            }
        } else if (screen == SCR_SETUP) {
            if (k.code == KEY_ENTER || k.code == KEY_KP_ENTER) setup_touch(TOUCH_UP, JOIN_X + 5, JOIN_Y + 5);
        }
    }
}

static void handle_input(const input_t *in)
{
    /* the pointer: GamePad touch or Wii Remote; otherwise the D-Pad steers a cursor */
    if (in->pointer) {
        cur_x = in->px;
        cur_y = in->py;
        cursor_visible = !in->touch; /* a finger needs no hand on the screen */
        virtual_cursor = 0;
    } else if ((in->held & BTN_DIRS) && !in->touch_mode) {
        static int speed;
        speed = speed < 12 ? speed + 1 : 12;
        int step = 2 + speed / 2;
        if (!virtual_cursor) {
            virtual_cursor = 1;
            speed = 0;
            step = 0;
            if (!cursor_visible) {
                int sx, sy, sw, sh;
                stage_rect(&sx, &sy, &sw, &sh);
                cur_x = sx + sw / 2;
                cur_y = sy + sh * 3 / 4;
            }
        }
        if (in->held & BTN_LEFT) cur_x -= step;
        if (in->held & BTN_RIGHT) cur_x += step;
        if (in->held & BTN_UP) cur_y -= step;
        if (in->held & BTN_DOWN) cur_y += step;
        if (cur_x < 0) cur_x = 0;
        if (cur_y < 0) cur_y = 0;
        if (cur_x >= SW) cur_x = SW - 1;
        if (cur_y >= SH) cur_y = SH - 1;
        cursor_visible = 1;
    } else if (!virtual_cursor || in->touch_mode) {
        cursor_visible = 0;
        virtual_cursor = 0;
    }

    /* a finger on the GamePad goes through the GamePad's layout, a pointer through the TV's */
    float sx, sy;
    if ((in->down & BTN_A) && (cursor_visible || in->touch)) {
        touch_screen = in->touch ? SCREEN_GAMEPAD : SCREEN_TV;
        touch_pane = stage_from_screen(touch_screen, cur_x, cur_y, -1, &sx, &sy);
        touching = 1;
        touch_x = sx;
        touch_y = sy;
        touch(TOUCH_DOWN, sx, sy);
    } else if (touching && (in->held & BTN_A)) {
        stage_from_screen(touch_screen, cur_x, cur_y, touch_pane, &sx, &sy);
        touch_x = sx;
        touch_y = sy;
        touch(TOUCH_HELD, sx, sy);
    } else if (touching) {
        touching = 0;
        touch(TOUCH_UP, touch_x, touch_y);
    }

    /* buttons */
    switch (screen) {
    case SCR_SETUP:
        if (in->down & BTN_PLUS) setup_touch(TOUCH_UP, JOIN_X + 5, JOIN_Y + 5);
        if (in->down & BTN_MINUS) setup_touch(TOUCH_UP, DS_X + 5, JOIN_Y + 5);
        if (in->down & BTN_1) toggle_dark();
        if (in->down & BTN_2) cycle_layout();
        if (in->down & BTN_HOME) quit = 1;
        break;
    case SCR_NAME:
        if (in->down & BTN_B) name_backspace();
        if (in->down & BTN_PLUS) name_finish(1);
        if (in->down & BTN_HOME) name_finish(0);
        if (in->down & BTN_2) cycle_layout();
        break;
    case SCR_PAIR:
    case SCR_CONNECTING:
        if (in->down & BTN_2) cycle_layout();
        if (in->down & (BTN_B | BTN_HOME)) {
            pair_cancel();
            chat_disconnect();
            screen = SCR_SETUP;
        }
        break;
    case SCR_LOBBY:
        if (in->down & (BTN_HOME | BTN_B)) {
            chat_disconnect();
            ds_mode = 0;
            box_ds_tab(0);
            screen = SCR_SETUP;
        }
        if (in->down & BTN_2) cycle_layout();
        if (!ds_mode && (in->pointer || in->touch_mode) && (in->down & (BTN_UP | BTN_DOWN))) {
            room_shift_target = (in->down & BTN_DOWN) ? 32 : 0;
            sound_play(SND_SCROLL);
        }
        break;
    case SCR_ROOM:
        if (fade < 255) break;
        if (in->down & BTN_HOME) leave_room();
        if (in->down & BTN_B) {
            compose_backspace();
            sound_play(SND_KEY_UP);
        }
        if (in->down & BTN_PLUS) send_now();
        if (in->down & BTN_MINUS) {
            compose_clear();
            sound_play(SND_CLEAR);
        }
        if (in->down & BTN_1) compose_next_keyboard();
        if (in->down & BTN_2) cycle_layout();
        if ((in->pointer || in->touch_mode) && (in->down & BTN_UP)) log_scroll(-1), sound_play(SND_SCROLL);
        if ((in->pointer || in->touch_mode) && (in->down & BTN_DOWN)) log_scroll(1), sound_play(SND_SCROLL);
        if ((in->pointer || in->touch_mode) && (in->down & BTN_LEFT)) compose_toggle_pen_size();
        if ((in->pointer || in->touch_mode) && (in->down & BTN_RIGHT)) compose_toggle_pen_mode();
        break;
    case SCR_CLOSED:
        if (in->down & (BTN_A | BTN_B | BTN_PLUS)) screen = SCR_SETUP;
        if (in->down & BTN_2) cycle_layout();
        if (in->down & BTN_HOME) quit = 1;
        break;
    default:
        if (in->down & BTN_HOME) quit = 1;
        break;
    }
}

/* ── Drawing ─────────────────────────────────────────────────────────────── */

static void draw_top_screen(void)
{
    stage_blit_region(img[IMG_BACKGROUND], 0, 0, 256, 192, 0, 0, 0xFFFFFF, 255);
    log_draw();
}

static void draw_setup(void)
{
    /* the intro is pict.chat's HTML page: inverted, but not hue-flipped */
    stage_flip(0);
    stage_blit(img[IMG_INTRO_BG], 0, 0, 0xFFFFFF, 255);
    if (img[IMG_LOGO]) stage_blit(img[IMG_LOGO], (STAGE_W - img[IMG_LOGO]->w) / 2, 22, 0xFFFFFF, 255);
    stage_flip(1);
    center(76, 0x000000, "PictoChat Online for Wii U");
    center(100, 0x404040, "Public rooms are public and logged.");
    center(114, 0x404040, "Flagged messages go to moderators.");
    center(128, 0x404040, "Don't share private info. Be kind!");
    center(162, 0x707070, "pict.chat by ayunami2000");

    u32 c = dk(settings.color);
    ds_text(NAME_BOX_X, NAME_BOX_Y - 14, 0x000000, "Username:");
    gfx_fill(NAME_BOX_X, NAME_BOX_Y, 216, 18, c);
    gfx_fill(NAME_BOX_X + 1, NAME_BOX_Y + 1, 214, 16, 0xFBFBFB);
    ds_text(NAME_BOX_X + 5, NAME_BOX_Y + 3, settings.name[0] ? c : 0x9A9A9A, settings.name[0] ? settings.name : "Choose a name");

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
    button(JOIN_X, JOIN_Y, JOIN_W, 26, "Join PictoChat", c, touching && in_rect(touch_x, touch_y, JOIN_X, JOIN_Y, JOIN_W, 26));
    button(DS_X, JOIN_Y, JOIN_W, 26, "DS Room", c, touching && in_rect(touch_x, touch_y, DS_X, JOIN_Y, JOIN_W, 26));
    if (status[0]) {
        int starts[3], lens[3];
        int n = text_wrap(FONT_DS, 10, status, 230, starts, lens, 3);
        for (int i = 0; i < n; i++) ds_text_n(13, 352 + i * 12, 0xC00000, status + starts[i], lens[i]);
    }
}

static void draw_name(void)
{
    stage_flip(0);
    stage_blit(img[IMG_INTRO_BG], 0, 0, 0xFFFFFF, 255);
    stage_flip(1);
    center(70, 0x000000, "Type your name:");
    u32 c = dk(settings.color);
    gfx_fill(48, 88, 160, 22, c);
    gfx_fill(49, 89, 158, 20, 0xFBFBFB);
    int w = ds_width(name_edit);
    ds_text(128 - w / 2, 94, c, name_edit);
    if ((frame / 30) % 2 == 0) gfx_fill(128 - w / 2 + w + 1, 93, 1, 12, c);
    center(124, 0x404040, "Letters, numbers and _ (up to 10)");

    stage_blit(img[IMG_BOTTOM_SCREEN], 0, 192, 0xFFFFFF, 255);
    /* just the keyboard part of the room screen */
    stage_blit_region(img[IMG_DRAWUI], 18, 100, 238, 92, 18, 292, 0xFFFFFF, 255);
    if (name_shift) stage_blit_region(img[name_shift == 1 ? IMG_SHIFT : IMG_CAPS], 18, 100, 202, 92, 18, 292, 0xFFFFFF, 255);
    ds_text(24, 220, 0x000000, "Press SEND or + when you're done.");
    if (name_pressed == 100) gfx_fill_alpha(225, 296, 31, 30, c, 102);
}

static void draw_lobby(void)
{
    draw_top_screen();
    stage_blit(img[IMG_BOTTOM_SCREEN], 0, 192, 0xFFFFFF, 255);
    int a = fade;
    for (int i = 0; i < (ds_mode ? 4 : 5); i++) {
        int ry = 224 + i * 32 - room_shift;
        stage_blit(img[IMG_ROOM_A + i], 31, ry, 0xFFFFFF, a);
        if (i < 4 && !ds_mode) {
            char n[8];
            snprintf(n, sizeof n, "%d/16", counts[i]);
            ds_text(161, 234 + i * 32 - room_shift, 0x000000, n);
        }
    }
    stage_blit(img[IMG_CHOOSE], 0, 192, 0xFFFFFF, a);
    stage_blit(img[IMG_CHOOSE_MASK], 0, 192, dk(my_color), a);
    if (img[IMG_SCROLL] && !ds_mode) {
        /* the arrow flips once the list has scrolled */
        image_t *s = img[IMG_SCROLL];
        for (int y = 0; y < s->h; y++)
            stage_blit_region(s, 0, room_shift_target ? s->h - 1 - y : y, s->w, 1, 240, 344 + y, 0xFFFFFF, a);
    }
    if (join_wait > 0) center(366, 0x404040, "Joining...");
}

static void draw_room(void)
{
    draw_top_screen();
    stage_blit(img[IMG_BOTTOM_SCREEN], 0, 192, 0xFFFFFF, 255);
    compose_draw(fade);
    stage_blit(img[IMG_CONNECTION], 1, 1, 0xFFFFFF, fade);
    if (room_index >= 0) stage_blit(img[IMG_LETTER_A + room_index], 1, 175, 0xFFFFFF, fade);
}

static void draw_closed(void)
{
    if (closed_from == SCR_ROOM) draw_room();
    else draw_lobby();
    stage_blit(img[IMG_CONNECTION_BAD], 1, 1, 0xFFFFFF, 255);
    stage_blit(img[IMG_CONNECTION_CLOSED], 24, closed_y, 0xFFFFFF, 255);
}

static void draw_pairing_overlay(void)
{
    int x, y, w, h;
    stage_rect(&x, &y, &w, &h);
    gfx_fill_alpha(x, y, w, h, 0xFFFFFF, 235);
    int cx = x + 14, cw = w - 28, ty = y + 22;
    text_draw_center(FONT_REGULAR, 22, x, ty, w, 0x202020, "Join PictoChat");
    ty += 42;
    pair_state_t st = pair_state();
    if (st == PAIR_REQUESTING) {
        text_draw_center(FONT_REGULAR, 16, x, ty, w, 0x404040, "Getting a code...");
    } else if (st == PAIR_FAILED) {
        int starts[6], lens[6];
        int n = text_wrap(FONT_REGULAR, 16, pair_error(), cw, starts, lens, 6);
        for (int i = 0; i < n; i++) text_draw_n(FONT_REGULAR, 16, cx, ty + i * 25, 0xC00000, pair_error() + starts[i], lens[i]);
        text_draw_center(FONT_REGULAR, 14, x, y + h - 40, w, 0x606060, "Press B to go back.");
    } else {
        const char *intro = "PictoChat asks for a captcha. On your phone or computer, open";
        int starts[4], lens[4];
        int n = text_wrap(FONT_REGULAR, 15, intro, cw, starts, lens, 4);
        for (int i = 0; i < n; i++) text_draw_n(FONT_REGULAR, 15, cx, ty + i * 23, 0x303030, intro + starts[i], lens[i]);
        ty += n * 23 + 6;
        const char *host = settings.pair;
        if (!strncmp(host, "https://", 8)) host += 8;
        else if (!strncmp(host, "http://", 7)) host += 7;
        char where[160];
        snprintf(where, sizeof where, "%s/pictochat", host);
        text_draw_center(FONT_REGULAR, 16, x, ty, w, 0x0059F3, where);
        ty += 30;
        text_draw_center(FONT_REGULAR, 15, x, ty, w, 0x303030, "and enter this code:");
        ty += 28;
        char spaced[32] = "";
        for (const char *c = pair_code(); *c; c++) {
            size_t l = strlen(spaced);
            spaced[l] = *c;
            spaced[l + 1] = *(c + 1) ? ' ' : 0;
            spaced[l + 2] = 0;
        }
        text_draw_center(FONT_REGULAR, 36, x, ty, w, settings.color, spaced);
        ty += 62;

        /* or scan the QR code */
        static uint8_t qr[qrcodegen_BUFFER_LEN_FOR_VERSION(6)], tmp[qrcodegen_BUFFER_LEN_FOR_VERSION(6)];
        static char qr_for[192];
        static int qr_ok;
        if (strcmp(qr_for, pair_url())) {
            snprintf(qr_for, sizeof qr_for, "%s", pair_url());
            qr_ok = qr_for[0] && qrcodegen_encodeText(qr_for, tmp, qr, qrcodegen_Ecc_LOW, 1, 6, qrcodegen_Mask_AUTO, true);
        }
        if (qr_ok) {
            int size = qrcodegen_getSize(qr), room = y + h - 34 - ty;
            int m = room / (size + 4);
            if (m > 5) m = 5;
            if (m >= 2) {
                int qw = (size + 4) * m, qx = x + (w - qw) / 2;
                gfx_fill(qx, ty, qw, qw, 0xFFFFFF);
                for (int j = 0; j < size; j++)
                    for (int i = 0; i < size; i++)
                        if (qrcodegen_getModule(qr, i, j)) gfx_fill(qx + (i + 2) * m, ty + (j + 2) * m, m, m, 0x000000);
            }
        }
        ui_spinner_text(x, y + h - 30, w, frame, st == PAIR_DONE ? "Joining..." : "Waiting for the captcha...");
    }
}

/* A small activity line at the bottom of the overlay */
void ui_spinner_text(int x, int y, int w, int f, const char *text)
{
    static const char *const DOTS[4] = { "", ".", "..", "..." };
    (void)DOTS;
    int tw = text_width(FONT_REGULAR, 14, text);
    int dots = 6, gap = 10, total = tw + gap + dots * 8;
    int sx = x + (w - total) / 2;
    text_draw(FONT_REGULAR, 14, sx, y, 0x505050, text);
    for (int i = 0; i < dots; i++) {
        int on = (f / 6) % dots == i;
        gfx_fill(sx + tw + gap + i * 8, y + 10, 4, 4, on ? settings.color : 0xC0C0C0);
    }
}

static void draw_connecting_overlay(void)
{
    int x, y, w, h;
    stage_rect(&x, &y, &w, &h);
    gfx_fill_alpha(x, y + h / 2 - 40, w, 80, 0xFFFFFF, 220);
    ui_spinner_text(x, y + h / 2 - 10, w, frame, "Connecting to PictoChat...");
}

/* ── Update popup ────────────────────────────────────────────────────────── */

static wiiuupdate_popup update_pop;
static int update_open;

static void draw_update_popup(void)
{
    const wiiuupdate_popup *p = &update_pop;
    int w = 440, h = p->progress >= 0 || p->detail[0] ? 150 : 124;
    int x = (SW - w) / 2, y = (SH - h) / 2;
    gfx_fill_alpha(0, 0, SW, SH, 0x000000, 110);
    gfx_frame(x, y, w, h, 6, 0xFBFBFB, settings.color, 2);
    text_draw_center(FONT_REGULAR, 18, x, y + 14, w, 0x202020, p->title);
    text_draw_center(FONT_REGULAR, 14, x, y + 50, w, 0x404040, p->text);
    int row = y + 78;
    if (p->progress >= 0) {
        gfx_fill(x + 40, row + 4, w - 80, 10, 0xC8C8C8);
        gfx_fill(x + 40, row + 4, (w - 80) * p->progress / 100, 10, settings.color);
        row += 26;
    } else if (p->detail[0]) {
        text_draw_center(FONT_REGULAR, 14, x, row, w, 0x30BAF3, p->detail);
        row += 26;
    }
    text_draw_center(FONT_REGULAR, 14, x, row + 8, w, 0x606060, p->hint);
}

static void draw_loading(void)
{
    gfx_fill(0, 0, SW, SH, 0xE8E8E8);
    int p = assets_progress();
    text_draw_center(FONT_REGULAR, 26, 0, SH / 2 - 70, SW, 0x202020, "PictoChat for Wii U");
    if (p < 0) {
        int starts[4], lens[4];
        const char *e = assets_error();
        int n = text_wrap(FONT_REGULAR, 16, e, SW - 120, starts, lens, 4);
        for (int i = 0; i < n; i++)
            text_draw_n(FONT_REGULAR, 16, 60, SH / 2 - 10 + i * 25, 0xC00000, e + starts[i], lens[i]);
        text_draw_center(FONT_REGULAR, 14, 0, SH - 60, SW, 0x606060, "Press A to try again, or HOME to quit.");
        return;
    }
    text_draw_center(FONT_REGULAR, 15, 0, SH / 2 - 20, SW, 0x404040, "Loading...");
    int bw = SW / 2, bx = (SW - bw) / 2, by = SH / 2 + 20;
    gfx_fill(bx, by, bw, 10, 0xC8C8C8);
    gfx_fill(bx, by, bw * p / 100, 10, 0x30BAF3);
}

/* Control hints: pairs of button and action */
static const char *const ROOM_HINTS[] = {
    "Touch", "Draw / type", "B", "Backspace", "+", "Send", "-", "Clear", "Y / 1", "Keyboard", "X / 2", "Layout",
    "Up/Down", "Scroll", "HOME", "Leave",
};
static const char *const LOBBY_HINTS[] = { "Touch", "Select", "X / 2", "Layout", "B", "Back", "HOME", "Back" };
static const char *const MENU_HINTS[] = { "Touch", "Select", "X / 2", "Layout", "B", "Back", "HOME", "Quit" };
static const char *const SETUP_HINTS[] = { "Touch", "Select", "+", "Join", "-", "DS Room", "Y / 1", "Dark Mode", "X / 2", "Layout", "HOME", "Quit" };

static const char *const *hints_for_screen(int *count)
{
    if (screen == SCR_ROOM) { *count = 16; return ROOM_HINTS; }
    if (screen == SCR_LOBBY) { *count = 8; return LOBBY_HINTS; }
    if (screen == SCR_SETUP) { *count = 12; return SETUP_HINTS; }
    *count = 8;
    return MENU_HINTS;
}

/* One hint: a white key chip and its action; returns the width used */
static void draw_hint(int x, int y, int max_w, const char *key, const char *action)
{
    int kw = text_width(FONT_BOLD, 13, key) + 12;
    gfx_round(x, y + 1, kw, 19, 4, 0xFFFFFF);
    text_draw(FONT_BOLD, 13, x + 6, y - 1, 0x202020, key);
    text_draw_fit(FONT_BOLD, 13, x + kw + 7, y - 1, max_w - kw - 7, 0xFFFFFF, action);
}

static int in_chat(void) { return screen == SCR_LOBBY || screen == SCR_ROOM || screen == SCR_CLOSED; }

static int status_height(void)
{
    if (!in_chat()) return 24;
    return 50 + (screen == SCR_ROOM && room_index >= 0 ? 24 : 0) + (unread && stage_view() == VIEW_BOTTOM ? 28 : 0);
}

/* Who and where, and the layout, from (x, y) down; returns the y after it */
static int draw_status(int x, int y, int w)
{
    if (in_chat()) {
        gfx_fill(x, y + 5, 12, 12, my_color);
        gfx_fill(x, y + 5, 12, 1, 0xFFFFFF);
        text_draw_fit(FONT_BOLD, 15, x + 18, y, w - 18, 0xFFFFFF, my_name);
        y += 26;
        if (screen == SCR_ROOM && room_index >= 0) {
            char r[48];
            if (private_room) snprintf(r, sizeof r, "Private room");
            else snprintf(r, sizeof r, "Chat Room %c", 'A' + room_index);
            text_draw_fit(FONT_BOLD, 15, x, y, w, 0xE0E0E0, r);
            y += 24;
        }
        if (unread && stage_view() == VIEW_BOTTOM) {
            char n[48];
            snprintf(n, sizeof n, unread == 1 ? "1 new message" : "%d new messages", unread);
            gfx_round(x - 4, y + 1, text_width(FONT_BOLD, 14, n) + 8, 22, 4, my_color);
            text_draw(FONT_BOLD, 14, x, y, 0xFFFFFF, n);
            y += 28;
        }
    }
    text_draw_fit(FONT_BOLD, 13, x, y + 1, w, 0xB0B0B0, stage_view_name(stage_view()));
    return y + 24;
}

/* Hints flowing left to right at their own widths inside x0..x1, from y down to y1 */
static void draw_hint_flow(int x0, int x1, int y, int y1, const char *const *hints, int count)
{
    int hx = x0;
    for (int i = 0; i < count; i += 2) {
        int hw = text_width(FONT_BOLD, 13, hints[i]) + 12 + 7 + text_width(FONT_BOLD, 13, hints[i + 1]);
        if (hw > x1 - x0) hw = x1 - x0;
        if (hx + hw > x1 && hx > x0) {
            hx = x0;
            y += 26;
        }
        if (y + 22 > y1) return;
        draw_hint(hx, y, hw, hints[i], hints[i + 1]);
        hx += hw + 14;
    }
}

/* The selected screen's picture around the stage: the tiled background, the
 * frames of the panes, the name and the controls */
static void draw_side_panels(int which)
{
    const layout_t *l = stage_layout(which);
    /* the background is drawn once per layout and copied in every frame */
    static u32 *background[2];
    static layout_t background_for[2];
    static int background_ok[2];
    if (!background[which]) background[which] = malloc(852 * 480 * 4);
    if (!background_ok[which] || memcmp(&background_for[which], l, sizeof *l) || !background[which]) {
        if (img[IMG_BODY_BG]) {
            for (int ty = 0; ty < SH; ty += img[IMG_BODY_BG]->h)
                for (int tx = 0; tx < SW; tx += img[IMG_BODY_BG]->w) gfx_blit(img[IMG_BODY_BG], tx, ty);
        } else {
            gfx_fill(0, 0, SW, SH, 0xD8D8D8);
        }
        for (int i = 0; i < l->npanes; i++) {
            const pane_t *p = &l->pane[i];
            gfx_fill(p->x - 1, p->y - 1, p->w + 2, 1, 0x000000);
            gfx_fill(p->x - 1, p->y + p->h, p->w + 2, 1, 0x000000);
            gfx_fill(p->x - 1, p->y, 1, p->h, 0x000000);
            gfx_fill(p->x + p->w, p->y, 1, p->h, 0x000000);
        }
        if (background[which]) {
            memcpy(background[which], canvas, SW * SH * 4);
            background_for[which] = *l;
            background_ok[which] = 1;
        }
    } else {
        memcpy(canvas, background[which], SW * SH * 4);
    }

    int count;
    const char *const *hints = hints_for_screen(&count);

    if (!l->sides) {
        /* one box: the name and the layout, then the controls */
        int bx = l->hud_x, by = l->hud_y, bw = l->hud_w, bh = l->hud_h;
        if (bw < 60 || bh < 40) return;
        gfx_fill_alpha(bx, by, bw, bh, 0x000000, 175);
        if (bw >= 400) {
            int col = 136;
            draw_status(bx + 10, by + 8, col - 20);
            draw_hint_flow(bx + col, bx + bw - 8, by + 8, by + bh - 4, hints, count);
        } else {
            int y = draw_status(bx + 10, by + 8, bw - 20);
            draw_hint_flow(bx + 10, bx + bw - 8, y, by + bh - 4, hints, count);
        }
        return;
    }

    /* the side panels sit on a dark overlay so the text stands out from the stripes */
    const pane_t *p = &l->pane[0];
    int x = p->x, y = p->y, w = p->w;
    int left = x - 16, right = SW - (x + w) - 16;
    int pw = left - 20, top = y > 16 ? y : 16;
    gfx_fill_alpha(8, top, left, 52 + status_height(), 0x000000, 175);
    text_draw(FONT_BOLD, 18, 18, top + 10, 0xFFFFFF, "PictoChat");
    draw_status(18, top + 44, pw);

    int rx = x + w + 8;
    gfx_fill_alpha(rx, top, right, 62 + count / 2 * 26, 0x000000, 175);
    rx += 10;
    pw = right - 20;
    text_draw(FONT_BOLD, 18, rx, top + 10, 0xFFFFFF, "Controls");
    for (int i = 0; i < count; i += 2) draw_hint(rx, top + 46 + i / 2 * 26, pw, hints[i], hints[i + 1]);
}

/* Which layouts a screen can use: the setup screens need both DS screens, and
 * the pairing overlay needs a single picture of both */
static int view_allowed(int v)
{
    if (screen == SCR_PAIR || screen == SCR_CONNECTING) return v == VIEW_BOTH || v == VIEW_TALL || v == VIEW_TALL_FLIP;
    if (in_chat()) return 1;
    return v != VIEW_TOP && v != VIEW_BOTTOM;
}

static void cycle_layout(void)
{
    int v = stage_view();
    do v = (v + 1) % VIEW_COUNT;
    while (!view_allowed(v));
    layout = v;
    settings.layout = v;
    settings_save();
    sound_play(SND_SCROLL);
}

static void apply_view(void)
{
    int want = view_allowed(layout) ? layout : VIEW_BOTH;
    if (stage_view() != want) {
        stage_set_view(want);
        input_set_gamepad_turn(stage_gamepad_turn());
    }
    if (want != VIEW_BOTTOM) unread = 0;
}

static void fill_view(gfx_view *v, int which, unsigned serial, int panes)
{
    const layout_t *l = stage_layout(which);
    memset(v, 0, sizeof *v);
    v->canvas = stage_canvas(which);
    v->w = l->w;
    v->h = l->h;
    v->rot = l->rot;
    v->serial = serial;
    v->npanes = panes ? l->npanes : 0;
    for (int i = 0; i < v->npanes; i++) {
        v->pane[i].sy = l->pane[i].sy;
        v->pane[i].sh = l->pane[i].sh;
        v->pane[i].x = l->pane[i].x;
        v->pane[i].y = l->pane[i].y;
        v->pane[i].w = l->pane[i].w;
        v->pane[i].h = l->pane[i].h;
    }
}

static void draw(void)
{
    apply_view();
    static int last_screen = -1;
    if (screen != last_screen) TLOG("screen %d", screen), last_screen = screen;
#ifdef AUTOTEST
    {
        static u64 t0;
        if (frame % 120 == 0) {
            u64 now = gettime();
            if (t0) TLOG("fps %d", (int)(120000 / (ticks_to_millisecs(now - t0) + 1)));
            t0 = now;
        }
    }
#endif
    static unsigned serial[2];
    static char last_key[2][96];
    gfx_view views[2];
    if (screen == SCR_LOADING) {
        draw_loading();
        last_key[SCREEN_TV][0] = 0;
        fill_view(&views[0], SCREEN_TV, ++serial[SCREEN_TV], 0);
        views[0].w = SW;
        views[0].h = SH;
        views[0].rot = 0;
        gfx_stage(NULL, 0, 0, 0);
        gfx_present(&views[0], NULL);
        return;
    }
#ifdef AUTOTEST
    u64 ts = gettime();
#endif
    stage_begin();
    switch (screen) {
    case SCR_SETUP: draw_setup(); break;
    case SCR_NAME: draw_name(); break;
    case SCR_PAIR:
    case SCR_CONNECTING: draw_setup(); break;
    case SCR_LOBBY: draw_lobby(); break;
    case SCR_ROOM: draw_room(); break;
    case SCR_CLOSED: draw_closed(); break;
    default: break;
    }
    stage_end();

    /* Each screen's picture holds the side panels (and overlays); it only goes to
     * the GPU when it changes. The stage is scaled by the GPU on top of it. */
    int overlay = screen == SCR_PAIR || screen == SCR_CONNECTING || update_open;
    int cpu_stage = overlay;
    int screens = stage_mirrored() ? 1 : 2;
    for (int s = 0; s < screens; s++) {
        char key[96];
        snprintf(key, sizeof key, "%d %d %s %06x %d %d %d %d %d", s, screen, my_name, (unsigned)my_color, room_index,
                 private_room, stage_view(), unread, stage_dark());
        if (cpu_stage || strcmp(key, last_key[s])) {
            snprintf(last_key[s], sizeof last_key[s], "%s", cpu_stage ? "" : key);
            stage_select(s);
            draw_side_panels(s);
            if (cpu_stage) stage_present();
            if (screen == SCR_PAIR) draw_pairing_overlay();
            else if (screen == SCR_CONNECTING) draw_connecting_overlay();
            if (update_open) draw_update_popup();
            stage_unselect();
            serial[s]++;
        }
        fill_view(&views[s], s, serial[s], !cpu_stage);
    }
    /* the pointer is the TV's; a finger on the GamePad needs none */
    views[0].cursor = cursor_visible;
    views[0].cx = cur_x;
    views[0].cy = cur_y;
    gfx_stage(cpu_stage ? NULL : stage_pixels(), STAGE_W, STAGE_H, stage_dark());
#ifdef AUTOTEST
    u64 t1 = gettime();
#endif
    gfx_present(&views[0], screens == 2 ? &views[1] : NULL);
#ifdef AUTOTEST
    static u64 stage_acc, tv_acc;
    stage_acc += t1 - ts;
    tv_acc += gettime() - t1;
    if (frame % 120 == 0) {
        TLOG("ms/frame: stage %d gpu %d", (int)(ticks_to_microsecs(stage_acc) / 120000), (int)(ticks_to_microsecs(tv_acc) / 120000));
        stage_acc = tv_acc = 0;
    }
#endif
}

/* ── Main loop ───────────────────────────────────────────────────────────── */

static void update(void)
{
    frame++;
#ifdef NETTEST
    nettest_step();
#endif
    switch (screen) {
    case SCR_LOADING: {
        if (frame == 2) assets_start();
        if (frame % 60 == 0) TLOG("loading %d", assets_progress());
        int p = assets_progress();
        if (p == 100) {
            size_t size;
            font_load_ds(assets_font(&size), size);
            log_reset();
            log_add_image(IMG_OPENING_MESSAGE);
            sound_play(SND_START_APP);
            screen = SCR_SETUP;
            TLOG("setup");
        }
        break;
    }
    case SCR_PAIR:
        {
            static char logged[16];
            if (pair_state() == PAIR_WAITING && strcmp(logged, pair_code())) {
                snprintf(logged, sizeof logged, "%s", pair_code());
                TLOG("pair code %s", logged);
            }
        }
        if (pair_state() == PAIR_DONE) {
            chat_connect(settings.chat, settings.site);
            screen = SCR_CONNECTING;
        }
        break;
    case SCR_LOBBY:
        if (fade < 255) fade = fade + 40 > 255 ? 255 : fade + 40;
        if (room_shift < room_shift_target) room_shift += 4;
        if (room_shift > room_shift_target) room_shift -= 4;
        if (join_wait > 0 && ++join_wait > 60 * 6) {
            join_wait = 0; /* the server ignores joins into full rooms or with a taken name */
            sound_play(SND_ERROR);
        }
        break;
    case SCR_ROOM:
        if (fade < 255) fade = fade + 51 > 255 ? 255 : fade + 51;
        compose_update();
        break;
    case SCR_CLOSED:
        if (closed_y > 254) closed_y -= 6;
        if (closed_y < 254) closed_y = 254;
        break;
    default: break;
    }
    log_update();
    if (screen != SCR_LOADING && screen != SCR_SETUP && screen != SCR_NAME) handle_events();
}

void app_run(void)
{
    if (settings.color == 0xFFFFFFFF) settings.color = SWATCHES[rand() % 16];
    sanitize_name(settings.name);
    TLOG("app start %dx%d", SW, SH);
    stage_init();
    stage_set_dark(settings.dark);
    layout = settings.layout;
    sound_volume(settings.volume * 255 / 100);
    input_t in;
    while (!quit) {
        input_poll(&in);
        if (screen == SCR_LOADING) {
            if (assets_progress() < 0 && (in.down & BTN_A)) {
                frame = 0;
            }
            if (in.down & BTN_HOME) break;
        } else {
            /* The update popup takes the controls while it is up, and on the frame it closes.
             * Only the A button answers it: a tap on the GamePad also reads as A. */
            u32 buttons = ((in.down & BTN_A) && !in.touch ? VPAD_BUTTON_A : 0) | (in.down & BTN_B ? VPAD_BUTTON_B : 0);
            int was_open = update_open;
            int ust = WIIUUPDATE_Popup(buttons, &update_pop);
            if (ust == WIIUUPDATE_POPUP_EXIT) break;
            update_open = ust == WIIUUPDATE_POPUP_OPEN;
            if (update_open || was_open) {
                key_event ev;
                while (input_key(&ev)) {}
            } else {
                handle_keyboard();
                handle_input(&in);
            }
        }
        update();
        draw();
#ifdef AUTOTEST
        if (autotest_quit) break;
#endif
        if (input_quit_requested()) break; /* gfx_present waited for the vertical blank */
    }
    TLOG("quit: pairing");
    pair_cancel();
    TLOG("quit: chat");
    chat_disconnect();
    ds_room_stop();
    TLOG("quit: done");
}
