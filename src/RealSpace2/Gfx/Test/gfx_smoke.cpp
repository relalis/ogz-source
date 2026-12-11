// Smoke test for the RGfx Vulkan backend. Renders a few primitives through the same fixed-function
// call shape the engine uses and checks pixels read back from the back buffer.
#include "RGfx.h"
#include <SDL.h>
#include <cstdio>
#include <cstdlib>
#include <cmath>

struct VtxRHW { float x, y, z, rhw; DWORD color; float u, v; };
#define FVF_RHW (RGFVF_XYZRHW | RGFVF_DIFFUSE | RGFVF_TEX1)
struct Vtx3D { float x, y, z; float nx, ny, nz; DWORD color; };
#define FVF_3D (RGFVF_XYZ | RGFVF_NORMAL | RGFVF_DIFFUSE)

static int failures = 0;
#define CHECK(cond, ...) do { if (!(cond)) { printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); ++failures; } } while (0)

static DWORD ReadPixel(RGSurface* s, int w, int x, int y)
{
	RGLockedRect lr;
	s->LockRect(&lr, nullptr, RGLOCK_READONLY);
	DWORD p = ((DWORD*)((uint8_t*)lr.pBits + y * lr.Pitch))[x];
	s->UnlockRect();
	(void)w;
	return p;
}

static bool Near(DWORD a, DWORD b, int tol = 3)
{
	for (int s = 0; s < 32; s += 8)
		if (abs((int)((a >> s) & 0xFF) - (int)((b >> s) & 0xFF)) > tol) return false;
	return true;
}

