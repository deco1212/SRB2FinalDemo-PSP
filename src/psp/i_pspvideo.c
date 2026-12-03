// psp/i_pspvideo.c
// Direct sceGu (PSP GE) video output; see i_pspvideo.h for why.
//
// The engine keeps software-rendering into an 8-bit paletted buffer at its
// native 320x200 resolution. Each frame we just hand that buffer to the GE
// as a GU_PSM_T8 texture (indexed, one byte per pixel) with a 256-colour
// CLUT, and let the GPU scale it up to the PSP's fixed 480x272 screen. This
// replaces SDL asking for a 480x272 16-bit surface and converting every
// pixel from 8-bit to 16-bit on the CPU.
#include <string.h>

#include <pspgu.h>
#include <pspdisplay.h>
#include <pspkernel.h>

#include "i_pspvideo.h"
#include "i_pspcrumb.h"

// The PSP's only display resolution.
#define SCR_WIDTH  480
#define SCR_HEIGHT 272

// VRAM buffer stride, in pixels, for the 16-bit draw/display buffers.
// Must be a power of two and at least SCR_WIDTH.
#define BUF_WIDTH 512

// Draw the frame in vertical strips this many texels wide instead of one
// big sprite. This is the usual PSP GE trick for texturing: it keeps each
// blit within a small run of the texture cache instead of thrashing it
// across the whole row, and is noticeably faster than a single huge sprite.
#define STRIP_WIDTH 64

#ifdef PSP_CRUMBS
// Breadcrumbs (see i_pspcrumb.h): every step of the first 30 frames, then one
// line per 600 frames. After a crash, the last line left in crumbs.txt shows
// which GPU step was running.
#define FRAME_CRUMB(what) do { if (frameNo < 30 || frameNo % 600 == 0) \
		PSP_CRUMB("frame %d: %s", frameNo, what); } while (0)
#else
#define FRAME_CRUMB(what)
#endif

// One display list, rebuilt every frame.
static unsigned int __attribute__((aligned(16))) displayList[4096];

// The current 256-colour palette, as a GU_PSM_8888 CLUT. RGBA_t's byte
// order (red,green,blue,alpha) already matches GU_PSM_8888's in-memory byte
// order, so I_PSPVideoSetPalette is a straight copy into this.
static unsigned int __attribute__((aligned(16))) clut[256];

// GU_TEXTURE_16BIT + GU_VERTEX_16BIT vertex: 2 texture coords, then the xyz
// position (GU_TRANSFORM_2D ignores z, but the vertex format always
// reserves the slot).
struct spriteVertex
{
	short u, v;
	short x, y, z;
};

void I_PSPVideoInit(void)
{
	void *drawBuffer = guGetStaticVramBuffer(BUF_WIDTH, SCR_HEIGHT, GU_PSM_5650);
	void *dispBuffer = guGetStaticVramBuffer(BUF_WIDTH, SCR_HEIGHT, GU_PSM_5650);
	// 16-bit depth buffer for the hardware renderer (hardware/r_psp); the
	// software path never turns the depth test on, so it costs it only VRAM.
	void *depthBuffer = guGetStaticVramBuffer(BUF_WIDTH, SCR_HEIGHT, GU_PSM_4444);

	PSP_CRUMB("video init: VRAM draw buffer %p, display buffer %p, list %p, CLUT %p",
		drawBuffer, dispBuffer, (void *)displayList, (void *)clut);
	PSP_CRUMB("video init: before sceGuInit");
	sceGuInit();
	PSP_CRUMB("video init: sceGuInit done");

	sceGuStart(GU_DIRECT, displayList);
	PSP_CRUMB("video init: sceGuStart done");

	sceGuDrawBuffer(GU_PSM_5650, drawBuffer, BUF_WIDTH);
	sceGuDispBuffer(SCR_WIDTH, SCR_HEIGHT, dispBuffer, BUF_WIDTH);
	sceGuDepthBuffer(depthBuffer, BUF_WIDTH);
	sceGuDepthRange(65535, 0); // near = 65535, far = 0

	sceGuOffset(2048 - (SCR_WIDTH / 2), 2048 - (SCR_HEIGHT / 2));
	sceGuViewport(2048, 2048, SCR_WIDTH, SCR_HEIGHT);
	sceGuScissor(0, 0, SCR_WIDTH, SCR_HEIGHT);
	sceGuEnable(GU_SCISSOR_TEST);

	// No 3D at all: just textured sprites, no depth test or culling.
	sceGuDisable(GU_DEPTH_TEST);
	sceGuFrontFace(GU_CW);
	sceGuEnable(GU_TEXTURE_2D);
	sceGuTexFilter(GU_LINEAR, GU_LINEAR);
	sceGuTexFunc(GU_TFX_REPLACE, GU_TCC_RGB);

	// Black letterbox bars either side of the 320x200 image (cleared per frame).
	sceGuClearColor(0);

	sceGuFinish();
	sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
	PSP_CRUMB("video init: first sceGuSync done");

	// The swap takes effect at the next vblank by itself, so the game never
	// has to block waiting for one (see I_PSPVideoFinishUpdate). The buffer
	// just swapped out is drawn into again only at the end of the next frame,
	// at least 1/35 s later (the game's tic rate caps the frame rate), which is
	// after that vblank: no tearing.
	guSwapBuffersBehaviour(PSP_DISPLAY_SETBUF_NEXTVSYNC);

	sceDisplayWaitVblankStart();
	sceGuDisplay(GU_TRUE);
	PSP_CRUMB("video init: display on");
}

