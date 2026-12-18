// gl_compositor.cpp - OpenGL+SDL compositor (implements gfx_compositor.h)
// (C) 2026 RandoOnSteam (battlemageloveryt@gmail.com)
// SPDX-License-Identifier: GPL-2.0-or-later

#include "sysdeps.h"
#ifdef ENABLE_GFXACCEL
#include "cpu_emulation.h"   // ReadMacInt32 (guest tick at 0x016a)
#include "macos_util.h"
#include "video.h"
#include "gfx_compositor.h"
#include "display_mode_controller.h"
#include "vbl_source.h"
#include "gfx_log.h"
// Windows GL 1.1 has no GLSL compile entry points; present path uses FFP.

#include "my_sdl.h"
#include "gl_ext.h" // GL_RGBA8 / GL_BGRA / FBO enums for Windows GL 1.1

#include <algorithm>
#include <cstring>
#include <vector>
#include <cmath>

#define COMPOSITOR_LOG(...) GFX_DEBUG_EMIT("[compositor] ", __VA_ARGS__)
#define COMPOSITOR_ERR(...) gfx_log_emit("[compositor ERROR] ", __VA_ARGS__)

SS_NS_BEGIN
extern SDL_Window *sdl_window;
SS_NS_END
SS_NS_USING
static SDL_GLContext s_gl_ctx = NULL;
static SDL_Window *s_gl_device_window = NULL;
// Opaque sentinel so code that null-checks GfxSharedDevice() still works.
static char s_device_sentinel = 1;
static std::vector<uint8_t> s_rgba_scratch;
// Set when Present is skipped because a guest 3D pass (or nested Present)
// owns the shared GL context. Cleared when a Present completes or is
// cancelled.
static bool s_present_deferred = false;
static bool s_init = false;
static bool s_dmc_subscribed = false;
static bool s_present_in_progress = false;
static int compositor_pixel_width = 0, compositor_pixel_height = 0, compositor_depth = 0;
static int compositor_row_bytes = 0;
static int compositor_bits_per_pixel = 0;
static void *compositor_buffer = NULL;
static GLuint s_fb_tex = 0;
static GLuint s_screen_write_fbo = 0;
static int s_fb_tex_width = 0;
static int s_fb_tex_height = 0;
static uint8_t s_palette[256 * 4];
static uint8_t s_palette_5bit_lut[32 * 32 * 32];
static bool s_palette_5bit_lut_dirty = true;
static int s_palette_5bit_lut_bpp = 0;
// True until a real CLUT has been pushed via GfxCompositorUpdatePalette.
// Init only seeds the grayscale placeholder while this is set; once the guest
// (DSp SetCLUT or the classic video_set_palette SetEntries) has delivered a
// real palette, a later re-init (window recreate on a mode switch, e.g.
// returning to the QuickDraw desktop when a game exits) preserves it instead
// of wiping the desktop to a grayscale ramp - the "black and white on exit".
static bool s_palette_is_placeholder = true;

// InterfaceLib cursor entry points for screen publication guards.
static uint32 s_guest_hide_cursor = 0;
static uint32 s_guest_show_cursor = 0;
static int s_screen_publish_cm_depth = 0;
static bool s_screen_publish_cm_enabled = true;

static void resolve_cursor_symbols(void)
{
	if (s_guest_hide_cursor == 0) {
		s_guest_hide_cursor = FindLibSymbol("\014InterfaceLib", "\012HideCursor");
	}
	if (s_guest_show_cursor == 0) {
		s_guest_show_cursor = FindLibSymbol("\014InterfaceLib", "\012ShowCursor");
	}
}

void GfxCompositorScreenPublishSuspend(void)
{
	if (s_screen_publish_cm_depth > 0) {
		s_screen_publish_cm_depth = 0;
		resolve_cursor_symbols();
		if (s_guest_show_cursor != 0) {
			(void)call_macos(s_guest_show_cursor);
		}
	}
	s_screen_publish_cm_enabled = false;
}

void GfxCompositorScreenPublishResume(void)
{
	s_screen_publish_cm_enabled = true;
}

void GfxCompositorResetForReboot(void)
{
	s_guest_hide_cursor = 0;
	s_guest_show_cursor = 0;
	s_screen_publish_cm_depth = 0;
	s_screen_publish_cm_enabled = true;
	s_palette_is_placeholder = true;
	s_palette_5bit_lut_dirty = true;
	s_present_deferred = false;
}

void GfxCompositorScreenPublishBegin(void)
{
	if (!s_screen_publish_cm_enabled || video_can_change_cursor()) {
		return;
	}
	resolve_cursor_symbols();
	if (s_guest_hide_cursor == 0) {
		return;
	}
	if (s_screen_publish_cm_depth == 0) {
		(void)call_macos(s_guest_hide_cursor);
	}
	s_screen_publish_cm_depth++;
}

void GfxCompositorScreenPublishEnd(void)
{
	if (s_screen_publish_cm_depth <= 0) {
		return;
	}
	if (--s_screen_publish_cm_depth != 0 || !s_screen_publish_cm_enabled) {
		return;
	}
	if (s_guest_show_cursor != 0) {
		(void)call_macos(s_guest_show_cursor);
	}
}

