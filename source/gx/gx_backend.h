/* gx_backend.h — Wii/GX presentation layer for the OpenLura port.
 *
 * Scene display lists -> GX immediate-mode vertex submission:
 *   GX_VTXFMT0: GX_POS_XY f32 + GX_CLR_RGBA8        (all geometry)
 *   GX_VTXFMT1: + GX_TEX_ST f32                     (text quads, A8 atlas)
 *   TEV stage0: color = rasterized vertex color; alpha = vertex.a × tex.a
 *   blend: GX_BM_BLEND / SRCALPHA, INVSRCALPHA (SVG source-over)
 *   Z: disabled (2D painter's order), culling: none
 * The radial gradients and soft alpha everywhere are per-vertex colors:
 * the Flipper interpolates them in hardware — no texture, no CPU fill.
 */
#pragma once
#include "../core/scene.h"

namespace lura {

struct GxVideo {
  int fbW = 640, fbH = 480;
  bool progressive = false;
  bool wide = false;        // 16:9 anamorphic (Wii system setting)
  float effW = 640.0f;      // square-pixel-equivalent width of the raster
};

// Boot the video/GX subsystem. Returns the chosen mode info.
GxVideo gxInit();
// Begin/end a frame; submit() must be called between begin and end.
void gxBeginFrame();
void gxSubmitScene(const Scene& s);
extern int g_wiiRawFps;
void gxBeginWorkTimer();
void gxEndFrame();

// IR-pointer cursor overlay. fx/fy are full-screen fractions (0..1) as
// produced by the Wiimote (ir.sx/640, ir.sy/480); the arrow is drawn on top
// of the scene by gxSubmitScene(). When the IR fix flickers out, the cursor
// lingers for a few frames at its last position instead of blinking.
void gxSetCursor(float fx, float fy, bool visible);
extern "C" void gxTevStepParticles(void* particles, int count, float dt);


} // namespace lura
