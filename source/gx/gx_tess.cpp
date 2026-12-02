#include "gx_tess.h"
#include <array>
#include <cmath>
#include <cstring>

using lura::GradStop;
using lura::RGBA;
using lura::SceneVertex;
using lura::Vec2;

static std::array<GXTexObj, 2> s_radTexObj;
alignas(32) static std::array<std::array<u8, 128 * 128>, 2> s_radTexData;

struct BezTemplateVtx {
    u8 mtxIdx;
    s16 lx, ly;
};
static std::array<BezTemplateVtx, 30> s_bezTemplate;

extern "C" void gxRestoreState();

static inline float fastInvSqrt(float x) {
    if (x <= 1e-12f) return 0.0f;
    float est;
    asm volatile ("frsqrte %0, %1" : "=f"(est) : "f"(x));
    return est * (1.5f - 0.5f * x * est * est);
}

struct alignas(8) PS2 {
    float x, y;
};

static inline PS2 psEvalBezier(PS2 p0, PS2 p1, PS2 p2, float t, PS2* outTan) {
    float u = 1.0f - t;
    float uu = u * u;
    float ut2 = 2.0f * u * t;
    float tt = t * t;
    float u2 = 2.0f * u;
    float t2 = 2.0f * t;
    PS2 pos, tan;
    asm volatile (
        "psq_l   0, 0(%[p0]), 0, 0\n\t"
        "psq_l   1, 0(%[p1]), 0, 0\n\t"
        "psq_l   2, 0(%[p2]), 0, 0\n\t"
        "ps_muls0 3, 0, %[uu]\n\t"
        "ps_madds0 3, 1, %[ut2], 3\n\t"
        "ps_madds0 3, 2, %[tt], 3\n\t"
        "psq_st  3, 0(%[pos]), 0, 0\n\t"
        "ps_sub  4, 1, 0\n\t"
        "ps_sub  5, 2, 1\n\t"
        "ps_muls0 4, 4, %[u2]\n\t"
        "ps_madds0 4, 5, %[t2], 4\n\t"
        "psq_st  4, 0(%[tan]), 0, 0\n\t"
        :
        : [p0]"r"(&p0), [p1]"r"(&p1), [p2]"r"(&p2),
          [pos]"r"(&pos), [tan]"r"(&tan),
          [uu]"f"(uu), [ut2]"f"(ut2), [tt]"f"(tt),
          [u2]"f"(u2), [t2]"f"(t2)
        : "fr0", "fr1", "fr2", "fr3", "fr4", "fr5", "memory"
    );
    *outTan = tan;
    return pos;
}

static void bakeRadial128(int slot, const GradStop* stops, int stopCount) {
    for (int y = 0; y < 128; ++y) {
        float v = ((float)y + 0.5f) / 64.0f - 1.0f;
        for (int x = 0; x < 128; ++x) {
            float u = ((float)x + 0.5f) / 64.0f - 1.0f;
            float r = std::sqrt(u * u + v * v);
            float a = (r >= 1.0f) ? 0.0f : lura::gradAlpha(stops, stopCount, r);
            if (slot == 0 && r < 1.0f) {
                float edge = std::cos(r * 1.5707963f);
                a *= edge * 0.65f + 0.35f;
            }
            if (a < 0.0f) a = 0.0f;
            if (a > 1.0f) a = 1.0f;

            int tx = x >> 3, ty = y >> 2;
            int lx = x & 7,  ly = y & 3;
            s_radTexData.at(slot).at((ty * 16 + tx) * 32 + ly * 8 + lx) = (u8)(a * 255.0f + 0.5f);
        }
    }
}

