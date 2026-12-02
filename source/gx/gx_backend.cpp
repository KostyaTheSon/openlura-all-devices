#include "gx_tess.h"
#include "gx_backend.h"
#include "../core/lura.h"
#include <gccore.h>
#include <ogc/conf.h>
#include <ogc/lwp_watchdog.h>
#include <malloc.h>
#include <string.h>
#include <math.h>
#include <stdio.h>
#include <array>

namespace lura {
namespace {

constexpr u32 kFifoSize = 256 * 1024;
alignas(32) static std::array<u8, kFifoSize> s_fifo;

static GXRModeObj* s_rmode = nullptr;
static std::array<void*, 2> s_xfb = {nullptr, nullptr};
static u32 s_fb = 0;
static Mtx44 s_proj;
static int s_fbW = 640, s_fbH = 480;
static int s_efbW = 640;
static u32 s_outBytes = 0;
static float s_scale = 0.64f, s_ox = 0.0f, s_oy = 0.0f;
static float s_weff = 640.0f;
static bool s_wide = false;

static float s_curFx = 0.0f, s_curFy = 0.0f;
static int s_curHold = 0;

static u8* s_fontTex = nullptr;
static GXTexObj s_fontObj;
static bool s_fontReady = false;

alignas(32) static std::array<u8, 8 * 8 * 2> s_whiteTex;
static GXTexObj s_whiteObj;
static bool s_whiteReady = false;

static void buildFontTexture() {
  if (s_fontReady) return;
  const u32 W = FONT_ATLAS_W, H = FONT_ATLAS_H;
  const uint8_t* lin = fontAtlas();
  s_fontTex = (u8*)memalign(32, W * H * 2);
  memset(s_fontTex, 0, W * H * 2);
  for (u32 y = 0; y != H; ++y) {
    for (u32 x = 0; x != W; ++x) {
      const u32 blk = ((y / 4) * (W / 4) + (x / 4)) * 32;
      const u32 t = (y % 4) * 4 + (x % 4);
      *(s_fontTex + blk + t * 2 + 0) = *(lin + y * W + x);
      *(s_fontTex + blk + t * 2 + 1) = 0xff;
    }
  }
  DCFlushRange(s_fontTex, W * H * 2);
  GX_InitTexObj(&s_fontObj, s_fontTex, W, H, GX_TF_IA8, GX_CLAMP, GX_CLAMP, GX_FALSE);
  GX_InitTexObjLOD(&s_fontObj, GX_LINEAR, GX_LINEAR, 0.0f, 0.0f, 0.0f,
                   GX_FALSE, GX_FALSE, GX_ANISO_1);
  s_fontReady = true;
  if (!s_whiteReady) {
    memset(s_whiteTex.data(), 0xff, s_whiteTex.size());
    DCFlushRange(s_whiteTex.data(), s_whiteTex.size());
    GX_InitTexObj(&s_whiteObj, s_whiteTex.data(), 8, 8, GX_TF_IA8, GX_CLAMP, GX_CLAMP, GX_FALSE);
    GX_InitTexObjLOD(&s_whiteObj, GX_NEAR, GX_NEAR, 0.0f, 0.0f, 0.0f,
                     GX_FALSE, GX_FALSE, GX_ANISO_1);
    s_whiteReady = true;
  }
}

static bool s_stateInit = false;

static void setupRenderState() {
  if (s_stateInit) return;
  buildFontTexture();

  GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XY, GX_S16, 4);
  GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
  GX_SetVtxAttrFmt(GX_VTXFMT1, GX_VA_POS, GX_POS_XY, GX_S16, 4);
  GX_SetVtxAttrFmt(GX_VTXFMT1, GX_VA_TEX0, GX_TEX_ST, GX_F32, 0);
  GX_SetVtxAttrFmt(GX_VTXFMT1, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);

