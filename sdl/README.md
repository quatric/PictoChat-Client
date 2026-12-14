# PictoChat for computers and phones

One SDL2 client for **macOS, Windows, Linux, iOS and Android**, built from the same code as the Switch client. It joins [PictoChat Online](https://pict.chat) rooms, and on Linux it can also host a room for **real Nintendo DS consoles**.

## Controls

| Input | Does |
| --- | --- |
| Mouse, or a finger on a touch screen | The stylus: tap, draw, press keys on the DS keyboards |
| Keyboard | Types; Enter sends, Esc leaves the room, Up/Down send or copy the last message, Page Up/Down scroll, Tab switches DS keyboard, F1 changes the layout |
| Game controller | As on the Switch: A, B, X = layout, Y = dark mode, Start/R = +, L = −, Back = HOME |
| Android Back button | Leaves the room |

**Pen colour:** hold the pen icon for half a second to open the DS's 16 pen colours (Blank, Black, Grey, Magenta, Pink, Red, Orange, Amber, Yellow, Lime, Green, Aqua, Sky blue, Blue, Deep blue and Violet). Touch a swatch, or release over it, to pick it; tapping the pen icon goes back to black. PictoChat Online only has black, rainbow and eraser ink, so everyone there sees a coloured drawing in black (Blank as the eraser); DS consoles in a DS Room see the colours.

Settings live in `settings.txt` in the app's folder: `~/Library/Application Support/PictoChat` on macOS, `~/.local/share/PictoChat` on Linux, `%APPDATA%\PictoChat` on Windows, and the app's own storage on iOS and Android. The keys are the same as on the consoles (`name`, `color`, `chat`, `site`, `pair`, `captcha`, `volume`, `dark`, `layout`), plus `ds_iface` on Linux.

## Real DS consoles (Linux)

A DS can't reach the Internet with PictoChat: it only talks the DS's own local wireless protocol. Like the Wii client's **DS Room**, the Linux client speaks that protocol itself, so DS consoles nearby see a PictoChat room and join it.

It needs a **second Wi-Fi adapter** (your normal connection stays online) that supports **monitor mode with frame injection** and, ideally, **active monitor** (the adapter acknowledges frames sent to its own address, which a DS needs while joining). Adapters with the `mt76` (e.g. MediaTek MT7612U/MT7610U) or `ath9k_htc` (Atheros AR9271) drivers do this.

```sh
# make a monitor interface on the adapter's PHY (see `iw dev` for the phy name)
sudo iw phy phy1 interface add ds0 type monitor flags active
sudo ip link set ds0 up
# let PictoChat use raw Wi-Fi without running it as root
sudo setcap cap_net_raw,cap_net_admin+ep ./PictoChat
```

Then add `ds_iface=ds0` to `settings.txt` (`~/.local/share/PictoChat/settings.txt`). The setup screen gets a **DS Room** button next to **Join PictoChat**:

- **DS Room** hosts room A–D for DS consoles only, just like the Wii's DS Room.
- **Join PictoChat** with `ds_iface` set also opens the same letter's room for DS consoles while you're in a pict.chat room: the DSes see everything posted on pict.chat and from you, and you see what the DSes draw. (pict.chat only takes messages from its own users, so DS drawings stay on your screen.)

The room changes the adapter's channel (1, 7 or 13, as a DS expects); with `iw` installed PictoChat falls back to it if the kernel's wireless extensions are off.

This needs raw 802.11 access, which only Linux gives an app. macOS, Windows, iOS and Android don't let apps send raw Wi-Fi frames, so they can't host DS rooms; run the Linux build (a Raspberry Pi with a USB adapter works) next to them, or use the Wii client.

> The DS side follows GBATEK and the Wii client's protocol code, and passes its own frame tests, but hasn't been tried with a real DS on this build yet. If a DS sees the room but can't join, try another adapter: the join depends on the adapter acknowledging frames in time.

## Building

Every dependency (SDL2, FreeType, mbedTLS, libwebp) is downloaded and built by CMake, so all you need is CMake and a C compiler.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

On Linux, install SDL's usual build dependencies first (X11/Wayland, ALSA/PulseAudio development packages) so SDL builds its video and audio drivers; they're loaded at run time. `ctest --test-dir build` runs the DS frame tests.

- **Windows** (from Linux or macOS, with MinGW-w64): add `-DCMAKE_TOOLCHAIN_FILE=platform/mingw-w64.cmake`.
- **iOS**: `cmake -S . -B build-ios -G Xcode -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_ARCHITECTURES=arm64`, then build the `PictoChat` target in Xcode (set your signing team).
- **Android**: `gradle -p android assembleRelease` (Android SDK with NDK and CMake 3.22.1). The APK is signed with the debug key.

The GitHub Actions workflow builds all five and attaches them to tagged releases.
