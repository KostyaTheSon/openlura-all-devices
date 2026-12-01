#pragma once
#include "../core/scene.h"
#include "../core/demo.h"

extern int g_ndsRawFps;

void ndsInit();
void ndsBeginWorkTimer();
void ndsSubmitScene(const lura::Scene& sc);
void ndsEndFrame();
void ndsUpdateTopHud(const lura::Demo& demo, uint32_t nVerts);
