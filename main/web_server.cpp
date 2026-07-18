#include "web_server.h"
#include "esp_http_server.h"
#include "esp_camera.h"
#include "esp_log.h"
#include <stdio.h>

#include "human_face_detect.hpp"
#include <vector>

#include "img_converters.h"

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

    ESP_LOGI(TAG, "MJPEG stream started. Loading AI model . . .");

    //Human Face detection model load
    HumanFaceDetect *detect = new HumanFaceDetect;
    if(detect == nullptr)
    {
        ESP_LOGE(TAG, "Failed to load HumanFaceDetection model. Out of PSRAM memory!");
        return ESP_FAIL;
    }
    ESP_LOGI(TAG, "HumandFaceDetect model loaded OK!");

    while (true) {
        fb = esp_camera_fb_get();
        if (!fb) {
            ESP_LOGE(TAG, "Camera capture failed");
            res = ESP_FAIL;
            break;
        }

        //Wrap the camera memory buffer in AI's imagge structure
        dl::image::img_t img = {
            .data = (uint8_t *)fb->buf,
            .width = (uint16_t)fb->width,
            .height = (uint16_t)fb->height,
            .pix_type = dl::image::DL_IMAGE_PIX_TYPE_RGB565LE // Little Endian
        };

        //Pass the image into the neural network
        auto results = detect->run(img);

        if (results.size() > 0) {
            ESP_LOGI(TAG, "FACE DETECTED! Count: %d", results.size());
        }
        
        // 1. Compress the raw RGB frame into a software JPEG
        uint8_t *jpeg_buf = NULL;
        size_t jpeg_len = 0;
        bool jpeg_converted = frame2jpg(fb, 80, &jpeg_buf, &jpeg_len); // 80 is the JPEG quality (0-100)

        if (!jpeg_converted) {
            ESP_LOGE(TAG, "Software JPEG compression failed");
            esp_camera_fb_return(fb);
            res = ESP_FAIL;
            break;
        }

        // 2. Send the boundary line
        res = httpd_resp_send_chunk(req, MJPEG_BOUNDARY_STR, sizeof(MJPEG_BOUNDARY_STR) - 1);
        if (res != ESP_OK) { free(jpeg_buf); esp_camera_fb_return(fb); break; }

        // 3. Send the size of the newly created JPEG (NOT fb->len)
        int hlen = snprintf(hdr_buf, sizeof(hdr_buf), MJPEG_PART_HDR, jpeg_len);
        res = httpd_resp_send_chunk(req, hdr_buf, hlen);
        if (res != ESP_OK) { free(jpeg_buf); esp_camera_fb_return(fb); break; }

        // 4. Send the actual JPEG data over WiFi
        res = httpd_resp_send_chunk(req, (const char *)jpeg_buf, jpeg_len);
        
        // 5. CRITICAL: Free BOTH blocks of memory
        free(jpeg_buf);            // Free the software-compressed JPEG
        esp_camera_fb_return(fb);  // Free the hardware-generated raw frame
        fb = NULL;

        if (res != ESP_OK) break;
    }
    delete detect; //clear AI model PSRAM
    ESP_LOGI(TAG, "Stream ended AI Model cleared");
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
        .user_ctx  = NULL
    };
    static const httpd_uri_t stream_uri = {
        .uri     = "/stream",
        .method  = HTTP_GET,
        .handler = stream_handler,
        .user_ctx  = NULL
    };

    httpd_register_uri_handler(server, &index_uri);
    httpd_register_uri_handler(server, &stream_uri);
    
    ESP_LOGI(TAG, "HTTP server listening on port %d", config.server_port);
    return ESP_OK;
}