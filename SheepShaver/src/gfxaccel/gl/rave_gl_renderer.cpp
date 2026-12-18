// rave_gl_renderer.cpp - RAVE 3D via OpenGL FBO overlay
// (C) 2026 RandoOnSteam (battlemageloveryt@gmail.com)
// SPDX-License-Identifier: GPL-2.0-or-later

#include "sysdeps.h"
#ifdef ENABLE_GFXACCEL
#include "cpu_emulation.h"

SS_NS_USING
#include "video.h"
#include "rave_engine.h"
#include "rave_renderer.h"
#include "gfx_compositor.h"
#include "vbl_source.h"
#include "display_mode_controller.h"
#include "gl_ext.h"
#include "macos_util.h"
#include "gfx_log.h"

#include <cassert>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

enum {
	kRaveNotice_RenderCompletion      = 0,
	kRaveNotice_ImageBufferInitialize = 3,
	kRaveNotice_ImageBuffer2DComposite = 4
};

enum {
	kQATextureOp_Modulate  = 1 << 0,
	kQATextureOp_Highlight = 1 << 1,
	kQATextureOp_Decal     = 1 << 2,
	kQATextureOp_Shrink    = 1 << 3,
	kQATextureOp_Blend     = 1 << 4
};

static inline int RaveDrawDepthWriteEnabledForBlendFactors(
	uint32_t std_zmask, uint32_t ati_zwrite, int blend_mode, uint32_t gl_src, uint32_t gl_dst)
{
	if (!RaveEffectiveDepthWriteEnabled(std_zmask, ati_zwrite)) {
		return 0;
	}
	if (blend_mode == 2 && !(gl_src == GL_ONE && gl_dst == GL_ZERO)) {
		return 0;
	}
	return 1;
}
struct RaveCompositorRect { int32_t left, top, width, height; };
static inline RaveCompositorRect RaveCompositorRectFromDrawRect(
	int32_t left, int32_t top, int32_t width, int32_t height, uint32_t mode_w, uint32_t mode_h)
{
	RaveCompositorRect out = { left, top, width, height };
	if (width > 0 && height > 0 && (uint32_t)width == mode_w && (uint32_t)height == mode_h) {
		out.left = 0;
		out.top = 0;
	}
	return out;
}

static inline float ReadMacFloat(uint32 addr)
{
	uint32 bits = ReadMacInt32(addr);
	float f;
	std::memcpy(&f, &bits, sizeof(float));
	return f;
}

struct HostV {
	float x, y, z, r, g, b, a, invW;
	// Perspective-correct texture: s = u_ow / invW after GL divide (TexCoord4).
	// v_ow is already V-flipped (invW - vOverW) matching multitex staging.
	float u_ow, v_ow;
	float kd_r, kd_g, kd_b;
	float ks_r, ks_g, ks_b;
	// Multi-texture unit 1: same overW layout + separate invW2
	float u2_ow, v2_ow, invW2;
};

struct MultiTexUV {
	float u2_ow, v2_ow, invW2;
};

enum { kZSortTagCount = 6 };

static const uint32_t kZSortTags[kZSortTagCount] = {
	kQATag_Texture, kQATag_TextureOp, kQATag_Blend,
	kQATagGL_BlendSrc, kQATagGL_BlendDst, kQATag_TextureFilter
};

struct ZSortTriangle {
	HostV    verts[3];
	float    sortKey;
	bool     textured;
	uint32_t tags[kZSortTagCount];
};

#define RAVE_ZSORT_MAX_TRIANGLES 16384

struct RaveDrawStateKey {
	bool textured = false;
	bool multi = false;
	uint32_t texture = 0;
	uint32_t multi_handle = 0;
	uint32_t multi_op = 0;
	uint32_t multi_factor_bits = 0;
	bool operator==(const RaveDrawStateKey &o) const
	{
		return textured == o.textured && multi == o.multi && texture == o.texture &&
			   multi_handle == o.multi_handle && multi_op == o.multi_op &&
			   multi_factor_bits == o.multi_factor_bits;
	}
};

struct RaveRendererState {
	GLuint fbo = 0;
	GLuint color_tex = 0;
	GLuint depth_rb = 0;
	uint32_t w = 0, h = 0;
	bool pass_active = false;
	// CPU image-buffer notice maps (guest-visible)
	uint32_t draw_cpu_mac = 0;
	uint32_t draw_cpu_size = 0;
	uint32_t draw_cpu_cap = 0;
	uint32_t draw_cpu_row_bytes = 0;
	uint32_t draw_cpu_pixel_type = kQAPixel_RGB32;
	uint32_t notice_device_mac = 0;
	uint32_t notice_dirty_rect_mac = 0;
	// ATI GetDrawBuffer CPU-composite mode (Myth II): suppresses GPU overlay
	// submits while armed so guest-drawn 2D UI on the back buffer stays visible.
	uint32_t frame_generation = 0;
	uint32_t cpu_composite_copied_gen = UINT32_MAX;
	uint32_t cpu_composite_frames = 0;
	uint32_t ati_back_buffer_mac = 0;
	uint8_t *ati_back_buffer_host = NULL;
	uint32_t ati_back_buffer_size = 0;
	bool ati_back_buffer_dirty = false;
	std::vector<uint8_t> readback_bgra;
	std::vector<uint8_t> upload_bgra;
	bool draw_state_valid = false;
	RaveDrawStateKey draw_state_key;
	int fog_mode = 0;
	float fog_max_depth = 1.f;
	std::vector<HostV> vertex_staging;
	std::vector<MultiTexUV> multitex_staging;
	std::vector<ZSortTriangle> zsort_buffer;
};

// Compatibility OpenGL state is context-global, not RaveDrawPrivate-local.
// A per-draw-context cache is valid only while that context remains the last
// owner to install fixed-function state.
static RaveRendererState *s_draw_state_owner = NULL;

// VideoVBL may re-enter the compositor from a guest notice callback.  The
// compositor and RAVE use the same compatibility OpenGL context, so presenting
// while a RAVE frame is open would replace its FBO and fixed-function state.
// Keep this guard set across the notice callbacks as well as the GL draws.
static RaveRendererState *s_active_render_pass = NULL;

int RaveGLRenderPassActive(void)
{
	return s_active_render_pass != NULL ? 1 : 0;
}

static void invalidate_draw_state(RaveRendererState *rs)
{
	assert(rs != NULL);
	rs->draw_state_valid = false;
	s_draw_state_owner = NULL;
}

static void flush_draw_batch(void);
static void discard_draw_batch(void);

// Resource uploads bind texture objects outside the draw-state path. Mark that
// disturbance here so an otherwise valid cache hit can perform no GL calls.
static void invalidate_external_gl_state(void)
{
	flush_draw_batch();
	if (s_draw_state_owner) {
		s_draw_state_owner->draw_state_valid = false;
	}
	s_draw_state_owner = NULL;
}

// Overlay fleet
static GLuint s_overlay_pair[2] = {0, 0};
static uint32_t s_ow = 0, s_oh = 0, s_write = 0;
static int32_t s_dst_l = 0, s_dst_t = 0, s_dst_w = 0, s_dst_h = 0;
static GLuint s_last_submitted_tex = 0;

static inline GLuint current_overlay_tex(void)
{
	return s_overlay_pair[s_write];
}

static void set_compositor_destination_rect(int32_t left, int32_t top,
											 int32_t width, int32_t height)
{
	const DMCModeSnapshot *snap = dmc_current_snapshot();
	const RaveCompositorRect dst = RaveCompositorRectFromDrawRect(
		left, top, width, height,
		snap ? snap->width : 0, snap ? snap->height : 0);
	s_dst_l = dst.left;
	s_dst_t = dst.top;
	s_dst_w = dst.width;
	s_dst_h = dst.height;
}

static void upload_bgra_texture_2d(GLuint tex, uint32_t w, uint32_t h,
								   uint32_t mipLevels, const void *pixels)
{
	glBindTexture(GL_TEXTURE_2D, tex);
	GfxGLExt &ext = gfx_gl_ext();
	const bool auto_mip = mipLevels > 1 && pixels != NULL && !ext.GenerateMipmap;
	if (auto_mip) {
		glTexParameteri(GL_TEXTURE_2D, GL_GENERATE_MIPMAP, GL_TRUE);
	}
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, (GLsizei)w, (GLsizei)h, 0,
				 GL_BGRA, GL_UNSIGNED_BYTE, pixels);
	if (auto_mip) {
		glTexParameteri(GL_TEXTURE_2D, GL_GENERATE_MIPMAP, GL_FALSE);
	} else if (mipLevels > 1 && pixels != NULL && ext.GenerateMipmap) {
		ext.GenerateMipmap(GL_TEXTURE_2D);
	}
}

static GLuint create_bgra_texture_2d(uint32_t w, uint32_t h, GLenum wrap,
									 const void *pixels, uint32_t mipLevels = 1)
{
	if (w == 0 || h == 0 || !GfxSharedDevice()) {
		return 0;
	}
	invalidate_external_gl_state();
	GLuint tex = 0;
	glGenTextures(1, &tex);
	if (!tex) {
		return 0;
	}
	glBindTexture(GL_TEXTURE_2D, tex);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrap);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrap);
	upload_bgra_texture_2d(tex, w, h, mipLevels, pixels);
	return tex;
}

static void release_overlay(void)
{
	if (GfxSharedDevice()) {
		for (int i = 0; i < 2; i++) {
			if (s_overlay_pair[i]) {
				glDeleteTextures(1, &s_overlay_pair[i]);
				s_overlay_pair[i] = 0;
			}
		}
	} else {
		s_overlay_pair[0] = s_overlay_pair[1] = 0;
	}
	for (uint32_t h = 1; h <= RAVE_MAX_CONTEXTS; h++) {
		RaveDrawPrivate *ctx = RaveGetContext(h);
		if (ctx && ctx->renderer) {
			ctx->renderer->color_tex = 0;
		}
	}
	s_last_submitted_tex = 0;
	s_ow = s_oh = 0;
}

static GLuint acquire_overlay(uint32_t w, uint32_t h)
{
	if ((s_overlay_pair[0] || s_overlay_pair[1]) && (s_ow != w || s_oh != h)) {
		release_overlay();
	}
	if (!s_overlay_pair[0] || !s_overlay_pair[1]) {
		GLuint a = create_bgra_texture_2d(w, h, GL_CLAMP_TO_EDGE, NULL);
		GLuint b = create_bgra_texture_2d(w, h, GL_CLAMP_TO_EDGE, NULL);
		if (!a || !b) {
			if (a) {
				glDeleteTextures(1, &a);
			}
			if (b) {
				glDeleteTextures(1, &b);
			}
			return 0;
		}
		s_overlay_pair[0] = a;
		s_overlay_pair[1] = b;
		s_ow = w;
		s_oh = h;
	}
	return current_overlay_tex();
}

static void RaveCreateOverlay(int32_t left, int32_t top, int32_t width, int32_t height)
{
	set_compositor_destination_rect(left, top, width, height);
	if (width > 0 && height > 0) {
		acquire_overlay((uint32_t)width, (uint32_t)height);
	}
	if (current_overlay_tex()) {
		(void)dmc_set_active_owner(kDMCOwnerRAVE);
	}
}

void rave_release_overlay_for_detach(void)
{
	flush_draw_batch();
	release_overlay();
}

void RaveInitRendererResources(RaveDrawPrivate *priv)
{
	if (!priv) {
		return;
	}
	if (priv->renderer) {
		RaveReleaseRendererResources(priv);
	}
	RaveRendererState *rs = new RaveRendererState();
	priv->renderer = rs;
	if (priv->width > 0 && priv->height > 0) {
		RaveCreateOverlay(priv->left, priv->top, priv->width, priv->height);
	}
	RAVE_LOG("RaveInitRendererResources ok %dx%d", priv->width, priv->height);
}

