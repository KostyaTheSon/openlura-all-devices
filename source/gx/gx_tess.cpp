#include "gx_tess.h"
#include <array>
#include <cmath>
#include <cstring>

using lura::GradStop;
using lura::RGBA;
using lura::SceneVertex;
using lura::Vec2;

static std::array<GXTexObj, 2> s_radTexObj;
alignas(32) static std::array<std::array<u8, 64 * 64>, 2> s_radTexData;

struct TLTemplateVtx {
    u8 mtxIdx;
    float lx, ly;
};
static std::array<TLTemplateVtx, 30> s_bezTemplate;
alignas(32) static std::array<u8, 384> s_bezDispList;
static u32 s_bezDispListSize = 0;

extern "C" void gxRestoreState();

// IBM Broadway hardware frsqrte + 1 Newton-Raphson step (~22-bit precision, 0 divides)
static inline float fastInvSqrt(float x) {
    if (x <= 1e-12f) return 0.0f;
    float est;
    asm volatile ("frsqrte %0, %1" : "=f"(est) : "f"(x));
    return est * (1.5f - 0.5f * x * est * est);
}

static void bakeRadial64(int slot, const GradStop* stops, int stopCount) {
    for (int y = 0; y < 64; ++y) {
        float v = ((float)y + 0.5f) / 32.0f - 1.0f;
        for (int x = 0; x < 64; ++x) {
            float u = ((float)x + 0.5f) / 32.0f - 1.0f;
            float r = std::sqrt(u * u + v * v);
            float a = (r >= 1.0f) ? 0.0f : lura::gradAlpha(stops, stopCount, r);
            if (a < 0.0f) a = 0.0f;
            if (a > 1.0f) a = 1.0f;
            int tx = x >> 3, ty = y >> 2;
            int lx = x & 7,  ly = y & 3;
            s_radTexData.at(slot).at((ty * 8 + tx) * 32 + ly * 8 + lx) = (u8)(a * 255.0f + 0.5f);
        }
    }
}

