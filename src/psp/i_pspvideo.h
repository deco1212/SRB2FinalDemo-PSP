// psp/i_pspvideo.h
// Direct sceGu (PSP GE) video output, replacing SDL's video path on PSP.
//
// The game still renders in software into an 8-bit paletted buffer at the
// engine's native 320x200 resolution (see vid.buffer / screens[0] in
// sdl/i_video.c). Instead of asking SDL for a 16-bit surface and having SDL
// convert every 8-bit pixel to 16-bit on the CPU each frame (and doing so at
// 480x272, i.e. more than twice the pixel count), we hand the finished 8-bit
// frame straight to the GPU as a GU_PSM_T8 texture with a 256-colour CLUT and
// let it scale the frame to the screen for free.
#ifndef __I_PSPVIDEO__
#define __I_PSPVIDEO__

#include "../doomtype.h"

// Set up the GE: allocate the draw/display buffers in VRAM and turn the
// display on. Call once, before the first I_PSPVideoFinishUpdate.
void I_PSPVideoInit(void);

// Upload a new 256-colour palette. Reuses the RGBA_t data i_video.c already
// builds for I_SetPalette (byte order red,green,blue,alpha matches the
// GU_PSM_8888 CLUT format used here, so no reformatting is needed).
void I_PSPVideoSetPalette(const RGBA_t *palette);

// Send one finished frame to the screen. "frame" is the 8-bit paletted
// buffer (screens[0]), "width"/"height" its size in pixels and "rowbytes"
// its stride; these usually are vid.width, vid.width, vid.height and
// vid.rowbytes. Textures the frame with the current CLUT, scales it to the
// PSP's 480x272 screen keeping its aspect ratio (letterboxed left/right),
// and flips. If "vidwait" is set, waits for vblank before flipping so the
// swap doesn't tear, matching cv_vidwait in i_video.c.
void I_PSPVideoFinishUpdate(const byte *frame, int width, int height, int rowbytes, boolean vidwait);

// Tear down the GE. Call once at shutdown.
void I_PSPVideoShutdown(void);

#endif