void GfxAccelAspectFitRect(int container_w, int container_h,
						   int guest_w, int guest_h,
						   int *out_x, int *out_y, int *out_w, int *out_h)
{
	int vx = 0, vy = 0, vw = container_w, vh = container_h;
	if (container_w > 0 && container_h > 0 && guest_w > 0 && guest_h > 0) {
		const double scale = std::min((double)container_w / (double)guest_w,
									  (double)container_h / (double)guest_h);
		vw = std::max(1, std::min(container_w, (int)std::lround((double)guest_w * scale)));
		vh = std::max(1, std::min(container_h, (int)std::lround((double)guest_h * scale)));
		vx = (container_w - vw) / 2;
		vy = (container_h - vh) / 2;
	}
	if (out_x) {
		*out_x = vx;
	}
	if (out_y) {
		*out_y = vy;
	}
	if (out_w) {
		*out_w = vw;
	}
	if (out_h) {
		*out_h = vh;
	}
}

void GfxAccelSetGLAttributes(void)
{
	// Prefer a compatibility profile so Mac GL 1.2 FFP maps cleanly.
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
	SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
	SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
	SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);
#if defined(SDL_GL_CONTEXT_PROFILE_MASK)
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_COMPATIBILITY);
#endif
}

static void GfxGLExtLoad(GfxGLExt &e)
{
#define LOAD_GL_EXT(field, primary, fallback) do { \
	e.field = (decltype(e.field))SDL_GL_GetProcAddress(primary); \
	if (!e.field) { e.field = (decltype(e.field))SDL_GL_GetProcAddress(fallback); } \
} while (0)
	LOAD_GL_EXT(GenFramebuffers,         "glGenFramebuffers",         "glGenFramebuffersEXT");
	LOAD_GL_EXT(DeleteFramebuffers,      "glDeleteFramebuffers",      "glDeleteFramebuffersEXT");
	LOAD_GL_EXT(BindFramebuffer,         "glBindFramebuffer",         "glBindFramebufferEXT");
	LOAD_GL_EXT(FramebufferTexture2D,    "glFramebufferTexture2D",    "glFramebufferTexture2DEXT");
	LOAD_GL_EXT(GenRenderbuffers,        "glGenRenderbuffers",        "glGenRenderbuffersEXT");
	LOAD_GL_EXT(DeleteRenderbuffers,     "glDeleteRenderbuffers",     "glDeleteRenderbuffersEXT");
	LOAD_GL_EXT(BindRenderbuffer,        "glBindRenderbuffer",        "glBindRenderbufferEXT");
	LOAD_GL_EXT(RenderbufferStorage,     "glRenderbufferStorage",     "glRenderbufferStorageEXT");
	LOAD_GL_EXT(FramebufferRenderbuffer, "glFramebufferRenderbuffer", "glFramebufferRenderbufferEXT");
	LOAD_GL_EXT(CheckFramebufferStatus,  "glCheckFramebufferStatus",  "glCheckFramebufferStatusEXT");
	LOAD_GL_EXT(GenerateMipmap,          "glGenerateMipmap",          "glGenerateMipmapEXT");
	LOAD_GL_EXT(ActiveTexture,           "glActiveTexture",           "glActiveTextureARB");
	LOAD_GL_EXT(MultiTexCoord2f,         "glMultiTexCoord2f",         "glMultiTexCoord2fARB");
	LOAD_GL_EXT(MultiTexCoord4f,         "glMultiTexCoord4f",         "glMultiTexCoord4fARB");
	LOAD_GL_EXT(SecondaryColor3f,        "glSecondaryColor3f",        "glSecondaryColor3fEXT");
	LOAD_GL_EXT(BlendFuncSeparate,       "glBlendFuncSeparate",       "glBlendFuncSeparateEXT");
	LOAD_GL_EXT(FogCoordf,               "glFogCoordf",               "glFogCoordfEXT");
#undef LOAD_GL_EXT
	e.fbo = e.GenFramebuffers && e.BindFramebuffer && e.FramebufferTexture2D &&
	        e.GenRenderbuffers && e.DeleteRenderbuffers && e.BindRenderbuffer &&
	        e.RenderbufferStorage && e.FramebufferRenderbuffer &&
	        e.CheckFramebufferStatus && e.DeleteFramebuffers;
	e.multitex = e.ActiveTexture != NULL &&
	             (e.MultiTexCoord2f != NULL || e.MultiTexCoord4f != NULL);
}

static bool s_gl_ext_loaded = false;

void gfx_gl_ext_reset(void)
{
	s_gl_ext_loaded = false;
}

GfxGLExt &gfx_gl_ext(void)
{
	static GfxGLExt e;
	if (!s_gl_ext_loaded) {
		s_gl_ext_loaded = true;
		GfxGLExtLoad(e);
	}
	return e;
}

static void GfxCompositorDestroyTextures(void);

static void GLCompositorDeviceShutdown(void)
{
	if (s_gl_ctx) {
		if (s_gl_device_window) {
			SDL_GL_MakeCurrent(s_gl_device_window, NULL);
		}
		SDL_GL_DeleteContext(s_gl_ctx);
		s_gl_ctx = NULL;
	}
	gfx_gl_ext_reset();
	s_screen_write_fbo = 0;
	s_fb_tex = 0;
	s_fb_tex_width = 0;
	s_fb_tex_height = 0;
	s_gl_device_window = NULL;
}

