// rave_engine.h - RAVE (QD3D Acceleration) engine thunks and dispatch
// (C) 2026 Sierra Burkhart (sierra760)
// SPDX-License-Identifier: GPL-2.0-or-later

#ifndef RAVE_ENGINE_H
#define RAVE_ENGINE_H

#include <stdint.h>
#include "gfx_log.h"

// RAVE error codes (must match TQAError enum in RAVE.h)
enum {
	kQANoErr        = 0,
	kQAError        = 1,
	kQANotSupported = 3,
	kQAParamErr     = 5
};

// RAVE pixel types (TQAImagePixelType) and ATI extension pixel types
enum {
	kQAPixel_Alpha1      = 0,
	kQAPixel_RGB16       = 1,
	kQAPixel_ARGB16      = 2,
	kQAPixel_RGB32       = 3,
	kQAPixel_ARGB32      = 4,
	kQAPixel_CL4         = 5,
	kQAPixel_CL8         = 6,
	kQAPixel_RGB16_565   = 7,
	kQAPixel_RGB8_332    = 9,
	kQAPixel_ARGB16_4444 = 10,
	kQAPixel_ACL16_88    = 11,
	kQAPixel_I8          = 12,
	kQAPixel_AI16_88     = 13,
	kQAPixel_YUVS        = 14,
	kQAPixel_YUVU        = 15,
	kQATIPixel_RGB4444   = 1000,
	kQATIPixel_ARGB4444  = 1001,
	kQATIPixel_YUV422    = 1002,
	kQATIPixel_ARGB8     = 1003
};

#define RAVE_ATI_TAG_COUNT 43  // kATITriCache(0) through kATIMeshAsStrip(42)

enum {
	kQAContext_NoZBuffer        = (1 << 0),
	kQATexture_Mipmap           = (1 << 1),
	kQATIGestalt_CurrentContext = 1000,
	kQATIGestalt_VRAMBytes      = 1001
};

// RAVE draw context state tags (TQATagInt / TQATagFloat / TQATagPtr)
enum {
	kQATag_ZFunction               = 0,
	kQATag_ColorBG_a               = 1,
	kQATag_ColorBG_r               = 2,
	kQATag_ColorBG_g               = 3,
	kQATag_ColorBG_b               = 4,
	kQATag_Width                   = 5,
	kQATag_ZMinOffset              = 6,
	kQATag_ZMinScale               = 7,
	kQATag_Antialias               = 8,
	kQATag_Blend                   = 9,
	kQATag_TextureFilter           = 11,
	kQATag_TextureOp               = 12,
	kQATag_Texture                 = 13,
	kQATag_CSGTag                  = 14,
	kQATag_FogMode                 = 17,
	kQATag_FogColor_a              = 18,
	kQATag_FogColor_r              = 19,
	kQATag_FogColor_g              = 20,
	kQATag_FogColor_b              = 21,
	kQATag_FogStart                = 22,
	kQATag_FogEnd                  = 23,
	kQATag_FogDensity              = 24,
	kQATag_FogMaxDepth             = 25,
	kQATag_MultiTexture            = 26,
	kQATag_ChannelMask             = 27,
	kQATag_ZBufferMask             = 28,
	kQATag_ZSortedHint             = 29,
	kQATag_AlphaTestFunc           = 31,
	kQATag_MultiTextureEnable      = 33,
	kQATag_MultiTextureCurrent     = 34,
	kQATag_MultiTextureOp          = 35,
	kQATag_MipmapBias              = 41,
	kQATag_MultiTextureMipmapBias  = 42,
	kQATag_AlphaTestRef            = 46,
	kQATag_MultiTextureFactor      = 51,
	kQATag_BitmapScale_x           = 52,
	kQATag_BitmapScale_y           = 53,
	kQATag_BitmapFilter            = 54,
	kQATagGL_TextureWrapU          = 101,
	kQATagGL_TextureWrapV          = 102,
	kQATagGL_TextureMagFilter      = 103,
	kQATagGL_TextureMinFilter      = 104,
	kQATagGL_ScissorXMin           = 105,
	kQATagGL_ScissorYMin           = 106,
	kQATagGL_ScissorXMax           = 107,
	kQATagGL_ScissorYMax           = 108,
	kQATagGL_BlendSrc              = 109,
	kQATagGL_BlendDst              = 110,
	kQATagGL_LinePattern           = 111,
	kQATagGL_DepthBG               = 112,
	kQATagGL_AreaPattern0          = 117,
	kQATagGL_AreaPattern31         = 148,
	kQATagGL_LinePatternFactor     = 149,
	kQATagGL_TextureBlendAlpha     = 150,
	kQATagGL_TextureBlendRed       = 151,
	kQATagGL_TextureBlendGreen     = 152,
	kQATagGL_TextureBlendBlue      = 153
};

