# Status

A handoff, not a history: what works now, what is broken, what to do next.
Rules are in `CLAUDE.md`. History is in `git log`. Update this file at the end of every session.

Last updated: 2026-11-08.

## Session 2026-11-08 (claude.ai with repo access): why the console shut off
- Cause found, with a controlled experiment: the engine keeps all 13 data files
  open at once (`wadfile_t.handle`) and opens each a second time for its
  checksum. The owner's PSP-3000 (custom firmware) refuses the 14th open
  descriptor (0-12 work; with stdio's 3 and the crumb log's own handle, a probe
  opened 9 more). The checksum `fopen` returned NULL on the 9th file and
  `md5_stream(NULL)` crashed. Giving the crumb log one permanent handle moved
  the crash from the 10th file to the 9th. Why the limit is 13 is not known (the
  errno of the failed open was not reliable).
- Fix: `src/w_wad.c`, `W_GetHandle` with `MAX_OPEN_WADS` 4. Each data file is
  closed after loading and reopened when a lump is read. The checksum code is
  unchanged. Hardware run: all files load, the GPU output runs (30 frames
  logged), startup reaches `R_Init`.
- Second hardware crash (2026-12-02): after the config, the console shut off in
  `G_LoadGameData`. `gamedata.dat` holds a 4-byte value at offset 1561, and the
  little-endian `READLONG`/`WRITELONG` in `byteptr.h` do plain 4-byte loads and
  stores, which fault at unaligned addresses on a real PSP (PPSSPP allows them).
  Fix: a PSP branch in `byteptr.h` that copies every value byte by byte. This
  also covers save games and anything else built with those macros. Tested on
  the PC with an alignment checker; not yet run on hardware.
- New tool: `./build.sh crumbs` writes `crumbs.txt` into the game folder
  (`src/psp/i_pspcrumb.*`): startup progress, each GPU step of the first 30
  frames, free-RAM numbers and a file-handle probe. It closes the file after
  every line, so it survives a power-off. It slows startup; use it only to hunt
  crashes.

## Session 2026-09-27 (Claude Code) in one list
Each item is its own commit; `git log` has the reasons and measurements.
- Game data replaced with the official 1.09 files (three were 1.09.4, one missing).
- File paths use `/` on PSP; build finds the toolchain; `build.sh`, `run.sh`, profiler.
- Removed the startup hack in `d_clisrv.c` (wiped player 1, forced Grey, skipped the menu).
- Input rewritten as `src/psp/i_pspinput.c`; music decoder link fixed; music from memory.
- Screen output through the GPU (`src/psp/i_pspvideo.c`), 320x200 scaled; no vblank wait.
- Merged the owner's commit ab7d2bf: kept `hardware/r_psp/`, dropped the pasted stubs
  (the merge commit lists why).
- Removed tracked `objs/` and Windows DLLs. `bin/Release/EBOOT.PBP` is a current build.

## Works (checked in PPSSPP unless marked)
- Builds with the current toolchain: `./build.sh`.
- Boots with the official 1.09 data (all 12 checksums match), reaches the title
  screen and menus. Single player starts a level through the original 1.09 code path.
- Picture: the engine renders 320x200 in 256 colours; `src/psp/i_pspvideo.c` hands
  the frame to the GPU as an 8-bit texture, which scales it to 435x272 (black bars left
  and right). Not yet checked by eye on a PSP.
- Controls: menu and gameplay, standard key events from `src/psp/i_pspinput.c`.
  D-pad/stick = arrows, Cross jump/confirm, Circle fire/back, Square spin,
  Triangle lightdash, L/R strafe, Start menu, Select scores.
- Sonic is blue (the startup hack that forced colour 1, Grey, is gone).
- Music: OGG plays through the correct decoder (`-lvorbisfile`) and straight from
  memory (no temp file on the memory stick per song change).
