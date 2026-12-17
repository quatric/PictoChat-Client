/* pict.chat's pictures and sounds, linked into the app from data/ (see assets.c) */
#pragma once
#include "background_png.h"
#include "bottom_screen_png.h"
#include "intro_bg_png.h"
#include "logo_png.h"
#include "drawui_png.h"
#include "choose_png.h"
#include "choose_mask_png.h"
#include "box_bg1_png.h"
#include "box_bg2_png.h"
#include "box_bg3_png.h"
#include "box_bg4_png.h"
#include "box_bg5_png.h"
#include "box_lines1_png.h"
#include "box_lines2_png.h"
#include "box_lines3_png.h"
#include "box_lines4_png.h"
#include "box_lines5_png.h"
#include "box_outline1_png.h"
#include "box_outline2_png.h"
#include "box_outline3_png.h"
#include "box_outline4_png.h"
#include "box_outline5_png.h"
#include "box_lines_png.h"
#include "opening_message_png.h"
#include "enter_room_a_png.h"
#include "enter_room_b_png.h"
#include "enter_room_c_png.h"
#include "enter_room_d_png.h"
#include "enter_room_e_png.h"
#include "leave_room_a_png.h"
#include "leave_room_b_png.h"
#include "leave_room_c_png.h"
#include "leave_room_d_png.h"
#include "leave_room_e_png.h"
#include "letter_room_a_png.h"
#include "letter_room_b_png.h"
#include "letter_room_c_png.h"
#include "letter_room_d_png.h"
#include "letter_room_e_png.h"
#include "room_a_png.h"
#include "room_b_png.h"
#include "room_c_png.h"
#include "room_d_png.h"
#include "room_e_png.h"
#include "scroll_png.h"
#include "shift_png.h"
#include "caps_png.h"
#include "accents_png.h"
#include "symbols_png.h"
#include "japanese_png.h"
#include "japanese2_png.h"
#include "emojis_png.h"
#include "connection_png.h"
#include "connection_bad_png.h"
#include "connection_closed_png.h"
#include "copy_link_png.h"
#include "body_bg_png.h"
#include "start_app_pcm.h"
#include "join_room_pcm.h"
#include "leave_room_pcm.h"
#include "key_down_pcm.h"
#include "key_up_pcm.h"
#include "drop_letter_pcm.h"
#include "send_pcm.h"
#include "big_pen_pcm.h"
#include "small_pen_pcm.h"
#include "clear_pcm.h"
#include "draw_pcm.h"
#include "draw_down_pcm.h"
#include "eraser_pcm.h"
#include "error_pcm.h"
#include "pen_pcm.h"
#include "player_join_pcm.h"
#include "player_leave_pcm.h"
#include "receive_pcm.h"
#include "retrieve_pcm.h"
#include "scroll_pcm.h"
#include "nds_ttf.h"

static const unsigned char *const IMAGE_DATA[] = {background_png,
                                                  bottom_screen_png,
                                                  intro_bg_png,
                                                  logo_png,
                                                  drawui_png,
                                                  choose_png,
                                                  choose_mask_png,
                                                  box_bg1_png,
                                                  box_bg2_png,
                                                  box_bg3_png,
                                                  box_bg4_png,
                                                  box_bg5_png,
                                                  box_lines1_png,
                                                  box_lines2_png,
                                                  box_lines3_png,
                                                  box_lines4_png,
                                                  box_lines5_png,
                                                  box_outline1_png,
                                                  box_outline2_png,
                                                  box_outline3_png,
                                                  box_outline4_png,
                                                  box_outline5_png,
                                                  box_lines_png,
                                                  opening_message_png,
                                                  enter_room_a_png,
                                                  enter_room_b_png,
                                                  enter_room_c_png,
                                                  enter_room_d_png,
                                                  enter_room_e_png,
                                                  leave_room_a_png,
                                                  leave_room_b_png,
                                                  leave_room_c_png,
                                                  leave_room_d_png,
                                                  leave_room_e_png,
                                                  letter_room_a_png,
                                                  letter_room_b_png,
                                                  letter_room_c_png,
                                                  letter_room_d_png,
                                                  letter_room_e_png,
                                                  room_a_png,
                                                  room_b_png,
                                                  room_c_png,
                                                  room_d_png,
                                                  room_e_png,
                                                  scroll_png,
                                                  shift_png,
                                                  caps_png,
                                                  accents_png,
                                                  symbols_png,
                                                  japanese_png,
                                                  japanese2_png,
                                                  emojis_png,
                                                  connection_png,
                                                  connection_bad_png,
                                                  connection_closed_png,
                                                  copy_link_png,
                                                  body_bg_png};
