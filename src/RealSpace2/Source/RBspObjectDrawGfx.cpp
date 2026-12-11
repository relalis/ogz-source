#include "stdafx.h"
#include "RBspObjectDrawGfx.h"
#include "RealSpace2.h"
#include <algorithm>
#include <numeric>
#include "RBspObject.h"
#include "ShaderGlobals.h"
#include "ShaderUtil.h"
#include "RS2.h"
#include "RUtil.h"

_NAMESPACE_REALSPACE2_BEGIN

struct MaterialBatch
{
	int TriangleCount;
	int VertexBase;
	int IndexBase;
};

using namespace rsx;
using IndexType = u32;

RBspObjectDrawGfx::RBspObjectDrawGfx(RBspObject& bsp) : bsp{ bsp }, dev{ RGetDevice() }
{
	CreateShaderStuff();

	if (UsingLighting())
		GetRenderer().UpdateRTs();
}

RBspObjectDrawGfx::RBspObjectDrawGfx(RBspObjectDrawGfx&&) = default;
RBspObjectDrawGfx::~RBspObjectDrawGfx() = default;

void RBspObjectDrawGfx::OnInvalidate(){}
void RBspObjectDrawGfx::OnRestore(){}

void RBspObjectDrawGfx::CreateTextures()
{
	std::unordered_map<std::string, int> TexMap;

	Materials.resize(State.Materials.size());
	for (size_t i{}; i < State.Materials.size(); ++i)
	{
		auto& EluMat = State.Materials[i];

		auto LoadTexture = [&TexMap, this](auto& name) -> int
		{
			if (name.empty())
				return -1;

			// Check if already loaded and use the same index if so.
			{
				auto it = TexMap.find(name);
				if (it != TexMap.end())
					return it->second;
			}

			auto* Tex = RCreateBaseTexture(name.c_str(), RTextureType::Map, true);
			if (!Tex)
			{
				MLog("RBspObjectDrawGfx::CreateTextures -- Failed to load texture %s\n",
					name.c_str());
				return -1;
			}

			TextureMemory.emplace_back(Tex);

			auto idx = TextureMemory.size() - 1;
			TexMap.emplace(std::make_pair(name, idx));
			return idx;
		};

		auto& Mat = Materials[i];
		Mat.Diffuse = LoadTexture(EluMat.tDiffuse);
		Mat.Normal = LoadTexture(EluMat.tNormal);
		Mat.Specular = LoadTexture(EluMat.tSpecular);
		Mat.Opacity = LoadTexture(EluMat.tOpacity);
		Mat.Emissive = LoadTexture(EluMat.tEmissive);
		Mat.AlphaTestValue = EluMat.AlphaTestValue;
		Mat.TwoSided = EluMat.TwoSided;
		Mat.Shininess = EluMat.shininess;
	}
}

static RGPtr<RGVertexDeclaration> CreateUnlitVertexDecl()
{
	RGVertexElement Decl[] = {
		{ 0, 0,     RGDECLTYPE_FLOAT3, RGDECLMETHOD_DEFAULT, RGDECLUSAGE_POSITION, 0 },
		{ 1, 0,     RGDECLTYPE_FLOAT2, RGDECLMETHOD_DEFAULT, RGDECLUSAGE_TEXCOORD, 0 },
		RGDECL_END()
	};
	return CreateVertexDeclaration(Decl);
}

static RGPtr<RGVertexDeclaration> CreateLitVertexDecl()
{
	RGVertexElement Decl[] = {
		{ 0, 0,     RGDECLTYPE_FLOAT3, RGDECLMETHOD_DEFAULT, RGDECLUSAGE_POSITION, 0 },
		{ 1, 0,     RGDECLTYPE_FLOAT2, RGDECLMETHOD_DEFAULT, RGDECLUSAGE_TEXCOORD, 0 },
		{ 2, 0,     RGDECLTYPE_FLOAT3, RGDECLMETHOD_DEFAULT, RGDECLUSAGE_NORMAL,   0 },
		{ 3, 0,     RGDECLTYPE_FLOAT4, RGDECLMETHOD_DEFAULT, RGDECLUSAGE_TANGENT,  0 },
		RGDECL_END()
	};
	return CreateVertexDeclaration(Decl);
}

