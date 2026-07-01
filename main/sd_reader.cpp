#include "sd_reader.hpp"

#include <cstdio>
#include <sys/stat.h>

#include "esp_log.h"
#include "esp_vfs_fat.h"
#include "esp_heap_caps.h"
#include "sdmmc_cmd.h"
#include "driver/sdspi_host.h"
#include "driver/spi_master.h"

static const char*   TAG    = "SdReader";
static sdmmc_card_t* s_card = nullptr;

// ─────────────────────────────────────────────────────────────────────────────

SdReader::SdReader(SemaphoreHandle_t start_sem,
                   SemaphoreHandle_t file_ready_sem,
                   FileBuffer*       buf)
    : start_sem_(start_sem), file_ready_sem_(file_ready_sem), buf_(buf) {}

SdReader::~SdReader() {
    unmount();
}

// ─────────────────────────────────────────────────────────────────────────────

bool SdReader::mount() {
    spi_bus_config_t bus = {};
    bus.mosi_io_num     = SPI_MOSI;
    bus.miso_io_num     = SPI_MISO;
    bus.sclk_io_num     = SPI_CLK;
    bus.quadwp_io_num   = -1;
    bus.quadhd_io_num   = -1;
    bus.max_transfer_sz = 4096;

    esp_err_t err = spi_bus_initialize(SPI3_HOST, &bus, SDSPI_DEFAULT_DMA);
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_LOGE(TAG, "SPI bus init failed: %s", esp_err_to_name(err));
        return false;
    }

    sdmmc_host_t host = SDSPI_HOST_DEFAULT();
    host.slot = SPI3_HOST;

    sdspi_device_config_t slot = SDSPI_DEVICE_CONFIG_DEFAULT();
    slot.gpio_cs = static_cast<gpio_num_t>(SPI_CS);
    slot.host_id = SPI3_HOST;

    esp_vfs_fat_mount_config_t mnt = {};
    mnt.format_if_mount_failed = false;
    mnt.max_files              = 5;
    mnt.allocation_unit_size   = 16 * 1024;

    err = esp_vfs_fat_sdspi_mount(MOUNT_POINT, &host, &slot, &mnt, &s_card);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "SD mount failed: %s", esp_err_to_name(err));
        return false;
    }

    sdmmc_card_print_info(stdout, s_card);
    mounted_ = true;
    ESP_LOGI(TAG, "SD card mounted at %s", MOUNT_POINT);
    return true;
}

void SdReader::unmount() {
    if (!mounted_) return;
    esp_vfs_fat_sdcard_unmount(MOUNT_POINT, s_card);
    spi_bus_free(SPI3_HOST);
    mounted_ = false;
}

bool SdReader::readFile() {
    struct stat st = {};
    if (stat(FILE_PATH, &st) != 0) {
        ESP_LOGE(TAG, "File not found: %s", FILE_PATH);
        return false;
    }

    const size_t file_size = static_cast<size_t>(st.st_size);
    if (file_size == 0) {
        ESP_LOGW(TAG, "File is empty");
        return false;
    }

    // Free previous allocation before re-reading.
    if (buf_->data) {
        heap_caps_free(buf_->data);
        buf_->data = nullptr;
        buf_->size = 0;
    }

    // Allocate in PSRAM so large firmware images don't exhaust DRAM.
    buf_->data = static_cast<uint8_t*>(
        heap_caps_malloc(file_size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (!buf_->data) {
        ESP_LOGE(TAG, "PSRAM alloc failed for %zu bytes", file_size);
        return false;
    }

    FILE* f = fopen(FILE_PATH, "rb");
    if (!f) {
        ESP_LOGE(TAG, "Cannot open %s", FILE_PATH);
        heap_caps_free(buf_->data);
        buf_->data = nullptr;
        return false;
    }

    buf_->size = fread(buf_->data, 1, file_size, f);
    fclose(f);

    if (buf_->size != file_size) {
        ESP_LOGW(TAG, "Expected %zu bytes, read %zu", file_size, buf_->size);
    }

    ESP_LOGI(TAG, "Read %zu bytes from %s (PSRAM @ %p)",
             buf_->size, FILE_PATH, static_cast<void*>(buf_->data));
    return (buf_->size > 0);
}

// ─────────────────────────────────────────────────────────────────────────────
// task
//
// 1. Mounts the SD card once at startup.
// 2. Blocks on start_sem_ — given by UartHandler::receiveTask on "START\n".
// 3. Reads FILE_PATH into a PSRAM buffer and gives file_ready_sem_.
// ─────────────────────────────────────────────────────────────────────────────
void SdReader::task(void* arg) {
    SdReader* self = static_cast<SdReader*>(arg);

    if (!self->mount()) {
        ESP_LOGE(TAG, "SD mount failed — task exiting");
        vTaskDelete(nullptr);
        return;
    }

    while (true) {
        // Wait for the UART receive task to signal a START command.
        xSemaphoreTake(self->start_sem_, portMAX_DELAY);
        ESP_LOGI(TAG, "Transfer start requested");

        if (self->readFile()) {
            xSemaphoreGive(self->file_ready_sem_);
        } else {
            ESP_LOGE(TAG, "File read failed — transfer aborted");
        }
    }
}
