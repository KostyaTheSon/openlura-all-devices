/* scene.h — the platform-neutral "display list" the engine emits each frame.
 *
 * On Wii this maps 1:1 onto GX immediate-mode vertex submission:
 *   TRIANGLES/TRI_STRIP/TRI_FAN -> GX_Begin(GX_TRIANGLES/GX_TRIANGLESTRIP/GX_TRIANGLEFAN)
 *   vertex {x,y,rgba}           -> GX_Position2f32 + GX_Color4u8  (GX_VTXFMT0)
 *   TEXT_QUADS vertex {x,y,uv}  -> GX_VTXFMT1 + A8 font texture, TEV: rgb=VTX, a=VTX*TEX
 * The software backend (PC showcase tool) rasterizes exactly the same lists.
 */
#pragma once
#include <cstdint>
#include <cstring>

namespace lura {

struct SceneVertex {
  float x, y;
  float u, v;             // font atlas coords (text quads only)
  uint8_t r, g, b, a;
};

enum PrimKind : uint8_t {
  PRIM_TRIANGLES = 0,     // -> GX_TRIANGLES
  PRIM_TRI_STRIP,         // -> GX_TRIANGLESTRIP
  PRIM_TRI_FAN,           // -> GX_TRIANGLEFAN
  PRIM_TEXT_QUADS,        // -> GX_QUADS, A8 texture, per-glyph quads
  PRIM_RADIAL_QUAD,       // -> GX_QUADS, TEV Indirect r^2 + 1D LUT
  PRIM_BEZIER_QUAD,       // -> GX T&L PNMTX1..9 matrix-palette Bezier stroke
};

struct ScenePrim {
  uint8_t kind;
  uint32_t start;         // first vertex index
  uint32_t count;
};

// Capacities: worst-case frame measured ~9k verts; keep generous headroom.
constexpr uint32_t SCENE_MAX_VERTS = 48 * 1024;
constexpr uint32_t SCENE_MAX_PRIMS = 2048;

struct Scene {
  SceneVertex* verts = nullptr;   // caller-owned buffers (MEM2 on Wii)
  ScenePrim* prims = nullptr;
  uint32_t nVerts = 0, nPrims = 0;
  uint32_t maxVerts = SCENE_MAX_VERTS, maxPrims = SCENE_MAX_PRIMS;
  uint8_t bgR = 10, bgG = 12, bgB = 20; // clear color (demo backdrop)

  void reset() { nVerts = 0; nPrims = 0; }
  float lastX = 0, lastY = 0, lastU = 0, lastV = 0;  // sanitization memory

  // begin a primitive; returns false if the scene is full (geometry dropped)
  bool begin(PrimKind kind, uint32_t reserveVerts) {
    if (nVerts + reserveVerts > maxVerts || nPrims >= maxPrims) return false;
    ScenePrim& p = prims[nPrims++];
    p.kind = kind; p.start = nVerts; p.count = 0;
    return true;
  }
  // Real-hardware safety net: the Gekko FPU contracts a*b+c into a single
  // fused op (x86/Dolphin do not), so a morph edge case can produce a NaN or
  // runaway coordinate on console only. A NaN vertex makes GX clip the whole
  // triangle (visible as missing mouth/stroke fragments on a real Wii), so
  // every coordinate is pinned to the last finite one before it lands in the
  // display list. Costs two compares per vertex; never triggers on PC.
  void sanitize(float& x, float& y) {
    if (!(x == x) || x > 1e5f || x < -1e5f) x = lastX; else lastX = x;
    if (!(y == y) || y > 1e5f || y < -1e5f) y = lastY; else lastY = y;
  }
  void vert(float x, float y, uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    sanitize(x, y);
    SceneVertex& v = verts[nVerts++];
    v.x = x; v.y = y; v.u = 0; v.v = 0; v.r = r; v.g = g; v.b = b; v.a = a;
  }
  void vertUV(float x, float y, float u, float v, uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    sanitize(x, y);
    if (!(u == u)) u = lastU; else lastU = u;
    if (!(v == v)) v = lastV; else lastV = v;
    SceneVertex& q = verts[nVerts++];
    q.x = x; q.y = y; q.u = u; q.v = v; q.r = r; q.g = g; q.b = b; q.a = a;
  }
  void end() {
    prims[nPrims - 1].count = nVerts - prims[nPrims - 1].start;
  }
  void abortPrim() {  // ran out of space mid-prim
    nVerts = prims[nPrims - 1].start;
    nPrims--;
  }
};

// colors from face.css / original app palette
struct RGBA { uint8_t r, g, b, a; };
constexpr RGBA COL_LINE   = {245, 247, 252, 255}; // currentColor (.lura-host svg)
constexpr RGBA COL_GLOW   = {123, 150, 255, 255}; // --lura-glow  #7b96ff
constexpr RGBA COL_BLUSH  = {255, 158, 201, 255}; // --lura-blush #ff9ec9
constexpr RGBA COL_CHEEK  = {255, 150, 190, 255}; // var(--blush, #ff96be) stroke fallback

inline RGBA withAlpha(RGBA c, float a) {
  if (a < 0) a = 0;
  if (a > 1) a = 1;
  c.a = (uint8_t)(a * 255.0f + 0.5f);
  return c;
}

} // namespace lura