// Should ONLY be called by GfxCompositorResize, otherwise the backing
// textures/state will not be recreated correctly and it will white-screen.
static bool GLCompositorDeviceInit(void)
{
	if (!sdl_window) {
		COMPOSITOR_ERR("GLCompositorDeviceInit: host window is NULL");
		return false;
	}
	if (s_gl_ctx) {
		if (s_gl_device_window == sdl_window && SDL_GL_MakeCurrent(s_gl_device_window, s_gl_ctx) == 0) {
			GfxCompositorDestroyTextures();
		} else {
			s_gl_device_window = NULL;
		}
		GLCompositorDeviceShutdown();
	}

	s_gl_device_window = sdl_window;
	GfxAccelSetGLAttributes();
	s_gl_ctx = SDL_GL_CreateContext(sdl_window);
	if (!s_gl_ctx || SDL_GL_MakeCurrent(s_gl_device_window, s_gl_ctx) != 0) {
		COMPOSITOR_ERR("GL context init failed: %s", SDL_GetError());
		GLCompositorDeviceShutdown();
		return false;
	}

	gfx_gl_ext_reset();
	SDL_GL_SetSwapInterval(0);

	const char *vendor = (const char *)glGetString(GL_VENDOR);
	const char *renderer = (const char *)glGetString(GL_RENDERER);
	const char *version = (const char *)glGetString(GL_VERSION);
	COMPOSITOR_LOG("OpenGL ready: %s / %s / %s",
				   vendor ? vendor : "?", renderer ? renderer : "?", version ? version : "?");
	return true;
}

// Transactional state guard for screen resolve and presentation sharing the GL context.
class ScopedGLScreenTransfer
{
public:
	ScopedGLScreenTransfer()
	{
		glGetIntegerv(GL_MATRIX_MODE, &saved_matrix_mode);
		GfxGLExt &ext = gfx_gl_ext();
		has_multitexture = ext.multitex;
		if (has_multitexture) {
			glGetIntegerv(GL_ACTIVE_TEXTURE, &saved_active_texture);
		}

		glPushAttrib(GL_ALL_ATTRIB_BITS);
		glPushClientAttrib(GL_CLIENT_PIXEL_STORE_BIT);
		glPixelStorei(GL_PACK_ROW_LENGTH, 0);
		glPixelStorei(GL_PACK_SKIP_ROWS, 0);
		glPixelStorei(GL_PACK_SKIP_PIXELS, 0);
		glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
		glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
		glPixelStorei(GL_UNPACK_SKIP_ROWS, 0);
		glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
		if (has_multitexture) {
			ext.ActiveTexture(GL_TEXTURE0);
		}
		glDisable(GL_TEXTURE_GEN_S);
		glDisable(GL_TEXTURE_GEN_T);
		glDisable(GL_TEXTURE_GEN_R);
		glDisable(GL_TEXTURE_GEN_Q);
		glMatrixMode(GL_TEXTURE);
		glPushMatrix();
		glLoadIdentity();
		glMatrixMode(GL_PROJECTION);
		glPushMatrix();
		glLoadIdentity();
		glMatrixMode(GL_MODELVIEW);
		glPushMatrix();
		glLoadIdentity();
	}

	~ScopedGLScreenTransfer()
	{
		glMatrixMode(GL_MODELVIEW);
		glPopMatrix();
		glMatrixMode(GL_PROJECTION);
		glPopMatrix();
		glMatrixMode(GL_TEXTURE);
		glPopMatrix();
		glPopClientAttrib();
		glPopAttrib();

		if (has_multitexture) {
			gfx_gl_ext().ActiveTexture((GLenum)saved_active_texture);
		}
		glMatrixMode((GLenum)saved_matrix_mode);
	}

private:
	GLint saved_matrix_mode = GL_MODELVIEW;
	GLint saved_active_texture = GL_TEXTURE0;
	bool has_multitexture = false;
};

static void GfxCompositorDestroyTextures(void)
{
	GfxGLExt &ext = gfx_gl_ext();
	if (s_screen_write_fbo && ext.fbo) {
		ext.DeleteFramebuffers(1, &s_screen_write_fbo);
		s_screen_write_fbo = 0;
	}
	if (s_fb_tex) {
		glDeleteTextures(1, &s_fb_tex);
		s_fb_tex = 0;
	}
	s_fb_tex_width = 0;
	s_fb_tex_height = 0;
}

static void GfxCompositorEnsureFrameBufferTexture(void)
{
	if (!s_fb_tex) {
		glGenTextures(1, &s_fb_tex);
		glBindTexture(GL_TEXTURE_2D, s_fb_tex);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	}
	if (s_fb_tex_width != compositor_pixel_width || s_fb_tex_height != compositor_pixel_height) {
		glBindTexture(GL_TEXTURE_2D, s_fb_tex);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, compositor_pixel_width, compositor_pixel_height, 0,
					 GL_RGBA, GL_UNSIGNED_BYTE, NULL);
		s_fb_tex_width = compositor_pixel_width;
		s_fb_tex_height = compositor_pixel_height;
	}
}

