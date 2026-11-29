#include <cstdint>
#include <cstddef>
#include <cmath>
#include <cstring>
#include <algorithm>
#include "demo.h"
#include "font_atlas.h"
#include "ps2_input.h"
#include "usb_power.h"

#define EFIAPI __attribute__((ms_abi))
typedef uint64_t EFI_STATUS;
typedef void*    EFI_HANDLE;
typedef uint16_t CHAR16;
typedef uint64_t UINTN;
typedef uint32_t UINT32;
typedef uint8_t  UINT8;
#define EFI_SUCCESS 0ULL
#define EFI_ERROR(s) (((int64_t)(s)) < 0)

struct EFI_GUID { UINT32 Data1; uint16_t Data2, Data3; uint64_t Data4; };
struct EFI_GRAPHICS_OUTPUT_MODE_INFORMATION {
    UINT32 Version, HorizontalResolution, VerticalResolution, PixelFormat, r0, r1, r2, r3, PixelsPerScanLine;
};
struct EFI_GRAPHICS_OUTPUT_PROTOCOL_MODE {
    UINT32 MaxMode, Mode;
    EFI_GRAPHICS_OUTPUT_MODE_INFORMATION* Info;
    UINTN SizeOfInfo;
    uint64_t FrameBufferBase;
    UINTN FrameBufferSize;
};
struct EFI_GRAPHICS_OUTPUT_PROTOCOL {
    EFI_STATUS (EFIAPI *QueryMode)(EFI_GRAPHICS_OUTPUT_PROTOCOL*, UINT32, UINTN*, EFI_GRAPHICS_OUTPUT_MODE_INFORMATION**);
    EFI_STATUS (EFIAPI *SetMode)(EFI_GRAPHICS_OUTPUT_PROTOCOL*, UINT32);
    void* Blt;
    EFI_GRAPHICS_OUTPUT_PROTOCOL_MODE* Mode;
};
struct EFI_BOOT_SERVICES {
    uint64_t hdr0, hdr1, hdr2;
    void *p3, *p4, *p5, *p6;
    EFI_STATUS (EFIAPI *GetMemoryMap)(UINTN* MemoryMapSize, void* MemoryMap, UINTN* MapKey, UINTN* DescriptorSize, UINT32* DescriptorVersion);
    void *p8, *p9, *p10, *p11, *p12, *p13, *p14, *p15, *p16, *p17, *p18, *p19, *p20, *p21, *p22, *p23, *p24, *p25, *p26, *p27, *p28;
    EFI_STATUS (EFIAPI *ExitBootServices)(EFI_HANDLE ImageHandle, UINTN MapKey);
    void *p30;
    EFI_STATUS (EFIAPI *Stall)(UINTN Microseconds);
    void *p32, *p33, *p34, *p35, *p36, *p37, *p38, *p39;
    EFI_STATUS (EFIAPI *LocateProtocol)(EFI_GUID*, void*, void**);
};
struct EFI_SYSTEM_TABLE {
    uint64_t hdr0, hdr1, hdr2;
    CHAR16* FirmwareVendor;
    UINT32 FirmwareRevision;
    EFI_HANDLE ConsoleInHandle;
    void* ConIn;
    EFI_HANDLE ConsoleOutHandle;
    void* ConOut;
    EFI_HANDLE StandardErrorHandle;
    void* StdErr;
    void* RuntimeServices;
    EFI_BOOT_SERVICES* BootServices;
};
static_assert(offsetof(EFI_BOOT_SERVICES, GetMemoryMap) == 56, "GetMemoryMap");
static_assert(offsetof(EFI_BOOT_SERVICES, ExitBootServices) == 232, "ExitBootServices");
static_assert(offsetof(EFI_BOOT_SERVICES, Stall) == 248, "Stall");
static_assert(offsetof(EFI_BOOT_SERVICES, LocateProtocol) == 320, "LocateProtocol");
static_assert(offsetof(EFI_SYSTEM_TABLE, BootServices) == 96, "BootServices");

constexpr size_t ARENA_SZ = 2 * 1024 * 1024;
alignas(64) static uint8_t s_arena[ARENA_SZ];
static size_t s_arenaOff = 0;
extern "C" void* malloc(size_t sz) {
    sz = (sz + 15ULL) & ~15ULL;
    if (s_arenaOff + sz > ARENA_SZ) return nullptr;
    void* p = &s_arena[s_arenaOff]; s_arenaOff += sz; return p;
}
extern "C" void free(void*) {}
extern "C" void* realloc(void* p, size_t sz) { void* np = malloc(sz); if (np && p) std::memcpy(np, p, sz); return np; }
extern "C" void* calloc(size_t n, size_t sz) { size_t t = n * sz; void* p = malloc(t); if (p) std::memset(p, 0, t); return p; }
void* operator new(size_t sz) { return malloc(sz); }
void* operator new[](size_t sz) { return malloc(sz); }
void operator delete(void* p) noexcept { free(p); }
void operator delete[](void* p) noexcept { free(p); }
void operator delete(void* p, size_t) noexcept { free(p); }
void operator delete[](void* p, size_t) noexcept { free(p); }

