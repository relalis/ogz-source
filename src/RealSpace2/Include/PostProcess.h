#pragma once

#include "RUtil.h"
#include <vector>

_NAMESPACE_REALSPACE2_BEGIN

struct PostProcessEffect
{
	bool Active{};
	const char* Name{};
	std::vector<ShaderPair> Shaders;
};

class PostProcessManager
{
public:
	void Begin();
	void End();

	void OnInvalidate();
	void OnRestore();

	void AddEffect(PostProcessEffect&& Effect) { Effects.emplace_back(std::move(Effect)); }
	bool EnableEffect(const char* Name, bool Enable);

private:
	void Init();
	void CreateFrameBuffers();

	bool Initialized{};

	std::vector<PostProcessEffect> Effects;

	std::array<RGPtr<RGTexture>, 2> RTs;
	std::array<RGPtr<RGSurface>, 2> RTSurfaces;
	RGPtr<RGSurface> OrigRenderTarget;
};

_NAMESPACE_REALSPACE2_END