// Expand full guest framebuffer into tightly packed raw RGBA8 (no gamma bake).
static void expand_framebuffer_rgba(std::vector<uint8_t> &out)
{
	const int w = compositor_pixel_width, h = compositor_pixel_height;
	out.resize((size_t)w * (size_t)h * 4);
	const uint8_t *src = (const uint8_t *)compositor_buffer;
	if (!src) {
		std::memset(out.data(), 0, out.size());
		return;
	}

	const int rb = compositor_row_bytes;
	const int bpp = compositor_bits_per_pixel;
	if (bpp == 16) {
		for (int y = 0; y < h; y++) {
			const uint8_t *row = src + (size_t)y * rb;
			uint8_t *dst = out.data() + (size_t)y * w * 4;
			for (int x = 0; x < w; x++) {
				const uint16_t be = (uint16_t)((row[x * 2] << 8) | row[x * 2 + 1]);
				dst[x * 4 + 0] = (uint8_t)(((be >> 10) & 0x1f) * 255 / 31);
				dst[x * 4 + 1] = (uint8_t)(((be >> 5) & 0x1f) * 255 / 31);
				dst[x * 4 + 2] = (uint8_t)((be & 0x1f) * 255 / 31);
				dst[x * 4 + 3] = 255;
			}
		}
		return;
	}

	// Indexed 1/2/4/8bpp: resolve CLUT only.
	const int pixels_per_byte = 8 / bpp;
	const uint8_t mask = (uint8_t)((1u << bpp) - 1u);
	for (int y = 0; y < h; y++) {
		const uint8_t *row = src + (size_t)y * (size_t)rb;
		uint8_t *dst = out.data() + (size_t)y * w * 4;
		for (int x = 0; x < w; x++) {
			const uint8_t index = (bpp == 8) ? row[x]
				: (uint8_t)((row[x / pixels_per_byte] >>
				  ((pixels_per_byte - 1 - x % pixels_per_byte) * bpp)) & mask);
			std::memcpy(dst + x * 4, &s_palette[index * 4], 4);
		}
	}
}

#ifdef WORDS_BIGENDIAN
#define COMPOSITORGUESTPIXELTYPE GL_UNSIGNED_INT_8_8_8_8_REV
#else
#define COMPOSITORGUESTPIXELTYPE GL_UNSIGNED_INT_8_8_8_8
#endif
#define COMPOSITORGUESTPIXELBYTES 4

// Refresh the presentation texture from guest VRAM. No dirty journal: every
// writer (QD, WM, engines after resolve) shares screen_base.
static bool upload_guest_screen_to_texture(void)
{
	if (!compositor_buffer || compositor_pixel_width <= 0 || compositor_pixel_height <= 0) {
		return false;
	}

	GfxCompositorEnsureFrameBufferTexture();
	glEnable(GL_TEXTURE_2D);
	glBindTexture(GL_TEXTURE_2D, s_fb_tex);
	if (compositor_bits_per_pixel == 32) {
		glPixelStorei(GL_UNPACK_ROW_LENGTH,
					  compositor_row_bytes / COMPOSITORGUESTPIXELBYTES);
		glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0,
						compositor_pixel_width, compositor_pixel_height,
						GL_BGRA, COMPOSITORGUESTPIXELTYPE, compositor_buffer);
		glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
		return true;
	}
	expand_framebuffer_rgba(s_rgba_scratch);
	glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0,
					compositor_pixel_width, compositor_pixel_height,
					GL_RGBA, GL_UNSIGNED_BYTE, s_rgba_scratch.data());
	return true;
}

static void draw_textured_quad(void)
{
	glBegin(GL_QUADS);
	glTexCoord2f(0.f, 1.f); glVertex2f(-1.f, -1.f);
	glTexCoord2f(1.f, 1.f); glVertex2f( 1.f, -1.f);
	glTexCoord2f(1.f, 0.f); glVertex2f( 1.f,  1.f);
	glTexCoord2f(0.f, 0.f); glVertex2f(-1.f,  1.f);
	glEnd();
}

// RAVE and the compositor intentionally share one compatibility-profile GL
// context. State set while an engine FBO is bound therefore survives after
// the FBO is unbound.  In particular, a 960x720 RAVE scissor clips a
// 1920x1440 window to its lower-left quarter, and a channel write mask such as
// red-only also applies to the window back buffer.  Establish a complete
// presentation boundary before clearing or drawing the screen.
static void prepare_present_state(void)
{
	GfxGLExt &ext = gfx_gl_ext();
	if (ext.fbo) {
		ext.BindFramebuffer(GL_FRAMEBUFFER, 0);
	}
	gfx_gl_reset_2d_blit_state();
	glDrawBuffer(GL_BACK);
	glDepthMask(GL_TRUE);
	glStencilMask(~0u);
	glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
}

