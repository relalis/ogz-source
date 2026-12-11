// RGfx Vulkan backend: textures, surfaces, buffers, queries, state blocks.
#include "RGfxVkInternal.h"
#include <algorithm>
#include <cmath>

namespace rgvk
{

// ---------------------------------------------------------------------------------------
// Formats
// ---------------------------------------------------------------------------------------

static VkComponentMapping Swz(VkComponentSwizzle r, VkComponentSwizzle g, VkComponentSwizzle b, VkComponentSwizzle a)
{
	return VkComponentMapping{ r, g, b, a };
}

FormatInfo GetFormatInfo(RGFORMAT f, const VkPhysicalDeviceFeatures* features)
{
	FormatInfo fi;
	fi.swizzle = VkComponentMapping{};
	const auto I = VK_COMPONENT_SWIZZLE_IDENTITY;
	const auto ONE = VK_COMPONENT_SWIZZLE_ONE;
	const auto ZERO = VK_COMPONENT_SWIZZLE_ZERO;
	const auto R = VK_COMPONENT_SWIZZLE_R;
	const auto G = VK_COMPONENT_SWIZZLE_G;
	switch (f)
	{
	case RGFMT_A8R8G8B8: fi.vk = VK_FORMAT_B8G8R8A8_UNORM; fi.bytesPerPixel = 4; break;
	case RGFMT_X8R8G8B8: fi.vk = VK_FORMAT_B8G8R8A8_UNORM; fi.bytesPerPixel = 4; fi.swizzle = Swz(I, I, I, ONE); break;
	case RGFMT_R5G6B5:
	case RGFMT_X1R5G5B5:
		fi.vk = VK_FORMAT_B8G8R8A8_UNORM; fi.bytesPerPixel = 2; fi.convertTo8888 = true; fi.swizzle = Swz(I, I, I, ONE); break;
	case RGFMT_A1R5G5B5:
	case RGFMT_A4R4G4B4:
		fi.vk = VK_FORMAT_B8G8R8A8_UNORM; fi.bytesPerPixel = 2; fi.convertTo8888 = true; break;
	case RGFMT_A8: fi.vk = VK_FORMAT_R8_UNORM; fi.bytesPerPixel = 1; fi.swizzle = Swz(ZERO, ZERO, ZERO, R); break;
	case RGFMT_L8: fi.vk = VK_FORMAT_R8_UNORM; fi.bytesPerPixel = 1; fi.swizzle = Swz(R, R, R, ONE); break;
	case RGFMT_A8L8: fi.vk = VK_FORMAT_R8G8_UNORM; fi.bytesPerPixel = 2; fi.swizzle = Swz(R, R, R, G); break;
	case RGFMT_R32F: fi.vk = VK_FORMAT_R32_SFLOAT; fi.bytesPerPixel = 4; break;
	case RGFMT_DXT1:
		fi.vk = (features && features->textureCompressionBC) ? VK_FORMAT_BC1_RGBA_UNORM_BLOCK : VK_FORMAT_UNDEFINED;
		fi.bytesPerPixel = 8; fi.compressed = true; break;
	case RGFMT_DXT2:
	case RGFMT_DXT3:
		fi.vk = (features && features->textureCompressionBC) ? VK_FORMAT_BC2_UNORM_BLOCK : VK_FORMAT_UNDEFINED;
		fi.bytesPerPixel = 16; fi.compressed = true; break;
	case RGFMT_DXT4:
	case RGFMT_DXT5:
		fi.vk = (features && features->textureCompressionBC) ? VK_FORMAT_BC3_UNORM_BLOCK : VK_FORMAT_UNDEFINED;
		fi.bytesPerPixel = 16; fi.compressed = true; break;
	case RGFMT_D16: fi.vk = VK_FORMAT_D16_UNORM; fi.bytesPerPixel = 2; fi.depth = true; break;
	case RGFMT_D24S8:
	case RGFMT_D24X8:
	case RGFMT_D32:
	case RGFMT_D24FS8:
		fi.vk = VK_FORMAT_D32_SFLOAT_S8_UINT; fi.bytesPerPixel = 4; fi.depth = true; break;
	default: fi.vk = VK_FORMAT_UNDEFINED; break;
	}
	return fi;
}

uint32_t LevelPitch(RGFORMAT f, uint32_t w)
{
	FormatInfo fi = GetFormatInfo(f, nullptr);
	if (f == RGFMT_DXT1 || f == RGFMT_DXT2 || f == RGFMT_DXT3 || f == RGFMT_DXT4 || f == RGFMT_DXT5)
		return std::max(1u, (w + 3) / 4) * ((f == RGFMT_DXT1) ? 8u : 16u);
	return w * fi.bytesPerPixel;
}

uint32_t LevelSize(RGFORMAT f, uint32_t w, uint32_t h)
{
	if (f == RGFMT_DXT1 || f == RGFMT_DXT2 || f == RGFMT_DXT3 || f == RGFMT_DXT4 || f == RGFMT_DXT5)
		return LevelPitch(f, w) * std::max(1u, (h + 3) / 4);
	return LevelPitch(f, w) * h;
}

static uint32_t MipCount(uint32_t w, uint32_t h)
{
	uint32_t n = 1;
	while (w > 1 || h > 1) { w = std::max(1u, w >> 1); h = std::max(1u, h >> 1); ++n; }
	return n;
}

// Converts one level of 16-bit pixels to B8G8R8A8.
static void Convert16To8888(RGFORMAT f, const uint8_t* src, uint8_t* dst, uint32_t w, uint32_t h)
{
	const uint16_t* s = reinterpret_cast<const uint16_t*>(src);
	for (uint32_t i = 0; i < w * h; ++i)
	{
		uint16_t p = s[i];
		uint8_t a = 255, r, g, b;
		switch (f)
		{
		case RGFMT_R5G6B5:
			r = (uint8_t)(((p >> 11) & 31) * 255 / 31); g = (uint8_t)(((p >> 5) & 63) * 255 / 63); b = (uint8_t)((p & 31) * 255 / 31); break;
		case RGFMT_A1R5G5B5:
			a = (p & 0x8000) ? 255 : 0; // fallthrough
		case RGFMT_X1R5G5B5:
			r = (uint8_t)(((p >> 10) & 31) * 255 / 31); g = (uint8_t)(((p >> 5) & 31) * 255 / 31); b = (uint8_t)((p & 31) * 255 / 31); break;
		default: // A4R4G4B4
			a = (uint8_t)(((p >> 12) & 15) * 17); r = (uint8_t)(((p >> 8) & 15) * 17); g = (uint8_t)(((p >> 4) & 15) * 17); b = (uint8_t)((p & 15) * 17); break;
		}
		dst[i * 4 + 0] = b; dst[i * 4 + 1] = g; dst[i * 4 + 2] = r; dst[i * 4 + 3] = a;
	}
}

static void LevelBarrier(VkCommandBuffer cmd, GpuImage& img, uint32_t base, uint32_t count, VkImageLayout from, VkImageLayout to)
{
	VkImageMemoryBarrier b{ VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER };
	b.oldLayout = from;
	b.newLayout = to;
	b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
	b.image = img.image;
	b.subresourceRange = { img.aspect, base, count, 0, 1 };
	b.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT;
	b.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
	vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr, 0, nullptr, 1, &b);
}

