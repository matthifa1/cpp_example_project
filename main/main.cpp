#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "esp_log.h"
#include "nvs_flash.h"

#include "uart_handler.hpp"
#include "sd_reader.hpp"
#include "file_sender.hpp"

static const char* TAG = "Main";

// ─────────────────────────────────────────────────────────────────────────────
// Task layout
//
//   Core 0  (PRO_CPU)
//     uart_isr_mon  [prio 5]  — latency-sensitive; wakes on every UART IRQ
//     uart_rx       [prio 4]  — drains RX ring-buffer, parses commands
//
//   Core 1  (APP_CPU)
//     sd_reader     [prio 3]  — blocks on start_sem, does SD I/O
//     file_sender   [prio 3]  — blocks on file_ready_sem, streams UART TX
//
// Semaphore flow:
//   [UART HW IRQ] → event_queue → isrMonitorTask
//                                      │ data_sem
//                                      ▼
//                               receiveTask
//                                      │ start_transfer_sem  (on "START\n")
//                                      ▼
//                               SdReader::task
//                                      │ file_ready_sem  (after readFile)
//                                      ▼
//                               FileSender::task  ──► UART TX
// ─────────────────────────────────────────────────────────────────────────────

extern "C" void app_main() {
    // NVS init is required by the Wi-Fi / BT drivers that may be activated
    // later.  Erase and reinitialise if the stored data is incompatible.
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES ||
        err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);

    // ── Shared synchronisation primitives ────────────────────────────────────
    // Declared static so they outlive app_main's stack frame.
    static SemaphoreHandle_t start_transfer_sem = xSemaphoreCreateBinary();
    static SemaphoreHandle_t file_ready_sem     = xSemaphoreCreateBinary();
    configASSERT(start_transfer_sem);
    configASSERT(file_ready_sem);

    // ── Shared data buffer (written by SdReader, read by FileSender) ─────────
    static FileBuffer file_buf{};

    // ── Module instances ─────────────────────────────────────────────────────
    static UartHandler  uart_handler(start_transfer_sem);
    static SdReader     sd_reader(start_transfer_sem, file_ready_sem, &file_buf);
    static FileSender   file_sender(file_ready_sem, &file_buf, &uart_handler);

    // ── Peripheral init ───────────────────────────────────────────────────────
    if (!uart_handler.init()) {
        ESP_LOGE(TAG, "UART init failed — halting");
        return;
    }

    // ── Task creation ─────────────────────────────────────────────────────────
    // Core 0: UART ISR monitor — highest priority, must never miss an event.
    xTaskCreatePinnedToCore(UartHandler::isrMonitorTask,
                            "uart_isr_mon",
                            3072,
                            &uart_handler,
                            5,
                            nullptr,
                            0);

    // Core 0: UART receive — parses commands and gives start_transfer_sem.
    xTaskCreatePinnedToCore(UartHandler::receiveTask,
                            "uart_rx",
                            4096,
                            &uart_handler,
                            4,
                            nullptr,
                            0);

    // Core 1: SD reader — waits for start_transfer_sem, reads file to PSRAM.
    xTaskCreatePinnedToCore(SdReader::task,
                            "sd_reader",
                            4096,
                            &sd_reader,
                            3,
                            nullptr,
                            1);

    // Core 1: File sender — waits for file_ready_sem, streams file over UART.
    xTaskCreatePinnedToCore(FileSender::task,
                            "file_sender",
                            4096,
                            &file_sender,
                            3,
                            nullptr,
                            1);

    ESP_LOGI(TAG, "All tasks created.  Send \"START\\n\" over UART%d to begin.",
             static_cast<int>(UartHandler::UART_PORT));

    // app_main may return; the tasks above run independently on the scheduler.
}
