#pragma once

#include "RealSpace2.h"
#include "MUtil.h"
#include <type_traits>

using ShaderPair = std::pair<RGPtr<RGVertexShader>, RGPtr<RGPixelShader>>;
using ShaderRefPair = std::pair<const RGPtr<RGVertexShader>&, const RGPtr<RGPixelShader>&>;

inline void DisableShaders()
{
	RGetDevice()->SetVertexShader(nullptr);
	RGetDevice()->SetPixelShader(nullptr);
}

inline ShaderPair SaveAndDisableShaders()
{
	RGPtr<RGVertexShader> PrevVS;
	RGetDevice()->GetVertexShader(MakeWriteProxy(PrevVS));
	RGPtr<RGPixelShader> PrevPS;
	RGetDevice()->GetPixelShader(MakeWriteProxy(PrevPS));

	DisableShaders();

	return{ std::move(PrevVS), std::move(PrevPS) };
}

inline void SetShaders(const ShaderPair& Shaders)
{
	RGetDevice()->SetVertexShader(Shaders.first.get());
	RGetDevice()->SetPixelShader(Shaders.second.get());
}

inline void SetShaders(const ShaderRefPair& Shaders)
{
	RGetDevice()->SetVertexShader(Shaders.first.get());
	RGetDevice()->SetPixelShader(Shaders.second.get());
}

template <typename T> constexpr RGFORMAT GetD3DFormat();
template <>	constexpr RGFORMAT GetD3DFormat<u16>() { return RGFMT_INDEX16; }
template <> constexpr RGFORMAT GetD3DFormat<u32>() { return RGFMT_INDEX32; }

template <size_t size>
auto CreateVertexDeclaration(const RGVertexElement(&Decl)[size])
{
	RGPtr<RGVertexDeclaration> ptr;
	RGetDevice()->CreateVertexDeclaration(Decl, MakeWriteProxy(ptr));
	return ptr;
}