// ---------------------------------------------------------------------------------------
// TextureVk
// ---------------------------------------------------------------------------------------

TextureVk::TextureVk(DeviceVk* d, UINT w_, UINT h_, UINT levels_, DWORD usage_, RGFORMAT fmt_, RGPOOL pool_)
	: dev(d), w(w_), h(h_), levels(levels_), usage(usage_), fmt(fmt_), pool(pool_)
{
}

TextureVk::~TextureVk()
{
	dev->DestroyImage(img);
}

bool TextureVk::Init()
{
	if (w == 0 || h == 0) return false;
	uint32_t maxLevels = MipCount(w, h);
	if (levels == 0 || levels > maxLevels) levels = maxLevels;
	info = GetFormatInfo(fmt, &dev->features);
	if (info.vk == VK_FORMAT_UNDEFINED) { Log("texture format %d not supported", (int)fmt); return false; }
	isRT = (usage & RGUSAGE_RENDERTARGET) != 0;

	if (pool != RGPOOL_SYSTEMMEM && pool != RGPOOL_SCRATCH)
	{
		VkImageUsageFlags u = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
		if (isRT) u |= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
		if (!dev->CreateImage(img, w, h, levels, info.vk, u, info.swizzle, false)) return false;
	}
	if (!isRT)
	{
		shadow.resize(levels);
		dirtyLevel.assign(levels, 0);
		lockedLevel.assign(levels, 0);
		uint32_t lw = w, lh = h;
		for (uint32_t i = 0; i < levels; ++i)
		{
			shadow[i].assign(LevelSize(fmt, lw, lh), 0);
			lw = std::max(1u, lw >> 1);
			lh = std::max(1u, lh >> 1);
		}
		needsUpload = img.Valid();
		autoMips = levels > 1 && !info.compressed;
	}
	return true;
}

