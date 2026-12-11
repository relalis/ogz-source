// RGfx: the RealSpace2 graphics device layer, implemented on Vulkan (MoltenVK on macOS).
//
// The engine was written against a fixed-function style immediate-mode device API:
// render states, texture stage states, FVF vertex formats, Draw*Primitive(UP), render
// targets and lockable buffers. RGfx keeps that call shape so that engine logic does not
// have to change, but it is a self-contained implementation: nothing here depends on
// DirectX headers, libraries or runtime. The fixed-function pipeline is reproduced by a
// single uber shader (see Shaders/ff.vert / ff.frag).
#pragma once

#include "win32_compat.h"
#include "RGfxConstants.h"
#include <cstdint>
#include <cstddef>
#include <atomic>
#include <memory>
#include <string>
#include <vector>

#define RG_OK S_OK
#define RGERR_INVALIDCALL ((HRESULT)0x8876086c)
#define RGERR_NOTAVAILABLE ((HRESULT)0x8876086a)
#define RGERR_OUTOFVIDEOMEMORY ((HRESULT)0x8876017c)
#define RGERR_DEVICELOST ((HRESULT)0x88760868)
#define RGERR_DEVICENOTRESET ((HRESULT)0x88760869)
#define RGERR_UNSUPPORTEDTEXTUREFILTER ((HRESULT)0x88760819)
#define RGERR_INVALIDDEVICE ((HRESULT)0x8876086b)

#define RGADAPTER_DEFAULT 0u
#define RGCOLOR_ARGB(a, r, g, b) ((RGColor)((((a) & 0xff) << 24) | (((r) & 0xff) << 16) | (((g) & 0xff) << 8) | ((b) & 0xff)))
#define RGCOLOR_RGBA(r, g, b, a) RGCOLOR_ARGB(a, r, g, b)
#define RGCOLOR_XRGB(r, g, b) RGCOLOR_ARGB(0xff, r, g, b)
#define RGCOLOR_COLORVALUE(r, g, b, a) \
	RGCOLOR_RGBA((DWORD)((r) * 255.f + 0.5f), (DWORD)((g) * 255.f + 0.5f), (DWORD)((b) * 255.f + 0.5f), (DWORD)((a) * 255.f + 0.5f))
#define RGTS_WORLDMATRIX(i) ((RGTRANSFORMSTATETYPE)((i) + 256))
#define RGTS_WORLD RGTS_WORLDMATRIX(0)
#define RGDECL_END() { 0xFF, 0, RGDECLTYPE_UNUSED, 0, 0, 0 }

using RGColor = DWORD;

struct RGMatrix
{
	union {
		struct { float _11, _12, _13, _14, _21, _22, _23, _24, _31, _32, _33, _34, _41, _42, _43, _44; };
		float m[4][4];
	};
};
struct RGVector { float x, y, z; };
struct RGColorValue { float r, g, b, a; };
struct RGRect { LONG x1, y1, x2, y2; };

struct RGViewport
{
	DWORD X, Y, Width, Height;
	float MinZ, MaxZ;
};

struct RGMaterial
{
	RGColorValue Diffuse, Ambient, Specular, Emissive;
	float Power;
};

struct RGLight
{
	RGLIGHTTYPE Type;
	RGColorValue Diffuse, Specular, Ambient;
	RGVector Position, Direction;
	float Range, Falloff, Attenuation0, Attenuation1, Attenuation2, Theta, Phi;
};

struct RGLockedRect
{
	int Pitch;
	void* pBits;
};

struct RGSurfaceDesc
{
	RGFORMAT Format;
	RGRESOURCETYPE Type;
	DWORD Usage;
	RGPOOL Pool;
	RGMULTISAMPLE_TYPE MultiSampleType;
	DWORD MultiSampleQuality;
	UINT Width, Height;
};

struct RGVertexBufferDesc
{
	RGFORMAT Format;
	RGRESOURCETYPE Type;
	DWORD Usage;
	RGPOOL Pool;
	UINT Size;
	DWORD FVF;
};
struct RGIndexBufferDesc
{
	RGFORMAT Format;
	RGRESOURCETYPE Type;
	DWORD Usage;
	RGPOOL Pool;
	UINT Size;
};

