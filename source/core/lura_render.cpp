#ifdef OPENLURA_VC4
#include "../vc4/vc4_tess.h"
#endif
/* lura_render.cpp — Face::render(): builds the Scene display list.
 * Direct port of face.js render()/renderLashes()/renderMouth()/renderBadges()
 * plus the SVG layer mapping:
 *   <ellipse fill=radialGradient>  -> radialGradient() vertex-color rings
 *   <path stroke>                  -> strokePath() ribbon strips + round fans
 *   <g transform>                  -> Mat2 applied at emit time
 *   SVG document order             -> primitive order (painter's algorithm)
 */
#include "lura.h"
#include "tess.h"
#include <cmath>
#include <cstdio>

#include "tess.h"
#if defined(OPENLURA_NDS)
#define sinf ndsFastSin
#define cosf ndsFastCos
#define sqrtf ndsFastSqrt
#define atan2f ndsFastAtan2
#define expf ndsFastExp
#endif

namespace lura {

float luraParticleFade(const Particle& p);
float luraParticleScale(const Particle& p);

static inline float clampf(float v, float a, float b) { return v < a ? a : (v > b ? b : v); }
static inline float lerpf(float a, float b, float t) { return a + (b - a) * t; }

// spiral eye shape (port of spiralAt) — verified against g_spiralSample
void luraSpiralAt(float phase, float out[N][2]) {
  const int half = N / 2;
#if defined(OPENLURA_NDS)
  for (int i = 0; i < N; i += 2) {
#else
  for (int i = 0; i < N; i++) {
#endif
    float s = i < half ? (float)i / half : (float)(N - i) / half;
    float a = s * TAU * 2.1f + phase;
    float r = 0.06f + s * 0.88f;
    out[i][0] = r * cosf(a);
    out[i][1] = r * sinf(a);
  }
}

// ---------------------------------------------------------------- eye shape
// port of eyePoints(): closed contour with lids + special-shape blending
static void eyePointsLocal(const Face& F, int side, float gx, float gy,
                           float blink, float nodLid, EyeInfo& e) {
  const float* x = F.x;
  float mirror = side == 0 ? 1.0f : -1.0f;
  float w = x[P_EW] * (side == 0 ? x[P_LW] : x[P_RW]);
  float lidDrop = clampf(side == 0 ? x[P_LIDL] : x[P_LIDR], 0, 1);
  float far = fmaxf(0.0f, -gx * mirror) * 0.07f;
  float top = x[P_ET] * (side == 0 ? x[P_LT] : x[P_RT]) * (1 - lidDrop * 0.85f) * (1 - far);
  float bot = x[P_EB] * (side == 0 ? x[P_LB] : x[P_RB]);
  float open = clampf((top + bot) / 200.0f, 0, 1);
  float lid = clampf(blink * open + nodLid, -0.12f, 1.0f);
  top = lerpf(top, 5.0f, lid);
  bot = lerpf(bot, 5.0f, lid);
  float cx = g_eye[side].x + x[P_EDX] + gx * 15.0f - mirror * x[P_SEP];
  float cy = g_eye[side].y + x[P_EDY] + gy * 11.0f;
  float rot = x[P_ROT] * mirror;
  float cs = cosf(rot), sn = sinf(rot);
  float shapes = x[P_HEART] + x[P_STAR] + x[P_CROSS] + x[P_SPIRAL] + x[P_CHEV] +
                 x[P_CARET] + x[P_DIAMOND];
  float special = clampf(shapes, 0, 1);
  float sum = shapes != 0 ? shapes : 1.0f;
  float size = w * 1.02f;
  bool hasSpiral = x[P_SPIRAL] > 0.01f;
  float spiral[N][2];
  if (hasSpiral) luraSpiralAt(F.spinPhase * mirror, spiral);
  float lean = 1.0f + gx * mirror * 0.05f; // eye on the gaze side grows slightly

  static std::array<float, N> uCos, uSin;
  static bool uInit = false;
  if (!uInit) {
    for (int k = 0; k < N; ++k) {
      float ang = ((float)k / N) * TAU;
      uCos[k] = std::cos(ang);
      uSin[k] = std::sin(ang);
    }
    uInit = true;
  }
  for (int i = 0; i < N; i++) {
    float su = uSin[i];
    float px = w * lean * uCos[i];
    float py = (su < 0 ? top : bot) * su;
    if (special > 0.001f) {
      float spx = 0, spy = 0;
      auto add = [&](const float (*shape)[2], float weight) {
        if (weight <= 0.001f) return;
        spx += shape[i][0] * weight;
        spy += shape[i][1] * weight;
      };
      add(g_heart, x[P_HEART]);
      add(g_star, x[P_STAR]);
      add(g_cross, x[P_CROSS]);
      add(g_caret, x[P_CARET]);
      add(g_diamond, x[P_DIAMOND]);
      if (hasSpiral) add(spiral, x[P_SPIRAL]);
      if (x[P_CHEV] > 0.001f) {
        spx += g_chev[i][0] * mirror * x[P_CHEV];
        spy += g_chev[i][1] * x[P_CHEV];
      }
      px = lerpf(px, (spx / sum) * size, special);
      py = lerpf(py, (spy / sum) * size * (1.0f - clampf(blink, 0, 1) * 0.85f), special);
    }
    e.pts[i][0] = cx + px * cs - py * sn;
    e.pts[i][1] = cy + px * sn + py * cs;
  }
  e.cx = cx; e.cy = cy; e.w = w; e.top = top; e.bot = bot; e.rot = rot;
  e.open = 1.0f - lid;
}

// transform a local point list into a scratch buffer
static int xformPtsV(const Mat2& m, const Vec2* in, int n, Vec2* out) {
  for (int i = 0; i < n; i++) out[i] = matApply(m, in[i]);
  return n;
}

// ---------------------------------------------------------------- render
#if defined(OPENLURA_NDS)
#include <nds/ndstypes.h>

#endif
void Face::render(Scene& s) {
  const float t = time;
  const float* x = this->x;

  // gaze with arc offset + micro-drift
  float gx = gaze.x + gaze.ax + noise1(t * 0.7f, 3) * 0.025f;
  float gy = gaze.y + gaze.ay + noise1(t * 0.6f, 9) * 0.02f;

  bool frozen = t < freezeUntil;   // shocked: froze for a beat
  float life = frozen ? 0.0f : 1.0f;

  // ---- head behavior
  float hx = x[P_HX] + gx * 4.0f;
  float hy = x[P_HY];
  float tilt = x[P_TILT] + gx * 2.2f;
  float sx = x[P_SCALE], sy = x[P_SCALE];
  float blinkL = blinkAmount(0), blinkR = blinkAmount(1);

  float m = clampf(modeAmt, -0.2f, 1.2f);
  if (mode == MODE_THINK || (mode == MODE_NONE && lastMode == MODE_THINK)) {
    tilt -= m * 6.0f; hy -= m * 5.0f;
  } else {
    tilt += m * 4.0f; hy += m * 7.0f;
  }

  { // "life": breathing, hover, bounce, tremble, sway, wobble, micro-motion
    float breath = sinf(t * TAU * 0.24f) * 0.012f * life;
    sx *= 1.0f + breath * 0.6f;
    sy *= 1.0f + breath;
    hy += sinf(t * TAU * 0.16f + 0.7f) * 5.0f * (1.0f - clampf(x[P_BOUNCE], 0, 1)) * life;
    sy *= 1.0f - fmaxf(fmaxf(blinkL, blinkR), 0.0f) * 0.02f; // blinked — sank a hair
    float hop = fabsf(sinf(PI * x[P_BOUNCEHZ] * t));
    hy -= hop * x[P_BOUNCE] * 16.0f * life;
    sy *= 1.0f + (hop - 0.5f) * x[P_BOUNCE] * 0.05f * life;   // volume preserved
    sx *= 1.0f - (hop - 0.5f) * x[P_BOUNCE] * 0.045f * life;
    hx += noise1(t * 9.0f, 1) * x[P_TREMBLE] * 3.2f * life;
    hy += noise1(t * 9.0f, 7) * x[P_TREMBLE] * 2.4f * life;
    tilt += sinf(t * TAU * 0.22f) * x[P_SWAY] * 4.0f * life;
    hx += cosf(t * 3.2f) * x[P_WOBBLE] * 9.0f * life;
    hy += sinf(t * 3.2f) * x[P_WOBBLE] * 5.0f * life;
    tilt += sinf(t * 3.2f) * x[P_WOBBLE] * 6.0f * life;
    hx += noise1(t * 0.9f, 11) * 2.0f * life;   // never fully still (~1%)
    tilt += noise1(t * 0.8f, 17) * 0.6f * life;
  }
  float nodBase = fmaxf(0.0f, sinf(t * TAU * 0.11f));
  float nod = nodBase * nodBase * nodBase * nodBase * nodBase * nodBase * x[P_NOD];
  hy += nod * 20.0f;
  tilt += nod * 5.0f;

  { // squash & stretch impulse (volume preserved)
    float q = clampf(squash.x, -0.6f, 0.6f);
    sy *= 1.0f + q * 0.08f;
#if defined(OPENLURA_NDS)
    float z = q * 0.08f;
    sx *= 1.0f / (1.0f + 0.6f * z - 0.12f * z * z);
#else
    sx *= 1.0f / powf(1.0f + q * 0.08f, 0.6f);
#endif
  }
  { // finger pull
    float pl = clampf(pull.x, -0.4f, 1.2f);
    sy *= 1.0f + pl * 0.25f;
    sx *= 1.0f - pl * 0.12f;
    hy += pl * 34.0f;
  }

  // head group transform: T(C+h)·R(tilt)·S(sx,sy)·T(−C)
  Mat2 head = matMul(matTranslate(g_faceC.x + hx, g_faceC.y + hy),
             matMul(matRotateDeg(tilt),
             matMul(matScale(sx, sy), matTranslate(-g_faceC.x, -g_faceC.y))));
  float hs = sqrtf(fabsf(sx * sy)); // stroke-width scale (SVG non-scaling-stroke off)

  // ---- 1. aura (outside head group) — CSS radial-gradient → vertex-color rings
  {
    float flicker = (emotion == EMO_ANGRY) ? 0.88f + 0.12f * sinf(t * 23.0f) : 1.0f;
    float pulse = 1.0f + sinf(t * TAU * 0.24f) * 0.03f;
    float opacity = clampf(x[P_AURA], 0, 1.2f) * flicker;
    static const GradStop auraStops[3] = {{0.0f, 0.55f}, {0.42f, 0.14f}, {1.0f, 0.0f}};
#if defined(OPENLURA_WII) || defined(OPENLURA_NDS)
    if (opacity > 0.002f && s.begin(PRIM_RADIAL_QUAD, 4)) {
      float cx = g_faceC.x, cy = g_faceC.y + 20.0f;
      float rx = 430.0f * x[P_AURASIZE] * pulse, ry = 300.0f * x[P_AURASIZE] * pulse;
      RGBA c = withAlpha(COL_GLOW, opacity);
      s.vertUV(cx - rx, cy - ry, 0.0f, 0.0f, c.r, c.g, c.b, c.a);
      s.vertUV(cx + rx, cy - ry, 1.0f, 0.0f, c.r, c.g, c.b, c.a);
      s.vertUV(cx + rx, cy + ry, 1.0f, 0.0f, c.r, c.g, c.b, c.a);
      s.vertUV(cx - rx, cy + ry, 0.0f, 0.0f, c.r, c.g, c.b, c.a);
      s.end();
    }
#else
    radialGradient(s, g_faceC.x, g_faceC.y + 20.0f,
                   430.0f * x[P_AURASIZE] * pulse, 300.0f * x[P_AURASIZE] * pulse,
#if defined(OPENLURA_TIZEN) || defined(OPENLURA_VC4) || defined(OPENLURA_UEFI)
                   COL_GLOW, auraStops, 3, opacity, 4, 24);
#else
                   COL_GLOW, auraStops, 3, opacity, 14, 44);
#endif
#endif
  }

  // ---- 2. eyes (compute contours; also needed by lashes/badges)
  eyePointsLocal(*this, 0, gx, gy, blinkL, nod * 0.5f, eyes[0]);
  eyePointsLocal(*this, 1, gx, gy, blinkR, nod * 0.5f, eyes[1]);

  static Vec2 sbuf[2400];
  float cheek = clampf(x[P_CHEEK], 0, 1);

  // ---- 2a. blush gradient ellipses (puffed cheeks — rounder and bigger)
  {
    static const GradStop blushStops[2] = {{0.0f, 0.70f}, {1.0f, 0.0f}};
    float opacity = clampf(x[P_BLUSH], 0, 1) * 0.55f;
    for (int side = 0; side < 2; side++) {
      float bcx = g_eye[side].x + (side == 0 ? -8.0f : 8.0f) + gx * 6.0f;
      float bcy = g_eye[side].y + 168.0f + x[P_EDY] * 0.5f - cheek * 4.0f;
      // transform center + radii with the head matrix
      Vec2 c = matApply(head, {bcx, bcy});
      // approximate rotated ellipse: scale radii by uniform factor (rotation
      // of a soft gradient is visually identical)
#if defined(OPENLURA_WII) || defined(OPENLURA_NDS)
      if (opacity > 0.002f && s.begin(PRIM_RADIAL_QUAD, 4)) {
        float rx = (82.0f + cheek * 14.0f) * hs, ry = (30.0f + cheek * 26.0f) * hs;
        RGBA col = withAlpha(COL_BLUSH, opacity);
        s.vertUV(c.x - rx, c.y - ry, 0.0f, 1.0f, col.r, col.g, col.b, col.a);
        s.vertUV(c.x + rx, c.y - ry, 1.0f, 1.0f, col.r, col.g, col.b, col.a);
        s.vertUV(c.x + rx, c.y + ry, 1.0f, 1.0f, col.r, col.g, col.b, col.a);
        s.vertUV(c.x - rx, c.y + ry, 0.0f, 1.0f, col.r, col.g, col.b, col.a);
        s.end();
      }
#else
      radialGradient(s, c.x, c.y, (82.0f + cheek * 14.0f) * hs, (30.0f + cheek * 26.0f) * hs,
                     COL_BLUSH, blushStops, 2, opacity, 8, 28);
#endif
    }
  }

  // ---- 2b. eye contours (smoothClosed → cubic sampling → stroked ribbon)
  {
    RGBA col = COL_LINE; // stroke=currentColor, alpha 1
    for (int side = 0; side < 2; side++) {
#if defined(OPENLURA_NDS)
      int n = 0;
      for (int k = 0; k < N; k += 2) { sbuf[n].x = eyes[side].pts[k][0]; sbuf[n].y = eyes[side].pts[k][1]; ++n; }
#elif defined(OPENLURA_WII)
      int n = sampleClosedCR((const Vec2*)eyes[side].pts, N, sbuf, 2);
#else
      int n = sampleClosedCR((const Vec2*)eyes[side].pts, N, sbuf, 4);
#endif
      static Vec2 tmp[2400];
      xformPtsV(head, sbuf, n, tmp);
      strokePath(s, tmp, n, true, x[P_SW] * hs, col);
    }
  }

  // ---- 2c. lashes (quadratic strokes following the head — follow-through)
  {
    float special = clampf(x[P_HEART] + x[P_STAR] + x[P_CROSS] + x[P_SPIRAL] +
                           x[P_CHEV] + x[P_CARET] + x[P_DIAMOND], 0, 1);
    float flapv = flap.x;
    RGBA col = withAlpha(COL_LINE, clampf(x[P_LASHA], 0, 1) * (1.0f - special * 0.3f));
    float lw = 24.0f * (0.85f + x[P_SW] / 32.0f * 0.15f) * hs;
    for (int side = 0; side < 2; side++) {
      const EyeInfo& e = eyes[side];
      float mirror = side == 0 ? 1.0f : -1.0f;
      float sideLash = side == 0 ? x[P_LASHL] : x[P_LASHR];
      for (int i = 0; i < 3; i++) {
        const LashDef& L = g_lashes[i];
        float ra = (side == 0 ? L.root : 180.0f - L.root) * DEG;
        float half = sinf(ra) < 0 ? e.top : e.bot;
        float lx = cosf(ra) * (e.w + x[P_SW] * 0.32f);
        float ly = sinf(ra) * (fmaxf(half, 8.0f) + x[P_SW] * 0.32f);
        float rootX = e.cx + lx * cosf(e.rot) - ly * sinf(e.rot);
        float rootY = e.cy + lx * sinf(e.rot) + ly * cosf(e.rot);
        float spread = (i - 1) * (x[P_LASHCURL] * 6.0f);
        float swing = flapv * 14.0f * L.flex; // each lash lags the head differently
        float dir = ((side == 0 ? L.dir + x[P_LASH] + sideLash + swing
                              : 180.0f - L.dir - x[P_LASH] - sideLash - swing) + spread) * DEG + e.rot;
        float len = L.len * x[P_LASHLEN] * (1.0f - special * 0.25f);
        float tipX = rootX + cosf(dir) * len;
        float tipY = rootY + sinf(dir) * len;
        float curl = (x[P_LASHCURL] + flapv * 0.15f) * len * 0.35f;
        Vec2 root = matApply(head, {rootX, rootY});
        Vec2 tip = matApply(head, {tipX, tipY});
        Vec2 ctrl = matApply(head, {(rootX + tipX) / 2.0f + sinf(dir) * curl * mirror,
                                    (rootY + tipY) / 2.0f - fabsf(cosf(dir)) * curl});
#if defined(OPENLURA_WII)
        if (s.begin(PRIM_BEZIER_QUAD, 3)) {
          s.vertUV(root.x, root.y, lw,   0.0f, col.r, col.g, col.b, col.a);
          s.vertUV(ctrl.x, ctrl.y, 0.0f, 0.0f, col.r, col.g, col.b, col.a);
          s.vertUV(tip.x,  tip.y,  0.0f, 0.0f, col.r, col.g, col.b, col.a);
          s.end();
        } else
#elif defined(OPENLURA_VC4)
        if (g_vc4UseGpuQuad) {
          vc4TessPushQuad(root.x, root.y, ctrl.x, ctrl.y, tip.x, tip.y, lw, col);
        } else
#endif
        {
          Vec2 q[17];
          int qn = sampleQuad(root, ctrl, tip, 10, q);
          strokePath(s, q, qn, false, lw, col);
        }
      }
    }
  }

  // ---- 2d. mouth (visemes, ω-cat, waves, skew) + tongue + cheek strokes
  {
    const int M = 18;
    Vec2 topRaw[M + 1], botRaw[M + 1];
    float think = mode == MODE_THINK ? clampf(modeAmt, 0, 1) : 0.0f;
    float mx = g_mouth.x + x[P_MDX] + gx * 6.0f + think * 12.0f;
    float my = g_mouth.y + x[P_MDY] + gy * 4.0f;
    float wobble = t * 2.4f;
    float talking = clampf(vis.open * 1.4f, 0, 1);
    float say = fmaxf(0.0f, vis.open) * 30.0f;
    float width = fmaxf(4.0f, x[P_MW] * lerpf(1.0f, clampf(vis.wide, 0.3f, 1.3f), talking));
    float round = clampf(fmaxf(x[P_MROUND], vis.round * talking), 0, 1);
    float tri = clampf(x[P_MTRI], 0, 1);
    float cat = clampf(x[P_MCAT], 0, 1.2f);
    for (int i = 0; i <= M; i++) {
      float u = (float)i / M * 2.0f - 1.0f;
      float bow = 1.0f - u * u;
      if (round > 0.001f) bow = lerpf(bow, sqrtf(fmaxf(0.0f, 1.0f - u * u)), round);
      bow = lerpf(bow, 1.0f - fabsf(u), tri);
      float wave = x[P_MWAVE] * sinf(u * PI * x[P_MFREQ] + wobble);
      float skew = x[P_MSKEW] * u * 0.5f;
      float px = mx + u * width;
      float thinkSkew = think * 10.0f * u;
      float catY = cat * 16.0f * fabsf(sinf(PI * u)) - cat * 6.0f; // «ω»
      float curve = 1.0f - cat * 0.75f;
      topRaw[i] = {px, my + (x[P_MCT] * curve - say * 0.25f * (1.0f + round)) * bow +
                       wave - skew - thinkSkew + catY};
      botRaw[i] = {px, my + (fmaxf(x[P_MCB], x[P_MCT]) * curve + say) * bow +
                       wave - skew - thinkSkew + catY};
    }
    float openM = clampf((x[P_MCB] + say - x[P_MCT]) / 40.0f, 0, 1);

    // fill (fill-opacity animates with speech)
    float fillA = clampf(fmaxf(x[P_MFILL], talking * 0.85f), 0, 1) * openM;
    if (fillA > 0.004f) {
      Vec2 topT[M + 1], botT[M + 1];
      xformPtsV(head, topRaw, M + 1, topT);
      xformPtsV(head, botRaw, M + 1, botT);
      fillBetween(s, topT, botT, M + 1, withAlpha(COL_LINE, fillA));
    }

    // stroke: smoothOpen(top) + line to bot[M] + smoothOpen(bot reversed) + Z
    {
      Vec2 topS[4 * M + 2], botS[4 * M + 2], outline[8 * M + 8];
#if defined(OPENLURA_NDS)
      int nt = sampleOpenCR(topRaw, M + 1, topS, 2);
      if (openM <= 0.02f) {
        static Vec2 tmp[4 * M + 4];
        xformPtsV(head, topS, nt, tmp);
        strokePath(s, tmp, nt, false, x[P_MSW] * hs, COL_LINE);
      } else {
        int nb = sampleOpenCR(botRaw, M + 1, botS, 2);
        int oi = 0;
        for (int i = 0; i < nt; i++) outline[oi++] = topS[i];
        for (int i = nb - 1; i >= 0; i--) outline[oi++] = botS[i];
        static Vec2 tmp[8 * M + 8];
        xformPtsV(head, outline, oi, tmp);
        strokePath(s, tmp, oi, true, x[P_MSW] * hs, COL_LINE);
      }
      if (false) {
        int nb = 0;
#else
      int nt = sampleOpenCR(topRaw, M + 1, topS, 4);
      int nb = sampleOpenCR(botRaw, M + 1, botS, 4);
#endif
      int oi = 0;
      for (int i = 0; i < nt; i++) outline[oi++] = topS[i];
      for (int i = nb - 1; i >= 0; i--) outline[oi++] = botS[i]; // bot[18] is the line-to
      static Vec2 tmp[8 * M + 8];
      xformPtsV(head, outline, oi, tmp);
      strokePath(s, tmp, oi, true, x[P_MSW] * hs, COL_LINE);
#if defined(OPENLURA_NDS)
      }
#endif
    }

    // tongue: droplet at the lower lip; rolls smoothly around the mouth corners for EMO_YUM
    float tongue = clampf(x[P_MTONGUE], 0, 1);
    if (tongue > 0.02f) {
      float u = clampf(x[P_MTX], -1.4f, 1.4f) * 0.55f;
      float tx = mx + u * width;
      float tw = 20.0f * tongue, th = 34.0f * tongue;
      float lipDrop = fmaxf(x[P_MCB], x[P_MCT]) * 0.85f + say;
      float yL = my + lipDrop, yR = my + lipDrop, skew = 0.0f;
      if (emotion == EMO_YUM) {
        float curve = 1.0f - clampf(x[P_MCAT], 0, 1.2f) * 0.75f;
        float exactBot = x[P_MCB] * curve + say * 0.75f;
        float du = tw / fmaxf(width, 1.0f);
        float uL = clampf(u - du, -1.0f, 1.0f), uR = clampf(u + du, -1.0f, 1.0f);
        yL = my + exactBot * fmaxf(0.0f, 1.0f - uL * uL);
        yR = my + exactBot * fmaxf(0.0f, 1.0f - uR * uR);
        skew = u * 30.0f * tongue; th = 40.0f * tongue; th = 40.0f * tongue;
      }
      float yMid = 0.5f * (yL + yR);
      Vec2 p0 = matApply(head, {tx - tw, yL});
      Vec2 c1 = matApply(head, {tx - tw + skew, yMid + th});
      Vec2 c2 = matApply(head, {tx + tw + skew, yMid + th});
      Vec2 p1 = matApply(head, {tx + tw, yR});
      constexpr int T_PTS = 14;
      Vec2 q[T_PTS];
      q[0] = p0;
      int oi = 1;
      sampleCubic(p0, c1, c2, p1, 12, q, oi); q[oi++] = p1;
      strokePath(s, q, oi, false, 12.0f * hs, withAlpha(COL_LINE, tongue));
    }

    // anime cheek strokes: three fine diagonals per side
    {
      RGBA col = withAlpha(COL_CHEEK, clampf(x[P_BLUSH], 0, 1) * 0.55f);
      if (col.a > 0) {
        for (int side = 0; side < 2; side++) {
          float ccx = g_eye[side].x + gx * 12.0f;
          float ccy = g_eye[side].y + 168.0f + gy * 8.0f;
          for (int i = -1; i <= 1; i++) {
            Vec2 a = matApply(head, {ccx + i * 24.0f - 7.0f, ccy + 10.0f});
            Vec2 b = matApply(head, {ccx + i * 24.0f - 7.0f + 14.0f, ccy + 10.0f - 24.0f});
            Vec2 seg[2] = {a, b};
            strokePath(s, seg, 2, false, 9.0f * hs, col);
          }
        }
      }
    }
  }

  // ---- 2e. badges (sweat, vein, quest, bang, think-dots) anchored to right eye
  {
    const EyeInfo& r = eyes[1];
    float bob = sinf(t * 3.0f) * 6.0f;
    // sweat drop — above the right eye
    {
      float a = clampf(x[P_SWEAT], 0, 1);
      if (a > 0.004f) {
        Mat2 m = matMul(head, matMul(matTranslate(r.cx + r.w + 70.0f, r.cy - 150.0f + bob * 0.6f),
                                     matScale(0.6f + x[P_SWEAT] * 0.5f, 0.6f + x[P_SWEAT] * 0.5f)));
        strokeShape(s, SH_SWEAT, m, withAlpha(COL_LINE, a));
      }
    }
    // anger vein
    {
      float a = clampf(x[P_VEIN], 0, 1);
      if (a > 0.004f) {
        float pulse = 1.0f + fmaxf(0.0f, sinf(t * 9.0f)) * 0.18f;
        float sc = a * pulse * 1.1f;
        Mat2 m = matMul(head, matMul(matTranslate(r.cx + r.w + 40.0f, r.cy - 190.0f),
                                     matScale(sc, sc)));
        strokeShape(s, SH_VEIN, m, withAlpha(COL_LINE, a));
      }
    }
    // question mark — sways and grows
    {
      float a = clampf(x[P_QUEST], 0, 1);
      if (a > 0.004f) {
        float sc = 0.3f + a * 0.7f;
        Mat2 m = matMul(head, matMul(matTranslate(r.cx + r.w + 70.0f, r.cy - 130.0f + bob),
                             matMul(matRotateDeg(12.0f + sinf(t * 2.0f) * 8.0f), matScale(sc, sc))));
        strokeShape(s, SH_QUEST, m, withAlpha(COL_LINE, a));
      }
    }
    // shock «!!!» — shoot up from the crown
    {
      float a = clampf(x[P_BANG], 0, 1);
      if (a > 0.004f) {
        float sc = 0.4f + a * 0.75f;
        Mat2 m = matMul(head, matMul(matTranslate(g_faceC.x, g_faceC.y - 230.0f - a * 20.0f + bob * 0.4f),
                                     matScale(sc, sc)));
        strokeShape(s, SH_BANG, m, withAlpha(COL_LINE, a));
      }
    }
    // think «…» — dots light up in sequence after 4 s of thinking
    {
      float a = clampf(thinkDots, 0, 1);
      if (a > 0.004f) {
        for (int i = 0; i < 3; i++) {
          float phase = fmodf(t * 1.6f - i * 0.22f, 1.0f);
          if (phase < 0) phase += 1.0f;
          float da = 0.3f + 0.7f * fmaxf(0.0f, sinf(phase * PI));
          Mat2 m = matMul(head, matTranslate(r.cx + 90.0f + (i - 1) * 34.0f,
                                             r.cy - 200.0f + bob * 0.5f));
          fillShape(s, SH_DOT, m, withAlpha(COL_LINE, a * da));
        }
      }
    }
  }

  // ---- 3. particles (fx group — NOT head-transformed)
  for (int i = 0; i < nParticles; i++) {
    const Particle& p = particles[i];
    float a = luraParticleFade(p);
    float sc = luraParticleScale(p);
    if (a <= 0.004f || sc <= 0.01f) continue;
    Mat2 m = matMul(matTranslate(p.x, p.y), matMul(matRotateDeg(p.rot), matScale(sc, sc)));
    strokeShape(s, p.shape, m, withAlpha(COL_LINE, a)); // fills handled inside
  }
}

} // namespace lura