// ATI private tag constants and indices into priv->ati_state[] (tag - 1000)
enum {
	kRaveATIFogModeIndex               = 2,
	kRaveATIFogColorRIndex             = 3,
	kRaveATIFogColorGIndex             = 4,
	kRaveATIFogColorBIndex             = 5,
	kRaveATIFogColorAIndex             = 6,
	kRaveATIFogDensityIndex            = 7,
	kRaveATIFogStartIndex              = 8,
	kRaveATIFogEndIndex                = 9,
	kRaveATIPrivateTagBase             = 1000,
	kRaveATIRage128RendererID          = 0x00021000,
	kRaveATIUnrealTournamentProbeIndex = 11,   // tag 1011
	kRaveATIRaveExtFuncsIndex          = 21,   // tag 1021
	kRaveATIRaveExtFuncsEntryCount     = 8,
	kRaveATIRaveExtFuncsKnownSlotCount = 5,
	kRaveATIDepthWriteEnableIndex      = 22    // tag 1022
};

enum {
	kRaveDeviceTypeMemory = 0,
	kRaveDeviceTypeGDevice = 1
};

enum {
	kRaveDeviceOff_Type = 0,
	kRaveDeviceOff_MemoryRowBytes = 4,
	kRaveDeviceOff_MemoryPixelType = 8,
	kRaveDeviceOff_MemoryWidth = 12,
	kRaveDeviceOff_MemoryHeight = 16,
	kRaveDeviceOff_MemoryBaseAddr = 20,
	kRaveDeviceOff_GDeviceHandle = 4
};

// Pack RGBA bytes into a 32-bit word with memory order B, G, R, A for GL_BGRA.
static inline uint32_t RavePackBGRA32(uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
#ifdef WORDS_BIGENDIAN
	return ((uint32_t)b << 24) | ((uint32_t)g << 16) | ((uint32_t)r << 8) | a;
#else
	return (uint32_t)b | ((uint32_t)g << 8) | ((uint32_t)r << 16) | ((uint32_t)a << 24);
#endif
}