void RaveReleaseRendererResources(RaveDrawPrivate *priv, bool for_reboot)
{
	if (!priv || !priv->renderer) {
		return;
	}
	if (for_reboot) {
		discard_draw_batch();
	} else {
		flush_draw_batch();
	}
	RaveRendererState *rs = priv->renderer;
	if (s_active_render_pass == rs) {
		s_active_render_pass = NULL;
	}
	if (s_draw_state_owner == rs) {
		s_draw_state_owner = NULL;
	}
	if (GfxSharedDevice()) {
		GfxGLExt &ext = gfx_gl_ext();
		if (ext.fbo) {
			if (rs->fbo) {
				ext.DeleteFramebuffers(1, &rs->fbo);
			}
			if (rs->depth_rb) {
				ext.DeleteRenderbuffers(1, &rs->depth_rb);
			}
		}
	}
	if (!for_reboot && RAMBaseHost) {
		const uint32_t macs[] = {
			rs->draw_cpu_mac, rs->ati_back_buffer_mac,
			rs->notice_device_mac, rs->notice_dirty_rect_mac
		};
		for (uint32_t mac : macs) {
			if (mac) {
				Mac_sysfree(mac);
			}
		}
	}
	delete rs;
	priv->renderer = NULL;
}

void RaveResetRendererForReboot(void)
{
	discard_draw_batch();
	s_active_render_pass = NULL;
	s_draw_state_owner = NULL;
	rave_release_overlay_for_detach();
	s_write = 0;
	s_dst_l = s_dst_t = s_dst_w = s_dst_h = 0;
}

static void setup_rave_fbo_state(RaveRendererState *rs, uint32_t w, uint32_t h)
{
	glViewport(0, 0, (GLsizei)w, (GLsizei)h);
	glMatrixMode(GL_PROJECTION);
	glLoadIdentity();
	// RAVE screen space (top-left origin, Y down); near=0/far=-1 maps z in [0,1] to GL [-1,1].
	glOrtho(0.0, (GLdouble)w, (GLdouble)h, 0.0, 0.0, -1.0);
	glMatrixMode(GL_MODELVIEW);
	glLoadIdentity();
	invalidate_draw_state(rs);
}

static void unbind_fbo(void)
{
	if (!GfxSharedDevice()) {
		return;
	}
	GfxGLExt &ext = gfx_gl_ext();
	if (ext.fbo) {
		ext.BindFramebuffer(GL_FRAMEBUFFER, 0);
		glDrawBuffer(GL_BACK);
		glReadBuffer(GL_BACK);
	}
}

static bool attach_overlay_fbo(RaveRendererState *rs, GLuint tex)
{
	GfxGLExt &ext = gfx_gl_ext();
	ext.BindFramebuffer(GL_FRAMEBUFFER, rs->fbo);
	ext.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
	glDrawBuffer(GL_COLOR_ATTACHMENT0);
	glReadBuffer(GL_COLOR_ATTACHMENT0);
	return ext.CheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
}

static bool bind_overlay_fbo(RaveRendererState *rs, uint32_t w, uint32_t h)
{
	assert(rs != NULL);
	if (!GfxSharedDevice()) {
		return false;
	}
	GfxGLExt &ext = gfx_gl_ext();
	if (!ext.fbo) {
		RAVE_LOG("No FBO support on this GL context");
		return false;
	}
	GLuint tex = acquire_overlay(w, h);
	if (!tex) {
		return false;
	}
	const bool depth_storage_changed = rs->depth_rb == 0 || rs->w != w || rs->h != h;
	rs->color_tex = tex;
	rs->w = w;
	rs->h = h;

	if (!rs->fbo) {
		ext.GenFramebuffers(1, &rs->fbo);
		ext.GenRenderbuffers(1, &rs->depth_rb);
	}
	ext.BindFramebuffer(GL_FRAMEBUFFER, rs->fbo);
	if (depth_storage_changed) {
		ext.BindRenderbuffer(GL_RENDERBUFFER, rs->depth_rb);
		ext.RenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, (GLsizei)w, (GLsizei)h);
		ext.FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT,
									GL_RENDERBUFFER, rs->depth_rb);
	}
	if (!attach_overlay_fbo(rs, tex)) {
		RAVE_LOG("FBO incomplete");
		unbind_fbo();
		if (rs->fbo) {
			ext.DeleteFramebuffers(1, &rs->fbo);
			rs->fbo = 0;
		}
		if (rs->depth_rb) {
			ext.DeleteRenderbuffers(1, &rs->depth_rb);
			rs->depth_rb = 0;
		}
		return false;
	}
	setup_rave_fbo_state(rs, w, h);
	return true;
}

static bool restore_overlay_fbo(RaveRendererState *rs)
{
	assert(rs != NULL);
	if (!rs->fbo || !rs->color_tex || !GfxSharedDevice() || !gfx_gl_ext().fbo) {
		return false;
	}
	if (!attach_overlay_fbo(rs, rs->color_tex)) {
		return false;
	}
	setup_rave_fbo_state(rs, rs->w, rs->h);
	return true;
}

static uint32_t notice_pixel_type(const RaveDrawPrivate *priv)
{
	// Resolved at context creation (clients like MechWarrior 2 pass stack TQADevice).
	if (priv && (priv->noticePixelType == kQAPixel_RGB16 ||
				 priv->noticePixelType == kQAPixel_RGB32)) {
		return priv->noticePixelType;
	}
	const DMCModeSnapshot *snap = dmc_current_snapshot();
	return snap && snap->depth == 16 ? kQAPixel_RGB16 : kQAPixel_RGB32;
}

static bool ensure_draw_buffer_cpu(RaveRendererState *rs, uint32_t pixel_type)
{
	if (!rs || !rs->w || !rs->h) {
		return false;
	}
	const uint32_t bytes_per_pixel = (pixel_type == kQAPixel_RGB16) ? 2u : 4u;
	const uint64_t row_bytes64 = (uint64_t)rs->w * bytes_per_pixel;
	const uint64_t size64 = row_bytes64 * rs->h;
	if (size64 > UINT32_MAX) {
		return false;
	}
	const uint32_t size = (uint32_t)size64;
	if (!rs->draw_cpu_mac || size > rs->draw_cpu_cap) {
		// Reallocate when demand outgrows capacity (resolution switch / resize).
		const uint64_t capacity64 = (uint64_t)rs->w * rs->h * 4u;
		if (capacity64 > UINT32_MAX ||
			!RaveReallocGuestBuffer(&rs->draw_cpu_mac, NULL,
									&rs->draw_cpu_cap, (uint32_t)capacity64)) {
			return false;
		}
	}
	rs->draw_cpu_size = size;
	rs->draw_cpu_row_bytes = (uint32_t)row_bytes64;
	rs->draw_cpu_pixel_type = pixel_type;
	return true;
}

static inline uint16_t rgb_to_rgb555(uint8_t r, uint8_t g, uint8_t b)
{
	return (uint16_t)(((r >> 3) << 10) | ((g >> 3) << 5) | (b >> 3));
}

static void convert_bgra_row_to_be_rgb555(const uint8_t *src, uint8_t *dst, uint32_t count)
{
	for (uint32_t x = 0; x < count; x++) {
		const uint16_t v = rgb_to_rgb555(src[2], src[1], src[0]);
		dst[0] = (uint8_t)(v >> 8);
		dst[1] = (uint8_t)v;
		src += 4;
		dst += 2;
	}
}

static bool read_clamped_mac_rect(uint32_t rect_addr, uint32_t max_w, uint32_t max_h,
								  int32_t &left, int32_t &right, int32_t &top, int32_t &bottom)
{
	left = 0;
	right = (int32_t)max_w;
	top = 0;
	bottom = (int32_t)max_h;
	if (rect_addr) {
		if (!RaveGuestRangeValid(rect_addr, 16u)) {
			return false;
		}
		left = (int32_t)ReadMacInt32(rect_addr + 0u);
		right = (int32_t)ReadMacInt32(rect_addr + 4u);
		top = (int32_t)ReadMacInt32(rect_addr + 8u);
		bottom = (int32_t)ReadMacInt32(rect_addr + 12u);
	}
	left = std::max<int32_t>(0, std::min<int32_t>(left, (int32_t)max_w));
	right = std::max<int32_t>(0, std::min<int32_t>(right, (int32_t)max_w));
	top = std::max<int32_t>(0, std::min<int32_t>(top, (int32_t)max_h));
	bottom = std::max<int32_t>(0, std::min<int32_t>(bottom, (int32_t)max_h));
	return right > left && bottom > top;
}

static void write_memory_device_struct(uint32_t addr, uint32_t row_bytes,
									   uint32_t pixel_type, uint32_t w,
									   uint32_t h, uint32_t base_mac)
{
	WriteMacInt32(addr + kRaveDeviceOff_Type,            kRaveDeviceTypeMemory);
	WriteMacInt32(addr + kRaveDeviceOff_MemoryRowBytes,  row_bytes);
	WriteMacInt32(addr + kRaveDeviceOff_MemoryPixelType, pixel_type);
	WriteMacInt32(addr + kRaveDeviceOff_MemoryWidth,     w);
	WriteMacInt32(addr + kRaveDeviceOff_MemoryHeight,    h);
	WriteMacInt32(addr + kRaveDeviceOff_MemoryBaseAddr,  base_mac);
}

static bool readback_fbo_bgra(RaveRendererState *rs)
{
	GfxGLExt &ext = gfx_gl_ext();
	if (!ext.fbo || !rs->fbo || !GfxSharedDevice()) {
		return false;
	}
	const uint32_t w = rs->w, h = rs->h;
	rs->readback_bgra.resize((size_t)w * h * 4u);
	ext.BindFramebuffer(GL_FRAMEBUFFER, rs->fbo);
	glReadBuffer(GL_COLOR_ATTACHMENT0);
	GLint old_pack = 4;
	glGetIntegerv(GL_PACK_ALIGNMENT, &old_pack);
	gfx_gl_drain_errors();
	glPixelStorei(GL_PACK_ALIGNMENT, 1);
	glReadPixels(0, 0, (GLsizei)w, (GLsizei)h,
				 GL_BGRA, GL_UNSIGNED_BYTE, rs->readback_bgra.data());
	glPixelStorei(GL_PACK_ALIGNMENT, old_pack);
	return glGetError() == GL_NO_ERROR;
}

// Reverse 4-byte pixel order (BGRA <-> big-endian ARGB32).
static void swap_bgra_argb_row(const uint8_t *src, uint8_t *dst, uint32_t count,
							   bool force_opaque_alpha = false)
{
	for (uint32_t x = 0; x < count; x++) {
		dst[x * 4u + 0u] = src[x * 4u + 3u];
		dst[x * 4u + 1u] = src[x * 4u + 2u];
		dst[x * 4u + 2u] = src[x * 4u + 1u];
		dst[x * 4u + 3u] = force_opaque_alpha ? 0xffu : src[x * 4u + 0u];
	}
}

// GL render targets are bottom-up. RAVE's CPU image-buffer contract is a
// top-down big-endian RGB16 or RGB32 byte stream matching the display.
static bool copy_overlay_to_guest(const RaveDrawPrivate *priv,
								  RaveRendererState *rs)
{
	const uint32_t pixel_type = notice_pixel_type(priv);
	if (!ensure_draw_buffer_cpu(rs, pixel_type) || !readback_fbo_bgra(rs)) {
		return false;
	}
	const uint32_t w = rs->w, h = rs->h;
	uint8_t *guest = Mac2HostAddr(rs->draw_cpu_mac);
	if (!guest) {
		return false;
	}
	for (uint32_t guest_y = 0; guest_y < h; guest_y++) {
		const uint8_t *src = rs->readback_bgra.data() +
							 (size_t)(h - 1u - guest_y) * w * 4u;
		uint8_t *dst = guest + (size_t)guest_y * rs->draw_cpu_row_bytes;
		if (pixel_type == kQAPixel_RGB16) {
			convert_bgra_row_to_be_rgb555(src, dst, w);
		} else {
			swap_bgra_argb_row(src, dst, w);
		}
	}
	return true;
}

