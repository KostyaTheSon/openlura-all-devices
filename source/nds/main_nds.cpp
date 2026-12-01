#include "../core/demo.h"
#include "nds_backend.h"
#include <nds.h>
#include <array>

using namespace lura;

extern uint32_t g_usStep, g_usRender, g_usSubmit;

static inline uint32_t ticksToUs(uint32_t ticks) {
    return (uint32_t)((uint64_t)ticks * 1000000ull / 33513982ull);
}

int main() {
    defaultExceptionHandler();
    ndsInit();

    static std::array<SceneVertex, 4096> verts;
    static std::array<ScenePrim, 512> prims;
    Scene scene;
    scene.verts = verts.data();
    scene.prims = prims.data();
    scene.maxVerts = 4096;
    scene.maxPrims = 512;

    Demo demo;
    demo.init(0x12345678ull, 256, 192);

    bool prevTouch = false;
    touchPosition touch;

    while (!demo.quit && pmMainLoop()) {
        scanKeys();
        uint32_t held = keysHeld();
        uint32_t down = keysDown();
        uint32_t up   = keysUp();
        if (down & KEY_START) break;

        InputState in;
        in.left  = (down & KEY_LEFT)   != 0;
        in.right = (down & KEY_RIGHT)  != 0;
        in.up    = (down & KEY_UP)     != 0;
        in.down  = (down & KEY_DOWN)   != 0;
        in.one   = (down & KEY_A)      != 0;
        in.two   = (down & KEY_B)      != 0;
        in.minus = (down & KEY_SELECT) != 0;
        in.shake = (down & (KEY_L | KEY_R)) != 0;

        bool touching = (held & KEY_TOUCH) != 0;
        if (touching) {
            touchRead(&touch);
            in.ptrValid = true;
            in.ptrX = (float)touch.px / 256.0f;
            in.ptrY = (float)touch.py / 192.0f;
        } else {
            in.ptrValid = prevTouch;
        }
        in.a         = touching;
        in.aPressed  = (down & KEY_TOUCH) != 0;
        in.aReleased = (up   & KEY_TOUCH) != 0;
        prevTouch = touching;

        cpuStartTiming(2);
        demo.update(1.0f / 60.0f, in);
        g_usStep = ticksToUs(cpuEndTiming());

        cpuStartTiming(2);
        scene.reset();
        demo.render(scene);
        g_usRender = ticksToUs(cpuEndTiming());

        cpuStartTiming(2);
        ndsSubmitScene(scene);
        g_usSubmit = ticksToUs(cpuEndTiming());

        ndsUpdateTopHud(demo, scene.nVerts);
        ndsEndFrame();
    }
    return 0;
}
