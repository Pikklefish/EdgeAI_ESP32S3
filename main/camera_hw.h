#pragma once
#include "esp_err.h"

/**
 * @brief Initializes the OV3660 camera and allocates PSRAM frame buffers.
 * @return ESP_OK on success, or an error code upon failure.
 */
esp_err_t camera_hw_init(void);