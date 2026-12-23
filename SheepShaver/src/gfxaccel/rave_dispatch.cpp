// rave_dispatch.cpp - RAVE PPC-to-native thunks and sub-opcode dispatch
// (C) 2026 Sierra Burkhart (sierra760)
// SPDX-License-Identifier: GPL-2.0-or-later

#include "sysdeps.h"
#ifdef ENABLE_GFXACCEL
#include "cpu_emulation.h"
#include "thunks.h"
#include "rave_engine.h"
#include "rave_renderer.h"
#include "gfx_log.h"

#if ACCEL_LOGGING_ENABLED
bool rave_logging_enabled = accel_log_subsystem_on("rave");
#endif

// Storage for TVECT addresses, scratch word, and sentinel engine handle
uint32_t rave_method_tvects[RAVE_MAX_SUBOPCODE];
uint32_t rave_scratch_addr = 0;
uint32_t rave_sentinel_engine = 0;

// Allocate a 32-byte PPC TVECT thunk in SheepMem: {code_ptr, 0} followed by
// lis/ori r11=scratch, li r12=method_id, stw r12,0(r11), NATIVE_RAVE_DISPATCH, blr.
// Uses volatile r11/r12 (never r0 as stw base), preserving argument regs r3-r10.
static uint32 AllocateRaveTVECT(int method_id, uint32 rave_opcode)
{
	uint32 scratch_hi = (rave_scratch_addr >> 16) & 0xFFFF;
	uint32 scratch_lo = rave_scratch_addr & 0xFFFF;
	uint32 base = SheepMem::ReserveProc(32);
	uint32 code = base + 8;

	WriteMacInt32(base + 0, code);
	WriteMacInt32(base + 4, 0);

	const uint32 r11 = 11, r12 = 12;
	WriteMacInt32(code + 0,  0x3C000000 | (r11 << 21) | scratch_hi);
	WriteMacInt32(code + 4,  0x60000000 | (r11 << 21) | (r11 << 16) | scratch_lo);
	WriteMacInt32(code + 8,  0x38000000 | (r12 << 21) | (method_id & 0xFFFF));
	WriteMacInt32(code + 12, 0x90000000 | (r12 << 21) | (r11 << 16));
	WriteMacInt32(code + 16, rave_opcode);
	WriteMacInt32(code + 20, 0x4E800020);
	return base;
}

void RaveThunksInit(void)
{
	rave_scratch_addr = SheepMem::Reserve(32);
	WriteMacInt32(rave_scratch_addr, 0);

	uint32 rave_opcode = NativeOpcode(NATIVE_RAVE_DISPATCH);
	memset(rave_method_tvects, 0, sizeof(rave_method_tvects));

	static const struct { int base; int count; } kRanges[] = {
		{ 0,                         kRaveDrawMethodCount },
		{ kRaveEngineDrawPrivateNew, kRaveEngineMethodCount + 1 }, // 100..117 + 118 (GetMethod)
		{ kRaveHookGetFirstEngine,   kRaveHookCount },
		{ kRaveATIClearDrawBuffer,   kRaveATIMethodCount },
	};
	int tvect_count = 0;
	for (const auto &r : kRanges) {
		for (int i = 0; i < r.count; i++) {
			rave_method_tvects[r.base + i] = AllocateRaveTVECT(r.base + i, rave_opcode);
			tvect_count++;
		}
	}
	(void)tvect_count;

	// Sentinel TQAEngine struct in SheepMem: unhooked RAVE manager APIs read
	// engine method TVECTs at +0x10 + tag*4 (header=16, GetMethod at +4).
	const uint32 kSentinelSize = 128;
	const uint32 kMethodTableOffset = 0x10;
	rave_sentinel_engine = SheepMem::Reserve(kSentinelSize);
	uint32 fallback_tvect = rave_method_tvects[kRaveEngineDrawPrivateNew];
	for (uint32 off = 4; off < kSentinelSize; off += 4) {
		WriteMacInt32(rave_sentinel_engine + off, fallback_tvect);
	}
	WriteMacInt32(rave_sentinel_engine + 0, RAVE_ENGINE_MAGIC);
	WriteMacInt32(rave_sentinel_engine + 4, rave_method_tvects[kRaveEngineGetMethod]);
	for (int tag = 0; tag < kRaveEngineMethodCount; tag++) {
		WriteMacInt32(rave_sentinel_engine + kMethodTableOffset + tag * 4,
					  rave_method_tvects[kRaveEngineDrawPrivateNew + tag]);
	}

	RAVE_LOG("RaveThunksInit: allocated %d TVECTs, scratch at 0x%08x, sentinel at 0x%08x",
			 tvect_count, rave_scratch_addr, rave_sentinel_engine);
}

