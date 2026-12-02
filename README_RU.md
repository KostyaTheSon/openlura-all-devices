<div align="center">

# OpenLura for All Devices

**Аппаратно-симпатический движок векторной анимации и пружинной физики — от 120 МГц Broadcom VideoCore IV (2011) и Bare-Metal UEFI до современного десктопного OpenGL**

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
* **Bare-Metal UEFI порт (`BOOTX64.EFI` / `openlura-uefi.img`):** Автономное `x86_64` UEFI-приложение, вызывающее `ExitBootServices` для полного захвата железа **без ОС** и без зависимости от EDK2/GNU-EFI (`source/uefi/uefi_libc.cpp`). Вручную включает FPU и SSE через регистры `CR0`/`CR4`, калибрует тайминг кадров через `rdtsc`, растеризует напрямую в линейный GOP-фреймбуфер (`1920×1080` с учётом `PixelsPerScanLine`) и опрашивает порты контроллера i8042 для PS/2 клавиатуры и мыши (`source/uefi/ps2_input.h`).
* **Порт для Nintendo Wii GX (`openlura_gx.dol`):** Нативная homebrew-сборка для **Nintendo Wii** (`Broadway` PowerPC 729 МГц + `Hollywood/Flipper GX` 243 МГц) на базе `devkitPPC` / `libogc`. Рендерит 24-битный `RGB8_Z24` EFB в 16:9 (`704×480` BT.601) с 32-битной упаковкой цветов в Write-Gather Pipe, адаптивной тесселяцией, счётчиком безлимитного `RAW FPS`, полным управлением **Wiimote IR / акселерометром / крестовиной** и корректным выключением по **кнопке Power на консоли и Wiimote** (выключение или режим ожидания WiiConnect24).
* **Порт для Nintendo DSi (`openlura_dsi.nds`) `[ЗАБРОШЕН / ABANDONED]`:** Двухэкранная homebrew-сборка (`devkitARM` + `libnds` + `calico`), выводящая 3D-векторное лицо в фиксированной точке `4.12` на **нижний тачскрин** (`256×192`, `256×256` `GL_RGB8_A5` аура с дизерингом Байера, симметричные скругления концов линий) и живую телеметрию/управление на **верхний 2D-экран**. Разблокирует частоту **133 МГц ARM9** через `isDSiMode()` (**60 FPS** во всех 52 эмоциях); запускается и на обычной **Nintendo DS (`67 МГц`)**, но **тормозит** (~35–40 FPS) из-за вдвое меньшей частоты и отсутствия FPU.
* **Нативный десктопный OpenGL-порт (`openlura_pc_gl`):** Самостоятельная сборка на **GLFW + OpenGL** с `4× MSAA`, безлимитным рендером (**6 400+ FPS**), читаемым счётчиком кадров (`8 Гц`) и собственным десктопным HUD.

---

## Архитектура и бенчмарки

| Устройство | SoC / Графический чип | Графический API | Draw Calls / кадр | Текстуры | Реальная скорость |
| :--- | :--- | :--- | :---: | :---: | :---: |
| **Samsung Galaxy Ace `GT-S5830i`** (2011) | Broadcom `BCM21553` (`ARM11` 832 МГц + `VideoCore IV` 2-QPU @ 120 МГц, `1.92 GFLOPS`) | OpenGL ES 2.0 (`TBDR` + `FP32` QPU) | **3** | **0** | **1,000+ RAW FPS** |
| **Телевизор Samsung `UE43RU7200`** (2019) | Samsung `Muse-L` (`SDP1804` `ARMv7` + `Mali-G51` @ `1920×1080`) | WebGL 1.0 + WASM MVP 1.0 (`2-call batch`) | **2** | **1** (шрифт) | **50–60 FPS** (VSync) |
| **Bare-Metal UEFI (`x86_64`)** | Любой `x86_64` ПК / VM с UEFI GOP (`1920×1080`) | Автономный CPU софт-растеризатор (`MMIO GOP`) | **0** (прямой FB) | **0** | **60 FPS** (по `rdtsc`) |
| **Nintendo Wii** (2006) | IBM `Broadway` (`729 МГц`) + ATI `Hollywood GX` (`243 МГц`) | Нативный `libogc` GX Fixed-Function FIFO (`24-bit RGB8 EFB`) | **1** (Immediate) | **2** (шрифт + белый) | **60 FPS** (`1 500–2 200+ RAW`) |
| **Nintendo DSi** (2008) *(заброшен)* | `ARM946E-S` (`133 МГц`, без FPU) + DS 3D Engine (`256×192`) | Нативный `libnds` 3D FIFO (`v16` `4.12` + `GL_RGB8_A5`) | Immediate FIFO | **2** (аура + румянец) | **60 FPS** (`70–85 RAW`, на 67 МГц DS тормозит) |
| **Десктопный ПК (Linux)** | Современный x86_64 CPU + OpenGL GPU | Desktop OpenGL + `GLFW` (`4× MSAA`) | **3** | **0** | **6 400+ FPS** |

---

## Управление

