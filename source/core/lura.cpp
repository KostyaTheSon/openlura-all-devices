#ifdef OPENLURA_VC4
#include "../vc4/vc4_tess.h"
#endif
/* lura.cpp — OpenLura face engine v4, C++ port of ref/face.js.
 * Everything behavioral lives here; geometry emission is in lura_render.cpp.
 * Port notes: JS `this.x[key]` -> x[P_KEY]; Math.random() -> rng (seedable,
 * deterministic for showcase recording); REDUCED is always false on Wii.
 */
#include "lura.h"
#ifdef OPENLURA_WII
extern "C" void gxTevStepParticles(void* particles, int count, float dt);
#endif

#include <cmath>
#include <cstring>
#include <cstdio>

#include "tess.h"
#if defined(OPENLURA_NDS)
#define sinf ndsFastSin
#define cosf ndsFastCos
#define sqrtf ndsFastSqrt
#define atan2f ndsFastAtan2
#define expf ndsFastExp
#endif

namespace lura {

// ---------------------------------------------------------------- utilities
static inline float clampf(float v, float a, float b) { return v < a ? a : (v > b ? b : v); }
static inline float lerpf(float a, float b, float t) { return a + (b - a) * t; }
static inline float smoothf(float t) { return t * t * (3 - 2 * t); }

float noise1(float t, float seed) {
  return sinf(t * 1.7f + seed) * 0.5f + sinf(t * 3.1f + seed * 2.3f) * 0.3f +
         sinf(t * 5.9f + seed * 4.1f) * 0.2f;
}

float birthCurve(float life) {
  if (life < 0.12f) return lerpf(0, 1.2f, smoothf(life / 0.12f));
  if (life < 0.25f) return lerpf(1.2f, 1.0f, (life - 0.12f) / 0.13f);
  return 1.0f - (life > 0.75f ? (life - 0.75f) : 0.0f) * 1.6f;
}

int emotionByName(const char* name) {
  for (int i = 0; i < EMO_COUNT; i++)
    if (strcmp(g_emotions[i].name, name) == 0) return i;
  return EMO_CALM;
}

const int g_partKindOrder[PK_KIND_COUNT] = {
  PK_SPARKLE, PK_HEARTS, PK_ZZ, PK_TEARS, PK_NOTES, PK_ORBIT,
  PK_TILDE, PK_SPLASH, PK_FLAME, PK_DREAM, PK_CONFETTI, PK_STEAM,
};

// ---------------------------------------------------------------- init
void Face::init(uint64_t seed) {
  rng = Rng(seed);
  memset(this->x, 0, sizeof(x)); // then copy P0
  for (int i = 0; i < P_COUNT; i++) { x[i] = g_P0[i]; target[i] = g_P0[i]; v[i] = 0; off[i] = 0; }
  emotion = EMO_CALM; base = EMO_CALM; baseIntensity = 0.6f;
  reactTimer = 0; chainN = 0; touchMood = -1;
  time = rng.range(0, 100);
  gaze = {}; gazeMode = GAZE_IDLE;
  blinkEyes[0] = {-1, 0, 1}; blinkEyes[1] = {-1, 0, 1};
  blinkNext = rng.range(1.2f, 3.5f); blinkLast = -10; blinkQueueN = 0;
  blinkRate = 1; blinkSpeed = 1;
  squash = {}; pull = {}; flap = {};
  lastHy = 0; spinPhase = 0;
  physK = 1; physZ = 0; physTk = 1; physTz = 0; dayK = 1;
  nClips = 0; pending = {}; lastApply = -10; freezeUntil = 0; motifAt = 1e30f;
  mode = MODE_NONE; lastMode = MODE_NONE;
  modeAmt = 0; modeV = 0; modeTime = 0; thinkDots = 0;
  talk = 0; speechN = 0; speechT = 0;
  vis = {};
  tapCount = 0; tapReset = 0; eyeTaps[0] = eyeTaps[1] = -10; pulledFx = false;
  idle = 0; nextExplore = 180; idleMood = -1; waiting = false; glanceAt = 0;
  nParticles = 0; memset(spawnAcc, 0, sizeof(spawnAcc));
}

// ---------------------------------------------------------------- emotions
void Face::setEmotion(int emo, float intensity, bool kick) {
  if (emo < 0 || emo >= EMO_COUNT) emo = EMO_CALM;
  base = emo;
  baseIntensity = intensity;
  if (reactTimer <= 0 && idleMood < 0)
    applyEmotion(touchMood >= 0 ? touchMood : emo, intensity, kick);
}

void Face::react(int emo, float ms, float intensity) {
  if (emo < 0 || emo >= EMO_COUNT) return;
  chainN = 0;
  reactTimer = ms / 1000.0f;
  applyEmotion(emo, intensity, true);
}

void Face::reactSeq(const ChainItem* items, int n) {
  int first = -1;
  for (int i = 0; i < n; i++)
    if (items[i].emo >= 0 && items[i].emo < EMO_COUNT) { first = i; break; }
  if (first < 0) return;
  react(items[first].emo, items[first].secs * 1000.0f);
  chainN = 0;
  for (int i = first + 1; i < n && chainN < 8; i++)
    if (items[i].emo >= 0 && items[i].emo < EMO_COUNT) chain[chainN++] = items[i];
}

void Face::applyEmotion(int emo, float intensity, bool kick) {
  const EmoDef& e = g_emotions[emo];
  const IntroDef* intro = e.intro >= 0 ? &g_intros[e.intro] : nullptr;
  float now = time;
  if (kick && intro && intro->lead > 0 && emo != emotion && now - lastApply > 0.3f) {
    // anticipation: brief counter-move clip, emotion lands after `lead`
    play(&intro->clip, 1.0f);
    pending = {true, emo, intensity, now + intro->lead, intro->after};
    lastApply = now;
    return;
  }
  lastApply = now;
  commit(emo, intensity, kick);
  if (kick && intro && intro->after >= 0) play(&g_clips[intro->after], 1.0f);
}

void Face::commit(int emo, float intensity, bool kick) {
  const EmoDef& e = g_emotions[emo];
  float k = 0.6f + 0.55f * clampf(intensity, 0, 1);
  for (int i = 0; i < P_COUNT; i++) {
    float goal = e.p[i];
    target[i] = (i == P_BOUNCEHZ || i == P_MFREQ) ? goal : g_P0[i] + (goal - g_P0[i]) * k;
  }
  pending.active = false;
  emotion = emo;
  gazeMode = (Gaze)e.gaze;
  blinkRate = e.blink;
  blinkSpeed = e.blinkSpeed;
  physTk = e.physK; physTz = e.physZ;
  gaze.next = 0;
  motifAt = e.hasMotif ? time + rng.range(e.motifLo, e.motifHi) * 0.6f : 1e30f;
  if (e.freeze > 0) freezeUntil = time + e.freeze;
  if (!kick) return;
  // overshoot: velocity kick so the pose sails past and springs back
  float over = e.overshoot;
  for (int i = 0; i < P_COUNT; i++) {
    if (!g_physical[i]) continue;
    float sk = g_springK[i];
    v[i] += (target[i] - x[i]) * sqrtf(sk) * over;
  }
  squash.v += 3.6f * e.kick;
  if (e.flutter && blinkQueueN + 3 <= 8) {
    blinkQueue[blinkQueueN++] = time + 0.40f;
    blinkQueue[blinkQueueN++] = time + 0.56f;
    blinkQueue[blinkQueueN++] = time + 0.70f;
  }
}

void Face::play(const ClipDef* clip, float gain) {
  if (!clip || clip->nFrames == 0) return;
  if (nClips >= MAX_ACTIVE_CLIPS) {
    memmove(&clips[0], &clips[1], sizeof(ActiveClip) * (nClips - 1));
    nClips--;
  }
  ActiveClip& a = clips[nClips++];
  a.clip = clip; a.t = 0; a.duration = clip->duration; a.gain = gain; a.firedMask = 0;
}

void Face::gesture(int clipId) {
  if (clipId == CLIP_STEAM) { spawnBurst(PK_STEAM, 2); return; }
  if (clipId >= 0 && clipId < CLIP_COUNT) play(&g_clips[clipId], 1.0f);
}

void Face::poke() {
  nextExplore = 180;
  int wasIdle = idleMood;
  idle = 0;
  if (wasIdle < 0) return;
  idleMood = -1;
  target[P_NOTES] = 0;
  reactTimer = 0;
  if (wasIdle == EMO_SLEEPY) {
    ChainItem seq[1] = {{EMO_SURPRISED, 0.65f}};
    reactSeq(seq, 1);
  } else {
    applyEmotion(touchMood >= 0 ? touchMood : base, baseIntensity, true);
  }
}

void Face::setMode(int m) {
  if (m == mode) return;
  mode = m;
  modeTime = 0;
  gaze.next = 0;
  gaze.follow = 0;
  poke();
}

void Face::setDayHour(int hour) {
  dayK = (hour >= 23 || hour < 6) ? 0.8f : hour < 10 ? 0.88f : hour >= 20 ? 0.94f : 1.0f;
}

// ---------------------------------------------------------------- clips
void Face::clipEvent(int ev) {
  switch (ev) {
    case EV_BLINK: startBlink(BLINK_NORMAL); break;
    case EV_STRETCH: squash.v += 4.5f; break;
    case EV_LAND: squash.v -= 5.5f; break;
    case EV_PEEK: lookAt(0, 0, 0.55f); break;
  }
}

void Face::updateClips(float dt) {
  for (int i = 0; i < P_COUNT; i++) off[i] = 0;
  for (int c = 0; c < nClips; c++) {
    ActiveClip& item = clips[c];
    item.t += dt;
    const ClipDef* cl = item.clip;
    for (int e = 0; e < cl->nEvents; e++) {
      if (item.t >= cl->events[e].t && !(item.firedMask & (1u << e))) {
        item.firedMask |= 1u << e;
        clipEvent(cl->events[e].ev);
      }
    }
    int nf = cl->nFrames;
    int i = 0;
    while (i < nf - 2 && item.t > cl->frames[i + 1].t) i++;
    const ClipFrame& A = cl->frames[i];
    const ClipFrame& B = cl->frames[i + 1 < nf ? i + 1 : nf - 1];
    float f = B.t > A.t ? smoothf(clampf((item.t - A.t) / (B.t - A.t), 0, 1)) : 1.0f;
    for (int k = 0; k < P_COUNT; k++)
      off[k] += lerpf(A.vals[k], B.vals[k], f) * item.gain;
  }
  int w = 0;
  for (int c = 0; c < nClips; c++)
    if (clips[c].t < clips[c].duration) clips[w++] = clips[c];
  nClips = w;
}

void Face::updateMotif() {
  if (time < motifAt) return;
  const EmoDef& e = g_emotions[emotion];
  if (!e.hasMotif) { motifAt = 1e30f; return; }
  motifAt = time + rng.range(e.motifLo, e.motifHi);
  gesture(e.motifClip);
}

// ---------------------------------------------------------------- idle
void Face::updateIdle(float dt) {
  if (!idleOn) return;
  idle += dt;
  if (waiting && time > glanceAt && idle > 6) {
    glanceAt = time + rng.range(6, 10);
    lookAt(0, 0.9f, 1.1f);
  }
  if (reactTimer > 0 || mode != MODE_NONE) return;
  if (touchMood >= 0) return;
  if (idle > nextExplore && idle < 480) {
    nextExplore = idle + rng.range(25, 50);
    lookAt(rng.range(-1, 1), rng.range(-0.7f, 1), 3);
    static const int explore[3] = {EMO_INQUISITIVE, EMO_DAYDREAM, EMO_MISCHIEVOUS};
    react(explore[(int)(rng.f() * 3) % 3], 2800);
  }
  if (idle > 600 && idleMood != EMO_SLEEPY) {
    idleMood = EMO_SLEEPY;
    target[P_NOTES] = 0;
    applyEmotion(EMO_SLEEPY, 0.8f, true);
  } else if (idle > 120 && idleMood < 0) {
    idleMood = EMO_BORED;
    applyEmotion(EMO_BORED, 0.7f, true);
  }
  if (idleMood == EMO_BORED)
    target[P_NOTES] = sinf(time * 0.35f) > 0.75f ? 0.6f : 0.0f; // sometimes hums
}

// ---------------------------------------------------------------- speech
uint32_t utf8Decode(const char*& p) {
  uint8_t c = (uint8_t)*p;
  if (c < 0x80) { p++; return c; }
  if ((c & 0xE0) == 0xC0) { uint32_t v = (c & 0x1F) << 6; p++; v |= ((uint8_t)*p) & 0x3F; p++; return v; }
  if ((c & 0xF0) == 0xE0) {
    uint32_t v = (c & 0x0F) << 12; p++;
    v |= (((uint8_t)*p) & 0x3F) << 6; p++;
    v |= ((uint8_t)*p) & 0x3F; p++;
    return v;
  }
  if ((c & 0xF8) == 0xF0) {
    uint32_t v = (c & 0x07) << 18; p++;
    v |= (((uint8_t)*p) & 0x3F) << 12; p++;
    v |= (((uint8_t)*p) & 0x3F) << 6; p++;
    v |= ((uint8_t)*p) & 0x3F; p++;
    return v;
  }
  p++;
  return 0xFFFD;
}

static uint32_t toLowerCp(uint32_t cp) {
  if (cp >= 0x410 && cp <= 0x42F) return cp + 0x20;      // А-Я -> а-я
  if (cp == 0x401) return 0x451;                         // Ё -> ё
  if (cp >= 'A' && cp <= 'Z') return cp + 0x20;
  return cp;
}

static int lookupVis(const CpVis* table, int n, uint32_t cp) {
  for (int i = 0; i < n; i++) if (table[i].cp == (int)cp) return table[i].vis;
  return -1;
}

// text -> viseme queue (port of syllables())
int luraSyllables(const char* text, float rate, Syllable* out, int maxOut);

static int consViseme(uint32_t cp) { return lookupVis(g_cons, (int)(sizeof(g_cons) / sizeof(g_cons[0])), cp); }

int luraSyllables(const char* text, float rate, Syllable* out, int maxOut) {
  rate = clampf(rate, 0.25f, 4.0f);
  int n = 0;
  auto push = [&](int shape, float ms) { if (n < maxOut) out[n++] = {shape, ms}; };

  // expandDigits + toLowerCase happen inline while decoding
  const char* p = text;
  while (*p && n < maxOut - 4) {
    uint32_t cp = toLowerCp(utf8Decode(p));
    // digit -> " word " (expandDigits): a rest on BOTH sides of the word
    if (cp >= '0' && cp <= '9') {
      push(VIS_REST, 40.0f / rate);
      n += luraSyllables(g_digitWords[cp - '0'], rate, out + n, maxOut - n);
      push(VIS_REST, 40.0f / rate);
      continue;
    }
    int vv = lookupVis(g_vowels, (int)(sizeof(g_vowels) / sizeof(g_vowels[0])), cp);
    if (vv >= 0) { push(vv, 130.0f / rate); continue; }
    int cv = consViseme(cp);
    if (cv >= 0) {
      // one lip gesture per consonant cluster — «стр» is one movement
      int cluster[8], cn = 0;
      cluster[cn++] = cv;
      const char* q = p;
      while (*q && cn < 8) {
        uint32_t c2 = toLowerCp(utf8Decode(q));
        int v2 = consViseme(c2);
        if (v2 < 0) break;
        cluster[cn++] = v2;
        p = q;
      }
      int chosen = -1;
      for (int pri : g_consPriority) {
        for (int i = 0; i < cn; i++) if (cluster[i] == pri) { chosen = pri; break; }
        if (chosen >= 0) break;
      }
      if (chosen >= 0) push(chosen, (45.0f + (cn > 1 ? (cn - 1) * 18.0f : 0.0f)) / rate);
      continue;
    }
    if (cp == ' ' || cp == '\t') { push(VIS_REST, 40.0f / rate); continue; }
    if (cp == ',' || cp == 0x2014 /*—*/ || cp == '-' || cp == ':' || cp == ';') { push(VIS_REST, 130.0f / rate); continue; }
    if (cp == '.' || cp == '!' || cp == '?' || cp == 0x2026 /*…*/ || cp == '\n') { push(VIS_REST, 250.0f / rate); continue; }
    if (cp == 0x44C /*ь*/ || cp == 0x44A /*ъ*/) continue;
    // other characters: skipped
  }
  // merge consecutive rests
  int w = 0;
  for (int i = 0; i < n; i++) {
    if (w > 0 && out[w - 1].shape == VIS_REST && out[i].shape == VIS_REST) out[w - 1].ms += out[i].ms;
    else out[w++] = out[i];
  }
  return w;
}

void Face::speak(const char* utf8, float rate) {
  speechN = 0; speechT = 0;
  if (!utf8 || !*utf8) return;
  Syllable tmp[MAX_SPEECH];
  int n = luraSyllables(utf8, rate, tmp, MAX_SPEECH);
  if (n == 0) {
    float len = (float)strlen(utf8);
    talk = clampf(0.4f + len * 0.03f, 0.4f, 1.6f);
    return;
  }
  float total = 0;
  for (int i = 0; i < n; i++) total += tmp[i].ms;
  if (total > 4500.0f) {
    float k = 4500.0f / total;
    for (int i = 0; i < n; i++) tmp[i].ms = tmp[i].ms * k > 28.0f ? tmp[i].ms * k : 28.0f;
  }
  speechN = n < MAX_SPEECH ? n : MAX_SPEECH;
  memcpy(speech, tmp, sizeof(Syllable) * speechN);
  poke();
}

void Face::updateSpeech(float dt) {
  float gOpen = 0, gWide = 1, gRound = 0;  // VISEME.rest
  if (speechN > 0) {
    speechT += dt * 1000.0f;
    while (speechN > 0 && speechT >= speech[0].ms) {
      speechT -= speech[0].ms;
      memmove(&speech[0], &speech[1], sizeof(Syllable) * (speechN - 1));
      speechN--;
    }
    if (speechN > 0) {
      const VisemeDef& d = g_visemes[speech[0].shape];
      gOpen = d.open; gWide = d.wide; gRound = d.round;
    }
  } else {
    speechT = 0;
    if (talk > 0) {
      float s = sinf(time * 15.5f) * 0.65f + sinf(time * 6.1f + 1.3f) * 0.35f;
      if (s < 0) s = 0;
      gOpen = s * 0.8f; gWide = 1; gRound = 0;
    }
  }
  const float k = 900.0f, c = 2 * 0.7f * sqrtf(k);
  vis.vo += (k * (gOpen - vis.open) - c * vis.vo) * dt;  vis.open += vis.vo * dt;
  vis.vw += (k * (gWide - vis.wide) - c * vis.vw) * dt;  vis.wide += vis.vw * dt;
  vis.vr += (k * (gRound - vis.round) - c * vis.vr) * dt; vis.round += vis.vr * dt;
}

// ---------------------------------------------------------------- gaze
void Face::gazeTo(float nx, float ny) {
  nx = clampf(nx, -1, 1); ny = clampf(ny, -1, 1);
  float dx = nx - gaze.tx, dy = ny - gaze.ty;
  float dist = sqrtf(dx * dx + dy * dy);
  if (dist > 0.05f) {
    float side = rng.f() < 0.5f ? -1.0f : 1.0f;
    gaze.ax = -dy * 0.09f * side;   // glance travels along an arc
    gaze.ay = dx * 0.09f * side;
  }
  if (dist > 0.6f && rng.f() < 0.4f && time - blinkLast > 0.6f) startBlink(BLINK_NORMAL);
  gaze.tx = nx; gaze.ty = ny;
}

void Face::lookAt(float nx, float ny, float hold) {
  gazeTo(nx, ny);
  gaze.follow = hold;
}

void Face::updateGaze(float dt) {
  float t = time;
  if (gaze.follow > 0) {
    gaze.follow -= dt;
  } else if (mode == MODE_LISTEN) {
    gaze.tx += (0 - gaze.tx) * (dt * 0.6f < 1 ? dt * 0.6f : 1);
    gaze.ty = 0.92f;
  } else if (mode == MODE_THINK && t >= gaze.next) {
    gazeTo(gaze.tx > 0 ? rng.range(-0.65f, -0.4f) : rng.range(0.4f, 0.65f), rng.range(-0.85f, -0.6f));
    gaze.next = t + rng.range(1.1f, 2.2f);
  } else if (t >= gaze.next) {
    static const float fixedTab[GAZE_COUNT][2] = {
      /* filled below via switch */ {0, 0},
    };
    (void)fixedTab;
    float fx, fy; bool fixed = true;
    switch (gazeMode) {
      case GAZE_CENTER:    fx = 0;      fy = 0;     break;
      case GAZE_DOWN:      fx = 0.05f;  fy = 0.85f; break;
      case GAZE_DOWNSIDE:  fx = 0.6f;   fy = 0.75f; break;
      case GAZE_UP:        fx = -0.6f;  fy = -0.8f; break;
      case GAZE_SIDE:      fx = 0.75f;  fy = 0.05f; break;
      case GAZE_SIDEDOWN:  fx = -0.7f;  fy = 0.45f; break;
      case GAZE_ROLL:      fx = 0.55f;  fy = -0.85f;break;
      case GAZE_SIDEGLANCE:fx = -0.8f;  fy = 0.12f; break;
      case GAZE_DREAMUP:   fx = 0.1f;   fy = -0.75f;break;
      default: fixed = false; fx = fy = 0; break;
    }
    if (fixed) {
      gazeTo(fx + rng.range(-0.08f, 0.08f), fy + rng.range(-0.06f, 0.06f));
      gaze.next = t + rng.range(0.9f, 2.4f);
    } else if (gazeMode == GAZE_DARTING) {
      gazeTo(rng.range(-0.85f, 0.85f), rng.range(-0.5f, 0.5f));
      gaze.next = t + rng.range(0.25f, 0.7f);
    } else if (gazeMode == GAZE_SLIDE) {
      gaze.flip = 1 - gaze.flip;
      gazeTo(gaze.flip ? rng.range(0.6f, 0.8f) : rng.range(-0.1f, 0.1f), rng.range(-0.05f, 0.1f));
      gaze.next = t + rng.range(1.2f, 2.0f);
    } else { // idle
      gazeTo(rng.f() < 0.35f ? 0 : rng.range(-0.45f, 0.45f),
             rng.f() < 0.35f ? 0 : rng.range(-0.3f, 0.3f));
      gaze.next = t + rng.range(0.9f, 3.4f);
    }
  }
  // saccade: fast with a tiny overshoot; the arc decays toward the end
  const float k = 520.0f, c = 2 * 0.72f * sqrtf(k);
  gaze.vx += (k * (gaze.tx - gaze.x) - c * gaze.vx) * dt;
  gaze.vy += (k * (gaze.ty - gaze.y) - c * gaze.vy) * dt;
  gaze.x += gaze.vx * dt;
  gaze.y += gaze.vy * dt;
  float decay = expf(-dt / 0.09f);
  gaze.ax *= decay; gaze.ay *= decay;
}

// ---------------------------------------------------------------- blink
void Face::startBlink(int kind) {
  if (blinkEyes[0].t != -1 || blinkEyes[1].t != -1) return;
  blinkLast = time;
  float speed = kind == BLINK_SLOW ? 0.45f : blinkSpeed;
  float hold = kind == BLINK_SLOW ? 0.12f : 0.0f;
  blinkEyes[0] = {0, hold, speed};
  blinkEyes[1] = {kind == BLINK_ASYM ? -0.03f : 0.0f, hold, speed};
  if (kind == BLINK_DOUBLE && blinkQueueN < 8) blinkQueue[blinkQueueN++] = time + 0.3f;
}

void Face::blinkEye(int side, float hold) {
  blinkEyes[side] = {0, hold, 1.2f};
}

void Face::updateBlink(float dt) {
  for (int i = 0; i < 2; i++) {
    Eye& e = blinkEyes[i];
    if (e.t == -1) continue;
    e.t += dt;
    float total = (0.07f + 0.14f) / e.speed + 0.04f + e.hold;
    if (e.t > total) e.t = -1;
  }
  if (blinkQueueN > 0 && time >= blinkQueue[0]) {
    memmove(&blinkQueue[0], &blinkQueue[1], sizeof(float) * (blinkQueueN - 1));
    blinkQueueN--;
    startBlink(BLINK_NORMAL);
  }
  if (blinkEyes[0].t != -1 || blinkEyes[1].t != -1) return;
  blinkNext -= dt;
  if (blinkNext <= 0) {
    if (blinkRate > 0) {
      float roll = rng.f();
      startBlink(blinkSpeed < 0.7f ? BLINK_SLOW
                 : roll < 0.14f ? BLINK_DOUBLE
                 : roll < 0.24f ? BLINK_ASYM
                 : BLINK_NORMAL);
    }
    blinkNext = blinkRate > 0 ? rng.range(2.2f, 5.6f) / blinkRate : 1e9f;
  }
}

float Face::blinkAmount(int side) const {
  const Eye& e = blinkEyes[side];
  if (e.t < 0) return 0;
  float close = 0.07f / e.speed;
  float hold = 0.04f + e.hold;
  float open = 0.14f / e.speed;
  if (e.t < close) { float q = e.t / close; return q * q; }
  if (e.t < close + hold) return 1;
  float q = clampf((e.t - close - hold) / open, 0, 1);
  return (1 - q) * (1 - q) - 0.12f * sinf(PI * q) * q;
}

// ---------------------------------------------------------------- interaction
void Face::tap(float px, float py) {
  bool onEye = false; (void)onEye;
  tapCount++;
  tapReset = 3.5f;
  if (tapCount >= 20) {
    tapCount = 0;
    react(EMO_ANGRY, 2500);
    return;
  }
  for (int side = 0; side < 2; side++) {
    float dx = px - g_eye[side].x, dy = py - g_eye[side].y;
    if (dx * dx + dy * dy < 130.0f * 130.0f) {
      if (time - eyeTaps[side] < 1.5f) {
        eyeTaps[side] = -10;
        react(EMO_POUT, 1500);
      } else {
        eyeTaps[side] = time;
        blinkEye(side, 0.22f);
        play(&g_clips[CLIP_OUCH], 1.0f);
      }
      return;
    }
  }
  boop(px, py);
}

void Face::boop(float px, float /*py*/) {
  int n = tapCount;
  int pick;
  if (touchMood >= 0) pick = EMO_ANGRY;
  else if (n >= 16) pick = EMO_IRRITATED;
  else if (n >= 10) pick = EMO_POUT;
  else if (n >= 6)  pick = EMO_GIGGLE;
  else if (n >= 3)  pick = EMO_PLAYFUL;
  else if (n == 2)  pick = EMO_WINK;
  else {
    static const int firsts[4] = {EMO_SURPRISED, EMO_SHY, EMO_PLAYFUL, EMO_CURIOUS};
    pick = firsts[(int)(rng.f() * 4) % 4];
  }
  react(pick, 1600);
  squash.v -= 4.5f;
  v[P_HX] += (px - g_faceC.x) * -0.5f;  // head recoils from the finger
}

void Face::shaken() {
  poke();
  ChainItem seq[2] = {{EMO_DIZZY, 2.2f}, {EMO_OOPS, 1.3f}};
  reactSeq(seq, 2);
}

// ---------------------------------------------------------------- particles
void Face::spawnBurst(int kind, int count) {
  #ifdef OPENLURA_VC4
  vc4TessSetTime(time);
#endif
  for (int i = 0; i < count; i++) {
    Particle np = makeParticle(kind);
#ifdef OPENLURA_VC4
    vc4TessSpawnParticle(np.x, np.y, np.vx, np.vy, np.g, np.wave,
                         np.rot, np.vr, time, np.life, np.s,
                         np.orbit ? np.a : np.a0, np.orbit, np.kind, np.shape);
#else
    if (nParticles < MAX_PARTICLES) particles[nParticles++] = np;
#endif
  }
}

Particle Face::makeParticle(int kind) {
  Particle p;
  p.kind = kind;
  const float Cx = g_faceC.x, Cy = g_faceC.y;
  switch (kind) {
    case PK_SPARKLE: {
      float a = rng.range(0, TAU);
      p.x = Cx + cosf(a) * rng.range(330, 450);
      p.y = Cy + sinf(a) * rng.range(190, 270);
      p.s = rng.range(0.5f, 1.1f); p.vr = rng.range(-90, 90);
      p.life = rng.range(0.7f, 1.2f);
      p.shape = SH_P_SPARKLE;
      break;
    }
    case PK_HEARTS:
      p.x = Cx + rng.range(-420, 420); p.y = Cy + rng.range(120, 230);
      p.vy = rng.range(-110, -70); p.vx = rng.range(-12, 12);
      p.s = rng.range(0.8f, 1.35f); p.vr = rng.range(-20, 20);
      p.life = rng.range(1.6f, 2.4f); p.a0 = 0.9f; p.wave = 3;
      p.shape = SH_P_HEART;
      break;
    case PK_ZZ:
      p.x = Cx + 150 + rng.range(-15, 20); p.y = Cy - 120 + rng.range(-10, 10);
      p.vx = rng.range(22, 38); p.vy = rng.range(-65, -45);
      p.s = rng.range(1.2f, 1.8f); p.vr = rng.range(-10, 10);
      p.life = rng.range(2.6f, 3.2f); p.a0 = 0.92f;
      p.shape = SH_P_ZZ;
      break;
    case PK_NOTES:
      p.x = Cx + rng.range(-60, 60) + (rng.f() < 0.5f ? -340 : 340);
      p.y = Cy - 60 + rng.range(-20, 20);
      p.vx = rng.range(-20, 20); p.vy = rng.range(-80, -55);
      p.s = rng.range(1.1f, 1.5f); p.vr = rng.range(-30, 30);
      p.life = rng.range(1.6f, 2.2f); p.wave = 4;
      p.shape = SH_P_NOTE;
      break;
    case PK_STEAM: {
      float s = rng.f() < 0.5f ? -1 : 1;
      p.x = Cx + s * 235; p.y = Cy - 40 + rng.range(-20, 20);
      p.vx = s * rng.range(60, 100); p.vy = rng.range(-50, -20);
      p.s = rng.range(1.9f, 2.5f);
      p.life = rng.range(1.25f, 1.65f); p.a0 = 1.0f;
      p.shape = SH_P_STEAM;
      break;
    }
    case PK_ORBIT:
      p.orbit = true; p.a = rng.range(0, TAU);
      p.s = rng.range(0.6f, 0.9f); p.vr = 120;
      p.life = rng.range(1.2f, 1.8f);
      p.shape = SH_P_ORBIT;
      break;
    case PK_TILDE:
      p.x = Cx + rng.range(-200, 200); p.y = Cy - 210 + rng.range(-10, 10);
      p.vy = rng.range(-40, -25);
      p.s = rng.range(1.0f, 1.5f);
      p.life = rng.range(1.6f, 2.2f); p.wave = 2.5f;
      p.shape = SH_P_TILDE;
      break;
    case PK_SPLASH: {
      int side = rng.f() < 0.5f ? 0 : 1;
      p.x = g_eye[side].x + (side == 0 ? -80 : 80);
      p.y = g_eye[side].y + 10;
      p.vx = (side == 0 ? -1 : 1) * rng.range(160, 280);
      p.vy = rng.range(-200, -100);
      p.g = 700;
      p.s = rng.range(0.9f, 1.4f);
      p.life = rng.range(0.6f, 0.9f);
      p.shape = SH_P_SPLASH;
      break;
    }
    case PK_FLAME: {
      float s = rng.f() < 0.5f ? -1 : 1;
      p.x = Cx + s * rng.range(380, 440);
      p.y = Cy + rng.range(40, 120);
      p.vy = rng.range(-160, -110);
      p.vx = s * rng.range(-10, 10);
      p.s = rng.range(0.8f, 1.3f);
      p.life = rng.range(0.5f, 0.8f);
      p.shape = SH_P_FLAME;
      break;
    }
    case PK_DREAM:
      p.x = Cx + 260 + rng.range(-30, 40);
      p.y = Cy - 160;
      p.vy = rng.range(-45, -30); p.vx = rng.range(5, 20);
      p.s = rng.range(0.6f, 1.4f);
      p.life = rng.range(2.2f, 3.0f); p.wave = 1.6f;
      p.shape = SH_P_DREAM;
      break;
    case PK_CONFETTI:
      p.x = Cx + rng.range(-460, 460);
      p.y = Cy - 330;
      p.vy = rng.range(120, 220); p.vx = rng.range(-40, 40);
      p.vr = rng.range(-240, 240);
      p.s = rng.range(0.7f, 1.2f);
      p.life = rng.range(1.6f, 2.4f); p.wave = 5;
      p.shape = SH_P_CONF0 + (int)(rng.f() * 3) % 3;
      break;
    default: { // tears
      int side = rng.f() < 0.5f ? 0 : 1;
      p.x = g_eye[side].x + (side == 0 ? 70 : -70) + rng.range(-10, 10) + x[P_EDX];
      p.y = g_eye[side].y + 110 + x[P_EDY];
      p.vx = (side == 0 ? -1 : 1) * rng.range(10, 30);
      p.vy = rng.range(20, 50);
      p.g = 520;
      p.s = rng.range(1.5f, 2.1f);
      p.life = rng.range(0.8f, 1.1f);
      p.shape = SH_P_TEAR;
      p.kind = PK_TEARS;
      break;
    }
  }
  return p;
}

static float particleRate(int kind, const float* x, int emotion) {
  switch (kind) {
    case PK_SPARKLE:  return x[P_SPARKLE] * 3.2f;
    case PK_HEARTS:   return x[P_HEARTS] * 1.8f;
    case PK_ZZ:       return x[P_ZZ] * 1.55f;
    case PK_TEARS:    return x[P_TEARS] * (emotion == EMO_CRYING ? 4.2f : 1.6f);
    case PK_NOTES:    return x[P_NOTES] * 1.4f;
    case PK_ORBIT:    return x[P_ORBIT] * 2.2f;
    case PK_TILDE:    return x[P_TILDE] * 0.9f;
    case PK_SPLASH:   return x[P_SPLASH] * 6.0f;
    case PK_FLAME:    return x[P_FLAME] * 3.4f;
    case PK_DREAM:    return x[P_DREAM] * 1.1f;
    case PK_CONFETTI: return x[P_CONFETTI] * 9.0f;
    default: return 0;
  }
}

void Face::updateParticles(float dt) {
#ifdef OPENLURA_VC4
  vc4TessSetTime(time);
#else
  int writeIdx = 0;
  for (int i = 0; i < nParticles; ++i) {
    Particle& p = particles[i];
    p.age += dt;
    if (p.age >= p.life) continue;
    if (p.orbit) {
      p.a += 3.2f * dt;
      p.x = 500.0f + cosf(p.a) * 250.0f;
      p.y = 155.0f + sinf(p.a) * 55.0f;
    } else {
#ifndef OPENLURA_WII
      p.vy += p.g * dt;
      p.x += p.vx * dt;
      p.y += p.vy * dt;
      if (p.wave > 0.001f) p.x += sinf(p.age * p.wave) * 40.0f * dt;
#endif
    }
    p.rot += p.vr * dt;
    particles[writeIdx++] = p;
  }
  nParticles = writeIdx;
#ifdef OPENLURA_WII
  gxTevStepParticles(particles, nParticles, dt);
#endif
#endif

  float pLvl[P_COUNT];
  for (int i = P_TEARS; i <= P_CONFETTI; ++i) pLvl[i] = (target[i] > x[i]) ? target[i] : x[i];
  for (int ki = 0; ki < PK_KIND_COUNT; ki++) {
    int kind = g_partKindOrder[ki];
    float rate = particleRate(kind, pLvl, emotion);
    static bool s_wasSleepy = false;
    bool isSleepy = (emotion == EMO_SLEEPY || emotion == EMO_SLEEPING || base == EMO_SLEEPY || base == EMO_SLEEPING);
    if (kind == PK_ZZ) {
      if (isSleepy && !s_wasSleepy) spawnAcc[kind] = 1.05f;
      s_wasSleepy = isSleepy;
      if (isSleepy && rate < 1.15f) rate = 1.15f;
    }
    if (rate < 0.12f) { spawnAcc[kind] = 0.0f; continue; }
    if (spawnAcc[kind] == 0.0f) spawnAcc[kind] = 0.92f;
    spawnAcc[kind] += rate * dt;
    while (spawnAcc[kind] >= 1) {
      spawnAcc[kind] -= 1;
      Particle np = makeParticle(kind);
#ifdef OPENLURA_VC4
      vc4TessSpawnParticle(np.x, np.y, np.vx, np.vy, np.g, np.wave,
                           np.rot, np.vr, time, np.life, np.s,
                           np.orbit ? np.a : np.a0, np.orbit, np.kind, np.shape);
#else
      if (nParticles < MAX_PARTICLES) particles[nParticles++] = np;
#endif
    }
    if (spawnAcc[kind] > 2) spawnAcc[kind] = 1;
  }
#ifdef OPENLURA_VC4
  nParticles = 0;
#endif
}

// per-particle render values (used by lura_render.cpp)
float luraParticleFade(const Particle& p) {
  float life = p.age / p.life;
  float fade = life < 0.2f ? life / 0.2f : 1.0f - (life - 0.2f) / 0.8f;
  return clampf(fade, 0, 1) * p.a0;
}
float luraParticleScale(const Particle& p) {
  float life = p.age / p.life;
  float sc = p.kind == PK_SPARKLE ? sinf((life < 1 ? life : 1) * PI) : birthCurve(life);
  return sc * p.s;
}

// ---------------------------------------------------------------- step
#if defined(OPENLURA_NDS)
#include <nds/ndstypes.h>

#endif
void Face::step(float dt) {
  time += dt;
  float t = time;

  if (pending.active && t >= pending.at) {
    int emo = pending.emo; float inten = pending.intensity; int after = pending.after;
    commit(emo, inten, true);
    if (after >= 0) play(&g_clips[after], 1.0f);
  }
  if (reactTimer > 0) {
    reactTimer -= dt;
    if (reactTimer <= 0) {
      if (chainN > 0) {
        ChainItem next = chain[0];
        memmove(&chain[0], &chain[1], sizeof(ChainItem) * (chainN - 1));
        chainN--;
        reactTimer = next.secs;
        applyEmotion(next.emo, 0.9f, true);
      } else {
        int back = touchMood >= 0 ? touchMood : (idleMood >= 0 ? idleMood : base);
        applyEmotion(back, baseIntensity, true);
      }
    }
  }
  if (tapReset > 0) {
    tapReset -= dt;
    if (tapReset <= 0) tapCount = 0;
  }
  updateIdle(dt);
  updateMotif();
  updateClips(dt);

  // emotion "physics" and day character blend smoothly
  float kb = dt * 3.0f < 1 ? dt * 3.0f : 1.0f;
  physK += (physTk * dayK - physK) * kb;
  physZ += (physTz - physZ) * kb;

  // springs: goal = emotion target + clip offsets
  for (int i = 0; i < P_COUNT; i++) {
    float k = g_springK[i], z = g_springZ[i];
    if (g_physical[i]) {
      k *= physK;
      z = clampf(z + physZ, 0.3f, 1.2f);
    }
    float c = 2 * z * sqrtf(k);
    float goal = target[i] + off[i];
    float a = k * (goal - x[i]) - c * v[i];
    v[i] += a * dt;
    x[i] += v[i] * dt;
  }

  // listen/think mode fades in and out
  float mgoal = mode != MODE_NONE ? 1.0f : 0.0f;
  modeV += (90.0f * (mgoal - modeAmt) - 2 * 0.9f * sqrtf(90.0f) * modeV) * dt;
  modeAmt += modeV * dt;
  modeTime += dt;
  float dotsGoal = (mode == MODE_THINK && modeTime > 4) ? 1.0f : 0.0f;
  float dk = dt * 6.0f < 1 ? dt * 6.0f : 1.0f;
  thinkDots += (dotsGoal - thinkDots) * dk;
  if (mode == MODE_THINK && modeTime > 1.4f && rng.f() < dt / 1.6f)
    play(&g_clips[CLIP_HMM], 0.7f);
  if (talk > 0) talk = talk - dt > 0 ? talk - dt : 0;

  updateSpeech(dt);

  // squash & stretch (volume preserved at render)
  squash.v += (-260.0f * squash.x - 2 * 0.32f * sqrtf(260.0f) * squash.v) * dt;
  squash.x += squash.v * dt;
  // finger pull spring
  pull.v += (300.0f * (pull.target - pull.x) - 2 * 0.35f * sqrtf(300.0f) * pull.v) * dt;
  pull.x += pull.v * dt;
  // lashes follow the head (follow-through)
  float hyNow = x[P_HY];
  float vy = (hyNow - lastHy) / (dt > 0.001f ? dt : 0.001f);
  lastHy = hyNow;
  float fgoal = clampf(-vy * 0.012f - squash.v * 0.06f, -1.4f, 1.4f);
  flap.v += (140.0f * (fgoal - flap.x) - 2 * 0.38f * sqrtf(140.0f) * flap.v) * dt;
  flap.x += flap.v * dt;

  updateGaze(dt);
  updateBlink(dt);
  spinPhase += dt * 5.5f * x[P_SPIN];
  if (particlesOn) updateParticles(dt);
}

} // namespace lura