void RBspObjectDrawGfx::CreateShaderStuff()
{
	UnlitVertexDecl = CreateUnlitVertexDecl();
	LitVertexDecl = CreateLitVertexDecl();
}

template <typename VertexType>
bool CreateVB(RGPtr<RGVertexBuffer>& ptr, size_t VertexCount, u32 FVF)
{
	auto hr = RGetDevice()->CreateVertexBuffer(VertexCount * sizeof(VertexType), 0,
		FVF, RGPOOL_MANAGED,
		MakeWriteProxy(ptr), nullptr);
	if (FAILED(hr))
	{
		MLog("RBspObjectDrawGfx::Create -- Failed to create vertex buffer\n");
		return false;
	}
	return true;
}

bool RBspObjectDrawGfx::CreateBuffers()
{
#define CREATE_VB(x) if (!CreateVB<decltype(EluObjectData{}.Meshes[0].x[0])>(VBs.x, \
		State.TotalVertexCount, GetFVF())) return false;
	CREATE_VB(Positions);
	if (GetRenderer().SupportsDynamicLighting())
	{
		CREATE_VB(TexCoords);
		CREATE_VB(Normals);
		CREATE_VB(Tangents);
	}
#undef CREATE_VB
	
	auto hr = RGetDevice()->CreateIndexBuffer(State.TotalIndexCount * sizeof(IndexType), 0,
		GetD3DFormat<IndexType>(), RGPOOL_MANAGED,
		MakeWriteProxy(IndexBuffer), nullptr);
	if (FAILED(hr))
	{
		MLog("RBspObjectDrawGfx::Create -- Failed to create index buffer\n");
		return false;
	}

	return true;
}