static void rebuild_palette_5bit_lut(void)
{
	const int palette_count =
		1 << std::max(1, std::min(8, compositor_bits_per_pixel));
	for (int r5 = 0; r5 < 32; r5++) {
		const int r = (r5 * 255 + 15) / 31;
		for (int g5 = 0; g5 < 32; g5++) {
			const int g = (g5 * 255 + 15) / 31;
			for (int b5 = 0; b5 < 32; b5++) {
				const int b = (b5 * 255 + 15) / 31;
				int best_index = 0;
				uint32_t best_distance = UINT32_MAX;
				for (int i = 0; i < palette_count; i++) {
					const int dr = r - s_palette[i * 4 + 0];
					const int dg = g - s_palette[i * 4 + 1];
					const int db = b - s_palette[i * 4 + 2];
					const uint32_t distance =
						(uint32_t)(dr * dr + dg * dg + db * db);
					if (distance < best_distance) {
						best_distance = distance;
						best_index = i;
						if (distance == 0) {
							break;
						}
					}
				}
				s_palette_5bit_lut[(r5 << 10) | (g5 << 5) | b5] =
					(uint8_t)best_index;
			}
		}
	}
	s_palette_5bit_lut_dirty = false;
	s_palette_5bit_lut_bpp = compositor_bits_per_pixel;
}

static int synchronize_screen_rect_to_guest(int left, int top,
											int width, int height)
{
	if (!compositor_buffer || compositor_bits_per_pixel <= 0) {
		return -1;
	}

	s_rgba_scratch.resize((size_t)width * (size_t)height * 4u);
	glPixelStorei(GL_PACK_ALIGNMENT, 1);
	gfx_gl_drain_errors();
	glReadPixels(left, top, width, height,
				 GL_RGBA, GL_UNSIGNED_BYTE, s_rgba_scratch.data());
	if (glGetError() != GL_NO_ERROR) {
		return -1;
	}

	uint8_t *guest = static_cast<uint8_t *>(compositor_buffer);
	if (compositor_bits_per_pixel <= 8 &&
		(s_palette_5bit_lut_dirty ||
		 s_palette_5bit_lut_bpp != compositor_bits_per_pixel)) {
		rebuild_palette_5bit_lut();
	}
	for (int y = 0; y < height; y++) {
		const uint8_t *src = s_rgba_scratch.data() + (size_t)y * width * 4u;
		uint8_t *row = guest + (size_t)(top + y) * compositor_row_bytes;
		if (compositor_bits_per_pixel == 16) {
			uint8_t *dst = row + (size_t)left * 2u;
			for (int x = 0; x < width; x++) {
				const uint16_t pixel =
					(uint16_t)(((src[0] >> 3) << 10) |
							   ((src[1] >> 3) << 5) |
							   (src[2] >> 3));
				dst[0] = (uint8_t)(pixel >> 8);
				dst[1] = (uint8_t)pixel;
				src += 4;
				dst += 2;
			}
		} else if (compositor_bits_per_pixel == 32) {
			uint8_t *dst = row + (size_t)left * 4u;
			for (int x = 0; x < width; x++) {
				dst[0] = 0xff;
				dst[1] = src[0];
				dst[2] = src[1];
				dst[3] = src[2];
				src += 4;
				dst += 4;
			}
		} else {
			const int bpp = compositor_bits_per_pixel;
			const uint8_t pixel_mask = (uint8_t)((1u << bpp) - 1u);
			for (int x = 0; x < width; x++) {
				const uint8_t index = s_palette_5bit_lut[
					((uint32_t)(src[0] >> 3) << 10) |
					((uint32_t)(src[1] >> 3) << 5) |
					(uint32_t)(src[2] >> 3)];
				const int pixel_x = left + x;
				if (bpp == 8) {
					row[pixel_x] = index;
				} else {
					const int pixels_per_byte = 8 / bpp;
					const int shift =
						(pixels_per_byte - 1 - pixel_x % pixels_per_byte) * bpp;
					uint8_t &packed = row[pixel_x / pixels_per_byte];
					packed = (uint8_t)((packed & ~(pixel_mask << shift)) |
									  ((index & pixel_mask) << shift));
				}
				src += 4;
			}
		}
	}
	return 0;
}

