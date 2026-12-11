#include "stdafx.h"
#include "RealSpace2.h"
#include "MFile.h"
#include <stdexcept>
#include "MDebug.h"
#ifdef RS_CLIENT
#include "RGfx.h"
#include "RParticleSystem.h"
#include "RFrameWork.h"
#include "RBaseTexture.h"
#include "RMeshUtil.h"
#include "RFont.h"
#include "RS2.h"
using std::min;
using std::max;
#include <SDL.h>
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"
#endif

_NAMESPACE_REALSPACE2_BEGIN

static bool g_bHardwareTNL;
static bool g_bSupportVS;
static bool g_bAvailUserClipPlane;
static FullscreenType g_FullscreenMode = FullscreenType::Fullscreen;
static int g_nScreenWidth;
static int g_nScreenHeight;
static int g_nPicmip;
static RPIXELFORMAT g_PixelFormat;
MZFileSystem* g_pFileSystem;
bool DynamicResourceLoading = true;
#ifdef RS_CLIENT
static RParticleSystem g_ParticleSystem;
HWND g_hWnd;
static bool g_bStencilBuffer;
static RGContext* g_pD3D;
static RGDevice* g_pd3dDevice;
static RGAdapterIdentifier g_DeviceID;
static RGPresentParameters g_d3dpp;
static RGCaps g_d3dcaps;
static RGDisplayMode g_d3ddm;

//Fog
static float g_fFogNear;
static float g_fFogFar;
static u32 g_dwFogColor;
static bool g_bFog;

static int g_nVideoMemory;

int g_nFrameCount;
int g_nLastFrameCount;
float g_fFPS;
static auto g_dwLastFPSTime = GetGlobalTimeMS();

static bool g_bTrilinear = true;
constexpr bool bTripleBuffer = false;
static bool g_bQuery = false;

static RGMULTISAMPLE_TYPE g_MultiSample = RGMULTISAMPLE_NONE;

alignas(RS2) char rs2buf[sizeof(RS2)];

void RS2::OnInvalidate()
{
	Render.OnInvalidate();
}

void RS2::OnRestore()
{
	Render.OnRestore();
}

RS2& RS2::Get() { return reinterpret_cast<RS2&>(*rs2buf); }

bool IsDynamicResourceLoad() {
	return DynamicResourceLoading;
}
bool SupportsVertexShaderVersion(int Major, int Minor) {
	return g_d3dcaps.VertexShaderVersion >= RGVS_VERSION(Major, Minor);
}
bool SupportsPixelShaderVersion(int Major, int Minor) {
	return g_d3dcaps.PixelShaderVersion >= RGVS_VERSION(Major, Minor);
}
int MaxStreamsSupported() {
	return g_d3dcaps.MaxStreams;
}

void SetVSync(bool b)
{
	if (b)
	{
		g_d3dpp.PresentationInterval = RGPRESENT_INTERVAL_ONE;
		g_d3dpp.FullScreen_RefreshRateInHz = RGPRESENT_RATE_DEFAULT;
	}
	else
	{
		g_d3dpp.PresentationInterval = RGPRESENT_INTERVAL_IMMEDIATE;
		g_d3dpp.FullScreen_RefreshRateInHz = 0;
	}
}

void RSetQuery(bool b) { g_bQuery = b; }
bool RIsQuery() { return g_bQuery; }
bool RIsFullscreen() { return g_FullscreenMode == FullscreenType::Fullscreen; }
FullscreenType	RGetFullscreenMode() { return g_FullscreenMode; }
bool RIsHardwareTNL() { return g_bHardwareTNL; }
bool RIsSupportVS() { return g_bSupportVS; }
bool RIsTrilinear() { return g_bTrilinear; }
bool RIsAvailUserClipPlane() { return g_bAvailUserClipPlane; }
int RGetScreenWidth() { return g_nScreenWidth; }
int RGetScreenHeight() { return g_nScreenHeight; }
int RGetPicmip() { return g_nPicmip; }
RPIXELFORMAT RGetPixelFormat() { return g_PixelFormat; }
RGDevice*	RGetDevice() { return g_pd3dDevice; }
bool RIsStencilBuffer() { return g_bStencilBuffer; }
bool CheckVideoAdapterSupported();
RGFORMAT GetDepthStencilFormat() { return g_d3dpp.AutoDepthStencilFormat; }
const RGCaps & GetDeviceCaps() { return g_d3dcaps; }
rmatrix RGetTransform(RGTRANSFORMSTATETYPE ts)
{
	rmatrix mat;
	RGetDevice()->GetTransform(ts, static_cast<RGMatrix*>(mat));
	return mat;
}
void RSetTransform(RGTRANSFORMSTATETYPE ts, const rmatrix & mat)
{
	RGetDevice()->SetTransform(ts, static_cast<const RGMatrix*>(mat));
}
static u32 g_rsnRenderFlags = RRENDER_CLEAR_BACKBUFFER;
void RSetRenderFlags(u32 nFlags) { g_rsnRenderFlags = nFlags; }
u32 RGetRenderFlags() { return g_rsnRenderFlags; }
int RGetVideoMemory() { return g_nVideoMemory; }