void gxTessInit() {
    static const std::array<GradStop, 3> auraStops  = {{{0.0f, 0.55f}, {0.42f, 0.14f}, {1.0f, 0.0f}}};
    static const std::array<GradStop, 2> blushStops = {{{0.0f, 0.70f}, {1.0f, 0.0f}}};
    bakeRadial64(0, auraStops.data(), 3);
    bakeRadial64(1, blushStops.data(), 2);
    DCFlushRange(s_radTexData.data(), sizeof(s_radTexData));

    for (int slot = 0; slot < 2; ++slot) {
        GX_InitTexObj(&s_radTexObj.at(slot), s_radTexData.at(slot).data(), 64, 64, GX_TF_I8,
                      GX_CLAMP, GX_CLAMP, GX_FALSE);
        GX_InitTexObjLOD(&s_radTexObj.at(slot), GX_LINEAR, GX_LINEAR,
                         0.0f, 0.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
    }

    int idx = 0;
    const float pi = 3.14159265f;
    for (int s = 0; s < 3; ++s) {
        float ang = pi * (1.0f - 0.5f * ((float)s / 3.0f));
        float cx = std::cos(ang), sy = std::sin(ang);
        s_bezTemplate.at(idx++) = {GX_PNMTX1, cx, -sy};
        s_bezTemplate.at(idx++) = {GX_PNMTX1, cx,  sy};
    }
    for (int i = 0; i < 9; ++i) {
        u8 mtx = (u8)(GX_PNMTX1 + i * 3);
        s_bezTemplate.at(idx++) = {mtx, 0.0f, -1.0f};
        s_bezTemplate.at(idx++) = {mtx, 0.0f,  1.0f};
    }
    for (int s = 1; s <= 3; ++s) {
        float ang = pi * 0.5f * (1.0f - ((float)s / 3.0f));
        float cx = std::cos(ang), sy = std::sin(ang);
        s_bezTemplate.at(idx++) = {GX_PNMTX9, cx, -sy};
        s_bezTemplate.at(idx++) = {GX_PNMTX9, cx,  sy};
    }

    // Pre-compile static 30-vertex T&L strip into a 32B-aligned GX Display List at boot
    GX_SetVtxAttrFmt(GX_VTXFMT2, GX_VA_POS, GX_POS_XY, GX_F32, 0);
    GX_ClearVtxDesc();
    GX_SetVtxDesc(GX_VA_PTNMTXIDX, GX_DIRECT);
    GX_SetVtxDesc(GX_VA_POS, GX_DIRECT);

    s_bezDispList.fill(0);
    DCInvalidateRange(s_bezDispList.data(), s_bezDispList.size());
    GX_BeginDispList(s_bezDispList.data(), (u32)s_bezDispList.size());
    GX_Begin(GX_TRIANGLESTRIP, GX_VTXFMT2, (u16)s_bezTemplate.size());
    for (const auto& tv : s_bezTemplate) {
        GX_MatrixIndex1x8(tv.mtxIdx);
        GX_Position2f32(tv.lx, tv.ly);
    }
    GX_End();
    s_bezDispListSize = GX_EndDispList();

    // Restore default VTXFMT1 descriptor after recording
    GX_ClearVtxDesc();
    GX_SetVtxDesc(GX_VA_POS,  GX_DIRECT);
    GX_SetVtxDesc(GX_VA_CLR0, GX_DIRECT);
    GX_SetVtxDesc(GX_VA_TEX0, GX_DIRECT);
}

void gxTessDrawRadialBatch(const SceneVertex* verts, u32 count) {
    if (count < 4) return;

    int curSlot = -1;
    for (u32 i = 0; i + 3 < count; i += 4) {
        int slot = (verts[i].v > 0.5f) ? 1 : 0;
        if (slot != curSlot) {
            GX_LoadTexObj(&s_radTexObj.at(slot), GX_TEXMAP0);
            curSlot = slot;
        }
        GX_Begin(GX_QUADS, GX_VTXFMT1, 4);
        for (int k = 0; k < 4; ++k) {
            const SceneVertex& v = verts[i + k];
            float u = (k == 1 || k == 2) ? 1.0f : 0.0f;
            float w = (k == 2 || k == 3) ? 1.0f : 0.0f;
            GX_Position2f32(v.x, v.y);
            GX_Color1u32(*reinterpret_cast<const u32*>(&v.r));
            GX_TexCoord2f32(u, w);
        }
        GX_End();
    }

    gxRestoreState();
}

void gxTessDrawBezierBatch(const SceneVertex* verts, u32 count) {
    if (count < 3) return;

    GX_ClearVtxDesc();
    GX_SetVtxDesc(GX_VA_PTNMTXIDX, GX_DIRECT);
    GX_SetVtxDesc(GX_VA_POS, GX_DIRECT);

    GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLORNULL);
    GX_SetTevKColorSel(GX_TEVSTAGE0, GX_TEV_KCSEL_K0);
    GX_SetTevKAlphaSel(GX_TEVSTAGE0, GX_TEV_KASEL_K0_A);
    GX_SetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_KONST);
    GX_SetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
    GX_SetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_KONST);
    GX_SetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);

    for (u32 i = 0; i + 2 < count; i += 3) {
        const SceneVertex& p0 = verts[i + 0];
        const SceneVertex& p1 = verts[i + 1];
        const SceneVertex& p2 = verts[i + 2];
        float r = p0.u * 0.36f;

        GXColor kc = {p0.r, p0.g, p0.b, p0.a};
        GX_SetTevKColor(GX_KCOLOR0, kc);

        for (int s = 0; s < 9; ++s) {
            float t = (float)s * 0.125f;
            float u = 1.0f - t;
            float bx = u * u * p0.x + 2.0f * u * t * p1.x + t * t * p2.x;
            float by = u * u * p0.y + 2.0f * u * t * p1.y + t * t * p2.y;
            float tx = 2.0f * (u * (p1.x - p0.x) + t * (p2.x - p1.x));
            float ty = 2.0f * (u * (p1.y - p0.y) + t * (p2.y - p1.y));
            float invLen = fastInvSqrt(tx * tx + ty * ty);
            if (invLen > 0.0f) { tx *= invLen; ty *= invLen; } else { tx = 1.0f; ty = 0.0f; }
            float nx = -ty, ny = tx;

            Mtx m;
            guMtxIdentity(m);
            guMtxRowCol(m, 0, 0) = tx * r; guMtxRowCol(m, 0, 1) = nx * r; guMtxRowCol(m, 0, 3) = bx;
            guMtxRowCol(m, 1, 0) = ty * r; guMtxRowCol(m, 1, 1) = ny * r; guMtxRowCol(m, 1, 3) = by;
            GX_LoadPosMtxImm(m, (u32)(GX_PNMTX1 + s * 3));
        }

        // Execute pre-compiled display list (zero per-vertex CPU loop!)
        GX_CallDispList(s_bezDispList.data(), s_bezDispListSize);
    }

    GX_ClearVtxDesc();
    GX_SetVtxDesc(GX_VA_POS,  GX_DIRECT);
    GX_SetVtxDesc(GX_VA_CLR0, GX_DIRECT);
    GX_SetVtxDesc(GX_VA_TEX0, GX_DIRECT);
    GX_SetCurrentMtx(GX_PNMTX0);
    gxRestoreState();
}
