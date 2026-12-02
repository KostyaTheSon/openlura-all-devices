/* lura.h — OpenLura face engine v4, C++ port of ref/face.js for Wii/GX.
 *
 * The JS original animates an SVG DOM tree; this port keeps the *entire*
 * behavioral model (springs, emotions, anticipation clips, gaze saccades,
 * blink choreography, visemes, particles, idle life) and replaces the
 * SVG/CSS rendering layer with geometry emitted into a Scene display list,
 * which the GX backend feeds to the Flipper GPU.
 */
#pragma once
#include <cstdint>
#include "scene.h"
#include "lura_tables.h"
#include "lura_shapes.h"
#include "font_atlas.h"

namespace lura {

// ---------------------------------------------------------------- rng
struct Rng {                       // deterministic per-Face RNG (Math.random stand-in)
  uint64_t s;
  explicit Rng(uint64_t seed = 0x9E3779B97F4A7C15ull) : s(seed ? seed : 1) {}
  uint32_t next() {              // splitmix64
    s += 0x9E3779B97F4A7C15ull;
    uint64_t z = s;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return (uint32_t)(z >> 32);
  }
  float f() { return (float)((next() >> 8) * (1.0 / 16777216.0)); }      // [0,1)
  float range(float a, float b) { return a + f() * (b - a); }
};

// ---------------------------------------------------------------- particles
enum PartKind : int {
  PK_SPARKLE = 0, PK_HEARTS, PK_ZZ, PK_TEARS, PK_NOTES, PK_ORBIT,
  PK_TILDE, PK_SPLASH, PK_FLAME, PK_DREAM, PK_CONFETTI, PK_STEAM,
  PK_KIND_COUNT
};
// order must match the JS `rates` object iteration in updateParticles
extern const int g_partKindOrder[PK_KIND_COUNT]; // {SPARKLE,HEARTS,ZZ,TEARS,NOTES,ORBIT,TILDE,SPLASH,FLAME,DREAM,CONFETTI}

struct alignas(8) Particle {
  int kind = -1;        // PartKind
  int shape = 0;        // ShapeId (confetti picks a variant)
  float age = 0, life = 1;
  float x = 0, y = 0, vx = 0, vy = 0, g = 0;
  float rot = 0, vr = 0, s = 1, a0 = 1;
  float wave = 0;       // >0: sinusoidal drift
  bool orbit = false;   // stars orbiting the head
  float a = 0;          // orbit phase
};
constexpr int MAX_PARTICLES = 26;   // same cap as JS

// ---------------------------------------------------------------- clips
struct ActiveClip {
  const ClipDef* clip = nullptr;
  float t = 0, duration = 0, gain = 1;
  uint32_t firedMask = 0;           // events fired (max 32 per clip; JS uses ≤2)
};
constexpr int MAX_ACTIVE_CLIPS = 3;

struct PendingEmo {
  PendingEmo() = default;
  PendingEmo(bool a_, int e_, float i_, float t_, int af_) : active(a_), emo(e_), intensity(i_), at(t_), after(af_) {}

  bool active = false;
  int emo = -1;
  float intensity = 0.8f, at = 0;
  int after = -1;                   // ClipId or -1
};

struct ChainItem { int emo; float secs; };

// ---------------------------------------------------------------- speech
struct Syllable { int shape; float ms; };
constexpr int MAX_SPEECH = 512;

struct VisState { float open = 0, wide = 1, round = 0, vo = 0, vw = 0, vr = 0; };

// ---------------------------------------------------------------- eye cache
struct EyeInfo {
  float pts[N][2];
  float cx, cy, w, top, bot, rot, open;
};

// ---------------------------------------------------------------- modes
enum Mode : int { MODE_NONE = 0, MODE_LISTEN, MODE_THINK };

// ---------------------------------------------------------------- the face
struct Face {
  // spring state (x = value, v = velocity, target, off = clip additions)
  float x[P_COUNT], v[P_COUNT], target[P_COUNT], off[P_COUNT];

  int emotion = EMO_CALM, base = EMO_CALM;
  float baseIntensity = 0.6f;
  float reactTimer = 0;
  ChainItem chain[8]; int chainN = 0;
  int touchMood = -1;

  float time = 0;

  // gaze
  struct { float x = 0, y = 0, vx = 0, vy = 0, tx = 0, ty = 0, ax = 0, ay = 0, next = 0, follow = 0; int flip = 0; } gaze;
  Gaze gazeMode = GAZE_IDLE;

  // blink
  struct Eye { float t = -1, hold = 0, speed = 1; Eye() = default; Eye(float t_, float h_, float s_) : t(t_), hold(h_), speed(s_) {} } blinkEyes[2];
  float blinkNext = 0, blinkLast = -10;
  float blinkQueue[8]; int blinkQueueN = 0;
  float blinkRate = 1, blinkSpeed = 1;