void RBspObjectDrawGfx::CreateBatches()
{
	struct DrawPropStuff
	{
		int Mesh;
		u32 IndexBase;
		u32 Count;
	};

	struct MaterialStuff
	{
		int Data;
		std::vector<DrawPropStuff> DrawProps;
	};

	std::vector<MaterialStuff> MaterialProps;
	MaterialProps.resize(State.Materials.size());

	// Sort draw props per material
	for (size_t DataIndex{}; DataIndex < State.ObjectData.size(); ++DataIndex)
	{
		auto& Data = State.ObjectData[DataIndex];
		for (size_t MeshIndex{}; MeshIndex < Data.Meshes.size(); ++MeshIndex)
		{
			auto& Mesh = Data.Meshes[MeshIndex];
			for (auto& dp : Mesh.DrawProps)
			{
				auto& Mat = MaterialProps[Data.MaterialStart + dp.material];
				Mat.Data = DataIndex;

				Mat.DrawProps.push_back({
					static_cast<int>(MeshIndex),
					dp.indexBase,
					dp.count });

			}
		}
	}

	if (!CreateBuffers())
	{
		MLog("RBspObjectDrawGfx::Create -- Failed to create vertex and index buffers\n");
		return;
	}

	// Lock vertex and index buffers.
	auto Lock = [](auto& Buffer, auto*& Pointer)
	{
		if (FAILED(Buffer->Lock(0, 0, reinterpret_cast<void**>(&Pointer), 0)))
		{
			MLog("Oh no!\n");
			return false;
		}
		return true;
	};
	char* Positions{};
	char* TexCoords{};
	char* Normals{};
	char* Tangents{};
#define LOCK(x) Lock(VBs.x, x)
	LOCK(Positions);
	if (GetRenderer().SupportsDynamicLighting())
	{
		LOCK(TexCoords);
		LOCK(Normals);
		LOCK(Tangents);
	}
#undef LOCK
	IndexType* Indices{}; if (!Lock(IndexBuffer, Indices)) return;

	// Insert transformed vertices for each object into the vertex buffer
	// and keep a list of the offset of each mesh's vertices.

	// Dimensions: [Data][Object][Mesh]
	// TODO: Change this terrible type
	std::vector<std::vector<std::vector<int>>> MeshVertexOffsets;
	MeshVertexOffsets.resize(State.Objects.size());
	int CumulativeVertexBase{};
	for (auto& pair : State.ObjectMap)
	{
		auto& Data = State.ObjectData[pair.first];
		auto& DataOffsets = MeshVertexOffsets[pair.first];
		auto ObjectIndexCount = pair.second.size();
		DataOffsets.resize(ObjectIndexCount);
		for (size_t ObjectListIndex{}; ObjectListIndex < ObjectIndexCount; ++ObjectListIndex)
		{
			auto ObjectIndex = pair.second[ObjectListIndex];
			auto& Object = State.Objects[ObjectIndex];

			auto& MeshOffsets = DataOffsets[ObjectListIndex];
			auto MeshCount = Data.Meshes.size();
			MeshOffsets.resize(MeshCount);
			for (size_t MeshIndex{}; MeshIndex < MeshCount; ++MeshIndex)
			{
				auto& Mesh = Data.Meshes[MeshIndex];
				MeshOffsets[MeshIndex] = CumulativeVertexBase;

				for (size_t i{}; i < Mesh.VertexCount; ++i)
				{
					auto AddVertexData = [&](auto& stream, auto&& val) {
						memcpy(stream, &val, sizeof(val));
						stream += sizeof(val);
					};
					if (!GetRenderer().SupportsDynamicLighting())
					{
						AddVertexData(Positions, Mesh.Positions[i] * Mesh.World * Object.World);
						AddVertexData(Positions, Mesh.TexCoords[i]);
					}
					else
					{
						AddVertexData(Positions, Mesh.Positions[i] * Mesh.World * Object.World);
						AddVertexData(Normals, TransformNormal(Mesh.Normals[i], Mesh.World * Object.World));
						AddVertexData(TexCoords, Mesh.TexCoords[i]);
						v4 tan = Mesh.Tangents[i];
						tan.w = 0;
						tan = Transform(tan, Mesh.World * Object.World);
						tan.w = Mesh.Tangents[i].w;
						AddVertexData(Tangents, tan);
					}
				}
				CumulativeVertexBase += Mesh.VertexCount;
			}
		}
	}

	// Insert indices for each object
	MaterialBatches.resize(State.Materials.size());
	int CumulativeIndexBase{};
	for (size_t MaterialIndex{}; MaterialIndex < Materials.size(); ++MaterialIndex)
	{
		auto& Mat = MaterialProps[MaterialIndex];
		auto& Batch = MaterialBatches[MaterialIndex];

		Batch.TriangleCount = 0;
		Batch.VertexBase = 0;
		Batch.IndexBase = CumulativeIndexBase;

		auto& Data = State.ObjectData[Mat.Data];
		auto& ObjectIndices = State.ObjectMap[Mat.Data];
		assert(!ObjectIndices.empty());

		DMLog("Create indices for material %d\n", MaterialIndex);

		for (size_t ObjectListIndex{}; ObjectListIndex < ObjectIndices.size(); ++ObjectListIndex)
		{
			for (auto& dp : Mat.DrawProps)
			{
				for (size_t i{}; i < dp.Count; ++i)
				{
					for (size_t j{}; j < 3; ++j)
					{
						auto Index = Data.Meshes[dp.Mesh].Indices[dp.IndexBase + i * 3 + j];
						auto VertexOffset = MeshVertexOffsets[Mat.Data][ObjectListIndex][dp.Mesh];
						*Indices = VertexOffset + Index;
						++Indices;
					}
				}

				CumulativeIndexBase += dp.Count * 3;
				Batch.TriangleCount += dp.Count;
			}
		}

		DMLog("Batch: TriangleCount = %d, VertexBase = %d, IndexBase = %d\n",
			Batch.TriangleCount, Batch.VertexBase, Batch.IndexBase);
	}

	DMLog("Added %d vertices, %d indices\n", CumulativeVertexBase, CumulativeIndexBase);

	// Unlock vertex and index buffers.
	VBs.Positions->Unlock(); VBs.TexCoords->Unlock(); VBs.Normals->Unlock(); VBs.Tangents->Unlock(); 
	IndexBuffer->Unlock();

	// Sort materials by state changes.
	auto NumMaterials = MaterialBatches.size();
	NormalMaterialsEnd = OpacityMaterialsEnd = AlphaTestMaterialsEnd = NumMaterials;

	auto SortMaterials = [&](auto Start, auto& End, auto&& Pred)
	{
		for (auto i = Start; i < End; ++i)
		{
			if (!Pred(Materials[i]))
				continue;

			--End;
			auto DestIndex = End;
			std::swap(MaterialBatches[i], MaterialBatches[End]);
			std::swap(Materials[i], Materials[End]);
			--i;
		}
	};

	SortMaterials(0, NormalMaterialsEnd, [](auto& Mat) { return Mat.HasOpacity(); });
	SortMaterials(NormalMaterialsEnd, OpacityMaterialsEnd, [](auto& Mat) { return Mat.HasAlphaTest(); });

	DMLog("NormalMaterialsEnd = %d\n"
		"OpacityMaterialsEnd = %d\n"
		"AlphaTestMaterialsEnd = %d\n",
		NormalMaterialsEnd, OpacityMaterialsEnd, AlphaTestMaterialsEnd);
}

