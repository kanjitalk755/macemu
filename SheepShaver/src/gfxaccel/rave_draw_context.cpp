// rave_draw_context.cpp - RAVE draw context lifecycle and state management
// (C) 2026 Sierra Burkhart (sierra760)
// SPDX-License-Identifier: GPL-2.0-or-later

#include "sysdeps.h"
#ifdef ENABLE_GFXACCEL
#include "cpu_emulation.h"

SS_NS_USING
#include "macos_util.h"
#include "rave_engine.h"
#include "rave_renderer.h"

// QuickDraw PixMap and GDevice field offsets
#define DSP_MAINDEVICE_PIXMAP_OFF_PIXELSIZE   32
#define GDEVICE_OFF_PMAP                      0x16

// Context table (1-based handles, max RAVE_MAX_CONTEXTS)
static RaveDrawPrivate *context_table[RAVE_MAX_CONTEXTS] = {};

static int rave_context_count = 0;
uint32_t rave_current_draw_context_addr = 0;

RaveDrawPrivate *RaveGetContext(uint32 handle)
{
	if (handle == 0 || handle > RAVE_MAX_CONTEXTS) {
		return NULL;
	}
	return context_table[handle - 1];
}

static uint32_t AllocContextHandle(RaveDrawPrivate *ctx)
{
	// Find a free slot
	for (int i = 0; i < RAVE_MAX_CONTEXTS; i++) {
		if (context_table[i] == NULL) {
			context_table[i] = ctx;
			return (uint32_t)(i + 1);
		}
	}
	return 0;  // No free slots
}

static void FreeContextHandle(uint32_t handle)
{
	if (handle > 0 && handle <= RAVE_MAX_CONTEXTS) {
		context_table[handle - 1] = NULL;
	}
}

void RaveResetContextsForReboot(void)
{
	for (int i = 0; i < RAVE_MAX_CONTEXTS; i++) {
		RaveDrawPrivate *ctx = context_table[i];
		if (ctx != NULL) {
			const uint32_t addr = ctx->drawContextAddr;
			RaveReleaseRendererResources(ctx, true);
			delete ctx;
			context_table[i] = NULL;
			RaveRecycleDrawContextAddr(addr);
		}
	}
	rave_context_count = 0;
	rave_current_draw_context_addr = 0;
	RaveResetRendererForReboot();
}

static uint32_t RaveDeviceDrawBufferPixelType(uint32_t deviceAddr)
{
	// NULL TQADevice defaults to ATI RAGE's 16-bit 1555 draw buffer (e.g.
	// MechWarrior 2 software-draws its HUD as big-endian 555 regardless of
	// screen depth).
	if (!deviceAddr) {
		return kQAPixel_RGB16;
	}

	const uint32_t deviceType = ReadMacInt32(deviceAddr + kRaveDeviceOff_Type);
	if (deviceType == kRaveDeviceTypeMemory) {
		const uint32_t pixelType = ReadMacInt32(deviceAddr + kRaveDeviceOff_MemoryPixelType);
		return (pixelType == kQAPixel_RGB32 || pixelType == kQAPixel_ARGB32)
			? kQAPixel_RGB32 : kQAPixel_RGB16;
	}
	if (deviceType != kRaveDeviceTypeGDevice) {
		return kQAPixel_RGB16;
	}

	const uint32_t gdeviceH = ReadMacInt32(deviceAddr + kRaveDeviceOff_GDeviceHandle);
	const uint32_t gdevice = gdeviceH ? ReadMacInt32(gdeviceH) : 0;
	const uint32_t pixMapH = gdevice ? ReadMacInt32(gdevice + GDEVICE_OFF_PMAP) : 0;
	const uint32_t pixMap = pixMapH ? ReadMacInt32(pixMapH) : 0;
	if (!pixMap) {
		return kQAPixel_RGB16;
	}
	const uint16_t pixelSize = (uint16_t)ReadMacInt16(
		pixMap + DSP_MAINDEVICE_PIXMAP_OFF_PIXELSIZE);
	return pixelSize == 32 ? kQAPixel_RGB32 : kQAPixel_RGB16;
}