int RGetApproxVMem() {
	if (!g_pd3dDevice)
		return 0;
	return int(g_pd3dDevice->GetAvailableTextureMem() / 2);
}

HRESULT RError(int nErrCode)
{
	RSetError(nErrCode);
	return RFrame_Error();
}

static bool CreateGfxContext(HWND hWnd)
{
	if (!g_pD3D)
	{
		g_pD3D = RGCreateContext(hWnd);

		if (!g_pD3D)
		{
			mlog("Error: Failed to create the Vulkan context\n");
			return false;
		}
	}

	g_pD3D->GetAdapterIdentifier(0, 0, &g_DeviceID);

	return true;
}

RGAdapterIdentifier*	RGetAdapterID()
{
	if (!g_pD3D) assert(false);
	return &g_DeviceID;
}

BOOL IsCompressedTextureFormatOk(RGFORMAT TextureFormat)
{
	HRESULT hr = g_pD3D->CheckDeviceFormat(RGADAPTER_DEFAULT,
		RGDEVTYPE_HAL,
		g_PixelFormat,
		0,
		RGRTYPE_TEXTURE,
		TextureFormat);

	return SUCCEEDED(hr);
}

void RSetFileSystem(MZFileSystem *pFileSystem) { g_pFileSystem = pFileSystem; }

RParticleSystem *RGetParticleSystem() { return &g_ParticleSystem; }

static void InitDevice()
{
	g_pd3dDevice->SetRenderState(RGRS_NORMALIZENORMALS, TRUE);
	g_pd3dDevice->SetRenderState(RGRS_LIGHTING, FALSE);
	g_pd3dDevice->SetRenderState(RGRS_CULLMODE, RGCULL_NONE);
	g_pd3dDevice->SetSamplerState(0, RGSAMP_MAGFILTER, RGTEXF_LINEAR);
	g_pd3dDevice->SetSamplerState(0, RGSAMP_MINFILTER, RGTEXF_LINEAR);
	g_pd3dDevice->SetSamplerState(0, RGSAMP_MIPFILTER, g_bTrilinear ? RGTEXF_LINEAR : RGTEXF_NONE);
	g_pd3dDevice->SetSamplerState(1, RGSAMP_MAGFILTER, RGTEXF_LINEAR);
	g_pd3dDevice->SetSamplerState(1, RGSAMP_MINFILTER, RGTEXF_LINEAR);
	g_pd3dDevice->SetSamplerState(1, RGSAMP_MIPFILTER, g_bTrilinear ? RGTEXF_LINEAR : RGTEXF_NONE);

	g_pd3dDevice->SetRenderState(RGRS_ALPHAFUNC, RGCMP_NOTEQUAL);

	RSetWBuffer(true);

	float fMaxBias = -1.0f;
	// Reinterpret the float's bits as a DWORD (the old *(unsigned long*)& read 8 bytes off a 4-byte float).
	DWORD BiasBits;
	static_assert(sizeof(BiasBits) == sizeof(fMaxBias), "");
	memcpy(&BiasBits, &fMaxBias, sizeof(BiasBits));
	g_pd3dDevice->SetSamplerState(0, RGSAMP_MIPMAPLODBIAS, BiasBits);
	g_pd3dDevice->SetSamplerState(1, RGSAMP_MIPMAPLODBIAS, BiasBits);

	g_nVideoMemory = g_pd3dDevice->GetAvailableTextureMem() / 2;

	if (RGERR_NOTAVAILABLE == g_pd3dDevice->CreateQuery(RGQUERYTYPE_OCCLUSION, NULL))
		g_bQuery = false;
	else
		g_bQuery = true;

	RBeginScene();
}

