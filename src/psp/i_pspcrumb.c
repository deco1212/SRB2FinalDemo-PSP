// psp/i_pspcrumb.c
// Breadcrumb log, see i_pspcrumb.h.
#ifdef PSP_CRUMBS
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include <pspkernel.h>

#include "i_pspcrumb.h"

#define CRUMB_NAME "crumbs.txt"
// Files the probe tries, in this order; the first one that exists is used.
static const char *probeNames[] = { "srb2.srb", "srb2.wad", "EBOOT.PBP", "sonic.plr" };

// Console lines kept (startup progress); later ones are dropped so a long game
// session does not keep writing to the memory stick.
#define MAX_TEXT_LINES 400

// Most extra handles the probe tries to open.
#define MAX_PROBE 40

static char crumbDir[256];
static char crumbPath[300];
static FILE *crumbFile; // the log's own handle, kept open between crumbs
static int started;
static int textLines;
static int lostLines;   // crumbs dropped because the log could not be opened
static int lostErrno;

static void FixPath(void)
{
	// Fix the absolute path now: the engine changes directory later.
	if (getcwd(crumbDir, sizeof(crumbDir) - 1) == NULL)
		strcpy(crumbDir, ".");
	sprintf(crumbPath, "%s/%s", crumbDir, CRUMB_NAME);
}

static void Append(const char *line)
{
	if (!crumbPath[0])
		FixPath();

	if (!crumbFile)
	{
		crumbFile = fopen(crumbPath, started ? "a" : "w"); // "w": a new run starts a new file
		if (!crumbFile)
		{
			lostLines++;
			lostErrno = errno;
			return;
		}
		started = 1;
	}

	if (lostLines)
	{
		fprintf(crumbFile, "(%d crumbs lost: could not open %s, errno %d)\n",
			lostLines, CRUMB_NAME, lostErrno);
		lostLines = 0;
	}
	fputs(line, crumbFile);
	fputc('\n', crumbFile);

	// Closing the file is what puts the line on the memory stick before a
	// possible power-off. Reopen it at once: the handle just freed is ours, so
	// this works even when the game has used up every other file handle.
	fclose(crumbFile);
	crumbFile = fopen(crumbPath, "a");
}

void I_PSPCrumb(const char *fmt, ...)
{
	char line[512];
	va_list args;

	va_start(args, fmt);
	vsnprintf(line, sizeof(line), fmt, args);
	va_end(args);
	Append(line);
}

void I_PSPCrumbText(const char *text)
{
	size_t len;

	if (textLines > MAX_TEXT_LINES)
		return;
	if (++textLines > MAX_TEXT_LINES)
	{
		Append("(console text is no longer logged)");
		return;
	}

	// The console text ends in a newline of its own; Append adds one.
	len = strlen(text);
	while (len && (text[len - 1] == '\n' || text[len - 1] == '\r'))
		len--;
	if (len == 0)
		return;
	{
		char line[600];
		if (len > sizeof(line) - 3)
			len = sizeof(line) - 3;
		line[0] = '>';
		line[1] = ' ';
		memcpy(line + 2, text, len);
		line[len + 2] = '\0';
		Append(line);
	}
}

void I_PSPCrumbMem(const char *where)
{
	I_PSPCrumb("%s: PSP free RAM %u KB, largest free block %u KB", where,
		(unsigned)(sceKernelTotalFreeMemSize() / 1024),
		(unsigned)(sceKernelMaxFreeMemSize() / 1024));
}

void I_PSPCrumbErrno(const char *what)
{
	int e = errno; // read first: nothing may touch errno before this
	I_PSPCrumb("%s: errno %d (%s)", what, e, strerror(e));
}

// Opens one file again and again until the PSP refuses, then reports how many
// extra handles it allowed. The engine keeps every data file open at once.
void I_PSPCrumbHandleProbe(void)
{
	FILE *f[MAX_PROBE];
	char path[300];
	int n = 0, i, e = 0;

	if (!crumbPath[0])
		FixPath();
	for (i = 0; i < (int)(sizeof(probeNames) / sizeof(probeNames[0])); i++)
	{
		FILE *test;
		sprintf(path, "%s/%s", crumbDir, probeNames[i]);
		test = fopen(path, "rb");
		if (test)
		{
			fclose(test);
			break;
		}
	}
	if (i == (int)(sizeof(probeNames) / sizeof(probeNames[0])))
	{
		I_PSPCrumb("handle probe: none of the probe files exists in %s", crumbDir);
		return;
	}

	I_PSPCrumb("handle probe: opening %s again and again until the PSP refuses", path);
	while (n < MAX_PROBE)
	{
		f[n] = fopen(path, "rb");
		if (!f[n])
		{
			e = errno;
			break;
		}
		n++;
		I_PSPCrumb("handle probe: %d extra handles open", n);
	}
	for (i = 0; i < n; i++)
		fclose(f[i]);

	if (n == MAX_PROBE)
		I_PSPCrumb("handle probe: no limit reached at %d extra handles", n);
	else
		I_PSPCrumb("handle probe: refused the next one after %d extra handles: errno %d (%s)",
			n, e, strerror(e));
}
// The FPU control/status register (FCR31). Bits 7-11 switch FPU exceptions
// on (FPU_ENABLE_POS in the SDK's pspfpu.h); bits 2-6 are flags that stay set
// once an inexact/underflow/overflow/divide-by-zero/invalid operation happened
// while its exception was off. Same bit order in both: I U O Z V.
void I_PSPCrumbFPU(const char *where)
{
	unsigned int r;
	__asm__ volatile("cfc1 %0, $31" : "=r"(r));
	I_PSPCrumb("%s: FPU register 0x%08x: exceptions on 0x%02x, happened since last cleared 0x%02x (8 = divide by zero, 16 = invalid, e.g. 0/0)",
		where, r, (r >> 7) & 0x1F, (r >> 2) & 0x1F);
}

#endif
