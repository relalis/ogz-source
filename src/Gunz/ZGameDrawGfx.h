#pragma once

#include "MUtil.h"

class ZGameDrawGfx
{
public:
	ZGameDrawGfx(class ZGame& Game);

	void Draw();
	void OnInvalidate() {}
	void OnRestore() {}

private:
	void DrawScene();

	ZGame& Game;
};