static bool upload_guest_to_overlay(RaveRendererState *rs, uint32_t rect_addr)
{
	if (!rs || !rs->color_tex || !rs->draw_cpu_mac || !GfxSharedDevice()) {
		return false;
	}
	int32_t left = 0, right = 0, top = 0, bottom = 0;
	if (!read_clamped_mac_rect(rect_addr, rs->w, rs->h, left, right, top, bottom)) {
		return restore_overlay_fbo(rs);
	}

	const uint32_t upload_w = (uint32_t)(right - left);
	const uint32_t upload_h = (uint32_t)(bottom - top);
	const uint32_t pixel_type = rs->draw_cpu_pixel_type;
	const uint32_t bytes_per_pixel = (pixel_type == kQAPixel_RGB16) ? 2u : 4u;
	if ((uint64_t)right * bytes_per_pixel > rs->draw_cpu_row_bytes ||
		(uint64_t)bottom * rs->draw_cpu_row_bytes > rs->draw_cpu_size) {
		return false;
	}
	rs->upload_bgra.resize((size_t)upload_w * upload_h * 4u);
	const uint8_t *guest = Mac2HostAddr(rs->draw_cpu_mac);
	if (!guest) {
		return false;
	}
	for (uint32_t gl_row = 0; gl_row < upload_h; gl_row++) {
		const uint32_t guest_y = (uint32_t)bottom - 1u - gl_row;
		const uint8_t *src = guest + (size_t)guest_y * rs->draw_cpu_row_bytes +
							 (size_t)(uint32_t)left * bytes_per_pixel;
		uint8_t *dst = rs->upload_bgra.data() + (size_t)gl_row * upload_w * 4u;
		if (pixel_type == kQAPixel_RGB16) {
			uint32_t *dst32 = reinterpret_cast<uint32_t *>(dst);
			for (uint32_t x = 0; x < upload_w; x++) {
				const uint16_t v = (uint16_t)(((uint16_t)src[x * 2u] << 8) | src[x * 2u + 1u]);
				const uint8_t r5 = (v >> 10) & 0x1fu, g5 = (v >> 5) & 0x1fu, b5 = v & 0x1fu;
				dst32[x] = RavePackBGRA32((r5 << 3) | (r5 >> 2), (g5 << 3) | (g5 >> 2),
										  (b5 << 3) | (b5 >> 2), 0xffu);
			}
		} else {
			swap_bgra_argb_row(src, dst, upload_w, true);
		}
	}

	unbind_fbo();
	glBindTexture(GL_TEXTURE_2D, rs->color_tex);
	GLint old_unpack = 4;
	glGetIntegerv(GL_UNPACK_ALIGNMENT, &old_unpack);
	gfx_gl_drain_errors();
	glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
	glTexSubImage2D(GL_TEXTURE_2D, 0, left, (GLint)rs->h - bottom,
					(GLsizei)upload_w, (GLsizei)upload_h,
					GL_BGRA, GL_UNSIGNED_BYTE, rs->upload_bgra.data());
	glPixelStorei(GL_UNPACK_ALIGNMENT, old_unpack);
	const bool uploaded = glGetError() == GL_NO_ERROR;
	return restore_overlay_fbo(rs) && uploaded;
}

static void fire_notice_method(RaveDrawPrivate *priv, uint32_t selector)
{
	if (!priv || !priv->renderer || selector >= RAVE_NUM_NOTICE_METHODS) {
		return;
	}
	const uint32_t callback = priv->noticeMethods[selector].callback;
	if (!callback) {
		return;
	}
	RaveRendererState *rs = priv->renderer;
	const uint32_t refcon = priv->noticeMethods[selector].refCon;
	if (selector == kRaveNotice_ImageBufferInitialize ||
		selector == kRaveNotice_ImageBuffer2DComposite) {
		if (!copy_overlay_to_guest(priv, rs)) {
			return;
		}
		if (!rs->notice_device_mac) {
			rs->notice_device_mac = Mac_sysalloc(24);
		}
		if (!rs->notice_dirty_rect_mac) {
			rs->notice_dirty_rect_mac = Mac_sysalloc(16);
		}
		// The guest notice callback writes directly into draw_cpu_mac (handed
		// to it via the device block). A null/invalid pointer is what produces
		// the vm_write_memory_4 access violation, so refuse to deliver rather
		// than hand the guest a bad address.
		if (!rs->notice_device_mac || !rs->notice_dirty_rect_mac ||
			!rs->draw_cpu_mac || !Mac2HostAddr(rs->draw_cpu_mac)) {
			return;
		}
		write_memory_device_struct(rs->notice_device_mac, rs->draw_cpu_row_bytes,
								   rs->draw_cpu_pixel_type, rs->w, rs->h,
								   rs->draw_cpu_mac);
		WriteMacInt32(rs->notice_dirty_rect_mac + 0u, 0);
		WriteMacInt32(rs->notice_dirty_rect_mac + 4u, rs->w);
		WriteMacInt32(rs->notice_dirty_rect_mac + 8u, 0);
		WriteMacInt32(rs->notice_dirty_rect_mac + 12u, rs->h);

		const uint32_t draw_ctx_addr = priv->drawContextAddr;
		rs->pass_active = false;
		unbind_fbo();
		call_macos4(callback, draw_ctx_addr, rs->notice_device_mac,
					rs->notice_dirty_rect_mac, refcon);
		RaveDrawPrivate *live = RaveGetContextFromDrawAddr(draw_ctx_addr);
		if (!live || live->renderer != rs) {
			return;
		}
		const bool uploaded = upload_guest_to_overlay(
			rs, rs->notice_dirty_rect_mac);
		const bool restored = uploaded || restore_overlay_fbo(rs);
		rs->pass_active = restored;
		if (!restored) {
			if (s_active_render_pass == rs) {
				s_active_render_pass = NULL;
			}
			GfxCompositorFlushDeferredPresent();
		}
	} else {
		call_macos2(callback, priv->drawContextAddr, refcon);
	}
}

// ---- GL state from RAVE tags ----

// RAVE carries GL blend-factor enums verbatim (0, 1, 0x0300..0x0307).
static GLenum rave_gl_blend_factor(uint32_t f)
{
	if (f == 0 || f == 1 || (f >= 0x0300 && f <= 0x0307)) {
		return (GLenum)f;
	}
	return GL_SRC_ALPHA;
}

static void apply_blend(RaveDrawPrivate *priv)
{
	assert(priv != NULL);
	const bool gl_blend = (int)priv->state[kQATag_Blend].i == 2;
	const GLenum src = gl_blend ? rave_gl_blend_factor(priv->state[kQATagGL_BlendSrc].i) : GL_SRC_ALPHA;
	const GLenum dst = gl_blend ? rave_gl_blend_factor(priv->state[kQATagGL_BlendDst].i) : GL_ONE_MINUS_SRC_ALPHA;
	GfxGLExt &ext = gfx_gl_ext();
	glEnable(GL_BLEND);
	if (ext.BlendFuncSeparate) {
		ext.BlendFuncSeparate(src, dst, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
	} else {
		glBlendFunc(src, dst);
	}
}

static void apply_depth(RaveDrawPrivate *priv)
{
	assert(priv != NULL);
	if ((priv->flags & kQAContext_NoZBuffer) != 0) {
		glDisable(GL_DEPTH_TEST);
		glDepthMask(GL_FALSE);
		return;
	}
	int zfunc = (int)priv->state[kQATag_ZFunction].i;
	bool zwrite = zfunc != 0 && RaveDrawDepthWriteEnabledForBlendFactors(
		priv->state[kQATag_ZBufferMask].i,
		priv->ati_state[kRaveATIDepthWriteEnableIndex].i,
		(int)priv->state[kQATag_Blend].i, priv->state[kQATagGL_BlendSrc].i, priv->state[kQATagGL_BlendDst].i);
	glEnable(GL_DEPTH_TEST);
	static const GLenum zmap[] = {
		GL_ALWAYS, GL_LESS, GL_EQUAL, GL_LEQUAL, GL_GREATER,
		GL_NOTEQUAL, GL_GEQUAL, GL_ALWAYS, GL_NEVER
	};
	if (zfunc >= 0 && zfunc < 9) {
		glDepthFunc(zmap[zfunc]);
	} else {
		glDepthFunc(GL_LEQUAL);
	}
	glDepthMask(zwrite ? GL_TRUE : GL_FALSE);
}

static void apply_alpha_test(RaveDrawPrivate *priv)
{
	assert(priv != NULL);
	int func = (int)priv->state[kQATag_AlphaTestFunc].i;
	float ref = priv->state[kQATag_AlphaTestRef].f;
	if (func == 0 || func == 7) {
		glDisable(GL_ALPHA_TEST);
		return;
	}
	glEnable(GL_ALPHA_TEST);
	static const GLenum amap[] = {
		GL_ALWAYS, GL_LESS, GL_EQUAL, GL_LEQUAL, GL_GREATER,
		GL_NOTEQUAL, GL_GEQUAL, GL_ALWAYS
	};
	if (func >= 0 && func < 8) {
		glAlphaFunc(amap[func], ref);
	}
}

static void configure_bound_texture(RaveDrawPrivate *priv,
									const RaveResourceEntry *entry)
{
	assert(priv != NULL);
	assert(entry != NULL);
	const int standardFilter = (int)priv->state[kQATag_TextureFilter].i;
	const bool glSamplerOverride = priv->state[kQATagGL_TextureWrapU].i != 0 ||
								   priv->state[kQATagGL_TextureWrapV].i != 0 ||
								   priv->state[kQATagGL_TextureMagFilter].i != 0 ||
								   priv->state[kQATagGL_TextureMinFilter].i != 0;
	GLenum mag = glSamplerOverride
		? (priv->state[kQATagGL_TextureMagFilter].i == 1 ? GL_LINEAR : GL_NEAREST)
		: (standardFilter >= 1 ? GL_LINEAR : GL_NEAREST);
	GLenum minf;
	if (glSamplerOverride) {
		minf = priv->state[kQATagGL_TextureMinFilter].i == 1 ? GL_LINEAR : GL_NEAREST;
	} else if (standardFilter >= 2) {
		// Mip minification on a 1-level texture makes it incomplete (black in GL).
		minf = entry->mip_levels > 1 ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR;
	} else if (standardFilter == 1) {
		minf = entry->mip_levels > 1 ? GL_LINEAR_MIPMAP_NEAREST : GL_LINEAR;
	} else {
		minf = GL_NEAREST;
	}
	const bool shrink = (priv->state[kQATag_TextureOp].i & kQATextureOp_Shrink) != 0;
	const uint32_t wrapU = priv->state[kQATagGL_TextureWrapU].i;
	const uint32_t wrapV = priv->state[kQATagGL_TextureWrapV].i;
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, mag);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, minf);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S,
		(shrink || wrapU == 1) ? GL_CLAMP_TO_EDGE : GL_REPEAT);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T,
		(shrink || wrapV == 1) ? GL_CLAMP_TO_EDGE : GL_REPEAT);
	// RAVE centers MipmapBias at 0.5.
	glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_LOD_BIAS,
					priv->state[kQATag_MipmapBias].f - 0.5f);
}

