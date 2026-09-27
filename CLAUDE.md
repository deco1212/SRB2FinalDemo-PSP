# SRB2 1.09 → PSP: rules for any AI working on this repo

**Read `docs/STATUS.md` first, every session.** It says what works, what is broken and
what to do next. This file holds only the rules. On claude.ai, paste this file into the
Project's instructions and keep `docs/STATUS.md` in the Project's files.

## What this is
A port of Sonic Robo Blast 2 **Final Demo 1.09** (2005, GPL v2, Doom Legacy engine) to the
PSP. Target: PSP-2000 and later (64 MB, `MEMSIZE=1`), CPU at the default **222 MHz**
(owner's decision). Goals: hardware acceleration, WLAN multiplayer, addon support.

## The reference: official 1.09 source
The code started as an exact copy of the official 1.09 source. Everything that differs
from it is port work and must be explainable. Get the reference from the Internet
Archive, item `srb2collection`, file `FinalDemo109.exe` (7-Zip opens it; inside is
`SRB2Src109.exe`, the source). The same installer holds the matching game data: all
12 MD5 checksums in `d_main.c` (`W_VerifyFileMD5`) match `bin/Release`.
When something is broken, **diff against the official file first**.

## Hard rules
1. **It must compile before it is committed.** Run `./build.sh`. A web chat cannot
   compile, so paste the build errors back into the chat, fix, rebuild.
2. **Never add stub functions to silence linker errors.** A missing symbol means a file
   is not being built or a feature is not ported. Find which. The one stub file is
   `src/psp/i_stub.c` (networking and CD audio, which the PSP does not have). If a stub is
   truly needed, it goes there, once.
3. **PSP code lives in `src/psp/`.** Shared files only get small, commented
   `#ifdef PSP` hooks that call into it.
4. **Gameplay code stays identical to official 1.09** (`p_*.c`, `g_game.c`, `info.c`,
   `m_*.c` ...). A comment that says "restores Sonic's native colour" is not evidence;
   the source tables are (`Color_Names` in `r_draw.c`: 1 is Grey, Sonic's 7 is Blue).
5. **PSP facts come from the SDK headers** (`/opt/pspdev/psp/sdk/include`) or PSPSDK docs,
   never from memory. A macro or function that is not in the headers does not exist
   (`PSP_LARGE_MEMORY_SUPPORT()` was one).
6. **The emulator (PPSSPP) tests correctness; only a real PSP measures speed.**
   Every performance claim says whether it was measured on hardware.
7. **Several possible causes → no patch yet.** List them and the one test that tells them
   apart. Add dead ends to the "Tried and ruled out" list in `docs/STATUS.md`.
8. **Commit source, not build output.** `build/` and `objs/` are ignored.
   `bin/Release/EBOOT.PBP` is refreshed only for a build meant for the PSP.
9. **End every session by updating `docs/STATUS.md`.**

## Build and run (Linux, toolchain in /opt/pspdev)
```
./build.sh            # -> build/EBOOT.PBP; prints only errors if it fails
./build.sh clean      # full rebuild (after header or makefile changes)
./run.sh              # play it in PPSSPP (window)
./run.sh log 40       # run 40 s without a window, print the game's console
```
On a PSP: copy `build/EBOOT.PBP` plus every file in `bin/Release` except `srb2` into
`ms0:/PSP/GAME/SRB2/`.

## Layout
| Path | What |
|---|---|
| `src/psp/` | PSP-only code: input, video output, stubs |
| `src/sdl/` | SDL 1.2 platform layer (sound, system, video), shared with PC |
| `src/hardware/r_psp/` | Draft GU 3D renderer (not built yet: the build uses `NOHW=1`) |
| `bin/Release/` | 1.09 game data, PSP config, last PSP build |
| `docs/STATUS.md` | Current state and next steps |