struct RGVertexElement
{
	WORD Stream;
	WORD Offset;
	BYTE Type;
	BYTE Method;
	BYTE Usage;
	BYTE UsageIndex;
};

struct RGDisplayMode
{
	UINT Width, Height, RefreshRate;
	RGFORMAT Format;
};

struct RGAdapterIdentifier
{
	char Driver[512];
	char Description[512];
	DWORD VendorId, DeviceId;
	uint64_t DriverVersion;
};

struct RGCaps
{
	DWORD DevCaps;
	DWORD Caps2;
	DWORD PrimitiveMiscCaps;
	DWORD RasterCaps;
	DWORD MaxTextureWidth, MaxTextureHeight;
	DWORD MaxSimultaneousTextures;
	DWORD MaxStreams;
	DWORD VertexShaderVersion, PixelShaderVersion;
	DWORD MaxVertexShaderConst;
	DWORD MaxActiveLights;
	DWORD MaxUserClipPlanes;
	DWORD MaxAnisotropy;
	DWORD StencilCaps;
	DWORD TextureOpCaps;
	DWORD NumSimultaneousRTs;
	DWORD MaxPrimitiveCount;
};

#define RGSHADER_VERSION_MAJOR(v) (((v) >> 8) & 0xFF)
#define RGSHADER_VERSION_MINOR(v) (((v) >> 0) & 0xFF)
#define RGVS_VERSION(major, minor) (0xFFFE0000 | ((major) << 8) | (minor))
#define RGPS_VERSION(major, minor) (0xFFFF0000 | ((major) << 8) | (minor))

struct RGPresentParameters
{
	UINT BackBufferWidth, BackBufferHeight;
	RGFORMAT BackBufferFormat;
	UINT BackBufferCount;
	void* hDeviceWindow;      // SDL_Window*
	BOOL Windowed;
	BOOL EnableAutoDepthStencil;
	RGFORMAT AutoDepthStencilFormat;
	UINT FullScreen_RefreshRateInHz;
	UINT PresentationInterval;
	DWORD Flags;
	RGSWAPEFFECT SwapEffect;
	RGMULTISAMPLE_TYPE MultiSampleType;
};

class RGDevice;

class RGResource
{
public:
	virtual ~RGResource() {}
	ULONG AddRef() { return ++Refs; }
	ULONG Release()
	{
		ULONG r = --Refs;
		if (r == 0) delete this;
		return r;
	}
	RGResource(const RGResource&) = delete;
	RGResource& operator=(const RGResource&) = delete;
protected:
	RGResource() = default;
private:
	std::atomic<ULONG> Refs{ 1 };
};

class RGSurface : public RGResource
{
public:
	virtual HRESULT GetDesc(RGSurfaceDesc* desc) = 0;
	virtual HRESULT LockRect(RGLockedRect* out, const RECT* rect, DWORD flags) = 0;
	virtual HRESULT UnlockRect() = 0;
};

class RGTexture : public RGResource
{
public:
	virtual DWORD GetLevelCount() = 0;
	virtual HRESULT GetLevelDesc(UINT level, RGSurfaceDesc* desc) = 0;
	virtual HRESULT GetSurfaceLevel(UINT level, RGSurface** surface) = 0;
	virtual HRESULT LockRect(UINT level, RGLockedRect* out, const RECT* rect, DWORD flags) = 0;
	virtual HRESULT UnlockRect(UINT level) = 0;
	virtual DWORD SetPriority(DWORD) { return 0; }
	virtual void GenerateMipSubLevels() = 0;
};

class RGVertexBuffer : public RGResource
{
public:
	virtual HRESULT Lock(UINT offset, UINT size, void** data, DWORD flags) = 0;
	virtual HRESULT Unlock() = 0;
	virtual HRESULT GetDesc(RGVertexBufferDesc* desc) = 0;
};

class RGIndexBuffer : public RGResource
{
public:
	virtual HRESULT Lock(UINT offset, UINT size, void** data, DWORD flags) = 0;
	virtual HRESULT Unlock() = 0;
	virtual HRESULT GetDesc(RGIndexBufferDesc* desc) = 0;
};

