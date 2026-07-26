#include "web_server.h"
#include "esp_http_server.h"
#include "esp_camera.h"
#include "esp_log.h"
#include <stdio.h>

#include "human_face_detect.hpp"
#include <vector>

#include "img_converters.h"

#include "image_util.hpp" // This contains the drawing functions

//RTOS includes
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"    

using namespace std;

static const char *TAG = "web_server";

#define MJPEG_BOUNDARY      "mjpegframe"
#define MJPEG_CONTENT_TYPE  "multipart/x-mixed-replace;boundary=" MJPEG_BOUNDARY
#define MJPEG_BOUNDARY_STR  "\r\n--" MJPEG_BOUNDARY "\r\n"
#define MJPEG_PART_HDR      "Content-Type: image/jpeg\r\nContent-Length: %u\r\n\r\n"

/* Linker hooks for embedded HTML */
extern const uint8_t index_html_start[] asm("_binary_index_html_start");
extern const uint8_t index_html_end[]   asm("_binary_index_html_end");



//--------------------------
//FreeRTOS queues/global state defined
//--------------------------
QueueHandle_t camera_to_ai_queue = NULL;  //pointer to reference FreeRTOS queues
QueueHandle_t ai_to_web_queue = NULL;

// Global pointer for the AI model
HumanFaceDetect *detect_model = nullptr;



//--------------------------
// Task1: Camera Capture Producer (FreeRTOS task)
//--------------------------
static void camera_capture_task(void *pvParameters)
{
    camera_fb_t *fb = NULL;
    ESP_LOGI(TAG, "Camera Capture Task Started.");

    //---------------------------------------
    //Dropped frame tracking          
    //---------------------------------------
    static int frames_dropped = 0;
    static int frames_captured = 0;

    
    while(true)
    {
        //1. Pull the lastest camera frame (DMA/PSRAM)
        fb = esp_camera_fb_get();
        if(!fb)
        {
            ESP_LOGE(TAG, "Camera capture failed. Retrying ... ");
            vTaskDelay(pdMS_TO_TICKS(100)); // Yield to prevent watchdog crash
            continue;
        }

        //--Stat collection ------
        frames_captured++;
        //------------------------


        //2. Attempt to push frame pointer into AI queue
        //non-blocking timeout method (immediately free up space if AI queue busy)
        if(xQueueSend(camera_to_ai_queue, &fb, 0) != pdTRUE)
        {
            //--Stat collection ------
            frames_dropped++;
            //------------------------

            //if AI queue full return the Camera frame buffer to be overwritten with a new frame
            // this keeps the buffer free and the feed live (hoever the feed will get choppy)
            
            esp_camera_fb_return(fb); //returned and overwritten: garbage collection protocol


            // periodic log to see the trend
            if (frames_dropped % 50 == 0) {
                ESP_LOGW(TAG, "Frames dropped (queue full): %d / %d captured (%.1f%%)",
                         frames_dropped, frames_captured,
                         100.0f * frames_dropped / frames_captured);
            }
        }
    }
}


//--------------------------
// Task2: AI Node Processing (FreeRTOS task)
//--------------------------

static void ai_processing_task(void *pvParameters)
{
    camera_fb_t *fb = NULL;
    ESP_LOGI(TAG, "AI Processing Task Started.");

    //---------------------------------------
    //Save most recent face detection frame 
    //---------------------------------------
    static vector<int> last_box;
    static int miss_count =0;
    constexpr int MAX_MISS_FRAMES = 5;


    //---------------------------------------
    //Detection rate tracking        
    //---------------------------------------
    static int total_frames = 0;
    static int detected_frames = 0;


    while(true)
    {
        //1. wait for frames from camera task (indefinitely)
        if(xQueueReceive(camera_to_ai_queue, &fb,portMAX_DELAY) == pdTRUE)
        {
            //2. Wrap the camera memory buffer in AI's imagge structure
            dl::image::img_t img = {
                .data = (uint8_t *)fb->buf,
                .width = (uint16_t)fb->width,
                .height = (uint16_t)fb->height,
                .pix_type = dl::image::DL_IMAGE_PIX_TYPE_RGB565LE // Little Endian
            };
            
            //---- AI inference time stat -----
            int64_t t0 = esp_timer_get_time();
            //---------------------------------
            
            //3. Run the face detection model
            auto results = detect_model->run(img);

            //---- AI inference time stat -----
            int64_t inference_us = esp_timer_get_time() - t0;
            ESP_LOGI(TAG, "Inference: %lld us", inference_us);
            //---------------------------------

            ESP_LOGI(TAG, "Detected %d face(s)", results.size());
            
            //---------------------------------------
            // Detection rate tracking 
            
            total_frames++;
            if (results.size() > 0) detected_frames++;
            if (total_frames % 100 == 0) {
                ESP_LOGI(TAG, "Detection rate: %.1f%%", 100.0f * detected_frames / total_frames);
            }
            //---------------------------------------


            //4. Draw boundary boxesdirectyl onto the frame buffer
            if(results.size()>0)
            {
                // Case 1. Save detected frame
                last_box = results.front().box; //first element in results
                miss_count = 0;
                //iterate through every face detected in current frame
                for(const auto &prediction : results)
                {
                    ESP_LOGI(TAG, "  box: [%d, %d, %d, %d]", 
                    prediction.box[0], prediction.box[1], 
                    prediction.box[2], prediction.box[3]);

                    image::draw_bounding_box((uint16_t *)fb->buf, fb->width, fb->height, 
                                            prediction.box, 0xF800);
                }
            }
            else if (!last_box.empty() && miss_count < MAX_MISS_FRAMES)
            {
                //Case 2. Use the latest frame detected
                miss_count ++;
                image::draw_bounding_box((uint16_t *)fb->buf, fb->width, fb->height,
                                        last_box, 0xF800);
            }
            else
            {
                //Case 3. No face detected at all
                last_box.clear();
            }

            //5. Push annotated image to the web server queue
            // non-blocking timeout method used
            if(xQueueSend(ai_to_web_queue, &fb, 0) != pdTRUE)
            {
                esp_camera_fb_return(fb); //critical: garbage collection protocol
            }
        }
    }
}




