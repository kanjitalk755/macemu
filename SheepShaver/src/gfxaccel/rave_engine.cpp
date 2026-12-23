// rave_engine.cpp - RAVE engine registration and callbacks
// (C) 2026 Sierra Burkhart (sierra760)
// SPDX-License-Identifier: GPL-2.0-or-later

#include "sysdeps.h"
#ifdef ENABLE_GFXACCEL
#include "cpu_emulation.h"

SS_NS_USING
#include "macos_util.h"
#include "thunks.h"
#include "rave_engine.h"
#include "rave_renderer.h"
#include "display_mode_controller.h"
#include "gfx_log.h"

#include <cstring>
#include <vector>

static const uint32_t kRaveAdvertisedVendorID = 1u;          // kQAVendor_ATI
static const uint32_t kRaveAdvertisedEngineID = kRaveATIRage128RendererID;
static const uint32_t kRaveAdvertisedRevision = 0x00010000u; // 1.0
static const uint32_t kRaveAdvertisedTextureMemoryBytes = 64u * 1024u * 1024u;
static const uint32_t kRaveAdvertisedVRAMBytes = 32u * 1024u * 1024u;
static inline bool RaveEngineEnableHandledByNative(uint32_t vendorID, uint32_t engineID)
{
	const bool vendorMatch = (vendorID == 0xffffffffu || vendorID == kRaveAdvertisedVendorID);
	const bool engineMatch = (engineID == 0 || engineID == 0xffffffffu || engineID == kRaveAdvertisedEngineID);
	return vendorMatch && engineMatch;
}

// Free list for recycling TQADrawContext Mac addresses.
// SheepMem::ReserveProc is a permanent bump allocator -- without recycling,
// apps that create/destroy contexts every frame (e.g. RAVE Bench) exhaust
// the 4MB SheepMem region and corrupt PPC memory, causing hangs.
static std::vector<uint32> rave_ctx_free_list;

void RaveRecycleDrawContextAddr(uint32_t addr)
{
	if (addr == 0 || !SheepMem::Contains(addr)) {
		return;
	}
	for (uint32 existing : rave_ctx_free_list) {
		if (existing == addr) {
			return;
		}
	}
	rave_ctx_free_list.push_back(addr);
}

// TQAGestaltSelector values (0-17)
enum {
	kQAGestalt_OptionalFeatures = 0,
	kQAGestalt_FastFeatures,
	kQAGestalt_VendorID,
	kQAGestalt_EngineID,
	kQAGestalt_Revision,
	kQAGestalt_ASCIINameLength,
	kQAGestalt_ASCIIName,
	kQAGestalt_TextureMemory,
	kQAGestalt_FastTextureMemory,
	kQAGestalt_DrawContextPixelTypesAllowed,
	kQAGestalt_DrawContextPixelTypesPreferred,
	kQAGestalt_TexturePixelTypesAllowed,
	kQAGestalt_TexturePixelTypesPreferred,
	kQAGestalt_BitmapPixelTypesAllowed,
	kQAGestalt_BitmapPixelTypesPreferred,
	kQAGestalt_OptionalFeatures2,
	kQAGestalt_MultiTextureMax,
	kQAGestalt_NumSelectors
};

// kQAOptional_* / kQAOptional2_* / kQAFast_* bitmasks match DDK RAVE.h.
// kQAOptional_PerspectiveZ is omitted (depth is submitted as raw z).
// kQAOptional_AccessDrawBuffer / AccessZBuffer and kQAOptional2_Texture/BitmapDrawContexts
// are omitted (unused by classic Mac games).
static const uint32 kAllOptionalFeatures =
	(1u << 0)  | // DeepZ
	(1u << 1)  | // Texture
	(1u << 2)  | // TextureHQ
	(1u << 3)  | // TextureColor
	(1u << 4)  | // Blend
	(1u << 5)  | // BlendAlpha
	(1u << 9)  | // OpenGL
	(1u << 13) | // CL4
	(1u << 14) | // CL8
	(1u << 15) | // BufferComposite
	(1u << 17) | // FogAlpha
	(1u << 18) | // FogDepth
	(1u << 19) | // MultiTextures
	(1u << 20) | // MipmapBias
	(1u << 21) | // ChannelMask
	(1u << 22) | // ZBufferMask
	(1u << 23) | // AlphaTest
	(1u << 24) | // AccessTexture
	(1u << 25) | // AccessBitmap
	(1u << 28) | // ClearDrawBuffer
	(1u << 29);  // ClearZBuffer

static const uint32 kAllOptionalFeatures2 =
	(1u << 3) | (1u << 4) | (1u << 8) | (1u << 10); // Busy | SwapBuffers | PriorityBits | BitmapScale

static const uint32 kAllFastFeatures =
	((1u << 13) - 1u) & ~((1u << 5) | (1u << 6)); // Line..BitmapScale (bits 0..12), excluding Antialiasing (bit 5) and ZSorted (bit 6)

// Resource handle table -- 1-based handles (same pattern as draw context table)
static RaveResourceEntry rave_resource_table[RAVE_MAX_RESOURCES] = {};

// Resource objects are opaque to the guest. Store their table handle in the
// object word so lookup is a validated direct array access, not a scan of up
// to 4096 entries on every texture bind/delete.
static const uint32_t kRaveResourceToken = 0x52000000u;

// Per-hook patch info for unpatch-call-repatch chaining
struct RaveHookPatchInfo {
	uint32_t orig_tvect;
	uint32_t orig_code;
	uint32_t saved_instr[4];
	uint32_t hook_instr[4];
	bool     active;
};
static RaveHookPatchInfo rave_hook_patches[kRaveHookCount] = {};
static bool RaveInstallHooks(void);

static void WritePatchedInstructions(uint32_t addr, const uint32_t instr[4])
{
	for (int j = 0; j < 4; j++) {
		WriteMacInt32(addr + j * 4, instr[j]);
	}
#if EMULATED_PPC
	FlushCodeCache(addr, addr + 16);
#endif
}

// Safely chain to original function via unpatch-call-repatch.
// r3-r8 are volatile PPC parameter registers, so call_macos6 works for any 1-6 arg hook.
static uint32_t RaveChainToOriginal(int hook_index, uint32_t const *args, uint32_t fallback)
{
	RaveHookPatchInfo &info = rave_hook_patches[hook_index];
	if (!info.active || info.orig_tvect == 0) {
		return fallback;
	}
	WritePatchedInstructions(info.orig_code, info.saved_instr);
	uint32_t result = call_macos6(info.orig_tvect, args[0], args[1], args[2], args[3], args[4], args[5]);
	WritePatchedInstructions(info.orig_code, info.hook_instr);
	return result;
}

static std::vector<uint32_t> g_rave_mac_addr_free_list;

uint32_t RaveResourceAlloc(RaveResourceType type)
{
	for (int i = 0; i < RAVE_MAX_RESOURCES; i++) {
		if (rave_resource_table[i].type == kRaveResourceFree) {
			// Zero entire entry before populating
			memset(&rave_resource_table[i], 0, sizeof(RaveResourceEntry));
			rave_resource_table[i].type = type;
			// Reuse a recycled 4-byte SheepMem slot or allocate a new one
			uint32_t mac_addr = 0;
			if (!g_rave_mac_addr_free_list.empty()) {
				mac_addr = g_rave_mac_addr_free_list.back();
				g_rave_mac_addr_free_list.pop_back();
			} else {
				mac_addr = SheepMem::ReserveProc(4);
			}
			if (mac_addr == 0) {
				rave_resource_table[i].type = kRaveResourceFree;
				RAVE_LOG("SheepMem exhausted in RaveResourceAlloc");
				return 0;
			}
			rave_resource_table[i].mac_addr = mac_addr;
			const uint32_t handle = (uint32_t)(i + 1);
			WriteMacInt32(mac_addr, kRaveResourceToken |
						  ((uint32_t)type << 16) | handle);
			return handle;
		}
	}
	RAVE_LOG("resource table full (%d slots)", RAVE_MAX_RESOURCES);
	return 0;
}