- Real PSP (owner's PSP-3000, custom firmware): until 2026-11-08 these builds shut
  the console off while loading the data files (see the session above). With the
  handle cache startup runs through to `R_Init`. Title screen and gameplay on
  hardware: not yet confirmed.

## Broken or unknown
- **The PSP folder must hold the official data, exactly the files in `bin/Release`**
  (not `srb2`, `srb2.wad`, the DLLs). A September set (`tails.plr` with the
  `runonwater` skin keyword, a 35 MB `srb2.wad`, a `config.cfg` full of `gr_*`
  commands, no `zim.dta`) stops the game with `I_Error: R_AddSkins: Unknown keyword
  'runonwater'`. `IdentifyVersion` prefers `srb2.wad` over `srb2.srb`, and the
  checksum check is compiled out on PSP (`#ifndef PSP` in `d_main.c`), so wrong
  data loads silently. All 12 checked files in `bin/Release` match the checksums.
- **Speed on a real PSP: not measured.** Turn on the frame-rate display with
  `vid_ticrate "On"` in `config.cfg` and note the number in a few places (title,
  GFZ1 start, busy areas), each time something performance-related changes.
- **Sound effects in the menu:** reported silent before the music fix; recheck.
- **MIDI music is silent**: no `timidity.cfg` or instrument patches. 1.09 plays the
  OGG (`O_`) version of every song when it exists, so this only matters for songs
  that exist only as MIDI (`D_`). Not investigated.
- **Intro animation before the menu:** reported broken; not investigated since the
  data and display fixes. Recheck first.

## Performance (PPSSPP, 222 MHz, `./build.sh profile`)
PPSSPP estimates PSP CPU time, so these are indicative; a real PSP is the final word.
| Date | Build | Title | MAP01 start | Where the time goes (MAP01, per frame) |
|---|---|---|---|---|
| 2026-09-27 | SDL 16-bit output, 480x272 | 15-20 fps | 6 fps | screen update 65 ms, 3D view 60 ms, game logic 24 ms, HUD etc. 9 ms |
| 2026-09-27 | GU output (T8 texture), 320x200, vid_wait on | 35 fps (cap) | 14 fps | 3D view 42 ms, screen update 12 ms (vblank wait), game logic 9 ms |
| 2026-09-27 | same, vid_wait off (new default) | 35 fps (cap) | 17 fps | 3D view 42 ms, game logic 9 ms, HUD etc. 8 ms, screen update 0 ms |

Compiler flags (`PSPOPT`): `-Os -ffloat-store`, `-Os`, `-O2` measured equal within noise
in MAP01 (6 fps build). Recheck on hardware.

How to measure: `./build.sh profile`, then `./run.sh log 40` (title). For a level, put
`devmode 1` and `map map01` on two lines in the emulator's `autoexec.cfg` (in
`~/.config/ppsspp/PSP/GAME/SRB2TEST/`), run, then delete that file.

## Next steps (in order)
1. Try this build on a real PSP with `vid_ticrate "On"`; write the numbers here.
2. Performance candidates, cheapest first. Each needs a before/after number on hardware:
   - OGG decoding runs on the CPU every frame (libvorbis, floating point). Tremor
     (integer decoder) is usually much cheaper on this CPU, but it needs an SDL_mixer
     built for Tremor; the toolchain's SDL_mixer is built for libvorbisfile.
     Quick test: Options > Sound > Digital Music off, compare fps.
   - The software 3D view is now the main cost (42 of ~58 ms per frame in MAP01).
     Split it further with the profiler (walls, floors/planes, sprites) before
     choosing: faster column/span drawers, or the GPU 3D renderer (step 3).
3. GPU 3D renderer (`src/hardware/r_psp/`): draft only. Missing before it can work:
   persistent texture storage (it uses per-frame `sceGuGetMemory`), the camera
   transform in `SetTransform`, and building the `hw_*.c` renderer files for PSP.
4. WLAN multiplayer and addon support: not started.
5. Above 35 fps: 1.09 runs its game logic at 35 tics per second (`TICRATE`) and only
   draws when a tic has passed, so 35 fps is the ceiling. 60 fps needs frame
   interpolation (drawing between tics), which later SRB2 versions added. Only worth
   it once the 3D view is fast enough to draw 60 frames.

## Tried and ruled out
- Memory as the cause of the console shutting off: `Z_Init`'s 32 MB `malloc`
  succeeds on the PSP-3000 and the zone is cleared. "system memory 16MB free" is a
  placeholder: `I_GetFreeMem` returns 16 MB on any platform the code does not know.
- `srb2.wad` next to `srb2.srb`: the wrong file gets loaded, but removing it did
  not stop the shutdown.
- A PRX build: `BUILD_PRX` is set in `src/makefile.cfg` but nothing uses it; the
  binary is a plain ELF.
- Damaged copies on the memory stick: the stick's files hash the same as the PC's
  (`drill.dta` is byte-identical to the September one that loaded in the emulator).
- `src/psp_stubs.c` (commit 270cc1b) is not built by any makefile: dead code.
- `PSP_LARGE_MEMORY_SUPPORT()`: not a PSP SDK macro; did nothing. Extra RAM comes
  from `MEMSIZE=1` in `PARAM.SFO`.
- 8-bit SDL display surface on PSP: SDL's PSP driver scrambles it (four squeezed copies).
- Linking Tremor (`-lvorbisidec`) with the toolchain's SDL_mixer: same function name
  (`ov_read`), different arguments, so music decodes to noise.
