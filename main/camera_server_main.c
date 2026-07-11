/**
 * camera_server_main.c
 * ESP32-S3 Camera Web Server (ESP-IDF native)
 *
 * Board  : Freenove ESP32-S3 WROOM
 * Camera : OV3660
 * Pins   : CAMERA_MODEL_ESP32S3_EYE mapping
 *
 * Access: http://<device-ip>/         → HTML viewer page
 *         http://<device-ip>/stream   → raw MJPEG stream
 */

#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/event_groups.h"
#include "esp_system.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "nvs_flash.h"
#include "esp_camera.h"
#include "esp_http_server.h"
#include "img_converters.h"

static const char *TAG = "cam_server";

/* ─────────────────────────────────────────────────────────────
 * WiFi credentials come from menuconfig (already set via idf.py menuconfig)
 * If you need to change them, run:  idf.py menuconfig → Example Configuration
 * ───────────────────────────────────────────────────────────── */
#define WIFI_SSID       CONFIG_ESP_WIFI_SSID
#define WIFI_PASS       CONFIG_ESP_WIFI_PASSWORD
#define WIFI_MAX_RETRY  5

/* ─────────────────────────────────────────────────────────────
 * Camera GPIO – Freenove ESP32-S3 WROOM (CAMERA_MODEL_ESP32S3_EYE)
 * These match camera_pins.h from the Freenove Arduino example exactly.
 * ───────────────────────────────────────────────────────────── */
#define CAM_PWDN    (-1)
#define CAM_RESET   (-1)
#define CAM_XCLK    15
#define CAM_SIOD     4   /* SDA */
#define CAM_SIOC     5   /* SCL */
/* Data bus (Y2=D0 LSB … Y9=D7 MSB) */
#define CAM_D0      11   /* Y2 */
#define CAM_D1       9   /* Y3 */
#define CAM_D2       8   /* Y4 */
#define CAM_D3      10   /* Y5 */
#define CAM_D4      12   /* Y6 */
#define CAM_D5      18   /* Y7 */
#define CAM_D6      17   /* Y8 */
#define CAM_D7      16   /* Y9 */
#define CAM_VSYNC    6
#define CAM_HREF     7
#define CAM_PCLK    13


/* ═══════════════════════════════════════════════════════════
 *  WiFi
 * ═══════════════════════════════════════════════════════════ */
static EventGroupHandle_t s_wifi_event_group;
#define WIFI_CONNECTED_BIT BIT0
#define WIFI_FAIL_BIT      BIT1
static int s_retry_num = 0;

static void wifi_event_handler(void *arg, esp_event_base_t event_base,
                               int32_t event_id, void *event_data)
{
    if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_START) {
        esp_wifi_connect();

    } else if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_DISCONNECTED) {
        if (s_retry_num < WIFI_MAX_RETRY) {
            esp_wifi_connect();
            s_retry_num++;
            ESP_LOGW(TAG, "WiFi retry %d/%d …", s_retry_num, WIFI_MAX_RETRY);
        } else {
            xEventGroupSetBits(s_wifi_event_group, WIFI_FAIL_BIT);
            ESP_LOGE(TAG, "WiFi connection failed after %d retries.", WIFI_MAX_RETRY);
        }

    } else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *event = (ip_event_got_ip_t *)event_data;
        ESP_LOGI(TAG, "Got IP: " IPSTR, IP2STR(&event->ip_info.ip));
        s_retry_num = 0;
        xEventGroupSetBits(s_wifi_event_group, WIFI_CONNECTED_BIT);
    }
}

