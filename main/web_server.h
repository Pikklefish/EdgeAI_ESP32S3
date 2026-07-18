#pragma once
#include "esp_err.h"

/**
 * @brief Starts the HTTP daemon and registers the index and MJPEG stream URIs.
 * @return ESP_OK if server boots successfully.
 */

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t web_server_start(void);

#ifdef __cplusplus
}
#endif