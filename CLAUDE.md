# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## What this is

A battery-powered Wi-Fi temperature and humidity sensor. It uses an STM32L010F4 (16 KB flash, 2 KB RAM), a TI HDC3020 sensor and a power-gated Tuya T3-3S Wi-Fi module, and runs on one NiMH AA cell through a TPS61021A boost converter. Six boards are in the field, reporting to the Tuya cloud. The hardware is designed in EasyEDA Pro.

[design/firmware_design.md](design/firmware_design.md) describes what the firmware does and why. Read the relevant section before you change behaviour, and update it in the same change. Section numbers below (§n) refer to that file.

## Where things are

| Path | What |
|---|---|
| `temp_sensor_main/` | The cycle itself: straight-line code with no scheduler or state machine, one job per wake-up (§3) |
| `libs/src/bsp/bsp.h` | The boundary between board-agnostic code and the hardware |
| `libs/src/sensor/`, `battery/`, `report/`, `tuya_link/` | HDC3020 driver; NiMH gauge; report policy and the DP 104 diagnostic record; glue to the Tuya SDK |
| `temp_sensor_STM32L010F4/` | STM32CubeIDE/CubeMX project. `Core/Src/bsp_stm32.c` is the only file that knows what the hardware is |
| `tuya/` | Tuya's vendor MCU SDK (standard protocol v2.6.2, not the low-power one), ported. `protocol.h` holds the DP ids and `MCU_VER` |
| `libs/test/` | Host GoogleTest suite. `mocks/` fakes the board (`bsp_mock.c`) and the vendor SDK (`tuya_sdk_mock.c`) |
| `design/todo.md` | Open work items, plus the hardware and manual checks still to do. Done items move to `design/archive/todo_done.md` |
| `easyeda/` | Schematic and PCB (`P1.schdoc`, `PCB1.pcbdoc`) and their readable exports (`*.sch.txt`, `*.pcb.txt`). `review-notes.md` lists settled review items |
| `docs/` | One English digest (`*.md`) per component datasheet. The PDFs are untracked; `manifest.json` lists them and `docs/README.md` explains how to get them |
| `tools/tuya_logs/` | Fetches DP reports from the Tuya cloud into `notes/tuya_logs/*.csv`. The cloud keeps 7 days, so run it at least weekly |
| `notes/` | Personal working files, untracked by default (add one with `git add -f`). `field_run_status.txt` is the state of the boards in the field |

`fp-lib-table`, `sym-lib-table` and `water_tank.pretty/` at the root come from the first KiCad version of the board (2025-05). The current design is in `easyeda/`.

## Commands

Run the `.bat` scripts from PowerShell or cmd, **not Git Bash**. Git Bash's MSYS environment leaks into the pinned MSYS2 UCRT64 toolchain, and every link step fails with `ld returned 116`.

- **Host tests** (configures on first use, builds, runs everything): `libs\build_and_test.bat`
- **One test or suite**: `libs\build_and_test.bat <ctest -R regex>`, for example `libs\build_and_test.bat BatteryTest`. Suites: `TempSensorMainTest`, `BatteryTest`, `ReportPolicyTest`, `ReportPolicyRulesTest`, `Hdc3020Test`, `DiagRecordTest`, `ButtonDebounceTest`.
- **Firmware, Debug config** (headless STM32CubeIDE 1.16.1): `build_firmware.bat`. Output goes to `temp_sensor_STM32L010F4\Debug\`. Release has no script: build `temp_sensor/Release` from the IDE, or pass it to `headless-build.bat -cleanBuild`.
- **tuya_logs**: `py tools\tuya_logs\tuya_logs.py`. Its tests: `py -m unittest discover -s tools\tuya_logs -v`
- **EDA exports**: `python easyeda\eda_review_export.py`. Each export's header holds the sha of the `.schdoc`/`.pcbdoc` it came from; if that doesn't match, regenerate it before you trust it. The script can't see copper fill regions, so its "unrouted" warnings on fill-routed nets are false.

## Rules

### Architecture

- Nothing above `bsp.h` may include `main.h`, a HAL header or a CMSIS header, or name a pin, peripheral handle or register. The firmware and the host tests compile the same files from `libs/src/*` and `temp_sensor_main/`: CubeIDE uses them as linked folders and `libs/CMakeLists.txt` builds them for the tests. Nothing is copied. A new source file there also needs adding to the CMake.
- CubeMX owns `main.c`, `stm32l0xx_it.c` and `stm32l0xx_hal_msp.c`, so edit them only inside `USER CODE` blocks. The LPUART1 and ADC interrupt handlers live in `bsp_stm32.c` on purpose. Don't move them into the generated files. Regenerating from the `.ioc` has broken the UART receive path before, and silently reverted clock, I2C, RTC and EXTI settings (§2).
- Every wait has a deadline. The watchdog is fed inside `Tuya_WaitUntil`, which is safe only because of this (§3).
- Mark every edit to `tuya/` with `PORTED:` and the reason, and list it in the table in §7. Leave the vendor's own compiler warnings alone.

### Flash

- About 100 B of flash is free in Debug and 60 B in Release. After a firmware change, build both configs and check that text + data ≤ 16,384.
- A jump of about 470 B usually means a signed divide pulled in `__divsi3`. Look for it in the map.
- A new feature has to free its room first. The candidates are in §6.

### Every firmware change

- Bump `MCU_VER` in `tuya/protocol.h` and add a row to the version table in §7, in the same commit. It uses semantic versioning:
  - MAJOR when the Tuya product or app has to change too.
  - MINOR for new or different behaviour.
  - PATCH for a fix.
  Changes to comments, tests or docs alone don't bump it.
- When a todo item is done, update `firmware_design.md` and move the item to `design/archive/todo_done.md`.
- A new or changed DP needs the Tuya platform updated as well. Re-pair any board that was paired before the DP existed before flashing it, or its module refuses the whole report.
- Commit subjects say what the device now does, with the version in parentheses for firmware changes, for example `Average the battery gauge and let it only go down (1.1.0)`.

### Tests

- Write tests as tables, so each input's expected output is visible at a glance. Check a new test by deliberately breaking the code it covers.
- Time in the mock board only moves when something on the device would take time (`BSP_GetTimeMs()`). Tests never wait in real time, and every timeout that expires was chosen by the test.

### Files

- The sources use CRLF line endings. Git Bash `sed -i` rewrites them as LF, so use the Edit tool or Python with `newline=''`.
- Never commit `tools/tuya_logs/config.json` (cloud credentials) or datasheet PDFs.
- A datasheet digest in `docs/` describes only the part. Why it was chosen and how it is wired belong in `design/` or `easyeda/review-notes.md`.
- `easyeda/review-notes.md` lists only items that were checked and found correct. Open defects don't go there.
