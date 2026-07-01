#include "file_sender.hpp"

#include "sd_reader.hpp"
#include "uart_handler.hpp"
#include "esp_log.h"

static const char* TAG = "FileSender";

// ─────────────────────────────────────────────────────────────────────────────

FileSender::FileSender(SemaphoreHandle_t file_ready_sem,
                       const FileBuffer* buf,
                       UartHandler*      uart)
    : file_ready_sem_(file_ready_sem), buf_(buf), uart_(uart) {}

void FileSender::sendBuffer() const {
    if (!buf_->data || buf_->size == 0) {
        ESP_LOGW(TAG, "Buffer empty — nothing to send");
        return;
    }

    ESP_LOGI(TAG, "Sending %zu bytes over UART in %zu-byte chunks",
             buf_->size, CHUNK_SIZE);

    size_t offset = 0;
    while (offset < buf_->size) {
        const size_t remaining = buf_->size - offset;
        const size_t chunk     = (remaining < CHUNK_SIZE) ? remaining : CHUNK_SIZE;

        uart_->send(buf_->data + offset, chunk);
        offset += chunk;

        // Yield between chunks so the UART TX FIFO drains and other tasks run.
        vTaskDelay(pdMS_TO_TICKS(CHUNK_DELAY_MS));
    }

    ESP_LOGI(TAG, "Transfer complete (%zu bytes)", buf_->size);
}

// ─────────────────────────────────────────────────────────────────────────────
// task
//
// Waits for SdReader to signal file_ready_sem, then sends the entire
// FileBuffer.  Loops so subsequent transfers (after new START commands) work
// without restarting the task.
// ─────────────────────────────────────────────────────────────────────────────
void FileSender::task(void* arg) {
    auto* self = static_cast<FileSender*>(arg);

    while (true) {
        xSemaphoreTake(self->file_ready_sem_, portMAX_DELAY);
        self->sendBuffer();
    }
}
