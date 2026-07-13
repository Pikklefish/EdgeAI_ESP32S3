#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "nvs_flash.h"

// Component APIs
#include "camera_hw.h"
#include "wifi_manager.h"
#include "web_server.h"

static const char *TAG = "app_main";

void app_main(void)
{
    /* 1. NVS Setup (Required for WiFi) */
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);

    ESP_LOGI(TAG, "=== System Booting ===");

    /* 2. Hardware: Initialize Camera first to secure contiguous PSRAM */
    if (camera_hw_init() != ESP_OK) {
        ESP_LOGE(TAG, "CRITICAL: Camera hardware failure. Halting system.");
        return; 
    }

    /* 3. Network: Establish WiFi connection */
    if (wifi_manager_init() != ESP_OK) {
        ESP_LOGE(TAG, "CRITICAL: Network failure. Halting system.");
        return;
    }

    /* 4. Application: Start the HTTP daemon */
    if (web_server_start() != ESP_OK) {
        ESP_LOGE(TAG, "CRITICAL: Web server failure. Halting system.");
        return;
    }

    ESP_LOGI(TAG, "=== Boot Complete. System Running. ===");

    /* 5. Yield Task */
    // free up CPU space (remove main funct from cpu)
    while (true) {
        vTaskDelay(pdMS_TO_TICKS(10000)); 
    }
}