int main()
{
	setvbuf(stdout, nullptr, _IONBF, 0);
	if (SDL_Init(SDL_INIT_VIDEO) != 0) { printf("SDL_Init: %s\n", SDL_GetError()); return 2; }
	const int W = 320, H = 240;
	SDL_Window* win = SDL_CreateWindow("smoke", 0, 0, W, H, SDL_WINDOW_VULKAN);
	if (!win) { printf("window: %s\n", SDL_GetError()); return 2; }

	RGContext* ctx = RGCreateContext(win);
	if (!ctx) { printf("context creation failed\n"); return 2; }
	RGAdapterIdentifier id;
	ctx->GetAdapterIdentifier(0, 0, &id);
	printf("adapter: %s\n", id.Description);

	RGPresentParameters pp{};
	pp.BackBufferWidth = W; pp.BackBufferHeight = H; pp.BackBufferFormat = RGFMT_X8R8G8B8; pp.BackBufferCount = 1;
	pp.Windowed = TRUE; pp.EnableAutoDepthStencil = TRUE; pp.AutoDepthStencilFormat = RGFMT_D24S8;
	pp.PresentationInterval = RGPRESENT_INTERVAL_ONE;
	RGDevice* dev = nullptr;
	if (FAILED(ctx->CreateDevice(0, RGDEVTYPE_HAL, win, 0, &pp, &dev))) { printf("device creation failed\n"); return 2; }
	printf("backend: %s\n", dev->GetBackendName());

	// 8x8 texture: left half red, right half green, opaque.
	RGTexture* tex = nullptr;
	CHECK(SUCCEEDED(dev->CreateTexture(8, 8, 1, 0, RGFMT_A8R8G8B8, RGPOOL_MANAGED, &tex)), "create texture");
	{
		RGLockedRect lr;
		tex->LockRect(0, &lr, nullptr, 0);
		for (int y = 0; y < 8; ++y)
			for (int x = 0; x < 8; ++x)
				((DWORD*)((uint8_t*)lr.pBits + y * lr.Pitch))[x] = x < 4 ? 0xFFFF0000 : 0xFF00FF00;
		tex->UnlockRect(0);
	}

	// render target texture 64x64
	RGTexture* rtTex = nullptr;
	CHECK(SUCCEEDED(dev->CreateTexture(64, 64, 1, RGUSAGE_RENDERTARGET, RGFMT_A8R8G8B8, RGPOOL_DEFAULT, &rtTex)), "create RT");

	for (int frame = 0; frame < 3; ++frame)
	{
		dev->BeginScene();

		// ---- pass 1: render target gets a solid magenta, drawn with an RHW triangle pair
		RGSurface *backbuf = nullptr, *rtSurf = nullptr;
		dev->GetRenderTarget(0, &backbuf);
		rtTex->GetSurfaceLevel(0, &rtSurf);
		dev->SetRenderTarget(0, rtSurf);
		dev->Clear(0, nullptr, RGCLEAR_TARGET, 0xFFFF00FF, 1.f, 0);
		dev->SetRenderTarget(0, backbuf);

		// ---- pass 2: back buffer
		dev->Clear(0, nullptr, RGCLEAR_TARGET | RGCLEAR_ZBUFFER, 0xFF000040, 1.f, 0);

		// (a) untextured RHW quad, pure diffuse red at (10,10)-(60,60)
		dev->SetRenderState(RGRS_LIGHTING, FALSE);
		dev->SetRenderState(RGRS_ZENABLE, FALSE);
		dev->SetRenderState(RGRS_CULLMODE, RGCULL_NONE);
		dev->SetTexture(0, nullptr);
		dev->SetTextureStageState(0, RGTSS_COLOROP, RGTOP_SELECTARG1);
		dev->SetTextureStageState(0, RGTSS_COLORARG1, RGTA_DIFFUSE);
		dev->SetTextureStageState(0, RGTSS_ALPHAOP, RGTOP_SELECTARG1);
		dev->SetTextureStageState(0, RGTSS_ALPHAARG1, RGTA_DIFFUSE);
		dev->SetFVF(FVF_RHW);
		auto quad = [&](float x0, float y0, float x1, float y1, DWORD c, VtxRHW* q) {
			q[0] = { x0, y0, 0.f, 1.f, c, 0.f, 0.f };
			q[1] = { x1, y0, 0.f, 1.f, c, 1.f, 0.f };
			q[2] = { x1, y1, 0.f, 1.f, c, 1.f, 1.f };
			q[3] = { x0, y1, 0.f, 1.f, c, 0.f, 1.f };
		};
		VtxRHW q[4];
		quad(10, 10, 60, 60, 0xFFFF0000, q);
		dev->DrawPrimitiveUP(RGPT_TRIANGLEFAN, 2, q, sizeof(VtxRHW));

		// (b) textured quad (red | green texture), modulate with white diffuse
		dev->SetTexture(0, tex);
		dev->SetTextureStageState(0, RGTSS_COLOROP, RGTOP_MODULATE);
		dev->SetTextureStageState(0, RGTSS_COLORARG1, RGTA_TEXTURE);
		dev->SetTextureStageState(0, RGTSS_COLORARG2, RGTA_DIFFUSE);
		dev->SetSamplerState(0, RGSAMP_MAGFILTER, RGTEXF_POINT);
		dev->SetSamplerState(0, RGSAMP_ADDRESSU, RGTADDRESS_CLAMP);
		dev->SetSamplerState(0, RGSAMP_ADDRESSV, RGTADDRESS_CLAMP);
		quad(100, 10, 180, 90, 0xFFFFFFFF, q);
		dev->DrawPrimitiveUP(RGPT_TRIANGLEFAN, 2, q, sizeof(VtxRHW));

		// (c) alpha-blended half-transparent blue over the clear colour
		dev->SetTexture(0, nullptr);
		dev->SetTextureStageState(0, RGTSS_COLOROP, RGTOP_SELECTARG1);
		dev->SetTextureStageState(0, RGTSS_COLORARG1, RGTA_DIFFUSE);
		dev->SetRenderState(RGRS_ALPHABLENDENABLE, TRUE);
		dev->SetRenderState(RGRS_SRCBLEND, RGBLEND_SRCALPHA);
		dev->SetRenderState(RGRS_DESTBLEND, RGBLEND_INVSRCALPHA);
		quad(200, 10, 260, 70, 0x80FFFFFF, q);
		dev->DrawPrimitiveUP(RGPT_TRIANGLEFAN, 2, q, sizeof(VtxRHW));
		dev->SetRenderState(RGRS_ALPHABLENDENABLE, FALSE);

		// (d) render-target texture sampled onto a quad
		dev->SetTexture(0, rtTex);
		dev->SetTextureStageState(0, RGTSS_COLOROP, RGTOP_SELECTARG1);
		dev->SetTextureStageState(0, RGTSS_COLORARG1, RGTA_TEXTURE);
		quad(10, 100, 90, 180, 0xFFFFFFFF, q);
		dev->DrawPrimitiveUP(RGPT_TRIANGLEFAN, 2, q, sizeof(VtxRHW));
		dev->SetTexture(0, nullptr);

		// (f) pre-transformed vertices are absolute render-target pixels; a sub-viewport only clips them
		{
			RGViewport sub{ 200, 80, 80, 40, 0.f, 1.f };
			dev->SetViewport(&sub);
			dev->SetTextureStageState(0, RGTSS_COLORARG1, RGTA_DIFFUSE);
			quad(150, 60, 320, 140, 0xFF00FF00, q);
			dev->DrawPrimitiveUP(RGPT_TRIANGLEFAN, 2, q, sizeof(VtxRHW));
			RGViewport full{ 0, 0, (DWORD)W, (DWORD)H, 0.f, 1.f };
			dev->SetViewport(&full);
		}

		// (e) 3D lit triangle in front of the camera, with a z-buffer: facing +z, directional light along -z
		dev->SetRenderState(RGRS_ZENABLE, TRUE);
		dev->SetRenderState(RGRS_LIGHTING, TRUE);
		dev->SetRenderState(RGRS_AMBIENT, 0);
		RGMatrix I{}; I._11 = I._22 = I._33 = I._44 = 1.f;
		RGMatrix proj = I;   // simple orthographic-ish: x,y in [-1,1] map to NDC directly, z in [0,1]
		dev->SetTransform(RGTS_WORLD, &I);
		dev->SetTransform(RGTS_VIEW, &I);
		dev->SetTransform(RGTS_PROJECTION, &proj);
		RGMaterial mat{};
		mat.Diffuse = { 1.f, 1.f, 1.f, 1.f };
		dev->SetMaterial(&mat);
		RGLight light{};
		light.Type = RGLIGHT_DIRECTIONAL;
		light.Diffuse = { 0.f, 1.f, 0.f, 1.f };
		light.Direction = { 0.f, 0.f, 1.f };   // travelling +z, i.e. towards a face whose normal is -z
		dev->SetLight(0, &light);
		dev->LightEnable(0, TRUE);
		dev->SetRenderState(RGRS_COLORVERTEX, FALSE);
		dev->SetTextureStageState(0, RGTSS_COLOROP, RGTOP_SELECTARG1);
		dev->SetTextureStageState(0, RGTSS_COLORARG1, RGTA_DIFFUSE);
		dev->SetFVF(FVF_3D);
		// NDC x:[-1,1] -> 0..320, y:[-1,1] -> 240..0 (y up). Triangle covering lower right quadrant.
		Vtx3D tri[3] = {
			{ 0.2f, -0.2f, 0.5f, 0, 0, -1.f, 0xFFFFFFFF },
			{ 0.9f, -0.2f, 0.5f, 0, 0, -1.f, 0xFFFFFFFF },
			{ 0.9f, -0.9f, 0.5f, 0, 0, -1.f, 0xFFFFFFFF },
		};
		dev->DrawPrimitiveUP(RGPT_TRIANGLELIST, 1, tri, sizeof(Vtx3D));

		if (frame == 2)
		{
			RGSurface* readback = nullptr;
			dev->CreateOffscreenPlainSurface(W, H, RGFMT_X8R8G8B8, RGPOOL_SYSTEMMEM, &readback);
			dev->GetRenderTargetData(backbuf, readback);

			auto px = [&](int x, int y) { return ReadPixel(readback, W, x, y) & 0x00FFFFFF; };
			CHECK(Near(px(5, 5), 0x000040), "clear colour at (5,5): %06X", px(5, 5));
			CHECK(Near(px(30, 30), 0xFF0000), "untextured RHW quad: %06X (want FF0000)", px(30, 30));
			CHECK(Near(px(120, 40), 0xFF0000), "textured quad left half: %06X (want FF0000)", px(120, 40));
			CHECK(Near(px(160, 40), 0x00FF00), "textured quad right half: %06X (want 00FF00)", px(160, 40));
			// half-transparent white over 0x000040 -> ~ (128,128,160)
			CHECK(Near(px(230, 40), 0x8080A0, 4), "alpha blend: %06X (want ~8080A0)", px(230, 40));
			CHECK(Near(px(50, 140), 0xFF00FF), "render-target texture: %06X (want FF00FF)", px(50, 140));
			CHECK(Near(px(240, 100), 0x00FF00), "RHW quad inside sub-viewport: %06X (want 00FF00)", px(240, 100));
			CHECK(Near(px(170, 100), 0x000040), "RHW quad outside sub-viewport must be clipped: %06X (want 000040)", px(170, 100));
			CHECK(Near(px(240, 100), 0x00FF00), "RHW quad inside sub-viewport: %06X (want 00FF00)", px(240, 100));
			CHECK(Near(px(170, 100), 0x000040), "RHW quad outside sub-viewport must be clipped: %06X (want 000040)", px(170, 100));
			// lit triangle: directional light colour green * white material; inside the triangle at NDC(0.7,-0.3)
			int lx = (int)((0.7f + 1.f) * 0.5f * W), ly = (int)((1.f - (-0.3f)) * 0.5f * H);
			CHECK(Near(px(lx, ly), 0x00FF00), "lit triangle: %06X (want 00FF00) at (%d,%d)", px(lx, ly), lx, ly);
			// pixel outside the triangle keeps the clear colour
			CHECK(Near(px(lx - 100, ly), 0x000040), "outside triangle: %06X", px(lx - 100, ly));

			// dump a PPM for inspection
			FILE* f = fopen("/tmp/gfx_smoke.ppm", "wb");
			if (f)
			{
				fprintf(f, "P6\n%d %d\n255\n", W, H);
				for (int y = 0; y < H; ++y)
					for (int x = 0; x < W; ++x)
					{
						DWORD p = ReadPixel(readback, W, x, y);
						uint8_t rgb[3] = { (uint8_t)(p >> 16), (uint8_t)(p >> 8), (uint8_t)p };
						fwrite(rgb, 1, 3, f);
					}
				fclose(f);
			}
			readback->Release();
		}
		backbuf->Release();
		rtSurf->Release();
		dev->EndScene();
		dev->Present(nullptr, nullptr, nullptr, nullptr);
	}

	tex->Release();
	rtTex->Release();
	dev->Release();
	ctx->Release();
	SDL_DestroyWindow(win);
	SDL_Quit();
	printf(failures ? "%d FAILURE(S)\n" : "ALL PASSED\n", failures);
	return failures ? 1 : 0;
}