static RaveResourceEntry *resolve_gpu_texture_entry(uint32_t mac_addr)
{
	if (!mac_addr) {
		return NULL;
	}
	RaveResourceEntry *entry = RaveResourceGet(RaveResourceFindByAddr(mac_addr));
	if (!entry) {
		return NULL;
	}
	if (!entry->gpu_texture && (entry->cpu_pixel_mac_addr != 0 || entry->pixmap_mac_addr != 0)) {
		RaveRealizeDeferredTexture(entry);
	}
	return entry->gpu_texture ? entry : NULL;
}

static GLuint bind_texture_unit(RaveDrawPrivate *priv, uint32_t tex_mac, int unit)
{
	assert(priv != NULL);
	assert(priv->renderer != NULL);
	GfxGLExt &ext = gfx_gl_ext();
	if (ext.multitex) {
		ext.ActiveTexture(GL_TEXTURE0 + unit);
	}
	RaveResourceEntry *entry = resolve_gpu_texture_entry(tex_mac);
	if (!entry) {
		glDisable(GL_TEXTURE_2D);
		return 0;
	}
	GLuint tex = (GLuint)(uintptr_t)entry->gpu_texture;
	glEnable(GL_TEXTURE_2D);
	glBindTexture(GL_TEXTURE_2D, tex);
	configure_bound_texture(priv, entry);
	if (unit != 0) {
		glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_LOD_BIAS,
						priv->state[kQATag_MultiTextureMipmapBias].f - 0.5f);
	}
	return tex;
}

static GLuint bind_current_texture(RaveDrawPrivate *priv)
{
	GLuint tex = bind_texture_unit(priv, priv->state[kQATag_Texture].i, 0);
	if (!tex) {
		return 0;
	}
	int top = (int)priv->state[kQATag_TextureOp].i;
	if (top & kQATextureOp_Blend) {
		GLfloat env[4] = { priv->state[kQATagGL_TextureBlendRed].f, priv->state[kQATagGL_TextureBlendGreen].f,
			priv->state[kQATagGL_TextureBlendBlue].f, priv->state[kQATagGL_TextureBlendAlpha].f };
		glTexEnvfv(GL_TEXTURE_ENV, GL_TEXTURE_ENV_COLOR, env);
		glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_BLEND);
	} else if (top & kQATextureOp_Decal) {
		glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_DECAL);
	} else {
		glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
	}
	return tex;
}

// ---- Vertices (defined before z-sort / emit helpers) ----

static bool accept_draw(RaveDrawPrivate *priv)
{
	return priv && priv->renderer && priv->renderer->pass_active &&
		   s_active_render_pass == priv->renderer;
}


static HostV read_gouraud_v(uint32 addr)
{
	HostV v = {};
	v.x = ReadMacFloat(addr + 0);
	v.y = ReadMacFloat(addr + 4);
	v.z = ReadMacFloat(addr + 8);
	v.invW = ReadMacFloat(addr + 12);
	v.r = ReadMacFloat(addr + 16);
	v.g = ReadMacFloat(addr + 20);
	v.b = ReadMacFloat(addr + 24);
	v.a = ReadMacFloat(addr + 28);
	v.u_ow = v.v_ow = 0.f;
	v.kd_r = v.kd_g = v.kd_b = 1.f;
	v.ks_r = v.ks_g = v.ks_b = 0.f;
	v.invW2 = v.invW;
	return v;
}

static inline float flip_v_over_w(float invW, float vOverW)
{
	return (invW > 1e-8f) ? (invW - vOverW) : (1.0f - vOverW);
}

static HostV read_texture_v(uint32 addr)
{
	HostV v = read_gouraud_v(addr);
	float uOverW = ReadMacFloat(addr + 32);
	float vOverW = ReadMacFloat(addr + 36);
	// Keep overW form for GL TexCoord4 perspective divide; flip V (row 0 at top).
	v.u_ow = uOverW;
	v.v_ow = flip_v_over_w(v.invW, vOverW);
	v.kd_r = ReadMacFloat(addr + 40);
	v.kd_g = ReadMacFloat(addr + 44);
	v.kd_b = ReadMacFloat(addr + 48);
	v.ks_r = ReadMacFloat(addr + 52);
	v.ks_g = ReadMacFloat(addr + 56);
	v.ks_b = ReadMacFloat(addr + 60);
	return v;
}

static void apply_color_mask(const RaveDrawPrivate *priv)
{
	// RAVE channel bits are R,G,B,A in bits 0..3.
	uint32_t channelMask = priv->state[kQATag_ChannelMask].i & 0xfu;
	if (channelMask == 0) {
		channelMask = 0xfu;
	}
	glColorMask((channelMask & 1u) ? GL_TRUE : GL_FALSE,
				(channelMask & 2u) ? GL_TRUE : GL_FALSE,
				(channelMask & 4u) ? GL_TRUE : GL_FALSE,
				(channelMask & 8u) ? GL_TRUE : GL_FALSE);
}

static void apply_fog(RaveDrawPrivate *priv)
{
	assert(priv != NULL);
	RaveRendererState *rs = priv->renderer;
	assert(rs != NULL);
	// Standard RAVE fog tags (mode=0 means off; 1=Alpha, 2=Linear, 3=Exp, 4=Exp2).
	// Remaps QD3D's Exp2-with-plane-params to Linear (Bugdom etc.).
	//
	// The ATI RAVE fog extension (Myth II) sets priv->ati_fog_active and its
	// own fog tag block instead of the standard RAVE fog tags.
	int fogMode = 0;
	float fstart = 0.f;
	float fend = 0.f;
	float fdens = 0.f;
	GLfloat col[4] = {0.f, 0.f, 0.f, 0.f};
	if (priv->ati_fog_active) {
		static const int kATIFogMap[5] = { 0, 3, 4, 1, 2 }; // Disable, Exp, Exp2, Alpha, Linear
		uint32_t atiMode = priv->ati_state[kRaveATIFogModeIndex].i;
		fogMode = atiMode < 5 ? kATIFogMap[atiMode] : 0;
		col[0] = priv->ati_state[kRaveATIFogColorRIndex].f;
		col[1] = priv->ati_state[kRaveATIFogColorGIndex].f;
		col[2] = priv->ati_state[kRaveATIFogColorBIndex].f;
		col[3] = priv->ati_state[kRaveATIFogColorAIndex].f;
		fdens  = priv->ati_state[kRaveATIFogDensityIndex].f;
		fstart = priv->ati_state[kRaveATIFogStartIndex].f;
		fend   = priv->ati_state[kRaveATIFogEndIndex].f;
	} else {
		fogMode = (int)priv->state[kQATag_FogMode].i;
		col[0] = priv->state[kQATag_FogColor_r].f;
		col[1] = priv->state[kQATag_FogColor_g].f;
		col[2] = priv->state[kQATag_FogColor_b].f;
		col[3] = priv->state[kQATag_FogColor_a].f;
		fstart = priv->state[kQATag_FogStart].f;
		fend   = priv->state[kQATag_FogEnd].f;
		fdens  = priv->state[kQATag_FogDensity].f;
		if (fogMode == 4 && fstart >= 0.f && fstart < fend && fdens > fend) {
			// QD3D linear fog mislabeled as Exp2 - treat as linear
			fogMode = 2;
		}
	}
	if (fogMode <= 0 || fogMode > 4) {
		rs->fog_mode = 0;
		glDisable(GL_FOG);
		return;
	}
	rs->fog_mode = fogMode;
	rs->fog_max_depth = priv->state[kQATag_FogMaxDepth].f != 0.f ? priv->state[kQATag_FogMaxDepth].f : 1.f;
	glEnable(GL_FOG);
	GLenum glMode = (fogMode == 3) ? GL_EXP
	              : (fogMode == 4) ? GL_EXP2
	              : GL_LINEAR;
	glFogi(GL_FOG_MODE, (GLint)glMode);
	glFogfv(GL_FOG_COLOR, col);
	glFogf(GL_FOG_START, fogMode == 1 ? 0.f : fstart);
	glFogf(GL_FOG_END, fogMode == 1 ? 1.f : (fend > 0.f ? fend : 1.f));
	if (glMode == GL_EXP || glMode == GL_EXP2) {
		glFogf(GL_FOG_DENSITY, fdens > 0.f ? fdens : 0.1f);
	}
	if (gfx_gl_ext().FogCoordf) {
		glFogi(GL_FOG_COORDINATE_SOURCE, GL_FOG_COORDINATE);
	}
}

static inline bool multitexture_layer_enabled(const RaveDrawPrivate *priv)
{
	const uint32_t enabled = priv->state[kQATag_MultiTextureEnable].i;
	const uint32_t current = priv->state[kQATag_MultiTextureCurrent].i;
	return enabled == 0 || (current < 32 && (enabled & (1u << current)) != 0);
}

static RaveDrawStateKey make_draw_state_key(const RaveDrawPrivate *priv, bool textured)
{
	RaveDrawStateKey k;
	k.textured = textured;
	k.multi = textured && priv->multiTextureActive &&
			  priv->multiTextureHandle != 0 &&
			  priv->state[kQATag_MultiTexture].i != 0 &&
			  multitexture_layer_enabled(priv) &&
			  gfx_gl_ext().multitex;
	k.texture = textured ? priv->state[kQATag_Texture].i : 0;
	k.multi_handle = k.multi ? priv->multiTextureHandle : 0;
	k.multi_op = k.multi ? priv->multiTextureOp : 0;
	if (k.multi && k.multi_op == 3) {
		std::memcpy(&k.multi_factor_bits, &priv->multiTextureFactor, sizeof(uint32_t));
	}
	return k;
}

static void apply_draw_state(RaveDrawPrivate *priv, bool textured)
{
	assert(priv != NULL);
	assert(priv->renderer != NULL);
	RaveRendererState *rs = priv->renderer;
	const RaveDrawStateKey key = make_draw_state_key(priv, textured);
	if (s_draw_state_owner == rs && rs->draw_state_valid &&
		rs->draw_state_key == key && priv->dirty_flags == 0) {
		return;
	}
	const bool multi = key.multi;
	apply_blend(priv);
	apply_depth(priv);
	apply_alpha_test(priv);
	apply_fog(priv);
	apply_color_mask(priv);

	// GL scissor tags use top-left RAVE coordinates.
	int32_t sx0 = (int32_t)priv->state[kQATagGL_ScissorXMin].i;
	int32_t sy0 = (int32_t)priv->state[kQATagGL_ScissorYMin].i;
	int32_t sx1 = (int32_t)priv->state[kQATagGL_ScissorXMax].i;
	int32_t sy1 = (int32_t)priv->state[kQATagGL_ScissorYMax].i;
	sx0 = std::max<int32_t>(0, std::min<int32_t>(sx0, priv->width));
	sx1 = std::max<int32_t>(0, std::min<int32_t>(sx1, priv->width));
	sy0 = std::max<int32_t>(0, std::min<int32_t>(sy0, priv->height));
	sy1 = std::max<int32_t>(0, std::min<int32_t>(sy1, priv->height));
	if (sx1 > sx0 && sy1 > sy0) {
		glEnable(GL_SCISSOR_TEST);
		glScissor(sx0, priv->height - sy1, sx1 - sx0, sy1 - sy0);
	} else {
		glDisable(GL_SCISSOR_TEST);
	}
	GfxGLExt &ext = gfx_gl_ext();
	if (textured && (priv->state[kQATag_TextureOp].i & kQATextureOp_Highlight) && ext.SecondaryColor3f) {
		glEnable(GL_COLOR_SUM);
	} else {
		glDisable(GL_COLOR_SUM);
	}
	if (textured) {
		bind_current_texture(priv);
		if (multi) {
			bind_texture_unit(priv, priv->multiTextureHandle, 1);
			// multiTextureOp: 0=Add, 1=Modulate, 2=BlendAlpha, 3=Fixed
			int mop = (int)priv->multiTextureOp;
			if (mop == 0) {
				glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_ADD);
			} else if (mop == 2 || mop == 3) {
				if (mop == 3) {
					float f = std::max(0.f, std::min(1.f, priv->multiTextureFactor));
					GLfloat c[4] = { f, f, f, f };
					glTexEnvfv(GL_TEXTURE_ENV, GL_TEXTURE_ENV_COLOR, c);
				}
				glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_COMBINE);
				glTexEnvi(GL_TEXTURE_ENV, GL_COMBINE_RGB, GL_INTERPOLATE);
				glTexEnvi(GL_TEXTURE_ENV, GL_SOURCE0_RGB, GL_TEXTURE);
				glTexEnvi(GL_TEXTURE_ENV, GL_SOURCE1_RGB, GL_PREVIOUS);
				glTexEnvi(GL_TEXTURE_ENV, GL_OPERAND0_RGB, GL_SRC_COLOR);
				glTexEnvi(GL_TEXTURE_ENV, GL_OPERAND1_RGB, GL_SRC_COLOR);
				glTexEnvi(GL_TEXTURE_ENV, GL_SOURCE2_RGB, mop == 3 ? GL_CONSTANT : GL_TEXTURE);
				glTexEnvi(GL_TEXTURE_ENV, GL_OPERAND2_RGB, GL_SRC_ALPHA);
				glTexEnvi(GL_TEXTURE_ENV, GL_COMBINE_ALPHA, GL_REPLACE);
				glTexEnvi(GL_TEXTURE_ENV, GL_SOURCE0_ALPHA, GL_PREVIOUS);
				glTexEnvi(GL_TEXTURE_ENV, GL_OPERAND0_ALPHA, GL_SRC_ALPHA);
			} else {
				glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
			}
			ext.ActiveTexture(GL_TEXTURE0);
		}
	} else {
		glDisable(GL_TEXTURE_2D);
	}
	if (!multi && ext.multitex) {
		ext.ActiveTexture(GL_TEXTURE1);
		glDisable(GL_TEXTURE_2D);
		ext.ActiveTexture(GL_TEXTURE0);
	}
	priv->dirty_flags = 0;
	rs->draw_state_valid = true;
	rs->draw_state_key = key;
	s_draw_state_owner = rs;
}