static const size_t *const IMAGE_SIZE[] = {&background_png_size,
                                           &bottom_screen_png_size,
                                           &intro_bg_png_size,
                                           &logo_png_size,
                                           &drawui_png_size,
                                           &choose_png_size,
                                           &choose_mask_png_size,
                                           &box_bg1_png_size,
                                           &box_bg2_png_size,
                                           &box_bg3_png_size,
                                           &box_bg4_png_size,
                                           &box_bg5_png_size,
                                           &box_lines1_png_size,
                                           &box_lines2_png_size,
                                           &box_lines3_png_size,
                                           &box_lines4_png_size,
                                           &box_lines5_png_size,
                                           &box_outline1_png_size,
                                           &box_outline2_png_size,
                                           &box_outline3_png_size,
                                           &box_outline4_png_size,
                                           &box_outline5_png_size,
                                           &box_lines_png_size,
                                           &opening_message_png_size,
                                           &enter_room_a_png_size,
                                           &enter_room_b_png_size,
                                           &enter_room_c_png_size,
                                           &enter_room_d_png_size,
                                           &enter_room_e_png_size,
                                           &leave_room_a_png_size,
                                           &leave_room_b_png_size,
                                           &leave_room_c_png_size,
                                           &leave_room_d_png_size,
                                           &leave_room_e_png_size,
                                           &letter_room_a_png_size,
                                           &letter_room_b_png_size,
                                           &letter_room_c_png_size,
                                           &letter_room_d_png_size,
                                           &letter_room_e_png_size,
                                           &room_a_png_size,
                                           &room_b_png_size,
                                           &room_c_png_size,
                                           &room_d_png_size,
                                           &room_e_png_size,
                                           &scroll_png_size,
                                           &shift_png_size,
                                           &caps_png_size,
                                           &accents_png_size,
                                           &symbols_png_size,
                                           &japanese_png_size,
                                           &japanese2_png_size,
                                           &emojis_png_size,
                                           &connection_png_size,
                                           &connection_bad_png_size,
                                           &connection_closed_png_size,
                                           &copy_link_png_size,
                                           &body_bg_png_size};
static const unsigned char *const SOUND_DATA[] = {
    start_app_pcm, join_room_pcm,   leave_room_pcm,   key_down_pcm, key_up_pcm,    drop_letter_pcm, send_pcm,
    big_pen_pcm,   small_pen_pcm,   clear_pcm,        draw_pcm,     draw_down_pcm, eraser_pcm,      error_pcm,
    pen_pcm,       player_join_pcm, player_leave_pcm, receive_pcm,  retrieve_pcm,  scroll_pcm};
static const size_t *const SOUND_SIZE[] = {
    &start_app_pcm_size,   &join_room_pcm_size,    &leave_room_pcm_size, &key_down_pcm_size,  &key_up_pcm_size,
    &drop_letter_pcm_size, &send_pcm_size,         &big_pen_pcm_size,    &small_pen_pcm_size, &clear_pcm_size,
    &draw_pcm_size,        &draw_down_pcm_size,    &eraser_pcm_size,     &error_pcm_size,     &pen_pcm_size,
    &player_join_pcm_size, &player_leave_pcm_size, &receive_pcm_size,    &retrieve_pcm_size,  &scroll_pcm_size};
