// hardware/r_psp/r_psp.c
// PSP GE (sceGu) driver for the hardware renderer (hardware/hw_*.c).
//
// A function-for-function port of hardware/r_opengl/r_opengl.c: every HWRAPI
// call below does what the OpenGL one does, with GE commands instead of GL
// calls; the comments name the GL call being replaced. psp/i_pspgl.c plays
// the part of sdl/ogl_sdl.c (startup, palette, end of frame).
//
// How a frame works: the first call that needs the GE opens the frame's
// display list (EnsureList); PSPGL_FinishFrame closes it, waits for the GE
// and swaps the buffers that I_PSPVideoInit (psp/i_pspvideo.c) set up.
//
// Textures: each one is converted to 16-bit GU_PSM_5551 in its own 16-byte
// aligned block of RAM, kept until PSPGL_Flush, like OpenGL keeps its own
// copy after glTexImage2D. The engine's copy (grInfo.data) may be freed
// after SetTexture, so it is never used directly.
// FTextureInfo.downloaded holds a slot number in texTable, as it holds a GL
// texture name in r_opengl.c, never a pointer: the engine sometimes passes a
// "texture" whose downloaded field is junk (1.09's console background, see
// console.c), which OpenGL survives by binding an empty texture. Here a slot
// that is not this texture's binds the white texture instead.
//
// Not done yet: PF_Decal (OpenGL's polygon offset), fog, coronas, MD2
// models, ReadRect (returns black, so screenshots and wipes stay black).

#include <malloc.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "r_psp.h"
#include "../../psp/i_pspcrumb.h"
#include "../../psp/i_pspprof.h"

// Breadcrumbs for the first driver calls (./build.sh crumbs only): enough to
// see which call a crash on a real PSP happens in. Off in normal builds.
#ifdef PSP_CRUMBS
static int drvCrumbs;
#define DRV_CRUMB(...) do { if (drvCrumbs < 300) { drvCrumbs++; PSP_CRUMB(__VA_ARGS__); } } while (0)
#else
#define DRV_CRUMB(...)
#endif

#define SCR_WIDTH  480
#define SCR_HEIGHT 272

// Same projection as r_opengl.c.
#define ASPECT_RATIO       (1.0f)
#define FAR_CLIPPING_PLANE 15360.0f
static float NEAR_CLIPPING_PLANE = 0.9f;
static float fov = 90.0f;

#define DEG2RAD (3.14159265f / 180.0f)

RGBA_t myPaletteData[256];

static FBITFIELD CurrentPolyFlags;

// One display list per frame, rebuilt every frame. Vertex data for the
// frame also lives in it (sceGuGetMemory), so it has to hold a whole level.
static unsigned int __attribute__((aligned(16))) displayList[256 * 1024]; // 1 MB
static int listOpen;

static int scissorMinX, scissorMinY, scissorMaxX = SCR_WIDTH, scissorMaxY = SCR_HEIGHT;
static int texFilter = GU_LINEAR;

// Paletted textures (GU_PSM_T8) hold one byte per pixel, a palette index;
// the GE looks the colour up in a CLUT (colour look-up table) while drawing.
// Half the memory of 16-bit textures, and a palette change only needs a new
// CLUT instead of converting every texture again. Two CLUTs: plain, and
// "keyed", where index HWR_PATCHES_CHROMAKEY_COLORINDEX is transparent (holes
// in TF_CHROMAKEYED textures; the engine moves real uses of that index to
// HWR_CHROMAKEY_EQUIVALENTCOLORINDEX when it builds them).
enum { CLUT_NONE, CLUT_PLAIN, CLUT_KEYED };
static unsigned int __attribute__((aligned(16))) clutPlain[256];
static unsigned int __attribute__((aligned(16))) clutKeyed[256];
static boolean clutsBuilt;
static int loadedClut = CLUT_NONE;

typedef struct
{
	void *pixels;       // swizzled, 16-byte aligned
	int format;         // GU_PSM_T8 (palette indices, see clut) or GU_PSM_5551
	int clut;           // T8 only: CLUT_PLAIN or CLUT_KEYED
	int width, height;  // the image's real size
	int texW, texH;     // powers of two, for the GE's texture size registers
	int stride;         // pixels per row in memory: 16 bytes' worth (8 for 5551, 16 for T8)
	int wrapS, wrapT;   // GU_REPEAT / GU_CLAMP
	int bytes;
	FTextureInfo *owner; // the engine texture this was converted from
} psptex_t;

// Uploaded textures. FTextureInfo.downloaded = slot + 1 (0: not uploaded).
// A palette change frees the 16-bit textures only (PSPGL_PaletteChanged);
// their slots are reused from freeSlots.
static psptex_t **texTable;
static int *freeSlots;
static int texCount, texCapacity, freeCount;
static int texBytesUsed;

