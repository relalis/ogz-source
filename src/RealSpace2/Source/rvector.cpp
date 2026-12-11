#include "stdafx.h"
#include "rvector.h"
#include "RGfx.h"
#include "RGfx.h"

v3::v3(const RGVector& vec) : x{ vec.x }, y{ vec.y }, z{ vec.z } {}
v3::operator RGVector () const { return{ x, y, z }; }
