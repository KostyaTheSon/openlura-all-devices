#include "gx_tess.h"
/* gx_backend.cpp — Wii/Flipper GX presentation layer.
 *
 * Everything the engine draws is a flat-colored triangle/quad run with
 * per-vertex RGBA. GX renders those in hardware: the CPU only streams
 * vertices into the FIFO (immediate mode), and the fixed-function pipeline
 * does rasterization, Gouraud interpolation and src-over blending.
 *
 * Pipeline (configured once at init, never switched afterwards):
 *   - one vertex format: POS_XY f32 + TEX0_ST f32 + CLR_RGBA8, all direct
 *   - one texture: the 1024x512 glyph atlas as GX_TF_IA8 (I=255,
 *     A = coverage), 4x4-tiled, linear filtered, clamped
 *   - one texgen: GX_TG_MTX3x4 / GX_TG_TEX0 / GX_TEXMTX0 (loaded identity)
 *   - one TEV stage: GX_MODULATE  ->  rgb = vtxRGB * 1, a = vtxA * coverage
 *   - flat (untextured) prims point their UVs at a reserved opaque white
 *     4x4 patch in the atlas corner, so geometry and text share the exact
 *     same TEV path and no GX state changes mid-frame
 *   - blend GX_BM_BLEND SRCALPHA/INVSRCALPHA = SVG source-over; Z off,
 *     culling off (2D painter's order)
 *
 * SVG radial gradients became triangle fans whose vertices carry the stop
 * colors — the Flipper's per-vertex color interpolation is the blur filter.
 */
#include "gx_backend.h"
#include "../core/lura.h"          // fontAtlas() decode (shared with PC)
#include <gccore.h>
#include <ogc/conf.h>
#include <ogc/lwp_watchdog.h>
#include <malloc.h>
#include <string.h>
#include <math.h>
#include <stdio.h>