// The little white texture bound for PF_NoTexture (SetNoTexture in r_opengl.c).
static unsigned short __attribute__((aligned(16))) whitePixels[8 * 8];
static psptex_t whiteTex;
static const psptex_t *boundTex;

// Vertex as fed to the GE: GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF.
typedef struct
{
	float u, v;
	unsigned int color; // 0xAABBGGRR, the same byte order as RGBA_t in memory
	float x, y, z;
} pspvertex_t;

// Vertex for untextured lines: GU_COLOR_8888 | GU_VERTEX_32BITF.
typedef struct
{
	unsigned int color;
	float x, y, z;
} psplinevertex_t;

// ==========================================================================
//                                                                    HELPERS
// ==========================================================================

void DBG_Printf(const char *lpFmt, ...)
{
	char str[1024];
	va_list arglist;

	va_start(arglist, lpFmt);
	vsnprintf(str, sizeof(str), lpFmt, arglist);
	va_end(arglist);
	fputs(str, stderr);
}

// Open this frame's display list if it is not open yet. Every function that
// sends GE commands calls this first.
// The last sceGuSwapBuffers only takes effect at the next vertical blank (the
// moment the screen starts a new picture). Until then the screen still shows
// the buffer the next frame is about to be drawn into, so drawing at once
// would show a half-drawn frame: the HUD, drawn last, flickers in and out,
// mostly at the top of the screen. So before the first drawing of a frame,
// wait for that blank if it has not come yet. Usually it has (game logic
// runs in between), and then there is no wait at all.
static boolean swapPending;
static unsigned int swapVcount;

// Batching: polygons drawn one after another with the same state (texture,
// blending, matrices...) are collected here as one triangle list and sent to
// the GE as a single draw command, instead of one command per polygon. Every
// state change sends the batch first (EnsureList), so the batch always uses
// the state it was collected under.
#define BATCH_MAX 3072 // vertices (72 KB)
static pspvertex_t __attribute__((aligned(16))) batch[BATCH_MAX];
static int batchCount;

// Bytes put into the display list since it was opened (vertices, plus a
// generous allowance for the commands around each draw). A frame that would
// overflow the 1 MB list (the intro sends ~14000 small patches in one frame)
// runs what is queued and starts the list again; see DrawPolygon.
#define LIST_LIMIT (sizeof(displayList) - 128 * 1024)
static unsigned int listBytes;

static void FlushBatch(void)
{
	pspvertex_t *v;

	if (!batchCount)
		return;
	v = (pspvertex_t *)sceGuGetMemory(batchCount * sizeof(pspvertex_t));
	memcpy(v, batch, batchCount * sizeof(pspvertex_t));
	sceGumDrawArray(GU_TRIANGLES, GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D,
		batchCount, 0, v);
	listBytes += batchCount * sizeof(pspvertex_t) + 256;
	PROF_COUNT(PROFC_DRAWCALLS, 1);
	PROF_COUNT(PROFC_LISTBYTES, batchCount * sizeof(pspvertex_t));
	batchCount = 0;
}

// Open the display list if it is not open yet (first drawing of a frame).
static void OpenList(void)
{
	if (!listOpen)
	{
		if (swapPending)
		{
			if (sceDisplayGetVcount() == swapVcount)
			{
				PROF_BEGIN(PROF_VSYNC);
				sceDisplayWaitVblankStart();
				PROF_END(PROF_VSYNC);
			}
			swapPending = false;
		}
		sceGuStart(GU_DIRECT, displayList);
		listOpen = 1;
		listBytes = 0;
	}
}

// Before any GE state change: open the list and send the collected batch.
static void EnsureList(void)
{
	OpenList();
	FlushBatch();
}

// Run everything queued so far and wait for the GE to finish it.
static void CloseList(void)
{
	if (listOpen)
	{
		FlushBatch();
		sceGuFinish();
		PROF_BEGIN(PROF_GPUWAIT);
		sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
		PROF_END(PROF_GPUWAIT);
		listOpen = 0;
	}
}

// "Swizzling": the GE reads a texture fastest when it is stored as blocks of
// 16 bytes x 8 rows (8x8 pixels at 16 bits) one after another, instead of
// row after row. Neighbouring pixels on the screen then come from the same
// small piece of memory, which the texture cache holds at once. widthBytes
// must be a multiple of 16 and rows a multiple of 8.
static void Swizzle(unsigned int *out, const unsigned char *in, int widthBytes, int rows)
{
	int bx, by, y;
	const int blocksX = widthBytes / 16;

	for (by = 0; by < rows / 8; by++)
		for (bx = 0; bx < blocksX; bx++)
			for (y = 0; y < 8; y++)
			{
				const unsigned int *src = (const unsigned int *)(in + (by * 8 + y) * widthBytes + bx * 16);
				out[0] = src[0];
				out[1] = src[1];
				out[2] = src[2];
				out[3] = src[3];
				out += 4;
			}
}