// RaveResourceFree releases:
// (1) GPU texture via RaveReleaseTexture
// (2) CPU pixel buffer via Mac_sysfree
// (3) Original indexed pixel data via delete[]
// (4) CLUT data via delete[]
// (5) memset zeroes entry to kRaveResourceFree
static bool RaveResourceFreeInternal(uint32_t handle, bool freeGuestMem)
{
	if (handle == 0 || handle > RAVE_MAX_RESOURCES) {
		return false;
	}
	RaveResourceEntry *entry = &rave_resource_table[handle - 1];
	if (entry->type == kRaveResourceFree) {
		return false;
	}

	if (entry->gpu_texture != NULL) {
		RaveReleaseTexture(entry->gpu_texture);
	}
	if (entry->cpu_pixel_mac_addr != 0) {
		if (freeGuestMem) {
			Mac_sysfree(entry->cpu_pixel_mac_addr);
		}
	} else {
		delete[] entry->cpu_pixel_data;
	}
	delete[] entry->clut_data;
	if (entry->mac_addr != 0) {
		WriteMacInt32(entry->mac_addr, 0);
		g_rave_mac_addr_free_list.push_back(entry->mac_addr);
	}
	memset(entry, 0, sizeof(RaveResourceEntry));
	return true;
}

bool RaveResourceFree(uint32_t handle)
{
	return RaveResourceFreeInternal(handle, true);
}

RaveResourceEntry *RaveResourceGet(uint32_t handle)
{
	if (handle == 0 || handle > RAVE_MAX_RESOURCES) {
		return NULL;
	}
	RaveResourceEntry *entry = &rave_resource_table[handle - 1];
	if (entry->type == kRaveResourceFree) {
		return NULL;
	}
	return entry;
}

uint32_t RaveResourceFindByAddr(uint32_t mac_addr)
{
	if (!SheepMem::Contains(mac_addr) || (mac_addr & 3u) != 0) {
		return 0;
	}
	const uint32_t token = ReadMacInt32(mac_addr);
	const uint32_t handle = token & 0xffffu;
	const uint32_t type = (token >> 16) & 0xffu;
	if ((token & 0xff000000u) != kRaveResourceToken || handle == 0 ||
		handle > RAVE_MAX_RESOURCES || type == kRaveResourceFree) {
		return 0;
	}
	const RaveResourceEntry &entry = rave_resource_table[handle - 1];
	return entry.mac_addr == mac_addr && (uint32_t)entry.type == type
		? handle : 0;
}

// Convert from Mac big-endian pixel data to BGRA8.
template <typename Fn>
static void ConvertRows(uint32 srcAddr, uint8_t *dst, uint32_t width, uint32_t height,
						uint32_t rowBytes, Fn fn)
{
	uint32_t *dst32 = reinterpret_cast<uint32_t *>(dst);
	for (uint32_t y = 0; y < height; y++) {
		const uint32 rowAddr = srcAddr + y * rowBytes;
		for (uint32_t x = 0; x < width; x++) {
			dst32[y * width + x] = fn(rowAddr, x);
		}
	}
}

static void BleedARGB16TransparentEdges(uint8_t *dst, uint32_t width,
										uint32_t height)
{
	if (!dst || width == 0 || height == 0) {
		return;
	}

	// RGB below a zero alpha bit is invisible with point sampling, but enters
	// bilinear samples along a cutout edge. MechWarrior 2's ARGB1555 sprites
	// retain unrelated RGB in most transparent texels, producing a light
	// fringe. Replace only transparent texels adjacent to opaque coverage with
	// the average visible edge color. Alpha is unchanged, and only original
	// opaque neighbors participate, so this cannot grow the visible mask.
	for (uint32_t y = 0; y < height; y++) {
		for (uint32_t x = 0; x < width; x++) {
			const uint32_t index = (y * width + x) * 4;
			if (dst[index + 3] != 0) {
				continue;
			}

			uint32_t sum_b = 0, sum_g = 0, sum_r = 0, count = 0;
			const uint32_t y0 = y > 0 ? y - 1 : y;
			const uint32_t y1 = y + 1 < height ? y + 1 : y;
			const uint32_t x0 = x > 0 ? x - 1 : x;
			const uint32_t x1 = x + 1 < width ? x + 1 : x;
			for (uint32_t ny = y0; ny <= y1; ny++) {
				for (uint32_t nx = x0; nx <= x1; nx++) {
					const uint32_t neighbor = (ny * width + nx) * 4;
					if (dst[neighbor + 3] == 0) {
						continue;
					}
					sum_b += dst[neighbor + 0];
					sum_g += dst[neighbor + 1];
					sum_r += dst[neighbor + 2];
					count++;
				}
			}
			if (count != 0) {
				dst[index + 0] = (uint8_t)(sum_b / count);
				dst[index + 1] = (uint8_t)(sum_g / count);
				dst[index + 2] = (uint8_t)(sum_r / count);
			}
		}
	}
}

// Expand CL8 / CL4 / ACL16_88 indexed pixels from a native buffer through a CLUT.
static void RaveExpandIndexedPixels(uint32_t pixelType, const uint8_t *src, uint8_t *dst,
									uint32_t w, uint32_t h, uint32_t rowBytes,
									const uint32_t *clut, uint32_t clutCount)
{
	if (!src || !clut || clutCount == 0) {
		return;
	}
	for (uint32_t y = 0; y < h; y++) {
		const uint32_t rowOff = y * rowBytes;
		for (uint32_t x = 0; x < w; x++) {
			uint8_t idx = 0;
			uint8_t alphaOverride = 0;
			bool hasAlphaOverride = false;
			if (pixelType == kQAPixel_CL8) {
				idx = src[rowOff + x];
			} else if (pixelType == kQAPixel_ACL16_88) {
				alphaOverride = src[rowOff + x * 2];
				idx = src[rowOff + x * 2 + 1];
				hasAlphaOverride = true;
			} else { // kQAPixel_CL4
				uint8_t byte = src[rowOff + x / 2];
				idx = (x & 1) ? (byte & 0x0F) : ((byte >> 4) & 0x0F);
			}
			if (idx >= clutCount) {
				idx = 0;
			}
			uint32_t bgra = clut[idx];
			uint32_t dstIdx = (y * w + x) * 4;
			memcpy(&dst[dstIdx], &bgra, 4);
			if (hasAlphaOverride) {
				dst[dstIdx + 3] = alphaOverride;
			}
		}
	}
}