// RAVE sub-opcode constants (draw 0-34, engine 100-118, hooks 200-221, ATI 300-305)
enum {
	kRaveDrawSetFloat          = 0,
	kRaveDrawSetInt            = 1,
	kRaveDrawSetPtr            = 2,
	kRaveDrawGetFloat          = 3,
	kRaveDrawGetInt            = 4,
	kRaveDrawGetPtr            = 5,
	kRaveDrawDrawPoint         = 6,
	kRaveDrawDrawLine          = 7,
	kRaveDrawDrawTriGouraud    = 8,
	kRaveDrawDrawTriTexture    = 9,
	kRaveDrawDrawVGouraud      = 10,
	kRaveDrawDrawVTexture      = 11,
	kRaveDrawDrawBitmap        = 12,
	kRaveDrawRenderStart       = 13,
	kRaveDrawRenderEnd         = 14,
	kRaveDrawRenderAbort       = 15,
	kRaveDrawFlush             = 16,
	kRaveDrawSync              = 17,
	kRaveDrawSubmitVerticesGouraud = 18,
	kRaveDrawSubmitVerticesTexture = 19,
	kRaveDrawDrawTriMeshGouraud   = 20,
	kRaveDrawDrawTriMeshTexture   = 21,
	kRaveDrawSetNoticeMethod      = 22,
	kRaveDrawGetNoticeMethod      = 23,
	kRaveDrawSubmitMultiTextureVertex = 24,
	kRaveDrawAccessDrawBuffer     = 25,
	kRaveDrawAccessDrawBufferEnd  = 26,
	kRaveDrawAccessZBuffer        = 27,
	kRaveDrawAccessZBufferEnd     = 28,
	kRaveDrawClearDrawBuffer      = 29,
	kRaveDrawClearZBuffer         = 30,
	kRaveDrawTextureFromContext   = 31,
	kRaveDrawBitmapFromContext    = 32,
	kRaveDrawBusy                 = 33,
	kRaveDrawSwapBuffers          = 34,

	kRaveDrawMethodCount          = 35
};

#ifndef RAVE_MAX_CONTEXTS
#define RAVE_MAX_CONTEXTS 8
#endif

// Engine method sub-opcodes (100 + DDK TQAEngineMethodTag; 118 = GetMethod callback)
enum {
	kRaveEngineDrawPrivateNew       = 100,  // DDK tag 0
	kRaveEngineDrawPrivateDelete    = 101,  // DDK tag 1
	kRaveEngineCheckDevice          = 102,  // DDK tag 2
	kRaveEngineGestalt              = 103,  // DDK tag 3
	kRaveEngineTextureNew           = 104,  // DDK tag 4
	kRaveEngineTextureDetach        = 105,  // DDK tag 5
	kRaveEngineTextureDelete        = 106,  // DDK tag 6
	kRaveEngineBitmapNew            = 107,  // DDK tag 7
	kRaveEngineBitmapDetach         = 108,  // DDK tag 8
	kRaveEngineBitmapDelete         = 109,  // DDK tag 9
	kRaveEngineColorTableNew        = 110,  // DDK tag 10
	kRaveEngineColorTableDelete     = 111,  // DDK tag 11
	kRaveEngineTextureBindColorTable = 112, // DDK tag 12
	kRaveEngineBitmapBindColorTable = 113,  // DDK tag 13
	kRaveEngineAccessTexture        = 114,  // DDK tag 14
	kRaveEngineAccessTextureEnd     = 115,  // DDK tag 15
	kRaveEngineAccessBitmap         = 116,  // DDK tag 16
	kRaveEngineAccessBitmapEnd      = 117,  // DDK tag 17

	kRaveEngineMethodCount          = 18,
	kRaveEngineGetMethod            = 118
};

// Hook sub-opcodes (200+) for RAVE manager enumeration/resource APIs
enum {
	kRaveHookGetFirstEngine   = 200,  // QADeviceGetFirstEngine hook
	kRaveHookGetNextEngine    = 201,  // QADeviceGetNextEngine hook
	kRaveHookEngineGestalt    = 202,  // QAEngineGestalt hook
	kRaveHookEngineCheckDevice = 203, // QAEngineCheckDevice hook
	kRaveHookDrawContextNew   = 204,  // QADrawContextNew hook
	kRaveHookTextureNew       = 205,  // QATextureNew hook
	kRaveHookBitmapNew        = 206,  // QABitmapNew hook
	kRaveHookColorTableNew    = 207,  // QAColorTableNew hook
	kRaveHookDrawContextDelete = 208, // QADrawContextDelete hook
	kRaveHookTextureDelete    = 209,  // QATextureDelete hook
	kRaveHookBitmapDelete     = 210,  // QABitmapDelete hook
	kRaveHookColorTableDelete = 211,  // QAColorTableDelete hook
	kRaveHookTextureBindColorTable = 212,  // QATextureBindColorTable hook
	kRaveHookBitmapBindColorTable  = 213,  // QABitmapBindColorTable hook
	kRaveHookTextureDetach    = 214,  // QATextureDetach hook
	kRaveHookBitmapDetach     = 215,  // QABitmapDetach hook
	kRaveHookAccessTexture    = 216,  // QAAccessTexture hook
	kRaveHookAccessTextureEnd = 217,  // QAAccessTextureEnd hook
	kRaveHookAccessBitmap     = 218,  // QAAccessBitmap hook
	kRaveHookAccessBitmapEnd  = 219,  // QAAccessBitmapEnd hook
	kRaveHookEngineEnable     = 220,  // QAEngineEnable hook
	kRaveHookEngineDisable    = 221,  // QAEngineDisable hook

