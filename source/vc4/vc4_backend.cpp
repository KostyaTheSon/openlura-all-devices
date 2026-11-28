#include <time.h>
/* vc4_backend.cpp — OpenLura VC IV OpenGL ES 2.0 renderer. */
#include "vc4_backend.h"
#include "vc4_tess.h"
#include "../core/font_atlas.h"
#include <android/log.h>
#include <cstdlib>
#include <cstring>

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "OpenLuraVC4", __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "OpenLuraVC4", __VA_ARGS__)

namespace lura {

static EGLDisplay s_dpy = EGL_NO_DISPLAY;
static EGLSurface s_surf = EGL_NO_SURFACE;
static EGLContext s_ctx = EGL_NO_CONTEXT;
static int s_w = 480, s_h = 320;
static int s_virtW = 810, s_virtH = 540;

static void calcVirtualSize(int w, int h, int& vw, int& vh) {
  int m = (w < h) ? w : h;
  if (w > 0 && h > 0 && m < 480) { vw = w * 2; vh = h * 2; }
  else { vw = w > 0 ? w : 640; vh = h > 0 ? h : 960; }
}

static GLuint s_progSolid = 0;
static GLuint s_progText = 0;
static GLuint s_vbo = 0;
static GLuint s_iboQuads = 0;
static GLuint s_texFont = 0;

static GLint s_uProjSolid = -1;
static GLint s_uProjText = -1;
static GLint s_uFontTex = -1;

static constexpr uint32_t MAX_TEXT_QUADS = SCENE_MAX_VERTS / 4;

static const char* kVertSrc =
    "attribute vec2 a_pos;\n"
    "attribute vec2 a_uv;\n"
    "attribute vec4 a_col;\n"
    "uniform mat4 u_proj;\n"
    "varying vec2 v_uv;\n"
    "varying vec4 v_col;\n"
    "void main() {\n"
    "  v_uv = a_uv;\n"
    "  v_col = a_col;\n"
    "  gl_Position = u_proj * vec4(a_pos, 0.0, 1.0);\n"
    "}\n";

static const char* kFragSolidSrc =
    "precision mediump float;\n"
    "varying vec4 v_col;\n"
    "void main() {\n"
    "  gl_FragColor = v_col;\n"
    "}\n";

static const char* kFragTextSrc =
    "precision mediump float;\n"
    "uniform sampler2D u_tex;\n"
    "varying vec2 v_uv;\n"
    "varying vec4 v_col;\n"
    "void main() {\n"
    "  float a = texture2D(u_tex, v_uv).a;\n"
    "  gl_FragColor = vec4(v_col.rgb, v_col.a * a);\n"
    "}\n";

static GLuint compileShader(GLenum type, const char* src) {
  GLuint sh = glCreateShader(type);
  glShaderSource(sh, 1, &src, nullptr);
  glCompileShader(sh);
  GLint ok = 0;
  glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
  if (!ok) {
    char buf[512];
    glGetShaderInfoLog(sh, sizeof(buf), nullptr, buf);
    LOGE("Shader compile failed: %s", buf);
  }
  return sh;
}

static GLuint linkProgram(const char* vsSrc, const char* fsSrc) {
  GLuint vs = compileShader(GL_VERTEX_SHADER, vsSrc);
  GLuint fs = compileShader(GL_FRAGMENT_SHADER, fsSrc);
  GLuint prog = glCreateProgram();
  glAttachShader(prog, vs);
  glAttachShader(prog, fs);
  glBindAttribLocation(prog, 0, "a_pos");
  glBindAttribLocation(prog, 1, "a_uv");
  glBindAttribLocation(prog, 2, "a_col");
  glLinkProgram(prog);
  glDeleteShader(vs);
  glDeleteShader(fs);
  return prog;
}

static void uploadFontAtlas() {
  const size_t totalPixels = (size_t)FONT_ATLAS_W * FONT_ATLAS_H;
  uint8_t* pixels = (uint8_t*)std::calloc(totalPixels, 1);
  if (!pixels) return;

  size_t dst = 0;
  for (int i = 0; i + 1 < FONT_RLE_SIZE && dst < totalPixels; i += 2) {
    uint8_t run = font_rle[i];
    uint8_t val = font_rle[i + 1];
    size_t end = dst + run;
    if (end > totalPixels) end = totalPixels;
    std::memset(pixels + dst, val, end - dst);
    dst = end;
  }

  glGenTextures(1, &s_texFont);
  glBindTexture(GL_TEXTURE_2D, s_texFont);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_ALPHA, FONT_ATLAS_W, FONT_ATLAS_H, 0,
               GL_ALPHA, GL_UNSIGNED_BYTE, pixels);
  std::free(pixels);
}

