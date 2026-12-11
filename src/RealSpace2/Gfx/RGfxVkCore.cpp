// RGfx Vulkan backend: context, device creation, swapchain, frame management.
#define VMA_IMPLEMENTATION
#define VMA_STATIC_VULKAN_FUNCTIONS 1
#define VMA_DYNAMIC_VULKAN_FUNCTIONS 0
#include "RGfxVkInternal.h"
#include <SDL.h>
#include <SDL_vulkan.h>
#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <set>

namespace rgvk
{

void Log(const char* fmt, ...)
{
	char buf[1024];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(buf, sizeof(buf), fmt, ap);
	va_end(ap);
	fprintf(stderr, "[RGfx] %s\n", buf);
}

// ---------------------------------------------------------------------------------------
// Context (adapter queries, device creation)
// ---------------------------------------------------------------------------------------

class ContextVk final : public RGContext
{
public:
	explicit ContextVk(SDL_Window* w) : window(w) {}
	~ContextVk() override
	{
		if (surface) vkDestroySurfaceKHR(instance, surface, nullptr);
		if (instance) vkDestroyInstance(instance, nullptr);
	}

	bool Init()
	{
		unsigned extCount = 0;
		if (!SDL_Vulkan_GetInstanceExtensions(window, &extCount, nullptr))
		{
			Log("SDL_Vulkan_GetInstanceExtensions: %s", SDL_GetError());
			return false;
		}
		std::vector<const char*> exts(extCount);
		SDL_Vulkan_GetInstanceExtensions(window, &extCount, exts.data());

		uint32_t availCount = 0;
		vkEnumerateInstanceExtensionProperties(nullptr, &availCount, nullptr);
		std::vector<VkExtensionProperties> avail(availCount);
		vkEnumerateInstanceExtensionProperties(nullptr, &availCount, avail.data());
		auto has = [&](const char* n) {
			for (auto& e : avail) if (!strcmp(e.extensionName, n)) return true; return false; };

		VkInstanceCreateFlags flags = 0;
		if (has(VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME))
		{
			exts.push_back(VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME);
			flags |= VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR;
		}
		if (has(VK_KHR_GET_PHYSICAL_DEVICE_PROPERTIES_2_EXTENSION_NAME))
			exts.push_back(VK_KHR_GET_PHYSICAL_DEVICE_PROPERTIES_2_EXTENSION_NAME);

		VkApplicationInfo app{ VK_STRUCTURE_TYPE_APPLICATION_INFO };
		app.pApplicationName = "Gunz";
		app.pEngineName = "RealSpace2";
		app.apiVersion = VK_API_VERSION_1_1;

		std::vector<const char*> layers;
		if (SDL_getenv("RGFX_VALIDATION"))
		{
			uint32_t lc = 0;
			vkEnumerateInstanceLayerProperties(&lc, nullptr);
			std::vector<VkLayerProperties> lp(lc);
			vkEnumerateInstanceLayerProperties(&lc, lp.data());
			for (auto& l : lp) if (!strcmp(l.layerName, "VK_LAYER_KHRONOS_validation")) layers.push_back("VK_LAYER_KHRONOS_validation");
		}

		VkInstanceCreateInfo ci{ VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO };
		ci.flags = flags;
		ci.pApplicationInfo = &app;
		ci.enabledExtensionCount = (uint32_t)exts.size();
		ci.ppEnabledExtensionNames = exts.data();
		ci.enabledLayerCount = (uint32_t)layers.size();
		ci.ppEnabledLayerNames = layers.data();
		VkResult r = vkCreateInstance(&ci, nullptr, &instance);
		if (r != VK_SUCCESS) { Log("vkCreateInstance failed: %d", (int)r); return false; }

		if (!SDL_Vulkan_CreateSurface(window, instance, &surface))
		{
			Log("SDL_Vulkan_CreateSurface: %s", SDL_GetError());
			return false;
		}
		return PickPhysicalDevice();
	}