void CheckMipFilter()
{
	auto pd3dDevice = RGetDevice();

	pd3dDevice->SetSamplerState(0, RGSAMP_MAGFILTER, RGTEXF_LINEAR);
	pd3dDevice->SetSamplerState(0, RGSAMP_MINFILTER, RGTEXF_LINEAR);
	pd3dDevice->SetSamplerState(0, RGSAMP_MIPFILTER, RGTEXF_LINEAR);
	pd3dDevice->SetSamplerState(1, RGSAMP_MAGFILTER, RGTEXF_LINEAR);
	pd3dDevice->SetSamplerState(1, RGSAMP_MINFILTER, RGTEXF_LINEAR);
	pd3dDevice->SetSamplerState(1, RGSAMP_MIPFILTER, RGTEXF_LINEAR);

	pd3dDevice->SetTextureStageState(1, RGTSS_COLORARG1, RGTA_TEXTURE);
	pd3dDevice->SetTextureStageState(1, RGTSS_COLOROP, RGTOP_SELECTARG1);
	pd3dDevice->SetTextureStageState(1, RGTSS_ALPHAARG1, RGTA_TEXTURE);
	pd3dDevice->SetTextureStageState(1, RGTSS_ALPHAOP, RGTOP_SELECTARG1);

	RGPtr<RGVertexDeclaration> DefaultVertexDeclaration;

	RGVertexElement Elements[] = {
		{ 0, 0, RGDECLTYPE_FLOAT3, RGDECLMETHOD_DEFAULT, RGDECLUSAGE_POSITION, 0 },
		{ 0, sizeof(float) * 3, RGDECLTYPE_FLOAT2, RGDECLMETHOD_DEFAULT, RGDECLUSAGE_TEXCOORD, 0 },
		RGDECL_END()
	};

	RGetDevice()->CreateVertexDeclaration(Elements, MakeWriteProxy(DefaultVertexDeclaration));
	RGetDevice()->SetVertexDeclaration(DefaultVertexDeclaration.get());

	DWORD dwNumPasses;
	HRESULT hr = pd3dDevice->ValidateDevice(&dwNumPasses);
	if (hr == RGERR_UNSUPPORTEDTEXTUREFILTER) {
		g_bTrilinear = false;
	}
}

static void EnumAdapters()
{
	for (u32 i{}; i < g_pD3D->GetAdapterCount(); ++i)
	{
		RGAdapterIdentifier Identifier;
		g_pD3D->GetAdapterIdentifier(i, 0, &Identifier);
		MLog("Adapter %d: %s\n", i, Identifier.Description);
	}
}

