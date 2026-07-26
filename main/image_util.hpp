#pragma once

#include <stdint.h>
#include <algorithm>

namespace image {

    /**
     * @brief Draws a bounding box directly onto an RGB565 framebuffer.
     * 
     * @tparam T Type of the box container (e.g., array, std::vector)
     * @param buf Pointer to the RGB565 framebuffer (1D array)
     * @param width Width of the image in pixels
     * @param height Height of the image in pixels
     * @param box Bounding box coordinates [x_min, y_min, x_max, y_max]
     * @param color RGB565 color code (Red = 0xF800, Green = 0x07E0, Blue = 0x001F)
     */
    template <typename T>
    inline void draw_bounding_box(uint16_t *buf, int width, int height, const T& box, uint16_t color) {
        if (!buf) return;

        // Ensure coordinates stay within the frame buffer bounds to prevent DMA memory corruption
        int x_min = std::max(0, (int)box[0]);
        int y_min = std::max(0, (int)box[1]);
        int x_max = std::min(width - 1, (int)box[2]);
        int y_max = std::min(height - 1, (int)box[3]);

        // Draw horizontal lines (Top and Bottom)
        for (int x = x_min; x <= x_max; ++x) {
            buf[y_min * width + x] = color;
            buf[y_max * width + x] = color;
        }

        // Draw vertical lines (Left and Right)
        for (int y = y_min; y <= y_max; ++y) {
            buf[y * width + x_min] = color;
            buf[y * width + x_max] = color;
        }
    }

} // namespace image