static void setOrthoProj(GLint loc, int w, int h) {
  float m[16] = {
    2.0f / (float)w,  0.0f,             0.0f, 0.0f,
    0.0f,            -2.0f / (float)h,  0.0f, 0.0f,
    0.0f,             0.0f,            -1.0f, 0.0f,
   -1.0f,             1.0f,             0.0f, 1.0f
  };
  glUniformMatrix4fv(loc, 1, GL_FALSE, m);
}

static bool s_projDirty = true;

Vc4Video vc4Init(ANativeWindow* window) {
  Vc4Video out;
  s_dpy = eglGetDisplay(EGL_DEFAULT_DISPLAY);
  eglInitialize(s_dpy, nullptr, nullptr);

  const EGLint attribs[] = {
    EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT,
    EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
    EGL_RED_SIZE, 5,
    EGL_GREEN_SIZE, 6,
    EGL_BLUE_SIZE, 5,
    EGL_DEPTH_SIZE, 0,
    EGL_STENCIL_SIZE, 0,
    EGL_NONE
  };
  EGLConfig cfg;
  EGLint numCfg = 0;
  eglChooseConfig(s_dpy, attribs, &cfg, 1, &numCfg);

  EGLint format = 0;
  eglGetConfigAttrib(s_dpy, cfg, EGL_NATIVE_VISUAL_ID, &format);
  ANativeWindow_setBuffersGeometry(window, 0, 0, format);

  s_surf = eglCreateWindowSurface(s_dpy, cfg, window, nullptr);
  const EGLint ctxAttribs[] = { EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE };
  s_ctx = eglCreateContext(s_dpy, cfg, EGL_NO_CONTEXT, ctxAttribs);

  if (eglMakeCurrent(s_dpy, s_surf, s_surf, s_ctx) == EGL_FALSE) {
    LOGE("eglMakeCurrent failed");
    return out;
  }

  eglQuerySurface(s_dpy, s_surf, EGL_WIDTH, &s_w);
  eglQuerySurface(s_dpy, s_surf, EGL_HEIGHT, &s_h);
  calcVirtualSize(s_w, s_h, s_virtW, s_virtH);
  LOGI("OpenLura VC IV initialized: %dx%d (virtual %dx%d) | GL_VENDOR: %s | GL_RENDERER: %s | GL_VERSION: %s",
       s_w, s_h, s_virtW, s_virtH, glGetString(GL_VENDOR), glGetString(GL_RENDERER), glGetString(GL_VERSION));

  s_progSolid = linkProgram(kVertSrc, kFragSolidSrc);
  s_progText = linkProgram(kVertSrc, kFragTextSrc);
  s_uProjSolid = glGetUniformLocation(s_progSolid, "u_proj");
  s_uProjText = glGetUniformLocation(s_progText, "u_proj");
  s_uFontTex = glGetUniformLocation(s_progText, "u_tex");

  glGenBuffers(1, &s_vbo);
  glBindBuffer(GL_ARRAY_BUFFER, s_vbo);
  glBufferData(GL_ARRAY_BUFFER, SCENE_MAX_VERTS * 2 * sizeof(SceneVertex), nullptr, GL_STREAM_DRAW);

  glGenBuffers(1, &s_iboQuads);
  glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, s_iboQuads);
  uint16_t* idx = (uint16_t*)std::malloc(MAX_TEXT_QUADS * 6 * sizeof(uint16_t));
  if (idx) {
    for (uint32_t q = 0; q < MAX_TEXT_QUADS; ++q) {
      uint16_t base = (uint16_t)(q * 4);
      idx[q * 6 + 0] = base + 0;
      idx[q * 6 + 1] = base + 1;
      idx[q * 6 + 2] = base + 2;
      idx[q * 6 + 3] = base + 0;
      idx[q * 6 + 4] = base + 2;
      idx[q * 6 + 5] = base + 3;
    }
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, MAX_TEXT_QUADS * 6 * sizeof(uint16_t), idx, GL_STATIC_DRAW);
    std::free(idx);
  }

  uploadFontAtlas();
  vc4TessInitGL();
  g_vc4UseGpuQuad = true;

  glDisable(GL_DEPTH_TEST);
  glDisable(GL_CULL_FACE);
  glEnable(GL_BLEND);
  glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
  glViewport(0, 0, s_w, s_h);

  out.fbW = s_w;
  out.fbH = s_h;
  out.virtW = s_virtW;
  out.virtH = s_virtH;
  s_projDirty = true;
  s_projDirty = true;
  out.valid = true;
  return out;
}