static inline uint64_t readTsc() { uint32_t lo, hi; __asm__ __volatile__("rdtsc" : "=a"(lo), "=d"(hi)); return ((uint64_t)hi << 32) | lo; }
static inline float edgeFn(float ax, float ay, float bx, float by, float px, float py) { return (px - ax) * (by - ay) - (py - ay) * (bx - ax); }

static void rasterTri(uint32_t* fb, int w, int h, lura::SceneVertex v0, lura::SceneVertex v1, lura::SceneVertex v2) {
    float area = edgeFn(v0.x, v0.y, v1.x, v1.y, v2.x, v2.y);
    if (fabsf(area) < 1e-3f) return;
    if (area < 0.0f) { std::swap(v1, v2); area = -area; }
    int minX = std::max(0, (int)floorf(std::min({v0.x, v1.x, v2.x}))), maxX = std::min(w - 1, (int)ceilf(std::max({v0.x, v1.x, v2.x})));
    int minY = std::max(0, (int)floorf(std::min({v0.y, v1.y, v2.y}))), maxY = std::min(h - 1, (int)ceilf(std::max({v0.y, v1.y, v2.y})));
    if (minX > maxX || minY > maxY) return;
    float invA = 1.0f / area, dy12 = v2.y - v1.y, dx12 = v1.x - v2.x, dy20 = v0.y - v2.y, dx20 = v2.x - v0.x, dy01 = v1.y - v0.y, dx01 = v0.x - v1.x;
    float w0_row = edgeFn(v1.x, v1.y, v2.x, v2.y, minX + 0.5f, minY + 0.5f), w1_row = edgeFn(v2.x, v2.y, v0.x, v0.y, minX + 0.5f, minY + 0.5f), w2_row = edgeFn(v0.x, v0.y, v1.x, v1.y, minX + 0.5f, minY + 0.5f);
    bool opaque = (v0.a == 255 && v1.a == 255 && v2.a == 255 && v0.r == v1.r && v1.r == v2.r && v0.g == v1.g && v1.g == v2.g && v0.b == v1.b && v1.b == v2.b);
    uint32_t solidPix = 0xFF000000U | ((uint32_t)v0.r << 16) | ((uint32_t)v0.g << 8) | (uint32_t)v0.b;
    for (int y = minY; y <= maxY; ++y) {
        float w0 = w0_row, w1 = w1_row, w2 = w2_row; uint32_t* row = fb + y * w;
        for (int x = minX; x <= maxX; ++x) {
            if (w0 >= 0.0f && w1 >= 0.0f && w2 >= 0.0f) {
                if (opaque) row[x] = solidPix;
                else {
                    float b0 = w0 * invA, b1 = w1 * invA, b2 = w2 * invA; uint32_t a = (uint32_t)(v0.a * b0 + v1.a * b1 + v2.a * b2 + 0.5f);
                    if (a > 0) {
                        uint32_t r = (uint32_t)(v0.r * b0 + v1.r * b1 + v2.r * b2 + 0.5f), g = (uint32_t)(v0.g * b0 + v1.g * b1 + v2.g * b2 + 0.5f), b = (uint32_t)(v0.b * b0 + v1.b * b1 + v2.b * b2 + 0.5f);
                        uint32_t dst = row[x], ia = 255 - a;
                        row[x] = 0xFF000000U | (((r * a + ((dst >> 16) & 0xFF) * ia) >> 8) << 16) | (((g * a + ((dst >> 8) & 0xFF) * ia) >> 8) << 8) | ((b * a + (dst & 0xFF) * ia) >> 8);
                    }
                }
            }
            w0 += dy12; w1 += dy20; w2 += dy01;
        }
        w0_row += dx12; w1_row += dx20; w2_row += dx01;
    }
}