static bool InitGfx(HWND hWnd, const RMODEPARAMS* params)
{
	if (CreateGfxContext(hWnd) == false)
	{
		RError(RERROR_CANNOT_CREATE_D3D);
		return false;
	}

	if (CheckVideoAdapterSupported() == false)
	{
		if (RError(RERROR_INVALID_DEVICE) != R_OK)
			return false;
	}

	g_pD3D->GetDeviceCaps(RGADAPTER_DEFAULT, RGDEVTYPE_HAL, &g_d3dcaps);

	auto& d3dcaps = g_d3dcaps;
	g_bHardwareTNL = (d3dcaps.DevCaps & RGDEVCAPS_HWTRANSFORMANDLIGHT) != 0;

	g_bAvailUserClipPlane = (d3dcaps.MaxUserClipPlanes > 0) ? true : false;
	if (d3dcaps.RasterCaps & RGPRASTERCAPS_WFOG) mlog("WFog Enabled Device.\n");

	g_bSupportVS = d3dcaps.VertexShaderVersion >= RGVS_VERSION(1, 1);

	if (!g_bSupportVS)
	{
		mlog("Vertex shader isn't supported (expected at least 1_1, got %d_%d)\n",
			RGSHADER_VERSION_MAJOR(g_d3dcaps.VertexShaderVersion),
			RGSHADER_VERSION_MINOR(g_d3dcaps.VertexShaderVersion));
	}
	else
	{
		if (d3dcaps.MaxVertexShaderConst < 60)
		{
			mlog("Too small Constant Number to use Hardware Skinning so Disable Vertex Shader\n");
			g_bSupportVS = false;
		}
	}

	// Get screen information
	HRESULT hr;
	hr = g_pD3D->GetAdapterDisplayMode(RGADAPTER_DEFAULT, &g_d3ddm);

	g_FullscreenMode = params->FullscreenMode;
	g_nScreenWidth = params->nWidth;
	g_nScreenHeight = params->nHeight;
	g_PixelFormat = g_d3ddm.Format;

	ZeroMemory(&g_d3dpp, sizeof(g_d3dpp));
	g_d3dpp.SwapEffect = RGSWAPEFFECT_DISCARD;
	g_d3dpp.BackBufferWidth = params->nWidth;
	g_d3dpp.BackBufferHeight = params->nHeight;
	g_d3dpp.BackBufferCount = bTripleBuffer ? 2 : 1;
	g_d3dpp.Windowed = params->FullscreenMode != FullscreenType::Fullscreen;
	g_d3dpp.BackBufferFormat = g_PixelFormat;
	g_d3dpp.EnableAutoDepthStencil = TRUE;
	g_d3dpp.MultiSampleType = g_MultiSample;

	g_bStencilBuffer = true;
	if (FAILED(g_pD3D->CheckDeviceFormat(RGADAPTER_DEFAULT, RGDEVTYPE_HAL, RGFMT_X8R8G8B8, RGUSAGE_DEPTHSTENCIL, RGRTYPE_SURFACE, RGFMT_D24S8)) ||
		FAILED(g_pD3D->CheckDeviceFormat(RGADAPTER_DEFAULT, RGDEVTYPE_HAL, RGFMT_R5G6B5, RGUSAGE_DEPTHSTENCIL, RGRTYPE_SURFACE, RGFMT_D24S8)))
	{
		mlog("Does not provide D24S8 DepthStencil Buffer Format\n");
		g_bStencilBuffer = false;
	}
	else if (FAILED(g_pD3D->CheckDepthStencilMatch(RGADAPTER_DEFAULT, RGDEVTYPE_HAL, g_PixelFormat, g_PixelFormat, RGFMT_D24S8)))
	{
		mlog("D24S8 DepthStencil Buffer Format doesn't match for current display mode\n");
		g_bStencilBuffer = false;
	}
	if (g_bStencilBuffer)
		g_d3dpp.AutoDepthStencilFormat = RGFMT_D24S8;
	else
		g_d3dpp.AutoDepthStencilFormat = RGFMT_D16;


	g_d3dpp.Flags = 0;
	g_d3dpp.PresentationInterval = RGPRESENT_INTERVAL_IMMEDIATE;

	u32 BehaviorFlags = RGCREATE_FPU_PRESERVE |
		(g_bHardwareTNL ? RGCREATE_HARDWARE_VERTEXPROCESSING : RGCREATE_SOFTWARE_VERTEXPROCESSING);

	if (IsDynamicResourceLoad())
		BehaviorFlags |= RGCREATE_MULTITHREADED;

#ifndef _NVPERFHUD
	if (FAILED(g_pD3D->CreateDevice(RGADAPTER_DEFAULT, RGDEVTYPE_HAL, hWnd, BehaviorFlags, &g_d3dpp, &g_pd3dDevice)))
	{
		SAFE_RELEASE(g_pD3D);
		mlog("Failed to create the graphics device\n");
		return false;
	}
#else
	UINT AdapterToUse = RGADAPTER_DEFAULT;
	RGDEVTYPE DeviceType = RGDEVTYPE_HAL;

	for (UINT Adapter = 0; Adapter < g_pD3D->GetAdapterCount(); Adapter++)
	{
		RGAdapterIdentifier Identifier;
		HRESULT Res = g_pD3D->GetAdapterIdentifier(Adapter, 0, &Identifier);
		if (strcmp(Identifier.Description, "NVIDIA NVPerfHUD") == 0)
		{
			AdapterToUse = Adapter;
			DeviceType = RGDEVTYPE_REF;
			break;
		}
	}
	if (FAILED(g_pD3D->CreateDevice(AdapterToUse, DeviceType, hWnd, RGCREATE_HARDWARE_VERTEXPROCESSING, &g_d3dpp, &g_pd3dDevice)))
	{
		mlog("can't create device\n");
		return false;
	}

#endif

	mlog("Device created\n");

	RSetViewport(0, 0, g_nScreenWidth, g_nScreenHeight);
	g_pd3dDevice->Clear(0, NULL, RGCLEAR_TARGET | RGCLEAR_ZBUFFER, 0x000000, 1.0f, 0);

	CheckMipFilter();
	InitDevice();
	RFrame_Restore();
	RBaseTexture_Create();
	if (!RFontCreate())
	{
		RCloseDisplay();
		mlog("Failed to create font\n");
		return false;
	}

	RGetDevice()->Clear(0, NULL, RGCLEAR_TARGET, 0x00000000, 1.0f, 0);
	RFlip();

	return true;
}

bool RInitDisplay(HWND hWnd, const RMODEPARAMS *params)
{
	if (!InitGfx(hWnd, params))
		return false;

	new (rs2buf) RS2{};

	return true;
}

bool RCloseDisplay()
{
	RFontDestroy();
	RBaseTexture_Destroy();
	RFrame_Invalidate();
	RBaseTexture_Invalidate();

	if (g_pd3dDevice)
	{
		g_pd3dDevice->EndScene();
		SAFE_RELEASE(g_pd3dDevice);
	}

	SAFE_RELEASE(g_pD3D);
	return true;
}