	kRaveHookCount            = 22
};

// ATI RaveExtFuncs sub-opcodes (300-305)
// These are PPC-callable TVECTs delivered via kATIRaveExtFuncs.
enum {
	kRaveATIClearDrawBuffer  = 300,
	kRaveATIClearZBuffer     = 301,
	kRaveATITextureUpdate    = 302,
	kRaveATIBindCodeBook     = 303,
	kRaveATIGetDrawBuffer    = 304,  // slot 4: GetDrawBuffer(ctx, TQADevice*) - Myth II
	kRaveATIStub             = 305,  // filler for unidentified table slots; returns kQANotSupported

	kRaveATIMethodCount      = 6
};

// Maximum sub-opcode value (for array sizing)
// Must cover ATI extension sub-opcodes at 300-305
#define RAVE_MAX_SUBOPCODE 306

//  Draw context private data

#define RAVE_MAX_TAG 154  // covers GL tags up to kQATagGL_TextureBlendBlue (153)
static inline bool RaveEffectiveDepthWriteEnabled(uint32_t standardZBufferMask,
                                                  uint32_t atiDepthWriteEnable)
{
	return standardZBufferMask != 0 && atiDepthWriteEnable != 0;
}

static inline float RaveClampDepth(float z)
{
	if (!(z >= 0.0f)) {
		return 0.0f;
	}
	if (z > 1.0f) {
		return 1.0f;
	}
	return z;
}

union RaveStateValue {
	float    f;
	uint32_t i;
};

struct RaveRendererState;  // opaque, defined by the active renderer backend

// Notice method storage (for 2D/3D compositing callbacks)
// Selectors: 0=RenderCompletion, 1=DisplayModeChanged, 2=ReloadTextures,
//            3=ImageBufferInitialize, 4=ImageBuffer2DComposite
#define RAVE_NUM_NOTICE_METHODS 5

struct RaveNoticeMethod {
	uint32_t callback;  // PPC function pointer (TVECT address), 0 = not set
	uint32_t refCon;    // PPC refCon value
};

struct RaveDrawPrivate {
	RaveStateValue state[RAVE_MAX_TAG];
	uint32_t       dirty_flags;
	uint32_t       flags;           // kQAContext_xxx from creation
	int32_t        width, height;
	int32_t        left, top;
	uint32_t       drawContextAddr; // Mac address of TQADrawContext
	uint32_t       noticePixelType; // CPU image-buffer format, resolved at creation
	struct RaveRendererState *renderer;   // opaque renderer resources

	// Notice method callbacks for 2D/3D compositing
	RaveNoticeMethod noticeMethods[RAVE_NUM_NOTICE_METHODS];

	// Multi-texture state (RAVE 1.6 extension)
	bool           multiTextureActive;     // set by SubmitMultiTextureParams, cleared at RenderEnd/Abort
	uint32_t       multiTextureHandle;     // Mac address of second texture resource
	uint32_t       multiTextureOp;         // compositing operation (0=Add, 1=Mod, 2=BlendA, 3=Fixed)
	float          multiTextureFactor;     // blend factor for Fixed mode

