# RIN GB Camera — Game Boy Camera on the PSP, with the Go!Cam as its eye

A fork of [RIN 1.32 RM](https://github.com/mbarczak/psp_rin) (the rewind mod
of RIN, the Game Boy / Game Boy Color emulator for PSP) that adds **working
Game Boy Camera support**: the Go!Cam (Chotto Shot) USB camera feeds live
video into an emulated M64282FP image sensor, so the original 1998 Game Boy
Camera ROM takes real photos — viewfinder, dithering, album, saves and all.

This fork — the Game Boy Camera emulation, the Go!Cam driver, and the
modern-toolchain port — was written by **Fable 5** (Anthropic's Claude
model). If you do not feel comfortable with AI written code on your PSP, this
project is not for you.

The chain: Go!Cam → MJPEG capture → PSP hardware JPEG decoder → grayscale
sensor frame → emulated M64282FP (exposure, edge enhancement, the ROM's own
dither matrices) → 2bpp tiles in cart SRAM → the camera ROM, none the wiser.

Everything else is unchanged full RIN — all mappers, saves, cheats, rewind.
Non-camera ROMs behave exactly as before.

## Testing status — Go!Cam owners wanted

What is verified so far:

- The Game Boy Camera ROM boots and runs **on real hardware** (PSP-1000,
  6.60 ARK-4) against the built-in test pattern — capture, dithering, album
  and saves all work.
- The full live-video path is verified **in PPSSPP**, which routes the host
  computer's webcam through the same camera driver — real video in the
  viewfinder, end to end.

What is NOT yet verified: **an actual Go!Cam on a real PSP.** The USB
capture path is written and careful (see Hardware notes) but nobody has run
it against the real accessory yet. If you own a Go!Cam / Chotto Shot, you
are the tester this project is looking for — please open an issue with your
results either way (model, firmware, and what the screen showed).

## Requirements

- A PSP on custom firmware. Tested on a **PSP-1000, 6.60 ARK-4**, and in
  PPSSPP. Other models/firmwares are exactly what needs testing — reports
  welcome.
- A **Go!Cam / Chotto Shot** (USB camera, PID 0x282) for live video. Without
  one, the camera ROM still runs against a built-in moving test pattern.
- A Game Boy Camera ROM (cartridge type 0xFC). **Not included — bring your
  own dump of your cartridge.** No ROMs will ever be in this repository.

## Install

1. Grab the ready-made folder from `release/RIN_GBCamera_<version>/` in this
   repo (or the zip on the Releases page) and copy the whole folder to
   `ms0:/PSP/GAME/`:
   ```
   ms0:/PSP/GAME/RIN_GBCamera_v1.0/EBOOT.PBP
   ms0:/PSP/GAME/RIN_GBCamera_v1.0/RINMENU.PNG
   ms0:/PSP/GAME/RIN_GBCamera_v1.0/ROMS/        <- put your ROMs here
   ```
   RIN creates `SAVE/` and `CHEAT/` next to the EBOOT on first boot.
2. Launch RIN from the XMB, pick the camera ROM from the file browser.
3. With the Go!Cam attached you get live video in the viewfinder (first load
   takes a few extra seconds while the USB camera starts). Photos you take
   are saved with the cart's battery save and survive power-off, like a real
   Game Boy Camera.

Sleep/resume is handled: the camera is reactivated automatically when the
PSP wakes.

## Building

Needs a current [pspdev](https://pspdev.github.io/) toolchain:

```sh
export PATH="$HOME/pspdev/bin:$PATH"
make            # dev build      -> EBOOT.PBP
make release    # clean rebuild  -> release/RIN_GBCamera_<version>/ (+ .zip)
```

`release/RIN_GBCamera_<version>/` is the tested, ready-to-copy memory stick
folder committed to the repo — if you just want to try it, that folder is
all you need (see Install). Cutting a new release: bump `VERSION` in the
Makefile, `make release`, test on real hardware, commit the new release
folder, tag, and attach the generated zip to the GitHub Release.

## Troubleshooting

Two on-screen diagnostic tracers are built in (both off by default):

- `BOOTTRACE` in `main.c` — flashes a color / stage number at each boot
  stage, so a hang on real hardware names its own location.
- `CAMTRACE` in `pspcam.c` — prints every camera bring-up step and its hex
  result code. If the camera ROM crashes or shows the test pattern with a
  Go!Cam attached, build with `CAMTRACE 1` and report the last line shown.

If viewfinder shots are consistently too dark or washed out on your camera,
the tuning knob is `GBCAM_EXPOSURE_REF` in `gbcore/camera.h` — the ROM's
auto-exposure chases it, so it only shifts the operating point.

## Hardware notes (hard-won)

- The PSP's USB/camera driver stack **crashes the console** if the bring-up
  calls (`sceUsbStart`/`sceUsbActivate`/`sceUsbCamSetupVideo`…) run
  back-to-back. Every step needs ~150 ms of settling time. PPSSPP does not
  reproduce this.
- The SDK's `sceJpeg` import stub lacks the weak flag; linking `-lpspjpeg`
  makes real firmware refuse to load the whole program because the JPEG
  library is only resident after `sceUtilityLoadAvModule` runs. This fork
  carries its own weak stubs (`camstubs.S`).
- Sources are **Shift-JIS encoded** (Japanese comments and UI strings
  rendered by the built-in font). Editing them with a UTF-8 tool silently
  destroys the on-screen button glyphs. Use byte-safe editors only.

## Credits

- **TGB Dual** — Hii (the original GB emulator core, GPL v2+)
- **RIN** — ruka (the PSP port)
- **RIN 1.32 RM** — [mbarczak](https://github.com/mbarczak/psp_rin) (rewind
  mod, this fork's upstream)
- **GiiBiiAdvance** — Antonio Niño Díaz (the M64282FP sensor processing
  pipeline this port derives from, GPL-2.0-or-later, and the definitive
  GB Camera hardware documentation)

## License

GPL-2.0-or-later, same as upstream. See `license.txt`.
