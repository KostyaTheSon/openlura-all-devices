<div align="center">

# OpenLura for All Devices

**Hardware-Sympathetic Vector Face & Spring-Physics Engine — from 120 MHz Broadcom VideoCore IV (2011) to Modern Desktop OpenGL**

[![Language](https://shields.io)](#architecture--benchmarks)
[![GPU](https://shields.io)](#architecture--benchmarks)
[![Performance](https://shields.io)](#architecture--benchmarks)
[![Desktop FPS](https://shields.io)](#architecture--benchmarks)
[![Emotions](https://shields.io)](#features)
[![APK Size](https://shields.io)](#building)

[English](README.md) | [Русский](README_RU.md)

</div>

---

## Showcase

| Desktop OpenGL (`GLFW + 4× MSAA`) | Samsung Galaxy Ace `GT-S5830i` (`VideoCore IV`) |
| :---: | :---: |
| ![PC OpenGL Preview](docs/preview_pc.png) | ![Galaxy Ace VC4 Preview](docs/preview_vc4.png) |

---

## Features

* **Zero-Shim Multi-Target Core (`source/core/`):** Pure C++11 / C++17 spring-physics simulation, quadratic Bézier curve tessellator, analytical radial gradients, embedded bitmap font, and a unified vertex display list (`~3,400` vertices per frame) compiled with `-Wall -Wextra -Wunused` and zero warnings.
* **52 Full Expressions (`1/52` – `52/52`):** Complete spring-interpolated emotion roulette—including custom **`ФУМО` (`fumo`)** and **`БОИТСЯ` (`fearing`)**, closed 10-corner star strokes, smoothed eye corners, and 19-shape particle emitters.
* **Broadcom VideoCore IV QPU Port (`OpenLura-VC-IV.apk`):** Tailored for the **Samsung Galaxy Ace `GT-S5830i`** (`BCM21553`, 832 MHz ARM1136JF-S without NEON, cut-down 120 MHz 1-slice / 2-QPU / 1-TMU VideoCore IV). Evaluates geometry directly across 32 `FP32` SIMD lanes in **3 `glDrawArrays` calls** with **0 texture fetches**, hitting **500–800 RAW FPS** in a **~206 KB** signed APK (`Android 2.3.3+`, API 10).
* **2× Supersampled Home-Screen Widget (`LuraWidgetProvider`):** Interactive Android widget cycling through all **52 emotions** on tap, rasterized at `2×` resolution with tent-filter downsampling for crisp anti-aliased edges.
* **Native Desktop OpenGL Port (`openlura_pc_gl`):** Standalone **GLFW + OpenGL** build with `4× MSAA`, uncapped throughput (**6,400+ FPS**), human-readable `8 Hz` FPS averaging, and a dedicated desktop HUD.

---

## Architecture & Benchmarks

| Target Device | SoC / GPU Hardware | Graphics API | Draw Calls / Frame | Textures | Measured Speed |
| :--- | :--- | :--- | :---: | :---: | :---: |
| **Samsung Galaxy Ace `GT-S5830i`** (2011) | Broadcom `BCM21553` (`ARM11` 832 MHz + `VideoCore IV` 2-QPU @ 120 MHz, `1.92 GFLOPS`) | OpenGL ES 2.0 (`TBDR` + `FP32` QPU) | **3** | **0** | **500–800 RAW FPS** |
| **Desktop Linux PC** | Modern x86_64 CPU + OpenGL GPU | Desktop OpenGL + `GLFW` (`4× MSAA`) | **3** | **0** | **6,400+ FPS** |

---

## Controls

| Action | PC Desktop (`openlura_pc_gl`) | Galaxy Ace `GT-S5830i` (`OpenLura-VC-IV.apk`) |
| :--- | :--- | :--- |
| **Previous / Next Emotion** | `Left` / `Right` Arrow keys or click left/right screen edges | Tap left/right screen edges (`<` / `>`) or swipe horizontally |
| **Hop / Yawn Gestures** | `Up` / `Down` Arrow keys | Swipe vertically |
| **Toggle `AUTO` / `MANUAL`** | `Space` key | Double-tap on face |
| **Speak / Random Reaction** | `1` (Lip-sync speak), `2` (Random reaction) | Tap face to poke / react |
| **Dizzy (`shaken`)** | `S` key or rapidly shake mouse cursor | Physically shake the phone (accelerometer) |
| **Pet / Stroke / Eye Tracking** | Click & hold to pet, rub to stroke, move cursor for eyes | Touch & hold to pet, rub to stroke, drag for eyes |
| **Home-Screen Widget** | — | Tap widget to cycle all **52 emotions** |

---

## Building

### 1. PC Desktop (`GLFW + OpenGL`)
```sh
make -f Makefile.pc_gl -j\$(nproc)
./openlura_pc_gl
```

### 2. Android 2.3.3+ / Broadcom VideoCore IV (`GT-S5830i`)
Requires Android NDK (`r10e` or compatible `armeabi` toolchain) and Android SDK build-tools (`aapt`, `d8`, `zipalign`, `apksigner`):
```sh
make -f Makefile.vc4 OpenLura-VC-IV.apk
adb -d install -r OpenLura-VC-IV.apk
```