void RBspObjectDrawGfx::Create(rsx::LoaderState && srcState)
{
	Materials.clear();
	TextureMemory.clear();
	MaterialBatches.clear();
	VBs.Positions.reset(); VBs.TexCoords.reset(); VBs.Normals.reset(); VBs.Tangents.reset(); 
	IndexBuffer.reset();
	NormalMaterialsEnd = 0;
	OpacityMaterialsEnd = 0;
	AlphaTestMaterialsEnd = 0;

	State = std::move(srcState);

	CreateTextures();
	CreateShaderStuff();
	CreateBatches();
	
	DMLog("RBspObjectDrawGfx created\n");
}
void RBspObjectDrawGfx::SetWireframeStates()
{
	RGetDevice()->SetTextureStageState(0, RGTSS_COLORARG1, RGTA_TEXTURE);
	RGetDevice()->SetTextureStageState(0, RGTSS_COLOROP, RGTOP_SELECTARG1);
	RGetDevice()->SetTextureStageState(1, RGTSS_COLOROP, RGTOP_DISABLE);
	RGetDevice()->SetTextureStageState(1, RGTSS_ALPHAOP, RGTOP_DISABLE);
	RGetDevice()->SetRenderState(RGRS_FILLMODE, RGFILL_WIREFRAME);
	RGetDevice()->SetRenderState(RGRS_LIGHTING, FALSE);
}

void RBspObjectDrawGfx::SetDefaultStates()
{
	bool Trilinear = RIsTrilinear();

	RGetDevice()->SetSamplerState(0, RGSAMP_MAGFILTER, RGTEXF_LINEAR);
	RGetDevice()->SetSamplerState(0, RGSAMP_MINFILTER, RGTEXF_LINEAR);
	RGetDevice()->SetSamplerState(0, RGSAMP_MIPFILTER, Trilinear ? RGTEXF_LINEAR : RGTEXF_NONE);
	RGetDevice()->SetSamplerState(1, RGSAMP_MAGFILTER, RGTEXF_LINEAR);
	RGetDevice()->SetSamplerState(1, RGSAMP_MINFILTER, RGTEXF_LINEAR);
	RGetDevice()->SetSamplerState(1, RGSAMP_MIPFILTER, Trilinear ? RGTEXF_LINEAR : RGTEXF_NONE);

	RGetDevice()->SetTextureStageState(0, RGTSS_COLORARG1, RGTA_TEXTURE);
	RGetDevice()->SetTextureStageState(0, RGTSS_COLOROP, RGTOP_SELECTARG1);
	RGetDevice()->SetTextureStageState(0, RGTSS_ALPHAOP, RGTOP_SELECTARG1);
	RGetDevice()->SetTextureStageState(0, RGTSS_ALPHAARG1, RGTA_DIFFUSE);

	RGetDevice()->SetTextureStageState(1, RGTSS_COLOROP, RGTOP_DISABLE);
	RGetDevice()->SetTextureStageState(1, RGTSS_ALPHAOP, RGTOP_DISABLE);
}

