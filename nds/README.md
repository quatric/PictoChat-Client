# PictoChat for Nintendo DS / DSi

A DS and DSi client for [PictoChat Online](https://pict.chat), modelled on the 3DS client in `../3ds`. It has the same screens and the same protocol: a lobby with five rooms, a message log with drawings on the top screen, and a compose box with a keyboard, pen tools and a Send button on the touch screen.

**Status: runs in melonDS, not tried on a real DS or DSi.** Nothing here has been run against the real pict.chat yet, because joining needs a captcha that a person has to solve. The protocol path was tested against a local mock server (see *Testing*), and the TLS and WebSocket path against the real server.

## Wi-Fi security

| Console / mode | Networks it can join |
| --- | --- |
| DS, DS Lite, or any console running a DS-mode app | open, WEP (2.4 GHz, 802.11b) |
| DSi / DSi XL running a DSi-enhanced or DSi-exclusive app in DSi mode | open, WEP, WPA, WPA2-PSK (2.4 GHz) |

WPA2 comes from DSWiFi's DSi-mode driver, switched on with `WIFI_ATTEMPT_DSI_MODE`. The connection uses the access point saved in the console's own Wi-Fi settings. The default BlocksDS Makefile makes a DS-header ROM, so a ROM that starts in DSi mode is still to do. TLS protects the chat on any network, so WEP only exposes metadata.

## Building

BlocksDS 2.0.2 (not devkitPro) with its Mbed TLS 3.6.4 package.

```
export WONDERFUL_TOOLCHAIN=/path/to/wonderful
export BLOCKSDS=$WONDERFUL_TOOLCHAIN/thirdparty/blocksds/core
export BLOCKSDSEXT=$WONDERFUL_TOOLCHAIN/thirdparty/blocksds/external
make
```

The result is `PictoChat.nds` (about 2.8 MB, most of it the NitroFS image files). `make DEFINES=...` adds compile flags; after changing them, `touch source/*.c` or `make clean` first, because make does not see the change.

| Flag | Effect |
| --- | --- |
| `-DDEFAULT_CHAT=\"ws://host:port/\"` | server to connect to (default `wss://pict.chat/`) |
| `-DDEFAULT_SITE=\"...\"`, `-DDEFAULT_PAIR=\"...\"` | web site and pairing service |
| `-DAUTOTEST` | scripted run: picks the name "Tester", joins room A, types a message, draws a stroke, sends |
| `-DAUTOTEST_MOCK` | with `AUTOTEST`: also skips the captcha, for the mock server |
| `-DAUTOTEST_DARK` | with `AUTOTEST`: turns dark mode on first |
| `-DAUTOTEST_UPDATE` | with `AUTOTEST`: also runs the update check (against GitHub; add `-DAPP_VERSION=\\"1.0.0\\"` to see the prompt) |
| `-DDEBUG_INPUT` | red debug line on the top screen with draw time, screen, frame and event counts |
| `-DNET_TRACE`, `-DNET_TRACE_IO` | print TLS handshake, certificate and send/receive details to the console |

### Images and font

`tools/convert_assets.py` (needs Pillow) turns `../3ds/data/*.png` into `nitrofs/img/*.bin` (a 4-byte size, then BGR555 pixels, alpha 128 or more is opaque) and writes `source/fontdata.h`, a 1-bit bitmap font drawn from the Nintendo DS BIOS font at 10 px. Both are already generated and checked in. Images load from NitroFS when first used, with a 900 KB budget; the least recently used are dropped.

## Controls

The same as the 3DS client where the DS has the button. The stylus does everything the 3DS touch screen does: pick a room, type on the on-screen keyboard, choose pen, eraser, rainbow and size, draw in the box, and Send. D-pad and A/B/X/Y/L/R mirror the 3DS mapping in `source/app.c`.

## How it differs from the 3DS client

- No threads. `ws_open` and `http_request` block (a TLS handshake takes several seconds), so the app draws the "Connecting" screen first and then blocks. Everything after that is polled once per frame.
- Both screens are drawn in software into an RGB555 canvas (256 x 384, the pict.chat stage) and copied to VRAM after the vblank. Only the half that changed is copied, and while you draw, only the new part of the stroke is added.
- Integer coordinates instead of floats.
- Sounds are the 3DS ones at 16 kHz mono (20 files, 300 KB in NitroFS), played by the ARM7 through libnds; loaded on first use. Not heard in melonDS testing, so they are untested by ear.
- Dark mode works like the 3DS client: the finished canvas is inverted on its way to the screens, sprites are hue-flipped first. Toggle it with the checkbox on the setup screen or X.
- Settings (name, colour, dark mode, volume, and optionally `chat`, `site`, `pair`, `captcha`) are saved to `PictoChat/settings.txt` on the SD card or flash card, in the same format as the 3DS client's file. Without a card the app works and forgets them. Checked in melonDS with a FAT image (DLDI on), not on a real card.
- Left out so far: fades, the system keyboard.

## Testing in melonDS

`tools/mock_server.py` is a standard-library mock pict.chat: it accepts any name, answers a join with a room and some messages (one with a drawing), and logs what the client sends.

1. Find your computer's LAN address. melonDS's `10.0.2.2` does **not** reach the host's localhost, the connection just hangs.
2. Build with that address: `make DEFINES='-DAUTOTEST -DAUTOTEST_MOCK -DDEFAULT_CHAT=\"ws://192.168.1.20:8765/\"'`
3. `python3 tools/mock_server.py`, then run `PictoChat.nds` in melonDS.

The log should show `cl_verifyName`, `cl_joinRoom` and a `cl_sendMessage` with `hi there!` and the stroke.

Turn on *Limit framerate* in melonDS. Unthrottled it runs about 11 times real time, while the network runs on wall-clock time, so the console's timeouts fire early; this caused the one failed run in 48 earlier.

Timings in melonDS (rough, melonDS is not cycle-exact): TLS handshake 4.5 to 5 s (3 s of that is the certificate chain); the first request to the pairing service takes noticeably longer, because it builds a new TLS connection.

## Updates

The update prompt is [libdsupdate](https://github.com/quatric/libdsupdate), a submodule in `libdsupdate/` (`git submodule update --init`). Once per run, after the Wi-Fi is up and before joining, the app asks GitHub for the newest release (one secure connection to api.github.com, a few seconds) and, if it is newer than the running version, shows a notice with where to get it; tap to carry on. The answer is kept in `fat:/PictoChat/update.txt` so the DS only goes online for it once a day. No network or no answer just means no notice.

## TLS notes

- pict.chat accepts only TLS with ECDHE and an ECDSA P-256 certificate, so a TLS library without elliptic curves cannot connect.
- BlocksDS's Mbed TLS has TLS 1.3 and P-256/P-384; the server picks ChaCha20-Poly1305. Entropy comes from the Wi-Fi hardware's random register.
- Only ISRG Root X1 is embedded (`source/certs.h`); the Let's Encrypt chains of both pict.chat and pictocard.net end there.
- Certificate dates are checked, so a wrong clock on a real DS fails the handshake. The Wii client turns the check off for this reason; doing the same here means building Mbed TLS ourselves.

## Pairing (the captcha)

Like the 3DS client, the app asks pictocard.net for a code, shows it with a QR code, and polls until you have solved the captcha at `pictocard.net/pictochat` on a phone or computer. The token it gets is then sent in `cl_verifyName`.

## Not done yet

- Run on a real DS and DSi (speed, 4 MB of RAM on the DS against 16 MB on the DSi, the WPA2 path in DSi mode).
- Join the real pict.chat with a solved captcha.
- A DSi-mode ROM header.
- Larger pairing code display.