  GX_ClearVtxDesc();
  GX_SetVtxDesc(GX_VA_POS, GX_DIRECT);
  GX_SetVtxDesc(GX_VA_TEX0, GX_DIRECT);
  GX_SetVtxDesc(GX_VA_CLR0, GX_DIRECT);

  GX_SetNumChans(1);
  GX_SetChanCtrl(GX_COLOR0A0, GX_FALSE, GX_SRC_VTX, GX_SRC_VTX,
                 GX_LIGHTNULL, GX_DF_NONE, GX_AF_NONE);

  GX_SetNumTexGens(1);
  GX_SetNumTexGens(1);
  GX_SetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX3x4, GX_TG_TEX0, GX_TEXMTX0);
  GX_SetNumTevStages(1);
  GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0);
  GX_SetTevKColorSel(GX_TEVSTAGE0, GX_TEV_KCSEL_1);
  GX_SetTevKAlphaSel(GX_TEVSTAGE0, GX_TEV_KASEL_1);
  GX_SetTevOp(GX_TEVSTAGE0, GX_MODULATE);
  GX_LoadTexObj(&s_fontObj, GX_TEXMAP0);
  Mtx id34;
  guMtxIdentity(id34);
  GX_LoadTexMtxImm(id34, GX_TEXMTX0, GX_MTX3x4);

  GX_SetZMode(GX_FALSE, GX_LEQUAL, GX_FALSE);
  GX_SetZCompLoc(GX_FALSE);
  GX_SetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0);
  GX_SetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
  GX_SetColorUpdate(GX_TRUE);
  GX_SetAlphaUpdate(GX_TRUE);
  GX_SetCullMode(GX_CULL_NONE);
  gxTessInit();
  s_stateInit = true;
}

} // namespace

extern "C" void gxRestoreState() {
  GX_SetNumIndStages(0);
  GX_SetNumChans(1);
  GX_SetChanCtrl(GX_COLOR0A0, GX_FALSE, GX_SRC_VTX, GX_SRC_VTX, GX_LIGHTNULL, GX_DF_NONE, GX_AF_NONE);
  GX_SetNumTevStages(1);
  GX_SetTevSwapMode(GX_TEVSTAGE0, GX_TEV_SWAP0, GX_TEV_SWAP0);
  GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0);
  GX_SetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_RASC, GX_CC_TEXC, GX_CC_ZERO);
  GX_SetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
  GX_SetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_RASA, GX_CA_TEXA, GX_CA_ZERO);
  GX_SetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
  GX_SetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
  GX_SetTevKColorSel(GX_TEVSTAGE0, GX_TEV_KCSEL_1);
  GX_SetTevKAlphaSel(GX_TEVSTAGE0, GX_TEV_KASEL_1);
  GX_SetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX3x4, GX_TG_TEX0, GX_TEXMTX0);
  GX_LoadTexObj(&s_fontObj, GX_TEXMAP0);

  GX_ClearVtxDesc();
  GX_SetVtxDesc(GX_VA_POS,  GX_DIRECT);
  GX_SetVtxDesc(GX_VA_CLR0, GX_DIRECT);
  GX_SetVtxDesc(GX_VA_TEX0, GX_DIRECT);
  GX_SetCurrentMtx(GX_PNMTX0);
}