// Dispatch direct pixel format conversion to BGRA8 (returns false if indexed/unsupported).
static bool ConvertPixels(uint32_t pixelType, uint32 srcAddr, uint8_t *dst,
						  uint32_t width, uint32_t height, uint32_t rowBytes)
{
	switch (pixelType) {
		case kQAPixel_ARGB32:
		case kQATIPixel_ARGB8:
		case kQAPixel_RGB32: {
			const bool hasAlpha = (pixelType != kQAPixel_RGB32);
			ConvertRows(srcAddr, dst, width, height, rowBytes, [hasAlpha](uint32 row, uint32_t x) {
				uint32_t v = ReadMacInt32(row + x * 4);
				return RavePackBGRA32((v >> 16) & 0xFF, (v >> 8) & 0xFF, v & 0xFF,
									  hasAlpha ? ((v >> 24) & 0xFF) : 0xFF);
			});
			return true;
		}
		case kQAPixel_ARGB16:
		case kQAPixel_RGB16: {
			const bool hasAlpha = (pixelType == kQAPixel_ARGB16);
			ConvertRows(srcAddr, dst, width, height, rowBytes, [hasAlpha](uint32 row, uint32_t x) {
				uint16_t v = (uint16_t)ReadMacInt16(row + x * 2);
				uint8_t r = (v >> 10) & 0x1F, g = (v >> 5) & 0x1F, b = v & 0x1F;
				return RavePackBGRA32((r << 3) | (r >> 2), (g << 3) | (g >> 2), (b << 3) | (b >> 2),
									  (!hasAlpha || (v & 0x8000)) ? 0xFF : 0x00);
			});
			if (hasAlpha) {
				BleedARGB16TransparentEdges(dst, width, height);
			}
			return true;
		}
		case kQAPixel_RGB8_332:
			ConvertRows(srcAddr, dst, width, height, rowBytes, [](uint32 row, uint32_t x) {
				uint8_t v = ReadMacInt8(row + x);
				uint8_t r3 = (v >> 5) & 0x07, g3 = (v >> 2) & 0x07, b2 = v & 0x03;
				return RavePackBGRA32((r3 << 5) | (r3 << 2) | (r3 >> 1),
									  (g3 << 5) | (g3 << 2) | (g3 >> 1),
									  (b2 << 6) | (b2 << 4) | (b2 << 2) | b2, 0xFF);
			});
			return true;
		case kQAPixel_ARGB16_4444:
		case kQATIPixel_ARGB4444:
		case kQATIPixel_RGB4444: {
			const bool hasAlpha = (pixelType != kQATIPixel_RGB4444);
			ConvertRows(srcAddr, dst, width, height, rowBytes, [hasAlpha](uint32 row, uint32_t x) {
				uint16_t v = (uint16_t)ReadMacInt16(row + x * 2);
				uint8_t a4 = (v >> 12) & 0x0F, r4 = (v >> 8) & 0x0F;
				uint8_t g4 = (v >> 4) & 0x0F, b4 = v & 0x0F;
				return RavePackBGRA32((r4 << 4) | r4, (g4 << 4) | g4, (b4 << 4) | b4,
									  hasAlpha ? ((a4 << 4) | a4) : 0xFF);
			});
			return true;
		}
		case kQAPixel_I8:
		case kQAPixel_AI16_88: {
			const bool hasAlpha = (pixelType == kQAPixel_AI16_88);
			ConvertRows(srcAddr, dst, width, height, rowBytes, [hasAlpha](uint32 row, uint32_t x) {
				uint8_t i, a;
				if (hasAlpha) {
					uint16_t v = (uint16_t)ReadMacInt16(row + x * 2);
					a = (v >> 8) & 0xFF;
					i = v & 0xFF;
				} else {
					i = ReadMacInt8(row + x);
					a = 0xFF;
				}
				return RavePackBGRA32(i, i, i, a);
			});
			return true;
		}
		default:
			return false;
	}
}


// Texture / bitmap resource helpers
static uint32_t RaveMinRowBytesForPixelType(uint32_t pixelType, uint32_t w)
{
	switch (pixelType) {
		case kQAPixel_CL4:         return (w + 1u) / 2u;
		case kQAPixel_Alpha1:      return (w + 7u) / 8u;
		case kQAPixel_CL8:         return w;
		case kQAPixel_RGB16:
		case kQAPixel_ARGB16:
		case kQAPixel_RGB16_565:
		case kQAPixel_ARGB16_4444:
		case kQAPixel_ACL16_88:
		case kQAPixel_AI16_88:
		case kQATIPixel_RGB4444:
		case kQATIPixel_ARGB4444:  return w * 2u;
		case kQAPixel_YUVS:
		case kQAPixel_YUVU:        return ((w + 1u) & ~1u) * 2u;
		case kQAPixel_RGB32:
		case kQAPixel_ARGB32:
		case kQATIPixel_ARGB8:     return w * 4u;
		default:                   return w;
	}
}

bool RaveGuestRangeValid(uint32_t addr, uint64_t size)
{
	if (addr == 0) {
		return false;
	}
	const uint64_t ramEnd = (uint64_t)RAMBase + (uint64_t)RAMSize;
	return addr >= RAMBase && (uint64_t)addr < ramEnd && size <= ramEnd - (uint64_t)addr;
}

bool RaveReallocGuestBuffer(uint32_t *mac_addr, uint8_t **host_ptr,
							uint32_t *capacity, uint32_t needed)
{
	if (!mac_addr || !capacity || needed == 0) {
		return false;
	}
	uint8_t *cur_host = *mac_addr ? Mac2HostAddr(*mac_addr) : NULL;
	if (*mac_addr != 0 && cur_host != NULL && *capacity >= needed) {
		if (host_ptr) {
			*host_ptr = cur_host;
		}
		return true;
	}
	uint32_t new_mac = Mac_sysalloc(needed);
	uint8_t *new_host = new_mac ? Mac2HostAddr(new_mac) : NULL;
	if (!new_mac || !new_host) {
		if (new_mac) {
			Mac_sysfree(new_mac);
		}
		return false;
	}
	if (*mac_addr != 0) {
		Mac_sysfree(*mac_addr);
	}
	*mac_addr = new_mac;
	if (host_ptr) {
		*host_ptr = new_host;
	}
	*capacity = needed;
	return true;
}

static RaveResourceEntry *RaveLookupResource(uint32_t addr, RaveResourceType expectedType)
{
	uint32_t handle = RaveResourceFindByAddr(addr);
	if (handle == 0) {
		return NULL;
	}
	RaveResourceEntry *entry = RaveResourceGet(handle);
	return (entry && entry->type == expectedType) ? entry : NULL;
}

static inline bool RaveIsIndexedPixelType(uint32_t pixelType)
{
	return pixelType == kQAPixel_CL8 || pixelType == kQAPixel_CL4 ||
		   pixelType == kQAPixel_ACL16_88;
}

struct RaveValidatedImage {
	uint32_t width;
	uint32_t height;
	uint32_t rowBytes;
	uint32_t pixmap;
	uint64_t imgBytes;
};

static bool RaveReadValidatedImage(uint32_t imageAddr, uint32_t pixelType,
								   RaveValidatedImage *out)
{
	if (!RaveGuestRangeValid(imageAddr, 16u)) {
		return false;
	}
	out->width    = ReadMacInt32(imageAddr + 0);
	out->height   = ReadMacInt32(imageAddr + 4);
	out->rowBytes = ReadMacInt32(imageAddr + 8);
	out->pixmap   = ReadMacInt32(imageAddr + 12);
	const uint32_t minRowBytes = RaveMinRowBytesForPixelType(pixelType, out->width);
	if (out->width == 0 || out->height == 0 || out->width > 16384 || out->height > 16384 ||
		out->rowBytes < minRowBytes || out->rowBytes > 65536 || out->pixmap == 0) {
		return false;
	}
	out->imgBytes = (uint64_t)out->rowBytes * (uint64_t)out->height;
	return RaveGuestRangeValid(out->pixmap, out->imgBytes);
}

static void RaveUploadBGRAPixels(RaveResourceEntry *entry, const uint8_t *bgra, bool createIfNull)
{
	uint32_t w = entry->width, h = entry->height;
	if (entry->gpu_texture) {
		RaveUpdateTexture(entry->gpu_texture, w, h, entry->mip_levels, bgra);
	} else if (createIfNull) {
		entry->gpu_texture = RaveCreateTexture(w, h, entry->mip_levels, bgra);
	}
}

