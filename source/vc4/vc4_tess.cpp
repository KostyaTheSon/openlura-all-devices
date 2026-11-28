#include "vc4_tess.h"
#include "../core/lura_shapes.h"
#include <GLES2/gl2.h>
#include <cmath>
#include <cstring>
#include <vector>
namespace lura {
static GpuRadialCmd s_cmds[32];
static int s_nCmds = 0, s_nQuadCmds = 0, s_partCursor = 0, s_partActiveSlots = 0;
bool g_vc4UseGpuQuad = false;
static bool g_vc4UseGpuParticles = false;
static float s_partTime = 0, s_partMaxEnd = 0, s_pxSx = 1, s_pxSy = 1, s_pxTx = 500, s_pxTy = 320;
struct GpuQuadCmd { float x0, y0, x1, y1, x2, y2, w2, r, g, b, a; };
static GpuQuadCmd s_quadCmds[24];
struct GpuPartVert { float lx, ly, slot; };
static GpuPartVert s_partRing[32 * 318];
static float s_partU0[32 * 4], s_partU1[32 * 4], s_partU2[32 * 4];
static int s_slotShape[32];
static bool s_partUniformsDirty = false;
static int s_cachedVw = -1, s_cachedVh = -1;
static float s_cachedProj[16];
static GLuint s_progRad, s_vboRad, s_progQuad, s_vboQuad, s_progPart, s_vboPart;
static GLsizei s_vertCount, s_quadVertCount;
static GLint s_uProj, s_uXformRad, s_uPos, s_uCol, s_uStT, s_uStA;
static GLint s_uqProj, s_uqXform, s_uqPts, s_uqCol;
static GLint s_upProj, s_upTime, s_upXform, s_upP0, s_upP1, s_upP2;

static const char* kRadVS = "attribute vec4 a_unit; uniform mat4 u_proj; uniform vec4 u_xform, u_pos[4], u_col[4], u_stT[4], u_stA[4]; varying vec4 v_col; void main() { int i = int(a_unit.w + 0.5); vec4 p = u_pos[i]; vec2 c = vec2(u_xform.z + (p.x - 500.0)*u_xform.x, u_xform.w + (p.y - 320.0)*u_xform.y); vec2 rad = p.zw * u_xform.xy; vec4 col = u_col[i], st = u_stT[i], sa = u_stA[i]; float r = a_unit.z; float f1 = clamp((r - st.x) / max(st.y - st.x, 0.001), 0.0, 1.0); float f2 = clamp((r - st.y) / max(st.z - st.y, 0.001), 0.0, 1.0); float a = sa.x + (sa.y - sa.x) * f1 + (sa.z - sa.y) * f2; v_col = vec4(col.rgb, col.a * a); gl_Position = u_proj * vec4(c + a_unit.xy * (rad * r), 0.0, 1.0); }";
static const char* kRadFS = "precision mediump float; varying vec4 v_col; void main() { gl_FragColor = v_col; }";
static const char* kQuadVS = "attribute vec4 a_param; attribute float a_idx; uniform mat4 u_proj; uniform vec4 u_xform, u_qPts[32], u_qCol[16]; varying vec4 v_col; void main() { int i = int(a_idx + 0.5); vec4 q0 = u_qPts[i*2], q1 = u_qPts[i*2+1]; vec2 p0 = vec2(u_xform.z + (q0.x - 500.0)*u_xform.x, u_xform.w + (q0.y - 320.0)*u_xform.y); vec2 p1 = vec2(u_xform.z + (q0.z - 500.0)*u_xform.x, u_xform.w + (q0.w - 320.0)*u_xform.y); vec2 p2 = vec2(u_xform.z + (q1.x - 500.0)*u_xform.x, u_xform.w + (q1.y - 320.0)*u_xform.y); float w2 = q1.z * u_xform.x; float t = a_param.x, u = 1.0 - t; vec2 pos = u*u*p0 + 2.0*u*t*p1 + t*t*p2; vec2 tv = 2.0*u*(p1 - p0) + 2.0*t*(p2 - p1); vec2 dir = tv / max(length(tv), 0.0001); vec2 nrm = vec2(-dir.y, dir.x); vec2 off = (abs(a_param.z) < 0.5) ? nrm*(a_param.y*w2) : (dir*a_param.z*cos(a_param.w) + nrm*sin(a_param.w))*(a_param.y*w2); v_col = u_qCol[i]; gl_Position = u_proj * vec4(pos + off, 0.0, 1.0); }";
static const char* kPartVS = "attribute vec3 a_local; uniform mat4 u_proj; uniform float u_time; uniform vec4 u_xform, u_p0[32], u_p1[32], u_p2[32]; varying vec4 v_col; void main() { int idx = int(a_local.z + 0.5); vec4 p0 = u_p0[idx], p1 = u_p1[idx], p2 = u_p2[idx]; float age = u_time - p2.x, life = max(p2.y, 0.001); if (age < 0.0 || age >= life) { gl_Position = vec4(2.0, 2.0, 0.0, 1.0); v_col = vec4(0.0); return; } bool isSpark = (p2.w < 0.0); float aw = abs(p2.w); bool orbit = (aw >= 1.5); float u = age / life; float fade = (u < 0.2) ? (u / 0.2) : (1.0 - (u - 0.2) / 0.8); float sc = (isSpark ? sin(min(u, 1.0)*3.14159265) : (1.0 - pow(1.0 - min(u*3.5, 1.0), 3.0))) * p2.z; vec2 c = orbit ? vec2(500.0 + cos(p0.x + age*3.2)*250.0, 155.0 + sin(p0.x + age*3.2)*55.0) : vec2(p0.x + p0.z*age + ((p1.y > 0.001) ? (40.0/p1.y)*(1.0 - cos(age*p1.y)) : 0.0), p0.y + p0.w*age + 0.5*p1.x*age*age); float rad = (p1.z + p1.w*age)*0.0174532925, cs = cos(rad), sn = sin(rad); vec2 lp = a_local.xy * sc; vec2 wp = c + vec2(lp.x*cs - lp.y*sn, lp.x*sn + lp.y*cs); vec2 sp = vec2(u_xform.z + (wp.x - 500.0)*u_xform.x, u_xform.w + (wp.y - 320.0)*u_xform.y); v_col = vec4(1.0, 1.0, 1.0, clamp(fade * 1.4, 0.0, 1.0)); gl_Position = u_proj * vec4(sp, 0.0, 1.0); }";

static GLuint buildProg(const char* vsS, const char* fsS, const char* const* a, int n) {
  GLuint vs = glCreateShader(GL_VERTEX_SHADER); glShaderSource(vs, 1, &vsS, 0); glCompileShader(vs);
  GLuint fs = glCreateShader(GL_FRAGMENT_SHADER); glShaderSource(fs, 1, &fsS, 0); glCompileShader(fs);
  GLuint p = glCreateProgram(); glAttachShader(p, vs); glAttachShader(p, fs);
  for (int i = 0; i < n; ++i) glBindAttribLocation(p, i, a[i]);
  glLinkProgram(p); glDeleteShader(vs); glDeleteShader(fs); return p;
}
void vc4TessInitGL() {
  const float PI = 3.14159265f;
  const char* a1[] = {"a_unit"}; s_progRad = buildProg(kRadVS, kRadFS, a1, 1);
  s_uProj = glGetUniformLocation(s_progRad, "u_proj"); s_uXformRad = glGetUniformLocation(s_progRad, "u_xform");
  s_uPos = glGetUniformLocation(s_progRad, "u_pos"); s_uCol = glGetUniformLocation(s_progRad, "u_col");
  s_uStT = glGetUniformLocation(s_progRad, "u_stT"); s_uStA = glGetUniformLocation(s_progRad, "u_stA");
  std::vector<float> v;
  for (int b = 0; b < 4; ++b) {
    auto pt = [&](float r, int seg) { float th = seg / 24.0f * 2 * PI; v.push_back(std::cos(th)); v.push_back(std::sin(th)); v.push_back(r); v.push_back((float)b); };
    { pt(0.0f, 0); pt(0.0f, 0); }
    for (int r = 0; r < 6; ++r) { float r0 = r / 6.0f, r1 = (r + 1) / 6.0f; if (r > 0) pt(r0, 0); for (int seg = 0; seg <= 24; ++seg) { pt(r0, seg); pt(r1, seg); } if (r < 5) pt(r1, 24); }
    { pt(1.0f, 24); pt(1.0f, 24); }
  }
  s_vertCount = (v.size() / 4) / 4;
  glGenBuffers(1, &s_vboRad); glBindBuffer(GL_ARRAY_BUFFER, s_vboRad); glBufferData(GL_ARRAY_BUFFER, v.size() * 4, v.data(), GL_STATIC_DRAW);

  const char* a2[] = {"a_param", "a_idx"}; s_progQuad = buildProg(kQuadVS, kRadFS, a2, 2);
  s_uqProj = glGetUniformLocation(s_progQuad, "u_proj"); s_uqXform = glGetUniformLocation(s_progQuad, "u_xform");
  s_uqPts = glGetUniformLocation(s_progQuad, "u_qPts"); s_uqCol = glGetUniformLocation(s_progQuad, "u_qCol");
  std::vector<float> qv;
  for (int b = 0; b < 16; ++b) {
    auto av = [&](float t, float sd, float cp, float ag) { qv.push_back(t); qv.push_back(sd); qv.push_back(cp); qv.push_back(ag); qv.push_back((float)b); };
    { av(0, 0, -1, 0); av(0, 0, -1, 0); }
    for (int i = 0; i < 6; ++i) { av(0,0,-1,0); av(0,1,-1,-PI*0.5f+PI*i/6); av(0,1,-1,-PI*0.5f+PI*(i+1)/6); } av(0,1,0,0);
    for (int i = 0; i <= 14; ++i) { av(i/14.0f, 1, 0, 0); av(i/14.0f, -1, 0, 0); } av(1,-1,0,0);
    for (int i = 0; i < 6; ++i) { av(1,0,1,0); av(1,1,1,-PI*0.5f+PI*i/6); av(1,1,1,-PI*0.5f+PI*(i+1)/6); }
    { av(1, 0, 1, 0); av(1, 0, 1, 0); }
  }
  s_quadVertCount = (qv.size() / 5) / 16;
  glGenBuffers(1, &s_vboQuad); glBindBuffer(GL_ARRAY_BUFFER, s_vboQuad); glBufferData(GL_ARRAY_BUFFER, qv.size() * 4, qv.data(), GL_STATIC_DRAW);

  const char* a3[] = {"a_local"}; s_progPart = buildProg(kPartVS, kRadFS, a3, 1);
  s_upProj = glGetUniformLocation(s_progPart, "u_proj"); s_upTime = glGetUniformLocation(s_progPart, "u_time"); s_upXform = glGetUniformLocation(s_progPart, "u_xform");
  s_upP0 = glGetUniformLocation(s_progPart, "u_p0"); s_upP1 = glGetUniformLocation(s_progPart, "u_p1"); s_upP2 = glGetUniformLocation(s_progPart, "u_p2");
  std::memset(s_partRing, 0, sizeof(s_partRing));
  std::memset(s_partU0, 0, sizeof(s_partU0));
  std::memset(s_partU1, 0, sizeof(s_partU1));
  std::memset(s_partU2, 0, sizeof(s_partU2));
  for (int sl = 0; sl < 32; ++sl) {
    s_slotShape[sl] = -1;
    s_partU2[sl * 4 + 1] = -1.0f;
    for (int i = 0; i < 318; ++i) s_partRing[sl * 318 + i].slot = (float)sl;
  }
  glGenBuffers(1, &s_vboPart); glBindBuffer(GL_ARRAY_BUFFER, s_vboPart);
  glBufferData(GL_ARRAY_BUFFER, sizeof(s_partRing), s_partRing, GL_DYNAMIC_DRAW);
  s_partUniformsDirty = true;
  g_vc4UseGpuParticles = true;
}

void vc4TessTransform(float sx, float sy, float tx, float ty) { s_pxSx = sx; s_pxSy = sy; s_pxTx = tx; s_pxTy = ty; }
void vc4TessReset() { s_nCmds = 0; s_nQuadCmds = 0; }
void vc4TessSetTime(float t) { s_partTime = t; }

struct CM { float xy[636]; int n; };
static CM s_cm[SH_COUNT];
static bool s_bk = 0;
static void bk() {
  if (s_bk) return;
  s_bk = 1;
  static Scene ts;
  static SceneVertex vb[40318];
  static ScenePrim pb[128];
  ts.verts = vb; ts.maxVerts = 40318; ts.prims = pb; ts.maxPrims = 128;
  for (int h = 0; h < SH_COUNT; ++h) {
    ts.nVerts = 0; ts.nPrims = 0;
    if (h == SH_P_ZZ) {
      Vec2 z1[3] = {{-13,-13},{0,-13},{13,-13}}, z2[3] = {{13,-13},{0,0},{-13,13}}, z3[3] = {{-13,13},{0,13},{13,13}};
      strokePath(ts, z1, 3, false, 6.0f, {255,255,255,255});
      strokePath(ts, z2, 3, false, 6.0f, {255,255,255,255});
      strokePath(ts, z3, 3, false, 6.0f, {255,255,255,255});
      strokePath(ts, z2, 2, false, 6.0f, {255,255,255,255});
      strokePath(ts, z3, 2, false, 6.0f, {255,255,255,255});
    } else if (g_shapes[h].nSubs > 0 && g_shapes[h].subs[0].n > 26 && !g_shapes[h].filled) {
      const SubPath& sp = g_shapes[h].subs[0];
      Vec2 b[32]; int m = 0;
      for (int j = 0; j < sp.n && m < 32; j += 3) b[m++] = {sp.pts[j*2], sp.pts[j*2+1]};
      strokePath(ts, b, m, sp.closed, g_shapes[h].width, {255,255,255,255});
    } else {
      if (g_shapes[h].filled) fillShape(ts, h, matIdentity(), {255,255,255,255}); else if (h == SH_P_ORBIT) { const SubPath& sp = g_shapes[h].subs[0]; Vec2 p[12]; for (int j = 0; j < 12; j++) { int k = j % sp.n; p[j] = {sp.pts[k*2], sp.pts[k*2+1]}; } strokePath(ts, p, 12, false, g_shapes[h].width, {255,255,255,255}); } else strokeShape(ts, h, matIdentity(), {255,255,255,255}, 1.0f);
    }
    int o = 0;
    auto pv = [&](const SceneVertex& v) { if (o < 318) { s_cm[h].xy[o*2] = v.x; s_cm[h].xy[o*2+1] = v.y; o++; } };
    for (uint32_t i = 0; i < ts.nPrims; ++i) {
      auto& r = ts.prims[i];
      if (r.kind == PRIM_TRI_STRIP) {
        for (uint32_t k = 0; k + 2 < r.count; ++k) {
          uint32_t a = r.start + k, b = a + 1, d = a + 2;
          if (k & 1) { pv(vb[b]); pv(vb[a]); pv(vb[d]); } else { pv(vb[a]); pv(vb[b]); pv(vb[d]); }
        }
      } else if (r.kind == PRIM_TRI_FAN) {
        for (uint32_t k = 1; k + 1 < r.count; ++k) { pv(vb[r.start]); pv(vb[r.start+k]); pv(vb[r.start+k+1]); }
      }
    }
    s_cm[h].n = o;
  }
}
void vc4TessSpawnParticle(float x0, float y0, float vx, float vy, float g, float w,
                          float r0, float vr, float bt, float lf, float sc, float a0, bool ob, int kd, int sh) {
  if (!s_bk) bk();
  int sl = (s_partCursor++) % 32;
  int shapeIdx = (sh >= 0 && sh < SH_COUNT) ? sh : 5;
  int b = sl * 4;
  s_partU0[b] = ob ? a0 : x0; s_partU0[b + 1] = y0; s_partU0[b + 2] = vx; s_partU0[b + 3] = vy;
  s_partU1[b] = g; s_partU1[b + 1] = w; s_partU1[b + 2] = r0; s_partU1[b + 3] = vr;
  float alpha = (a0 > 0.05f && !ob) ? a0 : 0.95f;
  float flags = alpha + (ob ? 2.0f : 0.0f);
  if (kd == 0) flags = -flags;
  s_partU2[b] = bt; s_partU2[b + 1] = lf; s_partU2[b + 2] = sc; s_partU2[b + 3] = flags;
  s_partUniformsDirty = true;

  if (s_partActiveSlots < 32) s_partActiveSlots++;
  if (bt + lf > s_partMaxEnd) s_partMaxEnd = bt + lf;

  if (s_slotShape[sl] != shapeIdx) {
    s_slotShape[sl] = shapeIdx;
    const auto& m = s_cm[shapeIdx];
    GpuPartVert* dst = &s_partRing[sl * 318];
    for (int i = 0; i < 318; ++i) {
      int idx = (m.n > 0) ? ((i < m.n ? i : m.n - 1) * 2) : 0;
      dst[i].lx = m.n > 0 ? m.xy[idx] : 0.0f;
      dst[i].ly = m.n > 0 ? m.xy[idx + 1] : 0.0f;
    }
    if (s_vboPart) {
      glBindBuffer(GL_ARRAY_BUFFER, s_vboPart);
      glBufferSubData(GL_ARRAY_BUFFER, sl * 318 * sizeof(GpuPartVert), 318 * sizeof(GpuPartVert), dst);
    }
  }
}

void vc4TessPushQuad(float x0, float y0, float x1, float y1, float x2, float y2, float w, RGBA col) {
  if (!col.a || w <= 0 || s_nQuadCmds >= 24) return;
  GpuQuadCmd& q = s_quadCmds[s_nQuadCmds++];
  q.x0=x0; q.y0=y0; q.x1=x1; q.y1=y1; q.x2=x2; q.y2=y2; q.w2=w*0.5f;
  q.r=col.r/255.0f; q.g=col.g/255.0f; q.b=col.b/255.0f; q.a=col.a/255.0f;
}

static void updateProjCache(int vw, int vh) {
  if (vw != s_cachedVw || vh != s_cachedVh) {
    s_cachedVw = vw; s_cachedVh = vh;
    float tmp[16] = {2.0f/vw,0,0,0, 0,-2.0f/vh,0,0, 0,0,-1,0, -1,1,0,1};
    std::memcpy(s_cachedProj, tmp, sizeof(tmp));
  }
}

void vc4TessFlushBack(int vw, int vh) {
  updateProjCache(vw, vh);
  if (vw != s_cachedVw || vh != s_cachedVh) {
    s_cachedVw = vw; s_cachedVh = vh;
    float tmp[16] = {2.0f/vw,0,0,0, 0,-2.0f/vh,0,0, 0,0,-1,0, -1,1,0,1};
    std::memcpy(s_cachedProj, tmp, sizeof(tmp));
  }
  if (s_nCmds > 0 && s_progRad) {
    int nR = s_nCmds > 4 ? 4 : s_nCmds;
    float rPos[16], rCol[16], rStT[16], rStA[16];
    for (int i = 0; i < nR; ++i) {
      auto& c = s_cmds[i];
      rPos[i*4]=c.cx; rPos[i*4+1]=c.cy; rPos[i*4+2]=c.rx; rPos[i*4+3]=c.ry;
      rCol[i*4]=c.r; rCol[i*4+1]=c.g; rCol[i*4+2]=c.b; rCol[i*4+3]=c.a;
      rStT[i*4]=c.t0; rStT[i*4+1]=c.t1; rStT[i*4+2]=c.t2; rStT[i*4+3]=c.t3;
      rStA[i*4]=c.a0; rStA[i*4+1]=c.a1; rStA[i*4+2]=c.a2; rStA[i*4+3]=c.a3;
    }
    glUseProgram(s_progRad);
    glUniformMatrix4fv(s_uProj, 1, 0, s_cachedProj);
    glUniform4f(s_uXformRad, s_pxSx, s_pxSy, s_pxTx, s_pxTy);
    glUniform4fv(s_uPos, nR, rPos); glUniform4fv(s_uCol, nR, rCol);
    glUniform4fv(s_uStT, nR, rStT); glUniform4fv(s_uStA, nR, rStA);
    glBindBuffer(GL_ARRAY_BUFFER, s_vboRad);
    glDisableVertexAttribArray(1); glDisableVertexAttribArray(2);
    glEnableVertexAttribArray(0); glVertexAttribPointer(0, 4, GL_FLOAT, 0, 16, 0);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, nR * s_vertCount);
  }
}