static int NextPow2(int v)
{
	int p = 1;
	while (p < v)
		p <<= 1;
	return p;
}

static unsigned int RGBAToGu(RGBA_t c)
{
	return ((unsigned int)c.s.alpha << 24) | ((unsigned int)c.s.blue << 16)
		| ((unsigned int)c.s.green << 8) | c.s.red;
}

static unsigned short To5551(int r, int g, int b, int a)
{
	return (unsigned short)(((a >= 128) << 15) | ((b >> 3) << 10) | ((g >> 3) << 5) | (r >> 3));
}

static void BuildCluts(void)
{
	int i;
	for (i = 0; i < 256; i++)
		clutPlain[i] = clutKeyed[i] = RGBAToGu(myPaletteData[i]);
	clutKeyed[HWR_PATCHES_CHROMAKEY_COLORINDEX] &= 0x00FFFFFF; // alpha 0: discarded by the alpha test
	sceKernelDcacheWritebackRange(clutPlain, sizeof(clutPlain));
	sceKernelDcacheWritebackRange(clutKeyed, sizeof(clutKeyed));
	clutsBuilt = true;
	loadedClut = CLUT_NONE;
}

static void BindTex(const psptex_t *t)
{
	if (t->format == GU_PSM_T8 && loadedClut != t->clut)
	{
		DRV_CRUMB("drv BindTex: loading CLUT %d for %dx%d T8 at %p", t->clut, t->width, t->height, t->pixels);
		if (!clutsBuilt)
			BuildCluts();
		sceGuClutMode(GU_PSM_8888, 0, 0xff, 0);
		sceGuClutLoad(256 / 8, t->clut == CLUT_KEYED ? clutKeyed : clutPlain); // in blocks of 8 entries
		loadedClut = t->clut;
	}
	sceGuTexMode(t->format, 0, 0, GU_TRUE); // GU_TRUE: stored swizzled, see Swizzle()
	sceGuTexImage(0, t->texW, t->texH, t->stride, t->pixels);
	// Texture coordinates arrive normalised to the image; the GE normalises
	// them to the power-of-two size it was given.
	sceGuTexScale((float)t->width / t->texW, (float)t->height / t->texH);
	sceGuTexWrap(t->wrapS, t->wrapT);
	sceGuTexFilter(texFilter, texFilter);
	// A freed texture's memory can be reused by a new one: drop what the
	// texture cache still holds from the old one.
	sceGuTexFlush();
	boundTex = t;
	PROF_COUNT(PROFC_TEXBINDS, 1);
}

static void SetProjection(float fovy, float aspect)
{
	// gluPerspective
	sceGumMatrixMode(GU_PROJECTION);
	sceGumLoadIdentity();
	sceGumPerspective(fovy, aspect, NEAR_CLIPPING_PLANE, FAR_CLIPPING_PLANE);
	sceGumMatrixMode(GU_VIEW);
}

// glBlendFunc for the current flags. GE blending: result = src*A + dst*B,
// with GU_FIX standing for a fixed colour (0 = GL_ZERO, 0xFFFFFF = GL_ONE).
static void SetBlendFunc(FBITFIELD PolyFlags)
{
	if (PolyFlags & PF_Invisible)
	{
		sceGuBlendFunc(GU_ADD, GU_FIX, GU_FIX, 0, 0xFFFFFF); // GL_ZERO, GL_ONE
		return;
	}
	switch (PolyFlags & PF_Blending)
	{
		case PF_Translucent & PF_Blending: // GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA
			sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
			break;
		case PF_Masked & PF_Blending: // GL_SRC_ALPHA, GL_ZERO
			sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_FIX, 0, 0);
			break;
		case PF_Additive & PF_Blending: // GL_SRC_ALPHA, GL_ONE
			sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_FIX, 0, 0xFFFFFF);
			break;
		case PF_Environment & PF_Blending: // GL_ONE, GL_ONE_MINUS_SRC_ALPHA
			sceGuBlendFunc(GU_ADD, GU_FIX, GU_ONE_MINUS_SRC_ALPHA, 0xFFFFFF, 0);
			break;
		case PF_Substractive & PF_Blending: // GL_ZERO, GL_ONE_MINUS_SRC_COLOR
			sceGuBlendFunc(GU_ADD, GU_FIX, GU_ONE_MINUS_SRC_COLOR, 0, 0);
			break;
		default: // GL_ONE, GL_ZERO: no blending
			sceGuBlendFunc(GU_ADD, GU_FIX, GU_FIX, 0xFFFFFF, 0);
			break;
	}
}

