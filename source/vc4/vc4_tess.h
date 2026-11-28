#pragma once
#include "../core/tess.h"

namespace lura {
struct GpuRadialCmd {
  float cx, cy, rx, ry;
  float r, g, b, a;
  float t0, a0, t1, a1, t2, a2, t3, a3;
};
extern bool g_vc4UseGpuQuad;
void vc4TessReset();
void vc4TessSetTime(float t);
void vc4TessSpawnParticle(float x0, float y0, float vx, float vy, float g, float wave,
                          float rot0, float vr, float birthTime, float life, float s,
                          float a0, bool orbit, int kind, int shape);
void vc4TessPushQuad(float x0, float y0, float x1, float y1, float x2, float y2, float w, RGBA col);
void vc4TessTransform(float sx, float sy, float tx, float ty);
void vc4TessFlushBack(int virtW, int virtH);
void vc4TessFlushFront(int virtW, int virtH);
void vc4TessInitGL();
} // namespace lura
