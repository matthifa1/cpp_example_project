#pragma once

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

class UartHandler;
struct FileBuffer;

// ─────────────────────────────────────────────────────────────────────────────
// FileSender
//
// Blocks on file_ready_sem (given by SdReader after a successful file read),
// then transmits the entire FileBuffer over UART in CHUNK_SIZE byte chunks,
// yielding between chunks so the scheduler can run other tasks.
// ─────────────────────────────────────────────────────────────────────────────
class FileSender {
public:
    static constexpr size_t CHUNK_SIZE      = 512;
    static constexpr int    CHUNK_DELAY_MS  = 5;   // yield between chunks

    FileSender(SemaphoreHandle_t file_ready_sem,
               const FileBuffer* buf,
               UartHandler*      uart);

    // FreeRTOS task entry point — pass a FileSender* as pvParameters.
    static void task(void* arg);

private:
    void sendBuffer() const;

    SemaphoreHandle_t file_ready_sem_{nullptr};
    const FileBuffer* buf_{nullptr};
    UartHandler*      uart_{nullptr};
};