void RAdjustWindow(const RMODEPARAMS* ModeParams)
{
	auto* Window = static_cast<SDL_Window*>(g_hWnd);
	if (!Window)
		return;

	switch (ModeParams->FullscreenMode)
	{
	case FullscreenType::Fullscreen:
		SDL_SetWindowBordered(Window, SDL_FALSE);
		SDL_SetWindowSize(Window, ModeParams->nWidth, ModeParams->nHeight);
		SDL_SetWindowFullscreen(Window, SDL_WINDOW_FULLSCREEN_DESKTOP);
		break;
	case FullscreenType::Borderless:
		// A borderless window the size of the desktop. SDL's "fullscreen desktop" is exactly that and,
		// unlike a plain borderless window, macOS lets it cover the menu bar and Dock.
		SDL_SetWindowBordered(Window, SDL_FALSE);
		SDL_SetWindowSize(Window, ModeParams->nWidth, ModeParams->nHeight);
		SDL_SetWindowFullscreen(Window, SDL_WINDOW_FULLSCREEN_DESKTOP);
		break;
	case FullscreenType::Windowed:
	default:
		SDL_SetWindowFullscreen(Window, 0);
		SDL_SetWindowBordered(Window, SDL_TRUE);
		SDL_SetWindowSize(Window, ModeParams->nWidth, ModeParams->nHeight);
		break;
	}
	SDL_ShowWindow(Window);
}

void RResetDevice(const RMODEPARAMS *params)
{
	mlog("Resetting device...\n");

	RFrame_Invalidate();
	RBaseTexture_Invalidate();
	RS2::Get().OnInvalidate();

	g_FullscreenMode = params->FullscreenMode;
	g_nScreenWidth = params->nWidth;
	g_nScreenHeight = params->nHeight;
	g_PixelFormat = g_d3ddm.Format;

	bool Fullscreen = params->FullscreenMode == FullscreenType::Fullscreen;
	g_d3dpp.Windowed = !Fullscreen;
	g_d3dpp.BackBufferWidth = g_nScreenWidth;
	g_d3dpp.BackBufferHeight = g_nScreenHeight;
	g_d3dpp.BackBufferFormat = g_PixelFormat;
	g_d3dpp.MultiSampleType = g_MultiSample;

	auto hr = g_pd3dDevice->Reset(&g_d3dpp);

	if (hr != RG_OK) {
		char errstr[512];
		sprintf_safe(errstr, "Device reset failed: 0x%08X", static_cast<unsigned>(hr));
		mlog("%s\n", errstr);
		assert(false);
		throw std::runtime_error{ errstr };
	}

	InitDevice();

	RAdjustWindow(params);

	RSetViewport(0, 0, g_nScreenWidth, g_nScreenHeight);

	RUpdateCamera();

	RResetTransform();

	RS2::Get().OnRestore();
	RBaseTexture_Restore();
	RFrame_Restore();

	MLog("... SUCCESS!\n");
}

RRESULT RIsReadyToRender()
{
	if (!g_pd3dDevice) return R_NOTREADY;

	HRESULT hr;
	if (FAILED(hr = g_pd3dDevice->TestCooperativeLevel()))
	{
		// If the device was lost, do not render until we get it back
		if (RGERR_DEVICELOST == hr)
			return R_NOTREADY;

		// Check if the device needs to be resized.
		if (RGERR_DEVICENOTRESET == hr)
			return R_RESTORED;
	}
	return R_OK;
}

#define FPS_INTERVAL 1000

static u32 g_clear_color = 0x00000000;

void SetClearColor(u32 c) {
	g_clear_color = c;
}

bool REndScene()
{
	g_pd3dDevice->EndScene();
	return true;
}

bool RBeginScene()
{
	g_pd3dDevice->BeginScene();
	return true;
}

void RFlip()
{
	REndScene();

	RFrame_PrePresent();

	g_pd3dDevice->Present(NULL, NULL, NULL, NULL);

	RClear();

	RBeginScene();

	g_nFrameCount++;
	auto currentTime = GetGlobalTimeMS();
	if (g_dwLastFPSTime + FPS_INTERVAL < currentTime)
	{
		g_fFPS = (g_nFrameCount - g_nLastFrameCount)*FPS_INTERVAL /
			((float)(currentTime - g_dwLastFPSTime) *
			(FPS_INTERVAL / 1000));
		g_dwLastFPSTime = currentTime;
		g_nLastFrameCount = g_nFrameCount;
	}
}

void RClear()
{
	if (g_rsnRenderFlags && RRENDER_CLEAR_BACKBUFFER)
		g_pd3dDevice->Clear(0, NULL, RGCLEAR_TARGET | RGCLEAR_ZBUFFER, g_clear_color, 1.0f, 0L);
	else
		g_pd3dDevice->Clear(0, NULL, RGCLEAR_ZBUFFER, g_clear_color, 1.0f, 0);
}