// ==========================================================================
//                                              CALLED BY psp/i_pspgl.c
// ==========================================================================

void PSPGL_SetStates(void)
{
	int i;
	ScePspFVector3 v;

	EnsureList();

	sceGuShadeModel(GU_FLAT);                     // glShadeModel(GL_FLAT)
	sceGuEnable(GU_TEXTURE_2D);
	sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);   // GL_MODULATE
	sceGuTexOffset(0.0f, 0.0f);
	sceGuAlphaFunc(GU_NOTEQUAL, 0, 0xff);         // glAlphaFunc(GL_NOTEQUAL, 0)
	sceGuEnable(GU_BLEND);
	sceGuDisable(GU_CULL_FACE);
	sceGuEnable(GU_CLIP_PLANES);

	// The depth range is reversed on the GE (set in I_PSPVideoInit:
	// near 65535, far 0), so GL_LEQUAL becomes GU_GEQUAL and
	// glClearDepth(1.0) becomes 0.
	sceGuEnable(GU_DEPTH_TEST);
	sceGuDepthFunc(GU_GEQUAL);

	sceGuScissor(0, 0, SCR_WIDTH, SCR_HEIGHT);
	sceGuEnable(GU_SCISSOR_TEST);

	// Make SetBlend below set every state, as r_opengl.c does.
	CurrentPolyFlags = 0xffffffff;
	SetBlend(0);

	for (i = 0; i < 8 * 8; i++)
		whitePixels[i] = 0xFFFF;
	sceKernelDcacheWritebackRange(whitePixels, sizeof(whitePixels));
	whiteTex.pixels = whitePixels;
	whiteTex.format = GU_PSM_5551;
	whiteTex.clut = CLUT_NONE;
	whiteTex.width = whiteTex.height = whiteTex.texW = whiteTex.texH = whiteTex.stride = 8;
	whiteTex.wrapS = whiteTex.wrapT = GU_REPEAT;
	whiteTex.bytes = sizeof(whitePixels);
	BindTex(&whiteTex);

	// glLoadIdentity(); glScalef(1, 1, -1), and the projection from SetModelView.
	sceGumMatrixMode(GU_MODEL);
	sceGumLoadIdentity();
	sceGumMatrixMode(GU_VIEW);
	sceGumLoadIdentity();
	v.x = 1.0f; v.y = 1.0f; v.z = -1.0f;
	sceGumScale(&v);
	SetProjection(fov, ASPECT_RATIO);
}

void PSPGL_FinishFrame(boolean vidwait)
{
	DRV_CRUMB("drv FinishFrame: closing the list");
	CloseList();
	if (vidwait)
	{
		PROF_BEGIN(PROF_VSYNC);
		sceDisplayWaitVblankStart();
		PROF_END(PROF_VSYNC);
	}
	sceGuSwapBuffers();
	swapPending = true;
	swapVcount = sceDisplayGetVcount(); // read after the swap: errs towards one wait too many, never too few
	PROF_TEXHELD(texBytesUsed);
	DRV_CRUMB("drv FinishFrame: done");
}

void PSPGL_Flush(void)
{
	// The GE may still read textures from commands queued this frame.
	PSP_CRUMB("drv Flush (%d bytes of textures, %d slots)", texBytesUsed, texCount);
#ifdef PSP_CRUMBS
	drvCrumbs = 0; // log the first driver calls after every flush (level start) again
#endif
	CloseList();

	while (texCount > 0)
	{
		psptex_t *t = texTable[--texCount];
		if (!t)
			continue;
		if (t->owner->downloaded == (unsigned int)texCount + 1)
			t->owner->downloaded = 0;
		free(t->pixels);
		free(t);
	}
	freeCount = 0;
	texBytesUsed = 0;
	boundTex = NULL;
}

// The palette changed (OglSdlSetPalette in psp/i_pspgl.c): new CLUTs for
// the paletted textures, and the 16-bit ones, converted through the old
// palette, are converted again when next used.
void PSPGL_PaletteChanged(void)
{
	int i;

	PSP_CRUMB("drv PaletteChanged (%d bytes of textures, %d slots)", texBytesUsed, texCount);
	CloseList(); // the GE may still read the CLUTs and textures of this frame
	BuildCluts();
	for (i = 0; i < texCount; i++)
	{
		psptex_t *t = texTable[i];
		if (!t || t->format == GU_PSM_T8)
			continue;
		if (t->owner->downloaded == (unsigned int)i + 1)
			t->owner->downloaded = 0;
		texBytesUsed -= t->bytes;
		free(t->pixels);
		free(t);
		texTable[i] = NULL;
		freeSlots[freeCount++] = i;
	}
	boundTex = NULL;
}

// ==========================================================================
//                                                         HWRAPI FUNCTIONS
// ==========================================================================

