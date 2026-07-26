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
* 2nd try: switched from a default detection model (msr_s8_v1, 0.367 detection score) to a better performing model (espdet_pico_224_224_face_s8_s3, 0.504 score) reference (https://components.espressif.com/components/espressif/human_face_detect/versions/0.5.0/readme?language=en) 

