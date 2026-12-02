#pragma once
#include "../core/scene.h"
#include <gccore.h>

namespace lura {

struct GxVideo {
  int fbW = 640, fbH = 480;
  bool progressive = false;
  bool wide = true;
  float effW = 853.33f;
};

GxVideo gxInit();
void gxBeginFrame(float dt = 1.0f / 60.0f);
void gxSubmitScene(const Scene& s);
void gxEndFrame();
void gxSetCursor(float fx, float fy, bool visible);
void gxBeginWorkTimer();

} // namespace lura

extern volatile int g_wiiRawFps;
extern "C" void gxRestoreState();
extern "C" void gxTevStepParticles(void* rawPts, int count, float dt);