// State defaults per RAVE spec (ctx is already value-initialized to 0)
static void InitStateDefaults(RaveDrawPrivate *ctx, uint32 flags)
{
	ctx->state[kQATag_ZFunction].i = (flags & kQAContext_NoZBuffer) ? 0 : 1;
	ctx->state[kQATag_Width].f = 1.0f;
	// 24-bit fixed-point GL depth buffer: two depth steps for coplanar decals
	// (z' = z * ZMinScale + ZMinOffset).
	ctx->state[kQATag_ZMinOffset].f = -2.0f / 16777215.0f;
	ctx->state[kQATag_ZMinScale].f = 1.0f;
	ctx->state[kQATag_Antialias].i = 0;           // Off (not implemented)
	ctx->state[kQATag_CSGTag].i = 0xFFFFFFFF;     // None
	ctx->state[kQATag_FogEnd].f = 1.0f;
	ctx->state[kQATag_FogDensity].f = 1.0f;
	ctx->state[kQATag_FogMaxDepth].f = 1.0f;
	ctx->state[kQATag_ChannelMask].i = 0xF;       // RGBA
	ctx->state[kQATag_ZBufferMask].i = 1;         // enabled
	ctx->state[kQATag_MipmapBias].f = 0.5f;
	ctx->state[kQATag_MultiTextureMipmapBias].f = 0.5f;
	ctx->state[kQATag_MultiTextureFactor].f = 0.5f;
	ctx->state[kQATag_BitmapScale_x].f = 1.0f;
	ctx->state[kQATag_BitmapScale_y].f = 1.0f;
	ctx->state[kQATagGL_ScissorXMax].i = ctx->width;
	ctx->state[kQATagGL_ScissorYMax].i = ctx->height;
	ctx->state[kQATagGL_BlendSrc].i = 1;          // GL_ONE
	ctx->state[kQATagGL_LinePattern].i = 0xFFFF;  // solid
	ctx->state[kQATagGL_DepthBG].f = 1.0f;
	for (int i = kQATagGL_AreaPattern0; i <= kQATagGL_AreaPattern31; i++) {
		ctx->state[i].i = 0xFFFFFFFF;
	}
	ctx->state[kQATagGL_LinePatternFactor].i = 1;

	ctx->ati_state[kRaveATIUnrealTournamentProbeIndex].i = kRaveATIRage128RendererID;
	ctx->ati_state[kRaveATIDepthWriteEnableIndex].i = 1u;
}

//  NativeDrawPrivateNew - Create a new draw context
//
//  PPC args: r3=drawContext, r4=device, r5=rect, r6=clip, r7=flags
//  Returns TQAError (0 = success)
int32 NativeDrawPrivateNew(uint32 drawContextAddr, uint32 deviceAddr,
						   uint32 rectAddr, uint32, uint32 flags)
{
	if (drawContextAddr == 0 || !RaveGuestRangeValid(rectAddr, 16u)) {
		RAVE_LOG("DrawPrivateNew: invalid drawContext=0x%08x or rect=0x%08x",
				 drawContextAddr, rectAddr);
		return kQAParamErr;
	}

	// Read TQARect from Mac memory (DDK struct order: left, right, top, bottom)
	int32 left   = (int32)ReadMacInt32(rectAddr + 0);
	int32 right  = (int32)ReadMacInt32(rectAddr + 4);
	int32 top    = (int32)ReadMacInt32(rectAddr + 8);
	int32 bottom = (int32)ReadMacInt32(rectAddr + 12);
	int64_t width64  = (int64_t)right - (int64_t)left;
	int64_t height64 = (int64_t)bottom - (int64_t)top;
	if (width64 <= 0 || height64 <= 0 || width64 > 16384 || height64 > 16384) {
		RAVE_LOG("DrawPrivateNew: invalid rect (%d,%d,%d,%d) size=%lldx%lld",
				 left, top, right, bottom, (long long)width64, (long long)height64);
		return kQAParamErr;
	}

	// Allocate value-initialized (zeroed) RaveDrawPrivate on native heap
	RaveDrawPrivate *ctx = new RaveDrawPrivate();

	// Store dimensions and flags
	ctx->left   = left;
	ctx->top    = top;
	ctx->width  = right - left;
	ctx->height = bottom - top;
	ctx->flags  = flags;
	ctx->drawContextAddr = drawContextAddr;
	// Resolve the CPU image-buffer format NOW: clients may pass a
	// stack-allocated TQADevice (MechWarrior 2 does), so the struct is only
	// guaranteed valid during this call.
	ctx->noticePixelType = RaveDeviceDrawBufferPixelType(deviceAddr);

	// Initialize state defaults per RAVE spec
	InitStateDefaults(ctx, flags);

	// Register in context table
	uint32_t handle = AllocContextHandle(ctx);
	if (handle == 0) {
		RAVE_LOG("DrawPrivateNew: no free context slots (all %d occupied)", RAVE_MAX_CONTEXTS);
		delete ctx;
		return kQAError;
	}

	// Write handle at +0, TQAVersion (kQAVersion_1_6 = 4) at +4, and 35 method TVECTs at +8..
	WriteMacInt32(drawContextAddr + 0, handle);
	WriteMacInt32(drawContextAddr + 4, 4);
	for (int i = 0; i < kRaveDrawMethodCount; i++) {
		WriteMacInt32(drawContextAddr + 8 + i * 4, rave_method_tvects[i]);
	}

	rave_context_count++;

	// Initialize per-context renderer resources (also creates/updates the overlay).
	RaveInitRendererResources(ctx);
	if (!ctx->renderer) {
		WriteMacInt32(drawContextAddr + 0, 0);
		FreeContextHandle(handle);
		rave_context_count--;
		delete ctx;
		return kQAError;
	}

	RAVE_LOG("DrawPrivateNew: handle=%d size=%dx%d contexts=%d",
			 handle, ctx->width, ctx->height, rave_context_count);

	// Track the most recent draw context for EngineGestalt(kQATIGestalt_CurrentContext)
	rave_current_draw_context_addr = drawContextAddr;

	return kQANoErr;
}