static esp_err_t index_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html");
    const size_t index_html_size = (index_html_end - index_html_start);
    // Note: The typo "startm" from previous code is fixed here to "start,"
    return httpd_resp_send(req, (const char *)index_html_start, index_html_size);
}


//--------------------------
//Sending the images to web http
//--------------------------
static esp_err_t stream_handler(httpd_req_t *req)
{
    camera_fb_t *fb = NULL;
    esp_err_t res = ESP_OK;
    char hdr_buf[64];


    //--FPS Tracking----
    static int64_t last_log_time = 0;
    static int frame_count = 0; 
    //------------------

    httpd_resp_set_type(req, MJPEG_CONTENT_TYPE);
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    httpd_resp_set_hdr(req, "Cache-Control", "no-cache, no-store, must-revalidate");
    httpd_resp_set_hdr(req, "Pragma", "no-cache");

    ESP_LOGI(TAG, "Client connected to MJPEG stream.");

    while(true)
    {
        //1. Wait for the frame from AI task
        // wait indef (portMAX)
        if (xQueueReceive(ai_to_web_queue, &fb, portMAX_DELAY) == pdTRUE)
        {
            //2. Compress from RBG565 to JPEG
            uint8_t *jpeg_buf = NULL;
            size_t jpeg_len = 0;
            bool jpeg_converted = frame2jpg(fb, 80, &jpeg_buf, &jpeg_len);
            
            if (!jpeg_converted) {
                ESP_LOGE(TAG, "JPEG compression failed");
                esp_camera_fb_return(fb); // critical: garbage collection, free up buffer
                res = ESP_FAIL;
                break;
            }

            //3. Send the HTTP multipart boundaries and JPEG Data
            res = httpd_resp_send_chunk(req, MJPEG_BOUNDARY_STR, sizeof(MJPEG_BOUNDARY_STR) - 1);
            if (res == ESP_OK) {
                int hlen = snprintf(hdr_buf, sizeof(hdr_buf), MJPEG_PART_HDR, jpeg_len);
                res = httpd_resp_send_chunk(req, hdr_buf, hlen);
            }
            if (res == ESP_OK) {
                res = httpd_resp_send_chunk(req, (const char *)jpeg_buf, jpeg_len);
            }

            //4. Memory Cleanup
            free(jpeg_buf); //free the heap allocated by frame2jpeg
            esp_camera_fb_return(fb); //return memory back to camera

            //---FPS Tracking-------
            frame_count ++;
            int64_t now = esp_timer_get_time();
            if (now - last_log_time>=1000000) //1sec
            {
                float fps = frame_count / ((now - last_log_time)/1000000.0f );
                ESP_LOGI(TAG, "Stream FPS: %.2f", fps);
                frame_count = 0;
                last_log_time = now;
            }
            //----------------------


            //5. client disconnection error check
            if (res != ESP_OK) {
                ESP_LOGI(TAG, "Client disconnected (CONNECT TO NETWORK) OR network send FAILED.");
                break;
            }
        }
    }
    return res;
}



esp_err_t web_server_start(void)
{
    //--------------------------
    //1. Init queue
    //--------------------------
    camera_to_ai_queue = xQueueCreate(2, sizeof(camera_fb_t *));  //dynamic allocation
    ai_to_web_queue = xQueueCreate(2, sizeof(camera_fb_t *));
    
    //Check Errors in Queue
    if (camera_to_ai_queue == NULL || ai_to_web_queue == NULL )
    {
        ESP_LOGE(TAG, "Failed to create FreeRTOS queues");
        return ESP_FAIL;
    }

    //--------------------------
    //2. Init AI model
    //--------------------------
    ESP_LOGI(TAG, "Loading HumanFaceDetect model into PSRAM...");
    detect_model = new HumanFaceDetect();
    //check model ptr error
    if(detect_model == nullptr)
    {
        ESP_LOGE(TAG, "Failed to allocate AI MODEL. OUT OF MEMORY! . . .");
        return ESP_FAIL;
    }
    ESP_LOGI(TAG, "AI MODEL loaded successfully.");
    

    //--------------------------
    //3. Init HTTP
    //--------------------------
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


    //--------------------------
    //4. FreeRTOS task launch
    //--------------------------
    // Launch Phase 2 Task (Camera Producer)
    // Priority 5 (High), Pinned to Core 0 to stay with hardware interrupts
    xTaskCreatePinnedToCore(camera_capture_task, "cam_task", 4096, NULL, 5, NULL, 0);

    // Launch Phase 3 Task (AI Worker)
    // Priority 4 (Medium), Pinned to Core 1 to isolate heavy math from the WiFi stack
    xTaskCreatePinnedToCore(ai_processing_task, "ai_task", 8192, NULL, 4, NULL, 1);


    return ESP_OK;
}