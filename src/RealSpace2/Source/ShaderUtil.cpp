#include "stdafx.h"
#include "RealSpace2.h"
#include "MUtil.h"
#include "MFile.h"

using namespace RealSpace2;

_NAMESPACE_REALSPACE2_BEGIN

template <typename T, typename fn_t>
static RGPtr<T> CreateShader(const DWORD* Function, fn_t CreateShaderFunc)
{
	RGPtr<T> Shader;
	auto hr = (RGetDevice()->*CreateShaderFunc)(Function, MakeWriteProxy(Shader));
	if (FAILED(hr))
	{
		MLog("Failed to create shader! Error code = %d\n", hr);
		return nullptr;
	}

	return Shader;
}

RGPtr<RGVertexShader> CreateVertexShader(const BYTE* Function) {
	return CreateShader<RGVertexShader>(reinterpret_cast<const DWORD*>(Function), &RGDevice::CreateVertexShader);
}
RGPtr<RGPixelShader> CreatePixelShader(const BYTE* Function) {
	return CreateShader<RGPixelShader>(reinterpret_cast<const DWORD*>(Function), &RGDevice::CreatePixelShader);
}
template <typename T, typename fn_t>
static RGPtr<T> CreateShaderFromFile(const char* Filename, fn_t CreateShaderFunc)
{
	MFile::File File{ Filename };

	const auto Size64 = File.size();
	assert(Size64 <= (std::numeric_limits<size_t>::max)());
	const auto Size = static_cast<size_t>(Size64);

	auto Buffer = std::make_unique<char[]>(Size);
	File.read(Buffer.get(), Size);

	auto Function = reinterpret_cast<const DWORD*>(Buffer.get());

	return CreateShader<T>(Function, CreateShaderFunc);
}

RGPtr<RGVertexShader> CreateVertexShaderFromFile(const char* Filename) {
	return CreateShaderFromFile<RGVertexShader>(Filename, &RGDevice::CreateVertexShader);
}
RGPtr<RGPixelShader> CreatePixelShaderFromFile(const char* Filename) {
	return CreateShaderFromFile<RGPixelShader>(Filename, &RGDevice::CreatePixelShader);
}

_NAMESPACE_REALSPACE2_END