	// ATI engine-specific tag storage
	RaveStateValue ati_state[RAVE_ATI_TAG_COUNT];  // indexed by (tag - 1000)
	uint32_t       ati_ext_funcs_owned_mac;        // Mac_sysalloc'd kATIRaveExtFuncs table, if engine-owned
	bool           ati_fog_active;  // true when any ATI fog tag (indices 2-9) has been set
};

//  Public interface

// Allocate all RAVE TVECTs in SheepMem (called during ThunksInit)
extern void RaveThunksInit(void);

// Multiplexed dispatch entry point (called from execute_native_op).
// Marshals fpr1 for SetFloat/GetFloat and returns the value for gpr(3).
extern uint32_t RaveDispatchNative(uint32_t gpr_args[6], double *fpr1);


// Engine registration entry point
extern void RaveRegisterEngine(void);

// Full unwind of RaveRegisterEngine for a guest soft reboot.
extern void RaveResetForReboot(void);
extern void RaveResetContextsForReboot(void);
extern bool RaveGuestRangeValid(uint32_t addr, uint64_t size);
extern bool RaveReallocGuestBuffer(uint32_t *mac_addr, uint8_t **host_ptr,
								   uint32_t *capacity, uint32_t needed);
extern void RaveRecycleDrawContextAddr(uint32_t addr);

// Sentinel TQAEngine* handle in SheepMem (magic 'PSHR')
#define RAVE_ENGINE_MAGIC 0x50534852
extern uint32_t rave_sentinel_engine;

extern uint32_t RaveDispatch(uint32_t method_id, uint32_t r3, uint32_t r4,
							 uint32_t r5, uint32_t r6, uint32_t r7, uint32_t r8);
extern uint32_t RaveDispatchHook(uint32_t method_id, uint32_t r3, uint32_t r4,
                                 uint32_t r5, uint32_t r6, uint32_t r7, uint32_t r8);

// Array of TVECT Mac addresses indexed by sub-opcode (draw/engine/hook/ATI)
extern uint32_t rave_method_tvects[RAVE_MAX_SUBOPCODE];

// Scratch word Mac address (used to pass sub-opcode from PPC thunk to native dispatch)
extern uint32_t rave_scratch_addr;

//  Draw context lifecycle and state management (rave_draw_context.cpp)
extern int32_t NativeDrawPrivateNew(uint32_t drawContextAddr, uint32_t deviceAddr,
                                    uint32_t rectAddr, uint32_t clipAddr, uint32_t flags);
extern int32_t NativeDrawPrivateDelete(uint32_t drawPrivateHandle);

extern int32_t RaveSetStateWord(uint32_t drawContextAddr, uint32_t tag, uint32_t value, int kind);
extern uint32_t RaveGetStateWord(uint32_t drawContextAddr, uint32_t tag, bool isPtr);

// Context table accessors
extern RaveDrawPrivate *RaveGetContext(uint32_t handle);
extern RaveDrawPrivate *RaveGetContextFromDrawAddr(uint32_t drawContextAddr);

// Most recently created draw context (returned by kQATIGestalt_CurrentContext)
extern uint32_t rave_current_draw_context_addr;

//  Logging

#if ACCEL_LOGGING_ENABLED
extern bool rave_logging_enabled;
#define RAVE_LOG(...) do { \
	if (rave_logging_enabled) { \
		GFX_DEBUG_EMIT("RAVE: ", __VA_ARGS__); \
	} \
} while (0)
#define RAVE_VLOG(...) do { \
	if (rave_logging_enabled && ACCEL_LOG_VERBOSE) { \
		GFX_DEBUG_EMIT("RAVE: ", __VA_ARGS__); \
	} \
} while (0)
#else // !ACCEL_LOGGING_ENABLED
#define RAVE_LOG(fmt, ...) do {} while (0)
#define RAVE_VLOG(fmt, ...) do {} while (0)
#endif // ACCEL_LOGGING_ENABLED

