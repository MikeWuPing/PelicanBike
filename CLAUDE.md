# CLAUDE.md — PelicanBike project guide

## What this is

`PelicanBike` is a native x64 UEFI Shell application that renders the cartoon
pelican-on-a-bicycle scene from `docs/reference/index.html` using GOP double
buffering, a self-contained anti-aliased C rasterizer, pre-rendered parallax
tiles and per-frame vector rider animation. No JS, no image assets, no LVGL,
no external graphics library. Built with EDK2 + VS2019, verified in QEMU/OVMF.

## Hard rules

1. **Pure ASCII sources** (`.c/.h/.inf/.dsc/.dec`). BaseTools parses meta files
   with cp936 and MSVC `/WX` turns C4819 into errors. README/docs may be Chinese.
2. **C89-style declarations at the top of each block.** No mixed declarations.
3. **No libm, no stdlib, no CRT.** `Gfx.c` implements `GfxSin/GfxCos/GfxAtan2/
   GfxSqrt/GfxFloor`; MSVC floating point needs `int _fltused = 0x9875;` in
   `Gfx.c`. `CompilerIntrinsicsLib` must stay in the INF.
4. **ArtData.c/.h are generated** by `tools/gen_art.py` from
   `docs/reference/index.html`; do not hand-edit them. `Build-Pelican.ps1`
   regenerates them automatically.
5. **Never run a stale EFI.** `Build-Pelican.ps1` bumps `VERSION.txt`, deletes
   the module output, regenerates `Version.h`, `qemu_disk/` and
   `expected_version.txt`. `Run-PelicanQemu.ps1` is fail-closed and asserts the
   serial `APP_VERSION=` against `expected_version.txt`.
6. **QMP `serialwait|` replaces `_` with spaces** in `tools/qmp_drive.py`. Use
   the underscore-free token `PELICANREADY` in scripts. `done` ends the driver
   immediately (no trailing interval shots).
7. **Run-Qemu env workaround**: PS 5.1 `Start-Process` throws on case-duplicate
   proxy env keys (`HTTPS_PROXY` vs `https_proxy`); the script clears them via
   `[Environment]::SetEnvironmentVariable(..., $null, 'Process')`.
8. **Use WHPX by default** (`Run-PelicanQemu.ps1 -Accel whpx`, default now).
   TCG works but is slow at 1024x576 (~8–13 fps); use `-m 800x480` under TCG
   (~20 fps). Headless is the default; `-Interactive` opens an SDL window.
9. **Screenshots come from QMP `screendump`**, which works with `-display none`
   in this QEMU 10.2 + vendored OVMF combination (verified here).

## Build / run / verify

```powershell
powershell -ExecutionPolicy Bypass -File tools\Build-Pelican.ps1
powershell -ExecutionPolicy Bypass -File tools\Run-PelicanQemu.ps1 -Script tools\test_full.txt
powershell -ExecutionPolicy Bypass -File tools\Run-PelicanQemu.ps1 -Accel tcg -Script tools\test_basic.txt
```

Outputs: `dist\PelicanBike.efi`, `D:\Work\Code\edk2\Build\PelicanBikePkg\
DEBUG_VS2019\X64\PelicanBike.efi`, `qemu_disk.img`, `snapshot/*.png`,
`run_logs/*_serial.log`.

## Architecture

- `Main.c`: GOP mode enumeration/preference (`1280x720` first, `-m WxH`
  override), pixel-format packing (Bgr888 direct, Rgb888 shift, BitMask),
  30 fps-capped TSC-paced loop, ConIn keys, HUD version string, exit restores
  original GOP mode.
- `Gfx.c/.h`: nonzero-winding scanline AA fill (4 subrows), round-cap stroke
  expansion (join discs only at turns >25 deg), linear/radial paints, ARGB tile
  blending, 8x8 text (bit 0 = leftmost pixel, rows top-to-bottom).
- `Pelican.c/.h`: builds ARGB tile cache at startup (`ART_TILE_*`: clouds,
  hills far/near, mid, near, road, foreground), copies `BaseBuf`, blits tiles
  at original HTML speeds, draws sun/shadow/dust/rider/chain/HUD. Chain dashes
  follow the r=27 chainring / r=18 sprocket loop built in `BuildChain`.
- `Anim.c/.h`: exact HTML timing — wheel 1.0 s, pedal 1.5 s, body bob 0.75 s
  (max 4 units), head/wing/scarf 1.5 s; leg IK thigh 112, shin 118, crank 36,
  ankle offset (0,-20), hips near (500,332) / far (518,329).
- `tools/record_play_gif.py`: boots QEMU headless, plays a scripted QMP key session (hide help -> 150% speed -> pause -> resume -> reset -> show help -> ESC), captures PPM frames + manifest; `docs/screenshots/uefi_play.gif` is the assembled 720x405 20 fps gameplay GIF embedded in README.
- `ArtData.c/.h`: 161 paints, 581 commands, 8039 points, 25 lists, 7 tiles.
  `LIST_R_BIKE` excludes chain + chainring; `LIST_WHEEL` is drawn twice using
  `XF_WHEEL_REAR` then `XF_WHEEL_FRONT` (the wheel list's commands reference
  slot `XF_WHEEL_REAR`).

## Gotchas

- `GfxDrawList` casts `ART_PAINT*` to `GFX_PAINT*` (identical layout).
- Font table rows are top-to-bottom, bits LSB = left pixel (`Row & (1u << B)`).
- `GfxBlitTile` alpha 0 skip / 255 copy / else blend; tile canvases use
  straight-alpha destination blending.
- `SCENE_BB`/`SCENE_HUB_Y` = (558,516); hubs (392,516) and (810,516).
- `Check-Version.ps1` error regex is `[Pelican] ERROR` (not WuziQi).
- `Build-UefiApp.ps1` local copy pipes build output to `Out-Null` (still logs to
  `run_logs/*_build.log`, UTF-16LE).
- `mkfatimg.py` builds a 257 MB FAT32 image from `qemu_disk/`; the image is
  gitignored and rebuilt each build.
