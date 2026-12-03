// psp/i_pspprof.h
// Frame-time profiler for the PSP build. Build with `./build.sh profile`
// (software renderer) or `./build.sh hwprofile` (hardware renderer). Once a
// second it shows a short line on screen (as a console message), prints the
// full line to stderr (shown by `./run.sh log` in PPSSPP) and saves it to
// profile.txt next to EBOOT.PBP, so the numbers from a real PSP can be read
// afterwards. In normal builds every macro compiles to nothing.
#ifndef __I_PSPPROF__
#define __I_PSPPROF__

typedef enum
{
	PROF_TICS,    // TryRunTics: game logic
	PROF_RENDER,  // R_RenderPlayerView / HWR_RenderPlayerView: the 3D view (CPU side)
	PROF_DISPLAY, // all of D_Display, including RENDER, BLIT and the HUD
	PROF_BLIT,    // I_FinishUpdate: getting the finished frame onto the screen
	PROF_GPUWAIT, // hardware renderer: CPU waiting for the GE to finish the frame (inside BLIT)
	PROF_VSYNC,   // hardware renderer: waiting for the screen to show the last frame
	PROF_HWBSP,   // hardware renderer: walking the map (walls, floors, ceilings), inside RENDER
	PROF_HWSPRITES, // hardware renderer: drawing the sprites, inside RENDER
	PROF_DRIVER,  // hardware renderer: CPU time inside the GE driver's DrawPolygon, inside the above
	PROF_GAMETIC, // G_Ticker: the game simulation itself, inside TICS
	PROF_SFXMIX,  // mixing sound effects (audio thread, so not inside any other section)
	PROF_HWPLANES,     // inside "map": floors and ceilings (flat lookup + HWR_RenderPlane)
	PROF_HWWALLS,      // inside "map": walls (HWR_AddLine: clipping, building, drawing walls)
	PROF_HWADDSPRITES, // inside "map": finding and projecting the sprites in view
	PROF_HWWALLBUILD,  // inside "walls": building and drawing the visible wall pieces (HWR_StoreWallRange)
	PROF_IDLE,    // main loop waiting for the next tic
	NUMPROF
} profsection_t;

// Things counted per frame (averaged per displayed frame in the report).
typedef enum
{
	PROFC_POLYS,     // polygons sent to the GE
	PROFC_VERTS,     // vertices sent to the GE
	PROFC_UPLOADS,   // textures converted for the GE (new or after a palette change)
	PROFC_UPLOADBYTES, // size of those textures (reported in KB)
	PROFC_LISTBYTES,   // vertex data written into the display list (reported in KB)
	PROFC_BSPPASSES,   // times the map was walked (gr_mlook draws up to 4 directions)
	PROFC_GAMETICS,    // game tics run
	PROFC_DRAWCALLS,   // draw commands sent to the GE (several polygons each, when batched)
	PROFC_TEXBINDS,    // texture changes on the GE (each one ends a batch)
	NUMPROFC
} profcount_t;

#ifdef PSP_PROFILE
void I_PSPProfBegin(profsection_t s);
void I_PSPProfEnd(profsection_t s);
void I_PSPProfCount(profcount_t c, unsigned int n);
void I_PSPProfTexHeld(unsigned int bytes); // all textures the driver holds right now
void I_PSPProfFrame(void); // once per main-loop pass; reports every second
#define PROF_BEGIN(s) I_PSPProfBegin(s)
#define PROF_END(s) I_PSPProfEnd(s)
#define PROF_COUNT(c, n) I_PSPProfCount(c, n)
#define PROF_TEXHELD(b) I_PSPProfTexHeld(b)
#define PROF_FRAME() I_PSPProfFrame()
#else
#define PROF_BEGIN(s)
#define PROF_END(s)
#define PROF_COUNT(c, n)
#define PROF_TEXHELD(b)
#define PROF_FRAME()
#endif

#endif
