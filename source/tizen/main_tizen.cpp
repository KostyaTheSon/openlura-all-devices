#include <emscripten.h>
#include <emscripten/html5.h>
#include <GLES2/gl2.h>
#include <cstdio>
#include "demo.h"
#include "gl_backend.h"

static lura::Demo g_demo;
static lura::SceneVertex s_sceneVerts[lura::SCENE_MAX_VERTS];
static lura::ScenePrim s_scenePrims[lura::SCENE_MAX_PRIMS];
static lura::Scene g_scene;
static lura::InputState g_in{};
static int g_fbW = 1920, g_fbH = 1080;
static double g_lastT = 0.0;

static void syncCanvasSize() {
    emscripten_set_canvas_element_size("#canvas", g_fbW, g_fbH);
    g_demo.screenW = g_fbW;
    g_demo.screenH = g_fbH;
    lura::glBackendResize(g_fbW, g_fbH);
}

static EM_BOOL onResize(int, const EmscriptenUiEvent*, void*) {
    syncCanvasSize();
    return EM_TRUE;
}

static EM_BOOL onKeyDown(int, const EmscriptenKeyboardEvent* e, void*) {
    int code = e->keyCode ? e->keyCode : e->which;
    switch (code) {
        case 37: case 428: g_in.left = true; return EM_TRUE;
        case 39: case 427: g_in.right = true; return EM_TRUE;
        case 38: case 404: g_in.up = true; return EM_TRUE;
        case 40: case 405: g_in.down = true; return EM_TRUE;
        case 13: case 32: case 48: g_in.minus = true; return EM_TRUE;
        case 49: case 415: case 10252: case 406: g_in.one = true; return EM_TRUE;
        case 50: case 19: g_in.two = true; return EM_TRUE;
        case 51: case 83: case 403: g_in.shake = true; return EM_TRUE;
        case 10009:
            emscripten_run_script("try{tizen.application.getCurrentApplication().exit();}catch(e){}");
            return EM_TRUE;
        default: break;
    }
    return EM_FALSE;
}

static EM_BOOL onMouseMove(int, const EmscriptenMouseEvent* e, void*) {
    double cssW = 1920.0, cssH = 1080.0;
    emscripten_get_element_css_size("#canvas", &cssW, &cssH);
    g_in.ptrValid = true;
    g_in.ptrX = (float)e->targetX / (float)(cssW > 1.0 ? cssW : 1.0);
    g_in.ptrY = (float)e->targetY / (float)(cssH > 1.0 ? cssH : 1.0);
    return EM_TRUE;
}

static EM_BOOL onMouseDown(int, const EmscriptenMouseEvent* e, void*) {
    onMouseMove(0, e, nullptr);
    g_in.a = true;
    g_in.aPressed = true;
    return EM_TRUE;
}

static EM_BOOL onMouseUp(int, const EmscriptenMouseEvent*, void*) {
    g_in.a = false;
    g_in.aReleased = true;
    return EM_TRUE;
}

extern "C" int g_tizenRawFps = 0;
static double s_tizenRawSmooth = 0.0;

static void mainLoop() {
    double t0 = emscripten_get_now();
    double now = t0 * 0.001;
    float dt = (float)(now - g_lastT);
    g_lastT = now;
    if (dt <= 0.0f) dt = 1.0f / 60.0f;
    if (dt > 0.1f) dt = 0.1f;

    g_demo.update(dt, g_in);
    g_in.aPressed = g_in.aReleased = false;
    g_in.left = g_in.right = g_in.up = g_in.down = false;
    g_in.one = g_in.two = g_in.minus = g_in.shake = false;

    g_scene.reset();
    g_demo.render(g_scene);
    lura::glBackendRender(g_scene);

    double t1 = emscripten_get_now();
    static double s_winStart = 0.0, s_accumWork = 0.0;
    static int s_accumFrames = 0;
    if (s_winStart <= 0.0) s_winStart = t0;
    s_accumWork += (t1 - t0);
    s_accumFrames++;
    if (t1 - s_winStart >= 250.0 && s_accumFrames > 0) {
        double effWork = (s_accumWork < 0.25) ? 0.25 : s_accumWork;
        double inst = (s_accumFrames * 1000.0) / effWork;
        if (inst > 9999.0) inst = 9999.0;
        s_tizenRawSmooth = (s_tizenRawSmooth <= 0.0) ? inst : (s_tizenRawSmooth * 0.50 + inst * 0.50);
        g_tizenRawFps = (int)(s_tizenRawSmooth + 0.5);
        s_winStart = t1;
        s_accumWork = 0.0;
        s_accumFrames = 0;
    }
}

int main() {
    EmscriptenWebGLContextAttributes attrs;
    emscripten_webgl_init_context_attributes(&attrs);
    attrs.alpha = false;
    attrs.antialias = false;
    attrs.majorVersion = 1;
    attrs.minorVersion = 0;

    EMSCRIPTEN_WEBGL_CONTEXT_HANDLE ctx = emscripten_webgl_create_context("#canvas", &attrs);
    if (ctx <= 0) return 1;
    emscripten_webgl_make_context_current(ctx);

    syncCanvasSize();
    emscripten_set_resize_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, nullptr, EM_FALSE, onResize);
    emscripten_set_keydown_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, nullptr, EM_FALSE, onKeyDown);
    emscripten_set_mousemove_callback("#canvas", nullptr, EM_FALSE, onMouseMove);
    emscripten_set_mousedown_callback("#canvas", nullptr, EM_FALSE, onMouseDown);
    emscripten_set_mouseup_callback("#canvas", nullptr, EM_FALSE, onMouseUp);

    g_scene.verts = s_sceneVerts;
    g_scene.prims = s_scenePrims;
    lura::glBackendInit(g_fbW, g_fbH);
    g_demo.init(0x54495A4EULL, g_fbW, g_fbH);

    g_lastT = emscripten_get_now() * 0.001;
    emscripten_set_main_loop(mainLoop, 0, 1);
    return 0;
}