HRESULT TextureVk::GetLevelDesc(UINT level, RGSurfaceDesc* d)
{
	if (level >= levels) return RGERR_INVALIDCALL;
	d->Format = fmt;
	d->Type = RGRTYPE_SURFACE;
	d->Usage = usage;
	d->Pool = pool;
	d->MultiSampleType = RGMULTISAMPLE_NONE;
	d->MultiSampleQuality = 0;
	d->Width = std::max(1u, w >> level);
	d->Height = std::max(1u, h >> level);
	return RG_OK;
}

HRESULT TextureVk::GetSurfaceLevel(UINT level, RGSurface** out)
{
	if (level >= levels) return RGERR_INVALIDCALL;
	auto* s = new SurfaceVk(dev, SurfaceVk::Kind::TextureLevel);
	AddRef();
	s->texture = this;
	s->level = level;
	s->fmt = fmt;
	s->w = std::max(1u, w >> level);
	s->h = std::max(1u, h >> level);
	*out = s;
	return RG_OK;
}

HRESULT TextureVk::LockRect(UINT level, RGLockedRect* out, const RECT* rect, DWORD flags)
{
	if (level >= levels || shadow.empty()) return RGERR_INVALIDCALL;
	uint32_t lw = std::max(1u, w >> level);
	uint32_t pitch = LevelPitch(fmt, lw);
	uint8_t* base = shadow[level].data();
	if (rect)
	{
		if (info.compressed)
			base += (rect->top / 4) * pitch + (rect->left / 4) * (fmt == RGFMT_DXT1 ? 8 : 16);
		else
			base += rect->top * pitch + rect->left * info.bytesPerPixel;
	}
	out->pBits = base;
	out->Pitch = (int)pitch;
	if (!(flags & RGLOCK_READONLY))
	{
		lockedLevel[level] = 1;
		if (level > 0) autoMips = false;
	}
	return RG_OK;
}

HRESULT TextureVk::UnlockRect(UINT level)
{
	if (level >= levels || shadow.empty()) return RGERR_INVALIDCALL;
	if (lockedLevel[level])
	{
		lockedLevel[level] = 0;
		dirtyLevel[level] = 1;
		if (img.Valid()) needsUpload = true;
	}
	return RG_OK;
}

void TextureVk::GenerateMipSubLevels()
{
	if (!shadow.empty() && levels > 1 && !info.compressed) { autoMips = true; dirtyLevel[0] = 1; needsUpload = img.Valid(); }
}

