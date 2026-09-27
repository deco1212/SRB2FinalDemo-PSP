// psp/i_pspprof.c
// See i_pspprof.h. Times come from the PSP's microsecond clock; in PPSSPP
// that clock follows the emulator's estimate of PSP CPU time, so the numbers
// are indicative there and exact only on hardware.
// Other threads (audio mixing, music decoding) do not appear as sections:
// their cost shows up as time stolen from whichever section was running.
#ifdef PSP_PROFILE
#include <pspthreadman.h>
#include <stdio.h>

#include "../doomdef.h"
#include "i_pspprof.h"

void I_OutputMsg(const char *fmt, ...);

static const char *const sectionnames[NUMPROF] = {"tics", "render", "display", "blit", "idle"};

static unsigned int started[NUMPROF];
static unsigned int total[NUMPROF]; // microseconds this report period
static unsigned int frames, passes;
static unsigned int periodstart;

void I_PSPProfBegin(profsection_t s)
{
	started[s] = sceKernelGetSystemTimeLow();
}

void I_PSPProfEnd(profsection_t s)
{
	total[s] += sceKernelGetSystemTimeLow() - started[s];
	if (s == PROF_DISPLAY)
		frames++;
}

void I_PSPProfFrame(void)
{
	unsigned int now = sceKernelGetSystemTimeLow();
	unsigned int elapsed;
	int s;

	passes++;
	if (!periodstart)
		periodstart = now;
	elapsed = now - periodstart;
	if (elapsed < 1000000)
		return;

	// fps, then per section: average ms per displayed frame and % of the period
	{
		char line[256];
		int n = snprintf(line, sizeof(line), "PROF %u fps |",
			(frames * 1000000 + elapsed / 2) / elapsed);
		for (s = 0; s < NUMPROF; s++)
			n += snprintf(line + n, sizeof(line) - n, " %s %u.%ums %u%%", sectionnames[s],
				frames ? total[s] / frames / 1000 : 0,
				frames ? total[s] / frames / 100 % 10 : 0,
				(unsigned int)((unsigned long long)total[s] * 100 / elapsed));
		snprintf(line + n, sizeof(line) - n, " | loop passes %u\n", passes);
		I_OutputMsg("%s", line);
	}

	for (s = 0; s < NUMPROF; s++)
		total[s] = 0;
	frames = passes = 0;
	periodstart = now;
}
#endif
