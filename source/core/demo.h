/* demo.h — showcase director shared by the Wii build and the PC recorder.
 *
 * Runs the attract-mode choreography (emotion parade, gestures, speech
 * visemes, captions) and maps controller input onto the engine's touch
 * vocabulary (the JS `attach()` gestures → Wiimote IR + buttons).
 */
#pragma once
#include "lura.h"

namespace lura {

struct InputState {
  // held
  bool a = false, b = false, home = false;
  // edges (true for one frame)
  bool aPressed = false, aReleased = false;
  bool left = false, right = false, up = false, down = false;
  bool one = false, two = false, minus = false, plus = false;
  // pointer (Wiimote IR / mouse): normalized screen 0..1
  bool ptrValid = false;
  float ptrX = 0.5f, ptrY = 0.5f;
  // motion
  bool shake = false;
};

struct DemoEvent {
  enum Type { SET_EMO, REACT, GESTURE, SPEAK, LOOK, MODE, CAP, TAP, SEQ_DIZZY };
  float t;              // timeline position (seconds)
  Type type;
  int a = 0;            // EmoId / ClipId / mode
  float f1 = 0, f2 = 0; // intensity / seconds / coords
  const char* s = nullptr;
  DemoEvent() = default;
  DemoEvent(float t_, Type ty, int a_=0, float f1_=0, float f2_=0, const char* s_=nullptr) : t(t_), type(ty), a(a_), f1(f1_), f2(f2_), s(s_) {}
};

struct Demo {
  Face face;
  float t = 0;                 // director timeline
  bool attract = true;         // scripted showcase mode
  int scriptIdx = 0;
  float idleInput = 0;         // seconds since last user action
  bool quit = false;

  // caption state
  const char* capBig = "";
  const char* capSmall = "";
  float capAge = 100;

  // manual-mode emotion carousel index
  static const int CAROUSEL_COUNT = EMO_COUNT;
  static const int carousel[CAROUSEL_COUNT];
  int carouselIdx = 0;
  int phraseIdx = 0;

  // pointer gesture state (port of Face::attach press/move/up logic)
  struct PtrState {
    bool down = false;
    float downT = 0, startX = 0, startY = 0, lastX = 0, lastY = 0;
    float path = 0; int turns = 0; float lastDx = 0;
    bool moved = false, petting = false, stroking = false;
    float petHoldT = -1, strokeResetT = -1;
  } ptr;

  int screenW = 640, screenH = 480;

  void init(uint64_t seed, int w, int h);
  void update(float dt, const InputState& in);
  void render(Scene& s);

  // screen fraction -> viewBox coords (matches backend letterbox layout)
  void toViewBox(float sx, float sy, float& vx, float& vy) const;
  void layout(float& scale, float& ox, float& oy) const;
};

} // namespace lura
