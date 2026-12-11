#pragma once

#include <string>
#include "Renderer.h"

_NAMESPACE_REALSPACE2_BEGIN

class RS2
{
public:
	void OnInvalidate();
	void OnRestore();

	// Always true now: there is only the RGfx backend. Kept so that call sites
	// guarding fixed-function/D3D9-style code keep their original shape.
	static constexpr bool UsingGfx() { return true; }

	static RS2& Get();

	Renderer Render;
};

inline auto& GetRS2() { return RS2::Get(); }

inline Renderer& GetRenderer() { return GetRS2().Render; }

_NAMESPACE_REALSPACE2_END