static int32_t publish_overlay_to_guest_screen(void *source_handle,
											   uint32_t src_w, uint32_t src_h,
											   float dst_x, float dst_y,
											   float dst_w, float dst_h)
{
	if (!source_handle || dst_w < 0.f || dst_h < 0.f ||
		!std::isfinite(dst_x) || !std::isfinite(dst_y) ||
		!std::isfinite(dst_w) || !std::isfinite(dst_h)) {
		return kGfxAccelErrInvalidDescriptor;
	}
	if (!s_init || !GfxSharedDevice() ||
		compositor_pixel_width <= 0 || compositor_pixel_height <= 0) {
		return kGfxAccelErrDrawableUnavailable;
	}

	const GLuint source = (GLuint)(uintptr_t)source_handle;
	ScopedGLScreenTransfer screen_transfer;

	const bool needs_border_upload =
		std::floor((double)dst_x) != (double)dst_x ||
		std::floor((double)dst_y) != (double)dst_y ||
		(dst_w > 0.f && std::floor((double)dst_w) != (double)dst_w) ||
		(dst_h > 0.f && std::floor((double)dst_h) != (double)dst_h);
	if (needs_border_upload) {
		(void)upload_guest_screen_to_texture();
	} else {
		GfxCompositorEnsureFrameBufferTexture();
	}
	prepare_present_state();
	GfxGLExt &ext = gfx_gl_ext();
	if (!s_fb_tex || !ext.fbo) {
		return kGfxAccelErrPipelineUnavailable;
	}
	if (!s_screen_write_fbo) {
		ext.GenFramebuffers(1, &s_screen_write_fbo);
	}
	ext.BindFramebuffer(GL_FRAMEBUFFER, s_screen_write_fbo);
	ext.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, s_fb_tex, 0);
	glDrawBuffer(GL_COLOR_ATTACHMENT0);
	glReadBuffer(GL_COLOR_ATTACHMENT0);
	struct FBOUnbinder {
		GfxGLExt &e;
		~FBOUnbinder()
		{
			e.BindFramebuffer(GL_FRAMEBUFFER, 0);
		}
	} fbo_guard{ ext };
	if (ext.CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
		return kGfxAccelErrPipelineUnavailable;
	}

	glEnable(GL_TEXTURE_2D);
	glBindTexture(GL_TEXTURE_2D, source);
	GLint source_width = 0, source_height = 0;
	glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &source_width);
	glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_HEIGHT, &source_height);
	if (source_width <= 0 || source_height <= 0) {
		return kGfxAccelErrInvalidDescriptor;
	}
	const uint32_t source_rect_width = src_w ? src_w : (uint32_t)source_width;
	const uint32_t source_rect_height = src_h ? src_h : (uint32_t)source_height;
	if (source_rect_width > (uint32_t)source_width ||
		source_rect_height > (uint32_t)source_height) {
		return kGfxAccelErrInvalidDescriptor;
	}

	const float out_w = dst_w > 0.f ? dst_w : (float)source_rect_width;
	const float out_h = dst_h > 0.f ? dst_h : (float)source_rect_height;
	const double dst_right = (double)dst_x + out_w;
	const double dst_bottom = (double)dst_y + out_h;
	if (out_w <= 0.f || out_h <= 0.f || !std::isfinite(dst_right) || !std::isfinite(dst_bottom)) {
		return kGfxAccelErrInvalidDescriptor;
	}

	glViewport(0, 0, compositor_pixel_width, compositor_pixel_height);
	glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
	glColor4f(1.f, 1.f, 1.f, 1.f);

	const float x0 = dst_x / compositor_pixel_width * 2.f - 1.f;
	const float x1 = (dst_x + out_w) / compositor_pixel_width * 2.f - 1.f;
	const float y0 = dst_y / compositor_pixel_height * 2.f - 1.f;
	const float y1 = (dst_y + out_h) / compositor_pixel_height * 2.f - 1.f;
	const float u1 = (float)source_rect_width / source_width;
	const float t1 = 1.f - (float)source_rect_height / source_height;

	gfx_gl_drain_errors();
	glBegin(GL_QUADS);
	glTexCoord2f(0.f, 1.f); glVertex2f(x0, y0);
	glTexCoord2f(u1,  1.f); glVertex2f(x1, y0);
	glTexCoord2f(u1,  t1);  glVertex2f(x1, y1);
	glTexCoord2f(0.f, t1);  glVertex2f(x0, y1);
	glEnd();

	if (glGetError() != GL_NO_ERROR) {
		return kGfxAccelErrPipelineUnavailable;
	}

	const auto clamp_coord = [](double v, int limit) {
		return (int)std::max(0.0, std::min((double)limit, v));
	};
	const int sync_left   = clamp_coord(std::floor((double)dst_x), compositor_pixel_width);
	const int sync_top    = clamp_coord(std::floor((double)dst_y), compositor_pixel_height);
	const int sync_right  = clamp_coord(std::ceil(dst_right), compositor_pixel_width);
	const int sync_bottom = clamp_coord(std::ceil(dst_bottom), compositor_pixel_height);
	if (sync_left >= sync_right || sync_top >= sync_bottom) {
		return kGfxAccelNoErr;
	}

	// Guest QuickDraw can read and modify the screen without a hook. Complete
	// the accelerated destination into screen_base before returning so later
	// QuickDraw, dialogs and Cursor Manager operations naturally see it.
	return synchronize_screen_rect_to_guest(
		sync_left, sync_top, sync_right - sync_left, sync_bottom - sync_top) == 0
		? kGfxAccelNoErr : kGfxAccelErrPipelineUnavailable;
}

// ---------------------------------------------------------------------------
// DMC subscriber callbacks
// ---------------------------------------------------------------------------
static int32_t GfxCompositor_OnModeExit(const struct DMCModeSnapshot *outgoing, void *)
{
	if (outgoing) {
		COMPOSITOR_LOG("DMC on_mode_exit: outgoing gen=%u %ux%u depth=%u",
					   outgoing->generation, outgoing->width, outgoing->height, outgoing->depth);
	}
	// Producer ownership changes do not replace the screen. A real geometry
	// change is handled by GfxCompositorResize when the new surface binds.
	s_present_deferred = false;
	return 0;
}