// Not called on SDL builds (sdl/i_video.c does the setup through
// OglSdlSurface instead); kept because sdl/hwsym_sdl.c looks it up.
EXPORT boolean HWRAPI( Init ) (I_Error_t FatalErrorFunction)
{
	(void)FatalErrorFunction;
	return 1;
}

EXPORT void HWRAPI( ClearMipMapCache ) ( void )
{
	PSPGL_Flush();
}

EXPORT void HWRAPI( ReadRect ) (int x, int y, int width, int height,
                                int dst_stride, unsigned short *dst_data)
{
	// Not done yet: reading the frame back from VRAM. Black instead.
	(void)x; (void)y; (void)dst_stride;
	memset(dst_data, 0, width * height * sizeof(unsigned short));
}

EXPORT void HWRAPI( GClipRect ) (int minx, int miny, int maxx, int maxy, float nearclip)
{
	EnsureList();

	// glViewport. The GE does not clip to the viewport by itself, so the
	// scissor box keeps drawing inside it.
	sceGuViewport(2048 - SCR_WIDTH / 2 + (minx + maxx) / 2,
	              2048 - SCR_HEIGHT / 2 + (miny + maxy) / 2,
	              maxx - minx, maxy - miny);
	scissorMinX = minx; scissorMinY = miny; scissorMaxX = maxx; scissorMaxY = maxy;
	sceGuScissor(minx, miny, maxx, maxy);

	NEAR_CLIPPING_PLANE = nearclip;
	SetProjection(fov, ASPECT_RATIO);
	DRV_CRUMB("drv GClipRect %d,%d-%d,%d near %f", minx, miny, maxx, maxy, (double)nearclip);
}

EXPORT void HWRAPI( ClearBuffer ) ( FBOOLEAN ColorMask,
                                    FBOOLEAN DepthMask,
                                    FRGBAFloat * ClearColor )
{
	unsigned int clearMask = 0;

	DRV_CRUMB("drv ClearBuffer color %d depth %d", ColorMask, DepthMask);
	EnsureList();

	if (ColorMask)
	{
		if (ClearColor)
		{
			RGBA_t c;
			c.s.red   = (byte)(ClearColor->red   * 255.0f);
			c.s.green = (byte)(ClearColor->green * 255.0f);
			c.s.blue  = (byte)(ClearColor->blue  * 255.0f);
			c.s.alpha = (byte)(ClearColor->alpha * 255.0f);
			sceGuClearColor(RGBAToGu(c));
		}
		clearMask |= GU_COLOR_BUFFER_BIT;
	}
	if (DepthMask)
	{
		sceGuClearDepth(0); // far, in the GE's reversed depth range
		clearMask |= GU_DEPTH_BUFFER_BIT;
	}

	SetBlend(DepthMask ? PF_Occlude | CurrentPolyFlags : CurrentPolyFlags & ~PF_Occlude);

	if (clearMask)
	{
		// glClear ignores the viewport; the GE's clear obeys the scissor box.
		sceGuScissor(0, 0, SCR_WIDTH, SCR_HEIGHT);
		sceGuClear(clearMask | GU_FAST_CLEAR_BIT);
		sceGuScissor(scissorMinX, scissorMinY, scissorMaxX, scissorMaxY);
	}
}

EXPORT void HWRAPI( Draw2DLine ) ( F2DCoord * v1,
                                   F2DCoord * v2,
                                   RGBA_t Color )
{
	psplinevertex_t *v;

	DRV_CRUMB("drv Draw2DLine");
	EnsureList();
	sceGuDisable(GU_TEXTURE_2D);

	v = (psplinevertex_t *)sceGuGetMemory(2 * sizeof(psplinevertex_t));
	v[0].color = v[1].color = RGBAToGu(Color);
	v[0].x = v1->x; v[0].y = -v1->y; v[0].z = 1.0f;
	v[1].x = v2->x; v[1].y = -v2->y; v[1].z = 1.0f;
	sceGumDrawArray(GU_LINES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D, 2, 0, v);

	sceGuEnable(GU_TEXTURE_2D);
}

