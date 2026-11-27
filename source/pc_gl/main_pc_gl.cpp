#include <GLFW/glfw3.h>
#include <cstdio>
#include "demo.h"
#include "gl_backend.h"

static lura::Demo g_demo;
static lura::SceneVertex s_sceneVerts[lura::SCENE_MAX_VERTS];
static lura::ScenePrim s_scenePrims[lura::SCENE_MAX_PRIMS];
static lura::Scene g_scene;
static lura::InputState g_in{};
static int g_fbW = 1000, g_fbH = 640;

static void onCursorEnter(GLFWwindow*, int entered) {
    static int s_enters = 0;
    static double s_t0 = 0.0;
    double now = glfwGetTime();
    if (now - s_t0 > 0.75) { s_enters = 0; s_t0 = now; }
    if (entered) {
        s_enters++;
        if (s_enters >= 3) {
            g_in.shake = true;
            s_enters = 0;
            s_t0 = now + 1.5;
        }
    }
}

static void onWindowPos(GLFWwindow*, int xpos, int ypos) {
    static int s_lastX = 0, s_lastY = 0, s_lastDirX = 0, s_flips = 0;
    static bool s_init = false;
    static double s_windowStart = 0.0;
    double now = glfwGetTime();
    if (!s_init) { s_lastX = xpos; s_lastY = ypos; s_init = true; return; }
    int dx = xpos - s_lastX;
    int dy = ypos - s_lastY;
    s_lastX = xpos; s_lastY = ypos;
    if (now - s_windowStart > 0.55) { s_flips = 0; s_windowStart = now; }
    int dirX = (dx > 16) ? 1 : (dx < -16 ? -1 : 0);
    if (dirX != 0 && dirX != s_lastDirX) {
        if (s_lastDirX != 0) s_flips++;
        s_lastDirX = dirX;
        if (s_flips >= 3) {
            g_in.shake = true;
            s_flips = 0;
            s_windowStart = now + 1.5;
        }
    }
    (void)dy;
}

static void onFramebufferSize(GLFWwindow*, int w, int h) {
    g_fbW = w > 0 ? w : 1;
    g_fbH = h > 0 ? h : 1;
    g_demo.screenW = g_fbW;
    g_demo.screenH = g_fbH;
    lura::glBackendResize(g_fbW, g_fbH);
}

static void onCursorPos(GLFWwindow* win, double x, double y) {
    int ww = 1, wh = 1;
    glfwGetWindowSize(win, &ww, &wh);
    g_in.ptrValid = true;
    g_in.ptrX = (float)(x / (ww > 0 ? ww : 1));
    g_in.ptrY = (float)(y / (wh > 0 ? wh : 1));

    static double s_lastX = 0.0, s_t0 = 0.0;
    static int s_lastDir = 0, s_flips = 0;
    static bool s_hasLast = false;
    double now = glfwGetTime();
    if (g_in.a) { s_hasLast = false; s_flips = 0; return; }
    if (!s_hasLast) { s_lastX = x; s_t0 = now; s_hasLast = true; return; }
    double dx = x - s_lastX;
    s_lastX = x;
    if (now - s_t0 > 0.45) { s_flips = 0; s_t0 = now; }
    int dir = (dx > 38.0) ? 1 : (dx < -38.0 ? -1 : 0);
    if (dir != 0 && dir != s_lastDir) {
        if (s_lastDir != 0) s_flips++;
        s_lastDir = dir;
        if (s_flips >= 4) {
            g_in.shake = true;
            s_flips = 0;
            s_t0 = now + 1.5;
        }
    }
}

static void onMouseButton(GLFWwindow*, int button, int action, int) {
    if (button == GLFW_MOUSE_BUTTON_LEFT) {
        if (action == GLFW_PRESS) {
            g_in.a = true;
            g_in.aPressed = true;
        } else if (action == GLFW_RELEASE) {
            g_in.a = false;
            g_in.aReleased = true;
        }
    }
}

static void onKey(GLFWwindow* win, int key, int, int action, int) {
    if (action != GLFW_PRESS && action != GLFW_REPEAT) return;
    switch (key) {
        case GLFW_KEY_ESCAPE: glfwSetWindowShouldClose(win, GLFW_TRUE); break;
        case GLFW_KEY_LEFT:   g_in.left = true; break;
        case GLFW_KEY_RIGHT:  g_in.right = true; break;
        case GLFW_KEY_UP:     g_in.up = true; break;
        case GLFW_KEY_DOWN:   g_in.down = true; break;
        case GLFW_KEY_SPACE:  g_in.minus = true; break;
        case GLFW_KEY_1:      g_in.one = true; break;
        case GLFW_KEY_2:      g_in.two = true; break;
        case GLFW_KEY_S:      g_in.shake = true; break;
        default: break;
    }
}

#include <cstdlib>
int main() {
    setenv("vblank_mode", "0", 1);
    if (!glfwInit()) {
        std::fprintf(stderr, "Failed to initialize GLFW\n");
        return 1;
    }

    glfwWindowHint(GLFW_SAMPLES, 4);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 2);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 1);

    GLFWwindow* win = glfwCreateWindow(1000, 640, "OpenLura - PC OpenGL (GLFW)", nullptr, nullptr);
    if (!win) {
        glfwTerminate();
        return 1;
    }

    glfwMakeContextCurrent(win);
    glfwSwapInterval(0);

    glfwGetFramebufferSize(win, &g_fbW, &g_fbH);
    glfwSetFramebufferSizeCallback(win, onFramebufferSize);
    glfwSetWindowPosCallback(win, onWindowPos);
    glfwSetCursorEnterCallback(win, onCursorEnter);
    glfwSetCursorPosCallback(win, onCursorPos);
    glfwSetMouseButtonCallback(win, onMouseButton);
    glfwSetKeyCallback(win, onKey);

    g_scene.verts = s_sceneVerts;
    g_scene.prims = s_scenePrims;
    lura::glBackendInit(g_fbW, g_fbH);
    g_demo.init(0x4C555241ULL, g_fbW, g_fbH);

    double lastT = glfwGetTime();
    while (!glfwWindowShouldClose(win) && !g_demo.quit) {
        glfwPollEvents();
        double now = glfwGetTime();
        float dt = (float)(now - lastT);
        lastT = now;
        if (dt > 0.1f) dt = 0.1f;

        g_demo.update(dt, g_in);
        g_in.aPressed = g_in.aReleased = false;
        g_in.left = g_in.right = g_in.up = g_in.down = false;
        g_in.one = g_in.two = g_in.minus = g_in.shake = false;

        g_scene.reset();
        g_demo.render(g_scene);
        lura::glBackendRender(g_scene);

        glfwSwapBuffers(win);
    }

    lura::glBackendShutdown();
    glfwDestroyWindow(win);
    glfwTerminate();
    return 0;
}
