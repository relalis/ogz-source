#pragma once

#include "RNameSpace.h"
#include "MUtil.h"

_NAMESPACE_REALSPACE2_BEGIN

RGPtr<RGVertexShader> CreateVertexShader(const BYTE* Function);
RGPtr<RGPixelShader> CreatePixelShader(const BYTE* Function);

RGPtr<RGVertexShader> CreateVertexShaderFromFile(const char* Filename);
RGPtr<RGPixelShader> CreatePixelShaderFromFile(const char* Filename);

_NAMESPACE_REALSPACE2_END
