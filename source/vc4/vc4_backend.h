#pragma once
#include "../core/scene.h"
#include <EGL/egl.h>
#include <GLES2/gl2.h>
#include <android/native_window.h>

namespace lura {

struct Vc4Video {
  int fbW = 480;
  int fbH = 320;
  int virtW = 810;
  int virtH = 540;
  bool valid = false;
};

Vc4Video vc4Init(ANativeWindow* window);
void vc4Resize(int w, int h, int& outVirtW, int& outVirtH);
void vc4BeginFrame(const Scene& s);
void vc4SubmitScene(const Scene& s);
extern int g_vc4RawFps;
void vc4EndFrame();
void vc4Shutdown();

} // namespace lura
