#include "nds_backend.h"
#include "../core/tess.h"
#include <nds.h>
#include <array>
#include <cmath>
#include <cstdio>
#include <stdio.h>
#include <cstring>

using namespace lura;

int g_ndsRawFps = 0;
uint32_t g_usStep = 0, g_usRender = 0, g_usSubmit = 0;
static float s_rawSmooth = 0.0f;
static float s_fpsSmooth = 60.0f;

static std::array<int, 2> s_radTexId = {{-1, -1}};
alignas(4) static std::array<uint8_t, 256 * 256> s_auraTexA5;
alignas(4) static std::array<uint8_t, 64 * 64> s_blushTexA5;
alignas(4) static std::array<uint16_t, 8> s_radPal;

static inline v16 toVx(float x) { return (v16)(int)((x - 128.0f) * 128.0f); }
static inline v16 toVy(float y) { return (v16)(int)((96.0f - y) * 128.0f); }

static void bakeRadialTex(int slot, RGBA baseCol, const GradStop* stops, int stopCount) {
    static const std::array<int8_t, 16> bayer4 = {{
        -7,  1, -5,  3,
         5, -3,  7, -1,
        -4,  4, -6,  2,
         8,  0,  6, -2
    }};
    s_radPal.at(slot) = RGB15(baseCol.r >> 3, baseCol.g >> 3, baseCol.b >> 3);
    int dim = (slot == 0) ? 256 : 64;
    float half = (float)dim * 0.5f;
    uint8_t* dst = (slot == 0) ? s_auraTexA5.data() : s_blushTexA5.data();
    for (int y = 0; y < dim; ++y) {
        float v = ((float)y + 0.5f) / half - 1.0f;
        for (int x = 0; x < dim; ++x) {
            float u = ((float)x + 0.5f) / half - 1.0f;
            float r = std::sqrt(u * u + v * v);
            float a = (r >= 1.0f) ? 0.0f : gradAlpha(stops, stopCount, r);
            if (a < 0.0f) a = 0.0f;
            if (a > 1.0f) a = 1.0f;
            int a255 = (int)(a * 255.0f + 0.5f);
            if (a255 > 0) {
                int amp = std::min(8, a255 >> 2);
                int d = (bayer4.at(((y & 3) << 2) | (x & 3)) * amp) >> 3;
                a255 = std::max(0, std::min(255, a255 + d));
            }
            uint8_t a5 = (uint8_t)(a255 >> 3);
            dst[y * dim + x] = (uint8_t)((a5 << 3) | (uint8_t)slot);
        }
    }
    glGenTextures(1, &s_radTexId.at(slot));
    glBindTexture(0, s_radTexId.at(slot));
    GL_TEXTURE_SIZE_ENUM sz = (slot == 0) ? TEXTURE_SIZE_256 : TEXTURE_SIZE_64;
    glTexImage2D(0, 0, GL_RGB8_A5, sz, sz, 0,
                 TEXGEN_TEXCOORD | GL_TEXTURE_WRAP_S | GL_TEXTURE_WRAP_T, dst);
    vramSetBankE(VRAM_E_LCD);
    glColorTableEXT(0, 0, 8, 0, 0, s_radPal.data());
    vramSetBankE(VRAM_E_TEX_PALETTE);
}

void ndsInit() {
    lcdMainOnBottom();
    consoleDemoInit();
    videoSetMode(MODE_0_3D);
    vramSetBankA(VRAM_A_TEXTURE);
    vramSetBankE(VRAM_E_LCD);

    glInit();
    glEnable(GL_TEXTURE_2D);
    glDisable(GL_ANTIALIAS);
    glEnable(GL_BLEND);
    glDisable(GL_OUTLINE);

    glClearColor(1, 1, 2, 31);
    glClearPolyID(0);
    glClearDepth(0x7FFF);
    glViewport(0, 0, 255, 191);

    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrthof32(floatToFixed(-4.0f, 12), floatToFixed(4.0f, 12),
               floatToFixed(-3.0f, 12), floatToFixed(3.0f, 12),
               floatToFixed(-10.0f, 12), floatToFixed(10.0f, 12));

    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();

    static const std::array<GradStop, 3> auraStops  = {{{0.0f, 0.62f}, {0.45f, 0.18f}, {1.0f, 0.0f}}};
    static const std::array<GradStop, 2> blushStops = {{{0.0f, 0.72f}, {1.0f, 0.0f}}};
    bakeRadialTex(0, COL_GLOW,  auraStops.data(),  3);
    bakeRadialTex(1, COL_BLUSH, blushStops.data(), 2);
}

void ndsBeginWorkTimer() {}