void TextureVk::Flush()
{
	if (!img.Valid() || isRT || !needsUpload) return;
	VkCommandBuffer cmd = dev->UploadCmd();

	bool fullUpload = img.layout == VK_IMAGE_LAYOUT_UNDEFINED;
	if (img.lastUse > dev->completedSerial && img.layout != VK_IMAGE_LAYOUT_UNDEFINED)
	{
		// The GPU may still be reading the current image (or earlier draws of this very frame did):
		// write to a fresh one so those reads keep seeing the old contents.
		GpuImage fresh;
		VkImageUsageFlags u = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
		if (!dev->CreateImage(fresh, w, h, levels, info.vk, u, info.swizzle, false)) return;
		dev->DestroyImage(img);
		img = fresh;
		fullUpload = true;
	}

	// staging
	size_t total = 0;
	std::vector<size_t> offsets(levels, 0);
	std::vector<uint8_t> doLevel(levels, 0);
	for (uint32_t i = 0; i < levels; ++i)
	{
		bool want = fullUpload || dirtyLevel[i];
		if (autoMips && i > 0) want = false;
		if (autoMips && i == 0) want = true;
		if (!want) continue;
		uint32_t lw = std::max(1u, w >> i), lh = std::max(1u, h >> i);
		size_t sz = info.convertTo8888 ? (size_t)lw * lh * 4 : shadow[i].size();
		total = (total + 15) & ~size_t(15);
		offsets[i] = total;
		total += sz;
		doLevel[i] = 1;
	}
	if (total == 0) { needsUpload = false; return; }
	DeviceVk::Alloc a = dev->FrameAlloc(total, 16);
	if (!a.ptr) return;
	for (uint32_t i = 0; i < levels; ++i)
	{
		if (!doLevel[i]) continue;
		uint32_t lw = std::max(1u, w >> i), lh = std::max(1u, h >> i);
		uint8_t* dst = (uint8_t*)a.ptr + offsets[i];
		if (info.convertTo8888) Convert16To8888(fmt, shadow[i].data(), dst, lw, lh);
		else memcpy(dst, shadow[i].data(), shadow[i].size());
	}

	dev->Transition(cmd, img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
	for (uint32_t i = 0; i < levels; ++i)
	{
		if (!doLevel[i]) continue;
		VkBufferImageCopy c{};
		c.bufferOffset = a.offset + offsets[i];
		c.imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, i, 0, 1 };
		c.imageExtent = { std::max(1u, w >> i), std::max(1u, h >> i), 1 };
		vkCmdCopyBufferToImage(cmd, a.buffer, img.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
	}

	if (autoMips)
	{
		// box-filtered mip chain generated on the GPU
		for (uint32_t i = 1; i < levels; ++i)
		{
			LevelBarrier(cmd, img, i - 1, 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
			VkImageBlit blit{};
			blit.srcSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, i - 1, 0, 1 };
			blit.srcOffsets[1] = { (int32_t)std::max(1u, w >> (i - 1)), (int32_t)std::max(1u, h >> (i - 1)), 1 };
			blit.dstSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, i, 0, 1 };
			blit.dstOffsets[1] = { (int32_t)std::max(1u, w >> i), (int32_t)std::max(1u, h >> i), 1 };
			vkCmdBlitImage(cmd, img.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, img.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
				1, &blit, VK_FILTER_LINEAR);
		}
		if (levels > 1)
		{
			LevelBarrier(cmd, img, 0, levels - 1, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
			LevelBarrier(cmd, img, levels - 1, 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
			img.layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
		}
	}
	dev->Transition(cmd, img, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);

	std::fill(dirtyLevel.begin(), dirtyLevel.end(), 0);
	needsUpload = false;
}

// ---------------------------------------------------------------------------------------
// SurfaceVk
// ---------------------------------------------------------------------------------------

SurfaceVk::~SurfaceVk()
{
	if (kind == Kind::DepthStencil && !isAutoDepth) dev->DestroyImage(depth);
	if (texture) texture->Release();
}

GpuImage* SurfaceVk::Image()
{
	switch (kind)
	{
	case Kind::TextureLevel: return (texture && texture->isRT && level == 0) ? &texture->img : nullptr;
	case Kind::DepthStencil: return isAutoDepth ? &dev->autoDepth : &depth;
	case Kind::BackBuffer: return &dev->scImages[dev->imageIndex];
	default: return nullptr;
	}
}

HRESULT SurfaceVk::GetDesc(RGSurfaceDesc* d)
{
	memset(d, 0, sizeof(*d));
	d->Type = RGRTYPE_SURFACE;
	d->Format = fmt;
	d->Width = w;
	d->Height = h;
	d->MultiSampleType = RGMULTISAMPLE_NONE;
	switch (kind)
	{
	case Kind::TextureLevel: d->Usage = texture->usage; d->Pool = texture->pool; break;
	case Kind::DepthStencil: d->Usage = RGUSAGE_DEPTHSTENCIL; d->Pool = RGPOOL_DEFAULT; break;
	case Kind::BackBuffer: d->Usage = RGUSAGE_RENDERTARGET; d->Pool = RGPOOL_DEFAULT; break;
	case Kind::Offscreen: d->Pool = RGPOOL_SYSTEMMEM; break;
	}
	return RG_OK;
}

HRESULT SurfaceVk::LockRect(RGLockedRect* out, const RECT* rect, DWORD flags)
{
	if (kind == Kind::TextureLevel) return texture->LockRect(level, out, rect, flags);
	if (kind == Kind::Offscreen)
	{
		uint32_t pitch = LevelPitch(fmt, w);
		uint8_t* base = memory.data();
		if (rect) base += rect->top * pitch + rect->left * GetFormatInfo(fmt, nullptr).bytesPerPixel;
		out->pBits = base;
		out->Pitch = (int)pitch;
		return RG_OK;
	}
	return RGERR_INVALIDCALL;
}

HRESULT SurfaceVk::UnlockRect()
{
	if (kind == Kind::TextureLevel) return texture->UnlockRect(level);
	return RG_OK;
}

// ---------------------------------------------------------------------------------------
// Buffers
// ---------------------------------------------------------------------------------------

static bool RenameBufferIfBusy(DeviceVk* dev, BufferVk& buf, DWORD flags, bool dynamic)
{
	if (flags & RGLOCK_NOOVERWRITE) return true;
	if (buf.lastUse <= dev->completedSerial) return true;   // the GPU is done with it
	(void)dynamic;
	BufferVk fresh;
	if (!fresh.Create(dev, buf.size, buf.usage)) return false;
	if (!(flags & RGLOCK_DISCARD)) memcpy(fresh.mapped, buf.mapped, buf.size);
	fresh.lastUse = 0;
	buf.Swap(fresh);   // `fresh` now holds the old buffer and retires it on destruction
	return true;
}

VertexBufferVk::VertexBufferVk(DeviceVk* d, UINT len, DWORD u, DWORD f, RGPOOL p) : dev(d), length(len), usage(u), fvf(f), pool(p) {}

HRESULT VertexBufferVk::Lock(UINT offset, UINT size, void** data, DWORD flags)
{
	if (!buf.buffer) return RGERR_INVALIDCALL;
	if (!RenameBufferIfBusy(dev, buf, flags, (usage & RGUSAGE_DYNAMIC) != 0)) return RGERR_OUTOFVIDEOMEMORY;
	*data = (uint8_t*)buf.mapped + offset;
	return RG_OK;
}

HRESULT VertexBufferVk::GetDesc(RGVertexBufferDesc* d)
{
	d->Format = RGFMT_VERTEXDATA;
	d->Type = RGRTYPE_VERTEXBUFFER;
	d->Usage = usage;
	d->Pool = pool;
	d->Size = length;
	d->FVF = fvf;
	return RG_OK;
}

IndexBufferVk::IndexBufferVk(DeviceVk* d, UINT len, DWORD u, RGFORMAT f, RGPOOL p) : dev(d), length(len), usage(u), fmt(f), pool(p) {}

HRESULT IndexBufferVk::Lock(UINT offset, UINT size, void** data, DWORD flags)
{
	if (!buf.buffer) return RGERR_INVALIDCALL;
	if (!RenameBufferIfBusy(dev, buf, flags, (usage & RGUSAGE_DYNAMIC) != 0)) return RGERR_OUTOFVIDEOMEMORY;
	*data = (uint8_t*)buf.mapped + offset;
	return RG_OK;
}

HRESULT IndexBufferVk::GetDesc(RGIndexBufferDesc* d)
{
	d->Format = fmt;
	d->Type = RGRTYPE_INDEXBUFFER;
	d->Usage = usage;
	d->Pool = pool;
	d->Size = length;
	return RG_OK;
}

// ---------------------------------------------------------------------------------------
// Device: resource creation
// ---------------------------------------------------------------------------------------

HRESULT DeviceVk::CreateVertexBuffer(UINT length, DWORD usage, DWORD fvf, RGPOOL pool, RGVertexBuffer** out, HANDLE*)
{
	auto* vb = new VertexBufferVk(this, length, usage, fvf, pool);
	if (!vb->buf.Create(this, std::max<UINT>(length, 16), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT))
	{
		vb->Release();
		return RGERR_OUTOFVIDEOMEMORY;
	}
	memset(vb->buf.mapped, 0, vb->buf.size);
	*out = vb;
	return RG_OK;
}

HRESULT DeviceVk::CreateIndexBuffer(UINT length, DWORD usage, RGFORMAT fmt, RGPOOL pool, RGIndexBuffer** out, HANDLE*)
{
	auto* ib = new IndexBufferVk(this, length, usage, fmt, pool);
	if (!ib->buf.Create(this, std::max<UINT>(length, 16), VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT))
	{
		ib->Release();
		return RGERR_OUTOFVIDEOMEMORY;
	}
	memset(ib->buf.mapped, 0, ib->buf.size);
	*out = ib;
	return RG_OK;
}

HRESULT DeviceVk::CreateTexture(UINT w, UINT h, UINT levels, DWORD usage, RGFORMAT fmt, RGPOOL pool, RGTexture** out, HANDLE*)
{
	auto* t = new TextureVk(this, w, h, levels, usage, fmt, pool);
	if (!t->Init()) { t->Release(); return RGERR_INVALIDCALL; }
	*out = t;
	return RG_OK;
}

HRESULT DeviceVk::CreateDepthStencilSurface(UINT w, UINT h, RGFORMAT fmt, RGMULTISAMPLE_TYPE, DWORD, BOOL, RGSurface** out, HANDLE*)
{
	auto* s = new SurfaceVk(this, SurfaceVk::Kind::DepthStencil);
	s->w = w;
	s->h = h;
	s->fmt = fmt;
	VkFormat vf = fmt == RGFMT_D16 ? VK_FORMAT_D16_UNORM : depthFormat;
	VkFormatProperties fp;
	vkGetPhysicalDeviceFormatProperties(phys, vf, &fp);
	if (!(fp.optimalTilingFeatures & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT)) vf = depthFormat;
	bool stencil = vf != VK_FORMAT_D16_UNORM && vf != VK_FORMAT_D32_SFLOAT;
	if (!CreateImage(s->depth, w, h, 1, vf, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT, VkComponentMapping{}, true))
	{
		s->Release();
		return RGERR_OUTOFVIDEOMEMORY;
	}
	if (!stencil) s->depth.aspect = VK_IMAGE_ASPECT_DEPTH_BIT;
	*out = s;
	return RG_OK;
}

HRESULT DeviceVk::CreateOffscreenPlainSurface(UINT w, UINT h, RGFORMAT fmt, RGPOOL, RGSurface** out, HANDLE*)
{
	auto* s = new SurfaceVk(this, SurfaceVk::Kind::Offscreen);
	s->w = w;
	s->h = h;
	s->fmt = fmt;
	s->memory.assign(LevelSize(fmt, w, h), 0);
	*out = s;
	return RG_OK;
}

HRESULT DeviceVk::CreateVertexDeclaration(const RGVertexElement* elements, RGVertexDeclaration** out)
{
	auto* d = new VertexDeclarationVk();
	for (const RGVertexElement* e = elements; e->Stream != 0xFF; ++e) d->elements.push_back(*e);
	VertexLayout l;
	BuildDeclLayout(d->elements, l);
	d->layoutId = InternLayout(std::move(l));
	*out = d;
	return RG_OK;
}

// ---- state blocks ----

class StateBlockVk final : public RGStateBlock
{
public:
	StateBlockVk(DeviceVk* d) : dev(d) {}
	HRESULT Capture() override { saved = dev->st; return RG_OK; }
	HRESULT Apply() override
	{
		dev->st = saved;
		dev->uboDirty = true;
		dev->viewportDirty = true;
		return RG_OK;
	}
	DeviceVk* dev;
	RenderStateSet saved;
};

HRESULT DeviceVk::CreateStateBlock(RGSTATEBLOCKTYPE, RGStateBlock** out)
{
	auto* sb = new StateBlockVk(this);
	sb->saved = st;
	*out = sb;
	return RG_OK;
}

// ---- queries ----
// Occlusion queries are answered conservatively ("everything passed"): results of
// GPU queries arrive frames later, and the engine only uses them for visibility hints.

class QueryVk final : public RGQuery
{
public:
	HRESULT Issue(DWORD) override { return RG_OK; }
	HRESULT GetData(void* data, DWORD size, DWORD) override
	{
		if (data && size >= sizeof(DWORD)) *static_cast<DWORD*>(data) = 0xFFFFFFFFu;
		return RG_OK;
	}
};

HRESULT DeviceVk::CreateQuery(RGQUERYTYPE type, RGQuery** out)
{
	if (type != RGQUERYTYPE_OCCLUSION) return RGERR_NOTAVAILABLE;
	if (!out) return RG_OK; // D3D9 semantics: a null out pointer only asks whether the query type is supported
	*out = new QueryVk();
	return RG_OK;
}

} // namespace rgvk