static void rasterTextQuad(uint32_t* fb, int w, int h, const lura::SceneVertex& v0, const lura::SceneVertex& v2) {
    const uint8_t* atlas = lura::fontAtlas();
    int minX = std::max(0, (int)floorf(v0.x)), maxX = std::min(w - 1, (int)ceilf(v2.x)), minY = std::max(0, (int)floorf(v0.y)), maxY = std::min(h - 1, (int)ceilf(v2.y));
    float dx = v2.x - v0.x, dy = v2.y - v0.y;
    if (dx <= 1e-3f || dy <= 1e-3f) return;
    for (int y = minY; y <= maxY; ++y) {
        float ty = ((y + 0.5f) - v0.y) / dy; if (ty < 0.0f || ty > 1.0f) continue;
        int ay = std::max(0, std::min(lura::FONT_ATLAS_H - 1, (int)((v0.v + ty * (v2.v - v0.v)) * lura::FONT_ATLAS_H)));
        uint32_t* row = fb + y * w; const uint8_t* aRow = atlas + ay * lura::FONT_ATLAS_W;
        for (int x = minX; x <= maxX; ++x) {
            float tx = ((x + 0.5f) - v0.x) / dx; if (tx < 0.0f || tx > 1.0f) continue;
            int ax = std::max(0, std::min(lura::FONT_ATLAS_W - 1, (int)((v0.u + tx * (v2.u - v0.u)) * lura::FONT_ATLAS_W)));
            uint32_t a = (v0.a * aRow[ax]) >> 8;
            if (a > 0) {
                uint32_t dst = row[x], ia = 255 - a;
                row[x] = 0xFF000000U | (((v0.r * a + ((dst >> 16) & 0xFF) * ia) >> 8) << 16) | (((v0.g * a + ((dst >> 8) & 0xFF) * ia) >> 8) << 8) | ((v0.b * a + (dst & 0xFF) * ia) >> 8);
            }
        }
    }
}

static void drawPointer(uint32_t* fb, int w, int h, float cx, float cy, bool pressed) {
    lura::SceneVertex c0{cx, cy, 0, 0, 18, 22, 36, 255}, c1{cx, cy + 28.0f, 0, 0, 18, 22, 36, 255}, c2{cx + 20.0f, cy + 20.0f, 0, 0, 18, 22, 36, 255};
    rasterTri(fb, w, h, c0, c1, c2);
    uint8_t r = pressed ? 120 : 245, g = pressed ? 210 : 248, b = 255;
    lura::SceneVertex i0{cx + 2.0f, cy + 3.5f, 0, 0, r, g, b, 255}, i1{cx + 2.0f, cy + 23.5f, 0, 0, r, g, b, 255}, i2{cx + 16.5f, cy + 18.0f, 0, 0, r, g, b, 255};
    rasterTri(fb, w, h, i0, i1, i2);
}

static lura::Demo g_demo;
static lura::SceneVertex s_verts[lura::SCENE_MAX_VERTS];
static lura::ScenePrim s_prims[lura::SCENE_MAX_PRIMS];
static lura::Scene g_scene;
static uefi_os::Ps2State g_ps2;