namespace {

static void drawCursor() {
  if (s_curHold <= 0) return;
  --s_curHold;
  const float k = 1.0f / s_scale;
  const float cx = (s_curFx * s_weff - s_ox) * k;
  const float cy = (s_curFy * (float)s_fbH - s_oy) * k;
  static const std::array<float, 6> SPIKE = {0.0f, 0.0f, 0.0f, 24.0f, 18.0f, 17.0f};
  static const std::array<float, 6> TAIL  = {6.0f, 21.6f, 10.8f, 19.8f, 12.6f, 28.2f};

  GX_LoadTexObj(&s_whiteObj, GX_TEXMAP0);
  struct Pass { float scale, dx, dy; u8 r, g, b, a; };
  static const std::array<Pass, 3> passes = {{
    {1.25f, 3.0f, 3.0f,   0,   0,   0, 105},
    {1.25f, 0.0f, 0.0f,  18,  22,  34, 255},
    {1.00f, 0.0f, 0.0f, 255, 255, 255, 255},
  }};
  for (int p = 0; p != 3; ++p) {
    const Pass& ps = passes.at(p);
    GX_Begin(GX_TRIANGLES, GX_VTXFMT1, 6);
    for (int t = 0; t != 2; ++t) {
      const auto& tri = (t == 0) ? SPIKE : TAIL;
      for (int i = 0; i != 3; ++i) {
        const float x = cx + (tri.at(i * 2) * ps.scale + ps.dx) * k;
        const float y = cy + (tri.at(i * 2 + 1) * ps.scale + ps.dy) * k;
        GX_Position2s16((s16)lrintf(x * 16.0f), (s16)lrintf(y * 16.0f));
        GX_Color4u8(ps.r, ps.g, ps.b, ps.a);
        GX_TexCoord2f32(0.5f, 0.5f);
      }
    }
    GX_End();
  }
}

constexpr int kClearR = 10, kClearG = 12, kClearB = 20;

} // namespace

void gxSetCursor(float fx, float fy, bool visible) {
  if (visible && fx == fx && fy == fy && fx > -0.2f && !(fx >= 1.2f) &&
      fy > -0.2f && !(fy >= 1.2f)) {
    s_curFx = fx;
    s_curFy = fy;
    s_curHold = 8;
  }
}

GxVideo gxInit() {
  GxVideo out;
  CONF_Init();
  VIDEO_Init();
  s_rmode = VIDEO_GetPreferredMode(nullptr);

  s_rmode->fbWidth = 640;
  s_rmode->viWidth = 704;
  s_rmode->viXOrigin = (720 - 704) / 2;

  s_outBytes = (u32)704 * s_rmode->xfbHeight * 2u;
  for (int i = 0; i != 2; ++i) {
    s_xfb.at(i) = memalign(32, s_outBytes);
    memset(s_xfb.at(i), 0, s_outBytes);
  }

  VIDEO_Configure(s_rmode);
  VIDEO_SetNextFramebuffer(MEM_K0_TO_K1(s_xfb.at(0)));
  VIDEO_SetBlack(TRUE);
  VIDEO_Flush();
  VIDEO_WaitVSync();
  if (s_rmode->viTVMode & VI_NON_INTERLACE) VIDEO_WaitVSync();

  GX_Init(s_fifo.data(), kFifoSize);

  s_fbW = s_rmode->fbWidth;
  s_fbH = s_rmode->efbHeight;

  GXColor bg = {kClearR, kClearG, kClearB, 255};
  GX_SetCopyClear(bg, 0x00ffffff);
  GX_SetViewport(0, 0, s_efbW, s_fbH, 0, 1);
  GX_SetScissor(0, 0, s_efbW, s_fbH);

  s_wide = (CONF_GetAspectRatio() == CONF_ASPECT_16_9);
  const float aspect = s_wide ? 16.0f / 9.0f : 4.0f / 3.0f;
  s_weff = (float)s_fbH * aspect;

  s_scale = 1.0f;
  s_ox = 0.0f;
  s_oy = 0.0f;
  guOrtho(s_proj, 0.0f, (float)s_fbH, 0.0f, s_weff, -100.0f, 100.0f);
  GX_LoadProjectionMtx(s_proj, GX_ORTHOGRAPHIC);

  f32 yScale = 1.0f;
  u32 xfbH = GX_SetDispCopyYScale(yScale);
  xfbH = s_rmode->xfbHeight;
  GX_SetDispCopySrc(0, 0, s_efbW, s_fbH);
  GX_SetDispCopyDst(s_efbW, xfbH);

  static std::array<u8, 7> s_flatVFilter = {0, 0, 21, 22, 21, 0, 0};
  GX_SetCopyFilter(GX_FALSE, s_rmode->sample_pattern, GX_FALSE, s_flatVFilter.data());
  GX_SetFieldMode(s_rmode->field_rendering,
                  ((s_rmode->viHeight == 2 * s_rmode->xfbHeight) ? GX_ENABLE : GX_DISABLE));
  GX_SetDispCopyGamma(GX_GM_1_0);
  GX_SetPixelFmt(GX_PF_RGB8_Z24, GX_ZC_LINEAR);
  GX_SetDither(GX_TRUE);

  setupRenderState();

  VIDEO_SetBlack(FALSE);
  VIDEO_Flush();
  VIDEO_WaitVSync();

  out.fbW = s_fbW;
  out.fbH = (int)s_rmode->xfbHeight;
  out.progressive = (s_rmode == &TVNtsc480Prog);
  out.wide = s_wide;
  out.effW = s_weff;
  return out;
}

