# Sensation on ESP-32 S3 (EdgeAI)

## Basic Outline
1. Get Camera working on ESP
2. Have a web server to view the camera stream
3. Get ESP-WHO working so the ESP can detect faces (espressif/human_face_detect
0.5.0)
4. Train an ML model to classify different emotion images
5. Load the model onto ESP32 and run it
6. Send the live results to a web server and store the data.


flash write limit: not to worry about (as long as I am not writing video frames into falsh it will take me more than 10 years to use it all up)



## ESP32 Memory Explained
### Internal Static RAM (SRAM)

Located next on the silicon beside the CPU
- PRO:
    - fast
-CON:
    - Small size (512 KB)
    - volatile (erased when powered down)

Runs FreeRTOS, Wifi module, variables etc ... (NO AI Models)


### Pseudo-Static RAM (PSRAM)

Located separatly from the CPU, connected to CPU via wire
- PRO:
    - Massive (8MB)

- CON: 
    - slow
    - volatile
* This is where we will store our calculations for the model
### Flash Memory
ESP's hard drive 8MB
- PRO:
    - Massive (8MB)
    - Persistent
- CON:
    - Slow (read/write)
    - write limit (~100,000 cylces)

* This is where the AI/MODEL weights are loaded into (static)
## What is FreeRTOS
RTOS(Real Time Operating System)
* Special operating system designed to handel time sensitive tasks within precise time constraints (predictable, stable)
* Used most in defense, areospace, medical, transportation fields
* General Purpose OS (GPOS) vs RTOS:
    * GPOS: focus on overal system efficiency/multitasking (non-deterministic scheduling: may not finish a task on time)
    * RTOS: guarantee that tasks are met within specific timing constraints (deterministic scheduling: tasks are finished on time even under load)

FreeRTOS
* RTOS that is open sourced and designed to run on microcontrollers (lightweight)
* ESP 32 S3 comes buitl with FreeRTOS and the chip has 2 cores, therefore makes parallel execution and RTOS possible.

## FreeRTOS in my project
* Task 1 (Camera Module, producer): Only job is to pull images (from camera) at 30FPS and add it to the "Frames Queue"
* Task 2 (AI node, worker): Initialized once at beginning, when images arrive at "Frames Queue" process those images (draw boundary boxes) and add them to "Processed Images Queue"
* Task 3 (The Web server, consumer): When images arrive to "Processed Images Queue" compress them to JPEG and send it over to WEB over WIFI

* Zero-Copy pipeline: passing pointers instead of by value 



## Poor Face Detection Model problem
* 1st try: made the camera brigther (no use)
* 2nd try: switched from a default detection model (msr_s8_v1, mAP 0.367) to a better performing model (espdet_pico_224_224_face_s8_s3, mAP 0.504) reference (https://components.espressif.com/components/espressif/human_face_detect/versions/0.5.0/readme?language=en)


## Performance

Measured over a live 117-second session (300+ inference cycles) using 
custom FreeRTOS runtime instrumentation.

### Inference Latency
- **Mean: ~237ms** per detection pass
- Range: 230.3ms – 241.9ms
- Low variance (±5ms) — inference cost is consistent regardless of 
  whether a face is present in-frame

### Streaming Throughput
- **Mean: ~2.95 fps** end-to-end (capture → inference → JPEG encode → HTTP send)
- Stable in the 2.85–3.02 fps band across the vast majority of samples
- One transient stall observed (1.33 fps), self-recovered within ~1 second — 
  flagged for future investigation (candidate causes: WiFi retransmission, 
  GC-style pause)

### Detection Reliability
- Logged as a cumulative running average; analyzing it in 100-frame windows 
  reveals a declining trend across the session:

  | Frame range | Detection rate (that window) |
  |---|---|
  | 1–100   | 31.0% |
  | 101–200 | 23.0% |
  | 201–300 | 14.0% |

- This decline was not visible from spot-checking log output — only 
  surfaced by aggregating the raw data — and points to environmental 
  drift (lighting change, subject positioning, or auto-exposure drift) 
  as a likely cause, motivating future work on exposure locking and 
  temporal box smoothing (implemented — see `MAX_MISS_FRAMES` logic).

### Methodology
Metrics collected via `esp_timer_get_time()` wrapped around inference 
calls, periodic FPS sampling in the HTTP stream handler, and a rolling 
detection counter — all logged through ESP-IDF's native logging system 
and analyzed offline.

