# OpenLura for All Devices (`GT-S5830i` VideoCore IV & PC GLFW OpenGL)

A multi-target C++11 / C++17 port of **OpenLura** built around a clean, shim-free core (`source/core/`) with dedicated rendering and UI backends for each platform:

* **Samsung Galaxy Ace `GT-S5830i` (`Makefile.vc4` → `OpenLura-VC-IV.apk`):** Hardware-sympathetic **OpenGL ES 2.0** port engineered for the `Broadcom BCM21553 ThunderbirdEDN31` platform (Android 2.3.6, `NativeActivity`) at native **320×480** resolution (`500–800 RAW FPS`, ~206 KB APK).
* **PC Desktop (`Makefile.pc_gl` → `openlura_pc_gl`):** Native **GLFW + OpenGL** build with 4× MSAA, adaptive desktop face scaling, custom desktop HUD, and keyboard/mouse controls.

---

## Verified Target Hardware & GLES Driver (`GT-S5830i`)

### `/proc/cpuinfo`
```text
Processor       : ARMv6-compatible processor rev 5 (v6l)
BogoMIPS        : 832.90
Features        : swp half thumb fastmult vfp edsp java
CPU implementer : 0x41
CPU architecture: 6TEJ
CPU variant     : 0x1
CPU part        : 0xb36
CPU revision    : 5

Hardware        : BCM21553 ThunderbirdEDN31 platform
```

### `glGetString(...)` Output
```text
GL_VENDOR   : Broadcom
GL_RENDERER : VideoCore IV HW
GL_VERSION  : OpenGL ES 2.0
Viewport    : 320x480 (native 1:1, 640x960 / 960x640 UI projection)
```

* **CPU:** 832 MHz ARM1136J-S (`0xb36` r1p5, single-core in-order, VFPv2, Jazelle, **no NEON**, 16 KB I-Cache / 16 KB D-Cache)
* **GPU:** Broadcom VideoCore IV (**1 slice, 2 QPUs, 1 TMU** — 32 SIMD `FP32` lanes with dual-issue `add + mul` ALUs & hardware `SFU`, `1.92 GFLOPS` @ 120 MHz)
* **Architecture:** Tile-Based Deferred Renderer (`TBDR` — `VCM/VCD` → `VPM` → `QPU` → `PTB` → on-chip `TLB`)

---

## Architecture & Platform-Specific Optimizations

1. **Shim-Free Shared Core (`source/core/`):**
   * Houses the spring-physics animation engine, **all 52 expressions (`1/52` – `52/52` interactive roulette, including custom `fumo` / `ФУМО`, `fearing` / `БОИТСЯ`)**, closed 10-corner star strokes, smoothed eye corners, and build-isolated UI layouts (`#ifdef OPENLURA_VC4`).
2. **VideoCore IV QPU Batch Pipeline (`source/vc4/`):**
   * **Batched QPU Quadratic Béziers (`kQuadVS`):** Evaluates all eyebrow and eyelash curves + round end-caps on the **2 QPUs** in **1 `glDrawArrays` call**.
   * **Batched Analytical Radial Gradients (`kRadVS`):** Renders aura and cheek blush ellipses in `FP32` in **1 `glDrawArrays` call** with **0 texture fetches**.
   * **QPU Particle Kinematics (`kPartVS`):** Computes gravity, wave sway, orbital motion, rotation, and birth/fade curves for all 19 particle shapes in **1 `glDrawArrays` call** with early `PTB` clip-space culling.
   * **Home-Screen Widget (`LuraWidgetProvider`):** `2×` supersampled (`160×160 → 80×80`) software-rasterized `AppWidgetProvider`.
3. **PC Desktop GLFW Backend (`source/pc_gl/`):**
   * Cross-platform **GLFW + OpenGL 2.1+** context with 4× MSAA, desktop shortcut bar (`←/→`, `Space`, `1`, `2`, `S` / cursor shake, drag to pet), and proportional window scaling.

---

## Building & Running

### 1. Android / VideoCore IV (`GT-S5830i`)
Requires **Android NDK `r10e`** (API 10, `armeabi`) and `aapt` / `d8` / `apksigner`:
```zsh
make -f Makefile.vc4 OpenLura-VC-IV.apk
adb -d install -r OpenLura-VC-IV.apk
adb -d shell am start -n org.openlura.vc4/android.app.NativeActivity
```

### 2. PC Desktop (`GLFW + OpenGL`)
Requires `g++`, `glfw3`, and `OpenGL`:
```zsh
make -f Makefile.pc_gl -j$(nproc)
./openlura_pc_gl
```