void vc4TessFlushFront(int vw, int vh) {
  updateProjCache(vw, vh);
  if (s_nQuadCmds > 0 && s_progQuad) {
    int nQ = s_nQuadCmds > 16 ? 16 : s_nQuadCmds;
    float qPts[128], qCol[64];
    for (int i = 0; i < nQ; ++i) {
      auto& q = s_quadCmds[i];
      qPts[i*8]=q.x0; qPts[i*8+1]=q.y0; qPts[i*8+2]=q.x1; qPts[i*8+3]=q.y1;
      qPts[i*8+4]=q.x2; qPts[i*8+5]=q.y2; qPts[i*8+6]=q.w2; qPts[i*8+7]=0.0f;
      qCol[i*4]=q.r; qCol[i*4+1]=q.g; qCol[i*4+2]=q.b; qCol[i*4+3]=q.a;
    }
    glUseProgram(s_progQuad);
    glUniformMatrix4fv(s_uqProj, 1, 0, s_cachedProj);
    glUniform4f(s_uqXform, s_pxSx, s_pxSy, s_pxTx, s_pxTy);
    glUniform4fv(s_uqPts, nQ * 2, qPts); glUniform4fv(s_uqCol, nQ, qCol);
    glBindBuffer(GL_ARRAY_BUFFER, s_vboQuad);
    glDisableVertexAttribArray(2);
    glEnableVertexAttribArray(0); glVertexAttribPointer(0, 4, GL_FLOAT, 0, 20, (void*)0);
    glEnableVertexAttribArray(1); glVertexAttribPointer(1, 1, GL_FLOAT, 0, 20, (void*)16);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, nQ * s_quadVertCount);
    glDisableVertexAttribArray(1);
  }
  if (g_vc4UseGpuParticles && s_progPart && s_partActiveSlots > 0) {
    if (s_partTime > s_partMaxEnd) { s_partActiveSlots = 0; s_partCursor = 0; }
    else {
      glUseProgram(s_progPart);
      glUniformMatrix4fv(s_upProj, 1, 0, s_cachedProj);
      glUniform1f(s_upTime, s_partTime);
      float fSc = (vw / 1000.0f < vh / 640.0f) ? (vw / 1000.0f) : (vh / 640.0f);
      glUniform4f(s_upXform, fSc, fSc, vw * 0.5f, vh * 0.5f);
      if (s_partUniformsDirty) {
        glUniform4fv(s_upP0, 32, s_partU0);
        glUniform4fv(s_upP1, 32, s_partU1);
        glUniform4fv(s_upP2, 32, s_partU2);
        s_partUniformsDirty = false;
      }
      glBindBuffer(GL_ARRAY_BUFFER, s_vboPart);
      glDisableVertexAttribArray(1); glDisableVertexAttribArray(2);
      glEnableVertexAttribArray(0);
      glVertexAttribPointer(0, 3, GL_FLOAT, 0, sizeof(GpuPartVert), (void*)0);
      glDrawArrays(GL_TRIANGLES, 0, s_partActiveSlots * 318);
    }
  }
}

#ifdef OPENLURA_VC4
void radialGradient(Scene&, float cx, float cy, float rx, float ry, RGBA col, const GradStop* st, int nS, float op, int, int) {
  if (op <= 0.004f || rx <= 0 || ry <= 0 || s_nCmds >= 32) return;
  auto& c = s_cmds[s_nCmds++]; c.cx=cx; c.cy=cy; c.rx=rx; c.ry=ry; c.r=col.r/255.0f; c.g=col.g/255.0f; c.b=col.b/255.0f; c.a=(col.a/255.0f)*(op>1?1:op);
  c.t0=nS>0?st[0].t:1; c.a0=nS>0?st[0].a:0; c.t1=nS>1?st[1].t:1; c.a1=nS>1?st[1].a:0; c.t2=nS>2?st[2].t:1; c.a2=nS>2?st[2].a:0; c.t3=nS>3?st[3].t:1; c.a3=nS>3?st[3].a:0;
}
#endif
}
