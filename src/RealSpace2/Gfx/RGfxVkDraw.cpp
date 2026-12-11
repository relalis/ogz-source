// RGfx Vulkan backend: device state, fixed-function emulation setup, pipelines and draw calls.
#include "RGfxVkInternal.h"
#include <algorithm>
#include <cmath>

namespace rgvk
{

// std140 mirror of the FF uniform block in Shaders/ff_common.glsl
struct StageStateGpu { int32_t color[4]; int32_t alpha[4]; int32_t misc[4]; float constant[4]; };
struct LightStateGpu { int32_t type[4]; float diffuse[4], specular[4], ambient[4], position[4], direction[4], atten[4], cone[4]; };
struct FFUniforms
{
	float wvp[16], wv[16], view[16], proj[16];
	float world[4][16];
	float texMat[4][16];
	float viewport[4];
	float matDiffuse[4], matAmbient[4], matSpecular[4], matEmissive[4];
	float globalAmbient[4];
	float fogColor[4], fogParams[4], texFactor[4], clipPlane[4];
	float pointParams[4], pointScale[4];
	int32_t f0[4], f1[4], f2[4], f3[4], f4[4], f5[4];
	StageStateGpu stages[4];
	LightStateGpu lights[8];
};
static_assert(sizeof(FFUniforms) <= 2560, "uniform block must fit the descriptor range");

static float AsFloat(DWORD v) { float f; memcpy(&f, &v, 4); return f; }
static DWORD AsDword(float f) { DWORD v; memcpy(&v, &f, 4); return v; }

static void MatMul(const RGMatrix& a, const RGMatrix& b, RGMatrix& out)
{
	RGMatrix r;
	for (int i = 0; i < 4; ++i)
		for (int j = 0; j < 4; ++j)
			r.m[i][j] = a.m[i][0] * b.m[0][j] + a.m[i][1] * b.m[1][j] + a.m[i][2] * b.m[2][j] + a.m[i][3] * b.m[3][j];
	out = r;
}

static RGMatrix Identity()
{
	RGMatrix m;
	memset(&m, 0, sizeof(m));
	m._11 = m._22 = m._33 = m._44 = 1.f;
	return m;
}

static void ColorToFloat4(DWORD c, float* o)
{
	o[0] = ((c >> 16) & 0xFF) / 255.f;
	o[1] = ((c >> 8) & 0xFF) / 255.f;
	o[2] = (c & 0xFF) / 255.f;
	o[3] = ((c >> 24) & 0xFF) / 255.f;
}

static VkBlendFactor MapBlend(DWORD b)
{
	switch (b)
	{
	case RGBLEND_ZERO: return VK_BLEND_FACTOR_ZERO;
	case RGBLEND_ONE: return VK_BLEND_FACTOR_ONE;
	case RGBLEND_SRCCOLOR: return VK_BLEND_FACTOR_SRC_COLOR;
	case RGBLEND_INVSRCCOLOR: return VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR;
	case RGBLEND_SRCALPHA: return VK_BLEND_FACTOR_SRC_ALPHA;
	case RGBLEND_INVSRCALPHA: return VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
	case RGBLEND_DESTALPHA: return VK_BLEND_FACTOR_DST_ALPHA;
	case RGBLEND_INVDESTALPHA: return VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA;
	case RGBLEND_DESTCOLOR: return VK_BLEND_FACTOR_DST_COLOR;
	case RGBLEND_INVDESTCOLOR: return VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR;
	case RGBLEND_SRCALPHASAT: return VK_BLEND_FACTOR_SRC_ALPHA_SATURATE;
	default: return VK_BLEND_FACTOR_ONE;
	}
}

static VkBlendOp MapBlendOp(DWORD op)
{
	switch (op)
	{
	case RGBLENDOP_SUBTRACT: return VK_BLEND_OP_SUBTRACT;
	case RGBLENDOP_REVSUBTRACT: return VK_BLEND_OP_REVERSE_SUBTRACT;
	case RGBLENDOP_MIN: return VK_BLEND_OP_MIN;
	case RGBLENDOP_MAX: return VK_BLEND_OP_MAX;
	default: return VK_BLEND_OP_ADD;
	}
}

static VkCompareOp MapCmp(DWORD f)
{
	switch (f)
	{
	case RGCMP_NEVER: return VK_COMPARE_OP_NEVER;
	case RGCMP_LESS: return VK_COMPARE_OP_LESS;
	case RGCMP_EQUAL: return VK_COMPARE_OP_EQUAL;
	case RGCMP_LESSEQUAL: return VK_COMPARE_OP_LESS_OR_EQUAL;
	case RGCMP_GREATER: return VK_COMPARE_OP_GREATER;
	case RGCMP_NOTEQUAL: return VK_COMPARE_OP_NOT_EQUAL;
	case RGCMP_GREATEREQUAL: return VK_COMPARE_OP_GREATER_OR_EQUAL;
	default: return VK_COMPARE_OP_ALWAYS;
	}
}

static VkStencilOp MapStencilOp(DWORD op)
{
	switch (op)
	{
	case RGSTENCILOP_ZERO: return VK_STENCIL_OP_ZERO;
	case RGSTENCILOP_REPLACE: return VK_STENCIL_OP_REPLACE;
	case RGSTENCILOP_INCRSAT: return VK_STENCIL_OP_INCREMENT_AND_CLAMP;
	case RGSTENCILOP_DECRSAT: return VK_STENCIL_OP_DECREMENT_AND_CLAMP;
	case RGSTENCILOP_INVERT: return VK_STENCIL_OP_INVERT;
	case RGSTENCILOP_INCR: return VK_STENCIL_OP_INCREMENT_AND_WRAP;
	case RGSTENCILOP_DECR: return VK_STENCIL_OP_DECREMENT_AND_WRAP;
	default: return VK_STENCIL_OP_KEEP;
	}
}

static VkPrimitiveTopology MapTopology(RGPRIMITIVETYPE t)
{
	switch (t)
	{
	case RGPT_POINTLIST: return VK_PRIMITIVE_TOPOLOGY_POINT_LIST;
	case RGPT_LINELIST: return VK_PRIMITIVE_TOPOLOGY_LINE_LIST;
	case RGPT_LINESTRIP: return VK_PRIMITIVE_TOPOLOGY_LINE_STRIP;
	case RGPT_TRIANGLESTRIP: return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;
	default: return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;   // lists, and fans (converted to lists)
	}
}

// ---------------------------------------------------------------------------------------
// Default state
// ---------------------------------------------------------------------------------------

void DeviceVk::ApplyDefaultState()
{
	memset(&st, 0, sizeof(st));
	st.rs[RGRS_ZENABLE] = RGZB_TRUE;
	st.rs[RGRS_FILLMODE] = RGFILL_SOLID;
	st.rs[RGRS_SHADEMODE] = RGSHADE_GOURAUD;
	st.rs[RGRS_ZWRITEENABLE] = TRUE;
	st.rs[RGRS_ALPHATESTENABLE] = FALSE;
	st.rs[RGRS_SRCBLEND] = RGBLEND_ONE;
	st.rs[RGRS_DESTBLEND] = RGBLEND_ZERO;
	st.rs[RGRS_CULLMODE] = RGCULL_CCW;
	st.rs[RGRS_ZFUNC] = RGCMP_LESSEQUAL;
	st.rs[RGRS_ALPHAREF] = 0;
	st.rs[RGRS_ALPHAFUNC] = RGCMP_ALWAYS;
	st.rs[RGRS_ALPHABLENDENABLE] = FALSE;
	st.rs[RGRS_FOGENABLE] = FALSE;
	st.rs[RGRS_SPECULARENABLE] = FALSE;
	st.rs[RGRS_FOGCOLOR] = 0;
	st.rs[RGRS_FOGTABLEMODE] = RGFOG_NONE;
	st.rs[RGRS_FOGSTART] = AsDword(0.f);
	st.rs[RGRS_FOGEND] = AsDword(1.f);
	st.rs[RGRS_FOGDENSITY] = AsDword(1.f);
	st.rs[RGRS_STENCILENABLE] = FALSE;
	st.rs[RGRS_STENCILFAIL] = RGSTENCILOP_KEEP;
	st.rs[RGRS_STENCILZFAIL] = RGSTENCILOP_KEEP;
	st.rs[RGRS_STENCILPASS] = RGSTENCILOP_KEEP;
	st.rs[RGRS_STENCILFUNC] = RGCMP_ALWAYS;
	st.rs[RGRS_STENCILREF] = 0;
	st.rs[RGRS_STENCILMASK] = 0xFFFFFFFFu;
	st.rs[RGRS_STENCILWRITEMASK] = 0xFFFFFFFFu;
	st.rs[RGRS_TEXTUREFACTOR] = 0xFFFFFFFFu;
	st.rs[RGRS_CLIPPING] = TRUE;
	st.rs[RGRS_LIGHTING] = TRUE;
	st.rs[RGRS_AMBIENT] = 0;
	st.rs[RGRS_FOGVERTEXMODE] = RGFOG_NONE;
	st.rs[RGRS_COLORVERTEX] = TRUE;
	st.rs[RGRS_LOCALVIEWER] = TRUE;
	st.rs[RGRS_NORMALIZENORMALS] = FALSE;
	st.rs[RGRS_DIFFUSEMATERIALSOURCE] = RGMCS_COLOR1;
	st.rs[RGRS_SPECULARMATERIALSOURCE] = RGMCS_COLOR2;
	st.rs[RGRS_AMBIENTMATERIALSOURCE] = RGMCS_MATERIAL;
	st.rs[RGRS_EMISSIVEMATERIALSOURCE] = RGMCS_MATERIAL;
	st.rs[RGRS_VERTEXBLEND] = 0;
	st.rs[RGRS_CLIPPLANEENABLE] = 0;
	st.rs[RGRS_POINTSIZE] = AsDword(1.f);
	st.rs[RGRS_POINTSIZE_MIN] = AsDword(1.f);
	st.rs[RGRS_POINTSIZE_MAX] = AsDword(64.f);
	st.rs[RGRS_POINTSPRITEENABLE] = FALSE;
	st.rs[RGRS_POINTSCALEENABLE] = FALSE;
	st.rs[RGRS_POINTSCALE_A] = AsDword(1.f);
	st.rs[RGRS_POINTSCALE_B] = AsDword(0.f);
	st.rs[RGRS_POINTSCALE_C] = AsDword(0.f);
	st.rs[RGRS_COLORWRITEENABLE] = 0xF;
	st.rs[RGRS_BLENDOP] = RGBLENDOP_ADD;
	st.rs[RGRS_SCISSORTESTENABLE] = FALSE;

	for (uint32_t s = 0; s < kMaxStages; ++s)
	{
		auto& t = st.tss[s];
		t[RGTSS_COLOROP] = s == 0 ? RGTOP_MODULATE : RGTOP_DISABLE;
		t[RGTSS_COLORARG1] = RGTA_TEXTURE;
		t[RGTSS_COLORARG2] = RGTA_CURRENT;
		t[RGTSS_COLORARG0] = RGTA_CURRENT;
		t[RGTSS_ALPHAOP] = s == 0 ? RGTOP_SELECTARG1 : RGTOP_DISABLE;
		t[RGTSS_ALPHAARG1] = RGTA_TEXTURE;
		t[RGTSS_ALPHAARG2] = RGTA_CURRENT;
		t[RGTSS_ALPHAARG0] = RGTA_CURRENT;
		t[RGTSS_RESULTARG] = RGTA_CURRENT;
		t[RGTSS_TEXCOORDINDEX] = s;
		t[RGTSS_TEXTURETRANSFORMFLAGS] = RGTTFF_DISABLE;
		t[RGTSS_CONSTANT] = 0;
		auto& sm = st.samp[s];
		sm[RGSAMP_ADDRESSU] = sm[RGSAMP_ADDRESSV] = sm[RGSAMP_ADDRESSW] = RGTADDRESS_WRAP;
		sm[RGSAMP_MAGFILTER] = RGTEXF_POINT;
		sm[RGSAMP_MINFILTER] = RGTEXF_POINT;
		sm[RGSAMP_MIPFILTER] = RGTEXF_NONE;
		sm[RGSAMP_MIPMAPLODBIAS] = 0;
		sm[RGSAMP_MAXANISOTROPY] = 1;
		st.tex[s] = Identity();
	}
	for (auto& w : st.world) w = Identity();
	st.view = Identity();
	st.proj = Identity();
	st.material.Diffuse = { 1.f, 1.f, 1.f, 1.f };
	st.material.Ambient = { 1.f, 1.f, 1.f, 1.f };
	st.viewport = RGViewport{ 0, 0, bbW, bbH, 0.f, 1.f };
	uboDirty = true;
	viewportDirty = true;
}

// ---------------------------------------------------------------------------------------
// State setters
// ---------------------------------------------------------------------------------------

HRESULT DeviceVk::SetRenderState(RGRENDERSTATETYPE state, DWORD value)
{
	if ((uint32_t)state >= kMaxRenderStates) return RGERR_INVALIDCALL;
	if (st.rs[state] == value) return RG_OK;
	st.rs[state] = value;
	uboDirty = true;
	if (state == RGRS_SCISSORTESTENABLE) viewportDirty = true;
	return RG_OK;
}

HRESULT DeviceVk::GetRenderState(RGRENDERSTATETYPE state, DWORD* value)
{
	if ((uint32_t)state >= kMaxRenderStates) return RGERR_INVALIDCALL;
	*value = st.rs[state];
	return RG_OK;
}

HRESULT DeviceVk::SetTextureStageState(DWORD stage, RGTEXTURESTAGESTATETYPE type, DWORD value)
{
	if (stage >= kMaxStages || (uint32_t)type >= 40) return RGERR_INVALIDCALL;
	if (st.tss[stage][type] == value) return RG_OK;
	st.tss[stage][type] = value;
	uboDirty = true;
	return RG_OK;
}

HRESULT DeviceVk::GetTextureStageState(DWORD stage, RGTEXTURESTAGESTATETYPE type, DWORD* value)
{
	if (stage >= kMaxStages || (uint32_t)type >= 40) return RGERR_INVALIDCALL;
	*value = st.tss[stage][type];
	return RG_OK;
}

HRESULT DeviceVk::SetSamplerState(DWORD sampler, RGSAMPLERSTATETYPE type, DWORD value)
{
	if (sampler >= kMaxStages || (uint32_t)type >= 16) return RGERR_INVALIDCALL;
	st.samp[sampler][type] = value;
	return RG_OK;
}

HRESULT DeviceVk::GetSamplerState(DWORD sampler, RGSAMPLERSTATETYPE type, DWORD* value)
{
	if (sampler >= kMaxStages || (uint32_t)type >= 16) return RGERR_INVALIDCALL;
	*value = st.samp[sampler][type];
	return RG_OK;
}

HRESULT DeviceVk::SetTransform(RGTRANSFORMSTATETYPE state, const RGMatrix* m)
{
	if (state == RGTS_VIEW) st.view = *m;
	else if (state == RGTS_PROJECTION) st.proj = *m;
	else if (state >= RGTS_TEXTURE0 && state < RGTS_TEXTURE0 + kMaxStages) st.tex[state - RGTS_TEXTURE0] = *m;
	else if (state >= 256 && state < 256 + 4) st.world[state - 256] = *m;
	else return RG_OK;
	uboDirty = true;
	return RG_OK;
}

HRESULT DeviceVk::GetTransform(RGTRANSFORMSTATETYPE state, RGMatrix* m)
{
	if (state == RGTS_VIEW) *m = st.view;
	else if (state == RGTS_PROJECTION) *m = st.proj;
	else if (state >= RGTS_TEXTURE0 && state < RGTS_TEXTURE0 + kMaxStages) *m = st.tex[state - RGTS_TEXTURE0];
	else if (state >= 256 && state < 256 + 4) *m = st.world[state - 256];
	else *m = Identity();
	return RG_OK;
}

HRESULT DeviceVk::SetMaterial(const RGMaterial* m) { st.material = *m; uboDirty = true; return RG_OK; }
HRESULT DeviceVk::GetMaterial(RGMaterial* m) { *m = st.material; return RG_OK; }

HRESULT DeviceVk::SetLight(DWORD index, const RGLight* l)
{
	if (index >= kMaxLights) return RGERR_INVALIDCALL;
	st.lights[index] = *l;
	st.lightSet[index] = true;
	uboDirty = true;
	return RG_OK;
}
HRESULT DeviceVk::GetLight(DWORD index, RGLight* l)
{
	if (index >= kMaxLights || !st.lightSet[index]) return RGERR_INVALIDCALL;
	*l = st.lights[index];
	return RG_OK;
}
HRESULT DeviceVk::LightEnable(DWORD index, BOOL enable)
{
	if (index >= kMaxLights) return RGERR_INVALIDCALL;
	st.lightEnabled[index] = enable != 0;
	uboDirty = true;
	return RG_OK;
}

HRESULT DeviceVk::GetLightEnable(DWORD index, BOOL* enable)
{
	if (index >= kMaxLights || !enable) return RGERR_INVALIDCALL;
	*enable = st.lightEnabled[index] ? TRUE : FALSE;
	return RG_OK;
}
HRESULT DeviceVk::ValidateDevice(DWORD* numPasses)
{
	// Every fixed-function state combination is expressible in the uber shader.
	if (numPasses) *numPasses = 1;
	return RG_OK;
}

HRESULT DeviceVk::SetTexture(DWORD stage, RGTexture* tex)
{
	if (stage >= kMaxStages) return tex ? RGERR_INVALIDCALL : RG_OK;
	if (tex == textures[stage]) return RG_OK;
	if (tex) tex->AddRef();
	if (textures[stage]) textures[stage]->Release();
	textures[stage] = tex;
	uboDirty = true;   // stage activation depends on whether a texture is bound
	return RG_OK;
}
HRESULT DeviceVk::GetTexture(DWORD stage, RGTexture** tex)
{
	if (stage >= kMaxStages) { *tex = nullptr; return RGERR_INVALIDCALL; }
	*tex = textures[stage];
	if (*tex) (*tex)->AddRef();
	return RG_OK;
}

HRESULT DeviceVk::SetFVF(DWORD fvf)
{
	fvf_ = fvf;
	if (decl_) { decl_->Release(); decl_ = nullptr; }
	if (fvf == 0) { curLayoutId = UINT32_MAX; return RG_OK; }
	auto it = fvfLayouts.find(fvf);
	if (it == fvfLayouts.end())
	{
		VertexLayout l;
		BuildFVFLayout(fvf, l);
		uint32_t id = InternLayout(std::move(l));
		it = fvfLayouts.emplace(fvf, id).first;
	}
	curLayoutId = it->second;
	uboDirty = true;
	return RG_OK;
}

HRESULT DeviceVk::SetVertexDeclaration(RGVertexDeclaration* d)
{
	if (d) d->AddRef();
	if (decl_) decl_->Release();
	decl_ = d;
	fvf_ = 0;
	curLayoutId = d ? static_cast<VertexDeclarationVk*>(d)->layoutId : UINT32_MAX;
	uboDirty = true;
	return RG_OK;
}
HRESULT DeviceVk::GetVertexDeclaration(RGVertexDeclaration** d)
{
	*d = decl_;
	if (decl_) decl_->AddRef();
	return RG_OK;
}

HRESULT DeviceVk::SetStreamSource(UINT stream, RGVertexBuffer* vb, UINT offset, UINT stride)
{
	if (stream >= kMaxStreams) return RGERR_INVALIDCALL;
	if (vb) vb->AddRef();
	if (streams[stream].vb) streams[stream].vb->Release();
	streams[stream] = { vb, offset, stride };
	return RG_OK;
}
HRESULT DeviceVk::GetStreamSource(UINT stream, RGVertexBuffer** vb, UINT* offset, UINT* stride)
{
	if (stream >= kMaxStreams) return RGERR_INVALIDCALL;
	*vb = streams[stream].vb;
	if (*vb) (*vb)->AddRef();
	if (offset) *offset = streams[stream].offset;
	if (stride) *stride = streams[stream].stride;
	return RG_OK;
}
HRESULT DeviceVk::SetIndices(RGIndexBuffer* ib)
{
	if (ib) ib->AddRef();
	if (indices_) indices_->Release();
	indices_ = ib;
	return RG_OK;
}
HRESULT DeviceVk::GetIndices(RGIndexBuffer** ib)
{
	*ib = indices_;
	if (indices_) indices_->AddRef();
	return RG_OK;
}

HRESULT DeviceVk::SetViewport(const RGViewport* vp)
{
	st.viewport = *vp;
	viewportDirty = true;
	uboDirty = true;
	return RG_OK;
}
HRESULT DeviceVk::GetViewport(RGViewport* vp) { *vp = st.viewport; return RG_OK; }
HRESULT DeviceVk::SetScissorRect(const RECT* r) { scissor = *r; scissorSet = true; viewportDirty = true; return RG_OK; }
HRESULT DeviceVk::SetClipPlane(DWORD index, const float* plane)
{
	if (index != 0) return RG_OK;
	memcpy(st.clipPlane, plane, sizeof(float) * 4);
	uboDirty = true;
	return RG_OK;
}

GpuImage* DeviceVk::CurrentColor()
{
	if (!rt0) return scImages.empty() ? nullptr : &scImages[imageIndex];
	return static_cast<SurfaceVk*>(rt0)->Image();
}
GpuImage* DeviceVk::CurrentDepth()
{
	if (depthSurface) return static_cast<SurfaceVk*>(depthSurface)->Image();
	return autoDepthEnabled && autoDepth.Valid() ? &autoDepth : nullptr;
}
void DeviceVk::GetTargetSize(uint32_t& w, uint32_t& h)
{
	if (!rt0) { w = bbW; h = bbH; return; }
	auto* s = static_cast<SurfaceVk*>(rt0);
	w = s->w;
	h = s->h;
}

HRESULT DeviceVk::SetRenderTarget(DWORD index, RGSurface* rt)
{
	if (index != 0) return rt ? RGERR_INVALIDCALL : RG_OK;
	if (rt == static_cast<RGSurface*>(backBufferSurface)) rt = nullptr;
	if (rt == rt0) return RG_OK;
	EndRenderPass();
	if (rt) rt->AddRef();
	if (rt0) rt0->Release();
	rt0 = rt;
	uint32_t w, h;
	GetTargetSize(w, h);
	st.viewport = RGViewport{ 0, 0, w, h, 0.f, 1.f };
	scissorSet = false;
	viewportDirty = true;
	uboDirty = true;
	return RG_OK;
}
HRESULT DeviceVk::GetRenderTarget(DWORD index, RGSurface** rt)
{
	if (index != 0) { *rt = nullptr; return RGERR_INVALIDCALL; }
	*rt = rt0 ? rt0 : static_cast<RGSurface*>(backBufferSurface);
	(*rt)->AddRef();
	return RG_OK;
}
HRESULT DeviceVk::SetDepthStencilSurface(RGSurface* ds)
{
	if (ds && static_cast<SurfaceVk*>(ds)->isAutoDepth) ds = nullptr;
	if (ds == depthSurface) return RG_OK;
	EndRenderPass();
	if (ds) ds->AddRef();
	if (depthSurface) depthSurface->Release();
	depthSurface = ds;
	return RG_OK;
}
HRESULT DeviceVk::GetDepthStencilSurface(RGSurface** ds)
{
	if (depthSurface) { *ds = depthSurface; (*ds)->AddRef(); return RG_OK; }
	if (!autoDepthEnabled) { *ds = nullptr; return RGERR_NOTAVAILABLE; }
	if (!autoDepthSurface)
	{
		autoDepthSurface = new SurfaceVk(this, SurfaceVk::Kind::DepthStencil);
		autoDepthSurface->isAutoDepth = true;
		autoDepthSurface->fmt = autoDepthFormat;
	}
	autoDepthSurface->w = bbW;
	autoDepthSurface->h = bbH;
	autoDepthSurface->AddRef();
	*ds = autoDepthSurface;
	return RG_OK;
}
HRESULT DeviceVk::GetBackBuffer(UINT, UINT, int, RGSurface** out)
{
	backBufferSurface->AddRef();
	*out = backBufferSurface;
	return RG_OK;
}

// ---------------------------------------------------------------------------------------
// Vertex layouts
// ---------------------------------------------------------------------------------------

static VkFormat TexCoordFormat(int sizeCode)
{
	switch (sizeCode)
	{
	case 1: return VK_FORMAT_R32G32B32_SFLOAT;
	case 2: return VK_FORMAT_R32G32B32A32_SFLOAT;
	case 3: return VK_FORMAT_R32_SFLOAT;
	default: return VK_FORMAT_R32G32_SFLOAT;
	}
}
static uint32_t TexCoordBytes(int sizeCode)
{
	switch (sizeCode) { case 1: return 12; case 2: return 16; case 3: return 4; default: return 8; }
}
static VkFormat FloatFormat(int n)
{
	switch (n) { case 1: return VK_FORMAT_R32_SFLOAT; case 2: return VK_FORMAT_R32G32_SFLOAT; case 3: return VK_FORMAT_R32G32B32_SFLOAT; default: return VK_FORMAT_R32G32B32A32_SFLOAT; }
}

void DeviceVk::BuildFVFLayout(DWORD fvf, VertexLayout& l)
{
	uint32_t off = 0;
	auto add = [&](uint32_t loc, VkFormat f, uint32_t size) {
		l.attrs.push_back({ loc, 0, f, off });
		l.presentMask |= 1u << loc;
		off += size;
	};
	DWORD pos = fvf & RGFVF_POSITION_MASK;
	uint32_t weights = 0;
	switch (pos)
	{
	case RGFVF_XYZ: add(0, VK_FORMAT_R32G32B32_SFLOAT, 12); break;
	case RGFVF_XYZRHW: add(0, VK_FORMAT_R32G32B32A32_SFLOAT, 16); l.rhw = true; break;
	case RGFVF_XYZW: add(0, VK_FORMAT_R32G32B32A32_SFLOAT, 16); break;
	case RGFVF_XYZB1: case RGFVF_XYZB2: case RGFVF_XYZB3: case RGFVF_XYZB4: case RGFVF_XYZB5:
		weights = (pos - RGFVF_XYZB1) / 2 + 1;
		add(0, VK_FORMAT_R32G32B32_SFLOAT, 12);
		break;
	default: break;
	}
	if (weights)
	{
		uint32_t floats = weights;
		bool lastIsIndices = (fvf & (RGFVF_LASTBETA_UBYTE4 | RGFVF_LASTBETA_COLOR)) != 0;
		if (lastIsIndices) floats -= 1;
		if (floats > 4) floats = 4;
		if (floats) add(1, FloatFormat((int)floats), floats * 4);
		l.blendWeights = floats;
		if (lastIsIndices) off += 4;
	}
	if (fvf & RGFVF_NORMAL) add(2, VK_FORMAT_R32G32B32_SFLOAT, 12);
	if (fvf & RGFVF_PSIZE) off += 4;
	if (fvf & RGFVF_DIFFUSE) add(3, VK_FORMAT_B8G8R8A8_UNORM, 4);
	if (fvf & RGFVF_SPECULAR) add(4, VK_FORMAT_B8G8R8A8_UNORM, 4);
	uint32_t texCount = (fvf & RGFVF_TEXCOUNT_MASK) >> RGFVF_TEXCOUNT_SHIFT;
	for (uint32_t i = 0; i < texCount; ++i)
	{
		int code = (fvf >> (16 + i * 2)) & 3;
		if (i < 4) add(5 + i, TexCoordFormat(code), TexCoordBytes(code));
		else off += TexCoordBytes(code);
	}
	l.fvfSize = off;
}

void DeviceVk::BuildDeclLayout(const std::vector<RGVertexElement>& elems, VertexLayout& l)
{
	for (const auto& e : elems)
	{
		if (e.Stream >= kMaxStreams) continue;
		VkFormat f = VK_FORMAT_UNDEFINED;
		uint32_t floats = 0;
		switch (e.Type)
		{
		case RGDECLTYPE_FLOAT1: f = VK_FORMAT_R32_SFLOAT; floats = 1; break;
		case RGDECLTYPE_FLOAT2: f = VK_FORMAT_R32G32_SFLOAT; floats = 2; break;
		case RGDECLTYPE_FLOAT3: f = VK_FORMAT_R32G32B32_SFLOAT; floats = 3; break;
		case RGDECLTYPE_FLOAT4: f = VK_FORMAT_R32G32B32A32_SFLOAT; floats = 4; break;
		case RGDECLTYPE_COLOR: f = VK_FORMAT_B8G8R8A8_UNORM; break;
		case RGDECLTYPE_UBYTE4N: f = VK_FORMAT_R8G8B8A8_UNORM; break;
		case RGDECLTYPE_SHORT2N: f = VK_FORMAT_R16G16_SNORM; break;
		case RGDECLTYPE_SHORT4N: f = VK_FORMAT_R16G16B16A16_SNORM; break;
		default: break;
		}
		if (f == VK_FORMAT_UNDEFINED) continue;
		uint32_t loc = UINT32_MAX;
		switch (e.Usage)
		{
		case RGDECLUSAGE_POSITION: loc = 0; break;
		case RGDECLUSAGE_POSITIONT: loc = 0; l.rhw = true; break;
		case RGDECLUSAGE_BLENDWEIGHT: loc = 1; l.blendWeights = floats; break;
		case RGDECLUSAGE_NORMAL: loc = 2; break;
		case RGDECLUSAGE_COLOR: loc = e.UsageIndex == 0 ? 3 : (e.UsageIndex == 1 ? 4 : UINT32_MAX); break;
		case RGDECLUSAGE_TEXCOORD: loc = e.UsageIndex < 4 ? 5 + e.UsageIndex : UINT32_MAX; break;
		default: break;
		}
		if (loc == UINT32_MAX) continue;
		l.attrs.push_back({ loc, e.Stream, f, e.Offset });
		l.presentMask |= 1u << loc;
	}
}

uint32_t DeviceVk::InternLayout(VertexLayout&& l)
{
	for (auto& e : layouts)
	{
		if (e.presentMask != l.presentMask || e.rhw != l.rhw || e.blendWeights != l.blendWeights || e.attrs.size() != l.attrs.size()) continue;
		bool same = true;
		for (size_t i = 0; i < l.attrs.size() && same; ++i)
			same = e.attrs[i].location == l.attrs[i].location && e.attrs[i].binding == l.attrs[i].binding &&
				e.attrs[i].format == l.attrs[i].format && e.attrs[i].offset == l.attrs[i].offset;
		if (same) { if (!e.fvfSize) e.fvfSize = l.fvfSize; return e.id; }
	}
	l.id = (uint32_t)layouts.size();
	layouts.push_back(std::move(l));
	return layouts.back().id;
}

// ---------------------------------------------------------------------------------------
// Render passes, framebuffers, samplers, pipelines
// ---------------------------------------------------------------------------------------

VkRenderPass DeviceVk::GetRenderPass(VkFormat color, VkFormat depth)
{
	uint64_t key = ((uint64_t)color << 32) | (uint64_t)depth;
	auto it = renderPasses.find(key);
	if (it != renderPasses.end()) return it->second;

	VkAttachmentDescription att[2]{};
	VkAttachmentReference cref{ 0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL };
	VkAttachmentReference dref{ 1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL };
	att[0].format = color;
	att[0].samples = VK_SAMPLE_COUNT_1_BIT;
	att[0].loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
	att[0].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
	att[0].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
	att[0].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
	att[0].initialLayout = att[0].finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
	att[1] = att[0];
	att[1].format = depth;
	att[1].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
	att[1].stencilStoreOp = VK_ATTACHMENT_STORE_OP_STORE;
	att[1].initialLayout = att[1].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

	VkSubpassDescription sub{};
	sub.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
	sub.colorAttachmentCount = 1;
	sub.pColorAttachments = &cref;
	sub.pDepthStencilAttachment = depth != VK_FORMAT_UNDEFINED ? &dref : nullptr;

	VkSubpassDependency deps[2]{};
	deps[0].srcSubpass = VK_SUBPASS_EXTERNAL;
	deps[0].dstSubpass = 0;
	deps[0].srcStageMask = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
	deps[0].srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT;
	deps[0].dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
	deps[0].dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT |
		VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
	deps[1].srcSubpass = 0;
	deps[1].dstSubpass = VK_SUBPASS_EXTERNAL;
	deps[1].srcStageMask = deps[0].dstStageMask;
	deps[1].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
	deps[1].dstStageMask = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
	deps[1].dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;

	VkRenderPassCreateInfo ci{ VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO };
	ci.attachmentCount = depth != VK_FORMAT_UNDEFINED ? 2 : 1;
	ci.pAttachments = att;
	ci.subpassCount = 1;
	ci.pSubpasses = &sub;
	ci.dependencyCount = 2;
	ci.pDependencies = deps;
	VkRenderPass rp = VK_NULL_HANDLE;
	RGVK_CHECK(vkCreateRenderPass(device, &ci, nullptr, &rp));
	renderPasses[key] = rp;
	return rp;
}

VkFramebuffer DeviceVk::GetFramebuffer(VkRenderPass rp, GpuImage* color, GpuImage* depth, uint32_t w, uint32_t h)
{
	FbKey key{ rp, color->view, depth ? depth->view : VK_NULL_HANDLE, w, h };
	auto it = framebuffers.find(key);
	if (it != framebuffers.end()) return it->second;
	VkImageView views[2] = { color->view, depth ? depth->view : VK_NULL_HANDLE };
	VkFramebufferCreateInfo fi{ VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO };
	fi.renderPass = rp;
	fi.attachmentCount = depth ? 2 : 1;
	fi.pAttachments = views;
	fi.width = w;
	fi.height = h;
	fi.layers = 1;
	VkFramebuffer fb = VK_NULL_HANDLE;
	RGVK_CHECK(vkCreateFramebuffer(device, &fi, nullptr, &fb));
	framebuffers[key] = fb;
	return fb;
}

VkSampler DeviceVk::GetSampler(const SamplerKey& k)
{
	for (auto& e : samplers) if (e.first == k) return e.second;
	auto addr = [](uint8_t a) {
		switch (a)
		{
		case RGTADDRESS_MIRROR: return VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT;
		case RGTADDRESS_CLAMP: return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
		case RGTADDRESS_BORDER: return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
		case RGTADDRESS_MIRRORONCE: return VK_SAMPLER_ADDRESS_MODE_MIRROR_CLAMP_TO_EDGE;
		default: return VK_SAMPLER_ADDRESS_MODE_REPEAT;
		}
	};
	VkSamplerCreateInfo si{ VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO };
	si.magFilter = k.magF == RGTEXF_POINT || k.magF == RGTEXF_NONE ? VK_FILTER_NEAREST : VK_FILTER_LINEAR;
	si.minFilter = k.minF == RGTEXF_POINT || k.minF == RGTEXF_NONE ? VK_FILTER_NEAREST : VK_FILTER_LINEAR;
	si.mipmapMode = k.mipF == RGTEXF_LINEAR || k.mipF == RGTEXF_ANISOTROPIC ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST;
	si.addressModeU = addr(k.u);
	si.addressModeV = addr(k.v);
	si.addressModeW = addr(k.w);
	si.mipLodBias = (float)k.lodBias / 1000.f;
	bool aniso = features.samplerAnisotropy && (k.minF == RGTEXF_ANISOTROPIC || k.magF == RGTEXF_ANISOTROPIC) && k.aniso > 1;
	si.anisotropyEnable = aniso ? VK_TRUE : VK_FALSE;
	si.maxAnisotropy = aniso ? std::min<float>((float)k.aniso, props.limits.maxSamplerAnisotropy) : 1.f;
	si.minLod = 0.f;
	si.maxLod = k.mipF == RGTEXF_NONE ? 0.25f : VK_LOD_CLAMP_NONE;
	si.borderColor = VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK;
	VkSampler s = VK_NULL_HANDLE;
	RGVK_CHECK(vkCreateSampler(device, &si, nullptr, &s));
	samplers.emplace_back(k, s);
	return s;
}

VkPipeline DeviceVk::GetPipeline(const PipelineKey& key)
{
	auto it = pipelines.find(key);
	if (it != pipelines.end()) return it->second;

	const VertexLayout& layout = layouts[key.layoutId];

	std::vector<VkVertexInputBindingDescription> bindings;
	for (uint32_t b = 0; b < kMaxStreams; ++b)
		bindings.push_back({ b, key.strides[b], VK_VERTEX_INPUT_RATE_VERTEX });
	bindings.push_back({ kDummyBinding, 0, VK_VERTEX_INPUT_RATE_VERTEX });

	std::vector<VkVertexInputAttributeDescription> attrs;
	for (auto& a : layout.attrs) attrs.push_back({ a.location, a.binding, a.format, a.offset });
	for (uint32_t loc = 0; loc < 9; ++loc)
		if (!(layout.presentMask & (1u << loc)))
			attrs.push_back({ loc, kDummyBinding, VK_FORMAT_R32G32B32A32_SFLOAT, 0 });

	VkPipelineVertexInputStateCreateInfo vi{ VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
	vi.vertexBindingDescriptionCount = (uint32_t)bindings.size();
	vi.pVertexBindingDescriptions = bindings.data();
	vi.vertexAttributeDescriptionCount = (uint32_t)attrs.size();
	vi.pVertexAttributeDescriptions = attrs.data();

	VkPipelineInputAssemblyStateCreateInfo ia{ VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO };
	ia.topology = (VkPrimitiveTopology)key.topology;
	// Metal always restarts strips on the max index value and MoltenVK refuses pipelines that disable it
	// (VK_ERROR_FEATURE_NOT_PRESENT), so enable it for strip topologies. D3D9 content never uses 0xFFFF/0xFFFFFFFF as an index.
	ia.primitiveRestartEnable = (ia.topology == VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP || ia.topology == VK_PRIMITIVE_TOPOLOGY_LINE_STRIP) ? VK_TRUE : VK_FALSE;

	VkPipelineViewportStateCreateInfo vp{ VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO };
	vp.viewportCount = 1;
	vp.scissorCount = 1;

	VkPipelineRasterizationStateCreateInfo rs{ VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO };
	rs.polygonMode = key.fill == RGFILL_WIREFRAME && features.fillModeNonSolid ? VK_POLYGON_MODE_LINE :
		(key.fill == RGFILL_POINT && features.fillModeNonSolid ? VK_POLYGON_MODE_POINT : VK_POLYGON_MODE_FILL);
	rs.cullMode = key.cull == RGCULL_CW ? VK_CULL_MODE_FRONT_BIT : (key.cull == RGCULL_CCW ? VK_CULL_MODE_BACK_BIT : VK_CULL_MODE_NONE);
	// With the flipped (negative height) viewport the framebuffer winding matches the original API's screen winding,
	// where clockwise is the front face.
	rs.frontFace = VK_FRONT_FACE_CLOCKWISE;
	rs.lineWidth = 1.f;

	VkPipelineMultisampleStateCreateInfo ms{ VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO };
	ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

	VkPipelineDepthStencilStateCreateInfo ds{ VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO };
	ds.depthTestEnable = key.depthTest;
	ds.depthWriteEnable = key.depthWrite;
	ds.depthCompareOp = MapCmp(key.depthFunc);
	ds.stencilTestEnable = key.stencilEnable;
	ds.front.failOp = MapStencilOp(key.stencilFail);
	ds.front.depthFailOp = MapStencilOp(key.stencilZFail);
	ds.front.passOp = MapStencilOp(key.stencilPass);
	ds.front.compareOp = MapCmp(key.stencilFunc);
	ds.front.compareMask = key.stencilReadMask;
	ds.front.writeMask = key.stencilWriteMask;
	ds.back = ds.front;

	VkPipelineColorBlendAttachmentState cb{};
	cb.blendEnable = key.blendEnable;
	cb.srcColorBlendFactor = cb.srcAlphaBlendFactor = MapBlend(key.srcBlend);
	cb.dstColorBlendFactor = cb.dstAlphaBlendFactor = MapBlend(key.dstBlend);
	if (key.srcBlend == RGBLEND_BOTHSRCALPHA) { cb.srcColorBlendFactor = cb.srcAlphaBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA; cb.dstColorBlendFactor = cb.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA; }
	if (key.srcBlend == RGBLEND_BOTHINVSRCALPHA) { cb.srcColorBlendFactor = cb.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA; cb.dstColorBlendFactor = cb.dstAlphaBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA; }
	cb.colorBlendOp = cb.alphaBlendOp = MapBlendOp(key.blendOp);
	cb.colorWriteMask = (key.colorMask & 1 ? VK_COLOR_COMPONENT_R_BIT : 0) | (key.colorMask & 2 ? VK_COLOR_COMPONENT_G_BIT : 0) |
		(key.colorMask & 4 ? VK_COLOR_COMPONENT_B_BIT : 0) | (key.colorMask & 8 ? VK_COLOR_COMPONENT_A_BIT : 0);
	VkPipelineColorBlendStateCreateInfo bl{ VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO };
	bl.attachmentCount = 1;
	bl.pAttachments = &cb;

	VkDynamicState dyn[] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR, VK_DYNAMIC_STATE_STENCIL_REFERENCE };
	VkPipelineDynamicStateCreateInfo dy{ VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO };
	dy.dynamicStateCount = 3;
	dy.pDynamicStates = dyn;

	VkPipelineShaderStageCreateInfo stages[2]{};
	stages[0] = { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_VERTEX_BIT, vs, "main", nullptr };
	stages[1] = { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_FRAGMENT_BIT, fs, "main", nullptr };

	VkGraphicsPipelineCreateInfo pi{ VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO };
	pi.stageCount = 2;
	pi.pStages = stages;
	pi.pVertexInputState = &vi;
	pi.pInputAssemblyState = &ia;
	pi.pViewportState = &vp;
	pi.pRasterizationState = &rs;
	pi.pMultisampleState = &ms;
	pi.pDepthStencilState = &ds;
	pi.pColorBlendState = &bl;
	pi.pDynamicState = &dy;
	pi.layout = pipeLayout;
	pi.renderPass = key.rp;
	VkPipeline p = VK_NULL_HANDLE;
	RGVK_CHECK(vkCreateGraphicsPipelines(device, pipeCache, 1, &pi, nullptr, &p));
	pipelines[key] = p;
	return p;
}

// ---------------------------------------------------------------------------------------
// Uniforms
// ---------------------------------------------------------------------------------------

void DeviceVk::FillUniforms(FFUniforms& u)
{
	memset(&u, 0, sizeof(u));
	const VertexLayout& lay = layouts[curLayoutId];

	RGMatrix wv, wvp;
	MatMul(st.world[0], st.view, wv);
	MatMul(wv, st.proj, wvp);
	memcpy(u.wvp, &wvp, 64);
	memcpy(u.wv, &wv, 64);
	memcpy(u.view, &st.view, 64);
	memcpy(u.proj, &st.proj, 64);
	for (int i = 0; i < 4; ++i) { memcpy(u.world[i], &st.world[i], 64); memcpy(u.texMat[i], &st.tex[i], 64); }

	// Pre-transformed (RHW) vertices are in absolute render-target coordinates; the viewport only clips them (see the draw path).
	u.viewport[0] = (float)std::max(1u, lay.rhw && passExtent.width ? passExtent.width : (unsigned)st.viewport.Width);
	u.viewport[1] = (float)std::max(1u, lay.rhw && passExtent.height ? passExtent.height : (unsigned)st.viewport.Height);
	u.viewport[2] = 1.f / u.viewport[0];
	u.viewport[3] = 1.f / u.viewport[1];

	auto cv = [](const RGColorValue& c, float* o) { o[0] = c.r; o[1] = c.g; o[2] = c.b; o[3] = c.a; };
	cv(st.material.Diffuse, u.matDiffuse);
	cv(st.material.Ambient, u.matAmbient);
	cv(st.material.Specular, u.matSpecular);
	u.matSpecular[3] = st.material.Power;
	cv(st.material.Emissive, u.matEmissive);
	ColorToFloat4(st.rs[RGRS_AMBIENT], u.globalAmbient);
	ColorToFloat4(st.rs[RGRS_FOGCOLOR], u.fogColor);
	DWORD fogMode = st.rs[RGRS_FOGTABLEMODE] != RGFOG_NONE ? st.rs[RGRS_FOGTABLEMODE] : st.rs[RGRS_FOGVERTEXMODE];
	u.fogParams[0] = AsFloat(st.rs[RGRS_FOGSTART]);
	u.fogParams[1] = AsFloat(st.rs[RGRS_FOGEND]);
	u.fogParams[2] = AsFloat(st.rs[RGRS_FOGDENSITY]);
	u.fogParams[3] = (float)fogMode;
	ColorToFloat4(st.rs[RGRS_TEXTUREFACTOR], u.texFactor);
	memcpy(u.clipPlane, st.clipPlane, 16);
	u.pointParams[0] = AsFloat(st.rs[RGRS_POINTSIZE]);
	u.pointParams[1] = AsFloat(st.rs[RGRS_POINTSIZE_MIN]);
	u.pointParams[2] = AsFloat(st.rs[RGRS_POINTSIZE_MAX]);
	u.pointParams[3] = st.rs[RGRS_POINTSCALEENABLE] ? 1.f : 0.f;
	u.pointScale[0] = AsFloat(st.rs[RGRS_POINTSCALE_A]);
	u.pointScale[1] = AsFloat(st.rs[RGRS_POINTSCALE_B]);
	u.pointScale[2] = AsFloat(st.rs[RGRS_POINTSCALE_C]);

	// lights: pack the enabled ones
	int nl = 0;
	for (uint32_t i = 0; i < kMaxLights; ++i)
	{
		if (!st.lightEnabled[i] || !st.lightSet[i]) continue;
		const RGLight& L = st.lights[i];
		LightStateGpu& g = u.lights[nl++];
		g.type[0] = L.Type == RGLIGHT_POINT ? 1 : (L.Type == RGLIGHT_SPOT ? 2 : 3);
		cv(L.Diffuse, g.diffuse);
		cv(L.Specular, g.specular);
		cv(L.Ambient, g.ambient);
		g.position[0] = L.Position.x; g.position[1] = L.Position.y; g.position[2] = L.Position.z; g.position[3] = L.Range;
		g.direction[0] = L.Direction.x; g.direction[1] = L.Direction.y; g.direction[2] = L.Direction.z; g.direction[3] = L.Falloff;
		g.atten[0] = L.Attenuation0; g.atten[1] = L.Attenuation1; g.atten[2] = L.Attenuation2;
		g.atten[3] = std::cos(L.Theta * 0.5f);
		g.cone[0] = std::cos(L.Phi * 0.5f);
	}

	bool rhw = lay.rhw;
	u.f0[0] = rhw;
	u.f0[1] = st.rs[RGRS_LIGHTING] != 0 && !rhw;
	u.f0[2] = (lay.presentMask & (1u << 2)) != 0;
	u.f0[3] = (lay.presentMask & (1u << 3)) != 0;
	u.f1[0] = (lay.presentMask & (1u << 4)) != 0;
	u.f1[1] = st.rs[RGRS_COLORVERTEX] != 0;
	u.f1[2] = st.rs[RGRS_SPECULARENABLE] != 0;
	u.f1[3] = nl;
	u.f2[0] = st.rs[RGRS_DIFFUSEMATERIALSOURCE];
	u.f2[1] = st.rs[RGRS_AMBIENTMATERIALSOURCE];
	u.f2[2] = st.rs[RGRS_SPECULARMATERIALSOURCE];
	u.f2[3] = st.rs[RGRS_EMISSIVEMATERIALSOURCE];
	u.f3[0] = st.rs[RGRS_ALPHATESTENABLE] != 0;
	u.f3[1] = st.rs[RGRS_ALPHAFUNC];
	u.f3[2] = (int32_t)(st.rs[RGRS_ALPHAREF] & 0xFF);
	u.f3[3] = st.rs[RGRS_FOGENABLE] != 0;
	u.f4[0] = (st.rs[RGRS_CLIPPLANEENABLE] & 1) != 0;
	u.f4[1] = st.rs[RGRS_NORMALIZENORMALS] != 0;
	u.f4[2] = st.rs[RGRS_POINTSPRITEENABLE] != 0;
	u.f4[3] = st.rs[RGRS_LOCALVIEWER] != 0;
	u.f5[0] = (int32_t)lay.blendWeights;
	u.f5[1] = st.rs[RGRS_VERTEXBLEND] != 0;
	u.f5[3] = st.rs[RGRS_SHADEMODE] == RGSHADE_FLAT;

	for (uint32_t s = 0; s < kMaxStages; ++s)
	{
		const DWORD* t = st.tss[s];
		StageStateGpu& g = u.stages[s];
		DWORD cop = t[RGTSS_COLOROP], aop = t[RGTSS_ALPHAOP];
		auto usesTex = [&](DWORD op, DWORD a1, DWORD a2, DWORD a0) {
			if (op == RGTOP_DISABLE) return false;
			if (op == RGTOP_BLENDTEXTUREALPHA || op == RGTOP_BLENDTEXTUREALPHAPM) return true;
			return ((a1 & 0xF) == RGTA_TEXTURE && op != RGTOP_SELECTARG2) || ((a2 & 0xF) == RGTA_TEXTURE && op != RGTOP_SELECTARG1) ||
				((a0 & 0xF) == RGTA_TEXTURE && (op == RGTOP_MULTIPLYADD || op == RGTOP_LERP));
		};
		bool needTex = usesTex(cop, t[RGTSS_COLORARG1], t[RGTSS_COLORARG2], t[RGTSS_COLORARG0]) ||
			usesTex(aop, t[RGTSS_ALPHAARG1], t[RGTSS_ALPHAARG2], t[RGTSS_ALPHAARG0]);
		if (needTex && !textures[s]) cop = RGTOP_DISABLE;   // a stage that needs a texture ends the cascade without one
		g.color[0] = (int32_t)cop; g.color[1] = t[RGTSS_COLORARG1]; g.color[2] = t[RGTSS_COLORARG2]; g.color[3] = t[RGTSS_COLORARG0];
		g.alpha[0] = (int32_t)aop; g.alpha[1] = t[RGTSS_ALPHAARG1]; g.alpha[2] = t[RGTSS_ALPHAARG2]; g.alpha[3] = t[RGTSS_ALPHAARG0];
		g.misc[0] = t[RGTSS_RESULTARG];
		g.misc[1] = std::min<DWORD>(t[RGTSS_TEXCOORDINDEX] & 0xFFFF, 3);
		g.misc[2] = (t[RGTSS_TEXCOORDINDEX] >> 16) & 3;
		g.misc[3] = (int32_t)t[RGTSS_TEXTURETRANSFORMFLAGS];
		ColorToFloat4(t[RGTSS_CONSTANT], g.constant);
	}
}

// ---------------------------------------------------------------------------------------
// Draw preparation
// ---------------------------------------------------------------------------------------

bool DeviceVk::BeginPass()
{
	GpuImage* c = CurrentColor();
	GpuImage* d = CurrentDepth();
	if (!c || !c->Valid()) return false;
	if (d && (!d->Valid() || d->w < c->w || d->h < c->h)) d = nullptr;
	VkCommandBuffer cmd = Cmd();
	Transition(cmd, *c, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
	if (d) Transition(cmd, *d, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
	curRP = GetRenderPass(c->format, d ? d->format : VK_FORMAT_UNDEFINED);
	VkFramebuffer fb = GetFramebuffer(curRP, c, d, c->w, c->h);
	VkRenderPassBeginInfo bi{ VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO };
	bi.renderPass = curRP;
	bi.framebuffer = fb;
	bi.renderArea = { { 0, 0 }, { c->w, c->h } };
	vkCmdBeginRenderPass(cmd, &bi, VK_SUBPASS_CONTENTS_INLINE);
	passOpen = true;
	passColor = c;
	passDepth = d;
	passExtent = { c->w, c->h };
	c->lastUse = serial;
	if (d) d->lastUse = serial;
	boundPipeline = VK_NULL_HANDLE;
	viewportDirty = true;
	lastStencilRef = 0xFFFFFFFFu;
	return true;
}

uint32_t DeviceVk::VertexCount(RGPRIMITIVETYPE t, UINT primCount)
{
	switch (t)
	{
	case RGPT_POINTLIST: return primCount;
	case RGPT_LINELIST: return primCount * 2;
	case RGPT_LINESTRIP: return primCount + 1;
	case RGPT_TRIANGLELIST: return primCount * 3;
	default: return primCount + 2;
	}
}

bool DeviceVk::BindTextures()
{
	Frame& f = CurFrame();
	VkImageView views[kMaxStages];
	VkSampler smp[kMaxStages];
	uint64_t key = 1469598103934665603ull;
	auto mix = [&](uint64_t v) { key ^= v; key *= 1099511628211ull; };
	for (uint32_t s = 0; s < kMaxStages; ++s)
	{
		GpuImage* img = &whiteTexture;
		if (textures[s])
		{
			auto* t = static_cast<TextureVk*>(textures[s]);
			if (t->img.Valid() && !(t == (rt0 ? static_cast<SurfaceVk*>(rt0)->texture : nullptr)))
				img = &t->img;
		}
		views[s] = img->view;
		SamplerKey sk{};
		const DWORD* sm = st.samp[s];
		sk.minF = (uint8_t)sm[RGSAMP_MINFILTER]; sk.magF = (uint8_t)sm[RGSAMP_MAGFILTER]; sk.mipF = (uint8_t)sm[RGSAMP_MIPFILTER];
		sk.u = (uint8_t)sm[RGSAMP_ADDRESSU]; sk.v = (uint8_t)sm[RGSAMP_ADDRESSV]; sk.w = (uint8_t)sm[RGSAMP_ADDRESSW];
		sk.lodBias = (int32_t)(AsFloat(sm[RGSAMP_MIPMAPLODBIAS]) * 1000.f);
		sk.aniso = (uint8_t)std::min<DWORD>(sm[RGSAMP_MAXANISOTROPY], 16);
		smp[s] = GetSampler(sk);
		mix((uint64_t)(uintptr_t)views[s]);
		mix((uint64_t)(uintptr_t)smp[s]);
	}
	VkDescriptorSet set = VK_NULL_HANDLE;
	auto it = f.texSets.find(key);
	if (it != f.texSets.end()) set = it->second;
	else
	{
		VkDescriptorSetAllocateInfo ai{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
		ai.descriptorPool = f.descPool;
		ai.descriptorSetCount = 1;
		ai.pSetLayouts = &texLayout;
		if (vkAllocateDescriptorSets(device, &ai, &set) != VK_SUCCESS) { Log("texture descriptor pool exhausted"); return false; }
		VkDescriptorImageInfo ii[kMaxStages];
		VkWriteDescriptorSet w[kMaxStages];
		for (uint32_t s = 0; s < kMaxStages; ++s)
		{
			ii[s] = { smp[s], views[s], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
			w[s] = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };
			w[s].dstSet = set;
			w[s].dstBinding = s;
			w[s].descriptorCount = 1;
			w[s].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
			w[s].pImageInfo = &ii[s];
		}
		vkUpdateDescriptorSets(device, kMaxStages, w, 0, nullptr);
		f.texSets[key] = set;
	}
	if (set != boundTexSet)
	{
		vkCmdBindDescriptorSets(Cmd(), VK_PIPELINE_BIND_POINT_GRAPHICS, pipeLayout, 1, 1, &set, 0, nullptr);
		boundTexSet = set;
	}
	return true;
}

bool DeviceVk::PrepareDraw(RGPRIMITIVETYPE type, bool indexed)
{
	(void)indexed;
	if (!EnsureFrame()) return false;
	if (curLayoutId == UINT32_MAX || curLayoutId >= layouts.size()) return false;

	// Texture uploads / layout changes happen outside of any render pass.
	for (uint32_t s = 0; s < kMaxStages; ++s)
	{
		if (!textures[s]) continue;
		auto* t = static_cast<TextureVk*>(textures[s]);
		if (!t->img.Valid()) continue;
		if (t->isRT)
		{
			if (t->img.layout != VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL)
			{
				EndRenderPass();
				Transition(Cmd(), t->img, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
			}
		}
		else t->Flush();
		t->img.lastUse = serial;
	}

	if (!passOpen && !BeginPass()) return false;

	const VertexLayout& lay = layouts[curLayoutId];

	PipelineKey key;
	memset(&key, 0, sizeof(key));
	key.rp = curRP;
	key.layoutId = curLayoutId;
	for (uint32_t b = 0; b < kMaxStreams; ++b)
	{
		UINT stride = upActive && b == 0 ? upStride : streams[b].stride;
		if (stride == 0 && b == 0 && lay.fvfSize) stride = lay.fvfSize;
		key.strides[b] = stride;
	}
	key.topology = (uint8_t)MapTopology(type);
	bool blend = st.rs[RGRS_ALPHABLENDENABLE] != 0;
	key.blendEnable = blend;
	key.srcBlend = (uint8_t)st.rs[RGRS_SRCBLEND];
	key.dstBlend = (uint8_t)st.rs[RGRS_DESTBLEND];
	key.blendOp = (uint8_t)st.rs[RGRS_BLENDOP];
	key.colorMask = (uint8_t)(st.rs[RGRS_COLORWRITEENABLE] & 0xF);
	bool hasDepth = passDepth != nullptr;
	key.depthTest = hasDepth && st.rs[RGRS_ZENABLE] != 0;
	key.depthWrite = key.depthTest && st.rs[RGRS_ZWRITEENABLE] != 0;
	key.depthFunc = (uint8_t)st.rs[RGRS_ZFUNC];
	key.cull = (uint8_t)st.rs[RGRS_CULLMODE];
	key.fill = (uint8_t)st.rs[RGRS_FILLMODE];
	bool stencil = hasDepth && st.rs[RGRS_STENCILENABLE] != 0 && (passDepth->aspect & VK_IMAGE_ASPECT_STENCIL_BIT);
	key.stencilEnable = stencil;
	if (stencil)
	{
		key.stencilFunc = (uint8_t)st.rs[RGRS_STENCILFUNC];
		key.stencilFail = (uint8_t)st.rs[RGRS_STENCILFAIL];
		key.stencilZFail = (uint8_t)st.rs[RGRS_STENCILZFAIL];
		key.stencilPass = (uint8_t)st.rs[RGRS_STENCILPASS];
		key.stencilReadMask = st.rs[RGRS_STENCILMASK];
		key.stencilWriteMask = st.rs[RGRS_STENCILWRITEMASK];
	}
	VkPipeline pipe = GetPipeline(key);
	if (pipe != boundPipeline)
	{
		vkCmdBindPipeline(Cmd(), VK_PIPELINE_BIND_POINT_GRAPHICS, pipe);
		boundPipeline = pipe;
	}

	if (lay.rhw != vpAbsolute)
	{
		vpAbsolute = lay.rhw;
		viewportDirty = true;
	}
	if (viewportDirty)
	{
		const RGViewport& v = st.viewport;
		VkRect2D sc{ { 0, 0 }, passExtent };
		if (vpAbsolute)
		{
			// D3D9 semantics for pre-transformed vertices: positions are absolute render-target pixels and the
			// viewport rectangle only clips. Map the whole target and clip to the viewport rectangle instead.
			VkViewport vp{ 0.f, (float)passExtent.height, (float)passExtent.width, -(float)passExtent.height, v.MinZ, v.MaxZ };
			vkCmdSetViewport(Cmd(), 0, 1, &vp);
			int32_t x0 = std::max<int32_t>((int32_t)v.X, 0), y0 = std::max<int32_t>((int32_t)v.Y, 0);
			int32_t x1 = std::min<int32_t>((int32_t)(v.X + v.Width), (int32_t)passExtent.width);
			int32_t y1 = std::min<int32_t>((int32_t)(v.Y + v.Height), (int32_t)passExtent.height);
			sc.offset = { x0, y0 };
			sc.extent = { (uint32_t)std::max<int32_t>(x1 - x0, 0), (uint32_t)std::max<int32_t>(y1 - y0, 0) };
			if (st.rs[RGRS_SCISSORTESTENABLE] && scissorSet)
			{
				int32_t sx0 = std::max<int32_t>(x0, scissor.left), sy0 = std::max<int32_t>(y0, scissor.top);
				int32_t sx1 = std::min<int32_t>(x1, scissor.right), sy1 = std::min<int32_t>(y1, scissor.bottom);
				sc.offset = { sx0, sy0 };
				sc.extent = { (uint32_t)std::max<int32_t>(sx1 - sx0, 0), (uint32_t)std::max<int32_t>(sy1 - sy0, 0) };
			}
		}
		else
		{
			VkViewport vp{ (float)v.X, (float)(v.Y + v.Height), (float)v.Width, -(float)v.Height, v.MinZ, v.MaxZ };
			vkCmdSetViewport(Cmd(), 0, 1, &vp);
			if (st.rs[RGRS_SCISSORTESTENABLE] && scissorSet)
			{
				sc.offset = { std::max<int32_t>(scissor.left, 0), std::max<int32_t>(scissor.top, 0) };
				sc.extent = { (uint32_t)std::max<int32_t>(scissor.right - scissor.left, 0), (uint32_t)std::max<int32_t>(scissor.bottom - scissor.top, 0) };
			}
		}
		vkCmdSetScissor(Cmd(), 0, 1, &sc);
		viewportDirty = false;
	}
	if (stencil && lastStencilRef != st.rs[RGRS_STENCILREF])
	{
		vkCmdSetStencilReference(Cmd(), VK_STENCIL_FACE_FRONT_AND_BACK, st.rs[RGRS_STENCILREF]);
		lastStencilRef = st.rs[RGRS_STENCILREF];
	}

	if (uboDirty || !uboChunk)
	{
		DeviceVk::Alloc a = FrameAlloc(sizeof(FFUniforms) > 2560 ? sizeof(FFUniforms) : 2560, 256);
		if (!a.ptr) return false;
		FillUniforms(*reinterpret_cast<FFUniforms*>(a.ptr));
		uboOffset = (uint32_t)a.offset;
		uboChunk = a.chunk;
		uboDirty = false;
		boundUboSet = VK_NULL_HANDLE;   // force a rebind with the new dynamic offset
	}
	VkDescriptorSet uboSet = UboSetForChunk(uboChunk);
	if (!uboSet) return false;
	if (boundUboSet != uboSet || uboOffsetBound != uboOffset)
	{
		vkCmdBindDescriptorSets(Cmd(), VK_PIPELINE_BIND_POINT_GRAPHICS, pipeLayout, 0, 1, &uboSet, 1, &uboOffset);
		boundUboSet = uboSet;
		uboOffsetBound = uboOffset;
	}
	return BindTextures();
}

HRESULT DeviceVk::DoDraw(RGPRIMITIVETYPE type, UINT primCount, bool indexed, INT baseVertex, UINT startVertex, UINT startIndex)
{
	if (primCount == 0) return RG_OK;
	if (!PrepareDraw(type, indexed)) return RG_OK;
	VkCommandBuffer cmd = Cmd();
	const VertexLayout& lay = layouts[curLayoutId];

	// vertex buffers
	VkBuffer vbs[kMaxStreams + 1];
	VkDeviceSize offs[kMaxStreams + 1];
	for (uint32_t b = 0; b < kMaxStreams; ++b)
	{
		vbs[b] = zeroBuffer.buffer;
		offs[b] = 0;
		bool used = false;
		for (auto& a : lay.attrs) if (a.binding == b) used = true;
		if (!used) continue;
		if (upActive && b == 0) { vbs[b] = upVB; offs[b] = upVBOff; continue; }
		auto* vb = static_cast<VertexBufferVk*>(streams[b].vb);
		if (!vb || !vb->buf.buffer) return RG_OK;
		vb->buf.lastUse = serial;
		vbs[b] = vb->buf.buffer;
		offs[b] = streams[b].offset;
	}
	vbs[kDummyBinding] = zeroBuffer.buffer;
	offs[kDummyBinding] = 0;
	if (memcmp(vbs, boundVB, sizeof(vbs)) != 0 || memcmp(offs, boundVBOff, sizeof(offs)) != 0)
	{
		vkCmdBindVertexBuffers(cmd, 0, kMaxStreams + 1, vbs, offs);
		memcpy(boundVB, vbs, sizeof(vbs));
		memcpy(boundVBOff, offs, sizeof(offs));
	}

	uint32_t vcount = VertexCount(type, primCount);

	if (type == RGPT_TRIANGLEFAN)
	{
		// Metal has no triangle fans: expand to a triangle list through a generated index buffer.
		std::vector<uint32_t> src;
		const uint8_t* srcPtr = nullptr;
		VkIndexType srcType = VK_INDEX_TYPE_UINT16;
		if (indexed)
		{
			if (upActive && upIndexed) { srcPtr = upIndexData; srcType = upIBType; }
			else
			{
				auto* ib = static_cast<IndexBufferVk*>(indices_);
				if (!ib) return RG_OK;
				srcPtr = (const uint8_t*)ib->buf.mapped;
				srcType = ib->fmt == RGFMT_INDEX32 ? VK_INDEX_TYPE_UINT32 : VK_INDEX_TYPE_UINT16;
			}
			size_t stride = srcType == VK_INDEX_TYPE_UINT32 ? 4 : 2;
			srcPtr += (size_t)startIndex * stride;
		}
		DeviceVk::Alloc a = FrameAlloc(sizeof(uint32_t) * 3 * primCount, 16);
		if (!a.ptr) return RG_OK;
		uint32_t* out = (uint32_t*)a.ptr;
		auto fetch = [&](uint32_t i) -> uint32_t {
			if (!indexed) return startVertex + i;
			return srcType == VK_INDEX_TYPE_UINT32 ? ((const uint32_t*)srcPtr)[i] : ((const uint16_t*)srcPtr)[i];
		};
		uint32_t first = fetch(0);
		for (uint32_t i = 0; i < primCount; ++i)
		{
			out[i * 3 + 0] = first;
			out[i * 3 + 1] = fetch(i + 1);
			out[i * 3 + 2] = fetch(i + 2);
		}
		vkCmdBindIndexBuffer(cmd, a.buffer, a.offset, VK_INDEX_TYPE_UINT32);
		boundIB = VK_NULL_HANDLE;
		vkCmdDrawIndexed(cmd, primCount * 3, 1, 0, indexed ? baseVertex : 0, 0);
		return RG_OK;
	}

	if (indexed)
	{
		VkBuffer ibuf;
		VkDeviceSize ioff;
		VkIndexType itype;
		if (upActive && upIndexed) { ibuf = upIB; ioff = upIBOff; itype = upIBType; }
		else
		{
			auto* ib = static_cast<IndexBufferVk*>(indices_);
			if (!ib || !ib->buf.buffer) return RG_OK;
			ib->buf.lastUse = serial;
			ibuf = ib->buf.buffer;
			ioff = 0;
			itype = ib->fmt == RGFMT_INDEX32 ? VK_INDEX_TYPE_UINT32 : VK_INDEX_TYPE_UINT16;
		}
		if (ibuf != boundIB || ioff != boundIBOff || itype != boundIBType)
		{
			vkCmdBindIndexBuffer(cmd, ibuf, ioff, itype);
			boundIB = ibuf;
			boundIBOff = ioff;
			boundIBType = itype;
		}
		vkCmdDrawIndexed(cmd, vcount, 1, startIndex, baseVertex, 0);
	}
	else
	{
		vkCmdDraw(cmd, vcount, 1, startVertex, 0);
	}
	return RG_OK;
}

HRESULT DeviceVk::DrawPrimitive(RGPRIMITIVETYPE type, UINT startVertex, UINT primCount)
{
	return DoDraw(type, primCount, false, 0, startVertex, 0);
}

HRESULT DeviceVk::DrawIndexedPrimitive(RGPRIMITIVETYPE type, INT baseVertex, UINT, UINT, UINT startIndex, UINT primCount)
{
	return DoDraw(type, primCount, true, baseVertex, 0, startIndex);
}

HRESULT DeviceVk::DrawPrimitiveUP(RGPRIMITIVETYPE type, UINT primCount, const void* data, UINT stride)
{
	if (!EnsureFrame()) return RG_OK;
	uint32_t vcount = VertexCount(type, primCount);
	DeviceVk::Alloc a = FrameAlloc((size_t)vcount * stride, 16);
	if (!a.ptr) return RG_OK;
	memcpy(a.ptr, data, (size_t)vcount * stride);
	upActive = true;
	upIndexed = false;
	upVB = a.buffer;
	upVBOff = a.offset;
	upStride = stride;
	HRESULT hr = DoDraw(type, primCount, false, 0, 0, 0);
	upActive = false;
	return hr;
}

HRESULT DeviceVk::DrawIndexedPrimitiveUP(RGPRIMITIVETYPE type, UINT minIndex, UINT numVertices, UINT primCount,
	const void* indices, RGFORMAT indexFormat, const void* data, UINT stride)
{
	if (!EnsureFrame()) return RG_OK;
	uint32_t icount = VertexCount(type, primCount);
	size_t isize = indexFormat == RGFMT_INDEX32 ? 4 : 2;
	size_t vbytes = (size_t)(minIndex + numVertices) * stride;
	DeviceVk::Alloc v = FrameAlloc(vbytes, 16);
	DeviceVk::Alloc i = FrameAlloc(icount * isize, 16);
	if (!v.ptr || !i.ptr) return RG_OK;
	memcpy(v.ptr, data, vbytes);
	memcpy(i.ptr, indices, icount * isize);
	upActive = true;
	upIndexed = true;
	upVB = v.buffer; upVBOff = v.offset; upStride = stride;
	upIB = i.buffer; upIBOff = i.offset; upIBType = isize == 4 ? VK_INDEX_TYPE_UINT32 : VK_INDEX_TYPE_UINT16;
	upIndexData = (const uint8_t*)i.ptr;
	HRESULT hr = DoDraw(type, primCount, true, 0, 0, 0);
	upActive = false;
	upIndexed = false;
	return hr;
}

// ---------------------------------------------------------------------------------------
// Clear, copies, read-back
// ---------------------------------------------------------------------------------------

HRESULT DeviceVk::Clear(DWORD count, const RGRect* rects, DWORD flags, RGColor color, float z, DWORD stencil)
{
	if (!EnsureFrame()) return RG_OK;
	if (!passOpen && !BeginPass()) return RG_OK;
	VkClearAttachment ca[2];
	uint32_t n = 0;
	if (flags & RGCLEAR_TARGET)
	{
		ca[n] = {};
		ca[n].aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
		ca[n].colorAttachment = 0;
		float c[4];
		ColorToFloat4(color, c);
		memcpy(ca[n].clearValue.color.float32, c, sizeof(c));
		++n;
	}
	if (passDepth && (flags & (RGCLEAR_ZBUFFER | RGCLEAR_STENCIL)))
	{
		ca[n] = {};
		if (flags & RGCLEAR_ZBUFFER) ca[n].aspectMask |= VK_IMAGE_ASPECT_DEPTH_BIT;
		if ((flags & RGCLEAR_STENCIL) && (passDepth->aspect & VK_IMAGE_ASPECT_STENCIL_BIT)) ca[n].aspectMask |= VK_IMAGE_ASPECT_STENCIL_BIT;
		ca[n].clearValue.depthStencil = { z, stencil };
		if (ca[n].aspectMask) ++n;
	}
	if (n == 0) return RG_OK;

	std::vector<VkClearRect> cr;
	if (count == 0 || !rects)
	{
		const RGViewport& v = st.viewport;
		VkClearRect r{};
		r.rect.offset = { (int32_t)v.X, (int32_t)v.Y };
		r.rect.extent = { std::min<uint32_t>(v.Width, passExtent.width - std::min<uint32_t>(v.X, passExtent.width)),
			std::min<uint32_t>(v.Height, passExtent.height - std::min<uint32_t>(v.Y, passExtent.height)) };
		r.layerCount = 1;
		cr.push_back(r);
	}
	else
	{
		for (DWORD i = 0; i < count; ++i)
		{
			VkClearRect r{};
			int32_t x1 = std::clamp<int32_t>(rects[i].x1, 0, (int32_t)passExtent.width), x2 = std::clamp<int32_t>(rects[i].x2, 0, (int32_t)passExtent.width);
			int32_t y1 = std::clamp<int32_t>(rects[i].y1, 0, (int32_t)passExtent.height), y2 = std::clamp<int32_t>(rects[i].y2, 0, (int32_t)passExtent.height);
			if (x2 <= x1 || y2 <= y1) continue;
			r.rect.offset = { x1, y1 };
			r.rect.extent = { (uint32_t)(x2 - x1), (uint32_t)(y2 - y1) };
			r.layerCount = 1;
			cr.push_back(r);
		}
	}
	if (!cr.empty()) vkCmdClearAttachments(Cmd(), n, ca, (uint32_t)cr.size(), cr.data());
	return RG_OK;
}

HRESULT DeviceVk::StretchRect(RGSurface* src, const RECT* srcRect, RGSurface* dst, const RECT* dstRect, RGTEXTUREFILTERTYPE filter)
{
	auto* s = static_cast<SurfaceVk*>(src);
	auto* d = static_cast<SurfaceVk*>(dst);
	if (d->kind == SurfaceVk::Kind::Offscreen) return GetRenderTargetData(src, dst);
	GpuImage* si = s->Image();
	GpuImage* di = d->Image();
	if (!si || !di || !EnsureFrame()) return RGERR_INVALIDCALL;
	EndRenderPass();
	Transition(Cmd(), *si, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
	Transition(Cmd(), *di, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
	VkImageBlit b{};
	b.srcSubresource = b.dstSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
	b.srcOffsets[1] = { srcRect ? srcRect->right : (int32_t)si->w, srcRect ? srcRect->bottom : (int32_t)si->h, 1 };
	if (srcRect) b.srcOffsets[0] = { srcRect->left, srcRect->top, 0 };
	b.dstOffsets[1] = { dstRect ? dstRect->right : (int32_t)di->w, dstRect ? dstRect->bottom : (int32_t)di->h, 1 };
	if (dstRect) b.dstOffsets[0] = { dstRect->left, dstRect->top, 0 };
	vkCmdBlitImage(Cmd(), si->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, di->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &b,
		filter == RGTEXF_LINEAR ? VK_FILTER_LINEAR : VK_FILTER_NEAREST);
	si->lastUse = di->lastUse = serial;
	return RG_OK;
}

HRESULT DeviceVk::GetRenderTargetData(RGSurface* rt, RGSurface* dest)
{
	auto* s = static_cast<SurfaceVk*>(rt);
	auto* d = static_cast<SurfaceVk*>(dest);
	if (d->kind != SurfaceVk::Kind::Offscreen || !EnsureFrame()) return RGERR_INVALIDCALL;
	GpuImage* si = s->Image();
	if (!si) return RGERR_INVALIDCALL;
	EndRenderPass();
	Transition(Cmd(), *si, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);

	size_t bytes = (size_t)si->w * si->h * 4;
	VkBufferCreateInfo bi{ VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
	bi.size = bytes;
	bi.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
	VmaAllocationCreateInfo ai{};
	ai.usage = VMA_MEMORY_USAGE_AUTO;
	ai.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT;
	VkBuffer buf;
	VmaAllocation alloc;
	VmaAllocationInfo info{};
	if (vmaCreateBuffer(vma, &bi, &ai, &buf, &alloc, &info) != VK_SUCCESS) return RGERR_OUTOFVIDEOMEMORY;
	VkBufferImageCopy c{};
	c.imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
	c.imageExtent = { si->w, si->h, 1 };
	vkCmdCopyImageToBuffer(Cmd(), si->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buf, 1, &c);
	FlushAndWait();

	uint32_t w = std::min(si->w, d->w), h = std::min(si->h, d->h);
	uint32_t dpitch = LevelPitch(d->fmt, d->w);
	for (uint32_t y = 0; y < h; ++y)
		memcpy(d->memory.data() + (size_t)y * dpitch, (const uint8_t*)info.pMappedData + (size_t)y * si->w * 4, (size_t)w * 4);
	vmaDestroyBuffer(vma, buf, alloc);
	return RG_OK;
}

HRESULT DeviceVk::ColorFill(RGSurface* surf, const RECT*, RGColor color)
{
	auto* s = static_cast<SurfaceVk*>(surf);
	if (s->kind == SurfaceVk::Kind::Offscreen)
	{
		for (size_t i = 0; i + 3 < s->memory.size(); i += 4) memcpy(&s->memory[i], &color, 4);
		return RG_OK;
	}
	GpuImage* img = s->Image();
	if (!img || !EnsureFrame()) return RGERR_INVALIDCALL;
	EndRenderPass();
	Transition(Cmd(), *img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
	VkClearColorValue cv{};
	ColorToFloat4(color, cv.float32);
	VkImageSubresourceRange rng{ VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
	vkCmdClearColorImage(Cmd(), img->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &cv, 1, &rng);
	img->lastUse = serial;
	return RG_OK;
}

} // namespace rgvk
