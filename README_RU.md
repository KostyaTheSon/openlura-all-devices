<div align="center">

# OpenLura for All Devices

**Аппаратно-симпатический движок векторной анимации и пружинной физики — от 120 МГц Broadcom VideoCore IV (2011) до современного десктопного OpenGL**

[![Language](https://shields.io)](#архитектура-и-бенчмарки)
[![GPU](https://shields.io)](#архитектура-и-бенчмарки)
[![Performance](https://shields.io)](#архитектура-и-бенчмарки)
[![Desktop FPS](https://shields.io)](#архитектура-и-бенчмарки)
[![Emotions](https://shields.io)](#возможности)
[![APK Size](https://shields.io)](#сборка)

[English](README.md) | [Русский](README_RU.md)

</div>

---

## Витрина

| Десктопный OpenGL (`GLFW + 4× MSAA`) | Samsung Galaxy Ace `GT-S5830i` (`VideoCore IV`) |
| :---: | :---: |
| ![PC OpenGL Preview](docs/preview_pc.png) | ![Galaxy Ace VC4 Preview](docs/preview_vc4.png) |

---

## Возможности

* **Единое ядро без единого шима (`source/core/`):** Чистый C++11 / C++17 движок пружинной физики, тесселятор квадратичных кривых Безье, аналитические радиальные градиенты, встроенный растровый шрифт и единый дисплей-лист (`~3 400` вершин на кадр), собирающийся с `-Wall -Wextra -Wunused` без единого предупреждения.
* **Полные 52 эмоции (`1/52` – `52/52`):** Плавная рулетка выражений лица — включая кастомные **`ФУМО` (`fumo`)** и **`БОИТСЯ` (`fearing`)**, замкнутые 10-угольные звёздочки, сглаженные уголки глаз и эмиттер частиц из 19 форм.
* **Порт под Broadcom VideoCore IV QPU (`OpenLura-VC-IV.apk`):** Оптимизирован под **Samsung Galaxy Ace `GT-S5830i`** (`BCM21553`, 832 МГц ARM1136JF-S без NEON, урезанный 120 МГц 1-slice / 2-QPU / 1-TMU VideoCore IV). Считает геометрию напрямую на 32 векторных каналах `FP32` SIMD за **3 вызова `glDrawArrays`** без единой текстуры, выдавая **1,000+ RAW FPS** в подписанном APK весом **~206 КБ** (`Android 2.3.3+`, API 10).
* **Виджет рабочего стола с 2× суперсэмплингом (`LuraWidgetProvider`):** Интерактивный виджет Android, переключающий по нажатию все **52 эмоции** с рендером в двойном разрешении и сглаживающим даунсэмплингом.
* **Порт для телевизоров Samsung Tizen 5.0+ (`OpenLura-Tizen5.wgt`):** Сборка под **Samsung Smart TV** (протестировано на **UE43RU7200UXRU**, `Tizen 5.0` / Chromium M63 WebView) в нативном **1920×1080** на базе Emscripten, понижения байткода `wasm-opt` до MVP 1.0, транспиляции `esbuild` под ES2017 и собственного батчера WebGL1 на **2 draw call'а** (`source/tizen/tizen_gl_backend.cpp`). Упаковывается и подписывается XML-DSig через `sign_wgt.py` без установки многогигабайтного Tizen Studio.
* **Нативный десктопный OpenGL-порт (`openlura_pc_gl`):** Самостоятельная сборка на **GLFW + OpenGL** с `4× MSAA`, безлимитным рендером (**6 400+ FPS**), читаемым счётчиком кадров (`8 Гц`) и собственным десктопным HUD.

---

## Архитектура и бенчмарки

| Устройство | SoC / Графический чип | Графический API | Draw Calls / кадр | Текстуры | Реальная скорость |
| :--- | :--- | :--- | :---: | :---: | :---: |
| **Samsung Galaxy Ace `GT-S5830i`** (2011) | Broadcom `BCM21553` (`ARM11` 832 МГц + `VideoCore IV` 2-QPU @ 120 МГц, `1.92 GFLOPS`) | OpenGL ES 2.0 (`TBDR` + `FP32` QPU) | **3** | **0** | **1,000+ RAW FPS** |
| **Телевизор Samsung `UE43RU7200`** (2019) | Samsung `Kant-M2` (`ARMv7` + `Mali-G51` @ `1920×1080`) | WebGL 1.0 + WASM MVP 1.0 (`2-call batch`) | **2** | **1** (шрифт) | **50–60 FPS** (VSync) |
| **Десктопный ПК (Linux)** | Современный x86_64 CPU + OpenGL GPU | Desktop OpenGL + `GLFW` (`4× MSAA`) | **3** | **0** | **6 400+ FPS** |

---

## Управление

| Действие | ПК (`openlura_pc_gl`) | Galaxy Ace `GT-S5830i` (`OpenLura-VC-IV.apk`) | Телевизор Samsung Tizen 5 (`OpenLura-Tizen5.wgt`) |
| :--- | :--- | :--- | :--- |
| **Предыдущая / следующая эмоция** | Стрелки `Left` / `Right` или клик по краям окна | Нажатие на левый/правый край (`<` / `>`) или горизонтальный свайп | Кнопки пульта `Влево` / `Вправо` или `Ch-` / `Ch+` |
| **Жесты (прыжок / зевок)** | Стрелки `Up` / `Down` | Вертикальный свайп | Кнопки `Вверх` / `Вниз` или `Зелёная` / `Жёлтая` |
| **Режим `AUTO` / `MANUAL`** | Клавиша `Space` | Двойной тап по лицу | Кнопка `OK` / `Enter` (или `0`) |
| **Речь / случайная реакция** | `1` (Речь), `2` (Случайная реакция) | Тап по лицу (тычок / реакция) | `Play/Pause` или `Синяя` (`1` Речь), `Pause` (`2` Реакция) |
| **Головокружение (`shaken`)** | Клавиша `S` или потряхивание курсором мыши | Физически встряхнуть телефон (акселерометр) | `Красная` кнопка (или `3` / `S`) |
| **Погладить / следить глазами** | Зажать кнопку мыши, поводить, двигать курсор | Удерживать палец, потереть, вести пальцем | Указка пульта / мышь |
| **Выход / Виджет рабочего стола** | `Esc` / Закрыть окно | Нажатие на виджет листает все **52 эмоции** | Кнопка `Return` / `Назад` закрывает приложение |

---

## Сборка

### 1. Десктопный ПК (`GLFW + OpenGL`)
```sh
make -f Makefile.pc_gl -j\$(nproc)
./openlura_pc_gl
```

### 2. Android 2.3.3+ / Broadcom VideoCore IV (`GT-S5830i`)
Требуется Android NDK (`r10e` или совместимый тулчейн `armeabi`) и Android SDK build-tools (`aapt`, `d8`, `zipalign`, `apksigner`):
```sh
make -f Makefile.vc4 OpenLura-VC-IV.apk
adb -d install -r OpenLura-VC-IV.apk
```

### 3. Телевизоры Samsung Tizen 5.0+ (`OpenLura-Tizen5.wgt`)
Требуется Emscripten (`emsdk` с `em++` и `wasm-opt`), Node.js (`npx esbuild`), `uv` (`cryptography` + `lxml`) и сертификаты разработчика Samsung (`~/tizen-certs/author.p12` и `distributor.p12`, выпущенные под DUID телевизора):
```sh
make -f Makefile.tizen
# Упаковывает dist_tizen/ и подписывает OpenLura-Tizen5.wgt через sign_wgt.py (без установки Tizen Studio).
# Установка OpenLura-Tizen5.wgt на ТВ через Apps2Samsung или sdb install OpenLura-Tizen5.wgt
```

- **Bare-Metal UEFI (`x86_64` GOP):** Автономный `BOOTX64.EFI` и GPT-образ (`openlura-uefi.img`) в `1920x1080`, работающий прямо поверх прошивки UEFI BIOS без операционной системы (`Makefile.uefi`).
