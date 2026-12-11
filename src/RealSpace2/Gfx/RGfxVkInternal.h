// Internal declarations of the Vulkan implementation of RGfx.h. Not included by engine code.
#pragma once

#include "RGfx.h"
#include <vulkan/vulkan.h>
#include "vk_mem_alloc.h"
#include <unordered_map>
#include <array>
#include <cstring>
#include <functional>

struct SDL_Window;

namespace rgvk
{

constexpr uint32_t kFramesInFlight = 2;
constexpr uint32_t kMaxStages = 4;
constexpr uint32_t kMaxLights = 8;
constexpr uint32_t kMaxStreams = 4;
constexpr uint32_t kMaxRenderStates = 256;
constexpr uint32_t kDummyBinding = kMaxStreams;

void Log(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
#define RGVK_CHECK(expr) do { VkResult r_ = (expr); if (r_ != VK_SUCCESS) ::rgvk::Log("%s failed: %d (%s:%d)", #expr, (int)r_, __FILE__, __LINE__); } while (0)

class DeviceVk;

struct GpuImage
{
	VkImage image = VK_NULL_HANDLE;
	VmaAllocation alloc = nullptr;
	VkImageView view = VK_NULL_HANDLE;
	VkFormat format = VK_FORMAT_UNDEFINED;
	uint32_t w = 0, h = 0, levels = 1;
	VkImageLayout layout = VK_IMAGE_LAYOUT_UNDEFINED;
	VkImageAspectFlags aspect = VK_IMAGE_ASPECT_COLOR_BIT;
	bool owned = true;
	uint64_t lastUse = 0;     // submission serial of the most recent frame that used it

	bool Valid() const { return image != VK_NULL_HANDLE; }
};

struct FormatInfo
{
	VkFormat vk = VK_FORMAT_UNDEFINED;   // format of the GPU copy
	uint32_t bytesPerPixel = 4;          // size of the app-visible (shadow) pixel / block (for compressed)
	bool compressed = false;
	bool depth = false;
	bool convertTo8888 = false;          // shadow is converted to B8G8R8A8 at upload time
	VkComponentMapping swizzle{};
};
FormatInfo GetFormatInfo(RGFORMAT f, const VkPhysicalDeviceFeatures* features);
uint32_t LevelPitch(RGFORMAT f, uint32_t w);
uint32_t LevelSize(RGFORMAT f, uint32_t w, uint32_t h);

// ---- resources ----

class SurfaceVk;

class TextureVk final : public RGTexture
{
public:
	TextureVk(DeviceVk* dev, UINT w, UINT h, UINT levels, DWORD usage, RGFORMAT fmt, RGPOOL pool);
	~TextureVk() override;
	bool Init();
	DWORD GetLevelCount() override { return levels; }
	HRESULT GetLevelDesc(UINT level, RGSurfaceDesc* desc) override;
	HRESULT GetSurfaceLevel(UINT level, RGSurface** surface) override;
	HRESULT LockRect(UINT level, RGLockedRect* out, const RECT* rect, DWORD flags) override;
	HRESULT UnlockRect(UINT level) override;
	void GenerateMipSubLevels() override;

	// Makes sure the GPU copy is current. Records into the upload command buffer.
	void Flush();

	DeviceVk* dev;
	UINT w, h, levels;
	DWORD usage;
	RGFORMAT fmt;
	RGPOOL pool;
	FormatInfo info;
	GpuImage img;
	bool isRT = false;
	bool autoMips = false;
	bool needsUpload = false;
	std::vector<std::vector<uint8_t>> shadow;
	std::vector<uint8_t> dirtyLevel;
	std::vector<uint8_t> lockedLevel;
	uint64_t lastUse = 0;
};

class SurfaceVk final : public RGSurface
{
public:
	enum class Kind { TextureLevel, DepthStencil, Offscreen, BackBuffer };

	SurfaceVk(DeviceVk* dev, Kind k) : dev(dev), kind(k) {}
	~SurfaceVk() override;
	HRESULT GetDesc(RGSurfaceDesc* desc) override;
	HRESULT LockRect(RGLockedRect* out, const RECT* rect, DWORD flags) override;
	HRESULT UnlockRect() override;

	GpuImage* Image();   // the image that rendering into this surface targets

	DeviceVk* dev;
	Kind kind;
	TextureVk* texture = nullptr;   // owning reference for TextureLevel
	UINT level = 0;
	// DepthStencil
	GpuImage depth;
	RGFORMAT fmt = RGFMT_UNKNOWN;
	UINT w = 0, h = 0;
	// Offscreen (system memory)
	std::vector<uint8_t> memory;
	bool hasTarget = false;
	bool isAutoDepth = false;       // wraps the device's automatic depth buffer
};

class BufferVk
{
public:
	~BufferVk();
	BufferVk() = default;
	BufferVk(const BufferVk&) = delete;
	BufferVk& operator=(const BufferVk&) = delete;
	bool Create(DeviceVk* dev, size_t size, VkBufferUsageFlags usage);
	void Destroy();
	void Swap(BufferVk& o);
	DeviceVk* dev = nullptr;
	VkBuffer buffer = VK_NULL_HANDLE;
	VmaAllocation alloc = nullptr;
	void* mapped = nullptr;
	size_t size = 0;
	VkBufferUsageFlags usage = 0;
	uint64_t lastUse = 0;
};

class VertexBufferVk final : public RGVertexBuffer
{
public:
	VertexBufferVk(DeviceVk* dev, UINT length, DWORD usage, DWORD fvf, RGPOOL pool);
	HRESULT Lock(UINT offset, UINT size, void** data, DWORD flags) override;
	HRESULT Unlock() override { return RG_OK; }
	HRESULT GetDesc(RGVertexBufferDesc* d) override;
	DeviceVk* dev;
	UINT length;
	DWORD usage, fvf;
	RGPOOL pool;
	BufferVk buf;
};

class IndexBufferVk final : public RGIndexBuffer
{
public:
	IndexBufferVk(DeviceVk* dev, UINT length, DWORD usage, RGFORMAT fmt, RGPOOL pool);
	HRESULT Lock(UINT offset, UINT size, void** data, DWORD flags) override;
	HRESULT Unlock() override { return RG_OK; }
	HRESULT GetDesc(RGIndexBufferDesc* d) override;
	DeviceVk* dev;
	UINT length;
	DWORD usage;
	RGFORMAT fmt;
	RGPOOL pool;
	BufferVk buf;
};

// Vertex layout shared by pipelines. Attribute locations are fixed (see ff.vert).
struct VertexLayout
{
	struct Attr { uint32_t location; uint32_t binding; VkFormat format; uint32_t offset; };
	std::vector<Attr> attrs;        // only attributes actually present
	uint32_t presentMask = 0;       // bit per location
	bool rhw = false;
	uint32_t blendWeights = 0;
	uint32_t id = 0;                // interned id
	uint32_t fvfSize = 0;           // vertex size for FVF layouts
};

class VertexDeclarationVk final : public RGVertexDeclaration
{
public:
	std::vector<RGVertexElement> elements;
	uint32_t layoutId = 0;
};

class StateBlockVk;
class QueryVk;

struct StageStateCpu
{
	DWORD v[40];
};

struct RenderStateSet
{
	DWORD rs[kMaxRenderStates];
	DWORD tss[kMaxStages][40];
	DWORD samp[kMaxStages][16];
	RGMatrix world[4], view, proj, tex[kMaxStages];
	RGMaterial material;
	RGLight lights[kMaxLights];
	bool lightSet[kMaxLights];
	bool lightEnabled[kMaxLights];
	float clipPlane[4];
	RGViewport viewport;
};

struct FrameChunk
{
	BufferVk buf;
	size_t used = 0;
	VkDescriptorSet uboSet = VK_NULL_HANDLE;
};

struct Frame
{
	VkCommandBuffer cmd = VK_NULL_HANDLE;
	VkCommandBuffer uploadCmd = VK_NULL_HANDLE;
	VkCommandPool pool = VK_NULL_HANDLE;
	VkFence fence = VK_NULL_HANDLE;
	VkSemaphore imageAvail = VK_NULL_HANDLE;
	VkDescriptorPool descPool = VK_NULL_HANDLE;
	std::vector<FrameChunk*> chunks;
	size_t chunkIndex = 0;
	std::unordered_map<uint64_t, VkDescriptorSet> texSets;
	std::vector<std::function<void()>> retire;   // run once the frame's work is known complete
	uint64_t serial = 0;
	bool submitted = false;
};

struct SamplerKey
{
	uint8_t minF, magF, mipF, u, v, w;
	int32_t lodBias;
	uint8_t aniso;
	bool operator==(const SamplerKey& o) const { return std::memcmp(this, &o, sizeof(*this)) == 0; }
};

struct PipelineKey
{
	VkRenderPass rp;
	uint32_t layoutId;
	uint32_t strides[kMaxStreams];
	uint8_t topology;
	uint8_t blendEnable, srcBlend, dstBlend, blendOp;
	uint8_t colorMask;
	uint8_t depthTest, depthWrite, depthFunc;
	uint8_t cull, fill;
	uint8_t stencilEnable, stencilFunc, stencilFail, stencilZFail, stencilPass;
	uint8_t pad0;
	uint32_t stencilReadMask, stencilWriteMask;
	bool operator==(const PipelineKey& o) const { return std::memcmp(this, &o, sizeof(*this)) == 0; }
};
struct PipelineKeyHash
{
	size_t operator()(const PipelineKey& k) const
	{
		const uint8_t* p = reinterpret_cast<const uint8_t*>(&k);
		uint64_t h = 1469598103934665603ull;
		for (size_t i = 0; i < sizeof(k); ++i) { h ^= p[i]; h *= 1099511628211ull; }
		return (size_t)h;
	}
};

struct FFUniforms;   // defined in the .cpp (mirrors ff_common.glsl)

class DeviceVk final : public RGDevice
{
public:
	DeviceVk();
	~DeviceVk() override;
	bool Init(SDL_Window* window, RGPresentParameters* params, VkInstance instance, VkSurfaceKHR surface,
		VkPhysicalDevice phys);

	// RGDevice
	HRESULT CreateVertexBuffer(UINT length, DWORD usage, DWORD fvf, RGPOOL pool, RGVertexBuffer** out, HANDLE*) override;
	HRESULT CreateIndexBuffer(UINT length, DWORD usage, RGFORMAT fmt, RGPOOL pool, RGIndexBuffer** out, HANDLE*) override;
	HRESULT CreateTexture(UINT w, UINT h, UINT levels, DWORD usage, RGFORMAT fmt, RGPOOL pool, RGTexture** out, HANDLE*) override;
	HRESULT CreateDepthStencilSurface(UINT w, UINT h, RGFORMAT fmt, RGMULTISAMPLE_TYPE ms, DWORD msq, BOOL discard, RGSurface** out, HANDLE*) override;
	HRESULT CreateOffscreenPlainSurface(UINT w, UINT h, RGFORMAT fmt, RGPOOL pool, RGSurface** out, HANDLE*) override;
	HRESULT CreateVertexDeclaration(const RGVertexElement* elements, RGVertexDeclaration** out) override;
	HRESULT CreateVertexShader(const DWORD*, RGVertexShader** out) override { if (out) *out = nullptr; return RGERR_NOTAVAILABLE; }
	HRESULT CreatePixelShader(const DWORD*, RGPixelShader** out) override { if (out) *out = nullptr; return RGERR_NOTAVAILABLE; }
	HRESULT CreateStateBlock(RGSTATEBLOCKTYPE type, RGStateBlock** out) override;
	HRESULT CreateQuery(RGQUERYTYPE type, RGQuery** out) override;

	HRESULT SetRenderState(RGRENDERSTATETYPE state, DWORD value) override;
	HRESULT GetRenderState(RGRENDERSTATETYPE state, DWORD* value) override;
	HRESULT SetTextureStageState(DWORD stage, RGTEXTURESTAGESTATETYPE type, DWORD value) override;
	HRESULT GetTextureStageState(DWORD stage, RGTEXTURESTAGESTATETYPE type, DWORD* value) override;
	HRESULT SetSamplerState(DWORD sampler, RGSAMPLERSTATETYPE type, DWORD value) override;
	HRESULT GetSamplerState(DWORD sampler, RGSAMPLERSTATETYPE type, DWORD* value) override;
	HRESULT SetTransform(RGTRANSFORMSTATETYPE state, const RGMatrix* m) override;
	HRESULT GetTransform(RGTRANSFORMSTATETYPE state, RGMatrix* m) override;
	HRESULT SetMaterial(const RGMaterial* m) override;
	HRESULT GetMaterial(RGMaterial* m) override;
	HRESULT SetLight(DWORD index, const RGLight* l) override;
	HRESULT GetLight(DWORD index, RGLight* l) override;
	HRESULT LightEnable(DWORD index, BOOL enable) override;
	HRESULT GetLightEnable(DWORD index, BOOL* enable) override;
	HRESULT ValidateDevice(DWORD* numPasses) override;
	HRESULT SetTexture(DWORD stage, RGTexture* tex) override;
	HRESULT GetTexture(DWORD stage, RGTexture** tex) override;
	HRESULT SetFVF(DWORD fvf) override;
	HRESULT GetFVF(DWORD* fvf) override { *fvf = fvf_; return RG_OK; }
	HRESULT SetVertexDeclaration(RGVertexDeclaration* decl) override;
	HRESULT GetVertexDeclaration(RGVertexDeclaration** decl) override;
	HRESULT SetStreamSource(UINT stream, RGVertexBuffer* vb, UINT offset, UINT stride) override;
	HRESULT GetStreamSource(UINT stream, RGVertexBuffer** vb, UINT* offset, UINT* stride) override;
	HRESULT SetIndices(RGIndexBuffer* ib) override;
	HRESULT GetIndices(RGIndexBuffer** ib) override;
	HRESULT SetViewport(const RGViewport* vp) override;
	HRESULT GetViewport(RGViewport* vp) override;
	HRESULT SetScissorRect(const RECT* r) override;
	HRESULT SetClipPlane(DWORD index, const float* plane) override;
	HRESULT SetRenderTarget(DWORD index, RGSurface* rt) override;
	HRESULT GetRenderTarget(DWORD index, RGSurface** rt) override;
	HRESULT SetDepthStencilSurface(RGSurface* ds) override;
	HRESULT GetDepthStencilSurface(RGSurface** ds) override;
	HRESULT GetBackBuffer(UINT swapchain, UINT index, int type, RGSurface** out) override;
	HRESULT SetVertexShader(RGVertexShader*) override { return RG_OK; }
	HRESULT GetVertexShader(RGVertexShader** s) override { *s = nullptr; return RG_OK; }
	HRESULT SetPixelShader(RGPixelShader*) override { return RG_OK; }
	HRESULT GetPixelShader(RGPixelShader** s) override { *s = nullptr; return RG_OK; }
	HRESULT SetVertexShaderConstantF(UINT, const float*, UINT) override { return RG_OK; }
	HRESULT SetPixelShaderConstantF(UINT, const float*, UINT) override { return RG_OK; }

	HRESULT Clear(DWORD count, const RGRect* rects, DWORD flags, RGColor color, float z, DWORD stencil) override;
	HRESULT DrawPrimitive(RGPRIMITIVETYPE type, UINT startVertex, UINT primCount) override;
	HRESULT DrawIndexedPrimitive(RGPRIMITIVETYPE type, INT baseVertex, UINT minIndex, UINT numVertices, UINT startIndex, UINT primCount) override;
	HRESULT DrawPrimitiveUP(RGPRIMITIVETYPE type, UINT primCount, const void* data, UINT stride) override;
	HRESULT DrawIndexedPrimitiveUP(RGPRIMITIVETYPE type, UINT minIndex, UINT numVertices, UINT primCount,
		const void* indices, RGFORMAT indexFormat, const void* data, UINT stride) override;

	HRESULT BeginScene() override;
	HRESULT EndScene() override;
	HRESULT Present(const RECT*, const RECT*, void*, const void*) override;
	HRESULT TestCooperativeLevel() override;
	HRESULT Reset(RGPresentParameters* params) override;
	HRESULT GetDeviceCaps(RGCaps* caps) override;
	HRESULT GetDisplayMode(UINT swapchain, RGDisplayMode* mode) override;
	UINT GetAvailableTextureMem() override;
	void SetGammaRamp(UINT swapchain, DWORD flags, const uint16_t* ramp) override;
	void GetGammaRamp(UINT swapchain, uint16_t* ramp) override;
	HRESULT StretchRect(RGSurface* src, const RECT* srcRect, RGSurface* dst, const RECT* dstRect, RGTEXTUREFILTERTYPE filter) override;
	HRESULT GetRenderTargetData(RGSurface* rt, RGSurface* dest) override;
	HRESULT ColorFill(RGSurface* surf, const RECT* rect, RGColor color) override;
	void OnWindowResized(int, int) override { resizePending = true; }
	const char* GetBackendName() override { return backendName; }

	// ---- internals used by resources ----
	VkDevice device = VK_NULL_HANDLE;
	VkPhysicalDevice phys = VK_NULL_HANDLE;
	VkInstance instance = VK_NULL_HANDLE;
	VkSurfaceKHR surface = VK_NULL_HANDLE;
	VmaAllocator vma = nullptr;
	VkQueue queue = VK_NULL_HANDLE;
	uint32_t queueFamily = 0;
	VkPhysicalDeviceFeatures features{};
	VkPhysicalDeviceProperties props{};
	VkPhysicalDeviceMemoryProperties memProps{};
	SDL_Window* window = nullptr;
	char backendName[256] = {};

	Frame frames[kFramesInFlight];
	uint32_t frameIndex = 0;
	uint64_t serial = 1;               // serial of the frame being recorded
	uint64_t completedSerial = 0;      // highest serial known to have finished on the GPU
	bool frameOpen = false;
	bool frameValid = false;           // false if the swapchain image could not be acquired
	bool acquireWaited = false;        // the acquire semaphore has been waited on by a submission
	bool resizePending = false;
	bool vsync = true;

	Frame& CurFrame() { return frames[frameIndex]; }
	VkCommandBuffer Cmd() { return frames[frameIndex].cmd; }
	VkCommandBuffer UploadCmd() { return frames[frameIndex].uploadCmd; }
	bool EnsureFrame();
	void EndRenderPass();
	void Retire(std::function<void()> fn) { CurFrame().retire.push_back(std::move(fn)); }
	void DestroyImage(GpuImage& img);
	void DestroyBuffer(BufferVk& b);
	bool CreateImage(GpuImage& img, uint32_t w, uint32_t h, uint32_t levels, VkFormat fmt, VkImageUsageFlags usage,
		VkComponentMapping swizzle, bool depth);
	void Transition(VkCommandBuffer cmd, GpuImage& img, VkImageLayout newLayout);
	struct Alloc { void* ptr; VkBuffer buffer; VkDeviceSize offset; FrameChunk* chunk; };
	Alloc FrameAlloc(size_t size, size_t align);   // host-visible, valid for the current frame
	VkDescriptorSet UboSetForChunk(FrameChunk* chunk);
	void WaitIdle();
	void RunRetired(Frame& f);
	void RunAllRetired();
	void FlushAndWait();
	VkFormat DepthFormat() const { return depthFormat; }

	// state shared with resource classes
	VkFormat depthFormat = VK_FORMAT_D32_SFLOAT_S8_UINT;
	VkFormat colorFormat = VK_FORMAT_B8G8R8A8_UNORM;

private:
	friend class TextureVk;
	friend class SurfaceVk;
	bool CreateSwapchain(UINT w, UINT h, bool vsync);
	void DestroySwapchain();
	bool CreateDepthBuffer();
	bool InitFrames();
	bool InitPipelineObjects();
	void BeginFrameRecording();
	bool SubmitAndPresent();
	bool BeginPass();
	VkRenderPass GetRenderPass(VkFormat color, VkFormat depth);
	VkFramebuffer GetFramebuffer(VkRenderPass rp, GpuImage* color, GpuImage* depth, uint32_t w, uint32_t h);
	VkSampler GetSampler(const SamplerKey& k);
	VkPipeline GetPipeline(const PipelineKey& key);
	uint32_t InternLayout(VertexLayout&& l);
	void BuildFVFLayout(DWORD fvf, VertexLayout& out);
	void BuildDeclLayout(const std::vector<RGVertexElement>& elems, VertexLayout& out);
	void UpdateCurrentLayout();
	void FillUniforms(FFUniforms& u);
	bool PrepareDraw(RGPRIMITIVETYPE type, bool indexed);
	bool BindTextures();
	void MarkDirty() { uboDirty = true; }
	GpuImage* CurrentColor();
	GpuImage* CurrentDepth();
	void GetTargetSize(uint32_t& w, uint32_t& h);
	void DrawFanAsList(UINT primCount, UINT startVertex, bool indexed, INT baseVertex, UINT startIndex);
	HRESULT DoDraw(RGPRIMITIVETYPE type, UINT primCount, bool indexed, INT baseVertex, UINT startVertex, UINT startIndex);
	static uint32_t VertexCount(RGPRIMITIVETYPE t, UINT primCount);
	void ApplyDefaultState();

	friend class StateBlockVk;
	friend class QueryVk;

	// swapchain
	VkSwapchainKHR swapchain = VK_NULL_HANDLE;
	std::vector<GpuImage> scImages;
	std::vector<VkSemaphore> renderDone;
	uint32_t imageIndex = 0;
	VkExtent2D scExtent{};
	UINT bbW = 0, bbH = 0;
	GpuImage autoDepth;
	bool autoDepthEnabled = true;
	RGFORMAT autoDepthFormat = RGFMT_D24S8;

	// pipeline objects
	VkDescriptorSetLayout uboLayout = VK_NULL_HANDLE;
	VkDescriptorSetLayout texLayout = VK_NULL_HANDLE;
	VkPipelineLayout pipeLayout = VK_NULL_HANDLE;
	VkShaderModule vs = VK_NULL_HANDLE, fs = VK_NULL_HANDLE;
	VkDescriptorPool uboPool = VK_NULL_HANDLE;
	VkPipelineCache pipeCache = VK_NULL_HANDLE;
	std::unordered_map<uint64_t, VkRenderPass> renderPasses;
	std::unordered_map<PipelineKey, VkPipeline, PipelineKeyHash> pipelines;
	struct FbKey { VkRenderPass rp; VkImageView c, d; uint32_t w, h;
		bool operator==(const FbKey& o) const { return std::memcmp(this, &o, sizeof(*this)) == 0; } };
	struct FbKeyHash { size_t operator()(const FbKey& k) const {
		const uint8_t* p = reinterpret_cast<const uint8_t*>(&k); uint64_t h = 1469598103934665603ull;
		for (size_t i = 0; i < sizeof(k); ++i) { h ^= p[i]; h *= 1099511628211ull; } return (size_t)h; } };
	std::unordered_map<FbKey, VkFramebuffer, FbKeyHash> framebuffers;
	std::vector<std::pair<SamplerKey, VkSampler>> samplers;
	std::vector<VertexLayout> layouts;
	std::unordered_map<DWORD, uint32_t> fvfLayouts;
	SurfaceVk* autoDepthSurface = nullptr;
	DWORD lastStencilRef = 0xFFFFFFFFu;
	std::vector<VkVertexInputAttributeDescription> dummyAttrs;

public:
	void ForgetView(VkImageView v);   // drops framebuffers referencing a view that is being destroyed
	GpuImage whiteTexture;
	BufferVk zeroBuffer;

private:
	// device state
	RenderStateSet st{};
	bool uboDirty = true;
	DWORD fvf_ = 0;
	RGVertexDeclaration* decl_ = nullptr;
	uint32_t curLayoutId = 0;
	RGTexture* textures[kMaxStages] = {};
	struct Stream { RGVertexBuffer* vb = nullptr; UINT offset = 0, stride = 0; } streams[kMaxStreams];
	RGIndexBuffer* indices_ = nullptr;
	RECT scissor{ 0, 0, 0, 0 };
	bool scissorSet = false;
	RGSurface* rt0 = nullptr;       // null = back buffer
	RGSurface* depthSurface = nullptr;   // null = auto depth buffer
	SurfaceVk* backBufferSurface = nullptr;
	uint16_t gamma[3 * 256];

	// recording state
	bool passOpen = false;
	VkRenderPass curRP = VK_NULL_HANDLE;
	VkExtent2D passExtent{};
	GpuImage* passColor = nullptr;
	GpuImage* passDepth = nullptr;
	VkPipeline boundPipeline = VK_NULL_HANDLE;
	VkDescriptorSet boundTexSet = VK_NULL_HANDLE;
	VkDescriptorSet boundUboSet = VK_NULL_HANDLE;
	uint32_t uboOffset = 0;
	uint32_t uboOffsetBound = 0xFFFFFFFFu;
	const uint8_t* upIndexData = nullptr;
	FrameChunk* uboChunk = nullptr;
	bool viewportDirty = true;
	bool vpAbsolute = false;   // viewport currently set up for pre-transformed (absolute-pixel) vertices
	VkBuffer boundVB[kMaxStreams + 1] = {};
	VkDeviceSize boundVBOff[kMaxStreams + 1] = {};
	VkBuffer boundIB = VK_NULL_HANDLE;
	VkDeviceSize boundIBOff = 0;
	VkIndexType boundIBType = VK_INDEX_TYPE_UINT16;
	bool vbDirty = true;
	bool inScene = false;
	std::vector<GpuImage*> pendingBarrierImages;
	// temporary draw sources (for UP draws)
	VkBuffer upVB = VK_NULL_HANDLE; VkDeviceSize upVBOff = 0; UINT upStride = 0; bool upActive = false;
	VkBuffer upIB = VK_NULL_HANDLE; VkDeviceSize upIBOff = 0; VkIndexType upIBType = VK_INDEX_TYPE_UINT16; bool upIndexed = false;
};

} // namespace rgvk
