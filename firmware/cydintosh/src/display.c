#include "display.h"

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "lcd_cyd.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include <string.h>

static const char *TAG = "display";

static uint16_t *rgb_buf = NULL; // Single RGB buffer for vertical line transfer
static uint8_t *fb_copy = NULL;  // Framebuffer copy for safe transfer

#define RGB_BUF_LINES 4

#ifndef DISP_WIDTH
#define DISP_WIDTH 240
#endif
#ifndef DISP_HEIGHT
#define DISP_HEIGHT 320
#endif

#define FB_COPY_SIZE (DISP_WIDTH * DISP_HEIGHT / 8)

static TaskHandle_t display_task_handle = NULL;
static const uint8_t *current_framebuffer = NULL;
static volatile bool frame_pending = false;

void display_init(void) {
    // Allocate RGB buffer for batch vertical line transfer
    rgb_buf = heap_caps_malloc(DISP_HEIGHT * RGB_BUF_LINES * 2, MALLOC_CAP_8BIT);
    if (rgb_buf == NULL) {
        ESP_LOGE(TAG, "Failed to allocate RGB buffer");
        return;
    }
    ESP_LOGI(TAG, "Allocated RGB buffer: %d bytes for %d lines", DISP_HEIGHT * RGB_BUF_LINES * 2,
             RGB_BUF_LINES);

    fb_copy = heap_caps_malloc(FB_COPY_SIZE, MALLOC_CAP_8BIT);
    if (fb_copy == NULL) {
        ESP_LOGE(TAG, "Failed to allocate framebuffer copy");
        return;
    }
    ESP_LOGI(TAG, "Allocated framebuffer copy: %d bytes", FB_COPY_SIZE);
}

void display_notify_update(void) {
    if (display_task_handle) {
        frame_pending = true;
        xTaskNotifyGive(display_task_handle);
    }
}

static void display_task(void *arg) {
    ESP_LOGI(TAG, "Display task started on Core %d", xPortGetCoreID());

    while (1) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);

        if (frame_pending && current_framebuffer) {
            // Copy framebuffer at the start of transfer
            // This copy is held until the full LCD update completes
            memcpy(fb_copy, current_framebuffer, FB_COPY_SIZE);
            frame_pending = false;

            /* Landscape rotation: Mac framebuffer is DISP_WIDTH(320) x DISP_HEIGHT(240).
             * Panel is in upstream portrait MADCTL — its native orientation is
             * 240 wide x 320 tall. We rotate 90° in firmware by reading the fb
             * in rotated order and sending horizontal strips to the panel.
             *
             * Mapping: panel(px, py) ← fb(bx=py, by=px). For each panel row py,
             * fetch buffer COLUMN bx=py (240 pixels by∈[0,240)). */
            const int mac_bytes_per_row = DISP_WIDTH / 8;  // 40 for 320-wide fb
            const int panel_w = DISP_HEIGHT;  // 240 — panel-native width
            const int panel_h = DISP_WIDTH;   // 320 — panel-native height

            for (int py = 0; py < panel_h; py += RGB_BUF_LINES) {
                int rows = (py + RGB_BUF_LINES > panel_h) ? (panel_h - py) : RGB_BUF_LINES;

                /* rgb_buf row-major: rows of panel_w (240) pixels each. */
                for (int r = 0; r < rows; r++) {
                    int bx = py + r;  // fb column (0..319), 180° rotated from prior orientation
                    int byte_offset_base = bx / 8;
                    int bit_offset = 7 - (bx % 8);

                    for (int px = 0; px < panel_w; px++) {
                        int by = (panel_w - 1) - px;  // fb row (0..239), flipped for 180°
                        int byte_offset = by * mac_bytes_per_row + byte_offset_base;
                        uint8_t pixel = (fb_copy[byte_offset] >> bit_offset) & 1;
                        rgb_buf[r * panel_w + px] = pixel ? 0xFFFF : 0x0000;
                    }
                }

                lcd_draw_bitmap(0, py, panel_w, rows, (const uint8_t *)rgb_buf);
                lcd_wait_trans_complete();
            }
        }
    }
}

void display_task_start(int core, int priority) {
    if (display_task_handle != NULL) {
        ESP_LOGW(TAG, "Display task already running");
        return;
    }

    BaseType_t ret = xTaskCreatePinnedToCore(display_task, "display_task", 4096, NULL, priority,
                                             &display_task_handle, core);

    if (ret != pdPASS) {
        ESP_LOGE(TAG, "Failed to create display task");
    } else {
        ESP_LOGI(TAG, "Display task created on Core %d with priority %d", core, priority);
    }
}

void display_set_framebuffer(const uint8_t *fb) {
    current_framebuffer = fb;
}