// psp/i_pspcrumb.h
// Breadcrumb log for finding where the game dies on a real PSP. Build with
// `./build.sh crumbs`. Each crumb appends one line to crumbs.txt in the game
// folder and closes the file again at once, so the line is on the memory stick
// even if the console powers off right afterwards. The log keeps one file
// handle of its own, so crumbs still work when the game has used up all the
// others. The last line in the file shows how far the game got. In normal
// builds every macro compiles to nothing.
#ifndef __I_PSPCRUMB__
#define __I_PSPCRUMB__

#ifdef PSP_CRUMBS
void I_PSPCrumb(const char *fmt, ...);
void I_PSPCrumbText(const char *text); // console text; only the first lines are kept
void I_PSPCrumbMem(const char *where); // free RAM, as the PSP itself reports it
void I_PSPCrumbErrno(const char *what); // errno; call right after the failed call
void I_PSPCrumbHandleProbe(void);      // how many files can be open at once?
void I_PSPCrumbFPU(const char *where); // FPU status register: exceptions on? which happened?
#define PSP_CRUMB(...) I_PSPCrumb(__VA_ARGS__)
#define PSP_CRUMB_TEXT(t) I_PSPCrumbText(t)
#define PSP_CRUMB_MEM(w) I_PSPCrumbMem(w)
#define PSP_CRUMB_ERRNO(w) I_PSPCrumbErrno(w)
#define PSP_CRUMB_PROBE() I_PSPCrumbHandleProbe()
#define PSP_CRUMB_FPU(w) I_PSPCrumbFPU(w)
#else
#define PSP_CRUMB(...)
#define PSP_CRUMB_TEXT(t)
#define PSP_CRUMB_MEM(w)
#define PSP_CRUMB_ERRNO(w)
#define PSP_CRUMB_PROBE()
#define PSP_CRUMB_FPU(w)
#endif

#endif
