/* main_android.cpp — OpenLura VC IV Android NativeActivity entry point. */
#include "../core/demo.h"
#include "vc4_backend.h"
#include <android_native_app_glue.h>
#include <android/sensor.h>
#include <cmath>
#include <ctime>

using namespace lura;

struct AppState {
  bool running = false;
  bool initialized = false;
  Vc4Video vid;
  Demo demo;
  Scene scene;

  bool touchDown = false;
  bool touchPressed = false;
  bool touchReleased = false;
  float touchX = 0.5f, touchY = 0.5f;

  bool keyLeft = false, keyRight = false, keyMode = false, keySpeak = false;

  ASensorManager* sensorMgr = nullptr;
  const ASensor* accelSensor = nullptr;
  ASensorEventQueue* sensorQueue = nullptr;
  float gravX = 0.0f, gravY = 9.81f, gravZ = 0.0f;
  float prevLinX = 0.0f, prevLinY = 0.0f, prevLinZ = 0.0f;
  bool gValid = false;
  bool shakePending = false;
  float shakeCooldown = 0.0f;
};

static double nowSec() {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

static int32_t onInputEvent(struct android_app* app, AInputEvent* event) {
  AppState* st = (AppState*)app->userData;
  int32_t type = AInputEvent_getType(event);

  if (type == AINPUT_EVENT_TYPE_MOTION) {
    int32_t action = AMotionEvent_getAction(event) & AMOTION_EVENT_ACTION_MASK;
    float x = AMotionEvent_getX(event, 0);
    float y = AMotionEvent_getY(event, 0);
    int ww = app->window ? ANativeWindow_getWidth(app->window) : st->vid.fbW;
    int wh = app->window ? ANativeWindow_getHeight(app->window) : st->vid.fbH;
    if (ww > 0 && wh > 0) {
      st->touchX = x / (float)ww;
      st->touchY = y / (float)wh;
    }
    if (action == AMOTION_EVENT_ACTION_DOWN) {
      st->touchDown = true;
      st->touchPressed = true;
    } else if (action == AMOTION_EVENT_ACTION_UP || action == AMOTION_EVENT_ACTION_CANCEL) {
      st->touchDown = false;
      st->touchReleased = true;
    }
    return 1;
  } else if (type == AINPUT_EVENT_TYPE_KEY) {
    int32_t action = AKeyEvent_getAction(event);
    int32_t code = AKeyEvent_getKeyCode(event);
    if (action == AKEY_EVENT_ACTION_DOWN) {
      if (code == AKEYCODE_DPAD_LEFT || code == AKEYCODE_VOLUME_DOWN) {
        st->keyLeft = true;
        return 1;
      }
      if (code == AKEYCODE_DPAD_RIGHT || code == AKEYCODE_VOLUME_UP) {
        st->keyRight = true;
        return 1;
      }
      if (code == AKEYCODE_MENU || code == AKEYCODE_DPAD_CENTER) {
        st->keyMode = true;
        return 1;
      }
      if (code == AKEYCODE_SPACE || code == AKEYCODE_SEARCH) {
        st->keySpeak = true;
        return 1;
      }
    }
  }
  return 0;
}

static void onAppCmd(struct android_app* app, int32_t cmd) {
  AppState* st = (AppState*)app->userData;
  switch (cmd) {
    case APP_CMD_INIT_WINDOW:
      if (app->window != nullptr) {
        st->vid = vc4Init(app->window);
        if (st->vid.valid) {
          if (!st->initialized) {
            st->demo.init(0x12345678ull, st->vid.virtW, st->vid.virtH);
            st->initialized = true;
          } else {
            st->demo.screenW = st->vid.virtW;
            st->demo.screenH = st->vid.virtH;
          }
          st->running = true;
        }
      }
      break;
    case APP_CMD_CONFIG_CHANGED:
    case APP_CMD_WINDOW_RESIZED:
      if (app->window != nullptr && st->vid.valid) {
        int w = ANativeWindow_getWidth(app->window);
        int h = ANativeWindow_getHeight(app->window);
        st->vid.fbW = w;
        st->vid.fbH = h;
        vc4Resize(w, h, st->vid.virtW, st->vid.virtH);
        st->demo.screenW = st->vid.virtW;
        st->demo.screenH = st->vid.virtH;
      }
      break;
    case APP_CMD_TERM_WINDOW:
      st->running = false;
      vc4Shutdown();
      break;
    case APP_CMD_GAINED_FOCUS:
      if (st->accelSensor && st->sensorQueue) {
        ASensorEventQueue_enableSensor(st->sensorQueue, st->accelSensor);
        ASensorEventQueue_setEventRate(st->sensorQueue, st->accelSensor, 20000);
      }
      break;
    case APP_CMD_LOST_FOCUS:
      if (st->accelSensor && st->sensorQueue) {
        ASensorEventQueue_disableSensor(st->sensorQueue, st->accelSensor);
      }
      break;
  }
}

extern "C" void android_main(struct android_app* app) {
  app_dummy();

  static SceneVertex verts[SCENE_MAX_VERTS];
  static ScenePrim prims[SCENE_MAX_PRIMS];

  AppState st;
  st.scene.verts = verts;
  st.scene.prims = prims;
  st.scene.maxVerts = SCENE_MAX_VERTS;
  st.scene.maxPrims = SCENE_MAX_PRIMS;

  app->userData = &st;
  app->onAppCmd = onAppCmd;
  app->onInputEvent = onInputEvent;

  st.sensorMgr = ASensorManager_getInstance();
  if (st.sensorMgr) {
    st.accelSensor = ASensorManager_getDefaultSensor(st.sensorMgr, ASENSOR_TYPE_ACCELEROMETER);
    if (st.accelSensor) {
      st.sensorQueue = ASensorManager_createEventQueue(st.sensorMgr, app->looper, LOOPER_ID_USER, nullptr, nullptr);
    }
  }

  double lastTime = nowSec();

  while (true) {
    int ident = 0;
    int events = 0;
    struct android_poll_source* source = nullptr;

    while ((ident = ALooper_pollAll(st.running ? 0 : -1, nullptr, &events, (void**)&source)) >= 0) {
      if (source != nullptr) {
        source->process(app, source);
      }
      if (ident == LOOPER_ID_USER && st.sensorQueue) {
        ASensorEvent ev;
        while (ASensorEventQueue_getEvents(st.sensorQueue, &ev, 1) > 0) {
          if (ev.type == ASENSOR_TYPE_ACCELEROMETER) {
            float gx = ev.acceleration.x;
            float gy = ev.acceleration.y;
            float gz = ev.acceleration.z;
                        if (!st.gValid) {
              st.gravX = gx; st.gravY = gy; st.gravZ = gz;
              st.gValid = true;
            } else {
              const float alpha = 0.80f;
              st.gravX = alpha * st.gravX + (1.0f - alpha) * gx;
              st.gravY = alpha * st.gravY + (1.0f - alpha) * gy;
              st.gravZ = alpha * st.gravZ + (1.0f - alpha) * gz;
              float lx = gx - st.gravX, ly = gy - st.gravY, lz = gz - st.gravZ;
              float linMag = std::sqrt(lx * lx + ly * ly + lz * lz);
              float jerk = std::sqrt((lx - st.prevLinX)*(lx - st.prevLinX) +
                                     (ly - st.prevLinY)*(ly - st.prevLinY) +
                                     (lz - st.prevLinZ)*(lz - st.prevLinZ));
              st.prevLinX = lx; st.prevLinY = ly; st.prevLinZ = lz;
              if (st.shakeCooldown <= 0.0f && (linMag > 18.5f || jerk > 24.0f)) {
                st.shakePending = true;
                st.shakeCooldown = 1.25f;
              }
            }
          }
        }
      }
      if (app->destroyRequested != 0) {
        vc4Shutdown();
        return;
      }
    }

    if (st.running && st.initialized && app->window != nullptr) {
      int curW = ANativeWindow_getWidth(app->window);
      int curH = ANativeWindow_getHeight(app->window);
      if (curW > 0 && curH > 0 && (curW != st.vid.fbW || curH != st.vid.fbH)) {
        st.vid.fbW = curW;
        st.vid.fbH = curH;
        vc4Resize(curW, curH, st.vid.virtW, st.vid.virtH);
        st.demo.screenW = st.vid.virtW;
        st.demo.screenH = st.vid.virtH;
      }
      double now = nowSec();
      float dt = (float)(now - lastTime);
      lastTime = now;
      if (dt <= 0.0f) dt = 1.0f / 60.0f;
      if (dt > 0.0333f) dt = 0.0333f;

      InputState in;
      in.a = st.touchDown;
      in.aPressed = st.touchPressed;
      in.aReleased = st.touchReleased;
      in.ptrValid = st.touchDown || st.touchReleased;
      in.ptrX = st.touchX;
      in.ptrY = st.touchY;
      in.left = st.keyLeft;
      in.right = st.keyRight;
      in.minus = st.keyMode;
      in.one = st.keySpeak;
      if (st.shakePending) { in.shake = true; st.shakePending = false; }
      if (st.shakeCooldown > 0.0f) st.shakeCooldown -= dt;

      st.touchPressed = false;
      st.touchReleased = false;
      st.keyLeft = false;
      st.keyRight = false;
      st.keyMode = false;
      st.keySpeak = false;

      st.demo.update(dt, in);
      st.scene.reset();
      st.demo.render(st.scene);

      vc4BeginFrame(st.scene);
      vc4SubmitScene(st.scene);
      vc4EndFrame();
    }
  }
}