static bool RaveConvertAndUploadDirectPixels(RaveResourceEntry *entry, uint32_t pixelType,
											 uint32_t srcAddr, uint32_t rowBytes,
											 bool createIfNull, bool uploadOnConvertFail)
{
	const uint32_t w = entry->width, h = entry->height;
	uint8_t *expanded = new uint8_t[(size_t)w * (size_t)h * 4u]();
	const bool converted = ConvertPixels(pixelType, srcAddr, expanded, w, h, rowBytes);
	if (converted || uploadOnConvertFail) {
		RaveUploadBGRAPixels(entry, expanded, createIfNull);
	}
	delete[] expanded;
	return converted;
}

static bool RaveCreateImageResource(uint32_t flags, uint32_t pixelType, uint32 imageAddr,
									bool isTexture, RaveResourceEntry *entry)
{
	RaveValidatedImage img = {};
	if (!RaveReadValidatedImage(imageAddr, pixelType, &img)) {
		RAVE_LOG("%sNew: invalid imageAddr=0x%08x (%ux%u rb=%u pixmap=0x%08x)",
				 isTexture ? "Texture" : "Bitmap", imageAddr,
				 img.width, img.height, img.rowBytes, img.pixmap);
		return false;
	}

	uint32_t mipLevels = 1;
	if (isTexture && (flags & kQATexture_Mipmap)) {
		uint32_t maxDim = (img.width > img.height) ? img.width : img.height;
		while (maxDim > 1) {
			maxDim >>= 1;
			mipLevels++;
		}
	}

	entry->pixel_type = pixelType;
	entry->width      = img.width;
	entry->height     = img.height;
	entry->mip_levels = mipLevels;
	entry->row_bytes  = img.rowBytes;
	entry->gpu_texture = NULL;

	// Allocate CPU pixel buffer in Mac address space (backing store for indexed
	// CLUT re-expansion and AccessTexture/AccessBitmap).
	uint32_t cpuBufSize = (uint32_t)img.imgBytes;
	uint32_t cpuMacAddr = Mac_sysalloc(cpuBufSize);
	if (cpuMacAddr != 0) {
		entry->cpu_pixel_mac_addr = cpuMacAddr;
		entry->cpu_pixel_data = Mac2HostAddr(cpuMacAddr);
		entry->cpu_pixel_data_size = cpuBufSize;
		Host2Mac_memcpy(cpuMacAddr, Mac2HostAddr(img.pixmap), cpuBufSize);
	} else {
		RAVE_LOG("%sNew WARN: Mac_sysalloc(%d) failed for cpu_pixel_data",
				 isTexture ? "Texture" : "Bitmap", cpuBufSize);
		if (RaveIsIndexedPixelType(pixelType)) {
			entry->cpu_pixel_data = new uint8_t[cpuBufSize];
			entry->cpu_pixel_data_size = cpuBufSize;
			Mac2Host_memcpy(entry->cpu_pixel_data, img.pixmap, cpuBufSize);
		}
	}
	entry->pixmap_mac_addr = img.pixmap;
	entry->detached = false;
	entry->last_refresh_gen = 0;
	if (!RaveIsIndexedPixelType(pixelType)) {
		RaveConvertAndUploadDirectPixels(entry, pixelType, img.pixmap, img.rowBytes,
										 true, !isTexture);
	}
	return true;
}

void RaveRealizeDeferredTexture(RaveResourceEntry *entry)
{
	if (!entry || entry->gpu_texture || RaveIsIndexedPixelType(entry->pixel_type)) {
		return;
	}
	const uint64_t needed = (uint64_t)entry->row_bytes * (uint64_t)entry->height;
	uint32_t src_mac = entry->cpu_pixel_mac_addr;
	if (src_mac == 0 || entry->cpu_pixel_data_size < needed) {
		src_mac = entry->pixmap_mac_addr;
	}
	if (src_mac == 0 || !RaveGuestRangeValid(src_mac, needed)) {
		return;
	}

	RaveConvertAndUploadDirectPixels(entry, entry->pixel_type, src_mac,
									 entry->row_bytes, true, true);
}


