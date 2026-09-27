# Status

A handoff, not a history: what works now, what is broken, what to do next.
Rules are in `CLAUDE.md`. History is in `git log`. Update this file at the end of every session.

Last updated: 2026-09-27.

## Works (checked in PPSSPP unless marked)
- Builds with the current toolchain: `./build.sh`.
- Boots with the official 1.09 data (all 12 checksums match), reaches the title
  screen and menus. Single player starts a level through the original 1.09 code path.
- Picture: correct at 480x272 (checked by eye in PPSSPP).
- Controls: menu and gameplay, standard key events from `src/psp/i_pspinput.c`.
  D-pad/stick = arrows, Cross jump/confirm, Circle fire/back, Square spin,
  Triangle lightdash, L/R strafe, Start menu, Select scores.
- Sonic is blue (the startup hack that forced colour 1, Grey, is gone).
- Music: OGG plays through the correct decoder (`-lvorbisfile`) and straight from
  memory (no temp file on the memory stick per song change).
- Real PSP: the owner's earlier builds boot on hardware. The builds since
  2026-09-27 have **not** been tried on a PSP yet.

## Broken or unknown
- **Speed on a real PSP: not measured.** Turn on the frame-rate display with
  `vid_ticrate "On"` in `config.cfg` and note the number in a few places (title,
  GFZ1 start, busy areas), each time something performance-related changes.
- **Sound effects in the menu:** reported silent before the music fix; recheck.
- **MIDI music is silent**: no `timidity.cfg` or instrument patches. 1.09 plays the
  OGG (`O_`) version of every song when it exists, so this only matters for songs
  that exist only as MIDI (`D_`). Not investigated.
- **Intro animation before the menu:** reported broken; not investigated since the
  data and display fixes. Recheck first.

## Next steps (in order)
1. Try this build on a real PSP with `vid_ticrate "On"`; write the numbers here.
2. Performance candidates, cheapest first. Each needs a before/after number on hardware:
   - OGG decoding runs on the CPU every frame (libvorbis, floating point). Tremor
     (integer decoder) is usually much cheaper on this CPU, but it needs an SDL_mixer
     built for Tremor; the toolchain's SDL_mixer is built for libvorbisfile.
     Quick test: set `digmusic "Off"` (or turn the music volume to 0) and compare fps.
   - Compiler flags: `-Os -ffloat-store` come from the PC makefile. `-ffloat-store`
     exists for x87 PCs and only slows float code on MIPS; `-O2` may beat `-Os`.
3. GPU 3D renderer (`src/hardware/r_psp/`): draft only. Missing before it can work:
   persistent texture storage (it uses per-frame `sceGuGetMemory`), the camera
   transform in `SetTransform`, and building the `hw_*.c` renderer files for PSP.
4. WLAN multiplayer and addon support: not started.

## Tried and ruled out
- `PSP_LARGE_MEMORY_SUPPORT()`: not a PSP SDK macro; did nothing. Extra RAM comes
  from `MEMSIZE=1` in `PARAM.SFO`.
- 8-bit SDL display surface on PSP: SDL's PSP driver scrambles it (four squeezed copies).
- Linking Tremor (`-lvorbisidec`) with the toolchain's SDL_mixer: same function name
  (`ov_read`), different arguments, so music decodes to noise.