class RGVertexDeclaration : public RGResource {};

// Programmable shaders are not part of the Vulkan port: the original engine feeds these
// with Direct3D shader bytecode, which cannot be consumed. Creation fails with
// RGERR_NOTAVAILABLE and the engine takes its fixed-function code path.
class RGVertexShader : public RGResource {};
class RGPixelShader : public RGResource {};

class RGStateBlock : public RGResource
{
public:
	virtual HRESULT Capture() = 0;
	virtual HRESULT Apply() = 0;
};

class RGQuery : public RGResource
{
public:
	virtual HRESULT Issue(DWORD flags) = 0;
	virtual HRESULT GetData(void* data, DWORD size, DWORD flags) = 0;
	virtual DWORD GetDataSize() { return sizeof(DWORD); }
};

class RGDevice : public RGResource
{
public:
	// Resource creation
	virtual HRESULT CreateVertexBuffer(UINT length, DWORD usage, DWORD fvf, RGPOOL pool, RGVertexBuffer** out, HANDLE* = nullptr) = 0;
	virtual HRESULT CreateIndexBuffer(UINT length, DWORD usage, RGFORMAT fmt, RGPOOL pool, RGIndexBuffer** out, HANDLE* = nullptr) = 0;
	virtual HRESULT CreateTexture(UINT w, UINT h, UINT levels, DWORD usage, RGFORMAT fmt, RGPOOL pool, RGTexture** out, HANDLE* = nullptr) = 0;
	virtual HRESULT CreateDepthStencilSurface(UINT w, UINT h, RGFORMAT fmt, RGMULTISAMPLE_TYPE ms, DWORD msq, BOOL discard, RGSurface** out, HANDLE* = nullptr) = 0;
	virtual HRESULT CreateOffscreenPlainSurface(UINT w, UINT h, RGFORMAT fmt, RGPOOL pool, RGSurface** out, HANDLE* = nullptr) = 0;
	virtual HRESULT CreateVertexDeclaration(const RGVertexElement* elements, RGVertexDeclaration** out) = 0;
	virtual HRESULT CreateVertexShader(const DWORD* function, RGVertexShader** out) = 0;
	virtual HRESULT CreatePixelShader(const DWORD* function, RGPixelShader** out) = 0;
	virtual HRESULT CreateStateBlock(RGSTATEBLOCKTYPE type, RGStateBlock** out) = 0;
	virtual HRESULT CreateQuery(RGQUERYTYPE type, RGQuery** out) = 0;