//  NativeDrawPrivateDelete - Destroy a draw context
//
//  PPC args: r3 = drawPrivate handle (value from TQADrawContext.drawPrivate)
//  Returns void (we return 0 in gpr(3))
int32 NativeDrawPrivateDelete(uint32 drawPrivateHandle)
{
	RAVE_LOG("DrawPrivateDelete: handle=%d", drawPrivateHandle);

	RaveDrawPrivate *ctx = RaveGetContext(drawPrivateHandle);
	if (!ctx) {
		RAVE_LOG("DrawPrivateDelete: invalid handle %d", drawPrivateHandle);
		return kQANoErr;
	}

	// Free engine-owned ATI ext-funcs table if allocated
	if (ctx->ati_ext_funcs_owned_mac != 0) {
		if (RAMBaseHost != NULL) {
			Mac_sysfree(ctx->ati_ext_funcs_owned_mac);
		}
		ctx->ati_ext_funcs_owned_mac = 0;
	}

	// Release renderer resources before freeing context
	RaveReleaseRendererResources(ctx);

	const uint32 deletedDrawCtxAddr = ctx->drawContextAddr;
	FreeContextHandle(drawPrivateHandle);
	delete ctx;
	rave_context_count--;

	if (deletedDrawCtxAddr != 0 && RAMBaseHost != NULL) {
		WriteMacInt32(deletedDrawCtxAddr + 0, 0);
	}
	RaveRecycleDrawContextAddr(deletedDrawCtxAddr);

	// Overlay lifetime is scoped to the display mode (released via DMC on_mode_exit
	// in RaveOnModeExit) to avoid black flashes on scene transitions.

	// Clamp for safety and avoid dangling rave_current_draw_context_addr
	if (rave_context_count <= 0) {
		rave_context_count = 0;
		rave_current_draw_context_addr = 0;
	} else if (rave_current_draw_context_addr == deletedDrawCtxAddr) {
		rave_current_draw_context_addr = 0;
		for (int i = 0; i < RAVE_MAX_CONTEXTS; i++) {
			if (context_table[i] != NULL) {
				rave_current_draw_context_addr = context_table[i]->drawContextAddr;
				break;
			}
		}
	}

	RAVE_LOG("DrawPrivateDelete: done, contexts=%d", rave_context_count);
	return kQANoErr;
}


//  State management helpers
//
//  All state methods receive drawContextAddr (Mac address of TQADrawContext),
//  read the drawPrivate handle from offset 0, and look up the native context.
RaveDrawPrivate *RaveGetContextFromDrawAddr(uint32_t drawContextAddr)
{
	if (drawContextAddr == 0) {
		return NULL;
	}
	uint32 handle = ReadMacInt32(drawContextAddr + 0);
	return RaveGetContext(handle);
}


static void WriteATIRaveExtFuncsTable(uint32 ptr)
{
	for (uint32 slot = 0; slot < kRaveATIRaveExtFuncsKnownSlotCount; slot++) {
		WriteMacInt32(ptr + slot * 4, rave_method_tvects[kRaveATIClearDrawBuffer + slot]);
	}
}

