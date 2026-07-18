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

### Flash Memory
ESP's hard drive 8MB

- PRO:
    - Massive (8MB)
    - Persistent
- CON:
    - Slow (read/write)
    - write limit (~100,000 cylces)