EXPORT void HWRAPI( SetBlend ) ( FBITFIELD PolyFlags )
{
	FBITFIELD Xor;

	EnsureList();

	Xor = CurrentPolyFlags ^ PolyFlags;
	if (Xor & (PF_Blending|PF_Occlude|PF_NoTexture|PF_Modulated|PF_NoDepthTest|PF_Decal|PF_Invisible|PF_NoAlphaTest))
	{
		if (Xor & (PF_Blending|PF_Invisible))
			SetBlendFunc(PolyFlags);

		if (Xor & PF_NoAlphaTest)
		{
			if (PolyFlags & PF_NoAlphaTest)
				sceGuDisable(GU_ALPHA_TEST);
			else
				sceGuEnable(GU_ALPHA_TEST); // discard 0 alpha pixels (holes in texture)
		}

		// PF_Decal (glPolygonOffset) not done yet.

		if (Xor & PF_NoDepthTest) // glDepthFunc(GL_ALWAYS / GL_LEQUAL)
			sceGuDepthFunc((PolyFlags & PF_NoDepthTest) ? GU_ALWAYS : GU_GEQUAL);

		if (Xor & PF_Modulated) // GL_MODULATE / GL_REPLACE
			sceGuTexFunc((PolyFlags & PF_Modulated) ? GU_TFX_MODULATE : GU_TFX_REPLACE, GU_TCC_RGBA);

		if (Xor & PF_Occlude) // glDepthMask; on the GE, GU_TRUE masks (stops) depth writes
			sceGuDepthMask((PolyFlags & PF_Occlude) ? GU_FALSE : GU_TRUE);

		if (PolyFlags & PF_NoTexture)
			BindTex(&whiteTex);
	}
	CurrentPolyFlags = PolyFlags;
}

// Remember an uploaded texture; returns its slot, or -1 if out of memory.
static int AddTex(psptex_t *t)
{
	int slot;

	if (freeCount)
		slot = freeSlots[--freeCount];
	else
	{
		if (texCount == texCapacity)
		{
			int newCapacity = texCapacity ? texCapacity * 2 : 256;
			psptex_t **newTable = realloc(texTable, newCapacity * sizeof(*newTable));
			int *newFree;
			if (!newTable)
				return -1;
			texTable = newTable;
			newFree = realloc(freeSlots, newCapacity * sizeof(*newFree));
			if (!newFree)
				return -1;
			freeSlots = newFree;
			texCapacity = newCapacity;
		}
		slot = texCount++;
	}
	texTable[slot] = t;
	return slot;
}

// Convert the engine's texture into a GE texture and remember it.
// GR_TEXFMT_P_8 (walls, flats) stays 8-bit and uses a CLUT; the others
// (patches with an alpha byte, RGBA, intensity-alpha) become 16-bit 5551.
static void Download(FTextureInfo *pTexInfo)
{
	int w = pTexInfo->width, h = pTexInfo->height;
	int i, j, stride, rows, bpp, slot;
	const boolean paletted = (pTexInfo->grInfo.format == GR_TEXFMT_P_8);
	psptex_t *t;
	void *conv; // converted row by row here first, then swizzled into t->pixels

	if (w <= 0 || h <= 0 || w > 512 || h > 512)
	{
		DBG_Printf("SetTexture: unsupported size %dx%d\n", w, h);
		return;
	}

	PSP_CRUMB("drv Download %dx%d format %ld data %p flags 0x%lx", w, h,
		(long)pTexInfo->grInfo.format, (void *)pTexInfo->grInfo.data, (unsigned long)pTexInfo->flags);
	bpp = paletted ? 1 : 2;
	stride = paletted ? (w + 15) & ~15 : (w + 7) & ~7; // one swizzle block (16 bytes) wide
	rows = (h + 7) & ~7;                                // swizzle blocks are 8 rows high
	t = malloc(sizeof(*t));
	if (!t)
		return;
	t->bytes = stride * rows * bpp;
	t->pixels = memalign(16, t->bytes);
	conv = memalign(16, t->bytes);
	if (!t->pixels || !conv)
	{
		DBG_Printf("SetTexture: out of memory (%d bytes, %d in use)\n", t->bytes, texBytesUsed);
		free(conv);
		free(t->pixels);
		free(t);
		return;
	}
	t->format = paletted ? GU_PSM_T8 : GU_PSM_5551;
	t->clut = paletted ? ((pTexInfo->flags & TF_CHROMAKEYED) ? CLUT_KEYED : CLUT_PLAIN) : CLUT_NONE;
	t->width = w;
	t->height = h;
	t->texW = NextPow2(w);
	t->texH = NextPow2(h);
	t->stride = stride;
	t->wrapS = (pTexInfo->flags & TF_WRAPX) ? GU_REPEAT : GU_CLAMP;
	t->wrapT = (pTexInfo->flags & TF_WRAPY) ? GU_REPEAT : GU_CLAMP;

	if (paletted)
	{
		const byte *src = (const byte *)pTexInfo->grInfo.data;
		byte *dst = conv;
		for (j = 0; j < h; j++)
		{
			memcpy(dst + j * stride, src + j * w, w);
			// padding: copies of the edge pixel (filtering can read into it)
			memset(dst + j * stride + w, src[j * w + w - 1], stride - w);
		}
		for (j = h; j < rows; j++)
			memcpy(dst + j * stride, dst + (h - 1) * stride, stride);
	}
	else
	{
		unsigned short *dst = conv;
		if (pTexInfo->grInfo.format == GR_RGBA)
		{
			const RGBA_t *src = (const RGBA_t *)pTexInfo->grInfo.data;
			for (j = 0; j < h; j++)
				for (i = 0; i < w; i++, src++)
					dst[j * stride + i] = To5551(src->s.red, src->s.green, src->s.blue, src->s.alpha);
		}
		else if (pTexInfo->grInfo.format == GR_TEXFMT_AP_88)
		{
			const byte *src = (const byte *)pTexInfo->grInfo.data;
			for (j = 0; j < h; j++)
				for (i = 0; i < w; i++)
				{
					const RGBA_t c = myPaletteData[*src];
					int a = c.s.alpha;
					if (*src == HWR_PATCHES_CHROMAKEY_COLORINDEX && (pTexInfo->flags & TF_CHROMAKEYED))
						a = 0;
					src++;
					if (!(pTexInfo->flags & TF_CHROMAKEYED))
						a = *src;
					src++;
					dst[j * stride + i] = To5551(c.s.red, c.s.green, c.s.blue, a);
				}
		}
		else if (pTexInfo->grInfo.format == GR_TEXFMT_ALPHA_INTENSITY_88)
		{
			const byte *src = (const byte *)pTexInfo->grInfo.data;
			for (j = 0; j < h; j++)
				for (i = 0; i < w; i++, src += 2)
					dst[j * stride + i] = To5551(src[0], src[0], src[0], src[1]);
		}
		else
		{
			DBG_Printf("SetTexture(bad format) %ld\n", (long)pTexInfo->grInfo.format);
			free(conv);
			free(t->pixels);
			free(t);
			return;
		}
		// padding: copies of the edge pixels (filtering can read into it)
		for (j = 0; j < h; j++)
			for (i = w; i < stride; i++)
				dst[j * stride + i] = dst[j * stride + w - 1];
		for (j = h; j < rows; j++)
			memcpy(dst + j * stride, dst + (h - 1) * stride, stride * sizeof(unsigned short));
	}

	Swizzle(t->pixels, conv, stride * bpp, rows);
	free(conv);

	// The GE reads textures straight from RAM, past the CPU's data cache.
	sceKernelDcacheWritebackRange(t->pixels, t->bytes);
	PSP_CRUMB("drv Download done: %s, %d bytes at %p", paletted ? "T8" : "5551", t->bytes, t->pixels);

	t->owner = pTexInfo;
	slot = AddTex(t);
	if (slot < 0)
	{
		free(t->pixels);
		free(t);
		return;
	}
	texBytesUsed += t->bytes;
	PROF_COUNT(PROFC_UPLOADS, 1);
	PROF_COUNT(PROFC_UPLOADBYTES, t->bytes);
	pTexInfo->downloaded = (unsigned int)slot + 1;
}