void gxTessInit() {
    static const std::array<GradStop, 3> auraStops  = {{{0.0f, 0.62f}, {0.45f, 0.18f}, {1.0f, 0.0f}}};
    static const std::array<GradStop, 2> blushStops = {{{0.0f, 0.72f}, {1.0f, 0.0f}}};
    bakeRadial128(0, auraStops.data(), 3);
    bakeRadial128(1, blushStops.data(), 2);
    DCFlushRange(s_radTexData.data(), sizeof(s_radTexData));

    for (int slot = 0; slot < 2; ++slot) {
        GX_InitTexObj(&s_radTexObj.at(slot), s_radTexData.at(slot).data(), 128, 128, GX_TF_I8,
                      GX_CLAMP, GX_CLAMP, GX_FALSE);
        GX_InitTexObjLOD(&s_radTexObj.at(slot), GX_LINEAR, GX_LINEAR,
                         0.0f, 0.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
    }

    GX_SetVtxAttrFmt(GX_VTXFMT2, GX_VA_POS, GX_POS_XY, GX_S16, 12);

    int idx = 0;
    const float pi = 3.14159265f;
    for (int s = 0; s < 3; ++s) {
        float ang = pi * (1.0f - 0.5f * ((float)s / 3.0f));
        s16 cx = (s16)lrintf(std::cos(ang) * 4096.0f);
        s16 sy = (s16)lrintf(std::sin(ang) * 4096.0f);
        s_bezTemplate[idx++] = {GX_PNMTX1, cx, (s16)-sy};
        s_bezTemplate[idx++] = {GX_PNMTX1, cx, sy};
    }
    for (int i = 0; i < 9; ++i) {
        u8 mtx = (u8)(GX_PNMTX1 + i * 3);
        s_bezTemplate[idx++] = {mtx, 0, -4096};
        s_bezTemplate[idx++] = {mtx, 0,  4096};
    }
    for (int s = 1; s <= 3; ++s) {
        float ang = pi * 0.5f * (1.0f - ((float)s / 3.0f));
        s16 cx = (s16)lrintf(std::cos(ang) * 4096.0f);
        s16 sy = (s16)lrintf(std::sin(ang) * 4096.0f);
        s_bezTemplate[idx++] = {GX_PNMTX9, cx, (s16)-sy};
        s_bezTemplate[idx++] = {GX_PNMTX9, cx, sy};
    }
}

void gxTessDrawRadialBatch(const SceneVertex* verts, u32 count) {
    if (count < 4) return;
    GX_SetVtxDesc(GX_VA_TEX0, GX_DIRECT);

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
            GX_Position2s16((s16)lrintf(v.x * 16.0f), (s16)lrintf(v.y * 16.0f));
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

        float dx0 = p0.x - p1.x, dy0 = p0.y - p1.y;
        float inv0 = fastInvSqrt(dx0 * dx0 + dy0 * dy0);
        PS2 ps0 = {p0.x + dx0 * inv0 * (r * 0.65f), p0.y + dy0 * inv0 * (r * 0.65f)};
        PS2 ps1 = {p1.x, p1.y};
        PS2 ps2 = {p2.x, p2.y};

        GXColor kc = {p0.r, p0.g, p0.b, p0.a};
        GX_SetTevKColor(GX_KCOLOR0, kc);

        for (int s = 0; s < 9; ++s) {
            float t = (float)s * 0.125f;
            PS2 tan;
            PS2 pos = psEvalBezier(ps0, ps1, ps2, t, &tan);
            float invLen = fastInvSqrt(tan.x * tan.x + tan.y * tan.y);
            float tx, ty;
            if (invLen > 0.0f) { tx = tan.x * invLen; ty = tan.y * invLen; } else { tx = 1.0f; ty = 0.0f; }
            float nx = -ty, ny = tx;

            Mtx m;
            guMtxIdentity(m);
            guMtxRowCol(m, 0, 0) = tx * r; guMtxRowCol(m, 0, 1) = nx * r; guMtxRowCol(m, 0, 3) = pos.x;
            guMtxRowCol(m, 1, 0) = ty * r; guMtxRowCol(m, 1, 1) = ny * r; guMtxRowCol(m, 1, 3) = pos.y;
            GX_LoadPosMtxImm(m, (u32)(GX_PNMTX1 + s * 3));
        }

        GX_Begin(GX_TRIANGLESTRIP, GX_VTXFMT2, 30);
        for (int k = 0; k < 30; ++k) {
            GX_MatrixIndex1x8(s_bezTemplate[k].mtxIdx);
            GX_Position2s16(s_bezTemplate[k].lx, s_bezTemplate[k].ly);
        }
        GX_End();
    }

    GX_ClearVtxDesc();
    GX_SetVtxDesc(GX_VA_POS,  GX_DIRECT);
    GX_SetVtxDesc(GX_VA_CLR0, GX_DIRECT);
    GX_SetVtxDesc(GX_VA_TEX0, GX_DIRECT);
    GX_SetCurrentMtx(GX_PNMTX0);
    gxRestoreState();
}