static int32_t GfxCompositor_OnModeEnter(const struct DMCModeSnapshot *incoming, void *)
{
	if (!incoming) {
		return 0;
	}
	COMPOSITOR_LOG("DMC on_mode_enter: incoming gen=%u %ux%u depth=%u vbl_usec=%llu",
				   incoming->generation, incoming->width, incoming->height, incoming->depth,
				   (unsigned long long)incoming->vbl_usec);

	if (incoming->screen_base_host != NULL) {
		const int new_depth = DepthModeForPixelDepth((int)incoming->depth);
		if (incoming->screen_base_host != compositor_buffer ||
			(int)incoming->width != compositor_pixel_width ||
			(int)incoming->height != compositor_pixel_height ||
			compositor_depth != new_depth ||
			compositor_row_bytes != (int)incoming->row_bytes) {
			int rc = GfxCompositorResize((int)incoming->width, (int)incoming->height,
										 new_depth, (int)incoming->row_bytes,
										 incoming->screen_base_host);
			if (rc != 0) {
				COMPOSITOR_ERR("DMC on_mode_enter: GfxCompositorResize failed (rc=%d) for %ux%u@%u",
							   rc, incoming->width, incoming->height, incoming->depth);
			}
		}
	}
	return 0;
}

// ---------------------------------------------------------------------------
// Public API
// ---------------------------------------------------------------------------

void *GfxSharedDevice(void)
{
	if (!s_gl_ctx || !s_gl_device_window || s_gl_device_window != sdl_window) {
		return NULL;
	}
	if (SDL_GL_GetCurrentContext() != s_gl_ctx &&
		SDL_GL_MakeCurrent(s_gl_device_window, s_gl_ctx) != 0) {
		return NULL;
	}
	return (void *)&s_device_sentinel;
}

void GfxCompositorUpdatePalette(const uint8_t *pal, int num_colors)
{
	// Always store the CLUT for CPU expansion of indexed guest screens.
	if (!pal || num_colors <= 0) {
		return;
	}
	if (num_colors > 256) {
		num_colors = 256;
	}
	// Reject all-zero CLUTs from non-indexed contexts so we don't wipe
	// a real 8bpp palette with an empty seed.
	bool any_nonzero = false;
	for (int i = 0; i < num_colors * 3; i++) {
		if (pal[i]) {
			any_nonzero = true;
			break;
		}
	}
	if (!any_nonzero && num_colors >= 16 && compositor_bits_per_pixel > 8) {
		COMPOSITOR_LOG("GfxCompositorUpdatePalette: skip all-zero %d colors "
					   "(depth=%d bpp=%d)",
					   num_colors, compositor_depth, compositor_bits_per_pixel);
		return;
	}
	for (int i = 0; i < num_colors; i++) {
		s_palette[i * 4 + 0] = pal[i * 3 + 0];
		s_palette[i * 4 + 1] = pal[i * 3 + 1];
		s_palette[i * 4 + 2] = pal[i * 3 + 2];
		s_palette[i * 4 + 3] = 255;
	}
	s_palette_5bit_lut_dirty = true;
	// A substantial CLUT (a real indexed-mode palette, not the 2-colour B/W
	// startup seed video_sdl2 pushes on every mode init) means the guest has
	// delivered real colours - stop reseeding the grayscale placeholder on
	// future re-inits so returning to the desktop keeps these colours.
	if (num_colors >= 16 && any_nonzero) {
		s_palette_is_placeholder = false;
	}
	COMPOSITOR_LOG("GfxCompositorUpdatePalette: stored %d colors "
				   "(compositor depth=%d bpp=%d)",
				   num_colors, compositor_depth, compositor_bits_per_pixel);
}

void GfxCompositorPresent(void)
{
	if (!s_init) {
		return;
	}
	// Defer if a nested VideoVBL or an active 3D pass owns the shared GL context.
	if (s_present_in_progress || RaveGLRenderPassActive() != 0) {
		s_present_deferred = true;
		return;
	}
	s_present_in_progress = true;
	struct PresentGuard {
		~PresentGuard()
		{
			s_present_in_progress = false;
		}
	} guard;

	vbl_source_signal_3d_pacing();

	if (!GfxSharedDevice()) {
		s_present_deferred = true;
		return;
	}
	s_present_deferred = false;

	ScopedGLScreenTransfer screen_transfer;
	prepare_present_state();

	int dw = 0, dh = 0;
	if (sdl_window) {
		SDL_GL_GetDrawableSize(sdl_window, &dw, &dh);
		if (dw <= 0 || dh <= 0) {
			SDL_GetWindowSize(sdl_window, &dw, &dh);
		}
	}
	dw = dw > 0 ? dw : compositor_pixel_width;
	dh = dh > 0 ? dh : compositor_pixel_height;

	glViewport(0, 0, dw, dh);
	glClearColor(0.f, 0.f, 0.f, 1.f);
	glClear(GL_COLOR_BUFFER_BIT);

	int present_x = 0, present_y = 0, present_w = dw, present_h = dh;
	GfxAccelAspectFitRect(dw, dh, compositor_pixel_width, compositor_pixel_height,
						  &present_x, &present_y, &present_w, &present_h);
	// Aspect-fit guest -> drawable (mag_rate). GL y is bottom-left.
	glViewport(present_x, dh - present_y - present_h, present_w, present_h);

	if (upload_guest_screen_to_texture()) {
		glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
		glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_FALSE);
		glColor4f(1.f, 1.f, 1.f, 1.f);
		draw_textured_quad();
	}
	SDL_GL_SwapWindow(s_gl_device_window);
}