static void emit_texcoords(const HostV &v)
{
	// glTexCoord4f(s,t,r,q): after perspective divide s' = s/q.
	// Pass (u_ow, v_ow, 0, invW) so s' = u, t' = v.
	float q = (v.invW > 1e-8f) ? v.invW : 1.f;
	float q2 = (v.invW2 > 1e-8f) ? v.invW2 : q;
	GfxGLExt &ext = gfx_gl_ext();
	if (ext.multitex && ext.MultiTexCoord4f) {
		ext.MultiTexCoord4f(GL_TEXTURE0, v.u_ow, v.v_ow, 0.f, q);
		ext.MultiTexCoord4f(GL_TEXTURE1, v.u2_ow, v.v2_ow, 0.f, q2);
	} else if (ext.multitex && ext.MultiTexCoord2f) {
		ext.MultiTexCoord2f(GL_TEXTURE0, v.u_ow / q, v.v_ow / q);
		ext.MultiTexCoord2f(GL_TEXTURE1, v.u2_ow / q2, v.v2_ow / q2);
	} else {
		glTexCoord4f(v.u_ow, v.v_ow, 0.f, q);
	}
}

static void emit_v(const RaveRendererState *rs, const HostV &v, bool textured, int texture_op)
{
	float r = v.r, g = v.g, b = v.b, a = v.a;
	float x = v.x, y = v.y;
	const float vertexAlpha = a;
	if (textured && !(texture_op & (kQATextureOp_Blend | kQATextureOp_Decal))) {
		// GL_MODULATE emulates the RAVE texture operation. TextureOp_None
		// replaces color+alpha (Descent II explosion sprites submit alpha=0),
		// while Modulate multiplies texture alpha by vertex alpha.
		if (texture_op & kQATextureOp_Modulate) {
			r = v.kd_r;
			g = v.kd_g;
			b = v.kd_b;
		} else {
			r = g = b = 1.f;
			if ((texture_op & kQATextureOp_Highlight) == 0) {
				a = 1.f;
			}
		}
	}
	GfxGLExt &ext = gfx_gl_ext();
	if (ext.FogCoordf && rs->fog_mode == 1) {
		a = 1.f;
	}
	glColor4f(r, g, b, a);
	if (ext.FogCoordf && rs->fog_mode != 0) {
		float fogCoord;
		if (rs->fog_mode == 1) {
			// GL linear fog uses (end-c)/(end-start), so c=1-alpha
			// reproduces RAVE FogMode_Alpha's interpolation factor.
			fogCoord = 1.f - vertexAlpha;
		} else {
			fogCoord = v.invW > 1e-8f ? (1.f / v.invW)
										  : (v.z * rs->fog_max_depth);
		}
		ext.FogCoordf(fogCoord);
	}
	if (ext.SecondaryColor3f) {
		if (textured && (texture_op & kQATextureOp_Highlight)) {
			ext.SecondaryColor3f(v.ks_r, v.ks_g, v.ks_b);
		} else {
			ext.SecondaryColor3f(0.f, 0.f, 0.f);
		}
	}
	if (textured) {
		emit_texcoords(v);
	}
	// Expand inclusive far-edge maxima (w-1, h-1) within 1/16 subpixel tolerance.
	const float edge_tolerance = 1.f / 16.f;
	if (rs->w > 1 && std::fabs(x - (float)(rs->w - 1)) <= edge_tolerance) {
		x = (float)rs->w;
	}
	if (rs->h > 1 && std::fabs(y - (float)(rs->h - 1)) <= edge_tolerance) {
		y = (float)rs->h;
	}
	// Clamp submitted RAVE depth into [0,1] so compatibility GL does not
	// otherwise clip legacy negative/oversized values before depth testing.
	glVertex3f(x, y, RaveClampDepth(v.z));
}

// Diablo submits most of a frame as hundreds of tiny fans and strips. The
// compatibility driver is far slower when each becomes its own glBegin/glEnd
// pair, so convert consecutive calls with unchanged RAVE state to one triangle
// batch. State setters only touch priv->state/dirty_flags; any operation that
// changes live GL state flushes this batch first.
static std::vector<HostV> s_draw_batch;
static RaveDrawPrivate *s_draw_batch_owner = NULL;
static RaveDrawStateKey s_draw_batch_key;
static int s_draw_batch_texture_op = 0;

static void discard_draw_batch(void)
{
	std::vector<HostV>().swap(s_draw_batch);
	s_draw_batch_owner = NULL;
}

static void flush_draw_batch(void)
{
	if (s_draw_batch.empty()) {
		return;
	}
	if (!GfxSharedDevice() || !s_draw_batch_owner || !s_draw_batch_owner->renderer) {
		s_draw_batch.clear();
		s_draw_batch_owner = NULL;
		return;
	}
	const RaveRendererState *rs = s_draw_batch_owner->renderer;
	glBegin(GL_TRIANGLES);
	for (size_t bi = 0; bi < s_draw_batch.size(); bi++) {
		emit_v(rs, s_draw_batch[bi], s_draw_batch_key.textured, s_draw_batch_texture_op);
	}
	glEnd();
	s_draw_batch.clear();
	s_draw_batch_owner = NULL;
}

static void queue_draw_triangle(RaveDrawPrivate *priv, bool textured,
								int texture_op, const HostV &a,
								const HostV &b, const HostV &c)
{
	const RaveDrawStateKey key = make_draw_state_key(priv, textured);
	const bool compatible = s_draw_batch_owner == priv &&
		priv->dirty_flags == 0 && s_draw_state_owner == priv->renderer &&
		priv->renderer->draw_state_valid &&
		s_draw_batch_key == key &&
		s_draw_batch_texture_op == texture_op;
	if (!compatible) {
		flush_draw_batch();
		apply_draw_state(priv, textured);
		if (s_draw_batch.capacity() == 0) {
			s_draw_batch.reserve(8192);
		}
		s_draw_batch_owner = priv;
		s_draw_batch_key = key;
		s_draw_batch_texture_op = texture_op;
	}
	s_draw_batch.push_back(a);
	s_draw_batch.push_back(b);
	s_draw_batch.push_back(c);
}

// ---- Z-sorted transparency (kQATag_ZSortedHint = state[kQATag_ZSortedHint]) ----

static inline bool zsort_enabled(const RaveDrawPrivate *priv)
{
	// RAVE kQATag_ZSortedHint enables software Z-sorting when == 1.
	assert(priv != NULL);
	return priv->state[kQATag_ZSortedHint].i == 1;
}

static void buffer_zsort_tri(RaveDrawPrivate *priv, const HostV &a, const HostV &b, const HostV &c, bool textured)
{
	RaveRendererState *rs = priv->renderer;
	if (!rs || rs->zsort_buffer.size() >= RAVE_ZSORT_MAX_TRIANGLES) {
		return;
	}
	ZSortTriangle tri;
	tri.verts[0] = a;
	tri.verts[1] = b;
	tri.verts[2] = c;
	tri.sortKey = (RaveClampDepth(a.z) + RaveClampDepth(b.z) + RaveClampDepth(c.z)) / 3.0f;
	tri.textured = textured;
	for (int k = 0; k < kZSortTagCount; k++) {
		tri.tags[k] = priv->state[kZSortTags[k]].i;
	}
	rs->zsort_buffer.push_back(tri);
}

static bool ZSortTriangleFartherFirst(const ZSortTriangle &x, const ZSortTriangle &y)
{
	return x.sortKey > y.sortKey;
}

static bool zsort_same_state(const ZSortTriangle &a, const ZSortTriangle &b)
{
	return a.textured == b.textured && std::memcmp(a.tags, b.tags, sizeof(a.tags)) == 0;
}

static void flush_zsort_buffer(RaveDrawPrivate *priv)
{
	flush_draw_batch();
	if (!priv || !priv->renderer || priv->renderer->zsort_buffer.empty() || !GfxSharedDevice()) {
		return;
	}

	auto &buf = priv->renderer->zsort_buffer;
	std::sort(buf.begin(), buf.end(), ZSortTriangleFartherFirst);

	uint32_t saved_tags[kZSortTagCount];
	for (int k = 0; k < kZSortTagCount; k++) {
		saved_tags[k] = priv->state[kZSortTags[k]].i;
	}
	bool saved_multi = priv->multiTextureActive;
	priv->multiTextureActive = false;

	size_t i = 0;
	while (i < buf.size()) {
		const ZSortTriangle &head = buf[i];
		for (int k = 0; k < kZSortTagCount; k++) {
			priv->state[kZSortTags[k]].i = head.tags[k];
		}
		const int32_t top = (int32_t)head.tags[1];
		invalidate_draw_state(priv->renderer);
		apply_draw_state(priv, head.textured);
		glDepthMask(GL_FALSE);
		glBegin(GL_TRIANGLES);
		do {
			const ZSortTriangle &tri = buf[i];
			emit_v(priv->renderer, tri.verts[0], head.textured, top);
			emit_v(priv->renderer, tri.verts[1], head.textured, top);
			emit_v(priv->renderer, tri.verts[2], head.textured, top);
			i++;
		} while (i < buf.size() && zsort_same_state(head, buf[i]));
		glEnd();
	}

	for (int k = 0; k < kZSortTagCount; k++) {
		priv->state[kZSortTags[k]].i = saved_tags[k];
	}
	priv->multiTextureActive = saved_multi;
	buf.clear();
	apply_depth(priv);
	invalidate_draw_state(priv->renderer);
}

