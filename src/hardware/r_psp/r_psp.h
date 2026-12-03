// hardware/r_psp/r_psp.h
// PSP GE (sceGu) driver for the hardware renderer (hardware/hw_*.c).
// The PSP counterpart of hardware/r_opengl/r_opengl.h.

#ifndef _R_PSP_H_
#define _R_PSP_H_

#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspgu.h>
#include <pspgum.h>

#define _CREATE_DLL_ // the HWRAPI functions are real functions, linked statically
#include "../../doomdef.h"
#include "../hw_drv.h"

// The current palette, with gamma applied (filled by OglSdlSetPalette in
// psp/i_pspgl.c, as ogl_sdl.c fills it for OpenGL). Paletted textures are
// converted through it.
extern RGBA_t myPaletteData[256];

// Called by psp/i_pspgl.c, the PSP version of sdl/ogl_sdl.c:
void PSPGL_SetStates(void);               // once, after I_PSPVideoInit: GE state as SetStates in r_opengl.c
void PSPGL_FinishFrame(boolean vidwait);  // end of frame: run the display list, show the frame
void PSPGL_Flush(void);                   // forget all textures, as Flush in r_opengl.c
void PSPGL_PaletteChanged(void);          // new palette: new CLUTs, 16-bit textures converted again

#endif //_R_PSP_H_
