#include <array>
#include <cstring>
/* tess.h — geometry toolkit: the replacement for the SVG rasterizer.
 *
 * SVG feature            -> GX technique
 * ---------------------     -------------------------------------------------
 * stroke, round cap/join  -> ribbon TRIANGLE_STRIP + join/cap TRIANGLE_FANs
 * fill (closed path)      -> TRIANGLE_FAN from interior point
 * <radialGradient> (CSS   -> concentric TRIANGLE_FAN/STRIP rings with
 *  aura/blush stops)         per-vertex RGBA (stop alphas baked in) — the
 *                            Flipper's color interpolation does the gradient
 * Catmull-Rom smoothing   -> cubic bezier sampling (same control-point math
 *  (smoothClosed/Open)       as face.js: c1 = p1+(p2-p0)/6, c2 = p2-(p3-p1)/6)
 */
#pragma once
#include <cmath>
#include "scene.h"

#if defined(OPENLURA_NDS)
inline float ndsFastInvSqrt(float x) {
  if (x <= 1e-12f) return 0.0f;
  float xhalf = 0.5f * x;
  int i;
  std::memcpy(&i, &x, sizeof(i));
  i = 0x5f3759df - (i >> 1);
  float y;
  std::memcpy(&y, &i, sizeof(y));
  return y * (1.5f - xhalf * y * y);
}
inline float ndsFastSin(float rad) {
  static std::array<float, 256> lut;
  static bool init = false;
  if (!init) {
    for (int k = 0; k < 256; ++k) lut.at(k) = sinf((float)k * (6.283185307f / 256.0f));
    init = true;
  }
  int idx = (int)(rad * (256.0f / 6.283185307f)) & 255;
  return lut.at(idx);
}
inline float ndsFastCos(float rad) { return ndsFastSin(rad + 1.570796327f); }
inline float ndsFastSqrt(float x) { return (x > 1e-12f) ? (x * ndsFastInvSqrt(x)) : 0.0f; }
inline float ndsFastExp(float x) {
  // Fast Pade approximation for exp(x), especially accurate for spring damping x <= 0
  if (x < -10.0f) return 0.0f;
  if (x > 10.0f) return 22026.0f;
  float ax = (x < 0.0f) ? -x : x;
  float d = 1.0f + ax * (1.0f + ax * (0.48f + 0.16f * ax));
  return (x < 0.0f) ? (1.0f / d) : d;
}
inline float ndsFastAtan2(float y, float x) {
  float ay = fabsf(y) + 1e-10f;
  float r, angle;
  if (x >= 0.0f) {
    r = (x - ay) / (x + ay);
    angle = 0.78539816f - 0.78539816f * r;
  } else {
    r = (x + ay) / (ay - x);
    angle = 2.35619449f - 0.78539816f * r;
  }
  return (y < 0.0f) ? -angle : angle;
}
#endif

namespace lura {

struct Vec2 { float x, y; };
inline Vec2 v2(float x, float y) { return {x, y}; }
inline Vec2 vadd(Vec2 a, Vec2 b) { return {a.x + b.x, a.y + b.y}; }
inline Vec2 vsub(Vec2 a, Vec2 b) { return {a.x - b.x, a.y - b.y}; }
inline Vec2 vmul(Vec2 a, float k) { return {a.x * k, a.y * k}; }
inline float vlen(Vec2 a) { return sqrtf(a.x * a.x + a.y * a.y); }
inline Vec2 vnorm(Vec2 a) {
#if defined(OPENLURA_WII)
  float l2 = a.x * a.x + a.y * a.y;
  if (l2 <= 1e-18f) return v2(0, 0);
  float est;
  asm volatile ("frsqrte %0, %1" : "=f"(est) : "f"(l2));
  float inv = est * (1.5f - 0.5f * l2 * est * est);
  return {a.x * inv, a.y * inv};
#else
  float l = vlen(a); return l > 1e-9f ? vmul(a, 1 / l) : v2(0, 0);
#endif
}

// 2D affine transform (SVG translate/rotate/scale semantics, degrees, y-down)
struct Mat2 { float a, b, c, d, tx, ty; };  // [a c tx; b d ty]
Mat2 matIdentity();
Mat2 matMul(const Mat2& m, const Mat2& n);   // m ∘ n (m applied after n)
Mat2 matTranslate(float x, float y);
Mat2 matRotateDeg(float deg);
Mat2 matScale(float sx, float sy);
Vec2 matApply(const Mat2& m, Vec2 p);

// --------------------------------------------------------------- splines
// Sample the closed Catmull-Rom contour exactly like smoothClosed() in JS:
// n input points -> out (n*SUB cubic samples, closed). Returns count.
int sampleClosedCR(const Vec2* pts, int n, Vec2* out, int sub = 4);
// smoothOpen(): n points -> ((n-1)*sub + 1) samples.
int sampleOpenCR(const Vec2* pts, int n, Vec2* out, int sub = 4);
// Single cubic bezier p0..p3 sampled (0,1].
void sampleCubic(Vec2 p0, Vec2 c1, Vec2 c2, Vec2 p1, int steps, Vec2* out, int& oi);
// Quadratic (lashes): M root Q ctrl tip.
int sampleQuad(Vec2 p0, Vec2 c1, Vec2 p1, int steps, Vec2* out);

// --------------------------------------------------------------- strokes
// Polyline stroke with round caps (open) / round joins, width w.
// Emits TRIANGLE_STRIP ribbons + TRIANGLE_FAN caps/joins into the scene.
void strokePath(Scene& s, const Vec2* pts, int n, bool closed, float w, RGBA col);

// Convenience: stroke a pre-sampled shape (ShapeId from lura_shapes.h),
// transformed by m, width scaled by `wScale` (SVG transform scales strokes).
void strokeShape(Scene& s, int shapeId, const Mat2& m, RGBA col, float wScale = 1.0f);
// Fill a shape's subpaths (fan from interior point), transformed.
void fillShape(Scene& s, int shapeId, const Mat2& m, RGBA col);

// Fill the region between two x-aligned curves (mouth interior):
// top[0..n-1] left→right, bot[0..n-1] left→right. Emits a TRIANGLE_STRIP.
void fillBetween(Scene& s, const Vec2* top, const Vec2* bot, int n, RGBA col);

// --------------------------------------------------------------- gradients
struct GradStop { float t, a; };  // offset 0..1, alpha 0..1
// Radial gradient ellipse (SVG radialGradient + CSS stop-opacities) rendered
// as rings of Gouraud-colored triangles — hardware-interpolated gradient.
void radialGradient(Scene& s, float cx, float cy, float rx, float ry,
                    RGBA color, const GradStop* stops, int nStops,
                    float opacity, int rings = 12, int segs = 40);

float gradAlpha(const GradStop* stops, int n, float t);

} // namespace lura
