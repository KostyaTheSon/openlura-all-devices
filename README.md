<div align="center">

# OpenLura for All Devices

**Hardware-Sympathetic Vector Face & Spring-Physics Engine — from 120 MHz Broadcom VideoCore IV (2011) and Bare-Metal UEFI to Modern Desktop OpenGL**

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
* **Broadcom VideoCore IV QPU Port (`OpenLura-VC-IV.apk`):** Tailored for the **Samsung Galaxy Ace `GT-S5830i`** (`BCM21553`, 832 MHz ARM1136JF-S without NEON, cut-down 120 MHz 1-slice / 2-QPU / 1-TMU VideoCore IV). Evaluates geometry directly across 32 `FP32` SIMD lanes in **3 `glDrawArrays` calls** with **0 texture fetches**, hitting **1,000+ RAW FPS** in a **~206 KB** signed APK (`Android 2.3.3+`, API 10).
* **2× Supersampled Home-Screen Widget (`LuraWidgetProvider`):** Interactive Android widget cycling through all **52 emotions** on tap, rasterized at `2×` resolution with tent-filter downsampling for crisp anti-aliased edges.
* **Samsung Tizen 5.0+ TV Port (`OpenLura-Tizen5.wgt`):** Built for **Samsung Smart TVs** (tested on **UE43RU7200UXRU**, `Tizen 5.0` / Chromium M63 WebView) at native **1920×1080** using Emscripten, `wasm-opt` MVP 1.0 bytecode lowering, `esbuild` ES2017 transpilation, and a custom 2-draw-call WebGL1 batcher (`source/tizen/tizen_gl_backend.cpp`). Packaged and XML-DSig signed directly via `sign_wgt.py` with zero Tizen Studio SDK bloat.
* **Bare-Metal UEFI Port (`BOOTX64.EFI` / `openlura-uefi.img`):** Standalone `x86_64` UEFI application that calls `ExitBootServices` to take full hardware ownership with **zero OS** and zero EDK2/GNU-EFI bloat (`source/uefi/uefi_libc.cpp`). Manually enables `CR0`/`CR4` FPU & SSE registers, paces frames via `rdtsc`, rasterizes directly into the linear GOP framebuffer (`1920×1080` with `PixelsPerScanLine` stride handling), and polls i8042 PS/2 keyboard & mouse ports (`source/uefi/ps2_input.h`).
* **Nintendo Wii GX Port (`openlura_gx.dol`):** Native homebrew build for **Nintendo Wii** (`Broadway` PowerPC 729 MHz + `Hollywood/Flipper GX` 243 MHz) using `devkitPPC` / `libogc`. Renders 24-bit `RGB8_Z24` EFB in 16:9 widescreen (`704×480` BT.601 active window) with 32-bit Write-Gather Pipe color packing, adaptive tessellation, live uncapped `RAW FPS` telemetry, full **Wiimote IR / accelerometer / D-Pad** controls, and clean **Console + Wiimote Power button** shutdown / standby.
* **Nintendo DSi Port (`openlura_dsi.nds`) `[ABANDONED]`:** Dual-screen homebrew build (`devkitARM` + `libnds` + `calico`) rendering the 3D vector face in `4.12` fixed-point on the **bottom touchscreen** (`256×192`, `256×256` `GL_RGB8_A5` Bayer-dithered aura, symmetric round caps) and live telemetry/controls on the **top 2D screen**. Unlocks the **133 MHz ARM9** clock via `isDSiMode()` (**60 FPS** across all 52 emotions); boots on original **Nintendo DS (`67 MHz`)** as well, but **lags** (~35–40 FPS) due to half clock speed and software float.
* **Native Desktop OpenGL Port (`openlura_pc_gl`):** Standalone **GLFW + OpenGL** build with `4× MSAA`, uncapped throughput (**6,400+ FPS**), human-readable `8 Hz` FPS averaging, and a dedicated desktop HUD.

---

## Architecture & Benchmarks

