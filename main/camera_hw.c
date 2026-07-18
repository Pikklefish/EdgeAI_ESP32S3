#include "camera_hw.h"
#include "esp_camera.h"
#include "esp_log.h"

static const char *TAG = "camera_hw";

/* Freenove ESP32-S3 WROOM GPIO Mapping */
#define CAM_PWDN    (-1)
#define CAM_RESET   (-1)
#define CAM_XCLK    15
#define CAM_SIOD     4
#define CAM_SIOC     5
#define CAM_D0      11
#define CAM_D1       9
#define CAM_D2       8
#define CAM_D3      10
#define CAM_D4      12
#define CAM_D5      18
#define CAM_D6      17
#define CAM_D7      16
#define CAM_VSYNC    6
#define CAM_HREF     7
#define CAM_PCLK    13

esp_err_t camera_hw_init(void)
{
    camera_config_t config = {
        .pin_pwdn      = CAM_PWDN,
        .pin_reset     = CAM_RESET,
        .pin_xclk      = CAM_XCLK,
        .pin_sccb_sda  = CAM_SIOD,
        .pin_sccb_scl  = CAM_SIOC,
        .pin_d0        = CAM_D0,
        .pin_d1        = CAM_D1,
        .pin_d2        = CAM_D2,
        .pin_d3        = CAM_D3,
        .pin_d4        = CAM_D4,
        .pin_d5        = CAM_D5,
        .pin_d6        = CAM_D6,
        .pin_d7        = CAM_D7,
        .pin_vsync     = CAM_VSYNC,
        .pin_href      = CAM_HREF,
        .pin_pclk      = CAM_PCLK,
        .xclk_freq_hz  = 10000000,
        .ledc_timer    = LEDC_TIMER_0,
        .ledc_channel  = LEDC_CHANNEL_0,
        .pixel_format  = PIXFORMAT_RGB565,
        .frame_size    = FRAMESIZE_QVGA,
        .jpeg_quality  = 10,
        .fb_count      = 2,
        .fb_location   = CAMERA_FB_IN_PSRAM,
        .grab_mode     = CAMERA_GRAB_LATEST,
    };

    esp_err_t err = esp_camera_init(&config);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_camera_init failed: 0x%x", err);
        return err;
    }

    sensor_t *s = esp_camera_sensor_get();
    ESP_LOGI(TAG, "Sensor PID: 0x%04X", s->id.PID);
    if (s->id.PID == OV3660_PID) {
        s->set_hmirror(s, 1);
        s->set_vflip(s, 0);
    }
    s->set_brightness(s, 1);
    s->set_saturation(s, 0);
    s->set_ae_level(s, -3);

    ESP_LOGI(TAG, "Camera hardware initialized successfully");
    return ESP_OK;
}