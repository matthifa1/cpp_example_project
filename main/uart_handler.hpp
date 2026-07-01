#pragma once

#include <cstdint>
#include <cstddef>

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/queue.h"
#include "driver/uart.h"
#include "driver/gpio.h"

// ─────────────────────────────────────────────────────────────────────────────
// UartHandler
//
// Owns the ESP-IDF UART driver for UART_NUM_2 and exposes two FreeRTOS tasks:
//
//   isrMonitorTask  – waits on the internal UART event queue (which is fed by
//                     the hardware interrupt) and gives uart_data_sem whenever
//                     new data arrives.  Acts as the ISR ↔ task boundary.
//
//   receiveTask     – blocks on uart_data_sem, drains the RX ring-buffer, and
//                     signals start_transfer_sem when it receives "START\n".
//
// NOTE: GPIO 16 / 17 are reserved for PSRAM on the ESP32-WROVER-E and MUST NOT
//       be used here.  UART2 is therefore remapped to GPIO 27 (TX) / 26 (RX).
// ─────────────────────────────────────────────────────────────────────────────
class UartHandler {
public:
    static constexpr uart_port_t UART_PORT    = UART_NUM_2;
    static constexpr int         TX_PIN       = 27;
    static constexpr int         RX_PIN       = 26;
    static constexpr int         BAUD_RATE    = 115200;
    static constexpr int         RX_BUF_SIZE  = 2048;
    static constexpr int         TX_BUF_SIZE  = 1024;
    static constexpr int         EVT_QUEUE_SZ = 10;

    // start_transfer_sem: given to the SD-reader task when "START\n" is received.
    explicit UartHandler(SemaphoreHandle_t start_transfer_sem);
    ~UartHandler();

    bool init();

    void send(const uint8_t* data, size_t len);
    void sendStr(const char* str);

    // FreeRTOS task entry points — pass a UartHandler* as pvParameters.
    static void isrMonitorTask(void* arg);
    static void receiveTask(void* arg);

private:
    QueueHandle_t     event_queue_{nullptr};
    SemaphoreHandle_t data_sem_{nullptr};          // ISR monitor → receive task
    SemaphoreHandle_t start_transfer_sem_{nullptr}; // receive task → SD reader
};
