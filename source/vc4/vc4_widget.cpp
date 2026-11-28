#include <jni.h>
#include <android/bitmap.h>
#include <cstdlib>
#include <cmath>
#include <cstring>
#include <algorithm>
#include "../core/lura.h"
#include "../core/demo.h"
#include "vc4_tess.h"

namespace lura {

static inline void blendPx(uint32_t* dst, uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
  if (a == 0) return;
  uint32_t d = *dst;
  uint32_t dr = d & 0xFF, dg = (d >> 8) & 0xFF, db = (d >> 16) & 0xFF, da = (d >> 24) & 0xFF;
  uint32_t ia = 255 - a;
  *dst = ((a + (da * ia) / 255) << 24) |
         (((b * a + db * ia) / 255) << 16) |
         (((g * a + dg * ia) / 255) << 8) |
         ((r * a + dr * ia) / 255);
}

static void fillTri(uint32_t* px, int W, int H, int stride,
                    const SceneVertex& v0, const SceneVertex& v1, const SceneVertex& v2) {
  float minX = std::min({v0.x, v1.x, v2.x});
  float maxX = std::max({v0.x, v1.x, v2.x});
  float minY = std::min({v0.y, v1.y, v2.y});
  float maxY = std::max({v0.y, v1.y, v2.y});
  int x0 = std::max(0, (int)std::floor(minX));
  int x1 = std::min(W - 1, (int)std::ceil(maxX));
  int y0 = std::max(0, (int)std::floor(minY));
  int y1 = std::min(H - 1, (int)std::ceil(maxY));
  float area = (v1.x - v0.x) * (v2.y - v0.y) - (v1.y - v0.y) * (v2.x - v0.x);
  if (std::fabs(area) < 1e-4f) return;
  float invA = 1.0f / area;

  for (int y = y0; y <= y1; ++y) {
    uint32_t* row = (uint32_t*)((uint8_t*)px + y * stride);
    float py = y + 0.5f;
    for (int x = x0; x <= x1; ++x) {
      float pxf = x + 0.5f;
      float w0 = ((v1.x - pxf) * (v2.y - py) - (v1.y - py) * (v2.x - pxf)) * invA;
      float w1 = ((v2.x - pxf) * (v0.y - py) - (v2.y - py) * (v0.x - pxf)) * invA;
      float w2 = 1.0f - w0 - w1;
      if (w0 >= -0.002f && w1 >= -0.002f && w2 >= -0.002f) {
        uint8_t r = (uint8_t)(w0 * v0.r + w1 * v1.r + w2 * v2.r);
        uint8_t g = (uint8_t)(w0 * v0.g + w1 * v1.g + w2 * v2.g);
        uint8_t b = (uint8_t)(w0 * v0.b + w1 * v1.b + w2 * v2.b);
        uint8_t a = (uint8_t)(w0 * v0.a + w1 * v1.a + w2 * v2.a);
        blendPx(&row[x], r, g, b, a);
      }
    }
  }
}

extern "C" JNIEXPORT void JNICALL
Java_org_openlura_vc4_LuraWidgetProvider_nativeRenderWidget(JNIEnv* env, jclass, jobject bmp, jint emoIdx) {
  AndroidBitmapInfo info;
  if (AndroidBitmap_getInfo(env, bmp, &info) < 0 || info.format != ANDROID_BITMAP_FORMAT_RGBA_8888) return;
  void* rawPixels = nullptr;
  if (AndroidBitmap_lockPixels(env, bmp, &rawPixels) < 0 || !rawPixels) return;

  int outW = (int)info.width, outH = (int)info.height, outStride = (int)info.stride;
  uint32_t* outPixels = (uint32_t*)rawPixels;

  // Render at 2x resolution (160x160) in native heap, then bilinear-downsample to 80x80
  int W = outW * 2, H = outH * 2, stride = W * 4;
  static uint32_t* s_ssBuf = nullptr;
  static int s_ssCap = 0;
  if (s_ssCap < W * H) {
    std::free(s_ssBuf);
    s_ssBuf = (uint32_t*)std::malloc(W * H * sizeof(uint32_t));
    s_ssCap = W * H;
  }
  uint32_t* pixels = s_ssBuf;
  if (!pixels) { s_ssCap = 0; AndroidBitmap_unlockPixels(env, bmp); return; }

  static Face* s_face = nullptr;
  static Scene* s_scene = nullptr;
  if (!s_face) {
    s_face = new Face();
    s_scene = new Scene();
    s_scene->verts = new SceneVertex[SCENE_MAX_VERTS];
    s_scene->prims = new ScenePrim[SCENE_MAX_PRIMS];
  }

  s_scene->nVerts = 0;
  s_scene->nPrims = 0;
  vc4TessReset();
  s_face->init(0x1337ull + (uint64_t)emoIdx);
  s_face->idleOn = false;
  s_face->particlesOn = false;
  int emo = Demo::carousel[(emoIdx < 0 ? 0 : emoIdx) % Demo::CAROUSEL_COUNT];
  s_face->setEmotion(emo, 0.95f);
  for (int k = 0; k < 22; ++k) s_face->step(0.033f);
  bool prevQuad = g_vc4UseGpuQuad;
  g_vc4UseGpuQuad = false;
  s_face->render(*s_scene);
  g_vc4UseGpuQuad = prevQuad;

  // 1. Rounded dark navy card (#0a0c14) + radial blue aura (#7b96ff) + cheek blush (#ff9ec9)
  float auraOp = std::max(0.25f, std::min(1.0f, s_face->x[P_AURA])) * 0.58f;
  float cheekOp = std::max(0.0f, std::min(1.0f, s_face->x[P_CHEEK])) * 0.45f;
  for (int y = 0; y < H; ++y) {
    uint32_t* row = pixels + y * W;
    float ny = (y + 0.5f) / (float)H;
    for (int x = 0; x < W; ++x) {
      float nx = (x + 0.5f) / (float)W;
      float dx = std::max(0.0f, std::fabs(x - (W - 1) * 0.5f) - (W * 0.5f - 20.0f));
      float dy = std::max(0.0f, std::fabs(y - (H - 1) * 0.5f) - (H * 0.5f - 20.0f));
      float d = std::sqrt(dx * dx + dy * dy);
      if (d > 20.0f) { row[x] = 0x00000000; continue; }
      uint8_t maskA = (d > 18.0f) ? (uint8_t)((20.0f - d) * 127.5f) : 255;

      float r = 10.0f, g = 12.0f, b = 20.0f;
      float rad = hypot((nx - 0.5f) * 1.35f, (ny - 0.52f) * 1.35f);
      if (rad < 1.0f) {
        float ga = auraOp * (1.0f - rad) * (1.0f - rad);
        r = r * (1.0f - ga) + 123.0f * ga;
        g = g * (1.0f - ga) + 150.0f * ga;
        b = b * (1.0f - ga) + 255.0f * ga;
      }
      if (cheekOp > 0.01f) {
        for (int s = 0; s < 2; ++s) {
          float bx = (s == 0) ? 0.25f : 0.75f;
          float br = hypot((nx - bx) / 0.14f, (ny - 0.66f) / 0.11f);
          if (br < 1.0f) {
            float ba = cheekOp * (1.0f - br) * (1.0f - br);
            r = r * (1.0f - ba) + 255.0f * ba;
            g = g * (1.0f - ba) + 158.0f * ba;
            b = b * (1.0f - ba) + 201.0f * ba;
          }
        }
      }
      if (d > 16.4f && d <= 19.2f) {
        r = r * 0.5f + 120.0f * 0.5f;
        g = g * 0.5f + 145.0f * 0.5f;
        b = b * 0.5f + 235.0f * 0.5f;
      }
      row[x] = ((uint32_t)maskA << 24) | ((uint32_t)b << 16) | ((uint32_t)g << 8) | (uint32_t)r;
    }
  }

  // 2. Rasterize exact Scene display list at 2x resolution
  float sc = (float)W / 860.0f;
  float ox = (float)W * 0.5f - 500.0f * sc;
  float oy = (float)H * 0.5f - 335.0f * sc;
  for (uint32_t i = 0; i < s_scene->nVerts; ++i) {
    s_scene->verts[i].x = ox + s_scene->verts[i].x * sc;
    s_scene->verts[i].y = oy + s_scene->verts[i].y * sc;
  }
  for (uint32_t i = 0; i < s_scene->nPrims; ++i) {
    const ScenePrim& p = s_scene->prims[i];
    if (p.kind == PRIM_TEXT_QUADS || p.count < 3) continue;
    if (p.kind == PRIM_TRIANGLES) {
      for (uint32_t j = 0; j + 2 < p.count; j += 3)
        fillTri(pixels, W, H, stride, s_scene->verts[p.start + j], s_scene->verts[p.start + j + 1], s_scene->verts[p.start + j + 2]);
    } else if (p.kind == PRIM_TRI_STRIP) {
      for (uint32_t j = 0; j + 2 < p.count; ++j)
        fillTri(pixels, W, H, stride, s_scene->verts[p.start + j], s_scene->verts[p.start + j + 1], s_scene->verts[p.start + j + 2]);
    } else if (p.kind == PRIM_TRI_FAN) {
      for (uint32_t j = 1; j + 1 < p.count; ++j)
        fillTri(pixels, W, H, stride, s_scene->verts[p.start], s_scene->verts[p.start + j], s_scene->verts[p.start + j + 1]);
    }
  }

  // 3. Bilinear tent downsample (160x160 -> 80x80) for silky-smooth anti-aliasing
  for (int y = 0; y < outH; ++y) {
    uint32_t* dstRow = (uint32_t*)((uint8_t*)outPixels + y * outStride);
    for (int x = 0; x < outW; ++x) {
      uint32_t sr = 0, sg = 0, sb = 0, sa = 0, wSum = 0;
      for (int ky = -1; ky <= 1; ++ky) {
        int sy = std::max(0, std::min(H - 1, y * 2 + ky));
        int wy = (ky == 0 ? 2 : 1);
        for (int kx = -1; kx <= 1; ++kx) {
          int sx = std::max(0, std::min(W - 1, x * 2 + kx));
          int w = wy * (kx == 0 ? 2 : 1);
          uint32_t c = pixels[sy * W + sx];
          sr += (c & 0xFF) * w;
          sg += ((c >> 8) & 0xFF) * w;
          sb += ((c >> 16) & 0xFF) * w;
          sa += ((c >> 24) & 0xFF) * w;
          wSum += w;
        }
      }
      dstRow[x] = ((sa / wSum) << 24) | ((sb / wSum) << 16) | ((sg / wSum) << 8) | (sr / wSum);
    }
  }

  AndroidBitmap_unlockPixels(env, bmp);
}

} // namespace lura