void RBspObjectDrawGfx::DrawBatch(const MaterialBatch& Mat)
{
	auto hr = RGetDevice()->DrawIndexedPrimitive(
		RGPT_TRIANGLELIST,    // Primitive type
		Mat.VertexBase,        // BaseVertexIndex
		0,                     // MinVertexIndex
		Mat.TriangleCount * 3, // NumVertices
		Mat.IndexBase,         // Start index
		Mat.TriangleCount);    // Primitive count

	assert(SUCCEEDED(hr));
}

template <RBspObjectDrawGfx::MaterialType Type>
void RBspObjectDrawGfx::SetMaterial(Material& Mat)
{
	if (!UsingLighting())
	{
		dev->SetTexture(0, GetTexture(Mat.Diffuse));
		if (Type > Normal)
			dev->SetTexture(1, GetTexture(Mat.Opacity));
		if (Type > Opacity)
			dev->SetRenderState(RGRS_ALPHAREF, Mat.AlphaTestValue);
	}
	else
	{
		int TexIndices[] = { Mat.Diffuse, Mat.Normal, Mat.Specular, Mat.Opacity, Mat.Emissive };
		for (size_t i{}; i < std::size(TexIndices); ++i)
			dev->SetTexture(i, GetTexture(TexIndices[i]));
		SetPSFloat(DeferredShaderConstant::Opacity, Type <= Normal);
		SetPSFloat(DeferredShaderConstant::SpecLevel, Mat.Shininess / 255.f);
	}
}

template <RBspObjectDrawGfx::MaterialType Type>
void RBspObjectDrawGfx::SetPrerenderStates()
{
	switch (Type)
	{
	case Normal:
		dev->SetRenderState(RGRS_ZWRITEENABLE, true);
		dev->SetRenderState(RGRS_ALPHABLENDENABLE, false);
		dev->SetRenderState(RGRS_SRCBLEND, RGBLEND_ONE);
		dev->SetRenderState(RGRS_DESTBLEND, RGBLEND_ZERO);

		dev->SetTextureStageState(0, RGTSS_ALPHAARG1, RGTA_DIFFUSE);
		break;
	case Opacity:
		dev->SetRenderState(RGRS_ZWRITEENABLE, false);
		dev->SetRenderState(RGRS_ALPHABLENDENABLE, true);
		dev->SetRenderState(RGRS_SRCBLEND, RGBLEND_SRCALPHA);
		dev->SetRenderState(RGRS_DESTBLEND, RGBLEND_INVSRCALPHA);

		dev->SetTextureStageState(0, RGTSS_ALPHAARG1, RGTA_TEXTURE);
		dev->SetTextureStageState(0, RGTSS_ALPHAOP, RGTOP_SELECTARG1);

		dev->SetTextureStageState(1, RGTSS_ALPHAARG1, RGTA_CURRENT);
		dev->SetTextureStageState(1, RGTSS_ALPHAOP, RGTOP_SELECTARG1);
		break;
	case AlphaTest:
		dev->SetRenderState(RGRS_ZWRITEENABLE, true);
		// disable alpha test in deferred rendering mode
		// as it is handled in the shader
		dev->SetRenderState(RGRS_ALPHABLENDENABLE, false);
		if (!UsingLighting()) {
			dev->SetRenderState(RGRS_ALPHAFUNC, RGCMP_GREATEREQUAL);
			dev->SetRenderState(RGRS_ALPHATESTENABLE, true);
			dev->SetRenderState(RGRS_ALPHABLENDENABLE, false);

			dev->SetTextureStageState(0, RGTSS_COLOROP, RGTOP_SELECTARG1);
			dev->SetTextureStageState(0, RGTSS_COLORARG1, RGTA_TEXTURE);
			dev->SetTextureStageState(0, RGTSS_ALPHAOP, RGTOP_SELECTARG1);
			dev->SetTextureStageState(0, RGTSS_ALPHAARG1, RGTA_TEXTURE);

			dev->SetTextureStageState(1, RGTSS_COLOROP, RGTOP_SELECTARG1);
			dev->SetTextureStageState(1, RGTSS_COLORARG1, RGTA_CURRENT);
			dev->SetTextureStageState(1, RGTSS_ALPHAOP, RGTOP_SELECTARG1);
			dev->SetTextureStageState(1, RGTSS_ALPHAARG1, RGTA_TEXTURE);
		}
		break;
	}

}

