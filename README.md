### ⚠️ ARCHIVED ⚠️ - New location: https://git.duskbluds.com/extremelysry/afterglow

# <img src="branding/afterglow-sigil.svg" alt="" width="40" align="top"> Afterglow

A native PC port of *The Duskbloods*, made by static recompilation. The game's AArch64 code is lifted to C, compiled for x86-64 and run on top of a high-level emulation (HLE) of the Switch 2 OS, with NVN2 graphics translated to Vulkan.

Linux comes first; an experimental Windows cross-build (tested under Wine) is also supported.

**This repository contains no game code or data.** You need your own dump of the game.

## Status

Work in progress. The game boots, reaches the title menu and plays in-game.

Known issues:

- Hatching-like stripes on some walls.
- Menu text shows overlapping ghost letters after the language is changed while the game runs. Text is correct when the game starts in that language.
- The overlay's serif has no CJK, Greek or Cyrillic glyphs: those characters come from the system font, and from a box when the system has none.
- The tutorial cutscene crashes below 20 fps.
- The intro movie runs slow below 60 fps.
- For now performance is limited by the graphics card in heavy scenes: about 32 fps in the chapel on an RX 6600 class card; the target is 60.

## How it works

| Part | Where | What it does |
|------|-------|--------------|
| Lifter | `lifter/`, `third_party/a64-kit/` | Turns the game's executables into C |
| Host runtime | `host/` | HLE of the Switch 2 OS services: memory, threads, filesystem, audio, input, network |
| Renderer | `gpu/vk/` | NVN2 to Vulkan, with Eden's shader recompiler for Maxwell/Ampere shaders to SPIR-V |
| Build scripts | `scripts/` | Lifting, compiling and linking |

## Requirements

- Linux on x86-64 with FMA3 (Intel Haswell or AMD Piledriver and newer; build with `A64_FPX_FMA3=0` otherwise). The default build also targets x86-64-v3 (AVX2: Intel Haswell or AMD Excavator and newer); pass `--chunk-opt O1` to `scripts/build.py` on older CPUs
- A Vulkan driver with `VK_EXT_mesh_shader` and `VK_EXT_external_memory_host`
- clang, lld, pkg-config, and Python 3 with the `lz4` package; SDL3 (SDL2 works, without the window icon), FFmpeg, Opus and OpenSSL for the game; `rsvg-convert` or ImageMagick to render the window icon
- Your own dump of the game: `exefs` and `romfs`

## Building

Paths come from `scripts/.env`. Copy `scripts/.env.example` to `scripts/.env` and set `WORK_DIR` and `GAME_DIR` (with `exefs/` and `romfs/` inside). Unset keys fall back to `work/` and `game/` inside the repo, and every script flag (`--work`, `--exefs`, ...) still overrides them.

```sh
# 1. Lift the game's executables to C (reads GAME_DIR/exefs)
python3 scripts/lift.py

# 2. Build the Vulkan renderer (afterglow_vk.so)
python3 scripts/build_vk.py

# 3. Build the game executable (duskbloods_game)
python3 scripts/build.py
```

"Successfully linked" at the end of step 3 means it worked. A failed link prints `*** LINK FAILED ***` and leaves no binary.

Optional build knobs in `scripts/build.py` (both off by default):
- `AFTERGLOW_JOBS_MEMCAP=1`: caps `-j` using `MemAvailable` (~1.8 GB per job) so parallel compiles do not exhaust RAM.
- `AFTERGLOW_OBJCACHE=<dir>`: caches compiled objects by content SHA-1 across work directories.

### With Nix

`nix build` builds the renderer and packages it with the lifter and scripts. `nix develop` gives a shell with the whole toolchain for the steps above. The packaged `afterglow` command works on your own dump, so no game code enters the Nix store:

```sh
export WORK_DIR=~/afterglow GAME_DIR=/path/to/dump   # GAME_DIR holds exefs/ and romfs/
nix run . -- lift    # step 1
nix run . -- build   # step 3; step 2 comes prebuilt in the package and is copied next to the game
nix run . -- run
```

### On Windows

The same three steps build a Windows pair, `afterglow_vk.dll` and `duskbloods_game.exe`, when `RX_TARGET=windows` is set. The build is a cross build and runs on the Linux host; only the game itself needs Windows.

