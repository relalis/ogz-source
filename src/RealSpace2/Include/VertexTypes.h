#pragma once

#include "GlobalTypes.h"
#include "RGfx.h"

struct ScreenSpaceColorVertex
{
	float x, y, z, rhw;
	u32 color;
};

constexpr u32 ScreenSpaceColorFVF = RGFVF_XYZRHW | RGFVF_DIFFUSE;

struct ScreenSpaceTexVertex
{
	float x, y, z, rhw;
	float tu, tv;
};

constexpr u32 ScreenSpaceTexFVF = RGFVF_XYZRHW | RGFVF_TEX1;

struct ScreenSpaceColorTexVertex
{
	v4 pos;
	u32 color;
	float tu, tv;
};

constexpr u32 ScreenSpaceColorTexFVF = RGFVF_XYZRHW | RGFVF_DIFFUSE | RGFVF_TEX1;

struct WorldSpaceColorVertex
{
	float x, y, z;
	u32 color;
};

constexpr u32 WorldSpaceColorFVF = RGFVF_XYZ | RGFVF_DIFFUSE;

struct WorldSpaceTexVertex
{
	v3 pos;
	float tu, tv;
};

constexpr u32 WorldSpaceTexFVF = RGFVF_XYZ | RGFVF_TEX1;