	// State
	virtual HRESULT SetRenderState(RGRENDERSTATETYPE state, DWORD value) = 0;
	virtual HRESULT GetRenderState(RGRENDERSTATETYPE state, DWORD* value) = 0;
	virtual HRESULT SetTextureStageState(DWORD stage, RGTEXTURESTAGESTATETYPE type, DWORD value) = 0;
	virtual HRESULT GetTextureStageState(DWORD stage, RGTEXTURESTAGESTATETYPE type, DWORD* value) = 0;
	virtual HRESULT SetSamplerState(DWORD sampler, RGSAMPLERSTATETYPE type, DWORD value) = 0;
	virtual HRESULT GetSamplerState(DWORD sampler, RGSAMPLERSTATETYPE type, DWORD* value) = 0;
	virtual HRESULT SetTransform(RGTRANSFORMSTATETYPE state, const RGMatrix* m) = 0;
	virtual HRESULT GetTransform(RGTRANSFORMSTATETYPE state, RGMatrix* m) = 0;
	virtual HRESULT SetMaterial(const RGMaterial* m) = 0;
	virtual HRESULT GetMaterial(RGMaterial* m) = 0;
	virtual HRESULT SetLight(DWORD index, const RGLight* l) = 0;
	virtual HRESULT GetLight(DWORD index, RGLight* l) = 0;
	virtual HRESULT LightEnable(DWORD index, BOOL enable) = 0;
	virtual HRESULT GetLightEnable(DWORD index, BOOL* enable) = 0;
	virtual HRESULT ValidateDevice(DWORD* numPasses) = 0;
	virtual HRESULT SetTexture(DWORD stage, RGTexture* tex) = 0;
	virtual HRESULT GetTexture(DWORD stage, RGTexture** tex) = 0;
	virtual HRESULT SetFVF(DWORD fvf) = 0;
	virtual HRESULT GetFVF(DWORD* fvf) = 0;
	virtual HRESULT SetVertexDeclaration(RGVertexDeclaration* decl) = 0;
	virtual HRESULT GetVertexDeclaration(RGVertexDeclaration** decl) = 0;
	virtual HRESULT SetStreamSource(UINT stream, RGVertexBuffer* vb, UINT offset, UINT stride) = 0;
	virtual HRESULT GetStreamSource(UINT stream, RGVertexBuffer** vb, UINT* offset, UINT* stride) = 0;
	virtual HRESULT SetIndices(RGIndexBuffer* ib) = 0;
	virtual HRESULT GetIndices(RGIndexBuffer** ib) = 0;
	virtual HRESULT SetViewport(const RGViewport* vp) = 0;
	virtual HRESULT GetViewport(RGViewport* vp) = 0;
	virtual HRESULT SetScissorRect(const RECT* r) = 0;
	virtual HRESULT SetClipPlane(DWORD index, const float* plane) = 0;
	virtual HRESULT SetRenderTarget(DWORD index, RGSurface* rt) = 0;
	virtual HRESULT GetRenderTarget(DWORD index, RGSurface** rt) = 0;
	virtual HRESULT SetDepthStencilSurface(RGSurface* ds) = 0;
	virtual HRESULT GetDepthStencilSurface(RGSurface** ds) = 0;
	virtual HRESULT GetBackBuffer(UINT swapchain, UINT index, int type, RGSurface** out) = 0;
	virtual HRESULT SetVertexShader(RGVertexShader*) = 0;
	virtual HRESULT GetVertexShader(RGVertexShader**) = 0;
	virtual HRESULT SetPixelShader(RGPixelShader*) = 0;
	virtual HRESULT GetPixelShader(RGPixelShader**) = 0;
	virtual HRESULT SetVertexShaderConstantF(UINT, const float*, UINT) = 0;
	virtual HRESULT SetPixelShaderConstantF(UINT, const float*, UINT) = 0;

	// Drawing
	virtual HRESULT Clear(DWORD count, const RGRect* rects, DWORD flags, RGColor color, float z, DWORD stencil) = 0;
	virtual HRESULT DrawPrimitive(RGPRIMITIVETYPE type, UINT startVertex, UINT primCount) = 0;
	virtual HRESULT DrawIndexedPrimitive(RGPRIMITIVETYPE type, INT baseVertex, UINT minIndex, UINT numVertices, UINT startIndex, UINT primCount) = 0;
	virtual HRESULT DrawPrimitiveUP(RGPRIMITIVETYPE type, UINT primCount, const void* data, UINT stride) = 0;
	virtual HRESULT DrawIndexedPrimitiveUP(RGPRIMITIVETYPE type, UINT minIndex, UINT numVertices, UINT primCount,
		const void* indices, RGFORMAT indexFormat, const void* data, UINT stride) = 0;

	// Frame
	virtual HRESULT BeginScene() = 0;
	virtual HRESULT EndScene() = 0;
	virtual HRESULT Present(const RECT*, const RECT*, void*, const void*) = 0;
	virtual HRESULT TestCooperativeLevel() = 0;
	virtual HRESULT Reset(RGPresentParameters* params) = 0;
	virtual HRESULT GetDeviceCaps(RGCaps* caps) = 0;
	virtual HRESULT GetDisplayMode(UINT swapchain, RGDisplayMode* mode) = 0;
	virtual UINT GetAvailableTextureMem() = 0;
	virtual void SetGammaRamp(UINT swapchain, DWORD flags, const uint16_t* ramp3x256) = 0;
	virtual void GetGammaRamp(UINT swapchain, uint16_t* ramp3x256) = 0;
	virtual HRESULT StretchRect(RGSurface* src, const RECT* srcRect, RGSurface* dst, const RECT* dstRect, RGTEXTUREFILTERTYPE filter) = 0;
	virtual HRESULT GetRenderTargetData(RGSurface* rt, RGSurface* dest) = 0;
	virtual HRESULT ColorFill(RGSurface* surf, const RECT* rect, RGColor color) = 0;
	virtual HRESULT EvictManagedResources() { return RG_OK; }