void ndsSubmitScene(const Scene& sc) {
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glClearColor(sc.bgR >> 3, sc.bgG >> 3, sc.bgB >> 3, 31);

    int polyId = 1, zStep = 0;
    for (uint32_t i = 0; i < sc.nPrims; ++i) {
        const ScenePrim& p = sc.prims[i];
        if (p.count == 0) continue;
        const SceneVertex* v = sc.verts + p.start;

        if (p.kind == PRIM_RADIAL_QUAD) {
            glEnable(GL_TEXTURE_2D);
            for (uint32_t q = 0; q + 3 < p.count; q += 4) {
                int slot = (v[q].v > 0.5f) ? 1 : 0;
                uint8_t a5 = (uint8_t)(v[q].a >> 3);
                if (a5 == 0) continue;
                glBindTexture(0, s_radTexId.at(slot));
                glPolyFmt(POLY_ALPHA(a5) | POLY_CULL_NONE | POLY_ID(polyId));
                polyId = (polyId < 62) ? (polyId + 1) : 1;
                v16 vz = (v16)(zStep++);
                glBegin(GL_QUADS);
                for (int k = 0; k < 4; ++k) {
                    int td = (slot == 0) ? 256 : 64;
                    glTexCoord2t16((k == 1 || k == 2) ? inttot16(td) : inttot16(0),
                                   (k == 2 || k == 3) ? inttot16(td) : inttot16(0));
                    glColor3b(255, 255, 255);
                    glVertex3v16(toVx(v[q + k].x), toVy(v[q + k].y), vz);
                }
                glEnd();
            }
            glBindTexture(0, 0);
            continue;
        }

        uint8_t a5 = (uint8_t)(v->a >> 3);
        if (a5 == 0) continue;
        glPolyFmt(POLY_ALPHA(a5) | POLY_CULL_NONE | POLY_ID(polyId));
        if (a5 < 31) polyId = (polyId < 62) ? (polyId + 1) : 1;
        v16 vz = (v16)(zStep++);

        if (p.kind == PRIM_TRI_FAN) {
            glBegin(GL_TRIANGLES);
            for (uint32_t k = 1; k + 1 < p.count; ++k) {
                std::array<const SceneVertex*, 3> tri = {{v, v + k, v + k + 1}};
                for (int m = 0; m < 3; ++m) {
                    glColor3b(tri.at(m)->r, tri.at(m)->g, tri.at(m)->b);
                    glVertex3v16(toVx(tri.at(m)->x), toVy(tri.at(m)->y), vz);
                }
            }
            glEnd();
        } else {
            glBegin((p.kind == PRIM_TRI_STRIP) ? GL_TRIANGLE_STRIP : GL_TRIANGLES);
            for (uint32_t k = 0; k < p.count; ++k) {
                glColor3b(v[k].r, v[k].g, v[k].b);
                glVertex3v16(toVx(v[k].x), toVy(v[k].y), vz);
            }
            glEnd();
        }
    }
}

void ndsEndFrame() {
    uint32_t totalUs = g_usStep + g_usRender + g_usSubmit;
    if (totalUs > 0) {
        float inst = 1000000.0f / (float)totalUs;
        if (inst > 9999.0f) inst = 9999.0f;
        s_rawSmooth = (s_rawSmooth <= 0.0f) ? inst : (s_rawSmooth * 0.90f + inst * 0.10f);
        g_ndsRawFps = (int)(s_rawSmooth + 0.5f);
    }
    swiWaitForVBlank();
    glFlush(0);
    s_fpsSmooth = s_fpsSmooth * 0.92f + 60.0f * 0.08f;
}

void ndsUpdateTopHud(const Demo& demo, uint32_t nVerts) {
    static bool s_staticDrawn = false;
    static int s_hudDiv = 0;
    if (!s_staticDrawn) {
        s_staticDrawn = true;
        std::printf("\x1b[1;1H== OPENLURA - %s ==", isDSiMode() ? "DSi 133MHz" : "DS 67MHz");
        std::printf("\x1b[10;1H--- CONTROLS (BOTTOM TOUCH) ---");
        std::printf("\x1b[12;1HStylus  : Pet / Rub / Gaze");
        std::printf("\x1b[13;1HD-Pad LR: Prev / Next Emotion");
        std::printf("\x1b[14;1HD-Pad UD: Hop / Yawn");
        std::printf("\x1b[15;1HSELECT  : Toggle Auto / Manual");
        std::printf("\x1b[16;1HA / B   : Speak / React");
        std::printf("\x1b[17;1HL / R   : Dizzy Spin");
        std::printf("\x1b[18;1HSTART   : Exit to Loader");
    }
    if ((++s_hudDiv & 15) != 0) return;
    const char* sub = (demo.capSmall && demo.capSmall) ? demo.capSmall : g_emotions[demo.face.emotion].name;
    int emoIdx = demo.attract ? (demo.face.emotion + 1) : (demo.carouselIdx + 1);
    std::printf("\x1b[3;1HPerf : %d FPS (RAW %-4d)  "
                "\x1b[4;1HTime : S:%lu R:%lu G:%lu us   "
                "\x1b[5;1HMesh : %-4lu verts | %-6s  "
                "\x1b[7;1HEmo  : %-14s (%2d/%d)",
                (int)(s_fpsSmooth + 0.5f), g_ndsRawFps,
                (unsigned long)g_usStep, (unsigned long)g_usRender, (unsigned long)g_usSubmit,
                (unsigned long)nVerts, demo.attract ? "AUTO" : "MANUAL",
                sub, emoIdx, Demo::CAROUSEL_COUNT);
}