namespace lura {
namespace {

constexpr u32 kFifoSize = 256 * 1024;
static u8 s_fifo[kFifoSize] __attribute__((aligned(32)));

static GXRModeObj* s_rmode = nullptr;
static void* s_xfb[2] = {nullptr, nullptr};      // presented 720-stride XFBs
static u32 s_fb = 0;
static Mtx44 s_proj;
static int s_fbW = 640, s_fbH = 480;   // s_fbW = XFB stride / VI window width
static int s_efbW = 640;               // Flipper EFB render width (hardware max)
static u32 s_outBytes = 0;
// letterbox transform (viewBox -> framebuffer px:  px = v * s_scale + s_o?)
static float s_scale = 0.64f, s_ox = 0.0f, s_oy = 0.0f;
static float s_weff = 640.0f;      // square-pixel-equivalent raster width
static bool s_wide = false;        // 16:9 anamorphic mode active

// ---- IR cursor overlay state -------------------------------------------------
static float s_curFx = 0.0f, s_curFy = 0.0f;   // full-screen fractions
static int s_curHold = 0;                       // frames left to keep drawing

// ---- font atlas: decoded coverage -> GX 4x4-tiled RGBA8 texture ----------
static u8* s_fontTex = nullptr;
static GXTexObj s_fontObj;
static bool s_fontReady = false;
// separate tiny opaque-white texture for flat (non-text) geometry: sampling a
// reserved patch inside the big atlas proved unreliable, a small texture
// swapped in per prim is both simple and proven (gxtest round 6).
static u8 s_whiteTex[8 * 8 * 2] __attribute__((aligned(32)));
static GXTexObj s_whiteObj;
static bool s_whiteReady = false;

static void buildFontTexture() {
  if (s_fontReady) return;
  const u32 W = FONT_ATLAS_W, H = FONT_ATLAS_H; // 1024x512
  const uint8_t* lin = fontAtlas();              // decoded coverage, W*H bytes
  // GX_TF_IA8: 4x4-texel blocks of 32 bytes (8 bytes per row of 4 texels),
  // each 16-bit sample as byte0 = alpha, byte1 = intensity -- the order both
  // of Dolphin 5.0's IA8 decoders (generic C and SSSE3 x64) and the GX
  // hardware expect. The previous *linear* [A,I] packing decoded as
  // scrambled slices (shredded glyphs); [I,A] swaps alpha/intensity.
  // I=255 everywhere and A = glyph coverage, so GX_MODULATE yields
  // rgb = vtxRGB and a = vtxA * coverage. (RGBA8 turned out unusable in the
  // Dolphin 5.0 OGL backend; IA8 also halves the atlas footprint.)
  s_fontTex = (u8*)memalign(32, W * H * 2);
  for (u32 i = 0; i < W * H * 2; ++i) s_fontTex[i] = 0;
  for (u32 y = 0; y < H; ++y) for (u32 x = 0; x < W; ++x) {
    const u32 blk = ((y / 4) * (W / 4) + (x / 4)) * 32;
    const u32 t = (y % 4) * 4 + (x % 4);
    s_fontTex[blk + t * 2 + 0] = lin[y * W + x];  // A = coverage
    s_fontTex[blk + t * 2 + 1] = 0xff;            // I = white
  }
  DCFlushRange(s_fontTex, W * H * 2);
  GX_InitTexObj(&s_fontObj, s_fontTex, W, H, GX_TF_IA8, GX_CLAMP, GX_CLAMP, GX_FALSE);
  GX_InitTexObjLOD(&s_fontObj, GX_LINEAR, GX_LINEAR, 0.0f, 0.0f, 0.0f,
                   GX_FALSE, GX_FALSE, GX_ANISO_1);
  s_fontReady = true;
  if (!s_whiteReady) {
    for (u32 i = 0; i < 64 * 2; ++i) s_whiteTex[i] = 0xff;  // uniform: tiling irrelevant
    DCFlushRange(s_whiteTex, sizeof s_whiteTex);
    GX_InitTexObj(&s_whiteObj, s_whiteTex, 8, 8, GX_TF_IA8, GX_CLAMP, GX_CLAMP, GX_FALSE);
    GX_InitTexObjLOD(&s_whiteObj, GX_NEAR, GX_NEAR, 0.0f, 0.0f, 0.0f,
                     GX_FALSE, GX_FALSE, GX_ANISO_1);
    s_whiteReady = true;
  }
}

// ---- one-time render state ------------------------------------------------
static bool s_stateInit = false;

static void setupRenderState() {
  if (s_stateInit) return;
  buildFontTexture();

  // single unified fmt1: pos2f + st2f + rgba8 (zero mid-frame pipeline changes)
  GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XY, GX_F32, 0);
  GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
  GX_SetVtxAttrFmt(GX_VTXFMT1, GX_VA_POS, GX_POS_XY, GX_F32, 0);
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
  GX_SetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX3x4, GX_TG_TEX0, GX_TEXMTX0);
  GX_SetNumTevStages(1);
  GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0);
  GX_SetTevKColorSel(GX_TEVSTAGE0, GX_TEV_KCSEL_1);
  GX_SetTevKAlphaSel(GX_TEVSTAGE0, GX_TEV_KASEL_1);
  GX_SetTevOp(GX_TEVSTAGE0, GX_MODULATE);   // rgb=vtx*I, a=vtxA*coverage
  GX_LoadTexObj(&s_fontObj, GX_TEXMAP0);
  Mtx id34; guMtxIdentity(id34);           // explicit identity texmtx (proven
  GX_LoadTexMtxImm(id34, GX_TEXMTX0, GX_MTX3x4);  // combo in gxtest probe)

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
extern "C" void gxRestoreState() {
  GX_SetNumIndStages(0);
  GX_SetNumTevStages(1);
  GX_SetTevSwapMode(GX_TEVSTAGE0, GX_TEV_SWAP0, GX_TEV_SWAP0);
  GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0);
  GX_SetTevOp(GX_TEVSTAGE0, GX_MODULATE);
  GX_SetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX3x4, GX_TG_TEX0, GX_TEXMTX0);
  GX_LoadTexObj(&s_fontObj, GX_TEXMAP0);
}



