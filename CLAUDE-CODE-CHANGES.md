# Changes from Claude Code (2026-09-27)

Made on top of commit `25e353c` ("i guess bro"). Each change is a separate
commit and a separate file in `patches/`, so any of them can be taken or skipped.
Nothing in the rendering or input code was touched.

## Patch 1: file paths use `/` on PSP (`patches/0001-*.patch`)

On PSP the code built paths with a Windows backslash (`umd0:\srb2.wad`). The
PPSSPP emulator rejects that, so the game could not find its data there. Six
`#if defined(LINUX) || defined(__MACH__)` lines gain `|| defined(PSP)`, in
`d_main.c` (data files, config), `d_clisrv.c` (netgame temp save) and
`g_game.c` (gamedata/save file). `/` also works on real hardware.

## Patch 2: one-command build and emulator run (`patches/0002-*.patch`)

- `src/makefile` finds the toolchain with `psp-config`. Current releases install
  to `/opt/pspdev`, not `/usr/local/pspdev`.
- `./build.sh` builds `build/EBOOT.PBP`. If it fails, it prints only the errors,
  short enough to paste into a chat.
- `./run.sh` opens the build in PPSSPP. `./run.sh log` runs it without a window
  and prints what the game wrote to its console. That's the fastest way to see
  where it stops.

## Found: the data files don't match this source code

The game checks its data with MD5 checksums (`d_main.c`, the `W_VerifyFileMD5`
lines; that check is switched off for PSP). Comparing `bin/Release` against them:

| File | Result |
|---|---|
| sonic.plr, auto/bomb/home/rail/infn.wpn, drill.dta, soar.dta | match |
| **srb2.srb** | different (and has no `CBLEFT`/`CBRIGHT` console graphics, which the code requires) |
| **tails.plr**, **knux.plr** | different (use `runonwater`, a setting this 1.09 code doesn't know) |
| **zim.dta** | missing |

In PPSSPP the build now loads all files, then stops with
`W_GetNumForName: CBLEFT not found!`. If that one is skipped, it stops next with
`R_AddSkins: Unknown keyword 'runonwater' in S_SKIN (WAD tails.plr)`.
So those files are from a newer SRB2 release.

**Question:** which data files are on the memory stick of the PSP that reaches
gameplay? Their MD5s (`md5sum *`) would tell us. The correct `srb2.srb` has MD5
`31bec98b8840391f46cb54b14f57c162`.