extern "C" EFI_STATUS EFIAPI efi_main(EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE* SystemTable) {
    EFI_BOOT_SERVICES* bs = SystemTable->BootServices;
    
    __asm__ __volatile__("fninit\n\tmov %%cr0, %%rax\n\tand $0xFFFFFFFFFFFFFFFB, %%rax\n\tor $0x2, %%rax\n\tmov %%rax, %%cr0\n\tmov %%cr4, %%rax\n\tor $0x600, %%rax\n\tmov %%rax, %%cr4\n\t" : : : "rax");
    EFI_GUID gopGuid = {0x9042a9de, 0x23dc, 0x4a38, 0x6a5180d0de7afb96ULL};
    EFI_GRAPHICS_OUTPUT_PROTOCOL* gop = nullptr;
    if (EFI_ERROR(bs->LocateProtocol(&gopGuid, nullptr, (void**)&gop)) || !gop) return 1;
    uint32_t bestMode = gop->Mode->Mode;
    for (uint32_t m = 0; m < gop->Mode->MaxMode; ++m) {
        EFI_GRAPHICS_OUTPUT_MODE_INFORMATION* info = nullptr; UINTN sz = 0;
        if (!EFI_ERROR(gop->QueryMode(gop, m, &sz, &info)) && info && info->HorizontalResolution == 1920 && info->VerticalResolution == 1080) { bestMode = m; break; }
    }
    gop->SetMode(gop, bestMode); int w = (int)gop->Mode->Info->HorizontalResolution, h = (int)gop->Mode->Info->VerticalResolution;
    int stride = (int)gop->Mode->Info->PixelsPerScanLine;
    uint32_t* mmioFb = (uint32_t*)(uintptr_t)gop->Mode->FrameBufferBase;
    typedef EFI_STATUS (EFIAPI *AllocPagesFn)(int, int, UINTN, uint64_t*);
    auto allocPages = *(AllocPagesFn*)((char*)bs + 40);
    uint64_t backPhys = 0, mapPhys = 0;
    UINTN fbPages = ((size_t)w * (size_t)h * sizeof(uint32_t) + 4095ULL) / 4096ULL;
    if (EFI_ERROR(allocPages(0 /* AllocateAnyPages */, 2 /* EfiLoaderData */, fbPages, &backPhys))) return 1;
    if (EFI_ERROR(allocPages(0 /* AllocateAnyPages */, 2 /* EfiLoaderData */, 16 /* 64KB */, &mapPhys))) return 1;
    uint32_t* backBuf = (uint32_t*)(uintptr_t)backPhys;
    if (!backBuf || !mmioFb) { return 1; } uint64_t t0 = readTsc(); bs->Stall(100000); uint64_t tscHz = (readTsc() - t0) * 10ULL;
    if (tscHz < 1000000ULL) tscHz = 1000000000ULL;

    // Exit UEFI Boot Services — OpenLura OS takes full bare-metal ownership!
    constexpr UINTN MAP_CAP = 65536;
    void* memMapBuf = (void*)(uintptr_t)mapPhys;
    for (int tries = 0; tries < 5; ++tries) {
        UINTN mapSz = MAP_CAP, mapKey = 0, descSz = 0; UINT32 descVer = 0;
        if (!EFI_ERROR(bs->GetMemoryMap(&mapSz, memMapBuf, &mapKey, &descSz, &descVer))) {
            if (!EFI_ERROR(bs->ExitBootServices(ImageHandle, mapKey))) break;
        }
    }
    __asm__ __volatile__("cli"); uefi_os::enableUsbPortPower(); g_ps2.init(w, h);
    g_scene.verts = s_verts; g_scene.prims = s_prims; g_demo.init(0x4F535545ULL, w, h);
    uint64_t lastTsc = readTsc();

    while (true) {
        uint64_t nowTsc = readTsc(); float dt = (float)((double)(nowTsc - lastTsc) / (double)tscHz); lastTsc = nowTsc;
        if (dt <= 0.0001f) dt = 0.001f; else if (dt > 0.05f) dt = 0.05f;
        lura::InputState in{};
        g_ps2.poll(w, h, in);
        if (g_ps2.rebootReq) { uefi_os::ps2WaitWrite(); uefi_os::outb(0x64, 0xFE); while (true) __asm__ __volatile__("hlt"); }

        float rem = dt; lura::InputState stepIn = in;
        while (rem > 0.0f) {
            float step = rem > (1.0f / 60.0f) ? (1.0f / 60.0f) : rem;
            g_demo.update(step, stepIn); stepIn = {}; rem -= step;
        }
        g_scene.reset(); g_demo.render(g_scene);

        uint32_t bg = 0xFF000000U | ((uint32_t)g_scene.bgR << 16) | ((uint32_t)g_scene.bgG << 8) | (uint32_t)g_scene.bgB;
        for (int i = 0, n = w * h; i < n; ++i) backBuf[i] = bg;
        for (uint32_t i = 0; i < g_scene.nPrims; ++i) {
            const lura::ScenePrim& p = g_scene.prims[i];
            if (p.kind == lura::PRIM_TEXT_QUADS) {
                for (uint32_t q = 0; q + 3 < p.count; q += 4) rasterTextQuad(backBuf, w, h, g_scene.verts[p.start + q], g_scene.verts[p.start + q + 2]);
            } else if (p.kind == lura::PRIM_TRI_STRIP) {
                for (uint32_t k = 0; k + 2 < p.count; ++k) {
                    if (k & 1) rasterTri(backBuf, w, h, g_scene.verts[p.start + k + 1], g_scene.verts[p.start + k], g_scene.verts[p.start + k + 2]);
                    else       rasterTri(backBuf, w, h, g_scene.verts[p.start + k], g_scene.verts[p.start + k + 1], g_scene.verts[p.start + k + 2]);
                }
            } else if (p.kind == lura::PRIM_TRI_FAN) {
                for (uint32_t k = 1; k + 1 < p.count; ++k) rasterTri(backBuf, w, h, g_scene.verts[p.start], g_scene.verts[p.start + k], g_scene.verts[p.start + k + 1]);
            } else if (p.kind == lura::PRIM_TRIANGLES) {
                for (uint32_t k = 0; k + 2 < p.count; k += 3) rasterTri(backBuf, w, h, g_scene.verts[p.start + k], g_scene.verts[p.start + k + 1], g_scene.verts[p.start + k + 2]);
            }
        }
        drawPointer(backBuf, w, h, g_ps2.curX, g_ps2.curY, g_ps2.btnLeft);
        for (int y = 0; y < h; ++y) std::memcpy(mmioFb + (size_t)y * stride, backBuf + (size_t)y * w, (size_t)w * sizeof(uint32_t));
    }
}