| Target Device | SoC / GPU Hardware | Graphics API | Draw Calls / Frame | Textures | Measured Speed |
| :--- | :--- | :--- | :---: | :---: | :---: |
| **Samsung Galaxy Ace `GT-S5830i`** (2011) | Broadcom `BCM21553` (`ARM11` 832 MHz + `VideoCore IV` 2-QPU @ 120 MHz, `1.92 GFLOPS`) | OpenGL ES 2.0 (`TBDR` + `FP32` QPU) | **3** | **0** | **1,000+ RAW FPS** |
| **Samsung Smart TV `UE43RU7200`** (2019) | Samsung `Muse-L` (`SDP1804` `ARMv7` + `Mali-G51` @ `1920×1080`) | WebGL 1.0 + WASM MVP 1.0 (`2-call batch`) | **2** | **1** (font) | **50–60 FPS** (VSync) |
| **Bare-Metal UEFI (`x86_64`)** | Any `x86_64` PC / VM with UEFI GOP (`1920×1080`) | Freestanding CPU Software Rasterizer (`MMIO GOP`) | **0** (Direct FB) | **0** | **60 FPS** (`rdtsc`-paced) |
| **Nintendo Wii** (2006) | IBM `Broadway` (`729 MHz`) + ATI `Hollywood GX` (`243 MHz`) | Native `libogc` GX Fixed-Function FIFO (`24-bit RGB8 EFB`) | **1** (Immediate) | **2** (font + white) | **60 FPS** (`1,500–2,200+ RAW`) |
| **Nintendo DSi** (2008) *(abandoned)* | `ARM946E-S` (`133 MHz`, no FPU) + DS 3D Engine (`256×192`) | Native `libnds` 3D FIFO (`v16` `4.12` + `GL_RGB8_A5`) | Immediate FIFO | **2** (aura + blush) | **60 FPS** (`70–85 RAW`, lags on 67 MHz DS) |
| **Desktop Linux PC** | Modern x86_64 CPU + OpenGL GPU | Desktop OpenGL + `GLFW` (`4× MSAA`) | **3** | **0** | **6,400+ FPS** |

---

## Controls

| Action | PC Desktop (`openlura_pc_gl`) | Galaxy Ace `GT-S5830i` (`OpenLura-VC-IV.apk`) | Samsung Tizen 5 TV (`OpenLura-Tizen5.wgt`) | Bare-Metal UEFI (`BOOTX64.EFI`) | Nintendo Wii (`openlura_gx.dol`) |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **Previous / Next Emotion** | `Left` / `Right` Arrow keys or click edges | Tap left/right edges (`<` / `>`) or swipe horizontally | `Left` / `Right` D-pad or `Ch-` / `Ch+` | `Left` / `Right` PS/2 Arrow keys | Wiimote `D-Pad Left` / `Right` |
| **Hop / Yawn Gestures** | `Up` / `Down` Arrow keys | Swipe vertically | `Up` / `Down` D-pad or `Green` / `Yellow` buttons | `Up` / `Down` PS/2 Arrow keys | Wiimote `D-Pad Up` / `Down` |
| **Toggle `AUTO` / `MANUAL`** | `Space` key | Double-tap on face | `OK` / `Enter` button (or `0`) | `Space` key | Wiimote `-` (Minus) button |
| **Speak / Random Reaction** | `1` (Speak), `2` (Random reaction) | Tap face to poke / react | `Play/Pause` or `Blue` (`1` Speak), `Pause` (`2` React) | `1` (Speak), `2` (Random reaction) | Wiimote `1` (Speak), `2` (React) |
| **Dizzy (`shaken`)** | `S` key or shake mouse cursor | Physically shake the phone (accelerometer) | `Red` button (or `3` / `S`) | `S` key or shake PS/2 mouse | Physically shake Wiimote (accelerometer) |
| **Pet / Stroke / Eye Tracking** | Click & hold to pet, rub to stroke, move cursor | Touch & hold to pet, rub to stroke, drag | Pointer / Magic Remote drag & hold | PS/2 mouse click & hold / move cursor | Point Wiimote IR cursor + hold `A` |
| **Exit / Reset / Widget** | `Esc` / Close window | Tap widget to cycle all **52 emotions** | `Return` / `Back` button exits app | `Esc` triggers i8042 hardware reset (`0xFE`) | `+` / `HOME` -> HBC; `Power` -> shutdown / standby |

