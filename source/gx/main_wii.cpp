/* main_wii.cpp — OpenLura GX showcase entry point.
 *
 * Wiimote (chan 0) maps onto the JS app's mouse/touch vocabulary:
 *   IR pointer        -> hover/gaze/pet/stroke gestures (attach() logic)
 *   A down/hold/up    -> press/drag/release (tap, squish, drag-face)
 *   shake (g-force)   -> dizzy spin sequence
 *   d-pad / 1 / 2     -> manual emotion carousel + speech lines
 *   -                 -> switch attract / manual mode
 *   +                 -> quit, back to the loader (HBC)
 *   HOME              -> back to loader (HBC when launched from it)
 */
#include "../core/demo.h"
#include "gx_backend.h"

#include <gccore.h>
#include <ogc/lwp_watchdog.h>
#include <wiiuse/wpad.h>
#include <malloc.h>
#include <math.h>
#include <stdlib.h>

using namespace lura;

// libogc's HBC reload-stub entry point (system.o): if the app was launched
// from the Homebrew Channel, HBC leaves a stub in MEM1 -- magic "STUB" at
// 0x80001804, entry word at 0x80001808 -- and __reload() validates it and
// jumps back into HBC. When there is no stub it falls back to a system
// reset (Wii Menu). The bare `return 0` / exit() path is NOT equivalent:
// libogc's __syscall_exit reads its mode byte through a stale register and
// on real hardware that ended in a crash on '+', and the explicit
// SYS_ResetSystem(SYS_RETURNTOMENU) we used for HOME always skipped the
// stub and landed in the Wii Menu instead of HBC.
extern "C" void __reload(void);

static volatile bool g_powerOff = false;
static void onSysPower() { g_powerOff = true; }
static void onWpadPower(s32 /*chan*/) { g_powerOff = true; }

static void powerOffConsole() {
  WPAD_Shutdown();
  GX_AbortFrame();
  VIDEO_SetBlack(TRUE);
  VIDEO_Flush();
  VIDEO_WaitVSync();
  SYS_ResetSystem(SYS_POWEROFF, 0, 0);
}

static void exitToLoader() {
  WPAD_Shutdown();          // stop bluetooth IRQs/DMA before handing over
  GX_AbortFrame();          // make sure no CP display list is in flight
  VIDEO_SetBlack(TRUE);
  VIDEO_Flush();
  VIDEO_WaitVSync();
  __reload();               // -> HBC stub if present, else SYS reset (menu)
  SYS_ResetSystem(SYS_RETURNTOMENU, 0, 0);   // belt & braces; never returns
}


int main() {
  // ---- video / GX ----------------------------------------------------------
  const GxVideo vid = gxInit();

  // ---- WPAD -----------------------------------------------------------------
  SYS_SetPowerCallback(onSysPower);
  WPAD_Init();
  WPAD_SetPowerButtonCallback(onWpadPower);
  WPAD_SetDataFormat(WPAD_CHAN_0, WPAD_FMT_BTNS_ACC_IR);
  constexpr int kIrW = 640, kIrH = 480;
  WPAD_SetVRes(WPAD_CHAN_0, kIrW, kIrH);
  WPAD_SetIdleTimeout(60 * 10);

  // ---- scene buffers ---------------------------------------------------------
  static SceneVertex verts[SCENE_MAX_VERTS];
  static ScenePrim prims[SCENE_MAX_PRIMS];
  Scene scene;
  scene.verts = verts; scene.prims = prims;
  scene.maxVerts = SCENE_MAX_VERTS; scene.maxPrims = SCENE_MAX_PRIMS;

  Demo demo;
  demo.init(0x12345678ull, (int)(vid.effW + 0.5f), vid.fbH);

  // ---- shake detector state ---------------------------------------------------
  float prevGx = 0, prevGy = 1, prevGz = 0;
  float shakeCooldown = 0;
  bool gValid = false;

  u64 last = gettime();
  while (!demo.quit && !g_powerOff) {
    // real dt, clamped like the JS rAF loop (min(real, 1/30))
    const u64 now = gettime();
    float dt = (float)ticks_to_microsecs(now - last) * 1e-6f;
    last = now;
    if (dt <= 0.0f) dt = 1.0f / 60.0f;
    if (dt > 0.0333f) dt = 0.0333f;

    // ---- input ----------------------------------------------------------------
    InputState in;
    WPAD_ScanPads();
    WPADData* wd = WPAD_Data(WPAD_CHAN_0);
    if (wd && wd->err == WPAD_ERR_NONE) {
      const u32 h = wd->btns_h, d = wd->btns_d, u = wd->btns_u;
      if (d & WPAD_BUTTON_HOME) {
        exitToLoader();     // HBC stub -> Homebrew Channel (else Wii Menu)
      }
      in.a = (h & WPAD_BUTTON_A) != 0;
      in.b = (h & WPAD_BUTTON_B) != 0;
      in.home = false;   // HOME handled above (exitToLoader); never reaches Demo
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
        in.ptrX = wd->ir.sx / (float)kIrW;   // vres-normalized screen fraction
        in.ptrY = wd->ir.sy / (float)kIrH;
        gxSetCursor(in.ptrX, in.ptrY, true);   // on-screen IR cursor
      } else {
        gxSetCursor(0.0f, 0.0f, false);        // let it fade after ~8 frames
      }

      // shake: frame-to-frame g-force delta above threshold, with cooldown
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

    // ---- simulate + draw ---------------------------------------------------------
    gxBeginWorkTimer();
    demo.update(dt, in);
    scene.reset();
    demo.render(scene);
    gxBeginFrame();
    gxSubmitScene(scene);
    gxEndFrame();

  }

  if (g_powerOff) {
    powerOffConsole();
    return 0;
  }
  // demo.quit was set ('+' pressed): never fall through to the C++ exit()
  // path on real hardware -- hand control straight to the loader stub.
  exitToLoader();
  return 0;
}
