#include "uart_handler.hpp"

#include <cstring>

#include "esp_log.h"

static const char* TAG = "UartHandler";

// ─────────────────────────────────────────────────────────────────────────────

UartHandler::UartHandler(SemaphoreHandle_t start_transfer_sem)
    : start_transfer_sem_(start_transfer_sem) {}

UartHandler::~UartHandler() {
    uart_driver_delete(UART_PORT);
    if (data_sem_) vSemaphoreDelete(data_sem_);
}

bool UartHandler::init() {
    data_sem_ = xSemaphoreCreateBinary();
    if (!data_sem_) {
        ESP_LOGE(TAG, "Failed to create data semaphore");
        return false;
    }

    uart_config_t cfg = {};
    cfg.baud_rate  = BAUD_RATE;
    cfg.data_bits  = UART_DATA_8_BITS;
    cfg.parity     = UART_PARITY_DISABLE;
    cfg.stop_bits  = UART_STOP_BITS_1;
    cfg.flow_ctrl  = UART_HW_FLOWCTRL_DISABLE;
    cfg.source_clk = UART_SCLK_DEFAULT;

    ESP_ERROR_CHECK(uart_param_config(UART_PORT, &cfg));
    ESP_ERROR_CHECK(uart_set_pin(UART_PORT,
                                 TX_PIN, RX_PIN,
                                 UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));
    ESP_ERROR_CHECK(uart_driver_install(UART_PORT,
                                        RX_BUF_SIZE, TX_BUF_SIZE,
                                        EVT_QUEUE_SZ, &event_queue_, 0));

    ESP_LOGI(TAG, "UART%d ready — TX:GPIO%d  RX:GPIO%d  %d baud",
             static_cast<int>(UART_PORT), TX_PIN, RX_PIN, BAUD_RATE);
    return true;
}

void UartHandler::send(const uint8_t* data, size_t len) {
    uart_write_bytes(UART_PORT, reinterpret_cast<const char*>(data), len);
}

void UartHandler::sendStr(const char* str) {
    uart_write_bytes(UART_PORT, str, strlen(str));
}

// ─────────────────────────────────────────────────────────────────────────────
// isrMonitorTask
//
// The ESP-IDF UART driver feeds a FreeRTOS queue from its interrupt handler.
// This task drains that queue and gives data_sem_ on each UART_DATA event,
// forming the clean ISR ↔ task boundary the application expects.
// ─────────────────────────────────────────────────────────────────────────────
void UartHandler::isrMonitorTask(void* arg) {
    UartHandler*        self = static_cast<UartHandler*>(arg);
    uart_event_t event;

    while (true) {
        if (xQueueReceive(self->event_queue_, &event, portMAX_DELAY) != pdTRUE) {
            continue;
        }

        switch (event.type) {
            case UART_DATA:
                // New bytes have arrived — wake the receive task.
                xSemaphoreGive(self->data_sem_);
                break;

            case UART_FIFO_OVF:
                ESP_LOGW(TAG, "FIFO overflow — flushing");
                uart_flush_input(UART_PORT);
                xQueueReset(self->event_queue_);
                break;

            case UART_BUFFER_FULL:
                ESP_LOGW(TAG, "Ring buffer full — flushing");
                uart_flush_input(UART_PORT);
                xQueueReset(self->event_queue_);
                break;

            case UART_BREAK:
                ESP_LOGW(TAG, "Break detected");
                break;

            default:
                break;
        }
    }
}

// ─────────────────────────────────────────────────────────────────────────────
// receiveTask
//
// Blocks on data_sem_ (given by isrMonitorTask when the UART interrupt fires).
// Drains whatever bytes are in the RX ring-buffer and checks for the ASCII
// command "START\n" to kick off a file transfer.
// ─────────────────────────────────────────────────────────────────────────────
void UartHandler::receiveTask(void* arg) {
    UartHandler* self = static_cast<UartHandler*>(arg);

    // Static buffer is fine: only one receiveTask instance runs at a time.
    static uint8_t rx_buf[RX_BUF_SIZE];

    while (true) {
        // Wait for isrMonitorTask to signal that data is available.
        if (xSemaphoreTake(self->data_sem_, portMAX_DELAY) != pdTRUE) {
            continue;
        }

        // Read with a short timeout to catch any bytes still arriving.
        int len = uart_read_bytes(UART_PORT, rx_buf,
                                  sizeof(rx_buf) - 1,
                                  pdMS_TO_TICKS(20));
        if (len <= 0) continue;

        rx_buf[len] = '\0';
        ESP_LOGI(TAG, "RX %d bytes: %s", len, rx_buf);

        // Simple command dispatcher — extend as needed.
        if (strstr(reinterpret_cast<const char*>(rx_buf), "START") != nullptr) {
            ESP_LOGI(TAG, "START command received — triggering SD read");
            xSemaphoreGive(self->start_transfer_sem_);
        }
    }
}
