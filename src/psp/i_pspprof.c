// psp/i_pspprof.c
// See i_pspprof.h. Times come from the PSP's microsecond clock; in PPSSPP
// that clock follows the emulator's estimate of PSP CPU time, so the numbers
// are indicative there and exact only on hardware.
// Other threads (audio mixing, music decoding) do not appear as sections:
// their cost shows up as time stolen from whichever section was running.
// The GE (the PSP's GPU) runs at the same time as the CPU, so its own time
// is not measured directly: "gpu wait" is how long the CPU sat waiting for it
// at the end of a frame. Near 0 = the GE keeps up; large = the GE is the limit.
#ifdef PSP_PROFILE
#include <pspthreadman.h>
#include <stdio.h>
#include <string.h>

#include "../doomdef.h"
#include "../m_argv.h"
#include "i_pspprof.h"

void I_OutputMsg(const char *fmt, ...);

static const char *const sectionnames[NUMPROF] =
	{"logic", "3d", "display", "blit", "gpuwait", "vsync", "map", "sprites", "driver", "gametic", "sfxmix", "floors", "walls", "spritefind", "wallbuild", "idle"};
static const char *const countnames[NUMPROFC] =
	{"polys", "verts", "texuploads", "texuploadKB", "listKB", "mappasses", "gametics", "drawcalls", "texbinds"};

static unsigned int started[NUMPROF];
static unsigned int total[NUMPROF]; // microseconds this report period
static unsigned int counts[NUMPROFC];
static unsigned int texHeld;
static unsigned int frames, passes;
static unsigned int periodstart;
static unsigned int periodrun; // main thread's own CPU time at periodstart

// CPU time the main thread has actually run, in microseconds. The rest of a
// second went to other threads (sound mixing, music decoding, the system) or
// to waiting (idle, gpuwait, vsync).
static unsigned int MainThreadRunTime(void)
{
	SceKernelThreadRunStatus st;
	memset(&st, 0, sizeof(st));
	st.size = sizeof(st);
	if (sceKernelReferThreadRunStatus(sceKernelGetThreadId(), &st) < 0)
		return 0;
	return st.runClocks.low;
}

// Report lines are kept here and written to profile.txt every few seconds:
// opening a file on the memory stick costs milliseconds, so not every second.
#define FILE_EVERY 5
static char fileBuf[FILE_EVERY * 768];
static int fileLines;
static char filePath[300];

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

void I_PSPProfCount(profcount_t c, unsigned int n)
{
	counts[c] += n;
}

void I_PSPProfTexHeld(unsigned int bytes)
{
	texHeld = bytes;
}

static void SaveLines(void)
{
	FILE *f;

	if (!filePath[0])
	{
		// next to EBOOT.PBP: myargv[0] is its full path on the memory stick
		const char *slash = (myargc > 0 && myargv[0]) ? strrchr(myargv[0], '/') : NULL;
		if (slash && slash - myargv[0] < (int)sizeof(filePath) - 16)
			sprintf(filePath, "%.*s/profile.txt", (int)(slash - myargv[0]), myargv[0]);
		else
			strcpy(filePath, "profile.txt");
		f = fopen(filePath, "w"); // a fresh file each run
	}
	else
		f = fopen(filePath, "a");
	if (f)
	{
		fputs(fileBuf, f);
		fclose(f);
	}
	fileBuf[0] = 0;
	fileLines = 0;
}

// ms with one decimal, per displayed frame
#define MS(x) (frames ? (x) / frames / 1000 : 0), (frames ? (x) / frames / 100 % 10 : 0)

void I_PSPProfFrame(void)
{
	unsigned int now = sceKernelGetSystemTimeLow();
	unsigned int elapsed;
	int s, n;
	char line[768];

	passes++;
	if (!periodstart)
	{
		periodstart = now;
		periodrun = MainThreadRunTime();
	}
	elapsed = now - periodstart;
	if (elapsed < 1000000)
		return;

	// Full line: fps, then per section the average ms per displayed frame and
	// its share of the whole second, then the per-frame counts.
	n = snprintf(line, sizeof(line), "PROF %u fps |",
		(frames * 1000000 + elapsed / 2) / elapsed);
	for (s = 0; s < NUMPROF; s++)
		n += snprintf(line + n, sizeof(line) - n, " %s %u.%ums %u%%", sectionnames[s], MS(total[s]),
			(unsigned int)((unsigned long long)total[s] * 100 / elapsed));
	n += snprintf(line + n, sizeof(line) - n, " |");
	for (s = 0; s < NUMPROFC; s++)
	{
		unsigned int per = frames ? counts[s] * 10 / frames : 0; // tenths
		if (s == PROFC_UPLOADBYTES || s == PROFC_LISTBYTES)
			per /= 1024; // bytes -> KB
		n += snprintf(line + n, sizeof(line) - n, " %s %u.%u", countnames[s], per / 10, per % 10);
	}
	{
		// Time other threads took while the main thread wanted to run:
		// the second, minus the main thread's own CPU time, minus its waits.
		unsigned int run = MainThreadRunTime() - periodrun;
		unsigned int waits = total[PROF_IDLE] + total[PROF_GPUWAIT] + total[PROF_VSYNC];
		unsigned int others = (elapsed > run + waits) ? elapsed - run - waits : 0;
		n += snprintf(line + n, sizeof(line) - n, " | mainthread %u%% otherthreads %u%%",
			(unsigned int)((unsigned long long)run * 100 / elapsed),
			(unsigned int)((unsigned long long)others * 100 / elapsed));
	}
	snprintf(line + n, sizeof(line) - n, " | textures held %uKB | loop passes %u\n", texHeld / 1024, passes);
	I_OutputMsg("%s", line);

	if (strlen(fileBuf) + strlen(line) < sizeof(fileBuf))
		strcat(fileBuf, line);
	if (++fileLines >= FILE_EVERY)
		SaveLines();

	// Short version on screen
	CONS_Printf("%u fps logic %u.%u 3d %u.%u gpu %u.%u polys %u\n",
		(frames * 1000000 + elapsed / 2) / elapsed,
		MS(total[PROF_TICS]), MS(total[PROF_RENDER]), MS(total[PROF_GPUWAIT]),
		frames ? counts[PROFC_POLYS] / frames : 0);

	for (s = 0; s < NUMPROF; s++)
		total[s] = 0;
	for (s = 0; s < NUMPROFC; s++)
		counts[s] = 0;
	frames = passes = 0;
	periodstart = sceKernelGetSystemTimeLow(); // file writing and printing not counted
	periodrun = MainThreadRunTime();
}
#endif
