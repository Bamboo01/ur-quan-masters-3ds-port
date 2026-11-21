/* The top screen's picture, for the 3DS port.
 *
 * devkitPro's 3DS SDL 1.2 shows a picture from a thread of its own:
 * SDL_UpdateRect() copies the picture into a texture with the GPU and wakes
 * that thread, which then draws the texture on the screen with the GPU.
 * Nothing stops the two from using the GPU at the same moment, and when
 * they do, citro3d stops the program (svcBreak() in gxCmdQueueClear()):
 * on a console that happened within minutes of Super Melee. The emulator
 * does not catch it.
 *
 * UQM3DS_PresentTop() does the same work on the main thread alone, which
 * UQM's pure SDL backend calls instead of SDL_UpdateRect(), so SDL's video
 * thread is never woken. Like this file's GPU settings, the copy into the
 * texture follows SDL's own (src/video/n3ds/SDL_n3dsvideo.c).
 *
 * This file only includes libctru and citro3d headers, not UQM's. */

#include <3ds.h>
#include <citro3d.h>
#include <stdio.h>
#include <string.h>

#include "present_shbin.h"
#include "uqm3ds.h"

/* SDL's buffer for a 320x240 picture: the next powers of two. */
#define TEX_W 512
#define TEX_H 256

/* The top screen, in the units the projection uses (the render target
 * itself is this turned sideways, and may be twice the size). */
#define SCREEN_W 400
#define SCREEN_H 240

#define TEXTURE_TRANSFER_FLAGS \
	(GX_TRANSFER_FLIP_VERT (1) | GX_TRANSFER_OUT_TILED (1) \
	| GX_TRANSFER_RAW_COPY (0) \
	| GX_TRANSFER_IN_FORMAT (GX_TRANSFER_FMT_RGBA8) \
	| GX_TRANSFER_OUT_FORMAT (GX_TRANSFER_FMT_RGBA8) \
	| GX_TRANSFER_SCALING (GX_TRANSFER_SCALE_NO))

/* SDL's render target for the top screen (SDL_n3dsvideo.c; not static).
 * Video memory has no room for another: SDL draws both screens at twice
 * their size, with depth buffers, and that fills nearly all of it. SDL
 * makes a new one each time it sets a video mode, and links it to the top
 * screen, scaled down on the way if it is the double-sized one; only its
 * own thread drew on it, which is never woken now. */
extern C3D_RenderTarget *VideoSurface1;

static int state;  /* 0 not set up yet, 1 ready, -1 could not be */
/* UQM draws into SDL's shadow surface, in ordinary memory, which the GPU
 * cannot read: the picture is copied here, into linear memory, first (as
 * SDL_UpdateRect() did, into SDL's own buffer). */
static u32 *staging;
static C3D_Tex texture;
static int textureStretched = -1;
static DVLB_s *shader;
static shaderProgram_s program;
static int uLocProjection;
static C3D_Mtx projection;

/* SDL has already started citro3d (C3D_Init()) when it set the video
 * mode; these are the presenter's own texture and shader. */
static int
setUp (void)
{
	staging = linearAlloc (TEX_W * TEX_H * 4);
	if (staging == NULL)
		return 0;
	memset (staging, 0, TEX_W * TEX_H * 4);
	if (!C3D_TexInit (&texture, TEX_W, TEX_H, GPU_RGBA8))
		return 0;
	shader = DVLB_ParseFile ((u32 *) present_shbin, present_shbin_size);
	if (shader == NULL)
		return 0;
	shaderProgramInit (&program);
	shaderProgramSetVsh (&program, &shader->DVLE[0]);
	uLocProjection = shaderInstanceGetUniformLocation (program.vertexShader,
			"projection");
	/* Screen pixels, top left at the origin, onto the sideways LCD. */
	Mtx_OrthoTilt (&projection, 0.0f, (float) SCREEN_W, (float) SCREEN_H,
			0.0f, 0.0f, 1.0f, true);
	return 1;
}

static void
quad (float x, float y, float w, float h, float u, float v)
{
	C3D_ImmDrawBegin (GPU_TRIANGLE_STRIP);
		C3D_ImmSendAttrib (x, y, 0.5f, 0.0f);
		C3D_ImmSendAttrib (0.0f, 0.0f, 0.0f, 0.0f);

		C3D_ImmSendAttrib (x, y + h, 0.5f, 0.0f);
		C3D_ImmSendAttrib (0.0f, v, 0.0f, 0.0f);

		C3D_ImmSendAttrib (x + w, y, 0.5f, 0.0f);
		C3D_ImmSendAttrib (u, 0.0f, 0.0f, 0.0f);

		C3D_ImmSendAttrib (x + w, y + h, 0.5f, 0.0f);
		C3D_ImmSendAttrib (u, v, 0.0f, 0.0f);
	C3D_ImmDrawEnd ();
}

