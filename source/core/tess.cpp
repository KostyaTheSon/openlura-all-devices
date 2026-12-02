/* tess.cpp — stroke/gradient tessellation. See tess.h for the SVG→GX map.
 *
 * Stroke strategy (alpha-exact: no gaps, no double-blended overlaps):
 *  - gentle joins (turn <= ~100°): miter point keeps ONE continuous triangle
 *    strip (exact intersection of offset edges);
 *  - sharp joins: strip splits; round join emitted as a TRIANGLE_FAN sector
 *    of angle θ on the outer side (= SVG stroke-linejoin:"round");
 *  - open ends: round caps as half-disc fans (stroke-linecap:"round").
 * Closed contours are unwrapped starting at a non-sharp point so the seam is
 * an ordinary miter join.
 */
#include "tess.h"
#include "lura_shapes.h"
#include <cmath>
#include <cstdlib>

#include <array>
#if defined(OPENLURA_NDS)
#include <nds/ndstypes.h>
#define sinf ndsFastSin
#define cosf ndsFastCos
#define atan2f ndsFastAtan2
#define sqrtf ndsFastSqrt
#endif

namespace lura {

static const float PI_ = 3.14159265358979323846f;

// ---------------------------------------------------------------- matrices
Mat2 matIdentity() { return {1, 0, 0, 1, 0, 0}; }
Mat2 matTranslate(float x, float y) { return {1, 0, 0, 1, x, y}; }
Mat2 matRotateDeg(float deg) {
  float a = deg * PI_ / 180.0f, c = cosf(a), s = sinf(a);
  return {c, s, -s, c, 0, 0};
}
Mat2 matScale(float sx, float sy) { return {sx, 0, 0, sy, 0, 0}; }
Mat2 matMul(const Mat2& m, const Mat2& n) { // apply n first, then m
  return {m.a * n.a + m.c * n.b, m.b * n.a + m.d * n.b,
          m.a * n.c + m.c * n.d, m.b * n.c + m.d * n.d,
          m.a * n.tx + m.c * n.ty + m.tx, m.b * n.tx + m.d * n.ty + m.ty};
}
Vec2 matApply(const Mat2& m, Vec2 p) {
  return {m.a * p.x + m.c * p.y + m.tx, m.b * p.x + m.d * p.y + m.ty};
}
static float matUniformScale(const Mat2& m) {
  float det = m.a * m.d - m.b * m.c;
  return sqrtf(fabsf(det));
}

// ---------------------------------------------------------------- splines
void sampleCubic(Vec2 p0, Vec2 c1, Vec2 c2, Vec2 p1, int steps, Vec2* out, int& oi) {
#if defined(OPENLURA_NDS)
  if (steps > 2) steps = 2;
#elif defined(OPENLURA_TIZEN) || defined(OPENLURA_VC4) || defined(OPENLURA_UEFI) || defined(OPENLURA_WII)
  if (steps > 4) steps = (steps + 1) / 2;
#endif
  for (int s = 0; s < steps; s++) {
    float t = (float)s / (float)steps, u = 1 - t;
    float a = u * u * u, b = 3 * u * u * t, c = 3 * u * t * t, d = t * t * t;
    out[oi++] = {a * p0.x + b * c1.x + c * c2.x + d * p1.x,
                 a * p0.y + b * c1.y + c * c2.y + d * p1.y};
  }
}

// Catmull-Rom via the exact cubic control points face.js uses:
//   c1 = p1 + (p2-p0)/6, c2 = p2 - (p3-p1)/6
int sampleClosedCR(const Vec2* pts, int n, Vec2* out, int sub) {
  int oi = 0;
  for (int i = 0; i < n; i++) {
    Vec2 p0 = pts[(i - 1 + n) % n], p1 = pts[i], p2 = pts[(i + 1) % n], p3 = pts[(i + 2) % n];
    Vec2 c1 = {p1.x + (p2.x - p0.x) / 6.0f, p1.y + (p2.y - p0.y) / 6.0f};
    Vec2 c2 = {p2.x - (p3.x - p1.x) / 6.0f, p2.y - (p3.y - p1.y) / 6.0f};
    sampleCubic(p1, c1, c2, p2, sub, out, oi);
  }
  return oi; // n*sub samples, closed loop (consumer wraps i -> 0)
}

int sampleOpenCR(const Vec2* pts, int n, Vec2* out, int sub) {
  int oi = 0;
  for (int i = 0; i < n - 1; i++) {
    Vec2 p0 = pts[i > 0 ? i - 1 : 0];
    Vec2 p1 = pts[i], p2 = pts[i + 1];
    Vec2 p3 = pts[i + 2 < n ? i + 2 : n - 1];
    Vec2 c1 = {p1.x + (p2.x - p0.x) / 6.0f, p1.y + (p2.y - p0.y) / 6.0f};
    Vec2 c2 = {p2.x - (p3.x - p1.x) / 6.0f, p2.y - (p3.y - p1.y) / 6.0f};
    sampleCubic(p1, c1, c2, p2, sub, out, oi);
  }
  out[oi++] = pts[n - 1];
  return oi; // (n-1)*sub + 1
}

int sampleQuad(Vec2 p0, Vec2 c1, Vec2 p1, int steps, Vec2* out) {
#if defined(OPENLURA_TIZEN) || defined(OPENLURA_VC4) || defined(OPENLURA_UEFI) || defined(OPENLURA_WII) || defined(OPENLURA_NDS)
  if (steps > 3) steps = (steps + 1) / 2;
#endif
  out[0] = p0;
  for (int s = 1; s <= steps; s++) {
    float t = (float)s / (float)steps, u = 1 - t;
    out[s] = {u * u * p0.x + 2 * u * t * c1.x + t * t * p1.x,
              u * u * p0.y + 2 * u * t * c1.y + t * t * p1.y};
  }
  return steps + 1;
}

// ---------------------------------------------------------------- stroke
static inline Vec2 perp(Vec2 d) { return {-d.y, d.x}; }

// Round cap: half-disc fan sharing exact ribbon endpoints (zero pinhole, zero double-alpha seam).
static void emitCap(Scene& s, Vec2 p, Vec2 dir, float w2, RGBA col, Vec2 eL = {0,0}, Vec2 eR = {0,0}, bool hasEnds = false) {
#if defined(OPENLURA_NDS)
  const int SEG = 4;
  Vec2 n = perp(dir);
  Vec2 e0 = hasEnds ? eL : vadd(p, vmul(n, w2));
  Vec2 e1 = hasEnds ? eR : vsub(p, vmul(n, w2));
  float ad = ndsFastAtan2(dir.y, dir.x);
  if (!s.begin(PRIM_TRI_FAN, SEG + 2)) return;
  s.vert(p.x, p.y, col.r, col.g, col.b, col.a);
  s.vert(e0.x, e0.y, col.r, col.g, col.b, col.a);
  for (int i = 1; i < SEG; ++i) {
    float ang = ad + PI_ * 0.5f - PI_ * ((float)i / SEG);
    s.vert(p.x + ndsFastCos(ang) * w2, p.y + ndsFastSin(ang) * w2, col.r, col.g, col.b, col.a);
  }
  s.vert(e1.x, e1.y, col.r, col.g, col.b, col.a);
  s.end();
#else
#if defined(OPENLURA_TIZEN) || defined(OPENLURA_VC4) || defined(OPENLURA_UEFI) || defined(OPENLURA_WII)
  const int SEG = 5;
#else
  const int SEG = 7;
#endif
  Vec2 n = perp(dir);
  Vec2 e0 = hasEnds ? eL : vadd(p, vmul(n, w2));
  Vec2 e1 = hasEnds ? eR : vsub(p, vmul(n, w2));
  float ad = atan2f(dir.y, dir.x);
  if (!s.begin(PRIM_TRI_FAN, SEG + 2)) return;
  s.vert(p.x, p.y, col.r, col.g, col.b, col.a);
  s.vert(e0.x, e0.y, col.r, col.g, col.b, col.a);
  for (int i = 1; i < SEG; i++) {
    float ang = ad + PI_ * 0.5f - PI_ * ((float)i / SEG);
    s.vert(p.x + cosf(ang) * w2, p.y + sinf(ang) * w2, col.r, col.g, col.b, col.a);
  }
  s.vert(e1.x, e1.y, col.r, col.g, col.b, col.a);
  s.end();
#endif
}

#if !defined(OPENLURA_NDS)
// Round join sector sharing exact miter endpoints (zero pinhole, zero double-alpha seam).
static void emitJoinFan(Scene& s, Vec2 p, Vec2 nIn, Vec2 nOut, float cross, float w2, RGBA col) {
  float sgn = cross > 0 ? -1.0f : 1.0f; // outer side
  Vec2 oIn = vmul(nIn, w2 * sgn), oOut = vmul(nOut, w2 * sgn);
  Vec2 e0 = vadd(p, oIn), e1 = vadd(p, oOut);
  float a0 = atan2f(oIn.y, oIn.x), a1 = atan2f(oOut.y, oOut.x);
  float da = a1 - a0;
  while (da > PI_) da -= 2 * PI_;
  while (da < -PI_) da += 2 * PI_;
  int steps = (int)(fabsf(da) / 0.30f) + 1;
#if defined(OPENLURA_TIZEN) || defined(OPENLURA_VC4) || defined(OPENLURA_UEFI) || defined(OPENLURA_WII) || defined(OPENLURA_NDS)
  steps = (steps + 1) / 2;
  if (steps > 12) steps = 12;
#else
  if (steps > 24) steps = 24;
#endif
  if (!s.begin(PRIM_TRI_FAN, steps + 2)) return;
  s.vert(p.x, p.y, col.r, col.g, col.b, col.a);
  s.vert(e0.x, e0.y, col.r, col.g, col.b, col.a);
  for (int k = 1; k < steps; k++) {
    float a = a0 + da * ((float)k / steps);
    s.vert(p.x + cosf(a) * w2, p.y + sinf(a) * w2, col.r, col.g, col.b, col.a);
  }
  s.vert(e1.x, e1.y, col.r, col.g, col.b, col.a);
  s.end();
}

#endif

void strokePath(Scene& s, const Vec2* ptsIn, int nIn, bool closed, float w, RGBA col) {
#if defined(OPENLURA_NDS)
  if (nIn < 2 || w <= 0.02f || col.a == 0) return;
  float w2 = w * 0.5f;
  static std::array<Vec2, 512> pBuf, nrm;
  if (nIn > 512) nIn = 512;
  int n = 0;
  for (int i = 0; i < nIn; ++i) {
    Vec2 pt = *(ptsIn + i);
    if (n == 0 || vlen(vsub(pt, pBuf.at(n - 1))) > 1e-3f) pBuf.at(n++) = pt;
  }
  if (closed && n > 1 && vlen(vsub(pBuf.at(0), pBuf.at(n - 1))) <= 1e-3f) n--;
  if (n < 2) return;

  int segs = closed ? n : (n - 1);
  for (int i = 0; i < segs; ++i) {
    Vec2 d = vnorm(vsub(pBuf.at((i + 1) % n), pBuf.at(i)));
    nrm.at(i) = {-d.y, d.x};
  }

  bool inStrip = false;
  auto pushPair = [&](Vec2 L, Vec2 R) {
    if (!inStrip) {
      if (!s.begin(PRIM_TRI_STRIP, (n + 2) * 2)) return;
      inStrip = true;
    }
    s.vert(L.x, L.y, col.r, col.g, col.b, col.a);
    s.vert(R.x, R.y, col.r, col.g, col.b, col.a);
  };
  auto flushStrip = [&]() { if (inStrip) { s.end(); inStrip = false; } };

  for (int i = 0; i < n; ++i) {
    Vec2 p = pBuf.at(i);
    if (!closed && (i == 0 || i == n - 1)) {
      Vec2 nr = (i == 0) ? nrm.at(0) : nrm.at(segs - 1);
      pushPair({p.x + nr.x * w2, p.y + nr.y * w2}, {p.x - nr.x * w2, p.y - nr.y * w2});
      continue;
    }
    Vec2 n0 = nrm.at((i - 1 + segs) % segs), n1 = nrm.at(i);
    float turn = n0.x * n1.x + n0.y * n1.y;
    if (turn < -0.5f) {
      // Split ribbon cleanly at sharp corner (e.g. closed mouth corners) so no square miter spike forms
      pushPair({p.x + n0.x * w2, p.y + n0.y * w2}, {p.x - n0.x * w2, p.y - n0.y * w2});
      flushStrip();
      Vec2 dIn = {-n0.y, n0.x}, dOut = {-n1.y, n1.x};
      Vec2 bis = vnorm(vsub(dIn, dOut));
      emitCap(s, p, (bis.x != 0 || bis.y != 0) ? bis : dIn, w2, col);
      pushPair({p.x + n1.x * w2, p.y + n1.y * w2}, {p.x - n1.x * w2, p.y - n1.y * w2});
    } else {
      Vec2 m = {n0.x + n1.x, n0.y + n1.y};
      float len2 = m.x * m.x + m.y * m.y;
      float scale = w2;
      if (len2 > 1e-6f) {
        float inv = ndsFastInvSqrt(len2);
        m.x *= inv; m.y *= inv;
        float dot = m.x * n1.x + m.y * n1.y;
        if (dot > 0.45f) scale = w2 / dot;
      } else {
        m = n1;
      }
      pushPair({p.x + m.x * scale, p.y + m.y * scale}, {p.x - m.x * scale, p.y - m.y * scale});
    }
  }
  if (closed) {
    Vec2 p0 = pBuf.at(0);
    Vec2 n0 = nrm.at(segs - 1), n1 = nrm.at(0);
    float turn = n0.x * n1.x + n0.y * n1.y;
    if (turn < -0.5f) {
      pushPair({p0.x + n0.x * w2, p0.y + n0.y * w2}, {p0.x - n0.x * w2, p0.y - n0.y * w2});
      flushStrip();
      Vec2 dIn = {-n0.y, n0.x}, dOut = {-n1.y, n1.x};
      Vec2 bis = vnorm(vsub(dIn, dOut));
      emitCap(s, p0, (bis.x != 0 || bis.y != 0) ? bis : dIn, w2, col);
    } else {
      Vec2 m = vnorm(vadd(n0, n1));
      float dot = m.x * n1.x + m.y * n1.y;
      float scale = (dot > 0.45f) ? (w2 / dot) : w2;
      pushPair({p0.x + m.x * scale, p0.y + m.y * scale}, {p0.x - m.x * scale, p0.y - m.y * scale});
      flushStrip();
    }
  } else {
    flushStrip();
    Vec2 d0 = {-nrm.at(0).y, nrm.at(0).x};
    Vec2 d1 = {-nrm.at(segs - 1).y, nrm.at(segs - 1).x};
    Vec2 p0 = pBuf.at(0), pN = pBuf.at(n - 1);
    Vec2 l0 = {p0.x + nrm.at(0).x * w2, p0.y + nrm.at(0).y * w2};
    Vec2 r0 = {p0.x - nrm.at(0).x * w2, p0.y - nrm.at(0).y * w2};
    Vec2 lN = {pN.x + nrm.at(segs - 1).x * w2, pN.y + nrm.at(segs - 1).y * w2};
    Vec2 rN = {pN.x - nrm.at(segs - 1).x * w2, pN.y - nrm.at(segs - 1).y * w2};
    emitCap(s, p0, d0, w2, col, r0, l0, true);
    emitCap(s, pN, {-d1.x, -d1.y}, w2, col, lN, rN, true);
  }
#else
  if (nIn < 2 || w <= 0.02f || col.a == 0) return;
  float w2 = w * 0.5f;

  // dedupe consecutive near-identical points (folded special-shape contours)
#if defined(OPENLURA_NDS)
  static Vec2 pts[2200];
#else
  Vec2 pts[2200];
#endif
  if (nIn > 2200) nIn = 2200;
  int n = 0;
  for (int i = 0; i < nIn; i++)
    if (n == 0 || vlen(vsub(ptsIn[i], pts[n - 1])) > 1e-3f) pts[n++] = ptsIn[i];
  if (closed && n > 1 && vlen(vsub(pts[0], pts[n - 1])) <= 1e-3f) n--;
  if (n < 2) return;

  const float SHARP_DOT = 0.55f; // cos(100°): turn beyond → round-join fan
  int segs = closed ? n : n - 1;

  auto segDir = [&](int i) { return vnorm(vsub(pts[(i + 1) % n], pts[i])); };
  auto classify = [&](int i) { // turn at point i (between seg i-1 and seg i)
    Vec2 dIn = segDir((i - 1 + segs) % segs), dOut = segDir(i);
    return dIn.x * dOut.x + dIn.y * dOut.y;
  };

  // linearize closed loops from a non-sharp point so the seam is a plain miter
#if defined(OPENLURA_NDS)
  static Vec2 q[2300];
#else
  Vec2 q[2300];
#endif
  int qn;
  bool closedUnwrapped = false;
  if (closed) {
    int k = -1;
    for (int i = 0; i < n; i++)
      if (classify(i) > SHARP_DOT) { k = i; break; }
    if (k >= 0) {
      for (int i = 0; i <= n; i++) q[i] = pts[(k + i) % n];
      qn = n + 1;
      closedUnwrapped = true;
    } else {
      for (int i = 0; i <= n + 1; i++) q[i] = pts[i % n];
      qn = n + 2;
    }
  } else {
    for (int i = 0; i <= n + 1; i++) q[i] = pts[i % n];
    qn = n;
  }
  // segments of the linear sequence
  int qs = qn - 1;
  if (qs < 1) return;
  auto qdir = [&](int i) { return vnorm(vsub(q[i + 1], q[i])); };

  bool inStrip = false;
  auto stripTo = [&](Vec2 L, Vec2 R) -> bool {
    if (!inStrip) {
      if (!s.begin(PRIM_TRI_STRIP, 2 * (qs + 2))) return false;
      inStrip = true;
    }
    s.vert(L.x, L.y, col.r, col.g, col.b, col.a);
    s.vert(R.x, R.y, col.r, col.g, col.b, col.a);
    return true;
  };
  auto endStrip = [&]() { if (inStrip) { s.end(); inStrip = false; } };

  // start
  {
    Vec2 d0 = qdir(0), n0 = perp(d0);
    if (closedUnwrapped) {
      // seam point q[0]==q[qs]: miter between last and first segment
      Vec2 dIn = vnorm(vsub(q[0], q[qs - 1])), dOut = d0;
      Vec2 nIn = perp(dIn);
      Vec2 nB = vnorm(vadd(nIn, perp(dOut)));
      float ch = nB.x * nIn.x + nB.y * nIn.y;
      if (ch < 0.25f) ch = 0.25f;
      float off = w2 / ch; if (off > w2 * 4.0f) off = w2 * 4.0f;
      if (!stripTo(vadd(q[0], vmul(nB, off)), vsub(q[0], vmul(nB, off)))) return;
    } else {
      emitCap(s, q[0], vmul(d0, -1), w2, col);
      if (!stripTo(vadd(q[0], vmul(n0, w2)), vsub(q[0], vmul(n0, w2)))) return;
    }
  }

  // joins at q[1..qs-1]
  for (int i = 0; i < qs - 1; i++) {
    int j = i + 1;
    Vec2 dIn = qdir(i), dOut = qdir(j);
    Vec2 nIn = perp(dIn), nOut = perp(dOut);
    float dot = dIn.x * dOut.x + dIn.y * dOut.y;
    float cross = dIn.x * dOut.y - dIn.y * dOut.x;
    if (dot > SHARP_DOT) {
      Vec2 nB = vnorm(vadd(nIn, nOut));
      float ch = nB.x * nIn.x + nB.y * nIn.y;
      if (ch < 0.25f) ch = 0.25f;
      float off = w2 / ch; if (off > w2 * 4.0f) off = w2 * 4.0f;
      if (!stripTo(vadd(q[j], vmul(nB, off)), vsub(q[j], vmul(nB, off)))) { endStrip(); return; }
    } else {
      if (!stripTo(vadd(q[j], vmul(nIn, w2)), vsub(q[j], vmul(nIn, w2)))) { endStrip(); return; }
      endStrip();
      if (dot < -0.99f) {
        // ~180° fold-back (e.g. the ends of a closed mouth ribbon): the join
        // fan's sweep is exactly +-pi there and its side hinged on the sign of
        // a tiny epsilon cross — half the time it landed inside the stroke and
        // left the outer corner notched (the "missing mouth fragment"). A cap
        // half-disc behind the turn is unambiguous.
        emitCap(s, q[j], vmul(dOut, -1.0f), w2, col);
      } else {
        emitJoinFan(s, q[j], nIn, nOut, cross, w2, col);
      }
      if (!stripTo(vadd(q[j], vmul(nOut, w2)), vsub(q[j], vmul(nOut, w2)))) return;
    }
  }
  // end
  {
    Vec2 dL = qdir(qs - 1), nL = perp(dL);
    if (closedUnwrapped) {
      // close onto the seam miter (same points as the strip start)
      Vec2 dIn = dL, dOut = qdir(0);
      Vec2 nIn = perp(dIn);
      Vec2 nB = vnorm(vadd(nIn, perp(dOut)));
      float ch = nB.x * nIn.x + nB.y * nIn.y;
      if (ch < 0.25f) ch = 0.25f;
      float off = w2 / ch; if (off > w2 * 4.0f) off = w2 * 4.0f;
      stripTo(vadd(q[qs], vmul(nB, off)), vsub(q[qs], vmul(nB, off)));
    } else {
      stripTo(vadd(q[qs], vmul(nL, w2)), vsub(q[qs], vmul(nL, w2)));
      endStrip();
      emitCap(s, q[qs], dL, w2, col);
      return;
    }
  }
  endStrip();
#endif
}

void strokeShape(Scene& s, int shapeId, const Mat2& m, RGBA col, float wScale) {
  const PathShape& sh = g_shapes[shapeId];
  if (sh.filled) { fillShape(s, shapeId, m, col); return; }
  float ws = wScale * matUniformScale(m);
  Vec2 buf[1024];
  for (int i = 0; i < sh.nSubs; i++) {
    const SubPath& sp = sh.subs[i];
    int n = sp.n < 1024 ? sp.n : 1024;
    for (int j = 0; j < n; j++)
      buf[j] = matApply(m, {sp.pts[2 * j], sp.pts[2 * j + 1]});
    strokePath(s, buf, n, sp.closed, sh.width * ws, col);
  }
}

void fillShape(Scene& s, int shapeId, const Mat2& m, RGBA col) {
  const PathShape& sh = g_shapes[shapeId];
  Vec2 buf[1024];
  for (int i = 0; i < sh.nSubs; i++) {
    const SubPath& sp = sh.subs[i];
    int n = sp.n < 1024 ? sp.n : 1024;
    if (n < 3) continue;
    Vec2 c = {0, 0};
    for (int j = 0; j < n; j++) {
      buf[j] = matApply(m, {sp.pts[2 * j], sp.pts[2 * j + 1]});
      c = vadd(c, buf[j]);
    }
    c = vmul(c, 1.0f / n);
    if (!s.begin(PRIM_TRI_FAN, n + 2)) return;
    s.vert(c.x, c.y, col.r, col.g, col.b, col.a);
    for (int j = 0; j <= n; j++) {
      const Vec2& v = buf[j % n];
      s.vert(v.x, v.y, col.r, col.g, col.b, col.a);
    }
    s.end();
  }
}

void fillBetween(Scene& s, const Vec2* top, const Vec2* bot, int n, RGBA col) {
  if (n < 2 || col.a == 0) return;
  if (!s.begin(PRIM_TRI_STRIP, 2 * n)) return;
  for (int i = 0; i < n; i++) {
    s.vert(top[i].x, top[i].y, col.r, col.g, col.b, col.a);
    s.vert(bot[i].x, bot[i].y, col.r, col.g, col.b, col.a);
  }
  s.end();
}

// ---------------------------------------------------------------- gradient
float gradAlpha(const GradStop* stops, int n, float t) {
  if (t <= stops[0].t) return stops[0].a;
  if (t >= stops[n - 1].t) return stops[n - 1].a;
  for (int i = 0; i < n - 1; i++) {
    if (t >= stops[i].t && t <= stops[i + 1].t) {
      float d = stops[i + 1].t - stops[i].t;
      float f = d > 1e-6f ? (t - stops[i].t) / d : 0.0f;
      return stops[i].a + (stops[i + 1].a - stops[i].a) * f;
    }
  }
  return 0;
}

#ifndef OPENLURA_VC4
void radialGradient(Scene& s, float cx, float cy, float rx, float ry,
                    RGBA color, const GradStop* stops, int nStops,
                    float opacity, int rings, int segs) {
#if defined(OPENLURA_TIZEN) || defined(OPENLURA_VC4) || defined(OPENLURA_UEFI) || defined(OPENLURA_WII) || defined(OPENLURA_NDS)
  if (rings > 2) rings = (rings + 1) / 2;
  if (segs > 12) segs = (segs + 1) / 2;
#endif
  if (opacity <= 0.004f || rx <= 0 || ry <= 0) return;
  if (opacity > 1) opacity = 1;
  auto alphaAt = [&](float t) {
    float a = gradAlpha(stops, nStops, t) * opacity;
    if (a > 1) a = 1;
    return (uint8_t)(a * 255.0f + 0.5f);
  };
  // innermost disc: fan center → ring 1
  if (s.begin(PRIM_TRI_FAN, segs + 2)) {
    uint8_t a0 = alphaAt(0);
    float t1 = 1.0f / rings;
    uint8_t a1 = alphaAt(t1);
    s.vert(cx, cy, color.r, color.g, color.b, a0);
    for (int j = 0; j <= segs; j++) {
      float th = (float)j / segs * 2 * PI_;
      s.vert(cx + rx * t1 * cosf(th), cy + ry * t1 * sinf(th), color.r, color.g, color.b, a1);
    }
    s.end();
  }
  // concentric ring strips — GX interpolates the per-vertex alpha (the
  // gradient) across each band in hardware
  for (int i = 1; i < rings; i++) {
    float tA = (float)i / rings, tB = (float)(i + 1) / rings;
    uint8_t aA = alphaAt(tA), aB = alphaAt(tB);
    if (aA == 0 && aB == 0) break;
    if (!s.begin(PRIM_TRI_STRIP, 2 * (segs + 1))) return;
    for (int j = 0; j <= segs; j++) {
      float th = (float)j / segs * 2 * PI_;
      float c = cosf(th), si = sinf(th);
      s.vert(cx + rx * tA * c, cy + ry * tA * si, color.r, color.g, color.b, aA);
      s.vert(cx + rx * tB * c, cy + ry * tB * si, color.r, color.g, color.b, aB);
    }
    s.end();
  }
}

#endif

} // namespace lura
