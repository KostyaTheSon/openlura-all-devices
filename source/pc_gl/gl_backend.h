#pragma once
#include "scene.h"
namespace lura {
bool glBackendInit(int width, int height);
void glBackendResize(int width, int height);
void glBackendRender(const Scene& scene);
void glBackendShutdown();
}