void I_PSPVideoSetPalette(const RGBA_t *palette)
{
	memcpy(clut, palette, sizeof(clut));
}

// Texture width/height registers only accept powers of two (the actual
// image can be smaller within that; sceGuTexImage's tbw argument is what
// carries the real row stride).
static int NextPow2(int v)
{
	int p = 1;
	while (p < v)
		p <<= 1;
	return p;
}

void I_PSPVideoFinishUpdate(const byte *frame, int width, int height, int rowbytes, boolean vidwait)
{
	int texWidth = NextPow2(width);
	int texHeight = NextPow2(height);

	// Scale to fill the screen's height, keep the frame's aspect ratio, and
	// centre the result horizontally (black bars left/right for a 320x200
	// frame on the 480x272 screen).
	int dstHeight = SCR_HEIGHT;
	int dstWidth = dstHeight * width / height;
	int dstX = (SCR_WIDTH - dstWidth) / 2;
	int dstY = 0;
	int x;
	static int frameNo; // frames drawn so far, counted for the breadcrumb log only

	FRAME_CRUMB("start");

	// The GE reads the frame and CLUT straight out of main RAM, so make
	// sure both are actually written out of the CPU's data cache first.
	sceKernelDcacheWritebackRange((void *)frame, rowbytes * height);
	sceKernelDcacheWritebackRange(clut, sizeof(clut));
	FRAME_CRUMB("cache written back");

	sceGuStart(GU_DIRECT, displayList);
	FRAME_CRUMB("sceGuStart done");

	sceGuClutMode(GU_PSM_8888, 0, 0xff, 0);
	sceGuClutLoad(sizeof(clut) / 8 / sizeof(clut[0]), clut); // 256 colours, in blocks of 8
	sceGuTexMode(GU_PSM_T8, 0, 0, 0);
	sceGuTexImage(0, texWidth, texHeight, rowbytes, frame);
	// The frame is new data at the same address every time: drop whatever
	// the GE's texture cache still holds from the previous frame.
	sceGuTexFlush();
	FRAME_CRUMB("texture and CLUT set");

	// Two buffers alternate on screen, so the letterbox bars must be cleared
	// in each one; clearing every frame is the simple way to cover both.
	sceGuClear(GU_COLOR_BUFFER_BIT);
	FRAME_CRUMB("cleared");

	for (x = 0; x < width; x += STRIP_WIDTH)
	{
		int stripWidth = width - x;
		int sx0, sx1;
		struct spriteVertex *vertices;

		if (stripWidth > STRIP_WIDTH)
			stripWidth = STRIP_WIDTH;

		// Destination x for the start/end of this strip, scaled from the
		// source x so consecutive strips butt up against each other with
		// no seams or overlap.
		sx0 = dstX + (x * dstWidth) / width;
		sx1 = dstX + ((x + stripWidth) * dstWidth) / width;

		vertices = (struct spriteVertex *)sceGuGetMemory(2 * sizeof(struct spriteVertex));
		vertices[0].u = (short)x;
		vertices[0].v = 0;
		vertices[0].x = (short)sx0;
		vertices[0].y = (short)dstY;
		vertices[0].z = 0;
		vertices[1].u = (short)(x + stripWidth);
		vertices[1].v = (short)height;
		vertices[1].x = (short)sx1;
		vertices[1].y = (short)(dstY + dstHeight);
		vertices[1].z = 0;

		sceGuDrawArray(GU_SPRITES, GU_TEXTURE_16BIT | GU_VERTEX_16BIT | GU_TRANSFORM_2D,
			2, 0, vertices);
	}

	FRAME_CRUMB("strips queued");
	sceGuFinish();
	FRAME_CRUMB("sceGuFinish done");
	sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
	FRAME_CRUMB("sceGuSync done, GPU finished the frame");

	if (vidwait)
		sceDisplayWaitVblankStart();

	sceGuSwapBuffers();
	FRAME_CRUMB("buffers swapped");
	frameNo++;
}

void I_PSPVideoShutdown(void)
{
	sceGuTerm();
}