  // secondary springs
  struct { float x = 0, v = 0; } squash;
  struct { float x = 0, v = 0, target = 0; } pull;
  struct { float x = 0, v = 0; } flap;
  float lastHy = 0;
  float spinPhase = 0;

  // emotion physics blending
  float physK = 1, physZ = 0, physTk = 1, physTz = 0;
  float dayK = 1;

  // clips / intro
  ActiveClip clips[MAX_ACTIVE_CLIPS]; int nClips = 0;
  PendingEmo pending;
  float lastApply = -10;
  float freezeUntil = 0;
  float motifAt = 1e30f;

  // mode (listen / think)
  int mode = MODE_NONE, lastMode = MODE_NONE;
  float modeAmt = 0, modeV = 0, modeTime = 0, thinkDots = 0;

  // speech / visemes
  float talk = 0;
  Syllable speech[MAX_SPEECH]; int speechN = 0; float speechT = 0;
  VisState vis;

  // interaction bookkeeping
  int tapCount = 0; float tapReset = 0; float eyeTaps[2] = {-10, -10};
  bool pulledFx = false;

  // idle life
  bool idleOn = true, particlesOn = true;
  float idle = 0, nextExplore = 180;
  int idleMood = -1;
  bool waiting = false; float glanceAt = 0;

  // particles
  Particle particles[MAX_PARTICLES]; int nParticles = 0;
  float spawnAcc[PK_KIND_COUNT] = {0};

  Rng rng;

  // live-computed per frame (render)
  EyeInfo eyes[2];

  // ------------------------------------------------------------- API
  void init(uint64_t seed);
  void step(float dt);                       // advance + build scene happens separately
  void render(Scene& s);                     // emit geometry (call after step)

  void setEmotion(int emo, float intensity = 0.8f, bool kick = true);
  void react(int emo, float ms = 1600, float intensity = 0.9f);
  void reactSeq(const ChainItem* items, int n);
  void applyEmotion(int emo, float intensity, bool kick);
  void commit(int emo, float intensity, bool kick);
  void play(const ClipDef* clip, float gain = 1);
  void gesture(int clipId);                  // CLIP_* incl. CLIP_STEAM burst
  void speak(const char* utf8, float rate = 1);
  void lookAt(float nx, float ny, float hold = 1.2f);
  void poke();
  void tap(float vx, float vy);              // viewBox coords
  void boop(float vx, float vy);
  void blinkEye(int side, float hold = 0.2f);
  void startBlink(int kind);                 // 0 normal, 1 double, 2 slow, 3 asym
  void shaken();
  void setMode(int m);
  void setDayHour(int hour);
  void spawnBurst(int kind, int count);

  float blinkAmount(int side) const;

private:
  void updateClips(float dt);
  void updateMotif();
  void updateIdle(float dt);
  void updateSpeech(float dt);
  void updateGaze(float dt);
  void updateBlink(float dt);
  void updateParticles(float dt);
  void gazeTo(float nx, float ny);
  void clipEvent(int ev);
  Particle makeParticle(int kind);
};

// blink kinds (startBlink)
enum { BLINK_NORMAL = 0, BLINK_DOUBLE, BLINK_SLOW, BLINK_ASYM };

// --------------------------------------------------------------- utilities
float noise1(float t, float seed);           // cheap smooth noise (JS noise())
void luraSpiralAt(float phase, float out[N][2]);  // spiral eye shape (JS spiralAt)
float birthCurve(float life);                // particle birth/death scale
int   emotionByName(const char* name);       // lookup helper (demo scripts)

// --------------------------------------------------------------- text layer
// Font atlas: generated header provides RLE'd A8 bitmaps + metrics.
struct Font {
  const GlyphRec* glyphs = nullptr;
  int nGlyphs = 0;
  float asc = 0, desc = 0, px = 16;
  const GlyphRec* find(uint32_t cp) const;
  float textWidth(const char* utf8, float scale) const;
};
const uint8_t* fontAtlas();          // decoded linear A8 (FONT_ATLAS_W×FONT_ATLAS_H)
const Font& demoFontBig();
const Font& demoFontSmall();
// Emit caption text into the scene as textured quads (PRIM_TEXT_QUADS).
// (cx, cy) = center of the em box; scale multiplies atlas pixel sizes.
void drawText(Scene& s, const Font& f, const char* utf8, float cx, float cy,
              float scale, RGBA color, bool centered = true);

// UTF-8 helpers
uint32_t utf8Decode(const char*& p);

} // namespace lura
