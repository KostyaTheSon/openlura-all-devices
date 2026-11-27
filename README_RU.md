# OpenLura for All Devices (`GT-S5830i` VideoCore IV и PC GLFW OpenGL)

Мультиплатформенный порт **OpenLura** на C++11 / C++17 с чистым общим ядром (`source/core/`) без прослоек и шимов и отдельными бэкендами рендера и UI под каждую платформу:

* **Samsung Galaxy Ace `GT-S5830i` (`Makefile.vc4` → `OpenLura-VC-IV.apk`):** Аппаратно-ориентированный порт на **OpenGL ES 2.0** для платформы `Broadcom BCM21553 ThunderbirdEDN31` (Android 2.3.6, `NativeActivity`) в нативном разрешении **320×480** (**500–800 RAW FPS**, ~206 КБ APK).
* **PC Desktop (`Makefile.pc_gl` → `openlura_pc_gl`):** Нативная сборка на **GLFW + OpenGL** с 4× MSAA, адаптивным десктопным масштабированием лица, собственным десктопным HUD и управлением мышью и клавиатурой.

---

## Подтверждённое железо и драйвер GLES (`GT-S5830i`)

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

### Вывод `glGetString(...)`
```text
GL_VENDOR   : Broadcom
GL_RENDERER : VideoCore IV HW
GL_VERSION  : OpenGL ES 2.0
Viewport    : 320x480 (нативное 1:1, проекция UI 640x960 / 960x640)
```

* **Процессор:** 832 МГц ARM1136J-S (`0xb36` r1p5, одноядерный in-order, VFPv2, Jazelle, **без NEON**, кэш 16 КБ I / 16 КБ D)
* **Графика:** Broadcom VideoCore IV (**1 слайс, 2 QPU, 1 TMU** — 32 векторных канала `FP32` с dual-issue ALU `add + mul` и аппаратным `SFU`, `1.92 GFLOPS` @ 120 МГц)
* **Архитектура GPU:** Tile-Based Deferred Renderer (`TBDR` — `VCM/VCD` → `VPM` → `QPU` → `PTB` → накристальный тайловый буфер `TLB`)

---

## Архитектура и платформенные оптимизации

1. **Чистое общее ядро (`source/core/`):**
   * Содержит физику пружин, **все 52 эмоцию в интерактивной рулетке (`1/52` – `52/52`, включая кастомную `fumo` / `ФУМО`, `fearing` / `БОИТСЯ`)**, полностью замкнутые 10-угольные звёзды, скруглённые уголки глаз и разделённые по сборкам UI-патчи (`#ifdef OPENLURA_VC4`).
2. **Шейдерный конвейер VideoCore IV QPU (`source/vc4/`):**
   * **Батчинг кривых Безье на QPU (`kQuadVS`):** Вычисляет все брови, ресницы и скруглённые торцы на **2 QPU** за **1 вызов `glDrawArrays`**.
   * **Батчинг аналитических радиальных градиентов (`kRadVS`):** Отрисовывает ауру и румянец в `FP32` за **1 вызов `glDrawArrays`** при **0 обращений к текстурам**.
   * **Физика частиц на QPU (`kPartVS`):** Рассчитывает гравитацию, волны, орбиты, вращение и затухание для всех 19 форм частиц за **1 вызов `glDrawArrays`** с ранним отсечением мёртвых слотов на уровне биннера `PTB`.
   * **Виджет рабочего стола (`LuraWidgetProvider`):** Программный рендер с `2×` суперсэмплингом (`160×160 → 80×80`) в `AppWidgetProvider`.
3. **Десктопный бэкенд PC GLFW (`source/pc_gl/`):**
   * Кроссплатформенный контекст **GLFW + OpenGL 2.1+** с 4× MSAA, десктопной панелью горячих клавиш (`←/→`, `Space`, `1`, `2`, `S` / встряхивание курсора, поглаживание мышью) и пропорциональным ресайзом окна.

---

## Сборка и запуск

### 1. Android / VideoCore IV (`GT-S5830i`)
Требуется **Android NDK `r10e`** (API 10, `armeabi`) и `aapt` / `d8` / `apksigner`:
```zsh
make -f Makefile.vc4 OpenLura-VC-IV.apk
adb -d install -r OpenLura-VC-IV.apk
adb -d shell am start -n org.openlura.vc4/android.app.NativeActivity
```

### 2. PC Desktop (`GLFW + OpenGL`)
Требуются `g++`, `glfw3` и `OpenGL`:
```zsh
make -f Makefile.pc_gl -j$(nproc)
./openlura_pc_gl
```