void RDrawLine(const rvector &v1, const rvector &v2, u32 dwColor)
{
	struct LVERTEX {
		float x, y, z;
		u32 color;
	};

	LVERTEX ver[2] = { {v1.x,v1.y,v1.z,dwColor}, {v2.x,v2.y,v2.z,dwColor} };

	HRESULT hr = RGetDevice()->DrawPrimitiveUP(RGPT_LINELIST, 1, ver, sizeof(LVERTEX));
}

rvector RGetTransformCoord(const rvector &coord)
{
	return TransformCoord(coord, RViewProjectionViewport);
}

// data is a top-down array of x*y 32-bit pixels laid out as B,G,R,A in memory.
static std::vector<u8> ScreenshotToRGB(int x, int y, const void* data)
{
	std::vector<u8> rgb(size_t(x) * y * 3);
	auto* src = static_cast<const u8*>(data);
	for (size_t i = 0; i < size_t(x) * y; ++i)
	{
		rgb[i * 3 + 0] = src[i * 4 + 2];
		rgb[i * 3 + 1] = src[i * 4 + 1];
		rgb[i * 3 + 2] = src[i * 4 + 0];
	}
	return rgb;
}

bool RSaveAsBmp(int x, int y, void *data, const char *szFilename)
{
	if (!data) return false;
	auto rgb = ScreenshotToRGB(x, y, data);
	return stbi_write_bmp(szFilename, x, y, 3, rgb.data()) != 0;
}

// Encodes the image as a BMP into a new[]-allocated buffer (caller delete[]s it). Used by the
// lightmap generator to embed lightmaps in the .lm file.
bool SaveMemoryBmp(int x, int y, void *data, void **retmemory, int *nsize)
{
	if (!data || !retmemory || !nsize) return false;
	auto rgb = ScreenshotToRGB(x, y, data);
	std::vector<unsigned char> out;
	auto write = [](void* ctx, void* d, int n) {
		auto* v = static_cast<std::vector<unsigned char>*>(ctx);
		v->insert(v->end(), static_cast<unsigned char*>(d), static_cast<unsigned char*>(d) + n);
	};
	if (!stbi_write_bmp_to_func(write, &out, x, y, 3, rgb.data())) return false;
	auto* mem = new unsigned char[out.size()];
	memcpy(mem, out.data(), out.size());
	*retmemory = mem;
	*nsize = static_cast<int>(out.size());
	return true;
}

bool RSaveAsJpeg(int x, int y, void *data, const char *szFilename)
{
	if (!data) return false;
	auto rgb = ScreenshotToRGB(x, y, data);
	return stbi_write_jpg(szFilename, x, y, 3, rgb.data(), 90) != 0;
}

bool RSaveAsPng(int x, int y, void *data, const char *szFilename)
{
	if (!data) return false;
	auto rgb = ScreenshotToRGB(x, y, data);
	return stbi_write_png(szFilename, x, y, 3, rgb.data(), x * 3) != 0;
}

bool RScreenShot(int x, int y, void *data, const char *szFilename, ScreenshotFormatType Format)
{
	auto* Extension = GetScreenshotFormatExtension(Format);
	if (!Extension)
		return false;

	char FullFilename[MFile::MaxPath];
	sprintf_safe(FullFilename, "%s.%s", szFilename, Extension);

	switch (Format)
	{
	case ScreenshotFormatType::BMP:
		return RSaveAsBmp(x, y, data, FullFilename);
	case ScreenshotFormatType::JPG:
		return RSaveAsJpeg(x, y, data, FullFilename);
	case ScreenshotFormatType::PNG:
		return RSaveAsPng(x, y, data, FullFilename);
	}

	return false;
}

bool RGetScreenLine(int sx, int sy, rvector *pos, rvector *dir)
{
	rvector scrpoint = rvector((float)sx, (float)sy, 0.1f);

	rmatrix inv;
	inv = Inverse(RViewProjectionViewport);

	rvector worldpoint = TransformCoord(scrpoint, inv);

	*pos = RCameraPosition;
	*dir = Normalized(worldpoint - RCameraPosition);

	return true;
}

rvector RGetIntersection(int x, int y, rplane &plane)
{
	rvector scrpoint = rvector((float)x, (float)y, 0.1f);

	rmatrix inv = Inverse(RViewProjectionViewport);

	rvector worldpoint = TransformCoord(scrpoint, inv);

	rvector ret;
	IntersectLineSegmentPlane(&ret, plane, worldpoint, RCameraPosition);

	return ret;
}

