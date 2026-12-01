#pragma once
#include <gccore.h>
#include "../core/scene.h"
#include "../core/tess.h"

void gxTessInit();
void gxTessDrawRadialBatch(const lura::SceneVertex* verts, u32 count);
void gxTessDrawBezierBatch(const lura::SceneVertex* verts, u32 count);
