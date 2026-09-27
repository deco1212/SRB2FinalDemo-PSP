// psp/i_pspprof.h
// Frame-time profiler for the PSP build. Build with `./build.sh profile`; it
// prints one line per second to stderr (shown by `./run.sh log`). In normal
// builds every macro compiles to nothing.
#ifndef __I_PSPPROF__
#define __I_PSPPROF__

typedef enum
{
	PROF_TICS,    // TryRunTics: game logic
	PROF_RENDER,  // R_RenderPlayerView: software 3D view
	PROF_DISPLAY, // all of D_Display, including RENDER, BLIT and the HUD
	PROF_BLIT,    // I_FinishUpdate: getting the finished frame onto the screen
	PROF_IDLE,    // main loop waiting for the next tic
	NUMPROF
} profsection_t;

#ifdef PSP_PROFILE
void I_PSPProfBegin(profsection_t s);
void I_PSPProfEnd(profsection_t s);
void I_PSPProfFrame(void); // once per main-loop pass; prints every second
#define PROF_BEGIN(s) I_PSPProfBegin(s)
#define PROF_END(s) I_PSPProfEnd(s)
#define PROF_FRAME() I_PSPProfFrame()
#else
#define PROF_BEGIN(s)
#define PROF_END(s)
#define PROF_FRAME()
#endif

#endif