	// Window-system integration (SDL window for the Vulkan surface)
	virtual void OnWindowResized(int w, int h) = 0;
	virtual const char* GetBackendName() = 0;
};

// Plays the role the Direct3D9 factory object used to play: adapter queries and device creation.
class RGContext : public RGResource
{
public:
	virtual UINT GetAdapterCount() = 0;
	virtual HRESULT GetAdapterIdentifier(UINT adapter, DWORD flags, RGAdapterIdentifier* id) = 0;
	virtual UINT GetAdapterModeCount(UINT adapter, RGFORMAT fmt) = 0;
	virtual HRESULT EnumAdapterModes(UINT adapter, RGFORMAT fmt, UINT mode, RGDisplayMode* out) = 0;
	virtual HRESULT GetAdapterDisplayMode(UINT adapter, RGDisplayMode* out) = 0;
	virtual HRESULT CheckDeviceFormat(UINT adapter, RGDEVTYPE type, RGFORMAT adapterFmt, DWORD usage, RGRESOURCETYPE rtype, RGFORMAT checkFmt) = 0;
	virtual HRESULT CheckDepthStencilMatch(UINT adapter, RGDEVTYPE type, RGFORMAT adapterFmt, RGFORMAT rtFmt, RGFORMAT dsFmt) = 0;
	virtual HRESULT CheckDeviceMultiSampleType(UINT adapter, RGDEVTYPE type, RGFORMAT fmt, BOOL windowed, RGMULTISAMPLE_TYPE ms, DWORD* quality) = 0;
	virtual HRESULT GetDeviceCaps(UINT adapter, RGDEVTYPE type, RGCaps* caps) = 0;
	virtual HRESULT CreateDevice(UINT adapter, RGDEVTYPE type, void* sdlWindow, DWORD behavior, RGPresentParameters* params, RGDevice** out) = 0;
};

// Creates the context. `sdlWindow` must have been created with SDL_WINDOW_VULKAN.
RGContext* RGCreateContext(void* sdlWindow);

// Error text helpers used by the engine's logging macros.
inline const char* DXGetErrorString(HRESULT hr)
{
	static thread_local char Buffer[32];
	snprintf(Buffer, sizeof(Buffer), "0x%08X", static_cast<unsigned>(hr));
	return Buffer;
}
inline const char* DXGetErrorDescription(HRESULT) { return ""; }

// Image-file decoding helpers that replaced the D3DX texture loaders (stb_image based).
struct RGImageInfo { UINT Width, Height, Depth, MipLevels; RGFORMAT Format; };
HRESULT RGCreateTextureFromMemory(RGDevice* dev, const void* data, UINT size, UINT w, UINT h, UINT mipLevels, DWORD usage,
	RGFORMAT fmt, RGPOOL pool, DWORD filter, DWORD mipFilter, RGColor colorKey, RGImageInfo* info, RGTexture** out);
HRESULT RGCreateTextureFromFile(RGDevice* dev, const char* path, UINT w, UINT h, UINT mipLevels, DWORD usage,
	RGFORMAT fmt, RGPOOL pool, DWORD filter, DWORD mipFilter, RGColor colorKey, RGImageInfo* info, RGTexture** out);

#define RG_DEFAULT ((UINT)-1)
#define RG_FILTER_NONE 1
#define RG_FILTER_POINT 2
#define RG_FILTER_LINEAR 3
#define RG_FILTER_TRIANGLE 4
#define RG_FILTER_BOX 5
#define RG_FILTER_MIRROR 0x00010000

// Intrusive smart pointer replacing the COM smart pointer the engine used.
template <typename T>
struct RGRelease { void operator()(T* p) const { if (p) p->Release(); } };
