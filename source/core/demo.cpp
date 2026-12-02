/* demo.cpp — OpenLura VC IV showcase choreography + minimalist touch UI. */
#include "demo.h"
#ifdef OPENLURA_VC4
#include "../vc4/vc4_backend.h"
#endif
#ifdef OPENLURA_WII
#include "../gx/gx_backend.h"
#endif 
#ifdef OPENLURA_VC4
#include "../vc4/vc4_tess.h"
#endif
#include <cmath>
#include <cstring>
#include <cstdio>

extern "C" int g_tizenRawFps;

namespace lura {

static inline float clampf(float v, float a, float b) { return v < a ? a : (v > b ? b : v); }

static const char* const EN_WORDS[EMO_COUNT] = {
  "calm", "warm", "happy", "joy", "playful", "sarcastic", "surprised", "sad",
  "worried", "hurt", "irritated", "angry", "sleepy", "sleeping", "thinking",
  "love", "shy", "excited", "confused", "proud", "scared", "bored", "curious",
  "laugh", "crying", "wink", "dizzy", "focused", "listening", "delighted",
  "relieved", "skeptical", "mischievous", "anticipates", "tender",
  "inquisitive", "daydream", "reconciled", "cozy", "giggle", "pout",
  "determined", "laughcry", "shocked", "dreamy", "sly", "yum", "oops",
  "tired", "party", "fumo", "fearing",
};

static const DemoEvent SCRIPT[] = {
  #ifdef OPENLURA_VC4
  {  0.0f, DemoEvent::CAP,     0, 0, 0, "OPENLURA — VC IV" },
#elif defined(OPENLURA_TIZEN)
  {  0.0f, DemoEvent::CAP,     0, 0, 0, "OPENLURA — TIZEN 5" },
#elif defined(OPENLURA_UEFI)
  {  0.0f, DemoEvent::CAP,     0, 0, 0, "OPENLURA — UEFI GOP" },
#elif defined(OPENLURA_WII)
  {  0.0f, DemoEvent::CAP,     0, 0, 0, "OPENLURA — NINTENDO WII GX" },
#else
  {  0.0f, DemoEvent::CAP,     0, 0, 0, "OPENLURA — DESKTOP GL" },
#endif
  {  0.6f, DemoEvent::SPEAK,   0, 0, 0, "Привет! Я — Лура." },
  {  1.2f, DemoEvent::SET_EMO, EMO_CALM, 0.7f },
  {  4.4f, DemoEvent::SET_EMO, EMO_HAPPY, 0.9f },
  {  6.9f, DemoEvent::GESTURE, CLIP_HOP },
  {  8.8f, DemoEvent::SET_EMO, EMO_JOY, 1.0f },
  { 12.2f, DemoEvent::SET_EMO, EMO_LOVE, 0.9f },
  { 12.6f, DemoEvent::SPEAK,   0, 0, 0, "Ты мне нравишься!" },
  { 15.4f, DemoEvent::SET_EMO, EMO_EXCITED, 1.0f },
  { 18.6f, DemoEvent::SET_EMO, EMO_SURPRISED, 0.9f },
  { 19.2f, DemoEvent::GESTURE, CLIP_WOW },
  { 21.4f, DemoEvent::SET_EMO, EMO_CURIOUS, 0.8f },
  { 24.2f, DemoEvent::SET_EMO, EMO_SAD, 0.85f },
  { 27.2f, DemoEvent::SET_EMO, EMO_CRYING, 0.9f },
  { 30.4f, DemoEvent::SET_EMO, EMO_WORRIED, 0.85f },
  { 33.2f, DemoEvent::SET_EMO, EMO_ANGRY, 0.95f },
  { 36.6f, DemoEvent::SET_EMO, EMO_IRRITATED, 0.8f },
  { 38.0f, DemoEvent::GESTURE, CLIP_SHAKE },
  { 39.6f, DemoEvent::SET_EMO, EMO_SCARED, 0.9f },
  { 42.6f, DemoEvent::SEQ_DIZZY },
  { 47.4f, DemoEvent::SET_EMO, EMO_SLEEPY, 0.85f },
  { 52.6f, DemoEvent::SET_EMO, EMO_SLEEPING, 0.9f },
  { 56.8f, DemoEvent::MODE, MODE_THINK },
  { 57.0f, DemoEvent::SET_EMO, EMO_THINKING, 0.85f },
  { 62.2f, DemoEvent::MODE, MODE_NONE },
  { 62.4f, DemoEvent::SET_EMO, EMO_PARTY, 1.0f },
  { 63.0f, DemoEvent::SPEAK,   0, 0, 0, "Ура! Праздник!" },
  { 65.8f, DemoEvent::SET_EMO, EMO_LAUGH, 1.0f },
  { 69.0f, DemoEvent::SET_EMO, EMO_COZY, 0.9f },
  { 72.2f, DemoEvent::SET_EMO, EMO_YUM, 0.9f },
  { 75.4f, DemoEvent::SET_EMO, EMO_PLAYFUL, 0.85f },
  { 78.2f, DemoEvent::SET_EMO, EMO_SHY, 0.9f },
  { 81.0f, DemoEvent::SET_EMO, EMO_PROUD, 0.85f },
  { 83.8f, DemoEvent::SET_EMO, EMO_DELIGHTED, 0.9f },
  { 86.6f, DemoEvent::SET_EMO, EMO_TENDER, 0.8f },
  { 89.2f, DemoEvent::SET_EMO, EMO_CALM, 0.7f },
  { 89.6f, DemoEvent::SPEAK,   0, 0, 0, "Пока-пока!" },
  { 90.2f, DemoEvent::REACT,   EMO_WINK, 1.6f },
  { 93.0f, DemoEvent::CAP,     0, 0, 0, nullptr },
  { 99.0f, DemoEvent::CAP,     0, 0, 0, "" },
};
static const int SCRIPT_N = (int)(sizeof(SCRIPT) / sizeof(SCRIPT[0]));

static const char* const PHRASES[] = {
  "Привет! Как дела?",
  #ifdef OPENLURA_VC4
  "Я живу на VideoCore IV — рисую себя треугольниками!",
#elif defined(OPENLURA_TIZEN)
  "Я живу на Tizen 5 — рисую себя треугольниками!",
#elif defined(OPENLURA_UEFI)
  "Я живу прямо в UEFI BIOS — без операционной системы!",
#elif defined(OPENLURA_WII)
  "Я живу на Nintendo Wii GX — рисую себя треугольниками!",
#else
  "Я живу на OpenGL — рисую себя треугольниками!",
#endif
  "Смотри, что я умею!",
  "Хи-хи, щекотно!",
  "Спокойной ночи...",
};
static const int PHRASES_N = (int)(sizeof(PHRASES) / sizeof(PHRASES[0]));

const int Demo::carousel[CAROUSEL_COUNT] = {
  0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51
};

static int s_pressedEdge = 0;
static float s_lastTapT = -10.0f;
static float s_fpsSmooth = 60.0f;
static uint32_t s_lastVerts = 0;

void Demo::layout(float& scale, float& ox, float& oy) const {
#ifdef OPENLURA_WII
  scale = fminf((float)screenW / 1000.0f, (float)screenH / 640.0f) * 0.86f;
  ox = ((float)screenW - 1000.0f * scale) * 0.5f;
  oy = ((float)screenH - 640.0f * scale) * 0.5f + 4.0f;
#else
  if (screenW != 1000 || screenH != 640) {
    scale = (float)screenW / 1000.0f;
    ox = 0.0f;
    oy = ((float)screenH - 640.0f * scale) * 0.5f;
  } else {
    scale = fminf((float)screenW / 1000.0f, (float)screenH / 640.0f);
    #ifndef OPENLURA_VC4
  scale *= 0.68f;
  if (scale > 1.15f) scale = 1.15f;
#endif
  ox = ((float)screenW - 1000.0f * scale) * 0.5f;
    oy = ((float)screenH - 640.0f * scale) * 0.5f;
  }
#endif
}

void Demo::toViewBox(float sx, float sy, float& vx, float& vy) const {
  float scale, ox, oy;
  layout(scale, ox, oy);
  vx = (sx * screenW - ox) / scale;
  vy = (sy * screenH - oy) / scale;
}

void Demo::init(uint64_t seed, int w, int h) {
  screenW = w; screenH = h;
  face.init(seed);
  face.idleOn = false; face.particlesOn = true;
  t = 0; attract = true; scriptIdx = 0; idleInput = 0; quit = false;
  #ifdef OPENLURA_VC4
  capBig = "OPENLURA — VC IV"; capSmall = "VideoCore IV HW"; capAge = 0;
#elif defined(OPENLURA_TIZEN)
  capBig = "OPENLURA — TIZEN 5"; capSmall = "Samsung Tizen TV · WebGL"; capAge = 0;
#elif defined(OPENLURA_UEFI)
  capBig = "OPENLURA — UEFI GOP"; capSmall = "Bare-Metal EFI_GRAPHICS_OUTPUT · x86_64"; capAge = 0;
#else
  capBig = "OPENLURA — DESKTOP GL"; capSmall = "OpenGL · GLFW · 4x MSAA"; capAge = 0;
#endif
  ptr = {}; carouselIdx = 0; phraseIdx = 0; s_pressedEdge = 0;
}

static void setCaption(Demo& d, const char* big, const char* small) {
  d.capBig = big ? big : ""; d.capSmall = small ? small : ""; d.capAge = 0;
}

void Demo::update(float dt, const InputState& in) {
  t += dt; capAge += dt;
  static float s_fpsAccT = 0.0f;
  static int s_fpsAccFrames = 0;
  s_fpsAccT += dt;
  s_fpsAccFrames++;
  if (s_fpsAccT >= 0.12f) {
    s_fpsSmooth = (float)s_fpsAccFrames / s_fpsAccT;
    s_fpsAccT = 0.0f;
    s_fpsAccFrames = 0;
  }

  InputState act = in;
  bool passToFace = true;
  if (in.ptrValid) {
    float vx, vy; toViewBox(in.ptrX, in.ptrY, vx, vy);
    if (in.aPressed && (in.ptrX < 0.16f || in.ptrX > 0.84f)) {
      passToFace = false;
      if (attract) attract = false;
      if (in.ptrX < 0.16f) { s_pressedEdge = -1; act.left = true; }
      else { s_pressedEdge = 1; act.right = true; }
    } else if (s_pressedEdge != 0) {
      passToFace = false;
      if (in.aReleased || !in.a) s_pressedEdge = 0;
    }
  } else s_pressedEdge = 0;

  bool userActed = (act.aPressed && passToFace) || act.left || act.right || act.up || act.down ||
                   act.one || act.two || act.minus || act.shake;
  if (userActed) idleInput = 0; else idleInput += dt;
  if (act.home || act.plus) { quit = true; return; }

  if (act.minus) {
    attract = !attract;
    if (attract) { t = 0; scriptIdx = 0; face.poke(); setCaption(*this, "AUTO DEMO", "VideoCore IV"); }
    else { int emo = carousel[carouselIdx]; face.setEmotion(emo, 0.85f); setCaption(*this, g_emotions[emo].word, EN_WORDS[emo]); }
  }
  if (!attract && idleInput > 25.0f) { attract = true; t = 0; scriptIdx = 0; }

  if (attract) {
    while (scriptIdx < SCRIPT_N && t >= SCRIPT[scriptIdx].t) {
      const DemoEvent& e = SCRIPT[scriptIdx++];
      switch (e.type) {
        case DemoEvent::SET_EMO: face.setEmotion(e.a, e.f1 > 0 ? e.f1 : 0.85f); setCaption(*this, g_emotions[e.a].word, EN_WORDS[e.a]); break;
        case DemoEvent::REACT:   face.react(e.a, e.f1 * 1000.0f); setCaption(*this, g_emotions[e.a].word, EN_WORDS[e.a]); break;
        case DemoEvent::GESTURE: face.gesture(e.a); break;
        case DemoEvent::SPEAK:   face.speak(e.s); break;
        case DemoEvent::LOOK:    face.lookAt(e.f1, e.f2, 1.2f); break;
        case DemoEvent::MODE:    face.setMode(e.a); break;
        case DemoEvent::SEQ_DIZZY: face.shaken(); setCaption(*this, g_emotions[EMO_DIZZY].word, "dizzy → oops"); break;
        case DemoEvent::TAP:     face.tap(500 + e.f1, 330 + e.f2); break;
        case DemoEvent::CAP:     if (e.s == nullptr) setCaption(*this, "\x01", nullptr); else setCaption(*this, e.s, ""); break;
      }
    }
    if (scriptIdx >= SCRIPT_N) { t = 0; scriptIdx = 0; }
  } else {
    if (act.left || act.right) {
      carouselIdx = (carouselIdx + (act.right ? 1 : CAROUSEL_COUNT - 1)) % CAROUSEL_COUNT;
      int emo = carousel[carouselIdx];
      face.setEmotion(emo, 0.85f);
      setCaption(*this, g_emotions[emo].word, EN_WORDS[emo]);
    }
    if (act.up) face.gesture(CLIP_HOP);
    if (act.down) face.gesture(CLIP_YAWN);
    if (act.one) { face.speak(PHRASES[phraseIdx]); phraseIdx = (phraseIdx + 1) % PHRASES_N; }
    if (act.two) {
      static const int funs[6] = {EMO_SURPRISED, EMO_GIGGLE, EMO_WINK, EMO_SHOCKED, EMO_LAUGH, EMO_LOVE};
      int emo = funs[(int)(face.rng.f() * 6) % 6];
      face.react(emo, 1800); setCaption(*this, g_emotions[emo].word, EN_WORDS[emo]);
    }
  }

  if (act.shake) { face.shaken(); setCaption(*this, g_emotions[EMO_DIZZY].word, "dizzy → oops"); }

  if (in.ptrValid && passToFace) {
    face.lookAt((in.ptrX - 0.5f) * 2.4f, (in.ptrY - 0.5f) * 2.4f, 0.30f);
    float vx, vy; toViewBox(in.ptrX, in.ptrY, vx, vy);
    if (in.aPressed) {
      ptr.down = true; ptr.downT = t; ptr.moved = false;
      ptr.startX = vx; ptr.startY = vy; ptr.lastX = vx; ptr.lastY = vy;
      ptr.path = 0; ptr.turns = 0; ptr.lastDx = 0;
      ptr.petting = false; ptr.stroking = false; ptr.petHoldT = t + 0.52f; ptr.strokeResetT = -1;
      face.poke();
    }
    if (ptr.down && in.ptrValid) {
      float dx = vx - ptr.lastX, dy = vy - ptr.lastY;
      ptr.path += sqrtf(dx * dx + dy * dy);
      if (fabsf(dx) > 3 && ptr.lastDx != 0 && (dx > 0) != (ptr.lastDx > 0)) ptr.turns++;
      if (fabsf(dx) > 3) ptr.lastDx = dx;
      ptr.lastX = vx; ptr.lastY = vy;
      if (fabsf(vx - ptr.startX) + fabsf(vy - ptr.startY) > 12) ptr.moved = true;
      if (!ptr.moved && ptr.petHoldT > 0 && t >= ptr.petHoldT) {
        ptr.petHoldT = -1; ptr.petting = true;
        face.react(EMO_COZY, 6000, 1.0f); face.target[P_HEARTS] = 0.6f; face.touchMood = EMO_COZY;
      }
      bool moving = fabsf(dx) > 2 || fabsf(dy) > 2;
      if (moving && ptr.turns >= 2 && ptr.turns < 6 && t - ptr.downT > 0.25f) {
        if (!ptr.stroking) {
          ptr.stroking = true; ptr.moved = true; ptr.petting = false; ptr.petHoldT = -1;
          face.react(EMO_COZY, 3000, 1.0f); face.touchMood = EMO_COZY;
        } else if (face.emotion == EMO_COZY) face.reactTimer = 3.0f;
        face.target[P_HEARTS] = 0.7f; ptr.strokeResetT = t + 0.7f;
      }
      if (ptr.turns >= 6 && ptr.path > 260 && t - ptr.downT < 1.4f && !ptr.petting && face.emotion != EMO_GIGGLE) {
        ptr.stroking = false; face.target[P_HEARTS] = 0; face.touchMood = -1;
        face.react(EMO_GIGGLE, 1800); ptr.turns = 0; ptr.path = 0;
      }
      float down = vy - ptr.startY, side = fabsf(vx - ptr.startX);
      if (down > 12 && down > side * 1.2f) { face.pull.target = clampf(down / 170.0f, 0, 1); ptr.moved = true; }
    }
    if (ptr.strokeResetT > 0 && t >= ptr.strokeResetT) {
      ptr.strokeResetT = -1; ptr.stroking = false; face.target[P_HEARTS] = 0;
      if (face.emotion == EMO_COZY) { face.touchMood = -1; face.react(EMO_HAPPY, 1400); }
    }
    if (in.aReleased && ptr.down) {
      ptr.down = false; float dtHold = t - ptr.downT;
      if (face.pull.target > 0.05f) {
        face.pull.v -= face.pull.target * 14.0f;
        float down = ptr.lastY - ptr.startY; face.pull.target = 0;
        if (down > 120) { ChainItem seq[2] = {{EMO_SURPRISED, 0.5f}, {EMO_GIGGLE, 1.2f}}; face.reactSeq(seq, 2); }
      }
      if (ptr.petting) { ptr.petting = false; face.touchMood = -1; face.reactTimer = 0.01f; face.react(EMO_HAPPY, 1400); }
      else if (ptr.stroking) { ptr.stroking = false; face.target[P_HEARTS] = 0; face.touchMood = -1; if (face.emotion == EMO_COZY) face.react(EMO_HAPPY, 1400); }
      else if (!ptr.petting && !ptr.stroking && dtHold < 0.38f && fabsf(vx - ptr.startX) > 110.0f && fabsf(vx - ptr.startX) > fabsf(vy - ptr.startY) * 1.8f) {
        if (attract) attract = false;
        carouselIdx = (carouselIdx + ((vx - ptr.startX) > 0.0f ? CAROUSEL_COUNT - 1 : 1)) % CAROUSEL_COUNT;
        int emo = carousel[carouselIdx]; face.setEmotion(emo, 0.85f); setCaption(*this, g_emotions[emo].word, EN_WORDS[emo]);
      } else if (dtHold < 0.42f && !ptr.moved) {
        if (t - s_lastTapT < 0.32f) {
          s_lastTapT = -10.0f; attract = !attract;
          if (attract) { t = 0; scriptIdx = 0; face.poke(); setCaption(*this, "AUTO DEMO", "VideoCore IV"); }
          else { int emo = carousel[carouselIdx]; face.setEmotion(emo, 0.85f); setCaption(*this, g_emotions[emo].word, EN_WORDS[emo]); }
        } else { s_lastTapT = t; face.tap(vx, vy); setCaption(*this, g_emotions[face.emotion].word, EN_WORDS[face.emotion]); }
      }
    }
    if (!in.ptrValid && ptr.down) ptr.down = false;
  }
  face.step(dt);
}

void Demo::render(Scene& s) {
#ifdef OPENLURA_VC4
  vc4TessReset();
#endif
  face.render(s);

  float fScale, fOx, fOy;
  layout(fScale, fOx, fOy);
  if (screenW != 1000 || screenH != 640) {
    // Transform face vertices from 1000x640 into centered portrait screenW x screenH
    for (uint32_t i = 0; i < s.nVerts; ++i) {
      s.verts[i].x = fOx + s.verts[i].x * fScale;
      s.verts[i].y = fOy + s.verts[i].y * fScale;
    }
#ifdef OPENLURA_VC4
    vc4TessTransform(fScale, fScale, (float)screenW * 0.5f, (float)screenH * 0.5f);
#endif
  }

#if defined(OPENLURA_NDS)
  s_lastVerts = s.nVerts;
  return;
#endif

  const Font& big = demoFontBig();
  const Font& small = demoFontSmall();
  float cx = (float)screenW * 0.5f;
  float cy = (float)screenH * 0.5f;
  bool portrait = (screenH > screenW);

  char hudL[64], hudR[64];
#ifdef OPENLURA_VC4
  if (g_vc4RawFps > 0)
    snprintf(hudL, sizeof(hudL), "VC IV · %d FPS (Uncapped FPS: %d)", (int)(s_fpsSmooth + 0.5f), g_vc4RawFps);
  else
    snprintf(hudL, sizeof(hudL), "VC IV · %d FPS", (int)(s_fpsSmooth + 0.5f));
#elif defined(OPENLURA_TIZEN)
  if (g_tizenRawFps > 0)
    snprintf(hudL, sizeof(hudL), "Tizen 5 · %d FPS (Uncapped FPS: %d)", (int)(s_fpsSmooth + 0.5f), g_tizenRawFps);
  else
    snprintf(hudL, sizeof(hudL), "Tizen 5 · %d FPS", (int)(s_fpsSmooth + 0.5f));
#elif defined(OPENLURA_UEFI)
  snprintf(hudL, sizeof(hudL), "UEFI GOP · %d FPS", (int)(s_fpsSmooth + 0.5f));
#elif defined(OPENLURA_WII)
  if (g_wiiRawFps > 0)
    snprintf(hudL, sizeof(hudL), "Wii GX · %d FPS (Uncapped FPS: %d)", (int)(s_fpsSmooth + 0.5f), g_wiiRawFps);
  else
    snprintf(hudL, sizeof(hudL), "Wii GX · %d FPS", (int)(s_fpsSmooth + 0.5f));
#else
  snprintf(hudL, sizeof(hudL), "OpenLura · %d FPS", (int)(s_fpsSmooth + 0.5f));
#endif
  RGBA hudCol = {195, 210, 250, 240};
  #ifdef OPENLURA_WII
  float hudSc = 0.86f;
#else
  float hudSc = portrait ? 1.08f : 1.15f;
#endif
  drawText(s, small, hudL, 18.0f, 28.0f, hudSc, hudCol, false);

  if (attract) snprintf(hudR, sizeof(hudR), "AUTO · %uV", (unsigned)s_lastVerts);
  else snprintf(hudR, sizeof(hudR), "%d/%d · %uV", carouselIdx + 1, CAROUSEL_COUNT, (unsigned)s_lastVerts);
  drawText(s, small, hudR, (float)screenW - 18.0f - small.textWidth(hudR, hudSc), 28.0f, hudSc, hudCol, false);

  #ifdef OPENLURA_WII
  float titleY = 66.0f;
  float subY   = 102.0f;
#else
  float titleY = portrait ? (cy - 255.0f) : 74.0f;
  float subY   = portrait ? (cy - 212.0f) : 118.0f;
#endif
  float maxW   = (float)screenW - 48.0f;

  if (capBig && capBig[0] == 1) {
    RGBA c1 = {245, 247, 252, 235}, c2 = {150, 165, 210, 210};
#ifdef OPENLURA_VC4
    drawText(s, big, "VideoCore IV Touch", cx, titleY, portrait ? 0.80f : 1.0f, c1);
    drawText(s, small, "tap — boop · double-tap — mode", cx, subY, portrait ? 0.78f : 0.9f, c2);
    drawText(s, small, "swipe < > — emotions · shake — dizzy", cx, subY + 26.0f, portrait ? 0.78f : 0.9f, c2);
#elif defined(OPENLURA_UEFI)
    drawText(s, big, "OpenLura Bare-Metal UEFI", cx, titleY, 0.95f, c1);
    drawText(s, small, "arrows — emotions/gestures · space — auto/manual", cx, subY, 0.92f, c2);
    drawText(s, small, "1 — speak · 2 — react · 3 — dizzy · Esc — exit to BIOS", cx, subY + 26.0f, 0.92f, c2);
#elif defined(OPENLURA_TIZEN)
    drawText(s, big, "OpenLura - Tizen 5", cx, titleY, 0.95f, c1);
    drawText(s, small, "left/right — emotions · OK — auto/manual", cx, subY, 0.92f, c2);
    drawText(s, small, "up/down — hop/yawn · play/blue — speak · red — dizzy", cx, subY + 26.0f, 0.92f, c2);
#elif defined(OPENLURA_WII)
    drawText(s, big, "OpenLura Nintendo Wii GX", cx, titleY, 0.86f, c1);
    drawText(s, small, "point IR — gaze/pet · A — boop · - — mode", cx, subY, 0.78f, c2);
    drawText(s, small, "D-Pad — emotions · shake — dizzy · Power — off", cx, subY + 22.0f, 0.78f, c2);
#else
    drawText(s, big, "OpenLura Desktop GL", cx, titleY, 0.95f, c1);
    drawText(s, small, "click — boop · double-click — mode · drag — pet", cx, subY, 0.92f, c2);
    drawText(s, small, "arrows — emotions · space — auto · shake — dizzy", cx, subY + 26.0f, 0.92f, c2);
#endif
  } else if (capBig && capBig[0]) {
    float a = capAge < 0.25f ? capAge / 0.25f : 1.0f;
    float bw = big.textWidth(capBig, 1.0f);
    #ifdef OPENLURA_WII
    float bSc = (bw > maxW && bw > 1.0f) ? (maxW / bw) : 0.86f;
#else
    float bSc = (bw > maxW && bw > 1.0f) ? (maxW / bw) : (portrait ? 0.92f : 1.1f);
#endif
    drawText(s, big, capBig, cx, titleY, bSc, withAlpha((RGBA){245, 247, 252, 255}, a));
    if (capSmall && capSmall[0]) {
      float sw = small.textWidth(capSmall, 1.0f);
      #ifdef OPENLURA_WII
      float sSc = (sw > maxW && sw > 1.0f) ? (maxW / sw) : 0.86f;
#else
      float sSc = (sw > maxW && sw > 1.0f) ? (maxW / sw) : (portrait ? 1.05f : 1.10f);
#endif
      drawText(s, small, capSmall, cx, subY, sSc, withAlpha((RGBA){139, 160, 235, 255}, a * 0.9f));
    }
  }

  RGBA hintL = (s_pressedEdge < 0) ? (RGBA){255, 255, 255, 235} : (RGBA){165, 185, 240, 115};
  RGBA hintR = (s_pressedEdge > 0) ? (RGBA){255, 255, 255, 235} : (RGBA){165, 185, 240, 115};
#ifdef OPENLURA_VC4
  drawText(s, big, "<", 26.0f, cy + 12.0f, portrait ? 0.85f : 1.05f, hintL, true);
  drawText(s, big, ">", (float)screenW - 26.0f, cy + 12.0f, portrait ? 0.85f : 1.05f, hintR, true);
#else
#ifdef OPENLURA_WII
  drawText(s, big, "<", 42.0f, cy + 10.0f, 0.82f, hintL, true);
  drawText(s, big, ">", (float)screenW - 42.0f, cy + 10.0f, 0.82f, hintR, true);
#else
  drawText(s, big, "<", 54.0f, cy + 12.0f, 1.05f, hintL, true);
  drawText(s, big, ">", (float)screenW - 54.0f, cy + 12.0f, 1.05f, hintR, true);
#endif
#ifdef OPENLURA_UEFI
  drawText(s, small, "Arrows Emotion/Gesture  ·  Space Auto/Manual  ·  1 Speak  ·  2 React  ·  3 Dizzy  ·  Esc Exit",
           cx, (float)screenH - 22.0f, 0.92f, (RGBA){150, 168, 215, 165}, true);
#elif defined(OPENLURA_TIZEN)
  drawText(s, small, "Left/Right Emotion  ·  OK Auto/Manual  ·  Up/Down Hop/Yawn  ·  Play/Blue Speak  ·  Red Dizzy",
           cx, (float)screenH - 22.0f, 0.92f, (RGBA){150, 168, 215, 165}, true);
#elif defined(OPENLURA_WII)
  drawText(s, small, "D-Pad Emotion  ·  - Auto/Manual  ·  1 Speak  ·  2 React  ·  Shake Dizzy  ·  A Pet",
           cx, (float)screenH - 18.0f, 0.74f, (RGBA){150, 168, 215, 165}, true);
#else
  drawText(s, small, "<- / -> Emotion  ·  Space Auto/Manual  ·  1 Speak  ·  2 React  ·  S / Shake Dizzy  ·  Drag Pet",
           cx, (float)screenH - 22.0f, 0.92f, (RGBA){150, 168, 215, 165}, true);
#endif
#endif
  s_lastVerts = s.nVerts;
}

} // namespace lura
