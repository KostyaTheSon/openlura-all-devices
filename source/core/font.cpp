/* font.cpp — atlas decode + text layout into the scene display list. */
#include "lura.h"
#include <cstring>

namespace lura {

static uint8_t s_atlas[FONT_ATLAS_W * FONT_ATLAS_H];
static bool s_decoded = false;

const uint8_t* fontAtlas() {
  if (!s_decoded) {
    // RLE: (count, value) pairs
    size_t o = 0;
    for (int i = 0; i + 1 < FONT_RLE_SIZE && o < sizeof(s_atlas); i += 2) {
      int count = font_rle[i];
      uint8_t value = font_rle[i + 1];
      memset(s_atlas + o, value, count);
      o += count;
    }
    s_decoded = true;
  }
  return s_atlas;
}

static Font s_big, s_small;
static bool s_fontsInit = false;
static void initFonts() {
  if (s_fontsInit) return;
  fontAtlas();
  s_big.glyphs = g_glyphs_big; s_big.nGlyphs = g_nGlyphs_big;
  s_big.asc = FONT_ASC_BIG; s_big.desc = FONT_DESC_BIG; s_big.px = FONT_PX_BIG;
  s_small.glyphs = g_glyphs_small; s_small.nGlyphs = g_nGlyphs_small;
  s_small.asc = FONT_ASC_SMALL; s_small.desc = FONT_DESC_SMALL; s_small.px = FONT_PX_SMALL;
  s_fontsInit = true;
}
const Font& demoFontBig() { initFonts(); return s_big; }
const Font& demoFontSmall() { initFonts(); return s_small; }

const GlyphRec* Font::find(uint32_t cp) const {
  // glyphs are emitted sorted by codepoint — binary search
  int lo = 0, hi = nGlyphs - 1;
  while (lo <= hi) {
    int mid = (lo + hi) / 2;
    if (glyphs[mid].cp == cp) return &glyphs[mid];
    if (glyphs[mid].cp < cp) lo = mid + 1; else hi = mid - 1;
  }
  return nullptr;
}

float Font::textWidth(const char* utf8, float scale) const {
  float w = 0;
  const char* p = utf8;
  while (*p) {
    uint32_t cp = utf8Decode(p);
    const GlyphRec* g = find(cp);
    w += (g ? g->adv : px * 0.5f) * scale;
  }
  return w;
}

void drawText(Scene& s, const Font& f, const char* utf8, float cx, float cy,
              float scale, RGBA color, bool centered) {
  if (!color.a || !utf8 || !*utf8) return;
  float w = f.textWidth(utf8, scale);
  float penX = centered ? cx - w * 0.5f : cx;
  float baseline = cy + (f.asc - f.desc) * 0.5f * scale;

  // count glyphs for reservation
  int ng = 0;
  for (const char* q = utf8; *q;) { utf8Decode(q); ng++; }
  if (!s.begin(PRIM_TEXT_QUADS, ng * 4)) return;

  const char* p = utf8;
  const float iw = 1.0f / FONT_ATLAS_W, ih = 1.0f / FONT_ATLAS_H;
  while (*p) {
    uint32_t cp = utf8Decode(p);
    const GlyphRec* g = f.find(cp);
    if (!g) g = f.find('?');
    if (g && g->w && g->h) {
      float x0 = penX + g->ox * scale;
      // generator stores oy = distance from asc line down to ink top, so the
      // ink top in view space is baseline - (asc - oy) * scale
      float y0 = baseline - (f.asc - g->oy) * scale;
      float x1 = x0 + g->w * scale;
      float y1 = y0 + g->h * scale;
      float u0 = g->x * iw, v0 = g->y * ih;
      float u1 = (g->x + g->w) * iw, v1 = (g->y + g->h) * ih;
      s.vertUV(x0, y0, u0, v0, color.r, color.g, color.b, color.a); // TL
      s.vertUV(x1, y0, u1, v0, color.r, color.g, color.b, color.a); // TR
      s.vertUV(x1, y1, u1, v1, color.r, color.g, color.b, color.a); // BR
      s.vertUV(x0, y1, u0, v1, color.r, color.g, color.b, color.a); // BL
    }
    penX += (g ? g->adv : f.px * 0.5f) * scale;
  }
  s.end();
}

} // namespace lura