uint32_t RaveDispatch(uint32 method_id, uint32 r3, uint32 r4, uint32 r5,
					  uint32 r6, uint32 r7, uint32 r8)
{
	if (method_id >= kRaveHookGetFirstEngine &&
		method_id < kRaveHookGetFirstEngine + kRaveHookCount) {
		return RaveDispatchHook(method_id, r3, r4, r5, r6, r7, r8);
	}

	switch (method_id) {
	// Draw methods (0-34)
	case kRaveDrawSetFloat:                 return (uint32)RaveSetStateWord(r3, r4, r5, 1);
	case kRaveDrawSetInt:                   return (uint32)RaveSetStateWord(r3, r4, r5, 0);
	case kRaveDrawSetPtr:                   return (uint32)RaveSetStateWord(r3, r4, r5, 2);
	case kRaveDrawGetFloat:
	case kRaveDrawGetInt:                   return RaveGetStateWord(r3, r4, false);
	case kRaveDrawGetPtr:                   return RaveGetStateWord(r3, r4, true);
	case kRaveDrawRenderStart:              return (uint32)NativeRenderStart(r3, r4, r5);
	case kRaveDrawRenderEnd:
	case kRaveDrawSwapBuffers:              return (uint32)NativeRenderEnd(r3, r4);
	case kRaveDrawRenderAbort:              return (uint32)NativeRenderAbort(r3);
	case kRaveDrawFlush:                    return (uint32)NativeFlush(r3);
	case kRaveDrawSync:                     return (uint32)NativeSync(r3);
	case kRaveDrawDrawPoint:                return (uint32)NativeDrawVertexArray(r3, 1, 0, r4, 0, false);
	case kRaveDrawDrawLine:                 return (uint32)NativeDrawLine(r3, r4, r5);
	case kRaveDrawDrawTriGouraud:           return (uint32)NativeDrawTri(r3, r4, r5, r6, r7, false);
	case kRaveDrawDrawTriTexture:           return (uint32)NativeDrawTri(r3, r4, r5, r6, r7, true);
	case kRaveDrawDrawVGouraud:             return (uint32)NativeDrawVertexArray(r3, r4, r5, r6, r7, false);
	case kRaveDrawDrawVTexture:             return (uint32)NativeDrawVertexArray(r3, r4, r5, r6, r7, true);
	case kRaveDrawDrawBitmap:               return (uint32)NativeDrawBitmap(r3, r4, r5);
	case kRaveDrawSubmitVerticesGouraud:    return (uint32)NativeSubmitVertices(r3, r4, r5, false);
	case kRaveDrawSubmitVerticesTexture:    return (uint32)NativeSubmitVertices(r3, r4, r5, true);
	case kRaveDrawDrawTriMeshGouraud:       return (uint32)NativeDrawTriMesh(r3, r4, r5, false);
	case kRaveDrawDrawTriMeshTexture:       return (uint32)NativeDrawTriMesh(r3, r4, r5, true);
	case kRaveDrawSetNoticeMethod:          return (uint32)NativeSetNoticeMethod(r3, r4, r5, r6);
	case kRaveDrawGetNoticeMethod:          return (uint32)NativeGetNoticeMethod(r3, r4, r5, r6);
	case kRaveDrawSubmitMultiTextureVertex: return (uint32)NativeSubmitMultiTextureParams(r3, r4, r5);
	case kRaveDrawClearDrawBuffer:          return (uint32)NativeClearBuffer(r3, r4, r5, false);
	case kRaveDrawClearZBuffer:             return (uint32)NativeClearBuffer(r3, r4, r5, true);
	case kRaveDrawBusy:                     return 0;

	// Engine methods (100-118)
	case kRaveEngineDrawPrivateNew:         return (uint32)NativeDrawPrivateNew(r3, r4, r5, r6, r7);
	case kRaveEngineGetMethod:              return (uint32)NativeEngineGetMethod(r3, r4);
	case kRaveEngineDrawPrivateDelete:      return (uint32)NativeDrawPrivateDelete(r3);
	case kRaveEngineCheckDevice:            return (uint32)NativeEngineCheckDevice(r3);
	case kRaveEngineGestalt:                return (uint32)NativeEngineGestalt(r3, r4);
	case kRaveEngineTextureNew:             return (uint32)NativeEngineImageNew(r3, r4, r5, r6, true);
	case kRaveEngineBitmapNew:              return (uint32)NativeEngineImageNew(r3, r4, r5, r6, false);
	case kRaveEngineTextureDetach:          return (uint32)NativeEngineResourceDetach(r3, kRaveResourceTexture);
	case kRaveEngineBitmapDetach:           return (uint32)NativeEngineResourceDetach(r3, kRaveResourceBitmap);
	case kRaveEngineTextureDelete:
	case kRaveEngineBitmapDelete:
	case kRaveEngineColorTableDelete:       NativeEngineResourceDelete(r3); return kQANoErr;
	case kRaveEngineColorTableNew:          return (uint32)NativeEngineColorTableNew(r3, r4, r5, r6);
	case kRaveEngineTextureBindColorTable:
	case kRaveEngineBitmapBindColorTable:   return (uint32)NativeEngineBindColorTable(r3, r4);
	case kRaveEngineAccessTexture:          return (uint32)NativeEngineAccessResource(r3, kRaveResourceTexture, r6);
	case kRaveEngineAccessTextureEnd:       return (uint32)NativeEngineAccessResourceEnd(r3, kRaveResourceTexture);
	case kRaveEngineAccessBitmap:           return (uint32)NativeEngineAccessResource(r3, kRaveResourceBitmap, r5);
	case kRaveEngineAccessBitmapEnd:        return (uint32)NativeEngineAccessResourceEnd(r3, kRaveResourceBitmap);

	// ATI RaveExtFuncs (300-305)
	case kRaveATIClearDrawBuffer:           return (uint32)NativeClearBuffer(r3, r4, 0, false);
	case kRaveATIClearZBuffer:              return (uint32)NativeClearBuffer(r3, r4, 0, true);
	case kRaveATITextureUpdate:             return (uint32)NativeATITextureUpdate(r3, r4, r5, r6);
	case kRaveATIGetDrawBuffer:             return (uint32)NativeATIGetDrawBuffer(r3, r4);
	case kRaveATIBindCodeBook:
	case kRaveATIStub:
		RAVE_LOG("call through unidentified ATI RaveExtFuncs slot");
		return (uint32)(int32)kQANotSupported;
	default:
		RAVE_LOG("unknown sub-opcode %d", method_id);
		return (uint32)(int32)kQANotSupported;
	}
}

uint32_t RaveDispatchNative(uint32_t gpr_args[6], double *fpr1)
{
	uint32_t subop = ReadMacInt32(rave_scratch_addr);
	uint32_t r5 = gpr_args[2];
	if (subop == kRaveDrawSetFloat && fpr1) {
		float fval = (float)(*fpr1);
		memcpy(&r5, &fval, sizeof(uint32_t));
	}
	uint32_t ret = RaveDispatch(subop, gpr_args[0], gpr_args[1], r5,
								gpr_args[3], gpr_args[4], gpr_args[5]);
	if (subop == kRaveDrawGetFloat && fpr1) {
		float fval;
		memcpy(&fval, &ret, sizeof(float));
		*fpr1 = (double)fval;
	}
	return ret;
}
#endif // ENABLE_GFXACCEL