// The uploaded texture for this engine texture, or NULL if its downloaded
// field is not one of ours.
static const psptex_t *FindTex(const FTextureInfo *pTexInfo)
{
	unsigned int slot = pTexInfo->downloaded;
	if (slot == 0 || slot > (unsigned int)texCount)
		return NULL;
	if (!texTable[slot - 1] || texTable[slot - 1]->owner != pTexInfo)
		return NULL;
	return texTable[slot - 1];
}

EXPORT void HWRAPI( SetTexture ) ( FTextureInfo *pTexInfo )
{
	const psptex_t *t;

	DRV_CRUMB("drv SetTexture %p (downloaded %u)", (void *)pTexInfo, pTexInfo ? pTexInfo->downloaded : 0);
	if (!pTexInfo->downloaded)
		Download(pTexInfo);

	t = FindTex(pTexInfo);
	if (!t)
	{
		if (pTexInfo->downloaded)
			DRV_CRUMB("drv SetTexture: downloaded %u is not one of ours, using white", pTexInfo->downloaded);
		t = &whiteTex;
	}
	if (t != boundTex) // the same texture again keeps the batch going
	{
		EnsureList();
		BindTex(t);
	}
}

EXPORT void HWRAPI( DrawPolygon ) ( FSurfaceInfo  *pSurf,
                                    //FTextureInfo  *pTexInfo,
                                    FOutVector    *pOutVerts,
                                    FUINT         iNumPts,
                                    FBITFIELD     PolyFlags )
{
	FUINT i;
	int n;
	unsigned int color = 0xFFFFFFFF;
	pspvertex_t *v;

	// Coronas need the depth buffer read back (glReadPixels); not done yet.
	if (PolyFlags & (PF_Corona|PF_MD2))
		return;
	if (iNumPts < 3)
		return;
	PROF_BEGIN(PROF_DRIVER);

	DRV_CRUMB("drv DrawPolygon %lu points, flags 0x%lx, first %f,%f,%f", (unsigned long)iNumPts,
		(unsigned long)PolyFlags, (double)pOutVerts[0].x, (double)pOutVerts[0].y, (double)pOutVerts[0].z);
	if (PolyFlags != CurrentPolyFlags)
		SetBlend(PolyFlags); // a state change: sends the batch so far
	OpenList();

	// If Modulated, mix the surface colour to the texture (glColor4fv)
	if ((CurrentPolyFlags & PF_Modulated) && pSurf)
		color = RGBAToGu(pSurf->FlatColor);

	// The polygon is convex (a fan, GL_TRIANGLE_FAN in r_opengl.c); in the
	// batch it becomes the same triangles (0, i, i+1) as a list.
	n = (iNumPts - 2) * 3;
	if (n > BATCH_MAX)
	{
		PROF_END(PROF_DRIVER);
		return; // never happens: MAXPLANEVERTICES keeps polygons far smaller
	}
	if (batchCount + n > BATCH_MAX)
		FlushBatch();
	if (listBytes + (batchCount + n) * sizeof(pspvertex_t) + 256 > LIST_LIMIT)
	{
		// The display list is nearly full: run it, wait for the GE, start
		// again from its beginning. The GE keeps its state between lists.
		CloseList(); // sends the batch too
		OpenList();
	}
	v = batch + batchCount;
	for (i = 1; i + 1 < iNumPts; i++)
	{
		const FOutVector *p[3];
		int k;
		p[0] = &pOutVerts[0];
		p[1] = &pOutVerts[i];
		p[2] = &pOutVerts[i + 1];
		for (k = 0; k < 3; k++, v++)
		{
			v->u = p[k]->sow;
			v->v = p[k]->tow;
			v->color = color;
			v->x = p[k]->x;
			v->y = p[k]->y;
			v->z = p[k]->z;
		}
	}
	batchCount += n;
	PROF_COUNT(PROFC_POLYS, 1);
	PROF_COUNT(PROFC_VERTS, n);
	DRV_CRUMB("drv DrawPolygon done");
	PROF_END(PROF_DRIVER);
}