template <RBspObjectDrawGfx::MaterialType Type>
void RBspObjectDrawGfx::RenderMaterials(int StartIndex, int EndIndex)
{
	if (StartIndex == EndIndex)
		return;

	SetPrerenderStates<Type>();

	for (int i = StartIndex; i < EndIndex; ++i)
	{
		auto& Batch = MaterialBatches[i];
		auto& Mat = Materials[i];

		SetMaterial<Type>(Mat);

		if (Mat.TwoSided)
		{
			dev->SetRenderState(RGRS_CULLMODE, RGCULL_NONE);
			DrawBatch(Batch);
			dev->SetRenderState(RGRS_CULLMODE, RGCULL_CCW);
		}
		else
			DrawBatch(Batch);
	}
}

RGTexture* RBspObjectDrawGfx::GetTexture(int Index) const
{
	if (Index == static_cast<u16>(-1))
		return nullptr;

	return TextureMemory[Index].get()->GetTexture();
}

u32 RBspObjectDrawGfx::GetFVF() const
{
	return RGFVF_XYZ | RGFVF_TEX1;
}

bool RBspObjectDrawGfx::UsingLighting() const
{
	return GetRenderer().SupportsDynamicLighting() && bsp.m_bisDrawLightMap;
}

void RBspObjectDrawGfx::SetPrologueStates()
{
	if (bsp.m_bWireframe)
		SetWireframeStates();
	else
		SetDefaultStates();

	// Enable Z-buffer testing and writing.
	RSetWBuffer(true);
	dev->SetRenderState(RGRS_ZWRITEENABLE, true);
	dev->SetRenderState(RGRS_LIGHTING, FALSE);
	dev->SetRenderState(RGRS_ZFUNC, RGCMP_LESSEQUAL);
	// Map triangles are clockwise, so cull counter-clockwise faces.
	dev->SetRenderState(RGRS_CULLMODE, RGCULL_CCW);

	if (!GetRenderer().SupportsDynamicLighting())
	{
		dev->SetStreamSource(0, VBs.Positions.get(), 0, sizeof(SimpleVertex));
	}
	else
	{
		dev->SetStreamSource(0, VBs.Positions.get(), 0, sizeof(v3));
		dev->SetStreamSource(1, VBs.TexCoords.get(), 0, sizeof(v2));
		if (UsingLighting())
		{
			dev->SetStreamSource(2, VBs.Normals.get(), 0, sizeof(v3));
			dev->SetStreamSource(3, VBs.Tangents.get(), 0, sizeof(v4));
		}
	}
	dev->SetIndices(IndexBuffer.get());

	if (!UsingLighting())
	{
		dev->SetFVF(GetFVF());
		dev->SetVertexDeclaration(UnlitVertexDecl.get());
		dev->SetTextureStageState(1, RGTSS_TEXCOORDINDEX, 0);
	}
	else
	{
		dev->SetFVF(0);
		dev->SetVertexDeclaration(LitVertexDecl.get());
	}
}