---

### Nintendo DSi (`openlura_dsi.nds`) — Abandoned
> **Status:** The Nintendo DSi port is abandoned and no longer maintained (boots in melonDS, but crashes on real DSi hardware under Unlaunch due to bootloader/`libnds 2.0` + `calico` quirks).

* **Bottom Touchscreen (Stylus):** Direct 1:1 petting, rubbing (triggers Dizzy), gaze tracking, tap poke, and double-tap `AUTO` / `MANUAL` toggle.
* **Top Screen (`Sub 2D Engine`):** Live `FPS` / `RAW FPS`, `S/R/G` microsecond telemetry, vertex count, emotion name (`1/52`–`52/52`), and button legend.
* **Buttons:** `D-Pad Left/Right` (emotions), `D-Pad Up/Down` (hop/yawn), `SELECT` (`AUTO`/`MANUAL`), `A` (speak), `B` (react), `L`/`R` (dizzy), `START` (exit to loader).

## Building

### 1. PC Desktop (`GLFW + OpenGL`)
```sh
make -f Makefile.pc_gl -j$(nproc)
./openlura_pc_gl
```

### 2. Android 2.3.3+ / Broadcom VideoCore IV (`GT-S5830i`)
Requires Android NDK (`r10e` or compatible `armeabi` toolchain) and Android SDK build-tools (`aapt`, `d8`, `zipalign`, `apksigner`):
```sh
make -f Makefile.vc4 OpenLura-VC-IV.apk
adb -d install -r OpenLura-VC-IV.apk
```

### 3. Samsung Tizen 5.0+ TV (`OpenLura-Tizen5.wgt`)
Requires Emscripten (`emsdk` with `em++` and `wasm-opt`), Node.js (`npx esbuild`), `uv` (`cryptography` + `lxml`), and your Samsung Developer certificates (`~/tizen-certs/author.p12` and `distributor.p12` signed for your TV's DUID):
```sh
make -f Makefile.tizen
# Packages dist_tizen/ and signs OpenLura-Tizen5.wgt using sign_wgt.py (no Tizen Studio required).
# Install OpenLura-Tizen5.wgt to your TV via Apps2Samsung or sdb install OpenLura-Tizen5.wgt
```

### 4. Bare-Metal UEFI (`x86_64` GOP)
Requires `x86_64-w64-mingw32-g++` (`-Wl,--subsystem,10 -e efi_main` freestanding PE32+ EFI target), `sfdisk`, and `mtools` (`mformat`, `mmd`, `mcopy`) to package a 64 MB GPT EFI System Partition image (`openlura-uefi.img`) with zero EDK2/GNU-EFI dependencies:
```sh
make -f Makefile.uefi
# Produces standalone BOOTX64.EFI and bootable GPT disk image openlura-uefi.img (with \EFI\BOOT\BOOTX64.EFI + startup.nsh).
# Boot directly in QEMU + OVMF (auto-detects OVMF firmware and /dev/kvm):
make -f Makefile.uefi qemu
```

### 5. Nintendo Wii (`devkitPPC` + `libogc` GX)
Requires `devkitPro` (`devkitPPC` and `libogc`) with `DEVKITPRO` exported:
```sh
make -f Makefile.wii -j$(nproc)
# Produces openlura_gx.dol ready for Homebrew Channel on real Wii hardware or Dolphin Emulator.
```

### 6. Nintendo DSi (`devkitARM` + `libnds`) `[ABANDONED]`
Requires `devkitPro` (`nds-dev`: `devkitARM`, `libnds`, `calico`, `ndstool`) with `DEVKITPRO` exported:
```sh
make -f Makefile.nds -j$(nproc)
# Produces openlura_dsi.nds for Nintendo DSi (TWiLight Menu++ / Unlaunch @ 133 MHz, 60 FPS).
# Note: Boots on original Nintendo DS (67 MHz) as well, but lags due to half CPU clock and software float.
```