static bool copy_initial_texture(GLuint source, uint32_t w, uint32_t h)
{
	const GLuint cur = current_overlay_tex();
	if (!source || source == cur) {
		return source == cur;
	}
	glPushAttrib(GL_ENABLE_BIT | GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT |
				 GL_TEXTURE_BIT | GL_VIEWPORT_BIT | GL_SCISSOR_BIT);
	gfx_gl_reset_2d_blit_state();
	glEnable(GL_TEXTURE_2D);
	glBindTexture(GL_TEXTURE_2D, source);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
	glColor4f(1.f, 1.f, 1.f, 1.f);
	gfx_gl_drain_errors();
	glBegin(GL_QUADS);
	// Render-target textures use bottom-left texture coordinates while RAVE's
	// projection uses top-left screen coordinates.
	glTexCoord2f(0.f, 1.f); glVertex3f(0.f, 0.f, 0.f);
	glTexCoord2f(1.f, 1.f); glVertex3f((float)w, 0.f, 0.f);
	glTexCoord2f(1.f, 0.f); glVertex3f((float)w, (float)h, 0.f);
	glTexCoord2f(0.f, 0.f); glVertex3f(0.f, (float)h, 0.f);
	glEnd();
	const GLenum err = glGetError();
	glPopAttrib();
	return err == GL_NO_ERROR;
}

// ---- Render lifecycle ----

static void compute_premultiplied_clear_color(const RaveDrawPrivate *ctx, float out[4])
{
	float ca = std::max(0.0f, std::min(1.0f, ctx->state[kQATag_ColorBG_a].f));
	if (ca == 0.0f) {
		ca = 1.0f;
	}
	out[0] = ctx->state[kQATag_ColorBG_r].f * ca;
	out[1] = ctx->state[kQATag_ColorBG_g].f * ca;
	out[2] = ctx->state[kQATag_ColorBG_b].f * ca;
	out[3] = ca;
}

int32_t NativeRenderStart(uint32_t drawContextAddr, uint32_t, uint32_t initialContextAddr)
{
	RaveDrawPrivate *priv = RaveGetContextFromDrawAddr(drawContextAddr);
	if (!priv || !priv->renderer) {
		return kQAError;
	}
	RaveRendererState *rs = priv->renderer;
	uint32_t w = priv->width > 0 ? (uint32_t)priv->width : s_ow;
	uint32_t h = priv->height > 0 ? (uint32_t)priv->height : s_oh;
	if (!w || !h) {
		return kQAError;
	}
	// Re-evaluate after a DrawSprocket mode transition; context creation can
	// precede the logical display snapshot becoming current.
	set_compositor_destination_rect(priv->left, priv->top,
									priv->width, priv->height);

	// Flush and close any prior active render pass cleanly on nested RenderStart.
	const bool closed_prior_pass = (s_active_render_pass != NULL);
	if (closed_prior_pass) {
		flush_draw_batch();
		s_active_render_pass->pass_active = false;
		s_active_render_pass = NULL;
	}

	// Capture the source before bind_overlay_fbo advances this context to the
	// current write texture. This implements kQAOptional_BufferComposite for
	// initialContext, including the common self-context/double-buffer case.
	GLuint initialTex = 0;
	if (initialContextAddr) {
		RaveDrawPrivate *initial = RaveGetContextFromDrawAddr(initialContextAddr);
		initialTex = (initial && initial->renderer) ? initial->renderer->color_tex : 0;
		if (!initialTex) {
			initialTex = s_last_submitted_tex;
		}
	}
	if (!bind_overlay_fbo(rs, w, h)) {
		if (closed_prior_pass) {
			unbind_fbo();
			GfxCompositorFlushDeferredPresent();
		}
		return kQAError;
	}
	// If bind_overlay_fbo reallocated the overlay pair due to a resize,
	// initialTex was deleted and must not be sampled.
	if (initialTex && initialTex != s_overlay_pair[0] && initialTex != s_overlay_pair[1]) {
		initialTex = 0;
	}
	s_active_render_pass = rs;
	// Clear/load actions must not inherit the previous draw's write mask or
	// scissor rectangle. Draw state is re-applied before every draw call.
	glDisable(GL_SCISSOR_TEST);
	glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
	glDepthMask(GL_TRUE);
	rs->pass_active = true;
	rs->zsort_buffer.clear();

	// RAVE clear state is alpha at tag 1 and RGB at tags 2/3/4 (premultiplied overlay).
	float clear_col[4];
	compute_premultiplied_clear_color(priv, clear_col);
	glClearDepth(1.0);
	bool initialCopied = false;
	if (initialContextAddr && initialTex) {
		initialCopied = copy_initial_texture(initialTex, w, h);
		if (initialCopied) {
			glClear(GL_DEPTH_BUFFER_BIT);
		}
	}
	if (!initialCopied) {
		glClearColor(clear_col[0], clear_col[1], clear_col[2], clear_col[3]);
		glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
	}
	// Fire the image-buffer initializer after clear/load and before first 3D draw.
	fire_notice_method(priv, kRaveNotice_ImageBufferInitialize);
	return kQANoErr;
}

int32_t NativeRenderEnd(uint32_t drawContextAddr, uint32_t)
{
	RaveDrawPrivate *priv = RaveGetContextFromDrawAddr(drawContextAddr);
	if (!priv || !priv->renderer) {
		return kQAError;
	}
	RaveRendererState *rs = priv->renderer;
	if (!rs->pass_active) {
		if (s_active_render_pass == rs) {
			s_active_render_pass = NULL;
		}
		return kQANoErr;
	}
	flush_zsort_buffer(priv);
	// Selector 4 lets titles (e.g. Descent II) composite CPU-side 2D UI.
	fire_notice_method(priv, kRaveNotice_ImageBuffer2DComposite);
	// Re-fetch after guest callback in case the callback deleted the context.
	priv = RaveGetContextFromDrawAddr(drawContextAddr);
	if (!priv || !priv->renderer) {
		if (s_active_render_pass == rs) {
			s_active_render_pass = NULL;
		}
		GfxCompositorFlushDeferredPresent();
		return kQANoErr;
	}
	rs = priv->renderer;
	if (rs->pass_active) {
		glFlush();
		unbind_fbo();
		rs->pass_active = false;
	}
	priv->multiTextureActive = false;
	rs->multitex_staging.clear();

	rs->frame_generation++;

	// CPU-composite mode (ATI GetDrawBuffer): suppress overlay submit while armed
	// so the compositor shows the guest framebuffer (with its 2D UI) without flicker.
	if (rs->cpu_composite_frames > 0) {
		rs->cpu_composite_frames--;
	} else {
		const GLuint tex = current_overlay_tex();
		if (tex != 0 && s_ow != 0 && s_oh != 0) {
			rs->ati_back_buffer_dirty = false;
			(void)dmc_set_active_owner(kDMCOwnerRAVE);
			const DMCModeSnapshot *snap = dmc_current_snapshot();
			const int32_t submitResult = GfxCompositorSubmitOverlay(
				(void *)(uintptr_t)tex, s_ow, s_oh,
				(float)s_dst_l, (float)s_dst_t,
				(float)(s_dst_w > 0 ? s_dst_w : (int32_t)s_ow),
				(float)(s_dst_h > 0 ? s_dst_h : (int32_t)s_oh),
				snap ? snap->generation : 0);
			if (submitResult == kGfxAccelNoErr) {
				s_last_submitted_tex = tex;
				s_write ^= 1;
			}
		}
	}
	if (s_active_render_pass == rs) {
		s_active_render_pass = NULL;
	}
	vbl_source_sync_3d_pacing_for_engine(kGfxFramePacingEngineRAVE);
	GfxCompositorFlushDeferredPresent();
	// Fire render-completion notice last (guest code may delete or reuse ctx).
	// Re-fetch priv since GfxCompositorSubmitOverlay may have invoked guest code.
	priv = RaveGetContextFromDrawAddr(drawContextAddr);
	fire_notice_method(priv, kRaveNotice_RenderCompletion);
	return kQANoErr;
}

int32_t NativeRenderAbort(uint32_t drawContextAddr)
{
	flush_draw_batch();
	RaveDrawPrivate *priv = RaveGetContextFromDrawAddr(drawContextAddr);
	if (!priv || !priv->renderer) {
		return kQAError;
	}
	RaveRendererState *rs = priv->renderer;
	if (rs->pass_active) {
		unbind_fbo();
		rs->pass_active = false;
	}
	if (s_active_render_pass == rs) {
		s_active_render_pass = NULL;
	}
	invalidate_draw_state(rs);
	rs->zsort_buffer.clear();
	priv->multiTextureActive = false;
	rs->multitex_staging.clear();
	GfxCompositorFlushDeferredPresent();
	return kQANoErr;
}

int32_t NativeFlush(uint32_t)
{
	flush_draw_batch();
	if (GfxSharedDevice()) {
		glFlush();
	}
	return kQANoErr;
}

int32_t NativeSync(uint32_t)
{
	flush_draw_batch();
	if (GfxSharedDevice()) {
		glFinish();
	}
	return kQANoErr;
}