void gxBeginFrame(float) {
}

void gxSubmitScene(const Scene& sc) {
  GXColor bg = {sc.bgR, sc.bgG, sc.bgB, 255};
  GX_SetCopyClear(bg, 0x00ffffff);

  int curTex = -1;
  for (u32 i = 0; i != sc.nPrims; ++i) {
    const ScenePrim& p = *(sc.prims + i);
    if (p.count == 0) continue;
    u8 prim;
    switch (p.kind) {
      case PRIM_TRIANGLES:   prim = GX_TRIANGLES;     break;
      case PRIM_TRI_STRIP:   prim = GX_TRIANGLESTRIP; break;
      case PRIM_TRI_FAN:     prim = GX_TRIANGLEFAN;   break;
      case PRIM_TEXT_QUADS:  prim = GX_QUADS;         break;
      case PRIM_RADIAL_QUAD:
        gxTessDrawRadialBatch(sc.verts + p.start, p.count);
        curTex = -1;
        continue;
      case PRIM_BEZIER_QUAD:
        gxTessDrawBezierBatch(sc.verts + p.start, p.count);
        curTex = -1;
        continue;
      default: continue;
    }
    const int wantText = (p.kind == PRIM_TEXT_QUADS) ? 1 : 0;
    if (wantText != curTex) {
      if (wantText) {
        GX_SetVtxDesc(GX_VA_TEX0, GX_DIRECT);
        GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0);
        GX_SetTevOp(GX_TEVSTAGE0, GX_MODULATE);
        GX_LoadTexObj(&s_fontObj, GX_TEXMAP0);
      } else {
        GX_SetVtxDesc(GX_VA_TEX0, GX_NONE);
        GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLOR0A0);
        GX_SetTevOp(GX_TEVSTAGE0, GX_PASSCLR);
      }
      curTex = wantText;
    }
    if (wantText) {
      const SceneVertex* v = sc.verts + p.start;
      GX_Begin(prim, GX_VTXFMT1, p.count);
      for (u32 k = 0; k != p.count; ++k, ++v) {
        GX_Position2s16((s16)lrintf(v->x * 16.0f), (s16)lrintf(v->y * 16.0f));
        GX_Color1u32(*reinterpret_cast<const u32*>(&v->r));
        GX_TexCoord2f32(v->u, v->v);
      }
      GX_End();
    } else if (prim == GX_TRIANGLES) {
      u32 totalVerts = p.count;
      u32 j = i + 1;
      while (j != sc.nPrims && (sc.prims + j)->kind == PRIM_TRIANGLES) {
        totalVerts += (sc.prims + j)->count;
        ++j;
      }
      GX_Begin(GX_TRIANGLES, GX_VTXFMT0, (u16)totalVerts);
      for (u32 m = i; m != j; ++m) {
        const ScenePrim& mp = *(sc.prims + m);
        const SceneVertex* v = sc.verts + mp.start;
        for (u32 k = 0; k != mp.count; ++k, ++v) {
          GX_Position2s16((s16)lrintf(v->x * 16.0f), (s16)lrintf(v->y * 16.0f));
          GX_Color1u32(*reinterpret_cast<const u32*>(&v->r));
        }
      }
      GX_End();
      i = j - 1;
    } else {
      const SceneVertex* v = sc.verts + p.start;
      GX_Begin(prim, GX_VTXFMT0, p.count);
      for (u32 k = 0; k != p.count; ++k, ++v) {
        GX_Position2s16((s16)lrintf(v->x * 16.0f), (s16)lrintf(v->y * 16.0f));
        GX_Color1u32(*reinterpret_cast<const u32*>(&v->r));
      }
      GX_End();
    }
  }

  if (curTex != 1) {
    GX_SetVtxDesc(GX_VA_TEX0, GX_DIRECT);
    GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0);
    GX_SetTevOp(GX_TEVSTAGE0, GX_MODULATE);
  }
  GX_LoadTexObj(&s_whiteObj, GX_TEXMAP0);
  drawCursor();
}

} // namespace lura