void vc4Resize(int w, int h, int& outVirtW, int& outVirtH) {
  if (w <= 0 || h <= 0) return;
  s_w = w;
  s_h = h;
  calcVirtualSize(s_w, s_h, s_virtW, s_virtH);
  outVirtW = s_virtW;
  outVirtH = s_virtH;
  glViewport(0, 0, s_w, s_h);
  s_projDirty = true;
}

int g_vc4RawFps = 0;
static double s_frameStartT = 0.0;
static double nowMonoSec() {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}
void vc4BeginFrame(const Scene& s) {
  s_frameStartT = nowMonoSec();
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  glViewport(0, 0, s_w, s_h);
  glClearColor(s.bgR / 255.0f, s.bgG / 255.0f, s.bgB / 255.0f, 1.0f);
  glClear(GL_COLOR_BUFFER_BIT);
}

void vc4SubmitScene(const Scene& s) {
  vc4TessFlushBack(s_virtW, s_virtH);
  if (s.nVerts == 0 || s.nPrims == 0) return;

  if (s_projDirty) {
    glUseProgram(s_progSolid);
    setOrthoProj(s_uProjSolid, s_virtW, s_virtH);
    glUseProgram(s_progText);
    setOrthoProj(s_uProjText, s_virtW, s_virtH);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, s_texFont);
    glUniform1i(s_uFontTex, 0);
    s_projDirty = false;
  }

  static int s_vboHalf = 0;
  s_vboHalf ^= 1;
  const uintptr_t baseOff = (uintptr_t)s_vboHalf * (uintptr_t)s.maxVerts * sizeof(SceneVertex);
  glBindBuffer(GL_ARRAY_BUFFER, s_vbo);
  glBufferSubData(GL_ARRAY_BUFFER, (GLintptr)baseOff, s.nVerts * sizeof(SceneVertex), s.verts);

  glEnableVertexAttribArray(0);
  glEnableVertexAttribArray(1);
  glEnableVertexAttribArray(2);

  glUseProgram(s_progSolid);
  glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(SceneVertex), (const void*)(baseOff + 0));
  glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(SceneVertex), (const void*)(baseOff + 8));
  glVertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(SceneVertex), (const void*)(baseOff + 16));

  uint32_t textFirstStart = 0;
  uint32_t textTotalVerts = 0;
  bool inTextBatch = false;

  for (uint32_t i = 0; i < s.nPrims; ++i) {
    const ScenePrim& p = s.prims[i];
    if (p.count == 0) continue;

    if (p.kind == PRIM_TEXT_QUADS) {
      if (!inTextBatch) {
        textFirstStart = p.start;
        textTotalVerts = p.count;
        inTextBatch = true;
      } else if (p.start == textFirstStart + textTotalVerts) {
        textTotalVerts += p.count;
      } else {
        // Flush discontinuous text batch if ever interleaved
        glUseProgram(s_progText);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, s_iboQuads);
        uint32_t nQuads = textTotalVerts / 4;
        if (nQuads > MAX_TEXT_QUADS) nQuads = MAX_TEXT_QUADS;
        const uintptr_t byteOffset = baseOff + (uintptr_t)textFirstStart * sizeof(SceneVertex);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(SceneVertex), (const void*)(byteOffset + 0));
        glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(SceneVertex), (const void*)(byteOffset + 8));
        glVertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(SceneVertex), (const void*)(byteOffset + 16));
        glDrawElements(GL_TRIANGLES, (GLsizei)(nQuads * 6), GL_UNSIGNED_SHORT, 0);

        glUseProgram(s_progSolid);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(SceneVertex), (const void*)(baseOff + 0));
        glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(SceneVertex), (const void*)(baseOff + 8));
        glVertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(SceneVertex), (const void*)(baseOff + 16));
        textFirstStart = p.start;
        textTotalVerts = p.count;
      }
    } else {
      if (inTextBatch) {
        glUseProgram(s_progText);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, s_iboQuads);
        uint32_t nQuads = textTotalVerts / 4;
        if (nQuads > MAX_TEXT_QUADS) nQuads = MAX_TEXT_QUADS;
        const uintptr_t byteOffset = baseOff + (uintptr_t)textFirstStart * sizeof(SceneVertex);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(SceneVertex), (const void*)(byteOffset + 0));
        glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(SceneVertex), (const void*)(byteOffset + 8));
        glVertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(SceneVertex), (const void*)(byteOffset + 16));
        glDrawElements(GL_TRIANGLES, (GLsizei)(nQuads * 6), GL_UNSIGNED_SHORT, 0);

        glUseProgram(s_progSolid);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(SceneVertex), (const void*)(baseOff + 0));
        glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(SceneVertex), (const void*)(baseOff + 8));
        glVertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(SceneVertex), (const void*)(baseOff + 16));
        inTextBatch = false;
        textTotalVerts = 0;
      }
      GLenum mode = GL_TRIANGLES;
      if (p.kind == PRIM_TRI_STRIP) mode = GL_TRIANGLE_STRIP;
      else if (p.kind == PRIM_TRI_FAN) mode = GL_TRIANGLE_FAN;
      glDrawArrays(mode, (GLint)p.start, (GLsizei)p.count);
    }
  }

  if (inTextBatch && textTotalVerts > 0) {
    glUseProgram(s_progText);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, s_iboQuads);
    uint32_t nQuads = textTotalVerts / 4;
    if (nQuads > MAX_TEXT_QUADS) nQuads = MAX_TEXT_QUADS;
    const uintptr_t byteOffset = baseOff + (uintptr_t)textFirstStart * sizeof(SceneVertex);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(SceneVertex), (const void*)(byteOffset + 0));
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(SceneVertex), (const void*)(byteOffset + 8));
    glVertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(SceneVertex), (const void*)(byteOffset + 16));
    glDrawElements(GL_TRIANGLES, (GLsizei)(nQuads * 6), GL_UNSIGNED_SHORT, 0);
  }

  vc4TessFlushFront(s_virtW, s_virtH);
}