bool RGetIntersection(rvector& a, rvector& b, rplane &plane, rvector* pIntersection)
{
	rvector d = b - a;

	float t = -(plane.a * d.x + plane.b * d.y + plane.c * d.z + plane.d)
		/ (plane.a * a.x + plane.b * a.y + plane.c * a.z);

	if (t < 0.0f || t > 1.0f)
	{
		return false;
	}
	else
	{
		*pIntersection = a + t*d;
	}
	return true;
}

void RSetGammaRamp(unsigned short nGammaValue)
{
	auto* Window = static_cast<SDL_Window*>(g_hWnd);
	if (!Window) return;

	Uint16 ramp[256];
	for (int i = 0; i < 256; i++)
		ramp[i] = static_cast<Uint16>(std::min(i * int(nGammaValue), 65535));
	// Not supported on every platform (notably some Metal-backed setups); failure is harmless.
	SDL_SetWindowGammaRamp(Window, ramp, ramp, ramp);
}

void RDrawCylinder(rvector origin, float fRadius, float fHeight, int nSegment)
{
	RGetDevice()->SetTexture(0, NULL);
	RGetDevice()->SetTexture(1, NULL);
	RGetDevice()->SetFVF(RGFVF_XYZ | RGFVF_DIFFUSE);
	for (int i = 0; i < nSegment; i++)
	{
		float fAngle = i * 2 * PI_FLOAT / (float)nSegment;
		float fAngle2 = (i + 1) * 2 * PI_FLOAT / (float)nSegment;

		rvector a = fRadius*rvector(cos(fAngle), sin(fAngle), 0) + origin;
		rvector b = fRadius*rvector(cos(fAngle2), sin(fAngle2), 0) + origin;

		RDrawLine(a + rvector(0, 0, fHeight), b + rvector(0, 0, fHeight), 0xffff0000);
		RDrawLine(a - rvector(0, 0, fHeight), b - rvector(0, 0, fHeight), 0xffff0000);

		RDrawLine(a + rvector(0, 0, fHeight), a - rvector(0, 0, fHeight), 0xffff0000);
	}
}

void RDrawCorn(rvector center, rvector pole, float fRadius, int nSegment)
{
	RGetDevice()->SetTexture(0, NULL);
	RGetDevice()->SetTexture(1, NULL);
	RGetDevice()->SetFVF(RGFVF_XYZ | RGFVF_DIFFUSE);

	rvector dir = pole - center;
	Normalize(dir);

	rvector up = DotProduct(dir, rvector(0, 0, 1)) > DotProduct(dir, rvector(0, 1, 0)) ?
		rvector(0, 1, 0) : rvector(0, 0, 1);

	rvector x, y;
	CrossProduct(&x, up, dir);
	Normalize(x);
	CrossProduct(&y, x, dir);
	Normalize(y);

	for (int i = 0; i < nSegment; i++)
	{
		float fAngle = i * 2 * PI_FLOAT / (float)nSegment;
		float fAngle2 = (i + 1) * 2 * PI_FLOAT / (float)nSegment;

		rvector a = fRadius*(x*cos(fAngle) + y*sin(fAngle)) + center;
		rvector b = fRadius*(x*cos(fAngle2) + y*sin(fAngle2)) + center;

		RDrawLine(a, pole, 0xffff0000);
		RDrawLine(a, b, 0xffff0000);
	}
}

void RDrawSphere(rvector origin, float fRadius, int nSegment, u32 Color)
{
	RGetDevice()->SetTexture(0, NULL);
	RGetDevice()->SetTexture(1, NULL);
	RGetDevice()->SetFVF(RGFVF_XYZ | RGFVF_DIFFUSE);

	for (int i = 0; i < nSegment; i++)
	{
		float fAngleZ = i * 2 * PI_FLOAT / (float)nSegment;
		float fAngleZ2 = (i + 1) * 2 * PI_FLOAT / (float)nSegment;
		for (int j = 0; j < nSegment; j++)
		{
			float fAngle = j * 2 * PI_FLOAT / (float)nSegment;
			float fAngle2 = (j + 1) * 2 * PI_FLOAT / (float)nSegment;

			rvector a = fRadius * rvector(cos(fAngle) * cos(fAngleZ),
				sin(fAngle) * cos(fAngleZ),
				sin(fAngleZ)) + origin;

			rvector b = fRadius * rvector(cos(fAngle2) * cos(fAngleZ),
				sin(fAngle2) * cos(fAngleZ),
				sin(fAngleZ)) + origin;

			RDrawLine(a, b, Color);

			b = fRadius * rvector(cos(fAngle) * cos(fAngleZ2),
				sin(fAngle) * cos(fAngleZ2),
				sin(fAngleZ2)) + origin;

			RDrawLine(a, b, Color);
		}
	}
}