	bool PickPhysicalDevice()
	{
		uint32_t n = 0;
		vkEnumeratePhysicalDevices(instance, &n, nullptr);
		std::vector<VkPhysicalDevice> devs(n);
		vkEnumeratePhysicalDevices(instance, &n, devs.data());
		int bestScore = -1;
		for (auto d : devs)
		{
			uint32_t qn = 0;
			vkGetPhysicalDeviceQueueFamilyProperties(d, &qn, nullptr);
			std::vector<VkQueueFamilyProperties> qs(qn);
			vkGetPhysicalDeviceQueueFamilyProperties(d, &qn, qs.data());
			bool ok = false;
			for (uint32_t i = 0; i < qn; ++i)
			{
				VkBool32 present = VK_FALSE;
				vkGetPhysicalDeviceSurfaceSupportKHR(d, i, surface, &present);
				if ((qs[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) && present) { ok = true; break; }
			}
			if (!ok) continue;
			VkPhysicalDeviceProperties p;
			vkGetPhysicalDeviceProperties(d, &p);
			int score = p.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ? 3 :
				p.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ? 2 : 1;
			if (score > bestScore) { bestScore = score; phys = d; }
		}
		if (!phys) { Log("no suitable Vulkan device"); return false; }
		vkGetPhysicalDeviceProperties(phys, &props);
		vkGetPhysicalDeviceFeatures(phys, &features);
		return true;
	}

	UINT GetAdapterCount() override { return 1; }
	HRESULT GetAdapterIdentifier(UINT, DWORD, RGAdapterIdentifier* id) override
	{
		memset(id, 0, sizeof(*id));
		snprintf(id->Driver, sizeof(id->Driver), "Vulkan %u.%u.%u", VK_VERSION_MAJOR(props.apiVersion),
			VK_VERSION_MINOR(props.apiVersion), VK_VERSION_PATCH(props.apiVersion));
		snprintf(id->Description, sizeof(id->Description), "%s", props.deviceName);
		id->VendorId = props.vendorID;
		id->DeviceId = props.deviceID;
		id->DriverVersion = props.driverVersion;
		return RG_OK;
	}

	static bool IsModeFormat(RGFORMAT f)
	{
		return f == RGFMT_X8R8G8B8 || f == RGFMT_A8R8G8B8 || f == RGFMT_R5G6B5 || f == RGFMT_X1R5G5B5;
	}
	void CollectModes(RGFORMAT fmt)
	{
		modes.clear();
		if (!IsModeFormat(fmt)) return;
		int n = SDL_GetNumDisplayModes(0);
		for (int i = 0; i < n; ++i)
		{
			SDL_DisplayMode m;
			if (SDL_GetDisplayMode(0, i, &m) != 0) continue;
			bool is16 = SDL_BITSPERPIXEL(m.format) <= 16;
			if ((fmt == RGFMT_R5G6B5 || fmt == RGFMT_X1R5G5B5) != is16) continue;
			RGDisplayMode dm{ (UINT)m.w, (UINT)m.h, (UINT)m.refresh_rate, fmt };
			bool dup = false;
			for (auto& e : modes) if (e.Width == dm.Width && e.Height == dm.Height && e.RefreshRate == dm.RefreshRate) dup = true;
			if (!dup) modes.push_back(dm);
		}
	}
	UINT GetAdapterModeCount(UINT, RGFORMAT fmt) override { CollectModes(fmt); return (UINT)modes.size(); }
	HRESULT EnumAdapterModes(UINT, RGFORMAT fmt, UINT mode, RGDisplayMode* out) override
	{
		CollectModes(fmt);
		if (mode >= modes.size()) return RGERR_INVALIDCALL;
		*out = modes[mode];
		return RG_OK;
	}
	HRESULT GetAdapterDisplayMode(UINT, RGDisplayMode* out) override
	{
		SDL_DisplayMode m;
		if (SDL_GetDesktopDisplayMode(0, &m) != 0) return RGERR_INVALIDCALL;
		*out = RGDisplayMode{ (UINT)m.w, (UINT)m.h, (UINT)m.refresh_rate, RGFMT_X8R8G8B8 };
		return RG_OK;
	}
	HRESULT CheckDeviceFormat(UINT, RGDEVTYPE, RGFORMAT, DWORD usage, RGRESOURCETYPE, RGFORMAT f) override
	{
		FormatInfo fi = GetFormatInfo(f, &features);
		if (fi.vk == VK_FORMAT_UNDEFINED) return RGERR_NOTAVAILABLE;
		if (f == RGFMT_D24S8 || f == RGFMT_D24X8 || f == RGFMT_D16 || f == RGFMT_D32) fi.depth = true;
		VkFormat check = fi.vk;
		if (fi.depth)
		{
			if (f == RGFMT_D16) check = VK_FORMAT_D16_UNORM;
			else check = VK_FORMAT_D32_SFLOAT_S8_UINT;
		}
		VkFormatProperties fp;
		vkGetPhysicalDeviceFormatProperties(phys, check, &fp);
		VkFormatFeatureFlags need = VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT;
		if (usage & RGUSAGE_RENDERTARGET) need = VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT;
		if (usage & RGUSAGE_DEPTHSTENCIL) need = VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT;
		if (fi.depth && !(usage & RGUSAGE_DEPTHSTENCIL)) need = VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT;
		return (fp.optimalTilingFeatures & need) == need ? RG_OK : RGERR_NOTAVAILABLE;
	}
	HRESULT CheckDepthStencilMatch(UINT, RGDEVTYPE, RGFORMAT, RGFORMAT, RGFORMAT dsFmt) override
	{
		return (dsFmt == RGFMT_D24S8 || dsFmt == RGFMT_D16 || dsFmt == RGFMT_D24X8 || dsFmt == RGFMT_D32 || dsFmt == RGFMT_D24X4S4)
			? RG_OK : RGERR_NOTAVAILABLE;
	}
	HRESULT CheckDeviceMultiSampleType(UINT, RGDEVTYPE, RGFORMAT, BOOL, RGMULTISAMPLE_TYPE ms, DWORD* q) override
	{
		if (q) *q = 1;
		return ms == RGMULTISAMPLE_NONE ? RG_OK : RGERR_NOTAVAILABLE;
	}
	HRESULT GetDeviceCaps(UINT, RGDEVTYPE, RGCaps* caps) override
	{
		memset(caps, 0, sizeof(*caps));
		caps->DevCaps = RGDEVCAPS_HWTRANSFORMANDLIGHT;
		caps->MaxTextureWidth = caps->MaxTextureHeight = props.limits.maxImageDimension2D;
		caps->MaxSimultaneousTextures = kMaxStages;
		caps->MaxStreams = kMaxStreams;
		caps->MaxActiveLights = kMaxLights;
		caps->MaxUserClipPlanes = 1;
		caps->MaxAnisotropy = (DWORD)props.limits.maxSamplerAnisotropy;
		caps->VertexShaderVersion = 0;   // programmable shaders are not available in this backend
		caps->PixelShaderVersion = 0;
		caps->NumSimultaneousRTs = 1;
		caps->MaxPrimitiveCount = 0xFFFFF;
	caps->MaxPrimitiveCount = 0xFFFFF;
		caps->RasterCaps = RGPRASTERCAPS_WFOG;
		return RG_OK;
	}
	HRESULT CreateDevice(UINT, RGDEVTYPE, void* sdlWindow, DWORD, RGPresentParameters* params, RGDevice** out) override
	{
		auto* dev = new DeviceVk();
		if (!dev->Init(sdlWindow ? (SDL_Window*)sdlWindow : window, params, instance, surface, phys))
		{
			dev->Release();
			*out = nullptr;
			return RGERR_NOTAVAILABLE;
		}
		// the device owns the surface/instance lifetime from now on? no: the context keeps them.
		*out = dev;
		return RG_OK;
	}

	SDL_Window* window;
	VkInstance instance = VK_NULL_HANDLE;
	VkSurfaceKHR surface = VK_NULL_HANDLE;
	VkPhysicalDevice phys = VK_NULL_HANDLE;
	VkPhysicalDeviceProperties props{};
	VkPhysicalDeviceFeatures features{};
	std::vector<RGDisplayMode> modes;
};

} // namespace rgvk

RGContext* RGCreateContext(void* sdlWindow)
{
	auto* c = new rgvk::ContextVk((SDL_Window*)sdlWindow);
	if (!c->Init()) { c->Release(); return nullptr; }
	return c;
}

// ---------------------------------------------------------------------------------------
// Device
// ---------------------------------------------------------------------------------------

namespace rgvk
{

#include "ff_vert_spv.inc"
#include "ff_frag_spv.inc"

DeviceVk::DeviceVk()
{
	memset(gamma, 0, sizeof(gamma));
	for (int i = 0; i < 256; ++i)
		gamma[i] = gamma[256 + i] = gamma[512 + i] = (uint16_t)(i * 257);
}

DeviceVk::~DeviceVk()
{
	if (device)
	{
		WaitIdle();
		RunAllRetired();
		if (backBufferSurface) backBufferSurface->Release();
		for (auto* r : { (RGResource*)rt0, (RGResource*)depthSurface, (RGResource*)indices_, (RGResource*)decl_ })
			if (r) r->Release();
		for (auto*& t : textures) if (t) t->Release();
		for (auto& s : streams) if (s.vb) s.vb->Release();
		DestroyImage(whiteTexture);
		zeroBuffer.Destroy();
		DestroyImage(autoDepth);
		DestroySwapchain();
		RunAllRetired();
		for (auto& f : frames)
		{
			for (auto* c : f.chunks) { c->buf.Destroy(); delete c; }
			if (f.descPool) vkDestroyDescriptorPool(device, f.descPool, nullptr);
			if (f.pool) vkDestroyCommandPool(device, f.pool, nullptr);
			if (f.fence) vkDestroyFence(device, f.fence, nullptr);
			if (f.imageAvail) vkDestroySemaphore(device, f.imageAvail, nullptr);
		}
		for (auto& kv : pipelines) vkDestroyPipeline(device, kv.second, nullptr);
		for (auto& kv : framebuffers) vkDestroyFramebuffer(device, kv.second, nullptr);
		framebuffers.clear();
		for (auto& kv : renderPasses) vkDestroyRenderPass(device, kv.second, nullptr);
		for (auto& kv : samplers) vkDestroySampler(device, kv.second, nullptr);
		if (pipeCache) vkDestroyPipelineCache(device, pipeCache, nullptr);
		if (uboPool) vkDestroyDescriptorPool(device, uboPool, nullptr);
		if (pipeLayout) vkDestroyPipelineLayout(device, pipeLayout, nullptr);
		if (uboLayout) vkDestroyDescriptorSetLayout(device, uboLayout, nullptr);
		if (texLayout) vkDestroyDescriptorSetLayout(device, texLayout, nullptr);
		if (vs) vkDestroyShaderModule(device, vs, nullptr);
		if (fs) vkDestroyShaderModule(device, fs, nullptr);
		RunAllRetired();
		if (vma) vmaDestroyAllocator(vma);
		vkDestroyDevice(device, nullptr);
	}
}

void DeviceVk::RunRetired(Frame& f)
{
	// Retire callbacks may queue further retirements (into this very list), so drain a snapshot.
	auto fns = std::move(f.retire);
	f.retire.clear();
	for (auto& fn : fns) fn();
}

void DeviceVk::RunAllRetired()
{
	for (bool any = true; any;)
	{
		any = false;
		for (auto& f : frames)
			if (!f.retire.empty()) { RunRetired(f); any = true; }
	}
}

void DeviceVk::WaitIdle()
{
	if (device) vkDeviceWaitIdle(device);
}

bool DeviceVk::Init(SDL_Window* win, RGPresentParameters* params, VkInstance inst, VkSurfaceKHR surf, VkPhysicalDevice pd)
{
	window = win;
	instance = inst;
	surface = surf;
	phys = pd;
	vkGetPhysicalDeviceProperties(phys, &props);
	vkGetPhysicalDeviceFeatures(phys, &features);
	vkGetPhysicalDeviceMemoryProperties(phys, &memProps);
	snprintf(backendName, sizeof(backendName), "Vulkan: %s", props.deviceName);

	uint32_t qn = 0;
	vkGetPhysicalDeviceQueueFamilyProperties(phys, &qn, nullptr);
	std::vector<VkQueueFamilyProperties> qs(qn);
	vkGetPhysicalDeviceQueueFamilyProperties(phys, &qn, qs.data());
	bool found = false;
	for (uint32_t i = 0; i < qn; ++i)
	{
		VkBool32 present = VK_FALSE;
		vkGetPhysicalDeviceSurfaceSupportKHR(phys, i, surface, &present);
		if ((qs[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) && present) { queueFamily = i; found = true; break; }
	}
	if (!found) return false;

	uint32_t en = 0;
	vkEnumerateDeviceExtensionProperties(phys, nullptr, &en, nullptr);
	std::vector<VkExtensionProperties> avail(en);
	vkEnumerateDeviceExtensionProperties(phys, nullptr, &en, avail.data());
	auto has = [&](const char* n) { for (auto& e : avail) if (!strcmp(e.extensionName, n)) return true; return false; };
	std::vector<const char*> exts{ VK_KHR_SWAPCHAIN_EXTENSION_NAME };
	if (has("VK_KHR_portability_subset")) exts.push_back("VK_KHR_portability_subset");

	VkPhysicalDeviceFeatures enable{};
	enable.fillModeNonSolid = features.fillModeNonSolid;
	enable.samplerAnisotropy = features.samplerAnisotropy;
	enable.textureCompressionBC = features.textureCompressionBC;
	enable.depthClamp = features.depthClamp;
	enable.largePoints = features.largePoints;
	features = enable;   // from here on `features` means "what is enabled"

	float prio = 1.f;
	VkDeviceQueueCreateInfo qci{ VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO };
	qci.queueFamilyIndex = queueFamily;
	qci.queueCount = 1;
	qci.pQueuePriorities = &prio;
	VkDeviceCreateInfo dci{ VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO };
	dci.queueCreateInfoCount = 1;
	dci.pQueueCreateInfos = &qci;
	dci.enabledExtensionCount = (uint32_t)exts.size();
	dci.ppEnabledExtensionNames = exts.data();
	dci.pEnabledFeatures = &enable;
	VkResult r = vkCreateDevice(phys, &dci, nullptr, &device);
	if (r != VK_SUCCESS) { Log("vkCreateDevice failed: %d", (int)r); return false; }
	vkGetDeviceQueue(device, queueFamily, 0, &queue);

	VmaAllocatorCreateInfo aci{};
	aci.physicalDevice = phys;
	aci.device = device;
	aci.instance = instance;
	aci.vulkanApiVersion = VK_API_VERSION_1_1;
	VmaVulkanFunctions fns{};
	fns.vkGetInstanceProcAddr = vkGetInstanceProcAddr;
	fns.vkGetDeviceProcAddr = vkGetDeviceProcAddr;
	aci.pVulkanFunctions = &fns;
	if (vmaCreateAllocator(&aci, &vma) != VK_SUCCESS) { Log("vmaCreateAllocator failed"); return false; }

	// depth format: D24S8 where it exists (many desktop GPUs), otherwise D32S8 (Apple silicon)
	VkFormatProperties fp;
	vkGetPhysicalDeviceFormatProperties(phys, VK_FORMAT_D24_UNORM_S8_UINT, &fp);
	depthFormat = (fp.optimalTilingFeatures & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT) ?
		VK_FORMAT_D24_UNORM_S8_UINT : VK_FORMAT_D32_SFLOAT_S8_UINT;

	autoDepthEnabled = params->EnableAutoDepthStencil != 0;
	autoDepthFormat = params->AutoDepthStencilFormat;
	vsync = params->PresentationInterval != RGPRESENT_INTERVAL_IMMEDIATE;

	if (!InitFrames() || !InitPipelineObjects()) return false;
	if (!CreateSwapchain(params->BackBufferWidth, params->BackBufferHeight, vsync)) return false;
	if (autoDepthEnabled && !CreateDepthBuffer()) return false;

	// helper resources: 1x1 white texture and a zeroed vertex buffer for absent vertex attributes
	if (!CreateImage(whiteTexture, 1, 1, 1, VK_FORMAT_B8G8R8A8_UNORM,
		VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, VkComponentMapping{}, false))
		return false;
	if (!zeroBuffer.Create(this, 256, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT)) return false;
	memset(zeroBuffer.mapped, 0, 256);
	{
		// upload white pixel with a one-off command buffer
		VkCommandBuffer cb = frames[0].uploadCmd;
		VkCommandBufferBeginInfo bi{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
		bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
		vkResetCommandPool(device, frames[0].pool, 0);
		vkBeginCommandBuffer(cb, &bi);
		BufferVk staging;
		staging.Create(this, 16, VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
		uint32_t white = 0xFFFFFFFFu;
		memcpy(staging.mapped, &white, 4);
		Transition(cb, whiteTexture, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
		VkBufferImageCopy c{};
		c.imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
		c.imageExtent = { 1, 1, 1 };
		vkCmdCopyBufferToImage(cb, staging.buffer, whiteTexture.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
		Transition(cb, whiteTexture, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		vkEndCommandBuffer(cb);
		VkSubmitInfo si{ VK_STRUCTURE_TYPE_SUBMIT_INFO };
		si.commandBufferCount = 1;
		si.pCommandBuffers = &cb;
		vkQueueSubmit(queue, 1, &si, VK_NULL_HANDLE);
		vkQueueWaitIdle(queue);
		staging.Destroy();
	}

	backBufferSurface = new SurfaceVk(this, SurfaceVk::Kind::BackBuffer);
	backBufferSurface->w = bbW;
	backBufferSurface->h = bbH;
	backBufferSurface->fmt = RGFMT_X8R8G8B8;
	ApplyDefaultState();
	return true;
}

bool DeviceVk::InitFrames()
{
	for (auto& f : frames)
	{
		VkCommandPoolCreateInfo pci{ VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO };
		pci.queueFamilyIndex = queueFamily;
		pci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
		RGVK_CHECK(vkCreateCommandPool(device, &pci, nullptr, &f.pool));
		VkCommandBufferAllocateInfo ai{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO };
		ai.commandPool = f.pool;
		ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
		ai.commandBufferCount = 1;
		RGVK_CHECK(vkAllocateCommandBuffers(device, &ai, &f.cmd));
		RGVK_CHECK(vkAllocateCommandBuffers(device, &ai, &f.uploadCmd));
		VkFenceCreateInfo fci{ VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
		fci.flags = VK_FENCE_CREATE_SIGNALED_BIT;
		RGVK_CHECK(vkCreateFence(device, &fci, nullptr, &f.fence));
		VkSemaphoreCreateInfo sci{ VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
		RGVK_CHECK(vkCreateSemaphore(device, &sci, nullptr, &f.imageAvail));

		VkDescriptorPoolSize ps{ VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 4 * 4096 };
		VkDescriptorPoolCreateInfo dpi{ VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO };
		dpi.maxSets = 4096;
		dpi.poolSizeCount = 1;
		dpi.pPoolSizes = &ps;
		RGVK_CHECK(vkCreateDescriptorPool(device, &dpi, nullptr, &f.descPool));
	}
	return true;
}

bool DeviceVk::InitPipelineObjects()
{
	VkDescriptorSetLayoutBinding ub{};
	ub.binding = 0;
	ub.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
	ub.descriptorCount = 1;
	ub.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
	VkDescriptorSetLayoutCreateInfo lci{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO };
	lci.bindingCount = 1;
	lci.pBindings = &ub;
	RGVK_CHECK(vkCreateDescriptorSetLayout(device, &lci, nullptr, &uboLayout));

	VkDescriptorSetLayoutBinding tb[kMaxStages]{};
	for (uint32_t i = 0; i < kMaxStages; ++i)
	{
		tb[i].binding = i;
		tb[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
		tb[i].descriptorCount = 1;
		tb[i].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
	}
	lci.bindingCount = kMaxStages;
	lci.pBindings = tb;
	RGVK_CHECK(vkCreateDescriptorSetLayout(device, &lci, nullptr, &texLayout));

	VkDescriptorSetLayout sets[2] = { uboLayout, texLayout };
	VkPipelineLayoutCreateInfo pli{ VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
	pli.setLayoutCount = 2;
	pli.pSetLayouts = sets;
	RGVK_CHECK(vkCreatePipelineLayout(device, &pli, nullptr, &pipeLayout));

	VkShaderModuleCreateInfo smi{ VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO };
	smi.codeSize = sizeof(ff_vert_spv);
	smi.pCode = ff_vert_spv;
	RGVK_CHECK(vkCreateShaderModule(device, &smi, nullptr, &vs));
	smi.codeSize = sizeof(ff_frag_spv);
	smi.pCode = ff_frag_spv;
	RGVK_CHECK(vkCreateShaderModule(device, &smi, nullptr, &fs));

	VkDescriptorPoolSize ps{ VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 256 };
	VkDescriptorPoolCreateInfo dpi{ VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO };
	dpi.maxSets = 256;
	dpi.poolSizeCount = 1;
	dpi.pPoolSizes = &ps;
	RGVK_CHECK(vkCreateDescriptorPool(device, &dpi, nullptr, &uboPool));

	VkPipelineCacheCreateInfo pci{ VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO };
	RGVK_CHECK(vkCreatePipelineCache(device, &pci, nullptr, &pipeCache));
	return true;
}

// ---- swapchain ----

bool DeviceVk::CreateSwapchain(UINT w, UINT h, bool wantVsync)
{
	vkDeviceWaitIdle(device);
	VkSurfaceCapabilitiesKHR caps;
	RGVK_CHECK(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(phys, surface, &caps));

	VkExtent2D extent = caps.currentExtent;
	if (extent.width == 0xFFFFFFFFu)
	{
		extent.width = std::clamp<uint32_t>(w, caps.minImageExtent.width, caps.maxImageExtent.width);
		extent.height = std::clamp<uint32_t>(h, caps.minImageExtent.height, caps.maxImageExtent.height);
	}
	if (extent.width == 0 || extent.height == 0) return false;

	uint32_t fn = 0;
	vkGetPhysicalDeviceSurfaceFormatsKHR(phys, surface, &fn, nullptr);
	std::vector<VkSurfaceFormatKHR> fmts(fn);
	vkGetPhysicalDeviceSurfaceFormatsKHR(phys, surface, &fn, fmts.data());
	VkSurfaceFormatKHR chosen = fmts[0];
	for (auto& f : fmts)
		if (f.format == VK_FORMAT_B8G8R8A8_UNORM && f.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) { chosen = f; break; }
	colorFormat = chosen.format;

	uint32_t pn = 0;
	vkGetPhysicalDeviceSurfacePresentModesKHR(phys, surface, &pn, nullptr);
	std::vector<VkPresentModeKHR> modes(pn);
	vkGetPhysicalDeviceSurfacePresentModesKHR(phys, surface, &pn, modes.data());
	VkPresentModeKHR mode = VK_PRESENT_MODE_FIFO_KHR;
	if (!wantVsync)
	{
		for (auto m : modes) if (m == VK_PRESENT_MODE_IMMEDIATE_KHR) mode = m;
		if (mode == VK_PRESENT_MODE_FIFO_KHR)
			for (auto m : modes) if (m == VK_PRESENT_MODE_MAILBOX_KHR) mode = m;
	}

	uint32_t count = std::max(caps.minImageCount, 3u);
	if (caps.maxImageCount) count = std::min(count, caps.maxImageCount);

	VkSwapchainKHR old = swapchain;
	VkSwapchainCreateInfoKHR sci{ VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR };
	sci.surface = surface;
	sci.minImageCount = count;
	sci.imageFormat = chosen.format;
	sci.imageColorSpace = chosen.colorSpace;
	sci.imageExtent = extent;
	sci.imageArrayLayers = 1;
	sci.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
	sci.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
	sci.preTransform = caps.currentTransform;
	sci.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
	if (!(caps.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR))
		sci.compositeAlpha = (VkCompositeAlphaFlagBitsKHR)(caps.supportedCompositeAlpha & -(int)caps.supportedCompositeAlpha);
	sci.presentMode = mode;
	sci.clipped = VK_TRUE;
	sci.oldSwapchain = old;
	VkSwapchainKHR sc = VK_NULL_HANDLE;
	VkResult r = vkCreateSwapchainKHR(device, &sci, nullptr, &sc);
	if (r != VK_SUCCESS) { Log("vkCreateSwapchainKHR failed: %d", (int)r); return false; }

	// release the old one
	for (auto& im : scImages) { if (im.view) { ForgetView(im.view); vkDestroyImageView(device, im.view, nullptr); } }
	scImages.clear();
	for (auto s : renderDone) vkDestroySemaphore(device, s, nullptr);
	renderDone.clear();
	if (old) vkDestroySwapchainKHR(device, old, nullptr);
	swapchain = sc;

	uint32_t ic = 0;
	vkGetSwapchainImagesKHR(device, swapchain, &ic, nullptr);
	std::vector<VkImage> imgs(ic);
	vkGetSwapchainImagesKHR(device, swapchain, &ic, imgs.data());
	scImages.resize(ic);
	for (uint32_t i = 0; i < ic; ++i)
	{
		GpuImage& g = scImages[i];
		g.image = imgs[i];
		g.owned = false;
		g.format = chosen.format;
		g.w = extent.width;
		g.h = extent.height;
		g.layout = VK_IMAGE_LAYOUT_UNDEFINED;
		VkImageViewCreateInfo vi{ VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
		vi.image = g.image;
		vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
		vi.format = chosen.format;
		vi.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
		RGVK_CHECK(vkCreateImageView(device, &vi, nullptr, &g.view));
		VkSemaphoreCreateInfo semi{ VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
		VkSemaphore s;
		RGVK_CHECK(vkCreateSemaphore(device, &semi, nullptr, &s));
		renderDone.push_back(s);
	}
	scExtent = extent;
	bbW = extent.width;
	bbH = extent.height;
	return true;
}

void DeviceVk::DestroySwapchain()
{
	for (auto& im : scImages) if (im.view) { ForgetView(im.view); vkDestroyImageView(device, im.view, nullptr); }
	scImages.clear();
	for (auto s : renderDone) vkDestroySemaphore(device, s, nullptr);
	renderDone.clear();
	if (swapchain) vkDestroySwapchainKHR(device, swapchain, nullptr);
	swapchain = VK_NULL_HANDLE;
}

bool DeviceVk::CreateDepthBuffer()
{
	DestroyImage(autoDepth);
	VkComponentMapping id{};
	return CreateImage(autoDepth, bbW, bbH, 1, depthFormat, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT, id, true);
}

HRESULT DeviceVk::Reset(RGPresentParameters* p)
{
	if (inScene) EndScene();
	if (frameOpen)
	{
		// discard the half-recorded frame: submit it so fences/semaphores stay consistent
		Present(nullptr, nullptr, nullptr, nullptr);
	}
	WaitIdle();
	vsync = p->PresentationInterval != RGPRESENT_INTERVAL_IMMEDIATE;
	autoDepthEnabled = p->EnableAutoDepthStencil != 0;
	autoDepthFormat = p->AutoDepthStencilFormat;
	if (!CreateSwapchain(p->BackBufferWidth, p->BackBufferHeight, vsync)) return RGERR_DEVICELOST;
	if (autoDepthEnabled) { if (!CreateDepthBuffer()) return RGERR_DEVICELOST; }
	else DestroyImage(autoDepth);
	backBufferSurface->w = bbW;
	backBufferSurface->h = bbH;
	st.viewport = RGViewport{ 0, 0, bbW, bbH, 0.f, 1.f };
	viewportDirty = true;
	resizePending = false;
	return RG_OK;
}

HRESULT DeviceVk::TestCooperativeLevel()
{
	return RG_OK;
}

// ---- images / buffers ----

bool DeviceVk::CreateImage(GpuImage& img, uint32_t w, uint32_t h, uint32_t levels, VkFormat fmt, VkImageUsageFlags usage,
	VkComponentMapping swizzle, bool depth)
{
	VkImageCreateInfo ci{ VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO };
	ci.imageType = VK_IMAGE_TYPE_2D;
	ci.format = fmt;
	ci.extent = { w, h, 1 };
	ci.mipLevels = levels;
	ci.arrayLayers = 1;
	ci.samples = VK_SAMPLE_COUNT_1_BIT;
	ci.tiling = VK_IMAGE_TILING_OPTIMAL;
	ci.usage = usage;
	ci.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
	VmaAllocationCreateInfo ai{};
	ai.usage = VMA_MEMORY_USAGE_AUTO;
	ai.flags = VMA_ALLOCATION_CREATE_DEDICATED_MEMORY_BIT * ((usage & (VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT |
		VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT)) ? 1 : 0);
	VkResult r = vmaCreateImage(vma, &ci, &ai, &img.image, &img.alloc, nullptr);
	if (r != VK_SUCCESS) { Log("vmaCreateImage %ux%u fmt %d failed: %d", w, h, (int)fmt, (int)r); img = GpuImage{}; return false; }
	img.format = fmt;
	img.w = w;
	img.h = h;
	img.levels = levels;
	img.layout = VK_IMAGE_LAYOUT_UNDEFINED;
	img.owned = true;
	img.aspect = depth ? (VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT) : VK_IMAGE_ASPECT_COLOR_BIT;
	VkImageViewCreateInfo vi{ VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
	vi.image = img.image;
	vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
	vi.format = fmt;
	vi.components = swizzle;
	vi.subresourceRange = { img.aspect, 0, levels, 0, 1 };
	if (depth && (usage & VK_IMAGE_USAGE_SAMPLED_BIT) == 0) {}
	RGVK_CHECK(vkCreateImageView(device, &vi, nullptr, &img.view));
	return true;
}

void DeviceVk::DestroyImage(GpuImage& img)
{
	if (!img.Valid()) { img = GpuImage{}; return; }
	GpuImage copy = img;
	img = GpuImage{};
	if (!copy.owned) return;
	auto fn = [this, copy]() mutable {
		ForgetView(copy.view);
		if (copy.view) vkDestroyImageView(device, copy.view, nullptr);
		vmaDestroyImage(vma, copy.image, copy.alloc);
	};
	Retire(fn);
}

void DeviceVk::ForgetView(VkImageView v)
{
	if (!v) return;
	for (auto it = framebuffers.begin(); it != framebuffers.end();)
	{
		if (it->first.c == v || it->first.d == v)
		{
			// The framebuffer may still be referenced by in-flight command buffers.
			VkFramebuffer fb = it->second;
			Retire([this, fb]() { vkDestroyFramebuffer(device, fb, nullptr); });
			it = framebuffers.erase(it);
		}
		else ++it;
	}
}

bool BufferVk::Create(DeviceVk* d, size_t sz, VkBufferUsageFlags u)
{
	dev = d;
	size = sz;
	usage = u;
	VkBufferCreateInfo bi{ VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
	bi.size = sz;
	bi.usage = u;
	bi.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
	VmaAllocationCreateInfo ai{};
	ai.usage = VMA_MEMORY_USAGE_AUTO;
	ai.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT;
	VmaAllocationInfo info{};
	VkResult r = vmaCreateBuffer(d->vma, &bi, &ai, &buffer, &alloc, &info);
	if (r != VK_SUCCESS) { Log("vmaCreateBuffer(%zu) failed: %d", sz, (int)r); buffer = VK_NULL_HANDLE; return false; }
	mapped = info.pMappedData;
	return true;
}

void BufferVk::Destroy()
{
	if (buffer && dev) vmaDestroyBuffer(dev->vma, buffer, alloc);
	buffer = VK_NULL_HANDLE;
	alloc = nullptr;
	mapped = nullptr;
}

BufferVk::~BufferVk()
{
	if (buffer && dev) dev->DestroyBuffer(*this);
}

void DeviceVk::DestroyBuffer(BufferVk& b)
{
	if (!b.buffer) return;
	VkBuffer buf = b.buffer;
	VmaAllocation a = b.alloc;
	b.buffer = VK_NULL_HANDLE;
	b.alloc = nullptr;
	b.mapped = nullptr;
	auto fn = [this, buf, a]() { vmaDestroyBuffer(vma, buf, a); };
	Retire(fn);
}

DeviceVk::Alloc DeviceVk::FrameAlloc(size_t size, size_t align)
{
	Frame& f = CurFrame();
	for (;;)
	{
		if (f.chunkIndex < f.chunks.size())
		{
			FrameChunk* c = f.chunks[f.chunkIndex];
			size_t off = (c->used + align - 1) & ~(align - 1);
			if (off + size <= c->buf.size)
			{
				c->used = off + size;
				return { (uint8_t*)c->buf.mapped + off, c->buf.buffer, off, c };
			}
			++f.chunkIndex;
			continue;
		}
		auto* c = new FrameChunk();
		size_t sz = std::max<size_t>(size + align, 8u << 20);
		if (!c->buf.Create(this, sz, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT |
			VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT))
		{
			delete c;
			return { nullptr, VK_NULL_HANDLE, 0, nullptr };
		}
		f.chunks.push_back(c);
	}
}

VkDescriptorSet DeviceVk::UboSetForChunk(FrameChunk* c)
{
	if (c->uboSet) return c->uboSet;
	VkDescriptorSetAllocateInfo ai{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
	ai.descriptorPool = uboPool;
	ai.descriptorSetCount = 1;
	ai.pSetLayouts = &uboLayout;
	if (vkAllocateDescriptorSets(device, &ai, &c->uboSet) != VK_SUCCESS) { Log("UBO descriptor pool exhausted"); return VK_NULL_HANDLE; }
	VkDescriptorBufferInfo bi{ c->buf.buffer, 0, 2560 };
	VkWriteDescriptorSet w{ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };
	w.dstSet = c->uboSet;
	w.descriptorCount = 1;
	w.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
	w.pBufferInfo = &bi;
	vkUpdateDescriptorSets(device, 1, &w, 0, nullptr);
	return c->uboSet;
}

void DeviceVk::Transition(VkCommandBuffer cmd, GpuImage& img, VkImageLayout newLayout)
{
	if (img.layout == newLayout) return;
	VkImageMemoryBarrier b{ VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER };
	b.oldLayout = img.layout;
	b.newLayout = newLayout;
	b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
	b.image = img.image;
	b.subresourceRange = { img.aspect, 0, img.levels, 0, 1 };
	b.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT;
	b.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
	vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr, 0, nullptr, 1, &b);
	img.layout = newLayout;
}

// ---- frame management ----

bool DeviceVk::EnsureFrame()
{
	if (frameOpen) return frameValid;
	Frame& f = CurFrame();
	vkWaitForFences(device, 1, &f.fence, VK_TRUE, UINT64_MAX);
	if (f.submitted) { completedSerial = std::max(completedSerial, f.serial); f.submitted = false; }
	RunRetired(f);
	vkResetDescriptorPool(device, f.descPool, 0);
	f.texSets.clear();
	for (auto* c : f.chunks) c->used = 0;
	f.chunkIndex = 0;
	vkResetCommandPool(device, f.pool, 0);

	VkCommandBufferBeginInfo bi{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
	bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
	vkBeginCommandBuffer(f.cmd, &bi);
	vkBeginCommandBuffer(f.uploadCmd, &bi);
	frameOpen = true;
	frameValid = false;
	acquireWaited = false;

	// reset cached binding state: a fresh command buffer starts with nothing bound
	boundPipeline = VK_NULL_HANDLE;
	boundTexSet = VK_NULL_HANDLE;
	boundUboSet = VK_NULL_HANDLE;
	boundIB = VK_NULL_HANDLE;
	for (auto& b : boundVB) b = VK_NULL_HANDLE;
	vbDirty = true;
	viewportDirty = true;
	passOpen = false;
	uboDirty = true;

	for (int attempt = 0; attempt < 3; ++attempt)
	{
		VkResult r = vkAcquireNextImageKHR(device, swapchain, UINT64_MAX, f.imageAvail, VK_NULL_HANDLE, &imageIndex);
		if (r == VK_SUCCESS || r == VK_SUBOPTIMAL_KHR) { frameValid = true; break; }
		if (r == VK_ERROR_OUT_OF_DATE_KHR)
		{
			// The old semaphore may be left signalled by a failed acquire only on success, so it is safe to reuse.
			if (!CreateSwapchain(bbW, bbH, vsync)) break;
			if (autoDepthEnabled) CreateDepthBuffer();
			backBufferSurface->w = bbW;
			backBufferSurface->h = bbH;
			continue;
		}
		Log("vkAcquireNextImageKHR failed: %d", (int)r);
		break;
	}
	return frameValid;
}

HRESULT DeviceVk::BeginScene()
{
	inScene = true;
	EnsureFrame();
	return RG_OK;
}

HRESULT DeviceVk::EndScene()
{
	inScene = false;
	return RG_OK;
}

void DeviceVk::EndRenderPass()
{
	if (!passOpen) return;
	vkCmdEndRenderPass(Cmd());
	passOpen = false;
}

HRESULT DeviceVk::Present(const RECT*, const RECT*, void*, const void*)
{
	if (!frameOpen) EnsureFrame();
	bool presentOk = SubmitAndPresent();
	(void)presentOk;
	return RG_OK;
}

bool DeviceVk::SubmitAndPresent()
{
	Frame& f = CurFrame();
	bool ok = true;
	if (frameValid)
	{
		EndRenderPass();
		Transition(f.cmd, scImages[imageIndex], VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
		vkEndCommandBuffer(f.uploadCmd);
		vkEndCommandBuffer(f.cmd);

		VkCommandBuffer cmds[2] = { f.uploadCmd, f.cmd };
		VkPipelineStageFlags wait = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT |
			VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
		VkSubmitInfo si{ VK_STRUCTURE_TYPE_SUBMIT_INFO };
		si.waitSemaphoreCount = acquireWaited ? 0 : 1;
		si.pWaitSemaphores = &f.imageAvail;
		si.pWaitDstStageMask = &wait;
		si.commandBufferCount = 2;
		si.pCommandBuffers = cmds;
		si.signalSemaphoreCount = 1;
		si.pSignalSemaphores = &renderDone[imageIndex];
		vkResetFences(device, 1, &f.fence);
		RGVK_CHECK(vkQueueSubmit(queue, 1, &si, f.fence));
		acquireWaited = true;
		f.submitted = true;
		f.serial = serial++;

		VkPresentInfoKHR pi{ VK_STRUCTURE_TYPE_PRESENT_INFO_KHR };
		pi.waitSemaphoreCount = 1;
		pi.pWaitSemaphores = &renderDone[imageIndex];
		pi.swapchainCount = 1;
		pi.pSwapchains = &swapchain;
		pi.pImageIndices = &imageIndex;
		VkResult r = vkQueuePresentKHR(queue, &pi);
		if (r == VK_ERROR_OUT_OF_DATE_KHR || r == VK_SUBOPTIMAL_KHR)
		{
			// Recreate on the next frame so we render at the surface's new size.
			resizePending = true;
			ok = false;
		}
		else if (r != VK_SUCCESS) Log("vkQueuePresentKHR failed: %d", (int)r);
		scImages[imageIndex].layout = VK_IMAGE_LAYOUT_UNDEFINED;
	}
	else
	{
		vkEndCommandBuffer(f.uploadCmd);
		vkEndCommandBuffer(f.cmd);
	}
	passOpen = false;
	frameOpen = false;
	frameIndex = (frameIndex + 1) % kFramesInFlight;
	if (resizePending)
	{
		resizePending = false;
		WaitIdle();
		CreateSwapchain(bbW, bbH, vsync);
		if (autoDepthEnabled) CreateDepthBuffer();
		backBufferSurface->w = bbW;
		backBufferSurface->h = bbH;
	}
	return ok;
}

// Submits everything recorded so far, waits for it, and restarts recording in the same frame.
// Used for read-back (screenshots), which must see the rendering done so far.
void DeviceVk::FlushAndWait()
{
	if (!EnsureFrame()) return;
	Frame& f = CurFrame();
	EndRenderPass();
	vkEndCommandBuffer(f.uploadCmd);
	vkEndCommandBuffer(f.cmd);
	VkCommandBuffer cmds[2] = { f.uploadCmd, f.cmd };
	VkPipelineStageFlags wait = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
	VkSubmitInfo si{ VK_STRUCTURE_TYPE_SUBMIT_INFO };
	si.waitSemaphoreCount = acquireWaited ? 0 : 1;
	si.pWaitSemaphores = &f.imageAvail;
	si.pWaitDstStageMask = &wait;
	si.commandBufferCount = 2;
	si.pCommandBuffers = cmds;
	RGVK_CHECK(vkQueueSubmit(queue, 1, &si, VK_NULL_HANDLE));
	acquireWaited = true;
	vkQueueWaitIdle(queue);
	completedSerial = std::max(completedSerial, serial - 1);
	VkCommandBufferBeginInfo bi{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
	bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
	vkResetCommandBuffer(f.cmd, 0);
	vkResetCommandBuffer(f.uploadCmd, 0);
	vkBeginCommandBuffer(f.cmd, &bi);
	vkBeginCommandBuffer(f.uploadCmd, &bi);
	boundPipeline = VK_NULL_HANDLE;
	boundTexSet = VK_NULL_HANDLE;
	boundUboSet = VK_NULL_HANDLE;
	boundIB = VK_NULL_HANDLE;
	for (auto& b : boundVB) b = VK_NULL_HANDLE;
	vbDirty = true;
	viewportDirty = true;
	uboDirty = true;
}

HRESULT DeviceVk::GetDeviceCaps(RGCaps* caps)
{
	memset(caps, 0, sizeof(*caps));
	caps->DevCaps = RGDEVCAPS_HWTRANSFORMANDLIGHT;
	caps->MaxTextureWidth = caps->MaxTextureHeight = props.limits.maxImageDimension2D;
	caps->MaxSimultaneousTextures = kMaxStages;
	caps->MaxStreams = kMaxStreams;
	caps->MaxActiveLights = kMaxLights;
	caps->MaxUserClipPlanes = 1;
	caps->MaxAnisotropy = features.samplerAnisotropy ? (DWORD)props.limits.maxSamplerAnisotropy : 1;
	caps->NumSimultaneousRTs = 1;
	caps->MaxPrimitiveCount = 0xFFFFF;
	caps->RasterCaps = RGPRASTERCAPS_WFOG;
	return RG_OK;
}

HRESULT DeviceVk::GetDisplayMode(UINT, RGDisplayMode* mode)
{
	SDL_DisplayMode m;
	if (SDL_GetDesktopDisplayMode(0, &m) != 0) return RGERR_INVALIDCALL;
	*mode = RGDisplayMode{ (UINT)m.w, (UINT)m.h, (UINT)m.refresh_rate, RGFMT_X8R8G8B8 };
	return RG_OK;
}

UINT DeviceVk::GetAvailableTextureMem()
{
	VmaBudget budgets[VK_MAX_MEMORY_HEAPS];
	vmaGetHeapBudgets(vma, budgets);
	uint64_t best = 0;
	for (uint32_t i = 0; i < memProps.memoryHeapCount; ++i)
		if (memProps.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT)
			best = std::max<uint64_t>(best, budgets[i].budget > budgets[i].usage ? budgets[i].budget - budgets[i].usage : 0);
	return (UINT)std::min<uint64_t>(best, 0x7FFFFFFFu);
}

void DeviceVk::SetGammaRamp(UINT, DWORD, const uint16_t* ramp)
{
	memcpy(gamma, ramp, sizeof(gamma));
	if (window) SDL_SetWindowGammaRamp(window, gamma, gamma + 256, gamma + 512);
}

void DeviceVk::GetGammaRamp(UINT, uint16_t* ramp)
{
	memcpy(ramp, gamma, sizeof(gamma));
}

} // namespace rgvk

namespace rgvk
{
void BufferVk::Swap(BufferVk& o)
{
	std::swap(dev, o.dev);
	std::swap(buffer, o.buffer);
	std::swap(alloc, o.alloc);
	std::swap(mapped, o.mapped);
	std::swap(size, o.size);
	std::swap(usage, o.usage);
	std::swap(lastUse, o.lastUse);
}
}