EXPORT void HWRAPI( SetSpecialState ) (hwdspecialstate_t IdState, int Value)
{
	switch (IdState)
	{
		case HWD_SET_FOV:
			fov = (float)Value;
			break;
		case HWD_SET_TEXTUREFILTERMODE:
			texFilter = (Value == HWD_SET_TEXTUREFILTER_POINTSAMPLED) ? GU_NEAREST : GU_LINEAR;
			if (boundTex)
			{
				EnsureList();
				sceGuTexFilter(texFilter, texFilter);
			}
			break;
		default:
			// Fog, polygon smoothing and the palette colour hack: not done yet.
			break;
	}
}

EXPORT void HWRAPI( DrawMD2 ) (int *gl_cmd_buffer, md2_frame_t *frame, FTransform *pos, float scale)
{
	// MD2 models (off by default, cv_grmd2): not done yet.
	(void)gl_cmd_buffer; (void)frame; (void)pos; (void)scale;
}

EXPORT void HWRAPI( SetTransform ) (FTransform *transform)
{
	static int special_splitscreen;
	ScePspFVector3 v;

	DRV_CRUMB("drv SetTransform %s", transform ? "3D" : "2D");
	EnsureList();

	// glLoadIdentity, then the same scale/rotate/translate as r_opengl.c.
	sceGumMatrixMode(GU_VIEW);
	sceGumLoadIdentity();
	if (transform)
	{
		v.x = transform->scalex; v.y = transform->scaley; v.z = -transform->scalez;
		sceGumScale(&v);
		sceGumRotateX(transform->anglex * DEG2RAD);
		sceGumRotateY((transform->angley + 270.0f) * DEG2RAD);
		v.x = -transform->x; v.y = -transform->z; v.z = -transform->y;
		sceGumTranslate(&v);

		special_splitscreen = (transform->splitscreen && transform->fovxangle == 90.0f);
		if (special_splitscreen)
			SetProjection(53.13f, 2 * ASPECT_RATIO); // 53.13 = 2*atan(0.5)
		else
			SetProjection(transform->fovxangle, ASPECT_RATIO);
	}
	else
	{
		v.x = 1.0f; v.y = 1.0f; v.z = -1.0f;
		sceGumScale(&v);
		if (special_splitscreen)
			SetProjection(53.13f, 2 * ASPECT_RATIO);
		else
			SetProjection(fov, ASPECT_RATIO);
	}
}

EXPORT int HWRAPI( GetTextureUsed ) (void)
{
	return texBytesUsed;
}

EXPORT int HWRAPI( GetRenderVersion ) (void)
{
	return VERSION; // sdl/i_video.c refuses a driver from another game version
}