// ATI RaveExtFuncs slot 4 (Myth II): returns a 16bpp xRGB1555 guest back buffer
// containing the rendered 3D frame so the title can CPU-draw its 2D UI without
// an unlock call; arms cpu_composite_frames to suppress conflicting overlay submits.
int32_t NativeATIGetDrawBuffer(uint32_t drawContextAddr, uint32_t deviceStructAddr)
{
	RaveDrawPrivate *priv = RaveGetContextFromDrawAddr(drawContextAddr);
	if (!priv || !priv->renderer || !RaveGuestRangeValid(deviceStructAddr, 24u)) {
		return kQAError;
	}
	flush_zsort_buffer(priv);
	RaveRendererState *rs = priv->renderer;

	GfxAccelScreenSurface screen = {};
	if (!GfxCompositorGetScreenSurface(&screen) ||
		screen.mac_base == 0 || screen.host_base == NULL ||
		screen.row_bytes <= 0 || screen.width <= 0 || screen.height <= 0) {
		return kQAError;
	}
	const bool screen16 =
		screen.depth == APPLE_16_BIT && screen.mac_base == screen_base;

	if (!screen16) {
		// Screen is not in a 16bpp mode (callers of this ATI extension do
		// 16-bit pixel math on the buffer). Return the RGB32 CPU draw buffer so
		// the pointer is at least valid guest memory.
		if (!rs->color_tex || !ensure_draw_buffer_cpu(rs, kQAPixel_RGB32)) {
			return kQAError;
		}
		uint32_t cpuMac = rs->draw_cpu_mac;
		if (cpuMac == 0 || Mac2HostAddr(cpuMac) == NULL) {
			return kQAError;
		}
		write_memory_device_struct(deviceStructAddr, rs->w * 4u,
								   kQAPixel_RGB32, rs->w, rs->h, cpuMac);
		RAVE_LOG("ATIGetDrawBuffer: ctx=0x%08x non-16bpp screen, returned RGB32 CPU buffer",
				 drawContextAddr);
		return kQANoErr;
	}

	// Re-arm CPU-composite mode: RenderEnd suppresses overlay submits while
	// this is nonzero so the compositor presents only the framebuffer. 2 covers
	// the RenderEnd that follows before the next GetDrawBuffer re-arms.
	rs->cpu_composite_frames = 2;

	// Vend a private guest back buffer, laid out identically to the screen
	// framebuffer. The guest composes scene + interface here; the visible
	// framebuffer only ever receives completed frames (the present below), so
	// no intermediate erase/redraw state can reach the display.
	const uint64_t backSize64 =
		(uint64_t)(uint32_t)screen.row_bytes * (uint32_t)screen.height;
	if (backSize64 == 0 || backSize64 > (uint64_t)RAMSize) {
		return kQAError;
	}
	const uint32_t backSize = (uint32_t)backSize64;
	const uint32_t prevBackMac = rs->ati_back_buffer_mac;
	if (!RaveReallocGuestBuffer(&rs->ati_back_buffer_mac, &rs->ati_back_buffer_host,
								&rs->ati_back_buffer_size, backSize)) {
		return kQAError;
	}
	if (rs->ati_back_buffer_mac != prevBackMac) {
		rs->ati_back_buffer_dirty = false;
	}

	// Present: everything the guest drew since the previous lock is now a
	// completed frame - copy it to the visible framebuffer in one pass.
	if (rs->ati_back_buffer_dirty && rs->ati_back_buffer_host != NULL) {
		GfxCompositorScreenPublishBegin();
		memcpy(screen.host_base, rs->ati_back_buffer_host, backSize);
		GfxCompositorScreenPublishEnd();
	}

	// Transfer a newly rendered 3D frame into the back buffer, converting
	// BGRA8 -> xRGB1555 big-endian. Skipped when no frame has been rendered
	// since the last copy (e.g. the paused in-game menu relocking every tick)
	// so guest-drawn interface pixels persist in the back buffer.
	const bool newContent = (rs->frame_generation != rs->cpu_composite_copied_gen) ||
							rs->pass_active;
	if (newContent && rs->color_tex && rs->ati_back_buffer_host && GfxSharedDevice()) {
		GfxGLExt &ext = gfx_gl_ext();
		if (ext.fbo && rs->fbo) {
			const uint32_t w = rs->w, h = rs->h;
			// The guest may call GetDrawBuffer with a render pass still open
			// (RenderStart but no RenderEnd yet). Drain pending GL work before
			// reading back, while keeping pass_active / s_active_render_pass
			// intact so the matching NativeRenderEnd still runs normally.
			if (rs->pass_active) {
				glFlush();
			}
			glFinish();
			if (readback_fbo_bgra(rs)) {
				const RaveCompositorRect dstRect = RaveCompositorRectFromDrawRect(
					priv->left, priv->top, (int32_t)w, (int32_t)h,
					screen.width, screen.height);
				const int32_t dstX = std::max<int32_t>(0, dstRect.left);
				const int32_t dstY = std::max<int32_t>(0, dstRect.top);
				const int32_t srcX = std::max<int32_t>(0, -dstRect.left);
				const int32_t srcY = std::max<int32_t>(0, -dstRect.top);
				const int64_t copyW = std::min<int64_t>((int64_t)w - srcX, (int64_t)screen.width - dstX);
				const int64_t copyH = std::min<int64_t>((int64_t)h - srcY, (int64_t)screen.height - dstY);
				// GL render targets are bottom-up; the framebuffer contract is
				// top-down, so flip rows during the copy.
				if (copyW > 0 && copyH > 0) {
					for (int64_t y = 0; y < copyH; y++) {
						const uint32_t srcRow = (uint32_t)(h - 1u - (uint32_t)(srcY + y));
						const uint8_t *s = rs->readback_bgra.data() +
										   ((size_t)srcRow * w + (size_t)srcX) * 4u;
						uint8_t *d = rs->ati_back_buffer_host +
									 (size_t)(dstY + y) * screen.row_bytes +
									 (size_t)dstX * 2;
						convert_bgra_row_to_be_rgb555(s, d, (uint32_t)copyW);
					}
				}
				rs->cpu_composite_copied_gen = rs->frame_generation;
			}
			if (rs->pass_active) {
				invalidate_draw_state(rs);
			} else {
				ext.BindFramebuffer(GL_FRAMEBUFFER, 0);
			}
		}
	}

	rs->ati_back_buffer_dirty = true;
	write_memory_device_struct(deviceStructAddr, (uint32_t)screen.row_bytes,
							   kQAPixel_RGB16, (uint32_t)screen.width,
							   (uint32_t)screen.height, rs->ati_back_buffer_mac);
	return kQANoErr;
}

// ---- Draws ----

static inline void apply_multitex_uv(const RaveRendererState *rs, uint32_t idx, HostV &v)
{
	if (idx < rs->multitex_staging.size()) {
		const MultiTexUV &uv2 = rs->multitex_staging[idx];
		v.u2_ow = uv2.u2_ow;
		v.v2_ow = uv2.v2_ow;
		v.invW2 = uv2.invW2 > 0.f ? uv2.invW2 : v.invW;
	}
}

static inline void emit_tri_or_zsort(RaveDrawPrivate *priv, bool textured, bool zsort,
									 int top, const HostV &a, const HostV &b, const HostV &c)
{
	if (zsort) {
		buffer_zsort_tri(priv, a, b, c, textured);
	} else {
		queue_draw_triangle(priv, textured, top, a, b, c);
	}
}

static inline HostV read_vertex_ptr(RaveDrawPrivate *priv, uint32_t addr,
									uint32_t mtIdx, bool textured)
{
	if (!textured) {
		return read_gouraud_v(addr);
	}
	HostV v = read_texture_v(addr);
	if (priv->multiTextureActive && priv->renderer) {
		apply_multitex_uv(priv->renderer, mtIdx, v);
	}
	return v;
}

int32_t NativeDrawTri(uint32_t drawContextAddr, uint32_t v0, uint32_t v1,
					  uint32_t v2, uint32_t, bool textured)
{
	RaveDrawPrivate *priv = RaveGetContextFromDrawAddr(drawContextAddr);
	const uint32_t stride = textured ? 64u : 32u;
	if (!accept_draw(priv) || !RaveGuestRangeValid(v0, stride) ||
		!RaveGuestRangeValid(v1, stride) || !RaveGuestRangeValid(v2, stride)) {
		return kQANoErr;
	}
	const int top = textured ? (int)priv->state[kQATag_TextureOp].i : 0;
	HostV a = read_vertex_ptr(priv, v0, 0, textured);
	HostV b = read_vertex_ptr(priv, v1, 1, textured);
	HostV c = read_vertex_ptr(priv, v2, 2, textured);
	emit_tri_or_zsort(priv, textured, zsort_enabled(priv), top, a, b, c);
	return kQANoErr;
}

static inline HostV read_vertex_at(RaveDrawPrivate *priv, uint32 verticesAddr,
								   uint32 idx, bool textured)
{
	return read_vertex_ptr(priv, verticesAddr + idx * (textured ? 64u : 32u), idx, textured);
}

int32_t NativeDrawVertexArray(uint32_t drawContextAddr, uint32_t nVertices,
							  uint32_t vertexMode, uint32_t verticesAddr,
							  uint32_t, bool textured)
{
	RaveDrawPrivate *priv = RaveGetContextFromDrawAddr(drawContextAddr);
	if (!nVertices || !verticesAddr || !accept_draw(priv)) {
		return kQANoErr;
	}
	if (vertexMode > 5) {
		return kQAParamErr;
	}
	const uint32 stride = textured ? 64u : 32u;
	if (!RaveGuestRangeValid(verticesAddr, (uint64_t)nVertices * stride)) {
		return kQAError;
	}
	const int top = textured ? (int)priv->state[kQATag_TextureOp].i : 0;
	const bool zsort = zsort_enabled(priv) && (vertexMode >= 3 && vertexMode <= 5);

	// vertexMode: 0=points 1=lines 2=polyline 3=triangles 4=strip 5=fan
	if (vertexMode >= 3 && vertexMode <= 5) {
		if (nVertices < 3) {
			return kQANoErr;
		}
		if (vertexMode == 5) {
			HostV v0 = read_vertex_at(priv, verticesAddr, 0, textured);
			for (uint32 i = 1; i + 1 < nVertices; i++) {
				emit_tri_or_zsort(priv, textured, zsort, top, v0,
					read_vertex_at(priv, verticesAddr, i, textured),
					read_vertex_at(priv, verticesAddr, i + 1, textured));
			}
		} else if (vertexMode == 3) {
			for (uint32 i = 0; i + 2 < nVertices; i += 3) {
				emit_tri_or_zsort(priv, textured, zsort, top,
					read_vertex_at(priv, verticesAddr, i, textured),
					read_vertex_at(priv, verticesAddr, i + 1, textured),
					read_vertex_at(priv, verticesAddr, i + 2, textured));
			}
		} else {
			HostV a = read_vertex_at(priv, verticesAddr, 0, textured);
			HostV b = read_vertex_at(priv, verticesAddr, 1, textured);
			for (uint32 i = 2; i < nVertices; i++) {
				HostV c = read_vertex_at(priv, verticesAddr, i, textured);
				if ((i & 1) == 0) {
					emit_tri_or_zsort(priv, textured, zsort, top, a, b, c);
				} else {
					emit_tri_or_zsort(priv, textured, zsort, top, b, a, c);
				}
				a = b;
				b = c;
			}
		}
		return kQANoErr;
	}
	flush_draw_batch();
	apply_draw_state(priv, textured);
	GLenum mode = (vertexMode == 0) ? GL_POINTS
				: (vertexMode == 1) ? GL_LINES
				: GL_LINE_STRIP;
	float w = std::max(1.f, priv->state[kQATag_Width].f);
	if (mode == GL_POINTS) {
		glPointSize(w);
	} else if (mode == GL_LINES || mode == GL_LINE_STRIP) {
		glLineWidth(w);
	}
	glBegin(mode);
	for (uint32 i = 0; i < nVertices; i++) {
		emit_v(priv->renderer, read_vertex_at(priv, verticesAddr, i, textured), textured, top);
	}
	glEnd();
	return kQANoErr;
}

int32_t NativeSubmitVertices(uint32_t drawContextAddr, uint32_t nVertices,
							 uint32_t verticesAddr, bool textured)
{
	RaveDrawPrivate *priv = RaveGetContextFromDrawAddr(drawContextAddr);
	if (!priv || !priv->renderer || !nVertices || !verticesAddr) {
		return kQANoErr;
	}
	if (nVertices > 65536) {
		nVertices = 65536;
	}
	const uint32 stride = textured ? 64u : 32u;
	if (!RaveGuestRangeValid(verticesAddr, (uint64_t)nVertices * stride)) {
		return kQAError;
	}
	auto &staging = priv->renderer->vertex_staging;
	staging.resize(nVertices);
	for (uint32 i = 0; i < nVertices; i++) {
		staging[i] = textured ? read_texture_v(verticesAddr + i * stride)
							  : read_gouraud_v(verticesAddr + i * stride);
	}
	return kQANoErr;
}

int32_t NativeSubmitMultiTextureParams(uint32_t drawContextAddr, uint32_t nVertices, uint32_t multiTexParamsAddr)
{
	RaveDrawPrivate *priv = RaveGetContextFromDrawAddr(drawContextAddr);
	if (!priv || !priv->renderer) {
		return kQANoErr;
	}
	flush_draw_batch();
	if (!nVertices || !multiTexParamsAddr || !multitexture_layer_enabled(priv)) {
		priv->multiTextureActive = false;
		priv->renderer->multitex_staging.clear();
		return kQANoErr;
	}
	// TQAVMultiTexture: 12 bytes/vertex (invW, uOverW, vOverW) per RAVE 1.6
	static const uint32 kMultiTexStride = 12;
	if (nVertices > 65536) {
		nVertices = 65536;
	}
	if (!RaveGuestRangeValid(multiTexParamsAddr, (uint64_t)nVertices * kMultiTexStride)) {
		priv->multiTextureActive = false;
		priv->renderer->multitex_staging.clear();
		return kQAError;
	}
	auto &mt = priv->renderer->multitex_staging;
	mt.resize(nVertices);
	for (uint32 i = 0; i < nVertices; i++) {
		uint32 srcAddr = multiTexParamsAddr + i * kMultiTexStride;
		float invW = ReadMacFloat(srcAddr + 0);
		float uOverW = ReadMacFloat(srcAddr + 4);
		float vOverW = ReadMacFloat(srcAddr + 8);
		mt[i] = { uOverW, flip_v_over_w(invW, vOverW), invW };
	}
	priv->multiTextureHandle = priv->state[kQATag_MultiTexture].i;
	priv->multiTextureOp = priv->state[kQATag_MultiTextureOp].i;
	priv->multiTextureFactor = priv->state[kQATag_MultiTextureFactor].f;
	priv->multiTextureActive = (priv->multiTextureHandle != 0);
	return kQANoErr;
}

