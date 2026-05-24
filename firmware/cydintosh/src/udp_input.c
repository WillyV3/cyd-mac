/* UDP input bridge — receives keyboard + mouse events from Pi-side bridge
 * (chip Pi Zero 2W) over WiFi and injects them into umac.
 *
 * Text protocol, one event per UDP packet, newline-terminated optional:
 *   K D 32     keyboard scancode 0x32 (hex), Down
 *   K U 32     keyboard scancode 0x32 (hex), Up
 *   M D -5 3   mouse Delta: dx=-5 dy=3
 *   M B 1      mouse Button down (1) or up (0)
 *
 * Mouse events are pushed into the existing touch_mouse_queue so the umac
 * main loop processes them the same way as touch deltas.
 * Keyboard events get their own queue, drained from main loop.
 */

#include "udp_input.h"

#include "esp_log.h"
#include "touch_cyd.h"

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "lwip/sockets.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

static const char *TAG = "udp_input";

static QueueHandle_t kbd_queue = NULL;

/* Fleet snapshot, pushed by bridge.py. Guarded by a spinlock-light: writes
 * happen on the udp task, reads on the umac task — uint reads/writes are
 * atomic on ESP32 and we accept tearing of the count field briefly. */
static fleet_snapshot_t fleet_state = {0};

void udp_input_get_fleet(fleet_snapshot_t *out) {
    memcpy(out, &fleet_state, sizeof(*out));
}

static void parse_fleet(const char *line, int n) {
    /* "F name1=U name2=D ..."  — already past the leading "F ". */
    fleet_snapshot_t next = {0};
    int i = 0;
    while (i < n && next.count < FLEET_MAX_HOSTS) {
        while (i < n && line[i] == ' ') i++;
        if (i >= n) break;
        int name_start = i;
        while (i < n && line[i] != '=' && line[i] != ' ') i++;
        int name_len = i - name_start;
        if (i >= n || line[i] != '=' || name_len == 0) break;
        i++; /* skip '=' */
        if (i >= n) break;
        char st = line[i++];
        if (st != 'U' && st != 'D') st = 'D';
        if (name_len > FLEET_MAX_NAME - 1) name_len = FLEET_MAX_NAME - 1;
        memcpy(next.names[next.count], line + name_start, name_len);
        next.names[next.count][name_len] = '\0';
        next.status[next.count] = st;
        next.count++;
    }
    fleet_state = next;
}

/* Persistent mouse button state. M B updates it, M D reads it.
 * Without this, moving the stick while holding the click button would
 * auto-release the button (M D used to hardcode .pressed = 0), breaking drag. */
static uint8_t mouse_btn_state = 0;

QueueHandle_t udp_input_get_kbd_queue(void) {
    return kbd_queue;
}

static void parse_packet(const char *buf, int len) {
    /* buf may not be NUL-terminated and may include trailing newline.
     * Fleet packets ("F name1=U name2=D ...") get long; 256 is enough
     * for FLEET_MAX_HOSTS=8 with FLEET_MAX_NAME=16. */
    char line[256];
    int n = (len < (int)sizeof(line) - 1) ? len : (int)sizeof(line) - 1;
    memcpy(line, buf, n);
    line[n] = '\0';
    /* Strip trailing newline/CR. */
    while (n > 0 && (line[n - 1] == '\n' || line[n - 1] == '\r')) {
        line[--n] = '\0';
    }

    if (n < 3) {
        return;
    }

    if (line[0] == 'F') {
        /* Fleet status push from chip. */
        int off = 1;
        if (off < n && line[off] == ' ') off++;
        parse_fleet(line + off, n - off);
        return;
    }

    if (line[0] == 'K') {
        /* K D|U <hex_scancode> */
        char dir = line[2];
        unsigned scancode = (unsigned)strtoul(line + 4, NULL, 16);
        udp_kbd_event_t ev = {.scancode = (uint8_t)scancode, .down = (dir == 'D') ? 1 : 0};
        if (kbd_queue) {
            xQueueSend(kbd_queue, &ev, 0);
        }
        ESP_LOGD(TAG, "KBD %c 0x%02x", dir, scancode);
    } else if (line[0] == 'M') {
        QueueHandle_t mq = touch_get_mouse_queue();
        if (mq == NULL) {
            return;
        }
        if (line[2] == 'D') {
            /* M D <dx> <dy> */
            char *p = line + 4;
            int dx = (int)strtol(p, &p, 10);
            int dy = (int)strtol(p, &p, 10);
            mouse_delta_t md = {.dx = (int16_t)dx, .dy = (int16_t)dy, .pressed = mouse_btn_state};
            xQueueSend(mq, &md, 0);
            ESP_LOGD(TAG, "MOUSE D %d %d btn=%d", dx, dy, mouse_btn_state);
        } else if (line[2] == 'B') {
            int b = atoi(line + 4);
            mouse_btn_state = (uint8_t)(b ? 1 : 0);
            mouse_delta_t md = {.dx = 0, .dy = 0, .pressed = mouse_btn_state};
            xQueueSend(mq, &md, 0);
            ESP_LOGD(TAG, "MOUSE B %d", b);
        }
    }
}

static void udp_input_task(void *arg) {
    ESP_LOGI(TAG, "UDP input task starting on port %d", UDP_INPUT_PORT);

    int sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sock < 0) {
        ESP_LOGE(TAG, "socket() failed: errno %d", errno);
        vTaskDelete(NULL);
        return;
    }

    struct sockaddr_in addr = {0};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(UDP_INPUT_PORT);
    if (bind(sock, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        ESP_LOGE(TAG, "bind() failed: errno %d", errno);
        close(sock);
        vTaskDelete(NULL);
        return;
    }

    ESP_LOGI(TAG, "UDP input listening on :%d", UDP_INPUT_PORT);

    char buf[128];
    while (1) {
        struct sockaddr_in from = {0};
        socklen_t fromlen = sizeof(from);
        int n = recvfrom(sock, buf, sizeof(buf), 0, (struct sockaddr *)&from, &fromlen);
        if (n > 0) {
            parse_packet(buf, n);
        }
    }
}

void udp_input_start(void) {
    if (kbd_queue == NULL) {
        kbd_queue = xQueueCreate(16, sizeof(udp_kbd_event_t));
        if (kbd_queue == NULL) {
            ESP_LOGE(TAG, "Failed to create kbd queue");
            return;
        }
    }
    xTaskCreatePinnedToCore(udp_input_task, "udp_input", 4096, NULL, 5, NULL, 0);
}