//  Resource handle table for texture/bitmap/color table resources.
//  Same pattern as draw context table (1-based handles, fixed size).
enum RaveResourceType {
	kRaveResourceFree = 0,
	kRaveResourceTexture,
	kRaveResourceBitmap,
	kRaveResourceColorTable
};

struct RaveResourceEntry {
	RaveResourceType type;
	uint32_t         mac_addr;   // SheepMem address visible to PPC side

	// GPU texture data
	void            *gpu_texture;     // opaque backend texture handle
	uint32_t         pixel_type;      // kQAPixel_* value
	uint32_t         width;
	uint32_t         height;
	uint32_t         mip_levels;      // number of mipmap levels
	uint32_t         row_bytes;       // original row bytes for level 0
	uint32_t         bound_clut;      // resource handle of bound color table (0 = none)
	uint32_t         pixmap_mac_addr; // guest pixel buffer address (live until Detach)
	bool             detached;        // true after QATextureDetach/QABitmapDetach or explicit update
	uint32_t         last_refresh_gen;// render-pass generation of last live-buffer check

	// CPU pixel access (AccessTexture/AccessBitmap support)
	uint8_t         *cpu_pixel_data;      // permanent CPU copy in original Mac format
	uint32_t         cpu_pixel_data_size; // total bytes
	uint32_t         cpu_pixel_mac_addr;  // Mac-visible address (for PPC access)

	// Color table specific fields
	uint32_t        *clut_data;       // expanded BGRA32 palette (256 or 16 entries)
	uint32_t         clut_count;      // number of palette entries (256 for CL8, 16 for CL4)
};

// Resource table capacity (4096 pointer-based entries covers heavy surface caches like UT).
#define RAVE_MAX_RESOURCES 4096

extern uint32_t RaveResourceAlloc(RaveResourceType type);
extern bool RaveResourceFree(uint32_t handle);
extern RaveResourceEntry *RaveResourceGet(uint32_t handle);
extern uint32_t RaveResourceFindByAddr(uint32_t mac_addr);

// Deferred texture creation: creates texture from current Mac memory contents.
extern void RaveRealizeDeferredTexture(RaveResourceEntry *entry);
// Refresh un-detached texture/bitmap if guest modified its pixel buffer.
extern void RaveRefreshResourceFromGuest(RaveResourceEntry *entry);

//  Engine method dispatch functions (called from rave_dispatch.cpp)
//  Implemented in rave_engine.cpp
extern int32_t NativeEngineGetMethod(uint32_t methodTag, uint32_t methodPtr);
extern int32_t NativeEngineGestalt(uint32_t selector, uint32_t responsePtr);
extern int32_t NativeEngineCheckDevice(uint32_t devicePtr);
extern int32_t NativeEngineImageNew(uint32_t flags, uint32_t pixelType, uint32_t imageAddr, uint32_t outPtr, bool isTexture);
extern int32_t NativeEngineResourceDetach(uint32_t resAddr, RaveResourceType expectedType);
extern int32_t NativeEngineColorTableNew(uint32_t tableType, uint32_t pixelDataAddr, uint32_t transparentIndexOrFlag, uint32_t newTablePtr);
extern void NativeEngineResourceDelete(uint32_t addr);
extern int32_t NativeEngineBindColorTable(uint32_t resAddr, uint32_t colorTableAddr);
extern int32_t NativeEngineAccessResource(uint32_t resAddr, RaveResourceType expectedType, uint32_t bufferStructAddr);
extern int32_t NativeEngineAccessResourceEnd(uint32_t resAddr, RaveResourceType expectedType);

//  ATI RaveExtFuncs native handlers
extern int32_t NativeATITextureUpdate(uint32_t flags, uint32_t pixelType, uint32_t imagesAddr, uint32_t textureAddr);
extern int32_t NativeATIGetDrawBuffer(uint32_t drawContextAddr, uint32_t deviceStructAddr);

#endif // RAVE_ENGINE_H
