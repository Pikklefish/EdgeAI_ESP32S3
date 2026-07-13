#include "web_server.h"
#include "esp_http_server.h"
#include "esp_camera.h"
#include "esp_log.h"
#include <stdio.h>

static const char *TAG = "web_server";

#define MJPEG_BOUNDARY      "mjpegframe"
#define MJPEG_CONTENT_TYPE  "multipart/x-mixed-replace;boundary=" MJPEG_BOUNDARY
#define MJPEG_BOUNDARY_STR  "\r\n--" MJPEG_BOUNDARY "\r\n"
#define MJPEG_PART_HDR      "Content-Type: image/jpeg\r\nContent-Length: %u\r\n\r\n"

/* Linker hooks for embedded HTML */
extern const uint8_t index_html_start[] asm("_binary_index_html_start");
extern const uint8_t index_html_end[]   asm("_binary_index_html_end");

static esp_err_t index_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html");
    const size_t index_html_size = (index_html_end - index_html_start);
    // Note: The typo "startm" from previous code is fixed here to "start,"
    return httpd_resp_send(req, (const char *)index_html_start, index_html_size);
}

static esp_err_t stream_handler(httpd_req_t *req)
{
    camera_fb_t *fb = NULL;
    esp_err_t res = ESP_OK;
    char hdr_buf[64];

    httpd_resp_set_type(req, MJPEG_CONTENT_TYPE);
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    httpd_resp_set_hdr(req, "Cache-Control", "no-cache, no-store, must-revalidate");
    httpd_resp_set_hdr(req, "Pragma", "no-cache");

    ESP_LOGI(TAG, "MJPEG stream started");

    while (true) {
        fb = esp_camera_fb_get();
        if (!fb) {
            ESP_LOGE(TAG, "Camera capture failed");
            res = ESP_FAIL;
            break;
        }

        res = httpd_resp_send_chunk(req, MJPEG_BOUNDARY_STR, sizeof(MJPEG_BOUNDARY_STR) - 1);
        if (res != ESP_OK) { esp_camera_fb_return(fb); break; }

        int hlen = snprintf(hdr_buf, sizeof(hdr_buf), MJPEG_PART_HDR, fb->len);
        res = httpd_resp_send_chunk(req, hdr_buf, hlen);
        if (res != ESP_OK) { esp_camera_fb_return(fb); break; }

        res = httpd_resp_send_chunk(req, (const char *)fb->buf, fb->len);
        esp_camera_fb_return(fb);
        fb = NULL;

        if (res != ESP_OK) break;
    }

    ESP_LOGI(TAG, "Stream ended");
    return res;
}

esp_err_t web_server_start(void)
{
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.server_port = 80;
    config.stack_size  = 8192; 

    httpd_handle_t server = NULL;
    if (httpd_start(&server, &config) != ESP_OK) {
        ESP_LOGE(TAG, "Failed to start HTTP server");
        return ESP_FAIL;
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
    
    ESP_LOGI(TAG, "HTTP server listening on port %d", config.server_port);
    return ESP_OK;
}