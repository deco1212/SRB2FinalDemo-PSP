// psp/i_pspgl.c
// The PSP version of sdl/ogl_sdl.c: the four functions sdl/i_video.c and
// sdl/hwsym_sdl.c call in hardware-render mode, here driving the GE through
// hardware/r_psp/r_psp.c instead of an OpenGL context. Built only for a
// hardware-render PSP build (no NOHW=1), in place of ogl_sdl.c.
#include "../hardware/r_psp/r_psp.h" // first: defines _CREATE_DLL_ for the HWRAPI declarations

#include <SDL/SDL.h> // ogl_sdl.h names SDL_Surface
#include "../sdl/ogl_sdl.h"
#include "../screen.h"
#include "../hardware/hw_main.h"
#include "i_pspvideo.h"
#include "i_pspcrumb.h"

#define MIN(x,y) ( ((x)<(y)) ? (x) : (y) )

// sdl/i_video.c expects the glue to own this (ogl_sdl.c does). The PSP draws
// through the GE, not an SDL surface, so it stays NULL, as in software mode.
SDL_Surface *vidSurface = NULL;

// Set up the screen for hardware rendering. The PSP has one mode, its
// 480x272 screen, whatever size is asked for; the engine reads the size
// back from vid.width/vid.height.
boolean OglSdlSurface(int w, int h, boolean isFullscreen)
{
	static boolean started = false;

	(void)w; (void)h; (void)isFullscreen;
	vid.width = 480;
	vid.height = 272;

	if (!started)
	{
		PSP_CRUMB("OglSdlSurface: GE setup for the hardware renderer");
		I_PSPVideoInit();   // VRAM buffers, depth buffer, display on
		PSPGL_SetStates();  // SetModelView + SetStates in ogl_sdl.c
		started = true;
		PSP_CRUMB("OglSdlSurface: GE ready");
	}

	HWR_Startup();
	return true;
}

void OglSdlFinishUpdate(boolean vidwait)
{
	PSPGL_FinishFrame(vidwait);
}

void OglSdlShutdown(void)
{
	PSPGL_Flush();
	I_PSPVideoShutdown();
}

// As in ogl_sdl.c, minus SDL_SetGamma, which the PSP does not have: the
// gamma is always applied to the palette here.
EXPORT void HWRAPI( OglSdlSetPalette ) (RGBA_t *palette, RGBA_t *gamma)
{
	int i;
	byte redgamma = gamma->s.red, greengamma = gamma->s.green, bluegamma = gamma->s.blue;

	PSP_CRUMB("OglSdlSetPalette");

	for (i = 0; i < 256; i++)
	{
		myPaletteData[i].s.red   = (byte)MIN((palette[i].s.red   * redgamma)  /127, 255);
		myPaletteData[i].s.green = (byte)MIN((palette[i].s.green * greengamma)/127, 255);
		myPaletteData[i].s.blue  = (byte)MIN((palette[i].s.blue  * bluegamma) /127, 255);
		myPaletteData[i].s.alpha = palette[i].s.alpha;
	}
	// The palette changed: new CLUTs for the 8-bit textures; the 16-bit ones
	// are converted again.
	PSPGL_PaletteChanged();
}
