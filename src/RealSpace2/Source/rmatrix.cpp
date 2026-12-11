#include "stdafx.h"
#include "rmatrix.h"

rmatrix::rmatrix(const RGMatrix& mat) {
	memcpy(m, mat.m, sizeof(rmatrix));
	static_assert(sizeof(rmatrix) == sizeof(RGMatrix), "Wrong rmatrix size");
}

rmatrix::operator RGMatrix* () { return reinterpret_cast<RGMatrix*>(&_11); }
rmatrix::operator const RGMatrix* () const { return reinterpret_cast<const RGMatrix*>(&_11); }