void RBspObjectDrawGfx::SetEpilogueStates()
{
	// Disable alpha testing
	dev->SetRenderState(RGRS_ALPHAFUNC, RGCMP_ALWAYS);
	dev->SetRenderState(RGRS_ALPHATESTENABLE, false);
	dev->SetTextureStageState(0, RGTSS_ALPHAOP, RGTOP_DISABLE);
	dev->SetTextureStageState(1, RGTSS_ALPHAOP, RGTOP_DISABLE);

	// Disable alpha blending
	dev->SetRenderState(RGRS_ALPHABLENDENABLE, false);
	dev->SetRenderState(RGRS_SRCBLEND, RGBLEND_ONE);
	dev->SetRenderState(RGRS_DESTBLEND, RGBLEND_ZERO);
	dev->SetRenderState(RGRS_ZWRITEENABLE, true);

	// Reset all textures and texture states
	dev->SetTexture(0, nullptr);
	dev->SetTexture(1, nullptr);
	dev->SetTextureStageState(0, RGTSS_COLORARG1, RGTA_TEXTURE);
	dev->SetTextureStageState(0, RGTSS_COLORARG2, RGTA_DIFFUSE);
	dev->SetTextureStageState(0, RGTSS_COLOROP, RGTOP_MODULATE);
	dev->SetTextureStageState(0, RGTSS_ALPHAOP, RGTOP_SELECTARG1);
	dev->SetTextureStageState(0, RGTSS_ALPHAARG2, RGTA_DIFFUSE);
	dev->SetTextureStageState(1, RGTSS_COLOROP, RGTOP_DISABLE);
	dev->SetTextureStageState(1, RGTSS_ALPHAOP, RGTOP_DISABLE);
	dev->SetFVF(RGFVF_XYZ | RGFVF_NORMAL | RGFVF_TEX1);

	// Disable shaders
	dev->SetVertexShader(nullptr);
	dev->SetPixelShader(nullptr);
}

void RBspObjectDrawGfx::Draw()
{
	SetPrologueStates();

	if (UsingLighting())
	{
		GetRenderer().BeginLighting();
	}

	RenderMaterials<Normal>(0, NormalMaterialsEnd);
	RenderMaterials<Opacity>(NormalMaterialsEnd, OpacityMaterialsEnd);
	RenderMaterials<AlphaTest>(OpacityMaterialsEnd, AlphaTestMaterialsEnd);

	// Disable alpha testing
	dev->SetRenderState(RGRS_ALPHAFUNC, RGCMP_ALWAYS);
	dev->SetRenderState(RGRS_ALPHATESTENABLE, false);
	dev->SetTextureStageState(0, RGTSS_ALPHAOP, RGTOP_DISABLE);
	dev->SetTextureStageState(1, RGTSS_ALPHAOP, RGTOP_DISABLE);

	// Disable alpha blending
	dev->SetRenderState(RGRS_ALPHABLENDENABLE, false);
	dev->SetRenderState(RGRS_SRCBLEND, RGBLEND_ONE);
	dev->SetRenderState(RGRS_DESTBLEND, RGBLEND_ZERO);
	dev->SetRenderState(RGRS_ZWRITEENABLE, true);
	dev->SetTextureStageState(0, RGTSS_COLORARG1, RGTA_TEXTURE);
	dev->SetTextureStageState(0, RGTSS_COLORARG2, RGTA_DIFFUSE);
	dev->SetTextureStageState(0, RGTSS_COLOROP, RGTOP_MODULATE);
	dev->SetTextureStageState(0, RGTSS_ALPHAOP, RGTOP_SELECTARG1);
	dev->SetTextureStageState(0, RGTSS_ALPHAARG2, RGTA_DIFFUSE);
	dev->SetTextureStageState(1, RGTSS_COLOROP, RGTOP_DISABLE);
	dev->SetTextureStageState(1, RGTSS_ALPHAOP, RGTOP_DISABLE);

	if (UsingLighting())
	{
		GetRenderer().EndLighting(bsp.StaticMapLightList);
	}

	SetEpilogueStates();
}

void RBspObjectDrawGfx::SetLighting(bool b)
{
	GetRenderer().SetDynamicLights(b);
	GetRenderer().UpdateRTs();
}

_NAMESPACE_REALSPACE2_END