static bool wifi_init_sta(void)
{
    s_wifi_event_group = xEventGroupCreate();

    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));

    esp_event_handler_instance_t inst_any;
    esp_event_handler_instance_t inst_ip;
    ESP_ERROR_CHECK(esp_event_handler_instance_register(
        WIFI_EVENT, ESP_EVENT_ANY_ID, &wifi_event_handler, NULL, &inst_any));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(
        IP_EVENT, IP_EVENT_STA_GOT_IP, &wifi_event_handler, NULL, &inst_ip));

    wifi_config_t wifi_config = {
        .sta = {
            .ssid     = WIFI_SSID,
            .password = WIFI_PASS,
            .threshold.authmode = WIFI_AUTH_WPA2_PSK,
        },
    };
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wifi_config));
    ESP_ERROR_CHECK(esp_wifi_start());

    EventBits_t bits = xEventGroupWaitBits(s_wifi_event_group,
                                            WIFI_CONNECTED_BIT | WIFI_FAIL_BIT,
                                            pdFALSE, pdFALSE, portMAX_DELAY);

    return (bits & WIFI_CONNECTED_BIT) != 0;
}


/* ═══════════════════════════════════════════════════════════
 *  Camera
 * ═══════════════════════════════════════════════════════════ */
static esp_err_t camera_init(void)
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

        .xclk_freq_hz  = 10000000,       /* 10 MHz XCLK */
        .ledc_timer    = LEDC_TIMER_0,
        .ledc_channel  = LEDC_CHANNEL_0,

        .pixel_format  = PIXFORMAT_JPEG,
        .frame_size    = FRAMESIZE_QVGA, /* 320×240; bump to FRAMESIZE_VGA if you want */
        .jpeg_quality  = 10,             /* 0-63; lower = higher quality but bigger frames */
        .fb_count      = 2,              /* 2 buffers → smoother streaming with PSRAM */
        .fb_location   = CAMERA_FB_IN_PSRAM,
        .grab_mode     = CAMERA_GRAB_LATEST, /* always serve newest frame */
    };

    esp_err_t err = esp_camera_init(&config);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_camera_init failed: 0x%x", err);
        return err;
    }

    /* OV3660 orientation: mirror horizontal, no vertical flip */
    sensor_t *s = esp_camera_sensor_get();
    ESP_LOGI(TAG, "Sensor PID: 0x%04X", s->id.PID);
    if (s->id.PID == OV3660_PID) {
        s->set_hmirror(s, 1);
        s->set_vflip(s, 0);
    }
    s->set_brightness(s, 1);
    s->set_saturation(s, 0);
    s->set_ae_level(s, -3);

    ESP_LOGI(TAG, "Camera init OK");
    return ESP_OK;
}


/* ═══════════════════════════════════════════════════════════
 *  HTTP – MJPEG stream
 * ═══════════════════════════════════════════════════════════ */
#define MJPEG_BOUNDARY      "mjpegframe"
#define MJPEG_CONTENT_TYPE  "multipart/x-mixed-replace;boundary=" MJPEG_BOUNDARY
#define MJPEG_BOUNDARY_STR  "\r\n--" MJPEG_BOUNDARY "\r\n"
#define MJPEG_PART_HDR      "Content-Type: image/jpeg\r\nContent-Length: %u\r\n\r\n"

static esp_err_t stream_handler(httpd_req_t *req)
{
    camera_fb_t *fb = NULL;
    esp_err_t    res = ESP_OK;
    char         hdr_buf[64];

    httpd_resp_set_type(req, MJPEG_CONTENT_TYPE);
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    httpd_resp_set_hdr(req, "Cache-Control", "no-cache, no-store, must-revalidate");
    httpd_resp_set_hdr(req, "Pragma", "no-cache");

    ESP_LOGI(TAG, "Stream started");

    while (true) {
        fb = esp_camera_fb_get();
        if (!fb) {
            ESP_LOGE(TAG, "Camera capture failed");
            res = ESP_FAIL;
            break;
        }

        /* MJPEG boundary */
        res = httpd_resp_send_chunk(req, MJPEG_BOUNDARY_STR,
                                    sizeof(MJPEG_BOUNDARY_STR) - 1);
        if (res != ESP_OK) { esp_camera_fb_return(fb); break; }

        /* Part header: content-type + content-length */
        int hlen = snprintf(hdr_buf, sizeof(hdr_buf), MJPEG_PART_HDR, fb->len);
        res = httpd_resp_send_chunk(req, hdr_buf, hlen);
        if (res != ESP_OK) { esp_camera_fb_return(fb); break; }

        /* JPEG payload */
        res = httpd_resp_send_chunk(req, (const char *)fb->buf, fb->len);
        esp_camera_fb_return(fb);
        fb = NULL;

        if (res != ESP_OK) break;
    }

    ESP_LOGI(TAG, "Stream ended (client disconnected)");
    return res;
}