void GfxCompositorShutdown(void)
{
	if (s_init) {
		if (GfxSharedDevice()) {
			GfxCompositorDestroyTextures();
		}
		s_init = false;
		compositor_buffer = NULL;
		std::vector<uint8_t>().swap(s_rgba_scratch);
		COMPOSITOR_LOG("Shutdown tick=%u", ReadMacInt32(0x016a));
	}
	vbl_source_shutdown();
	if (s_dmc_subscribed) {
		dmc_unsubscribe("compositor");
		s_dmc_subscribed = false;
	}

	// The shared SDL_GLContext is tied to the current SDL window.  It must be
	// deleted while that window is still alive, including partial-init paths.
	GLCompositorDeviceShutdown();
}

// Host window change means w/h/flags changed; recreate everything.
int GfxCompositorResize(int width, int height, int depth, int row_bytes,
						void *buffer)
{
	const bool need_init = !s_init || s_gl_device_window != sdl_window;
	if (need_init) {
		if (!GLCompositorDeviceInit()) {
			s_init = false;
			COMPOSITOR_ERR("GLCompositorDeviceInit failed");
			return -1;
		}
	} else if (!GfxSharedDevice()) {
		COMPOSITOR_ERR("GfxCompositorResize: GfxSharedDevice unavailable");
		return -1;
	}

	compositor_pixel_width = width;
	compositor_pixel_height = height;
	compositor_depth = depth;
	compositor_row_bytes = row_bytes;
	compositor_buffer = buffer;
	compositor_bits_per_pixel = PixelDepthForDepthMode(depth, 32);
	s_palette_5bit_lut_dirty = true;

	if (need_init && s_palette_is_placeholder) {
		for (int i = 0; i < 256; i++) {
			s_palette[i * 4 + 0] = (uint8_t)i;
			s_palette[i * 4 + 1] = (uint8_t)i;
			s_palette[i * 4 + 2] = (uint8_t)i;
			s_palette[i * 4 + 3] = 255;
		}
	}

	{
		ScopedGLScreenTransfer screen_transfer;
		GfxCompositorEnsureFrameBufferTexture();
	}

	if (need_init) {
		const bool first_init = !s_init;
		s_init = true;
		if (first_init) {
			int32_t vbl_rc = vbl_source_init(NULL, NULL, NULL);
			if (vbl_rc != kGfxAccelNoErr && vbl_rc != kGfxAccelErrVBLAlreadyRunning) {
				COMPOSITOR_ERR("vbl_source_init failed (err=%d)", (int)vbl_rc);
			}
		}
		if (!s_dmc_subscribed) {
			struct DMCSubscriber sub = { "compositor", GfxCompositor_OnModeExit, GfxCompositor_OnModeEnter, NULL };
			int32_t dmc_rc = dmc_subscribe(&sub);
			if (dmc_rc == kDMCNoErr || dmc_rc == kDMCErrSubscriberAlreadyRegistered) {
				s_dmc_subscribed = true;
			} else {
				COMPOSITOR_ERR("dmc_subscribe(compositor) failed (err=%d)", (int)dmc_rc);
			}
		}
	}
	COMPOSITOR_LOG("Resize %dx%d depth=%d rb=%d bpp=%d",
				   width, height, depth, row_bytes, compositor_bits_per_pixel);
	return 0;
}

int32_t GfxCompositorSubmitOverlay(void *source, uint32_t src_w, uint32_t src_h,
								   float dst_x, float dst_y, float dst_w, float dst_h,
								   uint32_t generation)
{
	if (!source) {
		return kGfxAccelErrInvalidDescriptor;
	}

	const DMCModeSnapshot *snap = dmc_current_snapshot();
	if (snap && generation != snap->generation) {
		return kGfxAccelErrStaleGeneration;
	}

	const bool publish = compositor_pixel_width > 0 && compositor_pixel_height > 0;
	if (publish) {
		GfxCompositorScreenPublishBegin();
	}
	const int32_t rc = publish_overlay_to_guest_screen(
		source, src_w, src_h, dst_x, dst_y, dst_w, dst_h);
	if (publish) {
		GfxCompositorScreenPublishEnd();
	}
	return rc;
}

// Flush a Present that was deferred while the shared GL context was owned
// by a guest 3D render pass (or a nested present).
void GfxCompositorFlushDeferredPresent(void)
{
	if (!s_init || !s_present_deferred) {
		return;
	}
	if (s_present_in_progress || RaveGLRenderPassActive() != 0) {
		return;
	}
	GfxCompositorPresent();
}

int GfxCompositorGetScreenSurface(GfxAccelScreenSurface *out_surface)
{
	if (!out_surface || !s_init || !compositor_buffer) {
		return 0;
	}
	out_surface->mac_base = Host2MacAddr((uint8 *)compositor_buffer);
	out_surface->host_base = compositor_buffer;
	out_surface->width = compositor_pixel_width;
	out_surface->height = compositor_pixel_height;
	out_surface->depth = compositor_depth;
	out_surface->row_bytes = compositor_row_bytes;
	return out_surface->mac_base != 0 ? 1 : 0;
}
#endif // ENABLE_GFXACCEL
