# RIN GB Camera — Game Boy Camera on the PSP, with the Go!Cam as its eye

  <img width="324" alt="Screenshot 2026-08-10 at 6 51 30 PM" 
  src="https://github.com/user-attachments/assets/75cbd26a-00e9-4a22-99cb-7a83d15fb23a" />
  <img width="408" alt="Screenshot 2026-08-10 at 6 51 48 PM" 
  src="https://github.com/user-attachments/assets/812befc6-aef9-4b60-ae1c-3c93f7a71c4b" />
  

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

There's also an emulated **Game Boy Printer** on the link port: any game
that can print — the camera's own PRINT menu, Pokémon, Zelda DX — delivers
its printout straight into the PSP's Photo viewer.

Everything else is unchanged full RIN — all mappers, saves, cheats, rewind.
Non-camera ROMs behave exactly as before.

## Testing status

**Verified live on real hardware** (v1.2): a Go!Cam (silver 1.3MP,
PSP-300 type) running on 6.60 ARK-4 — live viewfinder, photo capture,
album, and persistent saves including battery saves and save states. Also verified in PPSSPP, which routes the
host computer's webcam through the same camera driver.

Reports from other PSP models, firmwares and camera revisions are very
welcome — please open an issue either way (model, firmware, what the screen
showed). If the camera misbehaves on your setup, build with `CAMTRACE 1`
(see Troubleshooting) and include the trace codes.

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

## Game Boy Printer

A Game Boy Printer is always connected to the emulated link port. It stays
invisible (games see a disconnected cable) until a game speaks the printer
protocol — then the printout is rendered and saved as a BMP to
`PICTURE/GB Printer/` on the memory stick, which the PSP's own **Photo**
menu displays as an album. A toast confirms each print.

Works with anything that supports the real printer: the Game Boy Camera's
PRINT menu, Pokémon's Pikachu portraits, Zelda DX's photo shop, and so on.
Multi-part printouts are stitched into a single image the way the real
printer fed one continuous strip of paper.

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

RIN records every save attempt (battery saves and save states) to
`SAVELOG.TXT` next to the EBOOT, and any failed save shows a `SAVE FAILED`
toast — include both in reports about saving problems. Saves are written to
a temporary file and only replace the previous save after a verified write,
so a failure can never destroy existing data.

When the camera goes live, a `GBCam WxH` toast shows the decoded frame size
once — include it in any report about image problems (the expected value
with a Go!Cam is `160x128`: 160x120 content plus 8 rows of JPEG block
padding, which RIN excludes).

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
