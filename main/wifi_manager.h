#pragma once
#include "esp_err.h"

/**
 * @brief Configures the ESP32 as a WiFi Station and attempts to connect to the AP.
 * Blocks until connection is established or max retries are hit.
 * @return ESP_OK on success, ESP_FAIL on timeout/disconnect.
 */
esp_err_t wifi_manager_init(void);