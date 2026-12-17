#!/usr/bin/env python3
"""Converts PictoChat Online's pictures and font (3ds/data) into what the DS client reads.

  nds/nitrofs/img/<name>.bin   u16 width, u16 height, then width*height u16 pixels (BGR555; bit 15 set = opaque).
                               The ROM carries these in its NitroFS and loads them when it needs them.
  nds/source/fontdata.h        pict.chat's NintendoDSBIOS font, drawn at 10 px with no anti-aliasing,
                               for the codepoints the keyboards and the chat use.

Run it from anywhere:  python3 nds/tools/convert_assets.py     (needs Pillow)
"""

import os
import re
import struct
import sys

from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
NDS = os.path.dirname(HERE)
DATA = os.path.join(os.path.dirname(NDS), "3ds", "data")
OUT_IMG = os.path.join(NDS, "nitrofs", "img")
OUT_FONT = os.path.join(NDS, "source", "fontdata.h")

# Which pictures to convert (the names in 3ds/data). A pixel with half or more alpha counts as opaque.
SKIP = {"body_bg", "copy_link", "choose_mask_unused"}
# background.png is 256x384 but the client only uses the top screen's half of it.
CROP = {"background": (0, 0, 256, 192)}


def to_555(r, g, b):
    return 0x8000 | (r >> 3) | ((g >> 3) << 5) | ((b >> 3) << 10)


def convert_images():
    os.makedirs(OUT_IMG, exist_ok=True)
    total = 0
    for fn in sorted(os.listdir(DATA)):
        if not fn.endswith(".png"):
            continue
        name = fn[:-4]
        if name in SKIP:
            continue
        im = Image.open(os.path.join(DATA, fn)).convert("RGBA")
        if name in CROP:
            im = im.crop(CROP[name])
        w, h = im.size
        px = im.load()
        out = bytearray(struct.pack("<HH", w, h))
        for y in range(h):
            for x in range(w):
                r, g, b, a = px[x, y]
                out += struct.pack("<H", to_555(r, g, b) if a >= 128 else 0)
        with open(os.path.join(OUT_IMG, name + ".bin"), "wb") as f:
            f.write(out)
        total += len(out)
    print("images: %d bytes" % total)


SOUNDS = [
    "start_app",
    "join_room",
    "leave_room",
    "key_down",
    "key_up",
    "drop_letter",
    "send",
    "big_pen",
    "small_pen",
    "clear",
    "draw",
    "draw_down",
    "eraser",
    "error",
    "pen",
    "player_join",
    "player_leave",
    "receive",
    "retrieve",
    "scroll",
]  # the order of the SND_* ids in sound.h


def convert_sounds():
    """3DS sounds are 32 kHz big-endian stereo s16; the DS gets 16 kHz little-endian mono s16.

    The stereo pair is averaged, then low-passed below 16 kHz / 2 (a Hann-windowed sinc) before every second
    sample is kept: dropping samples without the filter folds the highs back down as harsh aliasing."""
    import array
    import math

    out = os.path.join(NDS, "nitrofs", "snd")
    os.makedirs(out, exist_ok=True)
    taps = 31
    cutoff = 0.45  # of the 16 kHz output rate, i.e. 7.2 kHz
    mid = taps // 2
    fir = []
    for k in range(taps):
        x = k - mid
        sinc = 2 * cutoff if x == 0 else math.sin(2 * math.pi * cutoff * x) / (math.pi * x)
        fir.append(sinc * (0.5 - 0.5 * math.cos(2 * math.pi * k / (taps - 1))))
    gain = sum(fir)
    fir = [c / gain for c in fir]
    total = 0
    for name in SOUNDS:
        s = array.array("h")
        with open(os.path.join(DATA, name + ".pcm"), "rb") as f:
            s.frombytes(f.read())
        if sys.byteorder == "little":
            s.byteswap()  # the shared .pcm files are big-endian (ffmpeg -f s16be, see 3ds/scripts/convert_sounds.sh)
        mono = [(s[i] + s[i + 1]) / 2 for i in range(0, len(s) - 1, 2)]
        n = len(mono)
        half = array.array("h")
        for i in range(0, n, 2):
            acc = 0.0
            for k in range(taps):
                j = i + k - mid
                if 0 <= j < n:
                    acc += fir[k] * mono[j]
            half.append(max(-32768, min(32767, int(round(acc)))))
        with open(os.path.join(out, name + ".raw"), "wb") as f:
            f.write(half.tobytes())
        total += len(half) * 2
    print("sounds: %d files, %d bytes" % (len(SOUNDS), total))