void
UQM3DS_PresentAfterModeSet (void)
{
	/* SDL_SetVideoMode() clears the new screen and shows it the SDL way,
	 * waking SDL's video thread once. Give that thread time to draw it (at
	 * the next refresh, in about a millisecond) before this file uses the
	 * GPU again. */
	svcSleepThread (50 * 1000 * 1000);
}

void
UQM3DS_PresentTop (const void *pixels, int pitch, int width, int height,
		int stretch)
{
	C3D_AttrInfo *attr;
	C3D_TexEnv *env;
	int y;

	/* No drawing while the system has the GPU (HOME menu, sleep). */
	if (pixels == NULL || !gspHasGpuRight ())
		return;
	if (state == 0)
	{
		state = setUp () ? 1 : -1;
#ifdef UQM3DS_DEBUG_TOOLS
		fprintf (stderr, "[3ds] top screen presenter: %s (SDL's target "
				"%p, shader %p, projection uniform %d)\n",
				state > 0 ? "ready" : "FAILED", (void *) VideoSurface1,
				(void *) shader, uLocProjection);
#endif
	}
	if (state < 0 || VideoSurface1 == NULL)
		return;
#ifdef UQM3DS_DEBUG_TOOLS
	++UQM3DS_presents;
#endif

	/* The picture into the texture. Not inside a frame, the transfer waits
	 * for the GPU to finish the last one first. */
	if (width > TEX_W)
		width = TEX_W;
	if (height > TEX_H)
		height = TEX_H;
	for (y = 0; y < height; y++)
		memcpy (staging + y * TEX_W, (const u8 *) pixels + y * pitch,
				width * 4);
	GSPGPU_FlushDataCache (staging, TEX_W * TEX_H * 4);
	C3D_SyncDisplayTransfer (staging, GX_BUFFER_DIM (TEX_W, TEX_H),
			(u32 *) texture.data, GX_BUFFER_DIM (TEX_W, TEX_H),
			TEXTURE_TRANSFER_FLAGS);
	if (textureStretched != stretch)
	{
		C3D_TexSetFilter (&texture, stretch ? GPU_LINEAR : GPU_NEAREST,
				GPU_NEAREST);
		textureStretched = stretch;
	}

	/* Starts at the next refresh of the screen. */
	if (!C3D_FrameBegin (C3D_FRAME_SYNCDRAW))
	{
#ifdef UQM3DS_DEBUG_TOOLS
		static int told;
		if (!told++)
			fprintf (stderr, "[3ds] top screen presenter: no frame\n");
#endif
		return;
	}
	C3D_RenderTargetClear (VideoSurface1, C3D_CLEAR_ALL, 0x000000FF, 0);
	C3D_FrameDrawOn (VideoSurface1);

	C3D_BindProgram (&program);
	attr = C3D_GetAttrInfo ();
	AttrInfo_Init (attr);
	AttrInfo_AddLoader (attr, 0, GPU_FLOAT, 3);  /* position */
	AttrInfo_AddLoader (attr, 1, GPU_FLOAT, 2);  /* texture coordinate */
	C3D_FVUnifMtx4x4 (GPU_VERTEX_SHADER, uLocProjection, &projection);

	C3D_TexBind (0, &texture);
	env = C3D_GetTexEnv (0);
	C3D_TexEnvInit (env);
	C3D_TexEnvSrc (env, C3D_Both, GPU_TEXTURE0, 0, 0);
	C3D_TexEnvFunc (env, C3D_Both, GPU_REPLACE);

	C3D_DepthTest (false, GPU_ALWAYS, GPU_WRITE_COLOR);
	C3D_CullFace (GPU_CULL_NONE);
	C3D_AlphaTest (false, GPU_ALWAYS, 0);
	C3D_AlphaBlend (GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_ONE, GPU_ZERO,
			GPU_ONE, GPU_ZERO);

	if (stretch)
		quad (0.0f, 0.0f, SCREEN_W, SCREEN_H,
				(float) width / TEX_W, (float) height / TEX_H);
	else
		quad ((float) ((SCREEN_W - width) / 2),
				(float) ((SCREEN_H - height) / 2), (float) width,
				(float) height, (float) width / TEX_W,
				(float) height / TEX_H);

	C3D_FrameEnd (0);
}