/* ═══════════════════════════════════════════════════════════
 *  HTTP – index page (embeds the stream)
 * ═══════════════════════════════════════════════════════════ */
static const char INDEX_HTML[] =
    "<!DOCTYPE html><html lang='en'><head>"
    "<meta charset='UTF-8'>"
    "<meta name='viewport' content='width=device-width,initial-scale=1'>"
    "<title>ESP32-S3 Camera</title>"
    "<style>"
    "  *{box-sizing:border-box;margin:0;padding:0}"
    "  body{background:#1a1a2e;color:#eee;font-family:system-ui,sans-serif;"
    "        display:flex;flex-direction:column;align-items:center;padding:24px;min-height:100vh}"
    "  h1{font-size:1.4rem;margin-bottom:16px;color:#a0c4ff}"
    "  #cam{width:100%;max-width:640px;border:2px solid #333;border-radius:8px;"
    "       background:#000;display:block}"
    "  p{margin-top:10px;font-size:.8rem;color:#666}"
    "</style>"
    "</head><body>"
    "<h1>&#128247; ESP32-S3 Live Feed</h1>"
    "<img id='cam' src='/stream' alt='camera stream'/>"
    "<p>Stream: <a href='/stream' style='color:#a0c4ff'>/stream</a></p>"
    "</body></html>";

static esp_err_t index_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html");
    return httpd_resp_send(req, INDEX_HTML, HTTPD_RESP_USE_STRLEN);
}


/* ═══════════════════════════════════════════════════════════
 *  Start HTTP server
 * ═══════════════════════════════════════════════════════════ */
static void start_camera_server(void)
{
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.server_port = 80;
    config.stack_size  = 8192;      /* stream handler needs a bit of stack */

    httpd_handle_t server = NULL;
    if (httpd_start(&server, &config) != ESP_OK) {
        ESP_LOGE(TAG, "Failed to start HTTP server");
        return;
    }

    static const httpd_uri_t index_uri = {
        .uri     = "/",
        .method  = HTTP_GET,
        .handler = index_handler,
    };
    static const httpd_uri_t stream_uri = {
        .uri     = "/stream",
        .method  = HTTP_GET,
        .handler = stream_handler,
    };

    httpd_register_uri_handler(server, &index_uri);
    httpd_register_uri_handler(server, &stream_uri);
    ESP_LOGI(TAG, "HTTP server ready on port %d", config.server_port);
}


/* ═══════════════════════════════════════════════════════════
 *  app_main
 * ═══════════════════════════════════════════════════════════ */
void app_main(void)
{
    /* NVS is required by WiFi */
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);

    ESP_LOGI(TAG, "=== ESP32-S3 Camera Web Server ===");

    /* 1. Camera first – needs PSRAM, init before WiFi driver takes more heap */
    ESP_LOGI(TAG, "Initialising camera …");
    if (camera_init() != ESP_OK) {
        ESP_LOGE(TAG, "Camera init failed – check wiring and PSRAM config. Halting.");
        return;
    }

    /* 2. WiFi */
    ESP_LOGI(TAG, "Connecting to WiFi SSID: %s …", WIFI_SSID);
    if (!wifi_init_sta()) {
        ESP_LOGE(TAG, "Could not connect to WiFi. Check SSID/password in menuconfig.");
        return;
    }

    /* 3. HTTP server */
    start_camera_server();
    esp_netif_ip_info_t ip_info;
esp_netif_t *netif = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
esp_netif_get_ip_info(netif, &ip_info);
ESP_LOGI(TAG, "Ready! Open http://" IPSTR "/ in your browser", IP2STR(&ip_info.ip));
    /* Main task can sleep forever; everything runs in HTTP server tasks */
    while (true) {
        vTaskDelay(pdMS_TO_TICKS(10000));
    }
}