//  Shared color table creation helper
static bool RaveCreateColorTableData(uint32_t tableType, uint32 pixelDataAddr,
									  int32_t transparentIndex, RaveResourceEntry *entry)
{
	uint32_t count = (tableType == 0) ? 256 : 16;  // CL8_RGB32 vs CL4_RGB32
	if (!RaveGuestRangeValid(pixelDataAddr, (uint64_t)count * 4u)) {
		RAVE_LOG("ColorTableNew: pixelDataAddr 0x%08x out of guest RAM", pixelDataAddr);
		return false;
	}
	uint32_t *clut = new uint32_t[count];

	for (uint32_t i = 0; i < count; i++) {
		uint32_t rgb = ReadMacInt32(pixelDataAddr + i * 4);
		clut[i] = RavePackBGRA32((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF, 0xFF);
	}

	// Handle transparent index flag
	// RAVE spec (QD3D manual p.1587): transparentIndexFlag is a BOOLEAN.
	// When TRUE (non-zero), entry at INDEX 0 is made fully transparent.
	if (transparentIndex != 0) {
		// Make index 0 fully transparent
#ifdef WORDS_BIGENDIAN
		clut[0] &= 0xFFFFFF00u;
#else
		clut[0] &= 0x00FFFFFFu;
#endif
	}

	entry->clut_data = clut;
	entry->clut_count = count;

	RAVE_LOG("ColorTableNew tableType=%d count=%d transparentFlag=%d (idx0 %s)",
		   tableType, count, transparentIndex,
		   (transparentIndex != 0) ? "transparent" : "opaque");
	return true;
}


static void RaveExpandAndUploadIndexedPixels(RaveResourceEntry *entry, const uint8_t *srcPixels,
											 RaveResourceEntry *clutEntry, bool createIfNull)
{
	const uint32_t w = entry->width;
	const uint32_t h = entry->height;
	uint8_t *expanded = new uint8_t[(size_t)w * (size_t)h * 4u]();
	RaveExpandIndexedPixels(entry->pixel_type, srcPixels, expanded,
							w, h, entry->row_bytes, clutEntry->clut_data, clutEntry->clut_count);
	RaveUploadBGRAPixels(entry, expanded, createIfNull);
	delete[] expanded;
}

static void RaveReExpandWithCLUT(RaveResourceEntry *texEntry, RaveResourceEntry *clutEntry)
{
	if (!texEntry->cpu_pixel_data || !clutEntry->clut_data) {
		return;
	}
	if (texEntry->gpu_texture != NULL) {
		RaveReleaseTexture(texEntry->gpu_texture);
		texEntry->gpu_texture = NULL;
	}
	RaveExpandAndUploadIndexedPixels(texEntry, texEntry->cpu_pixel_data, clutEntry, true);
}

void RaveRefreshResourceFromGuest(RaveResourceEntry *entry)
{
	if (!entry || entry->detached || entry->pixmap_mac_addr == 0) {
		return;
	}
	const uint64_t needed = (uint64_t)entry->row_bytes * (uint64_t)entry->height;
	if (needed == 0 || !RaveGuestRangeValid(entry->pixmap_mac_addr, needed)) {
		return;
	}
	const uint8_t *guestPixels = Mac2HostAddr(entry->pixmap_mac_addr);
	if (!guestPixels) {
		return;
	}
	if (entry->cpu_pixel_data && entry->cpu_pixel_data_size >= needed) {
		if (memcmp(entry->cpu_pixel_data, guestPixels, (size_t)needed) == 0) {
			return;
		}
		memcpy(entry->cpu_pixel_data, guestPixels, (size_t)needed);
	}
	if (RaveIsIndexedPixelType(entry->pixel_type)) {
		if (entry->bound_clut != 0 && entry->cpu_pixel_data) {
			RaveResourceEntry *clutEntry = RaveResourceGet(entry->bound_clut);
			if (clutEntry && clutEntry->clut_data) {
				RaveExpandAndUploadIndexedPixels(entry, entry->cpu_pixel_data, clutEntry, true);
			}
		}
	} else {
		RaveConvertAndUploadDirectPixels(entry, entry->pixel_type, entry->pixmap_mac_addr,
										 entry->row_bytes, true, false);
	}
}

template <typename InitFn>
static int32_t RaveAllocAndInitResource(RaveResourceType type, uint32_t outPtr, InitFn init)
{
	if (!RaveGuestRangeValid(outPtr, 4u)) {
		return kQAParamErr;
	}
	uint32_t handle = RaveResourceAlloc(type);
	if (handle == 0) {
		WriteMacInt32(outPtr, 0);
		return kQANotSupported;
	}
	RaveResourceEntry *entry = RaveResourceGet(handle);
	if (!init(entry)) {
		RaveResourceFree(handle);
		WriteMacInt32(outPtr, 0);
		return kQAParamErr;
	}
	WriteMacInt32(outPtr, entry->mac_addr);
	return kQANoErr;
}

int32_t NativeEngineImageNew(uint32_t flags, uint32_t pixelType,
							 uint32_t imageAddr, uint32_t outPtr, bool isTexture)
{
	RAVE_LOG("%sNew flags=0x%x pixelType=%d images=0x%x",
			 isTexture ? "Texture" : "Bitmap", flags, pixelType, imageAddr);
	return RaveAllocAndInitResource(
		isTexture ? kRaveResourceTexture : kRaveResourceBitmap, outPtr,
		[&](RaveResourceEntry *e) {
			return RaveCreateImageResource(isTexture ? flags : 0, pixelType, imageAddr, isTexture, e);
		});
}

void NativeEngineResourceDelete(uint32_t addr)
{
	uint32_t handle = RaveResourceFindByAddr(addr);
	if (handle != 0) {
		RaveResourceFree(handle);
	}
}

int32_t NativeEngineResourceDetach(uint32_t resAddr, RaveResourceType expectedType)
{
	RaveResourceEntry *entry = RaveLookupResource(resAddr, expectedType);
	if (entry) {
		RaveRefreshResourceFromGuest(entry);
		entry->detached = true;
		entry->pixmap_mac_addr = 0;
	}
	return kQANoErr;
}

int32_t NativeEngineBindColorTable(uint32_t resAddr, uint32_t colorTableAddr)
{
	uint32_t resHandle = RaveResourceFindByAddr(resAddr);
	uint32_t clutHandle = RaveResourceFindByAddr(colorTableAddr);
	if (resHandle == 0 || clutHandle == 0) {
		return kQANotSupported;
	}
	RaveResourceEntry *resEntry = RaveResourceGet(resHandle);
	RaveResourceEntry *clutEntry = RaveResourceGet(clutHandle);
	if (!resEntry || !clutEntry || clutEntry->type != kRaveResourceColorTable ||
		(resEntry->type != kRaveResourceTexture && resEntry->type != kRaveResourceBitmap)) {
		return kQANotSupported;
	}
	if (RaveIsIndexedPixelType(resEntry->pixel_type)) {
		// Sync any live guest pixel edits into cpu_pixel_data without uploading
		// under the old CLUT, then bind and upload once with the new CLUT.
		resEntry->bound_clut = 0;
		RaveRefreshResourceFromGuest(resEntry);
		resEntry->bound_clut = clutHandle;
		RaveReExpandWithCLUT(resEntry, clutEntry);
	} else {
		resEntry->bound_clut = clutHandle;
	}
	return kQANoErr;
}

int32_t NativeEngineColorTableNew(uint32_t tableType, uint32_t pixelDataAddr,
								   uint32_t transparentIndexOrFlag, uint32_t newTablePtr)
{
	return RaveAllocAndInitResource(
		kRaveResourceColorTable, newTablePtr,
		[&](RaveResourceEntry *e) {
			return RaveCreateColorTableData(tableType, pixelDataAddr, (int32_t)transparentIndexOrFlag, e);
		});
}

int32_t NativeEngineAccessResource(uint32_t resAddr, RaveResourceType expectedType,
								   uint32_t bufferStructAddr)
{
	if (!RaveGuestRangeValid(bufferStructAddr, 20u)) {
		return kQAParamErr;
	}
	RaveResourceEntry *entry = RaveLookupResource(resAddr, expectedType);
	if (!entry || !entry->cpu_pixel_data || entry->cpu_pixel_mac_addr == 0) {
		return kQANotSupported;
	}
	RaveRefreshResourceFromGuest(entry);

	WriteMacInt32(bufferStructAddr + 0,  entry->row_bytes);
	WriteMacInt32(bufferStructAddr + 4,  entry->pixel_type);
	WriteMacInt32(bufferStructAddr + 8,  entry->width);
	WriteMacInt32(bufferStructAddr + 12, entry->height);
	WriteMacInt32(bufferStructAddr + 16, entry->cpu_pixel_mac_addr);
	return kQANoErr;
}

int32_t NativeEngineAccessResourceEnd(uint32_t resAddr, RaveResourceType expectedType)
{
	RaveResourceEntry *entry = RaveLookupResource(resAddr, expectedType);
	if (!entry || !entry->cpu_pixel_data || entry->cpu_pixel_mac_addr == 0) {
		return kQANotSupported;
	}

	entry->detached = true;
	entry->pixmap_mac_addr = 0;
	if (RaveIsIndexedPixelType(entry->pixel_type)) {
		if (entry->bound_clut != 0 && entry->gpu_texture) {
			RaveResourceEntry *clutEntry = RaveResourceGet(entry->bound_clut);
			if (clutEntry && clutEntry->clut_data) {
				RaveExpandAndUploadIndexedPixels(entry, entry->cpu_pixel_data, clutEntry, false);
			}
		}
	} else if (entry->gpu_texture) {
		RaveConvertAndUploadDirectPixels(entry, entry->pixel_type, entry->cpu_pixel_mac_addr,
										 entry->row_bytes, false, false);
	} else {
		entry->pixmap_mac_addr = entry->cpu_pixel_mac_addr;
	}
	return kQANoErr;
}


// Engine ASCII name
static const char kEngineASCIIName[] = "SheepShaver RAVE";
static const uint32 kEngineASCIINameLength = (uint32)sizeof(kEngineASCIIName);

static const uint32 kSupportedImagePixelTypes =
	(1u << kQAPixel_ARGB32) | (1u << kQAPixel_RGB32) |
	(1u << kQAPixel_ARGB16) | (1u << kQAPixel_RGB16) |
	(1u << kQAPixel_CL8) | (1u << kQAPixel_CL4) |
	(1u << kQAPixel_RGB8_332) | (1u << kQAPixel_ARGB16_4444) |
	(1u << kQAPixel_ACL16_88) | (1u << kQAPixel_I8) | (1u << kQAPixel_AI16_88);

int32 NativeEngineGetMethod(uint32 methodTag, uint32 methodPtr)
{
	if (!RaveGuestRangeValid(methodPtr, 4u)) {
		return kQAParamErr;
	}
	if (methodTag >= kRaveEngineMethodCount) {
		return kQANotSupported;
	}
	uint32 tvect_addr = rave_method_tvects[kRaveEngineDrawPrivateNew + methodTag];
	if (tvect_addr == 0) {
		return kQANotSupported;
	}
	WriteMacInt32(methodPtr, tvect_addr);
	return kQANoErr;
}

int32 NativeEngineGestalt(uint32 selector, uint32 responsePtr)
{
	const uint64_t requiredBytes = (selector == kQAGestalt_ASCIIName)
		? (uint64_t)kEngineASCIINameLength : 4u;
	if (!RaveGuestRangeValid(responsePtr, requiredBytes)) {
		return kQAParamErr;
	}
	if (selector == kQAGestalt_ASCIIName) {
		Host2Mac_memcpy(responsePtr, (uint8 *)kEngineASCIIName, kEngineASCIINameLength);
		return kQANoErr;
	}

	// Standard selectors 0..17 (CL8 is included in DrawContextPixelTypesAllowed
	// so Diablo II exposes 256-color DSp modes).
	static const uint32 kGestaltU32[kQAGestalt_NumSelectors + 1] = {
		kAllOptionalFeatures,                                                      // 0  OptionalFeatures
		kAllFastFeatures,                                                          // 1  FastFeatures
		kRaveAdvertisedVendorID,                                                   // 2  VendorID
		kRaveAdvertisedEngineID,                                                   // 3  EngineID
		kRaveAdvertisedRevision,                                                   // 4  Revision
		kEngineASCIINameLength,                                                    // 5  ASCIINameLength
		0,                                                                         // 6  ASCIIName (handled above)
		kRaveAdvertisedTextureMemoryBytes,                                         // 7  TextureMemory
		kRaveAdvertisedTextureMemoryBytes,                                         // 8  FastTextureMemory
		(1u << kQAPixel_ARGB32) | (1u << kQAPixel_RGB32) |
		(1u << kQAPixel_RGB16) | (1u << kQAPixel_CL8),                             // 9  DrawContextPixelTypesAllowed
		(1u << kQAPixel_RGB32),                                                    // 10 DrawContextPixelTypesPreferred
		kSupportedImagePixelTypes,                                                 // 11 TexturePixelTypesAllowed
		(1u << kQAPixel_ARGB32),                                                   // 12 TexturePixelTypesPreferred
		kSupportedImagePixelTypes,                                                 // 13 BitmapPixelTypesAllowed
		(1u << kQAPixel_ARGB32),                                                   // 14 BitmapPixelTypesPreferred
		kAllOptionalFeatures2,                                                     // 15 OptionalFeatures2
		2u,                                                                        // 16 MultiTextureMax
		(uint32)kQAGestalt_NumSelectors                                            // 17 NumSelectors (count of 0..16)
	};

	uint32 val = 0;
	if (selector <= (uint32)kQAGestalt_NumSelectors) {
		val = kGestaltU32[selector];
	} else if (selector == kQATIGestalt_CurrentContext) {
		val = rave_current_draw_context_addr;
	} else if (selector == kQATIGestalt_VRAMBytes) {
		val = kRaveAdvertisedVRAMBytes;
	} else {
		RAVE_VLOG("EngineGestalt: unknown selector %u -> kQANotSupported", selector);
		return kQANotSupported;
	}

	WriteMacInt32(responsePtr, val);
	RAVE_VLOG("EngineGestalt: sel=%u -> 0x%08x", selector, val);
	return kQANoErr;
}

int32 NativeEngineCheckDevice(uint32 devicePtr)
{
	if (!RaveGuestRangeValid(devicePtr, 4u)) {
		return kQAParamErr;
	}
	RAVE_LOG("EngineCheckDevice: device=0x%08x type=%u -> kQANoErr",
			 devicePtr, ReadMacInt32(devicePtr));
	return kQANoErr;
}

uint32_t RaveDispatchHook(uint32_t method_id, uint32_t r3, uint32_t r4,
						  uint32_t r5, uint32_t r6, uint32_t r7, uint32_t r8)
{
	const uint32 args[6] = { r3, r4, r5, r6, r7, r8 };
	const int idx = (int)(method_id - kRaveHookGetFirstEngine);
	if (idx < 0 || idx >= kRaveHookCount) {
		return (uint32)(int32)kQANotSupported;
	}
	// Pass-through hooks where r3 == rave_sentinel_engine maps directly to an engine subop.
	static const uint16_t kHookToEngine[kRaveHookCount] = {
		0, 0, kRaveEngineGestalt, kRaveEngineCheckDevice, 0,
		kRaveEngineTextureNew, kRaveEngineBitmapNew, kRaveEngineColorTableNew,
		0, 0, 0, 0,
		kRaveEngineTextureBindColorTable, kRaveEngineBitmapBindColorTable,
		kRaveEngineTextureDetach, kRaveEngineBitmapDetach,
		kRaveEngineAccessTexture, kRaveEngineAccessTextureEnd,
		kRaveEngineAccessBitmap, kRaveEngineAccessBitmapEnd,
		0, 0
	};
	if (kHookToEngine[idx] != 0) {
		if (r3 == rave_sentinel_engine) {
			return RaveDispatch(kHookToEngine[idx], r4, r5, r6, r7, r8, 0);
		}
		return RaveChainToOriginal(idx, args, (uint32)(int32)kQANotSupported);
	}

	uint32 fallback = (uint32)(int32)kQANotSupported;
	switch (method_id) {
	case kRaveHookGetFirstEngine:
		RAVE_LOG("HOOK: QADeviceGetFirstEngine(device=0x%08x) -> sentinel 0x%08x",
				 r3, rave_sentinel_engine);
		return rave_sentinel_engine;
	case kRaveHookGetNextEngine:
		if (r4 == rave_sentinel_engine) {
			return 0;
		}
		fallback = 0;
		break;
	case kRaveHookEngineEnable:
		if (RaveEngineEnableHandledByNative(r3, r4)) {
			return kQANoErr;
		}
		break;
	case kRaveHookEngineDisable:
		if (RaveEngineEnableHandledByNative(r3, r4)) {
			const DMCModeSnapshot *snap = dmc_current_snapshot();
			if (snap && snap->active_owner == (uint32_t)kDMCOwnerRAVE) {
				(void)dmc_set_active_owner(kDMCOwnerQuickDraw);
			}
			return kQANoErr;
		}
		break;
	case kRaveHookDrawContextNew:
		if (r6 == rave_sentinel_engine) {
			if (!RaveGuestRangeValid(r8, 4u)) {
				return (uint32)(int32)kQAParamErr;
			}
			uint32 ctx;
			if (!rave_ctx_free_list.empty()) {
				ctx = rave_ctx_free_list.back();
				rave_ctx_free_list.pop_back();
			} else {
				ctx = SheepMem::ReserveProc(4 + 4 + kRaveDrawMethodCount * 4);
				if (ctx == 0) {
					WriteMacInt32(r8, 0);
					return (uint32)(int32)kQAError;
				}
			}
			int32 err = NativeDrawPrivateNew(ctx, r3, r4, r5, r7);
			if (err != kQANoErr) {
				rave_ctx_free_list.push_back(ctx);
				WriteMacInt32(r8, 0);
				return (uint32)err;
			}
			WriteMacInt32(r8, ctx);
			return kQANoErr;
		}
		break;
	case kRaveHookDrawContextDelete: {
		if (r3 == 0) {
			return 0;
		}
		uint32 handle = ReadMacInt32(r3 + 0);
		RaveDrawPrivate *ctx = RaveGetContext(handle);
		if (ctx && ctx->drawContextAddr == r3) {
			NativeDrawPrivateDelete(handle);
			return kQANoErr;
		}
		if (SheepMem::Contains(r3)) {
			return kQANoErr;
		}
		fallback = kQANoErr;
		break;
	}
	case kRaveHookTextureDelete:
	case kRaveHookBitmapDelete:
	case kRaveHookColorTableDelete: {
		uint32_t resHandle = RaveResourceFindByAddr(r4);
		if (resHandle != 0) {
			RaveResourceFree(resHandle);
			return kQANoErr;
		}
		if (r3 == rave_sentinel_engine) {
			return kQANoErr;
		}
		fallback = kQANoErr;
		break;
	}
	default:
		return (uint32)(int32)kQANotSupported;
	}
	return RaveChainToOriginal(idx, args, fallback);
}


//  Allocate a PPC Gestalt callback that returns a fixed value.
//
//  Creates a TVECT in SheepMem with PPC code implementing:
//    pascal OSErr SelectorFunction(OSType selector, long *response)
//  that writes `value` to *response and returns noErr.
static uint32 AllocateGestaltCallback(uint32 value)
{
	// 28 bytes: 8-byte TVECT header + 5 PPC instructions (20 bytes)
	uint32 base = SheepMem::ReserveProc(28);
	uint32 code = base + 8;

	// TVECT header
	WriteMacInt32(base, code);      // code_ptr
	WriteMacInt32(base + 4, 0);     // TOC (unused)

	// PPC ABI: r3 = selector, r4 = response pointer
	const uint32 r3 = 3, r4 = 4, r5 = 5;

	// lis r5, value_hi
	WriteMacInt32(code + 0, 0x3C000000 | (r5 << 21) | ((value >> 16) & 0xFFFF));
	// ori r5, r5, value_lo
	WriteMacInt32(code + 4, 0x60000000 | (r5 << 21) | (r5 << 16) | (value & 0xFFFF));
	// stw r5, 0(r4) -- *response = value
	WriteMacInt32(code + 8, 0x90000000 | (r5 << 21) | (r4 << 16));
	// li r3, 0 -- return noErr
	WriteMacInt32(code + 12, 0x38000000 | (r3 << 21));
	// blr
	WriteMacInt32(code + 16, 0x4E800020);

	// Wrap the TVECT in a Mixed Mode RoutineDescriptor (SelectorFunctionUPP)
	// so Gestalt Manager's CallUniversalProc invokes it as PowerPC code.
	const uint32 kUppSelectorFunctionProcInfo = 0x000003E0; // pascal OSErr(OSType, long *)
	uint32 desc = SheepMem::ReserveProc((uint32)sizeof(RoutineDescriptor));
	Mac_memset(desc, 0, sizeof(RoutineDescriptor));
	WriteMacInt16(desc + (uint32)offsetof(RoutineDescriptor, goMixedModeTrap), 0xAAFE);
	WriteMacInt8 (desc + (uint32)offsetof(RoutineDescriptor, version), 7);
	WriteMacInt32(desc + (uint32)offsetof(RoutineDescriptor, routineRecords) +
				  (uint32)offsetof(RoutineRecord, procInfo), kUppSelectorFunctionProcInfo);
	WriteMacInt8 (desc + (uint32)offsetof(RoutineDescriptor, routineRecords) +
				  (uint32)offsetof(RoutineRecord, ISA), 1);
	WriteMacInt16(desc + (uint32)offsetof(RoutineDescriptor, routineRecords) +
				  (uint32)offsetof(RoutineRecord, routineFlags), 4);
	WriteMacInt32(desc + (uint32)offsetof(RoutineDescriptor, routineRecords) +
				  (uint32)offsetof(RoutineRecord, procDescriptor), base);

	return desc;
}


// RaveRegisterEngine - Locate QARegisterEngine in QuickDraw 3D RAVE,
// register our EngineGetMethod TVECT, and install manager hooks.
static bool rave_registered = false;
static bool rave_reg_in_progress = false;
static bool rave_hooks_installed = false;

static const char *const kRaveLibNames[] = {
	"\031QuickDraw\xAA 3D Accelerator",  // CFM fragment name
	"\022QuickDraw\xAA 3D RAVE",          // file name
	"\022QuickDraw3DRAVELib",              // stub library name
	NULL
};

// DMC mode-exit callback: drop cached overlay so RAVE doesn't pin a stale
// allocation across a display mode switch.
static int32_t RaveOnModeExit(const struct DMCModeSnapshot *, void *)
{
	rave_release_overlay_for_detach();
	return 0;
}

static bool rave_resource_handlers_registered = false;

static void RaveRegisterResourceHandlers(void)
{
	if (rave_resource_handlers_registered) {
		return;
	}
	struct DMCSubscriber sub = { "rave", RaveOnModeExit, NULL, NULL };
	int32_t err = dmc_subscribe(&sub);
	if (err == kDMCNoErr || err == kDMCErrSubscriberAlreadyRegistered) {
		rave_resource_handlers_registered = true;
	}
}

void RaveRegisterEngine(void)
{
	// Separate guards: rave_registered latches after full success (allowing accRun
	// retries if CFM hasn't loaded RAVE yet), while rave_reg_in_progress blocks
	// re-entrancy from FindLibSymbol -> CFM -> VideoInstallAccel.
	if (rave_registered) {
		return;
	}
	if (rave_reg_in_progress) {
		RAVE_LOG("RaveRegisterEngine() skipped (re-entrant call)");
		return;
	}
	rave_reg_in_progress = true;

	RAVE_LOG("RaveRegisterEngine() called");

	// ---- Step 0: Subscribe to DMC mode-exit events ----
	RaveRegisterResourceHandlers();

	// Step 1: Cache all FindLibSymbol lookups before any CallMacOS, since CFM
	// fragment loading during FindLibSymbol can clobber an active CallMacOS frame.
	uint32 qa_register = 0;
	for (int i = 0; kRaveLibNames[i] != NULL; i++) {
		qa_register = FindLibSymbol(kRaveLibNames[i], "\020QARegisterEngine");
		if (qa_register != 0) {
			break;
		}
	}
	if (qa_register == 0) {
		rave_reg_in_progress = false;
		return;
	}
	uint32 new_gestalt_tvect = FindLibSymbol("\014InterfaceLib", "\012NewGestalt");

	// Step 2: Register engine with QARegisterEngine(engineGetMethod)
	uint32 engine_get_method_tvect = rave_method_tvects[kRaveEngineGetMethod];
	if (engine_get_method_tvect == 0) {
		rave_reg_in_progress = false;
		return;
	}
	typedef int32 (*qa_register_t)(uint32);
	int32 err = (int32)CallMacOS1(qa_register_t, qa_register, engine_get_method_tvect);
	if (err != kQANoErr) {
		RAVE_LOG("engine registration failed with error %d", err);
		rave_reg_in_progress = false;
		return;
	}

	// Step 3: Register 'rave' (1.6) and 'qd3x' (hardware extensions) Gestalt selectors
	if (new_gestalt_tvect) {
		typedef int16 (*new_gestalt_t)(uint32, uint32);
		static const struct { uint32 sel; uint32 val; } kGestalts[2] = {
			{ FOURCC('r', 'a', 'v', 'e'), 0x00010600 },
			{ FOURCC('q', 'd', '3', 'x'), 0x00000001 },
		};
		static uint32 s_gestalt_cbs[2] = { 0, 0 };
		for (int i = 0; i < 2; i++) {
			if (s_gestalt_cbs[i] == 0) {
				s_gestalt_cbs[i] = AllocateGestaltCallback(kGestalts[i].val);
			}
			(void)CallMacOS2(new_gestalt_t, new_gestalt_tvect, kGestalts[i].sel, s_gestalt_cbs[i]);
		}
	}

	// Step 4: Hook RAVE enumeration/resource APIs (QARegisterEngine lacks CFM's
	// ZgLoadingSharedLibrary context here, so our sentinel engine isn't added to
	// the manager's internal list without these hooks).
	if (!RaveInstallHooks()) {
		rave_reg_in_progress = false;
		return;
	}

	rave_registered = true;
	rave_reg_in_progress = false;
	RAVE_LOG("init complete");
}


// Patch RAVE manager API entry points to route our sentinel engine to native
// handlers and chain other engines back to the original implementations.
static bool RaveInstallHooks(void)
{
	if (rave_hooks_installed) {
		return true;
	}

	// Order matches kRaveHookGetFirstEngine + i; indices >= 16 are RAVE 1.6-only (optional).
	static const char *const kHookSyms[kRaveHookCount] = {
		"\026QADeviceGetFirstEngine",  "\025QADeviceGetNextEngine",
		"\017QAEngineGestalt",         "\023QAEngineCheckDevice",
		"\020QADrawContextNew",        "\014QATextureNew",
		"\013QABitmapNew",             "\017QAColorTableNew",
		"\023QADrawContextDelete",     "\017QATextureDelete",
		"\016QABitmapDelete",          "\022QAColorTableDelete",
		"\027QATextureBindColorTable", "\026QABitmapBindColorTable",
		"\017QATextureDetach",         "\016QABitmapDetach",
		"\017QAAccessTexture",         "\022QAAccessTextureEnd",
		"\016QAAccessBitmap",          "\021QAAccessBitmapEnd",
		"\016QAEngineEnable",          "\017QAEngineDisable",
	};
	const int kRequiredHookCount = 16;
	uint32 orig_tvects[kRaveHookCount] = {};

	bool all_found = false;
	for (int lib = 0; kRaveLibNames[lib] != NULL; lib++) {
		memset(orig_tvects, 0, sizeof(orig_tvects));
		bool found_required = true;
		for (int i = 0; i < kRaveHookCount; i++) {
			uint32 tvect = FindLibSymbol(kRaveLibNames[lib], kHookSyms[i]);
			if (tvect == 0) {
				if (i < kRequiredHookCount) {
					found_required = false;
					break;
				}
				continue;
			}
			orig_tvects[i] = tvect;
		}
		if (found_required) {
			all_found = true;
			break;
		}
	}
	if (!all_found) {
		RAVE_LOG("FAILED to find core enumeration APIs, hooks NOT installed");
		return false;
	}

	const uint32 r11 = 11;
	for (int i = 0; i < kRaveHookCount; i++) {
		uint32 orig_tvect = orig_tvects[i];
		uint32 hook_tvect = rave_method_tvects[kRaveHookGetFirstEngine + i];
		if (orig_tvect == 0 || hook_tvect == 0) {
			continue;
		}
		uint32 orig_code = ReadMacInt32(orig_tvect);
		uint32 hook_code = ReadMacInt32(hook_tvect);
		RaveHookPatchInfo &p = rave_hook_patches[i];
		p.orig_tvect = orig_tvect;
		p.orig_code  = orig_code;
		for (int j = 0; j < 4; j++) {
			p.saved_instr[j] = ReadMacInt32(orig_code + j * 4);
		}
		p.hook_instr[0] = 0x3C000000 | (r11 << 21) | ((hook_code >> 16) & 0xFFFF); // lis r11, hi
		p.hook_instr[1] = 0x60000000 | (r11 << 21) | (r11 << 16) | (hook_code & 0xFFFF); // ori r11, lo
		p.hook_instr[2] = 0x7C0903A6 | (r11 << 21); // mtctr r11
		p.hook_instr[3] = 0x4E800420;               // bctr
		p.active = true;
		WritePatchedInstructions(orig_code, p.hook_instr);
	}

	RAVE_LOG("enumeration hooks installed, sentinel engine at 0x%08x", rave_sentinel_engine);
	rave_hooks_installed = true;
	return true;
}


// Restore original 16 bytes at each patched RAVE API entry point and mark
// patches inactive so a post-reboot RaveInstallHooks re-patches the fresh copy.
static void RaveUninstallHooks(void)
{
	for (int i = 0; i < kRaveHookCount; i++) {
		RaveHookPatchInfo &info = rave_hook_patches[i];
		if (!info.active) {
			continue;
		}
		WritePatchedInstructions(info.orig_code, info.saved_instr);
		info.active = false;
	}
	rave_hooks_installed = false;
}


// Unwind guest-facing RAVE registration/resources on soft reboot so accRun
// re-registers into the freshly loaded RAVE manager (DMC subscriber persists).
void RaveResetForReboot(void)
{
	if (rave_hooks_installed) {
		RaveUninstallHooks();
	}
	RaveResetContextsForReboot();
	for (int i = 0; i < RAVE_MAX_RESOURCES; i++) {
		RaveResourceFreeInternal((uint32_t)(i + 1), false);
	}
	const DMCModeSnapshot *snap = dmc_current_snapshot();
	if (snap && snap->active_owner == kDMCOwnerRAVE) {
		dmc_set_active_owner(kDMCOwnerQuickDraw);
	}
	rave_registered      = false;
	rave_reg_in_progress = false;
}


//  ATI RaveExtFuncs: textureUpdate
//
//  Re-uploads texture contents for an already-allocated texture.
//  Maps ATI-specific pixel types (1000-1003) to standard equivalents,
//  then uses existing ConvertPixels + queued RaveUploadMipLevel infrastructure.

int32_t NativeATITextureUpdate(uint32_t, uint32_t pixelType, uint32_t imagesAddr, uint32_t textureAddr)
{
	RaveResourceEntry *entry = RaveLookupResource(textureAddr, kRaveResourceTexture);
	if (!entry) {
		RAVE_LOG("ATITextureUpdate: texture not found at 0x%08x", textureAddr);
		return kQAError;
	}
	if (pixelType == kQATIPixel_YUV422) {
		RAVE_LOG("ATITextureUpdate: YUV422 pixel type not supported, skipping update");
		return kQANoErr;
	}

	RaveValidatedImage img = {};
	if (!RaveReadValidatedImage(imagesAddr, pixelType, &img) ||
		img.width != entry->width || img.height != entry->height) {
		RAVE_LOG("ATITextureUpdate: invalid image params %ux%u (tex %ux%u) rb=%u buf=0x%08x",
				 img.width, img.height, entry->width, entry->height, img.rowBytes, img.pixmap);
		return kQAError;
	}

	if (!RaveConvertAndUploadDirectPixels(entry, pixelType, img.pixmap, img.rowBytes,
										  true, false)) {
		RAVE_LOG("ATITextureUpdate: unsupported pixel type %u", pixelType);
		return kQAError;
	}
	entry->pixel_type = pixelType;
	entry->row_bytes = img.rowBytes;
	entry->detached = true;
	entry->pixmap_mac_addr = 0;
	const uint32_t neededBytes = (uint32_t)img.imgBytes;
	if (entry->cpu_pixel_mac_addr != 0) {
		RaveReallocGuestBuffer(&entry->cpu_pixel_mac_addr, &entry->cpu_pixel_data,
							   &entry->cpu_pixel_data_size, neededBytes);
	} else if (entry->cpu_pixel_data != NULL) {
		delete[] entry->cpu_pixel_data;
		entry->cpu_pixel_data = NULL;
		entry->cpu_pixel_data_size = 0;
	}
	if (entry->cpu_pixel_data && entry->cpu_pixel_mac_addr &&
		neededBytes <= entry->cpu_pixel_data_size) {
		Host2Mac_memcpy(entry->cpu_pixel_mac_addr, Mac2HostAddr(img.pixmap), neededBytes);
		if (!entry->gpu_texture) {
			entry->pixmap_mac_addr = entry->cpu_pixel_mac_addr;
		}
	}

	RAVE_LOG("ATITextureUpdate: updated texture 0x%08x (%ux%u, pixelType=%u)",
			 textureAddr, img.width, img.height, pixelType);
	return kQANoErr;
}
#endif // ENABLE_GFXACCEL