volatile int g_wiiRawFps = 0;
namespace lura {
namespace {
static u64 s_workStart = 0;
static float s_rawSmooth = 0.0f;
} // namespace

void gxBeginWorkTimer() {
  s_workStart = gettime();
}

void gxEndFrame() {
  GX_CopyDisp(MEM_K0_TO_K1(s_xfb.at(s_fb)), GX_TRUE);
  VIDEO_SetNextFramebuffer(MEM_K0_TO_K1(s_xfb.at(s_fb)));
  VIDEO_Flush();
  if (s_workStart != 0) {
    u64 us = ticks_to_microsecs(gettime() - s_workStart);
    if (us > 0) {
      float inst = 1000000.0f / (float)us;
      if (inst > 9999.0f) inst = 9999.0f;
      s_rawSmooth = (s_rawSmooth <= 0.0f) ? inst : (s_rawSmooth * 0.90f + inst * 0.10f);
      g_wiiRawFps = (int)(s_rawSmooth + 0.5f);
    }
  }
  VIDEO_WaitVSync();
  s_fb ^= 1;
}

namespace {
alignas(32) static std::array<u8, 64 * 4 * 4> s_tevPartInA;
alignas(32) static std::array<u8, 64 * 4 * 4> s_tevPartInB;
static GXTexObj s_tevPartTexA, s_tevPartTexB;
static bool s_tevPartReady = false;

static inline void packPartTile(u8* dst, int col, u8 r, u8 g, u8 b, u8 a) {
  const int blk = (col >> 2) * 64 + (col & 3) * 2;
  for (int ly = 0; ly != 4; ++ly) {
    *(dst + blk + ly * 8 + 0) = a;
    *(dst + blk + ly * 8 + 1) = r;
    *(dst + blk + ly * 8 + 32) = g;
    *(dst + blk + ly * 8 + 33) = b;
  }
}
} // namespace

extern "C" void gxStepParticles(void* particlesPtr, int count, float dt) {
  if (!particlesPtr || count <= 0) return;
  if (count > 32) count = 32;
  Particle* pts = static_cast<Particle*>(particlesPtr);

  if (!s_tevPartReady) {
    memset(s_tevPartInA.data(), 0, s_tevPartInA.size());
    memset(s_tevPartInB.data(), 0, s_tevPartInB.size());
    GX_InitTexObj(&s_tevPartTexA, s_tevPartInA.data(), 64, 4, GX_TF_RGBA8, GX_CLAMP, GX_CLAMP, GX_FALSE);
    GX_InitTexObjLOD(&s_tevPartTexA, GX_NEAR, GX_NEAR, 0.0f, 0.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
    GX_InitTexObj(&s_tevPartTexB, s_tevPartInB.data(), 64, 4, GX_TF_RGBA8, GX_CLAMP, GX_CLAMP, GX_FALSE);
    GX_InitTexObjLOD(&s_tevPartTexB, GX_NEAR, GX_NEAR, 0.0f, 0.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
    s_tevPartReady = true;
  }

  constexpr float kScale = 16.0f;
  const float invDt = (dt > 1e-5f) ? (1.0f / dt) : 60.0f;
  for (int i = 0; i != count; ++i) {
    Particle& p = *(pts + i);
    int x16 = (int)lrintf(p.x * kScale) + 32768;
    int y16 = (int)lrintf(p.y * kScale) + 32768;
    if (x16 < 1) x16 = 1;
    if (x16 > 65534) x16 = 65534;
    if (y16 < 1) y16 = 1;
    if (y16 > 65534) y16 = 65534;

    int vxB = (int)lrintf(p.vx * dt * kScale) + 64;
    int vyB = (int)lrintf(p.vy * dt * kScale) + 64;
    int gyB = (!p.orbit) ? ((int)lrintf(p.g * dt * dt * kScale) + 128) : 128;
    if (vxB < 0) vxB = 0;
    if (vxB > 255) vxB = 255;
    if (vyB < 0) vyB = 0;
    if (vyB > 255) vyB = 255;
    if (gyB < 0) gyB = 0;
    if (gyB > 255) gyB = 255;

    packPartTile(s_tevPartInA.data(), i * 2 + 0, (u8)(x16 & 0xFF), (u8)(x16 >> 8), (u8)vxB, 255);
    packPartTile(s_tevPartInA.data(), i * 2 + 1, (u8)(y16 & 0xFF), (u8)(y16 >> 8), (u8)vyB, 255);

    packPartTile(s_tevPartInB.data(), i * 2 + 0, 0, 15, 128, 0);
    packPartTile(s_tevPartInB.data(), i * 2 + 1, 0, 15, (u8)gyB, 0);
  }

  DCFlushRange(s_tevPartInA.data(), s_tevPartInA.size());
  DCFlushRange(s_tevPartInB.data(), s_tevPartInB.size());
  GX_InvalidateTexAll();

  GX_SetBlendMode(GX_BM_NONE, GX_BL_ONE, GX_BL_ZERO, GX_LO_COPY);
  GX_SetNumIndStages(0);
  GX_SetNumChans(1);
  GX_SetChanCtrl(GX_COLOR0A0, GX_FALSE, GX_SRC_VTX, GX_SRC_VTX, GX_LIGHTNULL, GX_DF_NONE, GX_AF_NONE);
  GX_SetNumTexGens(1);
  GX_SetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX3x4, GX_TG_TEX0, GX_TEXMTX0);
  GX_SetVtxDesc(GX_VA_POS, GX_DIRECT);
  GX_SetVtxDesc(GX_VA_CLR0, GX_DIRECT);
  GX_SetVtxDesc(GX_VA_TEX0, GX_DIRECT);

  Mtx44 pixProj;
  guOrtho(pixProj, 0.0f, (float)s_fbH, 0.0f, (float)s_efbW, -1.0f, 1.0f);
  GX_LoadProjectionMtx(pixProj, GX_ORTHOGRAPHIC);

  GX_LoadTexObj(&s_tevPartTexA, GX_TEXMAP0);
  GX_LoadTexObj(&s_tevPartTexB, GX_TEXMAP1);

  GX_SetTevSwapModeTable(GX_TEV_SWAP1, GX_CH_BLUE, GX_CH_BLUE, GX_CH_BLUE, GX_CH_ALPHA);

  GXColor kCarrySub = {255, 1, 0, 255};
  GXColor kMaskR    = {255, 0, 0, 255};
  GXColor kCarryAdd = {0, 2, 0, 255};
  GX_SetTevKColor(GX_KCOLOR0, kCarrySub);
  GX_SetTevKColor(GX_KCOLOR1, kMaskR);
  GX_SetTevKColor(GX_KCOLOR2, kCarryAdd);

  GX_SetNumTevStages(8);

  // Stage 0: REG0 = TEX0 (R=posLo, G=posHi, B=vel)
  GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLORNULL);
  GX_SetTevSwapMode(GX_TEVSTAGE0, GX_TEV_SWAP0, GX_TEV_SWAP0);
  GX_SetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_TEXC);
  GX_SetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVREG0);

  // Stage 1: REG1 = TEX0(BBBB) -> broadcasts vel into R, G, B
  GX_SetTevOrder(GX_TEVSTAGE1, GX_TEXCOORD0, GX_TEXMAP0, GX_COLORNULL);
  GX_SetTevSwapMode(GX_TEVSTAGE1, GX_TEV_SWAP0, GX_TEV_SWAP1);
  GX_SetTevColorIn(GX_TEVSTAGE1, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_TEXC);
  GX_SetTevColorOp(GX_TEVSTAGE1, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVREG1);

  // Stage 2: REG1 = REG1 + TEX1(BBBB) - 128 -> vel_new = vel + g * dt^2 in R, G, B
  GX_SetTevOrder(GX_TEVSTAGE2, GX_TEXCOORD0, GX_TEXMAP1, GX_COLORNULL);
  GX_SetTevSwapMode(GX_TEVSTAGE2, GX_TEV_SWAP0, GX_TEV_SWAP1);
  GX_SetTevColorIn(GX_TEVSTAGE2, GX_CC_ZERO, GX_CC_TEXC, GX_CC_ONE, GX_CC_C1);
  GX_SetTevColorOp(GX_TEVSTAGE2, GX_TEV_ADD, GX_TB_SUBHALF, GX_CS_SCALE_1, GX_TRUE, GX_TEVREG1);

  // Stage 3: REG0 = REG0 + TEX1 - 128 (TB_SUBHALF) -> REG0.b = vel_new, R/G shifted by -128 in s11
  GX_SetTevOrder(GX_TEVSTAGE3, GX_TEXCOORD0, GX_TEXMAP1, GX_COLORNULL);
  GX_SetTevSwapMode(GX_TEVSTAGE3, GX_TEV_SWAP0, GX_TEV_SWAP0);
  GX_SetTevColorIn(GX_TEVSTAGE3, GX_CC_ZERO, GX_CC_TEXC, GX_CC_ONE, GX_CC_C0);
  GX_SetTevColorOp(GX_TEVSTAGE3, GX_TEV_ADD, GX_TB_SUBHALF, GX_CS_SCALE_1, GX_FALSE, GX_TEVREG0);

  // Stage 4: REG2.r = 255 - vel_new (carry threshold)
  GX_SetTevOrder(GX_TEVSTAGE4, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLORNULL);
  GX_SetTevColorIn(GX_TEVSTAGE4, GX_CC_C1, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ONE);
  GX_SetTevColorOp(GX_TEVSTAGE4, GX_TEV_SUB, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVREG2);

  // Stage 5: carry mask
  GX_SetTevOrder(GX_TEVSTAGE5, GX_TEXCOORD0, GX_TEXMAP0, GX_COLORNULL);
  GX_SetTevKColorSel(GX_TEVSTAGE5, GX_TEV_KCSEL_K0);
  GX_SetTevColorIn(GX_TEVSTAGE5, GX_CC_TEXC, GX_CC_C2, GX_CC_KONST, GX_CC_ZERO);
  GX_SetTevColorOp(GX_TEVSTAGE5, GX_TEV_COMP_R8_GT, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVREG2);

  // Stage 6: add vel_new to R
  GX_SetTevOrder(GX_TEVSTAGE6, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLORNULL);
  GX_SetTevKColorSel(GX_TEVSTAGE6, GX_TEV_KCSEL_K1);
  GX_SetTevColorIn(GX_TEVSTAGE6, GX_CC_ZERO, GX_CC_C1, GX_CC_KONST, GX_CC_C0);
  GX_SetTevColorOp(GX_TEVSTAGE6, GX_TEV_ADD, GX_TB_ADDHALF, GX_CS_SCALE_1, GX_FALSE, GX_TEVREG0);

  // Stage 7: subtract 255 from R and 1 from G on carry
  GX_SetTevOrder(GX_TEVSTAGE7, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLORNULL);
  GX_SetTevColorIn(GX_TEVSTAGE7, GX_CC_C2, GX_CC_ZERO, GX_CC_ZERO, GX_CC_C0);
  GX_SetTevColorOp(GX_TEVSTAGE7, GX_TEV_SUB, GX_TB_ZERO, GX_CS_SCALE_1, GX_FALSE, GX_TEVREG0);

  // Stage 8: add +2 to G on carry and restore +128 via TB_ADDHALF
  GX_SetNumTevStages(9);
  GX_SetTevOrder(GX_TEVSTAGE8, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLORNULL);
  GX_SetTevKColorSel(GX_TEVSTAGE8, GX_TEV_KCSEL_K2);
  GX_SetTevKAlphaSel(GX_TEVSTAGE8, GX_TEV_KASEL_K0_A);
  GX_SetTevColorIn(GX_TEVSTAGE8, GX_CC_C2, GX_CC_ZERO, GX_CC_KONST, GX_CC_C0);
  GX_SetTevColorOp(GX_TEVSTAGE8, GX_TEV_COMP_R8_GT, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
  GX_SetTevAlphaIn(GX_TEVSTAGE8, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_KONST);
  GX_SetTevAlphaOp(GX_TEVSTAGE8, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);

  GX_Begin(GX_QUADS, GX_VTXFMT1, 4);
  GX_Position2s16(0, 0);             GX_Color4u8(255, 255, 255, 255); GX_TexCoord2f32(0.0f, 0.0f);
  GX_Position2s16(64 * 16, 0);       GX_Color4u8(255, 255, 255, 255); GX_TexCoord2f32(1.0f, 0.0f);
  GX_Position2s16(64 * 16, 4 * 16);  GX_Color4u8(255, 255, 255, 255); GX_TexCoord2f32(1.0f, 1.0f);
  GX_Position2s16(0, 4 * 16);        GX_Color4u8(255, 255, 255, 255); GX_TexCoord2f32(0.0f, 1.0f);
  GX_End();

  GX_DrawDone();

  for (int i = 0; i != count; ++i) {
    Particle& p = *(pts + i);
    if (p.orbit) continue;
    GXColor colX = {0, 0, 0, 0}, colY = {0, 0, 0, 0};
    GX_PeekARGB((u16)(i * 2 + 0), 0, &colX);
    GX_PeekARGB((u16)(i * 2 + 1), 0, &colY);
    const int x16 = ((int)colX.g << 8) | (int)colX.r;
    const int y16 = ((int)colY.g << 8) | (int)colY.r;
    p.x = (float)(x16 - 32768 - 3904) / kScale;
    if (p.wave > 0.001f) p.x += sinf(p.age * p.wave) * 40.0f * dt;
    p.y = (float)(y16 - 32768 - 3904) / kScale;
    p.vx = ((float)((int)colX.b - 192) / kScale) * invDt;
    p.vy = ((float)((int)colY.b - 192) / kScale) * invDt;
  }

  GX_SetVtxDesc(GX_VA_TEX0, GX_NONE);
  GX_SetNumTevStages(1);
  GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLOR0A0);
  GX_SetTevOp(GX_TEVSTAGE0, GX_PASSCLR);
  GX_Begin(GX_QUADS, GX_VTXFMT0, 4);
  GX_Position2s16(0, 0);             GX_Color4u8(10, 12, 20, 255);
  GX_Position2s16(128 * 16, 0);      GX_Color4u8(10, 12, 20, 255);
  GX_Position2s16(128 * 16, 8 * 16); GX_Color4u8(10, 12, 20, 255);
  GX_Position2s16(0, 8 * 16);        GX_Color4u8(10, 12, 20, 255);
  GX_End();

  GX_LoadProjectionMtx(s_proj, GX_ORTHOGRAPHIC);
  gxRestoreState();
}

} // namespace lura