void RDrawAxis(rvector origin, float fSize)
{
	RGetDevice()->SetTexture(0, NULL);
	RGetDevice()->SetTexture(1, NULL);
	RGetDevice()->SetFVF(RGFVF_XYZ | RGFVF_DIFFUSE);

	RDrawLine(origin, origin + rvector(fSize, 0, 0), 0xffff0000);
	RDrawLine(origin, origin + rvector(0, fSize, 0), 0xff00ff00);
	RDrawLine(origin, origin + rvector(0, 0, fSize), 0xff0000ff);
}

void RDrawCircle(rvector origin, float fRadius, int nSegment)
{
	RGetDevice()->SetTexture(0, NULL);
	RGetDevice()->SetTexture(1, NULL);
	RGetDevice()->SetFVF(RGFVF_XYZ | RGFVF_DIFFUSE);
	for (int i = 0; i < nSegment; i++)
	{
		float fAngle = i * 2 * PI_FLOAT / (float)nSegment;
		float fAngle2 = (i + 1) * 2 * PI_FLOAT / (float)nSegment;

		rvector a = fRadius*rvector(cos(fAngle), sin(fAngle), 0) + origin;
		rvector b = fRadius*rvector(cos(fAngle2), sin(fAngle2), 0) + origin;

		RDrawLine(a, b, 0xffff0000);
	}
}

void RDrawArc(rvector origin, float fRadius, float fAngle1, float fAngle2, int nSegment, u32 color)
{
	float fAngle = fAngle2 - fAngle1;
	for (int i = 0; i < nSegment; i++)
	{
		float fAngleA = fAngle1 + (i * fAngle / (float)nSegment);
		float fAngleB = fAngle1 + ((i + 1) * fAngle / (float)nSegment);

		rvector a = fRadius*rvector(cos(fAngleA), sin(fAngleA), 0) + origin;
		rvector b = fRadius*rvector(cos(fAngleB), sin(fAngleB), 0) + origin;

		RDrawLine(a, b, color);
	}

}

void RSetWBuffer(bool bEnable)
{
	if (bEnable) {
		if (g_d3dcaps.RasterCaps & RGPRASTERCAPS_WBUFFER) {
			RGetDevice()->SetRenderState(RGRS_ZENABLE, RGZB_USEW);
		}
		else {
			RGetDevice()->SetRenderState(RGRS_ZENABLE, RGZB_TRUE);
		}
	}
	else {
		RGetDevice()->SetRenderState(RGRS_ZENABLE, FALSE);
	}
}

int RGetAdapterModeCount(RGFORMAT Format, UINT Adapter)
{
	return g_pD3D->GetAdapterModeCount(Adapter, Format);
}

bool REnumAdapterMode(UINT Adapter, RGFORMAT Format, UINT Mode, RGDisplayMode* pMode)
{
	if (pMode == 0)
		return false;
	g_pD3D->EnumAdapterModes(Adapter, Format, Mode, pMode);
	return true;
}

void RSetFog(bool bFog, float fNear, float fFar, u32 dwColor)
{
	g_bFog = bFog;
	g_pd3dDevice->SetRenderState(RGRS_FOGENABLE, g_bFog);
	if (bFog)
	{
		g_fFogNear = fNear;
		g_fFogFar = fFar;
		g_dwFogColor = dwColor;
		g_pd3dDevice->SetRenderState(RGRS_FOGCOLOR, dwColor);
		g_pd3dDevice->SetRenderState(RGRS_FOGTABLEMODE, RGFOG_LINEAR);
		g_pd3dDevice->SetRenderState(RGRS_FOGSTART, *(u32 *)(&g_fFogNear));
		g_pd3dDevice->SetRenderState(RGRS_FOGEND, *(u32 *)(&g_fFogFar));
	}
}

bool RGetFog() { return g_bFog; }
float RGetFogNear() { return g_fFogNear; }
float RGetFogFar() { return g_fFogFar; }
u32 RGetFogColor() { return g_dwFogColor; }


bool CheckVideoAdapterSupported()
{
	bool bSupported = true;

	RGAdapterIdentifier *ai = RGetAdapterID();
	if (ai == NULL) return false;


	if (ai->VendorId == 0x8086)
	{
		if (ai->DeviceId == 0x7125)	// 82810E
			bSupported = false;
	}

	if (ai->VendorId == 0x121a) {	// 3dfx
		bSupported = false;
	}


	return bSupported;
}
#endif

_NAMESPACE_REALSPACE2_END