- LLVM-MinGW with UCRT and posix threads, e.g. `llvm-mingw-20261117-ucrt` (the release this port was built and run with), unpacked anywhere. The target is `x86_64-w64-mingw32`
- A Windows sysroot: `include/` with the SDL2, FFmpeg, Opus and OpenSSL headers and `bin/` with their DLLs and import libraries
- `python3` with `lz4`, and the same Vulkan/SPIR-V headers the Linux build uses (see With Nix)
- Your own dump (see Requirements)

```sh
export RX_TARGET=windows
export AFTERGLOW_MINGW=/path/to/llvm-mingw     # has bin/x86_64-w64-mingw32-clang and -clang++
export RX_WIN_SYSROOT=/path/to/win-sysroot     # include/ and bin/ with the DLLs named below

python3 scripts/lift.py          # step 1, unchanged
python3 scripts/build_vk.py      # -> $WORK_DIR/afterglow_vk.dll
python3 scripts/build.py         # -> $WORK_DIR/duskbloods_game.exe, icon from branding/afterglow.ico
```

`RX_MINGW_CC` and `RX_MINGW_CXX` override the compiler paths. Without `branding/afterglow.ico` the build logs `Windows icon skipped: ...` and still links the exe.

Ship `afterglow_vk.dll` next to the exe with the eight DLLs the game links: `SDL2`, `avcodec-63`, `avutil-61`, `swscale-10`, `swresample-7`, `libcrypto-4-x64`, `libssl-4-x64`, `libopus-0` (the names the sysroot's `bin/` uses). `vulkan-1.dll` comes from the graphics driver, and no Visual C++ redistributable is needed.

Running is the same as on Linux: with no arguments the exe looks for `image.bin`, `romfs\` and `user\` beside itself, and the overlay (`Insert` or `F1`) writes `afterglow_options.ini` beside it. A run started from the exe's icon logs to `afterglow_log.txt` beside the exe.

```bat
duskbloods_game.exe D:\dump\sa\image\image.bin --romfs D:\dump\romfs --user D:\saves
duskbloods_game.exe --prepare-shaders
```

## Running

```sh
$WORK_DIR/duskbloods_game $WORK_DIR/sa/image/image.bin \
  --romfs $GAME_DIR/romfs --user $WORK_DIR/user
```

Set `HOS_AUDIO=0` to run without sound, and `HOS_VSYNC_HZ` (30-240, default 60) to match a high refresh rate display.

Online play needs `HOS_FORCE_ONLINE=1`, a server on `127.0.0.1:18443` and its CA at `pki/ca.der` in the working directory (or `HOS_NPLN_CA=/path/to/ca.der`). All connections stay on loopback, and port 443 maps to 18443. Without a server the title screen reports a network error.

The overlay opens with `Insert`, `F1`, or `Select` and `Start` together (`MINUS` and `PLUS` on a Nintendo-layout pad), and closes with `Esc`, `Insert`, `F1`, `Home`, the pad's `B`, or that chord. It sets display, graphics and control options (presets, frame generation, upscaling, mouse camera and more) in `afterglow_options.ini`. Environment variables override some of them:
- `HOS_RENDER_PCT=1..400`: internal render resolution as a percentage of the game's own size (100 default). The Render scale row offers 25-100 in steps of 5 and applies at once. `HOS_RENDER_SCALE=0|1|2` still works (0 = 100%, 1 = 80%, 2 = 67%).
- `HOS_WINDOW_MODE=0|1|2`: window mode (0 = windowed default, 1 = borderless fullscreen, 2 = exclusive fullscreen; `HOS_FULLSCREEN=1` maps to borderless).
- `HOS_WINDOW_SIZE=0|1|2|3`: windowed mode resolution (0 = 1280x720 default, 1 = 1920x1080, 2 = 2560x1440, 3 = 3840x2160; applies on restart).
- `HOS_LIVE_RESIZE=1`: the Window size and Resolution rows then apply while the game runs; without it they apply on restart.
- `HOS_UW_KEEP_RSW=1|2`: with the ultrawide scene on, keep the UI band at the game's own width (=1) or widen only the picture band to the scene width (=2, the UI page stays inside the 16:9 band); default off, `HOS_RENDER_SIZE_W` still wins.
- `RX_VK_PRESENT_MODE=0|1|2`: presentation mode (0 = Auto/mailbox default, 1 = VSync/FIFO, 2 = Uncapped/immediate; `RX_VK_FIFO` and `RX_VK_IMMEDIATE` override).
- `RX_VK_UPSCALE=0|1|2`: upscaling filter (0 = off, 1 = Catmull-Rom, 2 = Lanczos).
- `RX_VK_MEMO_STAMP=0`: turns off the bind-memo stamp, which marks a buffer's pool in use on a memo hit so a pool merge cannot free memory the GPU is still reading (on by default).
- `RX_VK_PRECOMPILE=1`: builds the noted shader programs and pipelines before the game starts (off by default; boot takes about a second longer, and the first corridor and save loads no longer stall).
- `RX_VK_EXIT_IDLE=0`: turns off the bounded wait for queued GPU work on window close, which stops submitting first so a mid-frame exit cannot cut the GPU off (on by default).
- `RX_VK_PIPE_SKIP=1`: leaves a draw out of the frame while its pipeline is still building, when its targets already hold the last frame's picture; the draw waits for the pipeline by default, which is what the title press needs (left out, it showed as a black bar over the prompt).
- `HOS_FPS_LIMIT_OPT=1`: shows the FPS limit row, hidden by default (Off, 30, 60, 90, 120, 144, 165, 240); the limit paces the game and applies at once, with no environment variable needed.
- `HOS_DISPLAY_MODES=1`: lists the display's own modes and shows the Resolution row; the pick is kept as `display_mode=WxH` in `afterglow_options.ini` and applies on restart.
- `HOS_REVERB_OPT=1`: shows the Reverb row, hidden by default; off leaves the audio dry.
- `HOS_MENU_REPEAT_GAP=1`: a held arrow or D-pad in the overlay restarts its repeat after a frame longer than 150 ms, so one tap during a slow frame steps once instead of twice (off by default).
- `HOS_PAD_GLYPHS=1`: the menu's button hints are drawn as the game's own menus draw them, a thin ring around a dark disc with the pad's mark in it, instead of the plain ring and letter. Off unless it is set.
- `HOS_PAD_TYPE=0|1|2|3`: which pad's marks those hints use: 0 = Auto (follows the controller), 1 = Xbox / PC, 2 = PlayStation, 3 = Switch. It is the Controls page's Controller type row, which keeps a player's pick in `afterglow_options.ini`.
- `HOS_LIVE_HANDHELD=1`: the Handheld profile row applies while the game runs, instead of on restart (off by default).
- `HOS_HANDHELD_OPT=1`: shows the Handheld profile row, which is hidden by default: this game renders the same size docked and handheld, so the row changes nothing you see.
- `HOS_FIX_A62=5`: guards the two NULL dereferences behind the chapel cutscene crash by taking the game's own empty-device and skip paths; off by default, hits logged as `[A62FIX5 hit #n]`.
- `HOS_FIX_C1=1`: returns empty-payload defaults (`0`/`1`) when a refcounted wrapper sees a NULL payload (off by default).
- `HOS_FIX_C8=1`: skips calls on two worker paths when a child pointer is NULL (off by default).
- `RX_VK_LIVE_ROBUST=1`: the Robust buffers row then applies without a restart, on a device with `VK_EXT_pipeline_robustness` and robust buffer access 2; off, it applies on restart (a device without them keeps the restart either way).

The Ultrawide row (`ultrawide=` in `afterglow_options.ini`) has two modes for now: 0 off, 2 the monitor's shape with a centred 16:9 HUD and menus. A stored 1 is read as 2. It applies on restart.
Environment overrides: `HOS_ULTRAWIDE=0|2` overrides `ultrawide=` (`1` counts as `2`), while `HOS_PICTURE_W=<w>`, `HOS_RENDER_SIZE_W=<w>`, and `HOS_UI_CANVAS_W=<w>` override the 1080p-based target width, renderer band width (wins over `HOS_UW_KEEP_RSW`), and UI layout canvas width (`64..8192`, off unless set).

`HOS_TEXPOOL_EXTRA_MB=<n>`, off unless set, grows the texture pool by n MiB so the texture allocations a wide render size
runs out of stop being refused (they show as white textures): 400 is the tested value, at about 1 GB more VRAM
and about 2% off the frame rate (44.4 against 43.6 fps, three paired 200 s corridor runs).
`HOS_GFPOOL_EXTRA_MB=<n>` grows the Gameface pool the same way: 8 is the tested value (one 200 s run, 3440x1440 mode 1).
Both knobs grow into the same 592 MiB tail behind the last pool, and are refused together when their sum is over it; when the 2 GiB texture pool nears exhaustion (< 32 MiB spare or overrun), the log warns and points to `HOS_TEXPOOL_EXTRA_MB=400`.

`HOS_MOVIE_PILLARBOX=1` pillarboxes the game's pre-rendered movies on a screen wider than 16:9: a movie frame goes in a centred 16:9 rectangle, the scene keeps the whole width. The renderer knows a movie by the game's steady reads of a `romfs:/movie/` file (a read within the last 750 ms, cleared when the file closes), so no decoder is needed. Off by default.

`RX_VK_MOVIE_BOX=1` puts the film's own draw in the middle 16:9 of a screen wider than 16:9 instead of letting it stretch across the whole picture: the film keeps its aspect and the sides stay black (the present then takes the picture as it comes, so `HOS_MOVIE_PILLARBOX=1` no longer applies while the film is boxed). Off unless set.

`RX_VK_UI_EDGE_FILL=1` gives the UI composite quad the whole target and stretches its u, so the two strips beside the middle 16:9 repeat the layer's edge column through a clamped sampler: a menu's dim then covers the full width, while the corridor and the film keep their edges (measured within 0.5 of 255). Off unless set.

`HOS_GPARAM_FX=1` enables the effect overrides: the knob only turns the feature on, and the four `afterglow_options.ini` keys decide what is forced, each `1` by default for the game's own value and `0` to turn that effect off (`fx_vignette`, `fx_ca`, `fx_dof`, `fx_motion_blur`). With every key at `1` nothing is forced and no cache is written. At startup the host decodes the drawparam gparams, forces the keyed fields to 0 and serves the re-wrapped files from `<user>/gparam_fx`, so the game data itself is never modified. The cache is rebuilt only when a key or a source file changes. With the knob set, the overlay's Graphics page (`F1`) carries a row for each of the four keys, and the pick is read at the next boot, when the cache is built.

`HOS_FS_OVERLAY=<dir>` overrides read-only `romfs` opens with matching relative files found under `<dir>` (off by default).

`RX_VK_SSBO_PAIR_BARE=0` turns off the fix for one-frame flashes of the scene over the HUD (on by default): storage buffer pointers packed 8 bytes apart are bound up to the end of their pool instead of reading the next word as a size.

`RX_VK_SSBO_STRETCH=0` turns off the fix for single-frame scene brightness swings (on by default): a read-only storage buffer whose size word is short is bound to the end of its pool, up to 64 MB, so the reads past the size word see their data instead of zero.

## Contributing

Help is welcome and really appreciated, whether it's code, testing or bug reports.

Most needed:

- **Windows testing.** The Windows cross-build runs under Wine; testing and bug reports on real Windows hardware are welcome.
- **Testing on hardware we lack**: NVIDIA GPUs on Linux, NVIDIA and AMD GPUs on Windows, and Intel CPUs and GPUs on both. Reports with your CPU, GPU, driver version and a log help a lot.

Coding agents should read `AGENTS.md` first.

## Legal

You must own the game and dump it yourself. Do not open issues or pull requests that contain game files, keys or generated C. `scripts/check_content.sh` checks the tree for them.

Licensed under GPL-3.0-or-later; see `LICENSE`. Third-party code and its licenses are listed in `THIRD_PARTY_NOTICES.md`.
The overlay's serif face is EB Garamond, embedded in the renderer under the SIL Open Font License 1.1 (see `THIRD_PARTY_NOTICES.md`).

*The Duskbloods* is a trademark of its owners. This project is not affiliated with or endorsed by them.