static void clip_terminal_guard_line(HostV &a, HostV &b,
									 int32_t width, int32_t height)
{
	if (width <= 1 || height <= 1) {
		return;
	}
	const float tolerance = 1.f / 16.f;
	const float far_x = (float)(width - 1);
	const float far_y = (float)(height - 1);

	// A few RAVE clients close their software viewport with full-span lines on
	// the inclusive maximum coordinates. Legacy line setup treats these as
	// guard edges; desktop OpenGL rasterizes half of a width-one line inward,
	// repainting the final visible row/column. Move only those full-span guard
	// lines beyond the half-open clip boundary. Short edge-aligned HUD lines
	// remain ordinary visible primitives.
	const bool right_guard =
		std::fabs(a.x - far_x) <= tolerance &&
		std::fabs(b.x - far_x) <= tolerance &&
		std::min(a.y, b.y) <= tolerance &&
		std::max(a.y, b.y) >= far_y - tolerance;
	const bool bottom_guard =
		std::fabs(a.y - far_y) <= tolerance &&
		std::fabs(b.y - far_y) <= tolerance &&
		std::min(a.x, b.x) <= tolerance &&
		std::max(a.x, b.x) >= far_x - tolerance;
	if (right_guard) {
		a.x = b.x = (float)width + 1.f;
	}
	if (bottom_guard) {
		a.y = b.y = (float)height + 1.f;
	}
}

int32_t NativeDrawLine(uint32_t drawContextAddr, uint32_t v0, uint32_t v1)
{
	RaveDrawPrivate *priv = RaveGetContextFromDrawAddr(drawContextAddr);
	if (!accept_draw(priv) || !RaveGuestRangeValid(v0, 32u) || !RaveGuestRangeValid(v1, 32u)) {
		return kQANoErr;
	}
	flush_draw_batch();
	apply_draw_state(priv, false);
	HostV a = read_gouraud_v(v0), b = read_gouraud_v(v1);
	clip_terminal_guard_line(a, b, priv->width, priv->height);
	glLineWidth(std::max(1.f, priv->state[kQATag_Width].f));
	glBegin(GL_LINES);
	emit_v(priv->renderer, a, false, 0);
	emit_v(priv->renderer, b, false, 0);
	glEnd();
	return kQANoErr;
}

int32_t NativeDrawBitmap(uint32_t drawContextAddr, uint32_t vertexAddr, uint32_t bitmapMacAddr)
{
	RaveDrawPrivate *priv = RaveGetContextFromDrawAddr(drawContextAddr);
	if (!accept_draw(priv) || !RaveGuestRangeValid(vertexAddr, 32u)) {
		return kQANoErr;
	}
	flush_draw_batch();

	// Bitmap: screen-aligned textured quad from TQAVBitmap + texture resource
	RaveResourceEntry *entry = resolve_gpu_texture_entry(bitmapMacAddr);
	if (!entry) {
		return kQANoErr;
	}

	float x = ReadMacFloat(vertexAddr + 0);
	float y = ReadMacFloat(vertexAddr + 4);
	float z = RaveClampDepth(ReadMacFloat(vertexAddr + 8));
	float alpha = ReadMacFloat(vertexAddr + 28);
	float w = entry->width > 0 ? (float)entry->width : 1.f;
	float h = entry->height > 0 ? (float)entry->height : 1.f;
	float scaleX = priv->state[kQATag_BitmapScale_x].f;
	float scaleY = priv->state[kQATag_BitmapScale_y].f;
	w *= (scaleX > 0.f ? scaleX : 1.f);
	h *= (scaleY > 0.f ? scaleY : 1.f);

	apply_draw_state(priv, false);
	glDisable(GL_DEPTH_TEST);
	glDepthMask(GL_FALSE);
	glDisable(GL_FOG);
	glDisable(GL_ALPHA_TEST);
	glEnable(GL_TEXTURE_2D);
	glBindTexture(GL_TEXTURE_2D, (GLuint)(uintptr_t)entry->gpu_texture);
	int bitmapFilter = (int)priv->state[kQATag_BitmapFilter].i;
	GLenum mag = bitmapFilter >= 1 ? GL_LINEAR : GL_NEAREST;
	GLenum minf = bitmapFilter >= 2 && entry->mip_levels > 1
		? GL_LINEAR_MIPMAP_LINEAR : mag;
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, mag);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, minf);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
	glColor4f(1, 1, 1, alpha);
	glBegin(GL_QUADS);
	glTexCoord2f(0, 0); glVertex3f(x, y, z);
	glTexCoord2f(1, 0); glVertex3f(x + w, y, z);
	glTexCoord2f(1, 1); glVertex3f(x + w, y + h, z);
	glTexCoord2f(0, 1); glVertex3f(x, y + h, z);
	glEnd();
	// DrawBitmap deliberately overrides fixed-function state. The next RAVE
	// draw must not treat the cached state as still resident in GL.
	invalidate_draw_state(priv->renderer);
	return kQANoErr;
}

int32_t NativeDrawTriMesh(uint32_t drawContextAddr, uint32_t numTriangles,
						  uint32_t trianglesAddr, bool textured)
{
	RaveDrawPrivate *priv = RaveGetContextFromDrawAddr(drawContextAddr);
	if (!numTriangles || !trianglesAddr || !accept_draw(priv)) {
		return kQANoErr;
	}
	if (!RaveGuestRangeValid(trianglesAddr, (uint64_t)numTriangles * 16u)) {
		return kQAError;
	}
	RaveRendererState *rs = priv->renderer;
	const auto &verts = rs->vertex_staging;
	const uint32_t vcount = (uint32_t)verts.size();
	if (vcount == 0) {
		return kQANoErr;
	}
	const int top = textured ? (int)priv->state[kQATag_TextureOp].i : 0;
	const bool apply_mt = textured && priv->multiTextureActive && !rs->multitex_staging.empty();
	const bool zsort = zsort_enabled(priv);
	for (uint32 t = 0; t < numTriangles; t++) {
		uint32 triAddr = trianglesAddr + t * 16;
		uint32 i0 = ReadMacInt32(triAddr + 4);
		uint32 i1 = ReadMacInt32(triAddr + 8);
		uint32 i2 = ReadMacInt32(triAddr + 12);
		if (i0 >= vcount || i1 >= vcount || i2 >= vcount) {
			continue;
		}
		HostV a = verts[i0], b = verts[i1], c = verts[i2];
		if (apply_mt) {
			apply_multitex_uv(rs, i0, a);
			apply_multitex_uv(rs, i1, b);
			apply_multitex_uv(rs, i2, c);
		}
		emit_tri_or_zsort(priv, textured, zsort, top, a, b, c);
	}
	return kQANoErr;
}

int32_t NativeSetNoticeMethod(uint32_t drawContextAddr, uint32_t method, uint32_t callback, uint32_t refCon)
{
	RaveDrawPrivate *c = RaveGetContextFromDrawAddr(drawContextAddr);
	if (!c || method >= RAVE_NUM_NOTICE_METHODS) {
		return kQAError;
	}
	c->noticeMethods[method].callback = callback;
	c->noticeMethods[method].refCon = refCon;
	return kQANoErr;
}

int32_t NativeGetNoticeMethod(uint32_t drawContextAddr, uint32_t method, uint32_t callbackOutPtr, uint32_t refConOutPtr)
{
	RaveDrawPrivate *c = RaveGetContextFromDrawAddr(drawContextAddr);
	if (!c || method >= RAVE_NUM_NOTICE_METHODS) {
		return kQAError;
	}
	if (callbackOutPtr && !RaveGuestRangeValid(callbackOutPtr, 4u)) {
		return kQAParamErr;
	}
	if (refConOutPtr && !RaveGuestRangeValid(refConOutPtr, 4u)) {
		return kQAParamErr;
	}
	if (callbackOutPtr) {
		WriteMacInt32(callbackOutPtr, c->noticeMethods[method].callback);
	}
	if (refConOutPtr) {
		WriteMacInt32(refConOutPtr, c->noticeMethods[method].refCon);
	}
	return kQANoErr;
}

static void clear_buffer_with_rect(const RaveRendererState *rs, uint32_t rectAddr, GLbitfield mask)
{
	glDisable(GL_SCISSOR_TEST);
	if (rectAddr) {
		int32_t left = 0, right = 0, top = 0, bottom = 0;
		if (!read_clamped_mac_rect(rectAddr, rs->w, rs->h, left, right, top, bottom)) {
			return;
		}
		glEnable(GL_SCISSOR_TEST);
		glScissor(left, (int32_t)rs->h - bottom, right - left, bottom - top);
		glClear(mask);
		glDisable(GL_SCISSOR_TEST);
		return;
	}
	glClear(mask);
}

int32_t NativeClearBuffer(uint32_t drawContextAddr, uint32_t rectAddr,
						  uint32_t initialContextAddr, bool isZ)
{
	RaveDrawPrivate *priv = RaveGetContextFromDrawAddr(drawContextAddr);
	if (!priv || !priv->renderer || !priv->renderer->pass_active) {
		return kQANoErr;
	}
	if (!GfxSharedDevice()) {
		return kQAError;
	}
	flush_zsort_buffer(priv);
	invalidate_draw_state(priv->renderer);
	RaveDrawPrivate *initCtx = RaveGetContextFromDrawAddr(initialContextAddr);
	RaveDrawPrivate *srcCtx = initCtx ? initCtx : priv;
	if (isZ) {
		if ((priv->flags & kQAContext_NoZBuffer) != 0 ||
			!RaveEffectiveDepthWriteEnabled(
				priv->state[kQATag_ZBufferMask].i,
				priv->ati_state[kRaveATIDepthWriteEnableIndex].i)) {
			return kQANoErr;
		}
		glClearDepth(RaveClampDepth(srcCtx->state[kQATagGL_DepthBG].f));
		glDepthMask(GL_TRUE);
		clear_buffer_with_rect(priv->renderer, rectAddr, GL_DEPTH_BUFFER_BIT);
		apply_depth(priv);
	} else {
		float clear_col[4];
		compute_premultiplied_clear_color(srcCtx, clear_col);
		apply_color_mask(priv);
		glClearColor(clear_col[0], clear_col[1], clear_col[2], clear_col[3]);
		clear_buffer_with_rect(priv->renderer, rectAddr, GL_COLOR_BUFFER_BIT);
	}
	return kQANoErr;
}

void *RaveCreateTexture(uint32_t width, uint32_t height, uint32_t mipLevels,
						const uint8_t *pixels)
{
	return (void *)(uintptr_t)create_bgra_texture_2d(width, height, GL_REPEAT, pixels, mipLevels);
}

void RaveUpdateTexture(void *gpuTexture, uint32_t width, uint32_t height,
					   uint32_t mipLevels, const uint8_t *pixels)
{
	if (!gpuTexture || !pixels || !GfxSharedDevice()) {
		return;
	}
	invalidate_external_gl_state();
	upload_bgra_texture_2d((GLuint)(uintptr_t)gpuTexture, width, height, mipLevels, pixels);
	glFlush();
}

void RaveReleaseTexture(void *gpuTexture)
{
	if (!gpuTexture || !GfxSharedDevice()) {
		return;
	}
	invalidate_external_gl_state();
	GLuint tex = (GLuint)(uintptr_t)gpuTexture;
	glDeleteTextures(1, &tex);
}
#endif // ENABLE_GFXACCEL