static uint32 EnsureATIRaveExtFuncsTable(RaveDrawPrivate *ctx)
{
	uint32 ptr = ctx->ati_state[kRaveATIRaveExtFuncsIndex].i;
	if (ptr == 0) {
		ptr = Mac_sysalloc(kRaveATIRaveExtFuncsEntryCount * 4);
		if (ptr == 0) {
			return 0;
		}
		ctx->ati_state[kRaveATIRaveExtFuncsIndex].i = ptr;
		ctx->ati_ext_funcs_owned_mac = ptr;
		for (uint32 slot = kRaveATIRaveExtFuncsKnownSlotCount;
			 slot < kRaveATIRaveExtFuncsEntryCount; slot++) {
			WriteMacInt32(ptr + slot * 4, rave_method_tvects[kRaveATIStub]);
		}
	}
	WriteATIRaveExtFuncsTable(ptr);
	return ptr;
}

// Store an int (kind=0), float (kind=1), or ptr (kind=2) state value.
int32_t RaveSetStateWord(uint32_t drawContextAddr, uint32_t tag, uint32_t value, int kind)
{
	RaveDrawPrivate *ctx = RaveGetContextFromDrawAddr(drawContextAddr);
	if (!ctx) {
		return kQAError;
	}

	if (tag >= kRaveATIPrivateTagBase) {
		uint32_t ati_idx = tag - kRaveATIPrivateTagBase;
		if (kind == 2 && ati_idx == kRaveATIRaveExtFuncsIndex) {
			if (!RaveGuestRangeValid(value, kRaveATIRaveExtFuncsKnownSlotCount * 4u)) {
				return kQAParamErr;
			}
			WriteATIRaveExtFuncsTable(value);
			if (ctx->ati_ext_funcs_owned_mac != 0 && ctx->ati_ext_funcs_owned_mac != value) {
				if (RAMBaseHost != NULL) {
					Mac_sysfree(ctx->ati_ext_funcs_owned_mac);
				}
				ctx->ati_ext_funcs_owned_mac = 0;
			}
			ctx->ati_state[kRaveATIRaveExtFuncsIndex].i = value;
			return kQANoErr;
		}
		if (ati_idx < RAVE_ATI_TAG_COUNT) {
			uint32 oldVal = ctx->ati_state[ati_idx].i;
			ctx->ati_state[ati_idx].i = value;
			if (kind != 2) {
				const bool isAtiFog = ati_idx >= kRaveATIFogModeIndex && ati_idx <= kRaveATIFogEndIndex;
				if (oldVal != value && (ati_idx == kRaveATIDepthWriteEnableIndex || isAtiFog)) {
					ctx->dirty_flags |= 1;
				}
				if (isAtiFog && !ctx->ati_fog_active) {
					ctx->ati_fog_active = true;
					ctx->dirty_flags |= 1;
				}
			}
		}
		return kQANoErr;
	}
	if (tag >= RAVE_MAX_TAG) {
		return kQANoErr;
	}
	// ZMinOffset/ZMinScale are read-only engine metrics; ignore client float writes.
	if (kind == 1 && (tag == kQATag_ZMinOffset || tag == kQATag_ZMinScale)) {
		return kQANoErr;
	}

	uint32 oldVal = ctx->state[tag].i;
	ctx->state[tag].i = value;
	if (oldVal != value) {
		ctx->dirty_flags |= (1u << (tag & 31));
	}
	if (kind == 0 && tag == kQATag_FogMode && value != 0 && ctx->ati_fog_active) {
		ctx->ati_fog_active = false;
		ctx->dirty_flags |= 1;
	}
	return kQANoErr;
}

uint32_t RaveGetStateWord(uint32_t drawContextAddr, uint32_t tag, bool isPtr)
{
	RaveDrawPrivate *ctx = RaveGetContextFromDrawAddr(drawContextAddr);
	if (!ctx) {
		return 0;
	}
	if (tag >= kRaveATIPrivateTagBase) {
		uint32_t ati_idx = tag - kRaveATIPrivateTagBase;
		if (isPtr && ati_idx == kRaveATIRaveExtFuncsIndex) {
			return EnsureATIRaveExtFuncsTable(ctx);
		}
		return (ati_idx < RAVE_ATI_TAG_COUNT) ? ctx->ati_state[ati_idx].i : 0;
	}
	return (tag < RAVE_MAX_TAG) ? ctx->state[tag].i : 0;
}
#endif // ENABLE_GFXACCEL
