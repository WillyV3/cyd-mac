#ifndef UMAC_IPC_H
#define UMAC_IPC_H

#include <stdint.h>

#define UMAC_IPC_BASE_ADDR 0xF00000
#define UMAC_IPC_RANGE     0x100

// CMD assignments by application (for future extensibility)
// 0x0x: Common/System
// 0x1x: WiFi (WiFiApp)
// 0x2x: Weather (WeatherApp)
// 0x3x: Hardware Control (CydCtlApp)
// 0x4x: File storage (WriterApp + future)

#define CMD_PING 0x00

#define CMD_GET_WIFI_LIST   0x10
#define CMD_GET_WIFI_STATUS 0x11

#define CMD_GET_WEATHER_DATA 0x20
#define CMD_GET_UNITS        0x21

#define CMD_GET_HW_STATE  0x30
#define CMD_SET_BACKLIGHT 0x31
#define CMD_SET_LED_RGB   0x32

/* File storage — plain text files in /disk/writer/ on LittleFS.
 * Bypasses HFS/umac-disc entirely. */
#define CMD_FILE_LIST  0x40 /* req: empty; resp: NUL-separated names */
#define CMD_FILE_OPEN  0x41 /* req: [namelen][name]; resp: [size:4] big-endian (or status!=0) */
#define CMD_FILE_READ  0x42 /* req: [namelen][name][off:4]; resp: [data] (up to 250 bytes) */
#define CMD_FILE_WRITE 0x43 /* req: [namelen][name][off:4][data]; resp: empty. off==0 truncates */

/* Fleet — chip pushes status snapshots over UDP, ESP32 caches, IPC returns. */
#define CMD_GET_FLEET 0x50 /* req: empty; resp: [count][name1\0 status1][name2\0 status2]... */
#define CMD_GET_TIME  0x51 /* req: empty; resp: 4 bytes big-endian Mac-epoch seconds */

#define WEATHER_STATUS_UPDATED     0x00
#define WEATHER_STATUS_NOT_CHANGED 0x01

#define HW_STATUS_UPDATED     0x00
#define HW_STATUS_NOT_CHANGED 0x01

typedef struct {
    uint8_t cmd;
    uint8_t len;
    uint8_t data[254];
} umac_ipc_request_t;

typedef struct {
    uint8_t status;
    uint8_t len;
    uint8_t data[254];
} umac_ipc_response_t;

void umac_ipc_init(void);
uint8_t umac_ipc_read(uint8_t offset);
void umac_ipc_write(uint8_t offset, uint8_t value);

#endif