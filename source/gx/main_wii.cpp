#include "../core/demo.h"
#include "gx_backend.h"

#include <gccore.h>
#include <ogc/lwp_watchdog.h>
#include <wiiuse/wpad.h>
#include <malloc.h>
#include <math.h>
#include <stdlib.h>

using namespace lura;

extern "C" void __reload(void);

static volatile bool g_powerOff = false;
static void onSysPower() { g_powerOff = true; }
static void onWpadPower(s32 /*chan*/) { g_powerOff = true; }

static void powerOffConsole() {
  WPAD_Rumble(WPAD_CHAN_0, 0);
  WPAD_Shutdown();
  GX_AbortFrame();
  VIDEO_SetBlack(TRUE);
  VIDEO_Flush();
  VIDEO_WaitVSync();
  SYS_ResetSystem(SYS_POWEROFF, 0, 0);
}

static void exitToLoader() {
  WPAD_Shutdown();
  GX_AbortFrame();
  VIDEO_SetBlack(TRUE);
  VIDEO_Flush();
  VIDEO_WaitVSync();
  __reload();
  SYS_ResetSystem(SYS_RETURNTOMENU, 0, 0);
}

int main() {
  const GxVideo vid = gxInit();

  SYS_SetPowerCallback(onSysPower);
  WPAD_Init();
  WPAD_SetPowerButtonCallback(onWpadPower);
  WPAD_SetDataFormat(WPAD_CHAN_0, WPAD_FMT_BTNS_ACC_IR);
  constexpr int kIrW = 640, kIrH = 480;
  WPAD_SetVRes(WPAD_CHAN_0, kIrW, kIrH);
  WPAD_SetIdleTimeout(60 * 10);

  SceneVertex* verts = (SceneVertex*)memalign(32, sizeof(SceneVertex) * SCENE_MAX_VERTS);
  ScenePrim* prims = (ScenePrim*)memalign(32, sizeof(ScenePrim) * SCENE_MAX_PRIMS);
  Scene scene;
  scene.verts = verts; scene.prims = prims;
  scene.maxVerts = SCENE_MAX_VERTS; scene.maxPrims = SCENE_MAX_PRIMS;

  Demo demo;
  demo.init(0x12345678ull, (int)(vid.effW + 0.5f), vid.fbH);

  float prevGx = 0, prevGy = 1, prevGz = 0;
  float shakeCooldown = 0;
  bool gValid = false;

  u64 last = gettime();
  while (!demo.quit && !g_powerOff) {
    const u64 now = gettime();
    float dt = diff_sec(last, now);
    last = now;
    if (dt <= 0.0f) dt = 1.0f / 60.0f;
    if (dt > 0.0333f) dt = 0.0333f;

    InputState in;
    WPAD_ScanPads();
    WPADData* wd = WPAD_Data(WPAD_CHAN_0);
    if (wd && wd->err == WPAD_ERR_NONE) {
      const u32 h = wd->btns_h, d = wd->btns_d, u = wd->btns_u;
      if (d & WPAD_BUTTON_HOME) {
        exitToLoader();
      }
      in.a = (h & WPAD_BUTTON_A) != 0;
      in.b = (h & WPAD_BUTTON_B) != 0;
      in.home = false;
      in.aPressed = (d & WPAD_BUTTON_A) != 0;
      in.aReleased = (u & WPAD_BUTTON_A) != 0;
      in.left = (d & WPAD_BUTTON_LEFT) != 0;
      in.right = (d & WPAD_BUTTON_RIGHT) != 0;
      in.up = (d & WPAD_BUTTON_UP) != 0;
      in.down = (d & WPAD_BUTTON_DOWN) != 0;
      in.one = (d & WPAD_BUTTON_1) != 0;
      in.two = (d & WPAD_BUTTON_2) != 0;
      in.minus = (d & WPAD_BUTTON_MINUS) != 0;
      in.plus = (d & WPAD_BUTTON_PLUS) != 0;

      if (wd->ir.smooth_valid) {
        in.ptrValid = true;
        in.ptrX = wd->ir.sx / (float)kIrW;
        in.ptrY = wd->ir.sy / (float)kIrH;
        gxSetCursor(in.ptrX, in.ptrY, true);
      } else {
        gxSetCursor(0.0f, 0.0f, false);
      }

      const float gx = wd->gforce.x, gy = wd->gforce.y, gz = wd->gforce.z;
      if (gValid) {
        const float ddx = gx - prevGx, ddy = gy - prevGy, ddz = gz - prevGz;
        const float mag = sqrtf(ddx * ddx + ddy * ddy + ddz * ddz);
        if (mag > 1.35f && shakeCooldown <= 0) {
          in.shake = true;
          shakeCooldown = 0.6f;
        }
      }
      prevGx = gx; prevGy = gy; prevGz = gz;
      gValid = true;
    }
    if (shakeCooldown > 0) shakeCooldown -= dt;

    gxBeginWorkTimer();
    demo.update(dt, in);
    scene.reset();
    demo.render(scene);
    gxBeginFrame(dt);
    gxSubmitScene(scene);
    gxEndFrame();
  }

  free(verts);
  free(prims);

  if (g_powerOff) {
    powerOffConsole();
    return 0;
  }
  exitToLoader();
  return 0;
}
