#pragma once

#include <cstdint>
#include <cstddef>

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

// ─────────────────────────────────────────────────────────────────────────────
// FileBuffer
//
// Holds a PSRAM-allocated byte buffer.  Written by SdReader, read by
// FileSender.  Synchronisation is provided by the file_ready_sem that
// SdReader gives after a successful read and FileSender takes before sending.
// ─────────────────────────────────────────────────────────────────────────────
struct FileBuffer {
    uint8_t* data{nullptr};
    size_t   size{0};
};

// ─────────────────────────────────────────────────────────────────────────────
// SdReader
//
// Mounts a FAT-formatted SD card via SPI, then — each time start_sem is
// taken — reads FILE_PATH into a PSRAM buffer and gives file_ready_sem.
//
// SPI wiring (VSPI / SPI3):
//   MOSI → GPIO 23   MISO → GPIO 19   CLK → GPIO 18   CS → GPIO 5
// ─────────────────────────────────────────────────────────────────────────────
class SdReader {
public:
    static constexpr int         SPI_MOSI    = 23;
    static constexpr int         SPI_MISO    = 19;
    static constexpr int         SPI_CLK     = 18;
    static constexpr int         SPI_CS      = 5;
    static constexpr const char* MOUNT_POINT = "/sdcard";
    static constexpr const char* FILE_PATH   = "/sdcard/data.bin";

    SdReader(SemaphoreHandle_t start_sem,
             SemaphoreHandle_t file_ready_sem,
             FileBuffer*       buf);
    ~SdReader();

    // FreeRTOS task entry point — pass a SdReader* as pvParameters.
    static void task(void* arg);

private:
    bool mount();
    void unmount();
    bool readFile();

    SemaphoreHandle_t start_sem_{nullptr};
    SemaphoreHandle_t file_ready_sem_{nullptr};
    FileBuffer*       buf_{nullptr};
    bool              mounted_{false};
};