def wanted_codepoints():
    cps = set(range(32, 127)) | set(range(160, 384))
    cps |= {0x2018, 0x2019, 0x201C, 0x201D, 0x2026, 0x20AC, 0x2022, 0x2013, 0x2014}
    # whatever the on-screen keyboards can type
    keys = open(os.path.join(os.path.dirname(NDS), "3ds", "source", "keys.h"), encoding="utf-8").read()
    for ch in keys:
        if ord(ch) > 127:
            cps.add(ord(ch))
    return sorted(cps)


def convert_font():
    font = ImageFont.truetype(os.path.join(DATA, "nds.ttf"), 10)
    BASE = 9  # the client's DS_BASELINE
    CELL_W, CELL_H = 16, 16
    glyphs = []
    for cp in wanted_codepoints():
        ch = chr(cp)
        # skip codepoints the font only has a "missing glyph" box for
        if cp > 127 and font.getmask(ch, mode="1").getbbox() is None and cp != 0xA0:
            continue
        im = Image.new("1", (CELL_W * 2, CELL_H * 2), 0)
        d = ImageDraw.Draw(im)
        d.fontmode = "1"
        d.text((CELL_W // 2, CELL_H // 2 + BASE), ch, font=font, fill=1, anchor="ls")
        adv = int(round(font.getlength(ch)))
        bbox = im.getbbox()
        if bbox is None:
            glyphs.append((cp, adv, 0, 0, 0, 0, []))
            continue
        x0, y0, x1, y1 = bbox
        w, h = x1 - x0, y1 - y0
        if w > 16 or h > 16:
            continue
        rows = []
        for y in range(y0, y1):
            bits = 0
            for x in range(x0, x1):
                if im.getpixel((x, y)):
                    bits |= 1 << (15 - (x - x0))
            rows.append(bits)
        # x offset from the pen position, y offset of the top row from the baseline (negative = above)
        glyphs.append((cp, adv, x0 - CELL_W // 2, y0 - (CELL_H // 2 + BASE), w, h, rows))
    with open(OUT_FONT, "w") as f:
        f.write("/* Generated by tools/convert_assets.py from pict.chat's NintendoDSBIOS font. Do not edit. */\n")
        f.write("#pragma once\n#include <stdint.h>\n\n")
        f.write(
            "typedef struct { uint32_t cp; uint8_t adv; int8_t x, y; uint8_t w, h; uint16_t first; } ds_glyph_t;\n\n"
        )
        f.write("static const uint16_t DS_ROWS[] = {\n")
        starts = []
        n = 0
        for g in glyphs:
            starts.append(n)
            for r in g[6]:
                f.write("0x%04x," % r)
                n += 1
            f.write("\n")
        f.write("0};\n\n")
        f.write("static const ds_glyph_t DS_GLYPHS[] = {\n")
        for g, s in zip(glyphs, starts):
            f.write("{0x%x,%d,%d,%d,%d,%d,%d},\n" % (g[0], g[1], g[2], g[3], g[4], g[5], s))
        f.write("};\n#define DS_GLYPH_COUNT %d\n" % len(glyphs))
    print("font: %d glyphs, %d rows" % (len(glyphs), n))


if __name__ == "__main__":
    convert_images()
    convert_sounds()
    convert_font()
