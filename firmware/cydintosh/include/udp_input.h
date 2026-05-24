#ifndef UDP_INPUT_H
#define UDP_INPUT_H

#include <stdint.h>

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

#define UDP_INPUT_PORT 5005

#define FLEET_MAX_HOSTS 8
#define FLEET_MAX_NAME  16

typedef struct {
    uint8_t count;
    /* Each entry: name (NUL-terminated), then 1 byte status 'U'/'D'. */
    char    names[FLEET_MAX_HOSTS][FLEET_MAX_NAME];
    char    status[FLEET_MAX_HOSTS]; /* 'U' or 'D' */
} fleet_snapshot_t;

typedef struct {
    uint8_t scancode;
    uint8_t down;
} udp_kbd_event_t;

void udp_input_start(void);
QueueHandle_t udp_input_get_kbd_queue(void);

/* Atomic-snapshot copy of the latest fleet state pushed by bridge.py. */
void udp_input_get_fleet(fleet_snapshot_t *out);

#endif
