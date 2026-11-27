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
struct GpuPartVert { float lx, ly, x0, y0, vx, vy, g, wave, rot0, vr, birth, life, s, a0, orbit, isSpark; };
static GpuPartVert s_partRing[32 * 318];
static GLuint s_progRad, s_vboRad, s_progQuad, s_vboQuad, s_progPart, s_vboPart;
static GLsizei s_vertCount, s_quadVertCount;
static GLint s_uProj, s_uPos, s_uCol, s_uStT, s_uStA;
static GLint s_uqProj, s_uqPts, s_uqCol, s_upProj, s_upTime, s_upXform;
static const char* kRadVS = "attribute vec4 a_unit; uniform mat4 u_proj; uniform vec4 u_pos[4], u_col[4], u_stT[4], u_stA[4]; varying vec4 v_col; void main() { int i = int(a_unit.w + 0.5); vec4 p = u_pos[i]; vec4 c = u_col[i]; vec4 st = u_stT[i]; vec4 sa = u_stA[i]; float r = a_unit.z; float f1 = clamp((r - st.x) / max(st.y - st.x, 0.001), 0.0, 1.0); float f2 = clamp((r - st.y) / max(st.z - st.y, 0.001), 0.0, 1.0); float a = sa.x + (sa.y - sa.x) * f1 + (sa.z - sa.y) * f2; v_col = vec4(c.rgb, c.a * a); gl_Position = u_proj * vec4(p.xy + a_unit.xy * (p.zw * r), 0.0, 1.0); }";
static const char* kRadFS = "precision mediump float; varying vec4 v_col; void main() { gl_FragColor = v_col; }";
static const char* kQuadVS = "attribute vec4 a_param; attribute float a_idx; uniform mat4 u_proj; uniform vec4 u_qPts[32], u_qCol[16]; varying vec4 v_col; void main() { int i = int(a_idx + 0.5); vec4 q0 = u_qPts[i*2]; vec4 q1 = u_qPts[i*2+1]; vec2 p0 = q0.xy, p1 = q0.zw, p2 = q1.xy; float w2 = q1.z; float t = a_param.x, u = 1.0 - t; vec2 pos = u*u*p0 + 2.0*u*t*p1 + t*t*p2; vec2 tv = 2.0*u*(p1 - p0) + 2.0*t*(p2 - p1); vec2 dir = tv / max(length(tv), 0.0001); vec2 nrm = vec2(-dir.y, dir.x); vec2 off = (abs(a_param.z) < 0.5) ? nrm*(a_param.y*w2) : (dir*a_param.z*cos(a_param.w) + nrm*sin(a_param.w))*(a_param.y*w2); v_col = u_qCol[i]; gl_Position = u_proj * vec4(pos + off, 0.0, 1.0); }";
static const char* kPartVS = "attribute vec2 a_local; attribute vec4 a_p0, a_p1, a_p2; attribute vec2 a_p3; uniform mat4 u_proj; uniform float u_time; uniform vec4 u_xform; varying vec4 v_col; void main() { float age = u_time - a_p2.x, life = max(a_p2.y, 0.001); if (age < 0.0 || age >= life) { gl_Position = vec4(2.0, 2.0, 0.0, 1.0); v_col = vec4(0.0); return; } float u = age / life; float fade = (u < 0.2) ? (u / 0.2) : (1.0 - (u - 0.2) / 0.8); float sc = ((a_p3.y > 0.5) ? sin(min(u, 1.0)*3.14159265) : (1.0 - pow(1.0 - min(u*3.5, 1.0), 3.0))) * a_p2.z * ((a_p3.x > 0.5) ? 1.0 : 1.0); vec2 c = (a_p3.x > 0.5) ? vec2(500.0 + cos(a_p0.x + age*3.2)*250.0, 155.0 + sin(a_p0.x + age*3.2)*55.0) : vec2(a_p0.x + a_p0.z*age + ((a_p1.y > 0.001) ? (40.0/a_p1.y)*(1.0 - cos(age*a_p1.y)) : 0.0), a_p0.y + a_p0.w*age + 0.5*a_p1.x*age*age); float rad = (a_p1.z + a_p1.w*age)*0.0174532925, cs = cos(rad), sn = sin(rad); vec2 lp = a_local*sc; vec2 wp = c + vec2(lp.x*cs - lp.y*sn, lp.x*sn + lp.y*cs); vec2 sp = vec2(u_xform.z + (wp.x - 500.0)*u_xform.x, u_xform.w + (wp.y - 320.0)*u_xform.y); v_col = vec4(1.0, 1.0, 1.0, clamp(fade * 1.4, 0.0, 1.0)); gl_Position = u_proj * vec4(sp, 0.0, 1.0); }";
static GLuint buildProg(const char* vsS, const char* fsS, const char* const* a, int n) { GLuint vs = glCreateShader(GL_VERTEX_SHADER); glShaderSource(vs, 1, &vsS, 0); glCompileShader(vs); GLuint fs = glCreateShader(GL_FRAGMENT_SHADER); glShaderSource(fs, 1, &fsS, 0); glCompileShader(fs); GLuint p = glCreateProgram(); glAttachShader(p, vs); glAttachShader(p, fs); for (int i = 0; i < n; ++i) glBindAttribLocation(p, i, a[i]); glLinkProgram(p); glDeleteShader(vs); glDeleteShader(fs); return p; }
void vc4TessInitGL() {
  const float PI = 3.14159265f; const char* a1[] = {"a_unit"}; s_progRad = buildProg(kRadVS, kRadFS, a1, 1);
  s_uProj = glGetUniformLocation(s_progRad, "u_proj"); s_uPos = glGetUniformLocation(s_progRad, "u_pos"); s_uCol = glGetUniformLocation(s_progRad, "u_col"); s_uStT = glGetUniformLocation(s_progRad, "u_stT"); s_uStA = glGetUniformLocation(s_progRad, "u_stA");
  std::vector<float> v;
  for (int b = 0; b < 4; ++b) {
    auto pt = [&](float r, int seg) { float th = seg / 24.0f * 2 * PI; v.push_back(std::cos(th)); v.push_back(std::sin(th)); v.push_back(r); v.push_back((float)b); };
    { pt(0.0f, 0); pt(0.0f, 0); }
    for (int r = 0; r < 6; ++r) { float r0 = r / 6.0f, r1 = (r + 1) / 6.0f; if (r > 0) pt(r0, 0); for (int seg = 0; seg <= 24; ++seg) { pt(r0, seg); pt(r1, seg); } if (r < 5) pt(r1, 24); }
    { pt(1.0f, 24); pt(1.0f, 24); }
  }
  s_vertCount = (v.size() / 4) / 4; glGenBuffers(1, &s_vboRad); glBindBuffer(GL_ARRAY_BUFFER, s_vboRad); glBufferData(GL_ARRAY_BUFFER, v.size() * 4, v.data(), GL_STATIC_DRAW);
  const char* a2[] = {"a_param", "a_idx"}; s_progQuad = buildProg(kQuadVS, kRadFS, a2, 2);
  s_uqProj = glGetUniformLocation(s_progQuad, "u_proj"); s_uqPts = glGetUniformLocation(s_progQuad, "u_qPts"); s_uqCol = glGetUniformLocation(s_progQuad, "u_qCol");
  std::vector<float> qv;
  for (int b = 0; b < 16; ++b) {
    auto av = [&](float t, float sd, float cp, float ag) { qv.push_back(t); qv.push_back(sd); qv.push_back(cp); qv.push_back(ag); qv.push_back((float)b); };
    { av(0, 0, -1, 0); av(0, 0, -1, 0); }
    for (int i = 0; i < 6; ++i) { av(0,0,-1,0); av(0,1,-1,-PI*0.5f+PI*i/6); av(0,1,-1,-PI*0.5f+PI*(i+1)/6); } av(0,1,0,0);
    for (int i = 0; i <= 14; ++i) { av(i/14.0f, 1, 0, 0); av(i/14.0f, -1, 0, 0); } av(1,-1,0,0);
    for (int i = 0; i < 6; ++i) { av(1,0,1,0); av(1,1,1,-PI*0.5f+PI*i/6); av(1,1,1,-PI*0.5f+PI*(i+1)/6); }
    { av(1, 0, 1, 0); av(1, 0, 1, 0); }
  }
  s_quadVertCount = (qv.size() / 5) / 16; glGenBuffers(1, &s_vboQuad); glBindBuffer(GL_ARRAY_BUFFER, s_vboQuad); glBufferData(GL_ARRAY_BUFFER, qv.size() * 4, qv.data(), GL_STATIC_DRAW);
  const char* a3[] = {"a_local", "a_p0", "a_p1", "a_p2", "a_p3"}; s_progPart = buildProg(kPartVS, kRadFS, a3, 5);
  s_upProj = glGetUniformLocation(s_progPart, "u_proj"); s_upTime = glGetUniformLocation(s_progPart, "u_time"); s_upXform = glGetUniformLocation(s_progPart, "u_xform");
  std::memset(s_partRing, 0, sizeof(s_partRing)); for (int i = 0; i < 32*318; ++i) s_partRing[i].life = -1;
  glGenBuffers(1, &s_vboPart); glBindBuffer(GL_ARRAY_BUFFER, s_vboPart); glBufferData(GL_ARRAY_BUFFER, sizeof(s_partRing), s_partRing, GL_DYNAMIC_DRAW); g_vc4UseGpuParticles = true;
}
void vc4TessTransform(float sx, float sy, float tx, float ty) {
  s_pxSx = sx; s_pxSy = sy; s_pxTx = tx; s_pxTy = ty;
  for (int i = 0; i < s_nCmds; ++i) { s_cmds[i].cx = tx + (s_cmds[i].cx - 500)*sx; s_cmds[i].cy = ty + (s_cmds[i].cy - 320)*sy; s_cmds[i].rx *= sx; s_cmds[i].ry *= sy; }
  for (int i = 0; i < s_nQuadCmds; ++i) { s_quadCmds[i].x0 = tx + (s_quadCmds[i].x0 - 500)*sx; s_quadCmds[i].y0 = ty + (s_quadCmds[i].y0 - 320)*sy; s_quadCmds[i].x1 = tx + (s_quadCmds[i].x1 - 500)*sx; s_quadCmds[i].y1 = ty + (s_quadCmds[i].y1 - 320)*sy; s_quadCmds[i].x2 = tx + (s_quadCmds[i].x2 - 500)*sx; s_quadCmds[i].y2 = ty + (s_quadCmds[i].y2 - 320)*sy; s_quadCmds[i].w2 *= sx; }
}
void vc4TessReset() { s_nCmds = 0; s_nQuadCmds = 0; }
void vc4TessSetTime(float t) { s_partTime = t; }
struct CM{float xy[636];int n;};static CM s_cm[SH_COUNT];static bool s_bk=0;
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
void vc4TessSpawnParticle(float x0,float y0,float vx,float vy,float g,float w,
float r0,float vr,float bt,float lf,float sc,float a0,bool ob,int kd,int sh){
if(!s_bk)bk();int sl=(s_partCursor++)%32;auto& m=s_cm[(sh>=0&&sh<SH_COUNT)?sh:5];
for(int i=0;i<318;++i){auto& v=s_partRing[sl*318+i];
int idx=(m.n>0)?((i<m.n?i:m.n-1)*2):0;v.lx=m.n>0?m.xy[idx]:0;v.ly=m.n>0?m.xy[idx+1]:0;v.x0=ob?a0:x0;v.y0=y0;
v.vx=vx;v.vy=vy;v.g=g;v.wave=w;v.rot0=r0;v.vr=vr;v.birth=bt;v.life=lf;v.s=sc;
v.a0=(a0>0.05f&&!ob)?a0:0.95f;v.orbit=ob?1:0;v.isSpark=(kd==0)?1:0;}
if(s_partActiveSlots<32)s_partActiveSlots++;if(bt+lf>s_partMaxEnd)s_partMaxEnd=bt+lf;
if(s_vboPart){glBindBuffer(GL_ARRAY_BUFFER,s_vboPart);
glBufferSubData(GL_ARRAY_BUFFER,sl*318*64,318*64,&s_partRing[sl*318]);}}
void vc4TessPushQuad(float x0, float y0, float x1, float y1, float x2, float y2, float w, RGBA col) {
  if (!col.a || w <= 0 || s_nQuadCmds >= 24) return;
  GpuQuadCmd& q = s_quadCmds[s_nQuadCmds++]; q.x0=x0; q.y0=y0; q.x1=x1; q.y1=y1; q.x2=x2; q.y2=y2; q.w2=w*0.5f; q.r=col.r/255.0f; q.g=col.g/255.0f; q.b=col.b/255.0f; q.a=col.a/255.0f;
}
void vc4TessFlush(int vw, int vh) {
  float m[16] = {2.0f/vw,0,0,0, 0,-2.0f/vh,0,0, 0,0,-1,0, -1,1,0,1};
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
    glUseProgram(s_progRad); glUniformMatrix4fv(s_uProj, 1, 0, m);
    glUniform4fv(s_uPos, nR, rPos); glUniform4fv(s_uCol, nR, rCol);
    glUniform4fv(s_uStT, nR, rStT); glUniform4fv(s_uStA, nR, rStA);
    glBindBuffer(GL_ARRAY_BUFFER, s_vboRad);
    glDisableVertexAttribArray(1); glDisableVertexAttribArray(2);
    glEnableVertexAttribArray(0); glVertexAttribPointer(0, 4, GL_FLOAT, 0, 16, 0);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, nR * s_vertCount);
  }
  if (s_nQuadCmds > 0 && s_progQuad) {
    int nQ = s_nQuadCmds > 16 ? 16 : s_nQuadCmds;
    float qPts[128], qCol[64];
    for (int i = 0; i < nQ; ++i) {
      auto& q = s_quadCmds[i];
      qPts[i*8]=q.x0; qPts[i*8+1]=q.y0; qPts[i*8+2]=q.x1; qPts[i*8+3]=q.y1;
      qPts[i*8+4]=q.x2; qPts[i*8+5]=q.y2; qPts[i*8+6]=q.w2; qPts[i*8+7]=0.0f;
      qCol[i*4]=q.r; qCol[i*4+1]=q.g; qCol[i*4+2]=q.b; qCol[i*4+3]=q.a;
    }
    glUseProgram(s_progQuad); glUniformMatrix4fv(s_uqProj, 1, 0, m);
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
      glUseProgram(s_progPart); glUniformMatrix4fv(s_upProj, 1, 0, m); glUniform1f(s_upTime, s_partTime); float fSc = (vw / 1000.0f < vh / 640.0f) ? (vw / 1000.0f) : (vh / 640.0f); glUniform4f(s_upXform, fSc, fSc, vw * 0.5f, vh * 0.5f); glBindBuffer(GL_ARRAY_BUFFER, s_vboPart);
      for (int i = 0; i < 5; ++i) glEnableVertexAttribArray(i);
      glVertexAttribPointer(0, 2, GL_FLOAT, 0, 64, (void*)0); glVertexAttribPointer(1, 4, GL_FLOAT, 0, 64, (void*)8); glVertexAttribPointer(2, 4, GL_FLOAT, 0, 64, (void*)24); glVertexAttribPointer(3, 4, GL_FLOAT, 0, 64, (void*)40); glVertexAttribPointer(4, 2, GL_FLOAT, 0, 64, (void*)56);
      glDrawArrays(GL_TRIANGLES, 0, s_partActiveSlots * 318); glDisableVertexAttribArray(3); glDisableVertexAttribArray(4);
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