// ---- IR cursor ---------------------------------------------------------------
// Classic pointer arrow: two triangles (spike + tail) in framebuffer-pixel
// offsets from the tip, drawn three times -- drop shadow, dark outline
// (1.25x scaled about the tip, so the white tip stays pixel-exact at the IR
// fix), then the white body. Flat white texture + MODULATE = solid color.
static void drawCursor() {
  if (s_curHold <= 0) return;
  --s_curHold;
  const float k = 1.0f / s_scale;   // 1 square-equivalent px in viewBox units
  const float cx = (s_curFx * s_weff - s_ox) * k;
  const float cy = (s_curFy * (float)s_fbH - s_oy) * k;
  static const float SPIKE[3][2] = {{0.0f, 0.0f}, {0.0f, 24.0f}, {18.0f, 17.0f}};
  static const float TAIL[3][2]  = {{6.0f, 21.6f}, {10.8f, 19.8f}, {12.6f, 28.2f}};

  GX_LoadTexObj(&s_whiteObj, GX_TEXMAP0);
  struct Pass { float scale, dx, dy; u8 r, g, b, a; };
  static const Pass passes[3] = {
    {1.25f, 3.0f, 3.0f,   0,   0,   0, 105},   // drop shadow
    {1.25f, 0.0f, 0.0f,  18,  22,  34, 255},   // outline
    {1.00f, 0.0f, 0.0f, 255, 255, 255, 255},   // body
  };
  for (int p = 0; p < 3; ++p) {
    const Pass& ps = passes[p];
    GX_Begin(GX_TRIANGLES, GX_VTXFMT1, 6);
    for (int t = 0; t < 2; ++t) {
      const float (*tri)[2] = (t == 0) ? SPIKE : TAIL;
      for (int i = 0; i < 3; ++i) {
        const float x = cx + (tri[i][0] * ps.scale + ps.dx) * k;
        const float y = cy + (tri[i][1] * ps.scale + ps.dy) * k;
        GX_Position2f32(x, y);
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
  // accept slightly-out-of-screen fixes; reject NaN/garbage
  if (visible && fx == fx && fy == fy && fx > -0.2f && fx < 1.2f &&
      fy > -0.2f && fy < 1.2f) {
    s_curFx = fx;
    s_curFy = fy;
    s_curHold = 8;   // linger ~8 frames when the IR fix flickers out
  }
}

GxVideo gxInit() {
  GxVideo out;
  CONF_Init();                        // populate __confBuf before anything reads it
  VIDEO_Init();
  s_rmode = VIDEO_GetPreferredMode(nullptr);

  // ---- full BT.601 line: 720 active samples --------------------------------
  // The VI scans a fixed 720-sample line and displays the window
  // [viXOrigin, viXOrigin+viWidth) of the XFB 1:1 (VIDEO_Configure even
  // clamps viXOrigin+viWidth <= 720). libogc's stock modes set viWidth=640,
  // so the console blanks 80 samples per line -- displays/adapters that
  // expect a full 720x480 raster show that blanking as pillarboxes, no
  // matter what the TV's aspect setting says. Fix: stride and window 720.
  // The EFB itself is 640 px wide (Flipper hardware cap), so gxEndFrame()
  // VI hardware horizontal scaler stretches the 640-px XFB across 704 active samples.
  s_rmode->fbWidth = 640;
  s_rmode->viWidth = 704;
  s_rmode->viXOrigin = (720 - 704) / 2;

  s_outBytes = (u32)704 * s_rmode->xfbHeight * 2u;   // RGB565
  for (int i = 0; i < 2; ++i) {
    s_xfb[i] = memalign(32, s_outBytes);
    memset(s_xfb[i], 0, s_outBytes);   // no garbage frame before first submit
  }

  VIDEO_Configure(s_rmode);
  VIDEO_SetNextFramebuffer(MEM_K0_TO_K1(s_xfb[0]));
  VIDEO_SetBlack(TRUE);
  VIDEO_Flush();
  VIDEO_WaitVSync();
  if (s_rmode->viTVMode & VI_NON_INTERLACE) VIDEO_WaitVSync();

  GX_Init(s_fifo, kFifoSize);

  s_fbW = s_rmode->fbWidth;
  s_fbH = s_rmode->efbHeight;

  GXColor bg = {kClearR, kClearG, kClearB, 255};
  GX_SetCopyClear(bg, 0x00ffffff);
  GX_SetViewport(0, 0, s_efbW, s_fbH, 0, 1);
  GX_SetScissor(0, 0, s_efbW, s_fbH);

  // ---- aspect: follow the Wii system setting (Menu > Screen > Aspect) ----
  // The VI/TV chain stretches the 640-wide raster horizontally only when the
  // console is set to 16:9 -- first-party widescreen games rely on exactly
  // that: Flipper's EFB is 640 px wide max, so Wii 16:9 is always anamorphic
  // (a 720x480 framebuffer is not renderable; the disp-copy horizontal
  // upscale to 720 would just blur the same 640 px of EFB). So lay the scene
  // out in square-pixel-equivalent space (Weff = fbH * aspect) and compress
  // horizontally when mapping view units -> EFB px. 4:3 reduces to the old
  // square-pixel math exactly. Displays that demand a full 720-sample BT.601
  // (CONF_Init moved to top of gxInit)
  s_wide = (CONF_GetAspectRatio() == CONF_ASPECT_16_9);
  const float aspect = s_wide ? 16.0f / 9.0f : 4.0f / 3.0f;
  s_weff = (float)s_fbH * aspect;

  // letterbox the 1000x640 viewbox into the equivalent-space raster; the
  // ortho matrix maps viewbox space to EFB space (y flipped: GX NDC +1 = top).
  // Same formula as Demo::layout() so engine hit-testing and pixels agree.
  s_scale = 1.0f; s_ox = 0.0f; s_oy = 0.0f;
  guOrtho(s_proj, 0.0f, (float)s_fbH, 0.0f, s_weff, -100.0f, 100.0f);
  GX_LoadProjectionMtx(s_proj, GX_ORTHOGRAPHIC);

  f32 yScale = 1.0f;
  u32 xfbH = GX_SetDispCopyYScale(yScale);
  xfbH = s_rmode->xfbHeight;
  xfbH = s_rmode->xfbHeight;
  GX_SetDispCopySrc(0, 0, s_efbW, s_fbH);       // 640 px of EFB, 1:1 ...
  GX_SetDispCopyDst(s_efbW, xfbH);   // dst stride == stride of the copy's
  // actual destination buffer: the 640-stride scratch XFB under LINE720
  // (the 720-stride presented buffer is filled by the CPU stretch, never by
  // the copy), the presented XFB otherwise. Both are 640 here; feeding the
  // register a stride wider than the copy width made Dolphin's strided
  // readback conversion emit 16-px-period hue garbage (real VI needs the
  // register to match the destination buffer either way).
  static u8 s_flatVFilter[7] = {0, 0, 21, 22, 21, 0, 0};
  GX_SetCopyFilter(GX_FALSE, s_rmode->sample_pattern, GX_FALSE, s_flatVFilter);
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

void gxBeginFrame() {
  // nothing to do — the EFB clear color comes from the scene bg in submit()
}

void gxSubmitScene(const Scene& sc) {
  GXColor bg = {sc.bgR, sc.bgG, sc.bgB, 255};
  GX_SetCopyClear(bg, 0x00ffffff);

  int curTex = -1;
  for (u32 i = 0; i < sc.nPrims; ++i) {
    const ScenePrim& p = sc.prims[i];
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
    const SceneVertex* v = sc.verts + p.start;
    if (wantText) {
      GX_Begin(prim, GX_VTXFMT1, p.count);
      for (u32 k = 0; k < p.count; ++k, ++v) {
        GX_Position2f32(v->x, v->y);
        GX_Color1u32(*reinterpret_cast<const u32*>(&v->r));
        GX_TexCoord2f32(v->u, v->v);
      }
    } else {
      GX_Begin(prim, GX_VTXFMT0, p.count);
      for (u32 k = 0; k < p.count; ++k, ++v) {
        GX_Position2f32(v->x, v->y);
        GX_Color1u32(*reinterpret_cast<const u32*>(&v->r));
      }
    }
    GX_End();
  }

  if (curTex != 1) {
    GX_SetVtxDesc(GX_VA_TEX0, GX_DIRECT);
    GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0);
    GX_SetTevOp(GX_TEVSTAGE0, GX_MODULATE);
  }
  GX_LoadTexObj(&s_whiteObj, GX_TEXMAP0);
  drawCursor();   // IR pointer overlay, always on top of the scene
}

int g_wiiRawFps = 0;
static u64 s_workStart = 0;
static float s_rawSmooth = 0.0f;

void gxBeginWorkTimer() {
  s_workStart = gettime();
}

void gxEndFrame() {
  GX_CopyDisp(MEM_K0_TO_K1(s_xfb[s_fb]), GX_TRUE);
  VIDEO_SetNextFramebuffer(MEM_K0_TO_K1(s_xfb[s_fb]));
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


} // namespace lura

namespace lura {
namespace {
static u8 s_tevPartInA[64 * 4 * 4] __attribute__((aligned(32)));
static u8 s_tevPartInB[64 * 4 * 4] __attribute__((aligned(32)));
static u8 s_tevPartOut[64 * 4 * 4] __attribute__((aligned(32)));
static GXTexObj s_tevPartTexA, s_tevPartTexB;
static bool s_tevPartReady = false;

static inline void packPartTile(u8* dst, int col, u8 r, u8 g, u8 b, u8 a) {
  const int blk = (col >> 2) * 64 + (col & 3) * 2;
  for (int ly = 0; ly < 4; ++ly) {
    dst[blk + ly * 8 + 0] = a;
    dst[blk + ly * 8 + 1] = r;
    dst[blk + ly * 8 + 32] = g;
    dst[blk + ly * 8 + 33] = b;
  }
}
} // namespace

extern "C" void gxRestoreState();

extern "C" void gxTevStepParticles(void* particlesPtr, int count, float dt) {
  if (!particlesPtr || count <= 0) return;
  if (count > 32) count = 32;
  Particle* pts = static_cast<Particle*>(particlesPtr);

  if (!s_tevPartReady) {
    memset(s_tevPartInA, 0, sizeof(s_tevPartInA));
    memset(s_tevPartInB, 0, sizeof(s_tevPartInB));
    memset(s_tevPartOut, 0, sizeof(s_tevPartOut));
    GX_InitTexObj(&s_tevPartTexA, s_tevPartInA, 64, 4, GX_TF_RGBA8, GX_CLAMP, GX_CLAMP, GX_FALSE);
    GX_InitTexObjLOD(&s_tevPartTexA, GX_NEAR, GX_NEAR, 0.0f, 0.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
    GX_InitTexObj(&s_tevPartTexB, s_tevPartInB, 64, 4, GX_TF_RGBA8, GX_CLAMP, GX_CLAMP, GX_FALSE);
    GX_InitTexObjLOD(&s_tevPartTexB, GX_NEAR, GX_NEAR, 0.0f, 0.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
    s_tevPartReady = true;
  }

  // Full TEV kinematics (Q11.5): R:G = 16-bit pos, B = 8-bit velocity step (+128 bias) + gravity impulse
  constexpr float kScale = 32.0f;
  const float invDt = (dt > 1e-5f) ? (1.0f / dt) : 60.0f;
  for (int i = 0; i < count; ++i) {
    Particle& p = pts[i];
    int x16 = (int)lrintf(p.x * kScale) + 32768;
    int y16 = (int)lrintf(p.y * kScale) + 32768;
    if (x16 < 1) x16 = 1; else if (x16 > 65534) x16 = 65534;
    if (y16 < 1) y16 = 1; else if (y16 > 65534) y16 = 65534;

    const float waveDx = (!p.orbit && p.wave > 0.001f) ? (sinf(p.age * p.wave) * 40.0f * dt) : 0.0f;
    const float gStepF = (!p.orbit) ? (p.g * dt * dt * kScale) : 0.0f;
    int vxB = (int)lrintf(p.vx * dt * kScale) + 128;
    int vyB = (int)lrintf(p.vy * dt * kScale) + 128;
    if (vxB < 0) vxB = 0; else if (vxB > 255) vxB = 255;
    if (vyB < 0) vyB = 0; else if (vyB > 255) vyB = 255;
    int gyB = (int)lrintf(gStepF);
    if (gyB < 0) gyB = 0; else if (gyB > 127) gyB = 127;

    // Constant bias 3840 (0x0F00) + wave drift; TEV itself adds REG0.b (v_new + 128) into pos16!
    int dx16 = ((int)lrintf(waveDx * kScale) + 3840) & 0xFFFF;
    int dy16 = 3840;

    packPartTile(s_tevPartInA, i * 2 + 0, (u8)(x16 & 0xFF), (u8)(x16 >> 8), (u8)vxB, 255);
    packPartTile(s_tevPartInA, i * 2 + 1, (u8)(y16 & 0xFF), (u8)(y16 >> 8), (u8)vyB, 255);
    packPartTile(s_tevPartInB, i * 2 + 0, (u8)(dx16 & 0xFF), (u8)(dx16 >> 8), 0, 0);
    packPartTile(s_tevPartInB, i * 2 + 1, (u8)(dy16 & 0xFF), (u8)(dy16 >> 8), (u8)gyB, 0);
  }

  DCFlushRange(s_tevPartInA, sizeof(s_tevPartInA));
  DCFlushRange(s_tevPartInB, sizeof(s_tevPartInB));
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

  // Use 1:1 pixel-exact ortho (640x480) so (0,0)->(64,4) hits exact texels in 4:3 and 16:9
  Mtx44 pixProj;
  guOrtho(pixProj, 0.0f, (float)s_fbH, 0.0f, (float)s_efbW, -1.0f, 1.0f);
  GX_LoadProjectionMtx(pixProj, GX_ORTHOGRAPHIC);

  GX_LoadTexObj(&s_tevPartTexA, GX_TEXMAP0);
  GX_LoadTexObj(&s_tevPartTexB, GX_TEXMAP1);
  GX_SetNumTevStages(11);

  // SWAP1 routes Blue (velocity) into Red channel on hardware!
  GX_SetTevSwapModeTable(GX_TEV_SWAP1, GX_CH_BLUE, GX_CH_BLUE, GX_CH_BLUE, GX_CH_ALPHA);

  GXColor kCarry = {255, 1, 0, 255};
  GXColor kOneR  = {1, 0, 0, 255};
  GXColor kTwoG  = {0, 2, 0, 255};
  GX_SetTevKColor(GX_KCOLOR0, kCarry);
  GX_SetTevKColor(GX_KCOLOR1, kOneR);
  GX_SetTevKColor(GX_KCOLOR2, kTwoG);

  // Stage 0: REG0 = TEX0 (R=pos_lo, G=pos_hi, B=v_old+128)
  GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLORNULL);
  GX_SetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_TEXC);
  GX_SetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVREG0);

  // Stage 1: REG0 += TEX1 (REG0.b = v_new + 128; REG0.rg = pos + 3840)
  GX_SetTevOrder(GX_TEVSTAGE1, GX_TEXCOORD0, GX_TEXMAP1, GX_COLORNULL);
  GX_SetTevColorIn(GX_TEVSTAGE1, GX_CC_ZERO, GX_CC_TEXC, GX_CC_ONE, GX_CC_C0);
  GX_SetTevColorOp(GX_TEVSTAGE1, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_FALSE, GX_TEVREG0);

  // Stage 2: REG1 = {(TEX0.b + TEX1.b), 0, 0} via hardware texture channel swap SWAP1!
  GXColor kMaskR = {255, 0, 0, 255};
  GX_SetTevKColor(GX_KCOLOR3, kMaskR);
  GX_SetTevOrder(GX_TEVSTAGE2, GX_TEXCOORD0, GX_TEXMAP0, GX_COLORNULL);
  GX_SetTevSwapMode(GX_TEVSTAGE2, GX_TEV_SWAP0, GX_TEV_SWAP1);
  GX_SetTevKColorSel(GX_TEVSTAGE2, GX_TEV_KCSEL_K3);
  GX_SetTevColorIn(GX_TEVSTAGE2, GX_CC_ZERO, GX_CC_TEXC, GX_CC_KONST, GX_CC_ZERO);
  GX_SetTevColorOp(GX_TEVSTAGE2, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVREG1);

  // Stage 2b: REG1.r += TEX1.b (adds gravity impulse g_step directly in R via SWAP1!)
  GX_SetNumTevStages(11);
  GX_SetTevOrder(GX_TEVSTAGE4, GX_TEXCOORD0, GX_TEXMAP1, GX_COLORNULL);
  GX_SetTevSwapMode(GX_TEVSTAGE4, GX_TEV_SWAP0, GX_TEV_SWAP1);
  GX_SetTevKColorSel(GX_TEVSTAGE4, GX_TEV_KCSEL_K3);
  GX_SetTevColorIn(GX_TEVSTAGE4, GX_CC_ZERO, GX_CC_TEXC, GX_CC_KONST, GX_CC_C1);
  GX_SetTevColorOp(GX_TEVSTAGE4, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVREG1);
  GX_SetTevSwapMode(GX_TEVSTAGE4, GX_TEV_SWAP0, GX_TEV_SWAP0);

  // Stage 3: REG2 = 255 - REG1.r (8-bit complement 255 - (v_new+128))
  GX_SetTevOrder(GX_TEVSTAGE4, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLORNULL);
  GX_SetTevColorIn(GX_TEVSTAGE4, GX_CC_C1, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ONE);
  GX_SetTevColorOp(GX_TEVSTAGE4, GX_TEV_SUB, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVREG2);

  // Stage 4: REG2 = (REG0.r > REG2.r) ? {255, 1, 0, 0} : 0 (carry when pos_lo + (v_new+128) >= 256)
  GX_SetTevOrder(GX_TEVSTAGE5, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLORNULL);
  GX_SetTevKColorSel(GX_TEVSTAGE5, GX_TEV_KCSEL_K0);
  GX_SetTevColorIn(GX_TEVSTAGE5, GX_CC_C0, GX_CC_C2, GX_CC_KONST, GX_CC_ZERO);
  GX_SetTevColorOp(GX_TEVSTAGE5, GX_TEV_COMP_R8_GT, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVREG2);

  // Stage 5: REG0 += REG1 (adds v_new+128 into pos_lo inside TEV!)
  GX_SetTevOrder(GX_TEVSTAGE6, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLORNULL);
  GX_SetTevColorIn(GX_TEVSTAGE6, GX_CC_ZERO, GX_CC_C1, GX_CC_ONE, GX_CC_C0);
  GX_SetTevColorOp(GX_TEVSTAGE6, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_FALSE, GX_TEVREG0);

  // Stage 6: REG0 -= REG2 (R -= 255, G -= 1 on overflow)
  GX_SetTevOrder(GX_TEVSTAGE7, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLORNULL);
  GX_SetTevColorIn(GX_TEVSTAGE7, GX_CC_C2, GX_CC_ZERO, GX_CC_ZERO, GX_CC_C0);
  GX_SetTevColorOp(GX_TEVSTAGE7, GX_TEV_SUB, GX_TB_ZERO, GX_CS_SCALE_1, GX_FALSE, GX_TEVREG0);

  // Stage 7: REG1 = (REG2.r > 0) ? {1, 0, 0, 0} : 0
  GX_SetTevOrder(GX_TEVSTAGE8, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLORNULL);
  GX_SetTevKColorSel(GX_TEVSTAGE8, GX_TEV_KCSEL_K1);
  GX_SetTevColorIn(GX_TEVSTAGE8, GX_CC_C2, GX_CC_ZERO, GX_CC_KONST, GX_CC_ZERO);
  GX_SetTevColorOp(GX_TEVSTAGE8, GX_TEV_COMP_R8_GT, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVREG1);

  // Stage 8: REG0 -= REG1 (completes exact -256 wrap in R)
  GX_SetTevOrder(GX_TEVSTAGE9, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLORNULL);
  GX_SetTevColorIn(GX_TEVSTAGE9, GX_CC_C1, GX_CC_ZERO, GX_CC_ZERO, GX_CC_C0);
  GX_SetTevColorOp(GX_TEVSTAGE9, GX_TEV_SUB, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVREG0);

  // Stage 9: TEVPREV = REG0 + ((REG2.r > 0) ? {0, 2, 0, 0} : 0) (+1 carry to G, B = v_new + 128)
  GX_SetTevOrder(GX_TEVSTAGE10, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLORNULL);
  GX_SetTevKColorSel(GX_TEVSTAGE10, GX_TEV_KCSEL_K2);
  GX_SetTevKAlphaSel(GX_TEVSTAGE10, GX_TEV_KASEL_K2_A);
  GX_SetTevColorIn(GX_TEVSTAGE10, GX_CC_C2, GX_CC_ZERO, GX_CC_KONST, GX_CC_C0);
  GX_SetTevColorOp(GX_TEVSTAGE10, GX_TEV_COMP_R8_GT, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
  GX_SetTevAlphaIn(GX_TEVSTAGE10, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_KONST);
  GX_SetTevAlphaOp(GX_TEVSTAGE10, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);

  GX_Begin(GX_QUADS, GX_VTXFMT1, 4);
  GX_Position2f32(0.0f, 0.0f);  GX_Color4u8(255, 255, 255, 255); GX_TexCoord2f32(0.0f, 0.0f);
  GX_Position2f32(64.0f, 0.0f); GX_Color4u8(255, 255, 255, 255); GX_TexCoord2f32(1.0f, 0.0f);
  GX_Position2f32(64.0f, 4.0f); GX_Color4u8(255, 255, 255, 255); GX_TexCoord2f32(1.0f, 1.0f);
  GX_Position2f32(0.0f, 4.0f);  GX_Color4u8(255, 255, 255, 255); GX_TexCoord2f32(0.0f, 1.0f);
  GX_End();

  GX_SetTexCopySrc(0, 0, 64, 4);
  GX_SetTexCopyDst(64, 4, GX_TF_RGBA8, GX_FALSE);
  GX_DrawDone();

  for (int i = 0; i < count; ++i) {
    Particle& p = pts[i];
    if (p.orbit) continue;
    GXColor colX = {0, 0, 0, 0}, colY = {0, 0, 0, 0};
    GX_PeekARGB((u16)(i * 2 + 0), 0, &colX);
    GX_PeekARGB((u16)(i * 2 + 1), 0, &colY);
    const int x16 = ((int)colX.g << 8) | (int)colX.r;
    const int y16 = ((int)colY.g << 8) | (int)colY.r;
    p.x = (float)(x16 - 32768 - 3968) / kScale;
    p.y = (float)(y16 - 32768 - 3968) / kScale;
    p.vx = ((float)((int)colX.b - 128) / kScale) * invDt;
    p.vy = ((float)((int)colY.b - 128) / kScale) * invDt;
  }

  // Erase the 64x4 scratch rectangle back to scene background
  GX_SetVtxDesc(GX_VA_TEX0, GX_NONE);
  GX_SetNumTevStages(1);
  GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLOR0A0);
  GX_SetTevOp(GX_TEVSTAGE0, GX_PASSCLR);
  GX_Begin(GX_QUADS, GX_VTXFMT0, 4);
  GX_Position2f32(0.0f, 0.0f);   GX_Color4u8(10, 12, 20, 255);
  GX_Position2f32(128.0f, 0.0f); GX_Color4u8(10, 12, 20, 255);
  GX_Position2f32(128.0f, 8.0f); GX_Color4u8(10, 12, 20, 255);
  GX_Position2f32(0.0f, 8.0f);   GX_Color4u8(10, 12, 20, 255);
  GX_End();

  GX_SetVtxDesc(GX_VA_TEX0, GX_DIRECT);
  GX_SetTevKColorSel(GX_TEVSTAGE0, GX_TEV_KCSEL_1);
  GX_SetTevKAlphaSel(GX_TEVSTAGE0, GX_TEV_KASEL_1);
  GX_SetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
  GX_LoadProjectionMtx(s_proj, GX_ORTHOGRAPHIC);
  gxRestoreState();
}
} // namespace lura