| Действие | ПК (`openlura_pc_gl`) | Galaxy Ace `GT-S5830i` (`OpenLura-VC-IV.apk`) | Телевизор Samsung Tizen 5 (`OpenLura-Tizen5.wgt`) | Bare-Metal UEFI (`BOOTX64.EFI`) | Nintendo Wii (`openlura_gx.dol`) |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **Предыдущая / следующая эмоция** | Стрелки `Left` / `Right` или клик по краям окна | Нажатие на левый/правый край (`<` / `>`) или горизонтальный свайп | Кнопки пульта `Влево` / `Вправо` или `Ch-` / `Ch+` | PS/2 стрелки `Left` / `Right` | Крестовина Wiimote `Влево` / `Вправо` |
| **Жесты (прыжок / зевок)** | Стрелки `Up` / `Down` | Вертикальный свайп | Кнопки `Вверх` / `Вниз` или `Зелёная` / `Жёлтая` | PS/2 стрелки `Up` / `Down` | Крестовина Wiimote `Вверх` / `Вниз` |
| **Режим `AUTO` / `MANUAL`** | Клавиша `Space` | Двойной тап по лицу | Кнопка `OK` / `Enter` (или `0`) | Клавиша `Space` | Кнопка Wiimote `-` (Minus) |
| **Речь / случайная реакция** | `1` (Речь), `2` (Случайная реакция) | Тап по лицу (тычок / реакция) | `Play/Pause` или `Синяя` (`1` Речь), `Pause` (`2` Реакция) | `1` (Речь), `2` (Случайная реакция) | Кнопки Wiimote `1` (Речь), `2` (Реакция) |
| **Головокружение (`shaken`)** | Клавиша `S` или потряхивание курсором мыши | Физически встряхнуть телефон (акселерометр) | `Красная` кнопка (или `3` / `S`) | Клавиша `S` или тряска PS/2 мыши | Физически встряхнуть Wiimote (акселерометр) |
| **Погладить / следить глазами** | Зажать кнопку мыши, поводить, двигать курсор | Удерживать палец, потереть, вести пальцем | Указка пульта / мышь | Зажать и водить PS/2 мышью | Навести IR-указку Wiimote + зажать `A` |
| **Выход / Сброс / Виджет** | `Esc` / Закрыть окно | Нажатие на виджет листает все **52 эмоции** | Кнопка `Return` / `Назад` закрывает приложение | `Esc` (аппаратный сброс i8042 `0xFE`) | `+` / `HOME` -> HBC; `Power` -> выключение / ожидание |

---

### Nintendo DSi (`openlura_dsi.nds`) — Заброшен (Abandoned)
> **Статус:** Порт под Nintendo DSi заброшен и больше не поддерживается (работает только в эмуляторе melonDS; на реальном железе DSi под Unlaunch падает из-за особенностей загрузчика и `libnds 2.0` / `calico`).

* **Нижний тачскрин (стилус):** Прямое поглаживание 1:1, потирание (вызывает головокружение), слежение взглядом, тычок и двойной тап (`AUTO` / `MANUAL`).
* **Верхний экран (`Sub 2D Engine`):** Живые счётчики `FPS` / `RAW FPS`, тайминги `S/R/G` в микросекундах, число вершин, название эмоции (`1/52`–`52/52`) и подсказки кнопок.
* **Кнопки:** `D-Pad Влево/Вправо` (эмоции), `D-Pad Вверх/Вниз` (прыжок/зевок), `SELECT` (`AUTO`/`MANUAL`), `A` (речь), `B` (реакция), `L`/`R` (головокружение), `START` (выход в загрузчик).

## Сборка

### 1. Десктопный ПК (`GLFW + OpenGL`)
```sh
make -f Makefile.pc_gl -j$(nproc)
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

### 4. Bare-Metal UEFI (`x86_64` GOP)
Требуется `x86_64-w64-mingw32-g++` (сборка PE32+ EFI без стандартной библиотеки с `-Wl,--subsystem,10 -e efi_main`), `sfdisk` и `mtools` (`mformat`, `mmd`, `mcopy`) для упаковки загрузочного 64 МБ GPT-образа (`openlura-uefi.img`) без EDK2/GNU-EFI:
```sh
make -f Makefile.uefi
# Собирает автономный BOOTX64.EFI и загрузочный GPT-образ openlura-uefi.img (с \EFI\BOOT\BOOTX64.EFI + startup.nsh).
# Запуск напрямую в QEMU + OVMF (автопоиск прошивки OVMF и /dev/kvm):
make -f Makefile.uefi qemu
```

### 5. Nintendo Wii (`devkitPPC` + `libogc` GX)
Требуется установленный `devkitPro` (`devkitPPC` и `libogc`) с переменной окружения `DEVKITPRO`:
```sh
make -f Makefile.wii -j$(nproc)
# Собирает openlura_gx.dol для запуска через Homebrew Channel на реальной Wii или в эмуляторе Dolphin.
```

### 6. Nintendo DSi (`devkitARM` + `libnds`) `[ЗАБРОШЕН]`
Требуется установленный `devkitPro` (`nds-dev`: `devkitARM`, `libnds`, `calico`, `ndstool`) с переменной окружения `DEVKITPRO`:
```sh
make -f Makefile.nds -j$(nproc)
# Собирает openlura_dsi.nds для Nintendo DSi (TWiLight Menu++ / Unlaunch @ 133 MHz, 60 FPS).
# Примечание: ROM запускается и на обычной Nintendo DS (67 МГц), но там тормозит из-за вдвое меньшей частоты CPU.
```
