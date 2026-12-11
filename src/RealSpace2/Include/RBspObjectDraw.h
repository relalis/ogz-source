#pragma once

#include "RBspObjectDrawGfx.h"
#include "RNameSpace.h"
#include "RealSpace2.h"

_NAMESPACE_REALSPACE2_BEGIN

// The renderer used to be selected at runtime (D3D9 or the old Vulkan port).
// There is now a single backend, the RGfx device layer (Vulkan / MoltenVK).
using RBspObjectDraw = RBspObjectDrawGfx;

_NAMESPACE_REALSPACE2_END
