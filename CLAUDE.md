# ESP32 Project — Claude Code Guide

## Project Overview

Firmware for the **ESP32-WROVER-E** module using ESP-IDF v6.0, written in **C++** with **FreeRTOS**.

## Toolchain & Environment

- **Framework**: ESP-IDF v6.0 (`C:\esp\v6.0\esp-idf`)
- **Target chip**: `esp32` (ESP32-WROVER-E)
- **Language**: C++17 (with C for ESP-IDF headers)
- **RTOS**: FreeRTOS (bundled with ESP-IDF)

### Environment setup (run once per terminal session)

```powershell
# PowerShell
C:\esp\v6.0\esp-idf\export.ps1
```

## Build & Flash Commands

```powershell
# Configure target (first time or after sdkconfig changes)
idf.py set-target esp32

# Build
idf.py build

# Flash and monitor (adjust COM port)
idf.py -p COMx flash monitor

# Monitor only
idf.py -p COMx monitor

# Clean build
idf.py fullclean
```

## Project Structure

```
updater_claude/
├── main/
│   ├── CMakeLists.txt
│   ├── main.cpp          # app_main entry point
│   └── ...
├── components/           # custom components
├── CMakeLists.txt        # top-level CMake
├── sdkconfig             # generated config (do not hand-edit)
└── CLAUDE.md
```

## C++ Conventions

- Entry point is `extern "C" void app_main()` in `main/main.cpp`
- Wrap all ESP-IDF C headers in `extern "C" {}` blocks when included from `.cpp` files (ESP-IDF headers typically handle this already via `__cplusplus` guards, but verify for custom or third-party headers)
- Prefer `static` task functions or class methods as FreeRTOS task bodies
- Use `configASSERT()` for invariant checks, not C++ exceptions (exceptions are disabled by default in ESP-IDF)
- Stack sizes are in **bytes** in ESP-IDF (not words)

## FreeRTOS Guidelines

- Create tasks with `xTaskCreatePinnedToCore()` to pin to PRO_CPU (0) or APP_CPU (1)
- Minimum usable stack: 2048 bytes; most tasks need 4096+
- Use `vTaskDelay(pdMS_TO_TICKS(ms))` — never raw tick counts
- Prefer `SemaphoreHandle_t` / `QueueHandle_t` over bare shared variables
- Delete tasks with `vTaskDelete(NULL)` at the end of the task function if they are not infinite loops

## ESP32-WROVER-E Specifics

- **Flash**: 4 MB (default); external PSRAM: 8 MB (SPIRAM)
- Enable PSRAM in menuconfig: `Component config → ESP PSRAM → Support for external PSRAM`
- Use `heap_caps_malloc(size, MALLOC_CAP_SPIRAM)` for large PSRAM allocations
- JTAG pins (GPIO 12–15) conflict with PSRAM on WROVER — avoid using them as GPIO when PSRAM is enabled
- Crystal: 40 MHz

## sdkconfig Key Settings

| Setting | Recommended value |
|---|---|
| `CONFIG_IDF_TARGET` | `esp32` |
| `CONFIG_FREERTOS_HZ` | `1000` (1 ms tick) |
| `CONFIG_ESP_SPIRAM_SUPPORT` | `y` |
| `CONFIG_COMPILER_CXX_EXCEPTIONS` | `n` (default) |
| `CONFIG_COMPILER_CXX_RTTI` | `n` (default) |

## Partition Table

Default `single_factory_no_ota` partition table is fine for initial development. Switch to `factory_two_ota` when OTA update support is needed.

## Logging

Use `ESP_LOGI/W/E/D` macros with a component tag:

```cpp
static const char* TAG = "my_component";
ESP_LOGI(TAG, "Value: %d", value);
```

Log level is controlled at runtime via `esp_log_level_set()` and at compile time via `CONFIG_LOG_DEFAULT_LEVEL`.

## Common Pitfalls

- `sdkconfig` is generated — commit it, but do not hand-edit; use `idf.py menuconfig`
- Never call FreeRTOS API before the scheduler starts (i.e., not in global constructors)
- Global C++ constructors run before `app_main` — keep them minimal and free of FreeRTOS/driver calls
- `idf.py build` must be run from a terminal with the IDF environment exported