void vc4EndFrame() {
  double dtWork = nowMonoSec() - s_frameStartT;
  if (dtWork > 0.0005) {
    static float s_rawSmooth = 90.0f;
    float inst = (float)(1.0 / dtWork);
    if (inst > 9999.0f) inst = 9999.0f;
    s_rawSmooth = s_rawSmooth * 0.92f + inst * 0.08f;
    g_vc4RawFps = (int)(s_rawSmooth + 0.5f);
  }
  if (s_dpy != EGL_NO_DISPLAY && s_surf != EGL_NO_SURFACE) {
    eglSwapBuffers(s_dpy, s_surf);
  }
}

void vc4Shutdown() {
  if (s_dpy != EGL_NO_DISPLAY) {
    eglMakeCurrent(s_dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    if (s_ctx != EGL_NO_CONTEXT) eglDestroyContext(s_dpy, s_ctx);
    if (s_surf != EGL_NO_SURFACE) eglDestroySurface(s_dpy, s_surf);
    eglTerminate(s_dpy);
  }
  s_dpy = EGL_NO_DISPLAY;
  s_surf = EGL_NO_SURFACE;
  s_ctx = EGL_NO_CONTEXT;
  s_progSolid = 0;
  s_progText = 0;
  s_projDirty = true;
  s_projDirty = true;
  s_texFont = 0;
  s_vbo = 0;
  s_iboQuads = 0;
}

} // namespace lura
