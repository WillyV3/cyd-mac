#include "umac_ipc.h"

#include "esp_log.h"
#include "hw_control.h"
#include "mqtt_cyd.h"
#include "string.h"
#include "udp_input.h"
#include "wifi_info.h"

#include "lwip/sockets.h"

static const char *TAG = "umac_ipc";

/* chip's IP on its own private AP (the CYD always joins cyd-mac
 * regardless of where Willy is, so this is stable wherever we go). */
#define CHIP_IP    "10.42.0.1"
#define FILE_PORT  5006

static umac_ipc_request_t req;
static umac_ipc_response_t resp;

/* Send a UDP packet to chip's file server and wait for the reply.
 * `out` receives the reply bytes (up to out_max). Returns reply length
 * or -1 on error/timeout. */
static int chip_file_rpc(const uint8_t *send_buf, int send_len,
                         uint8_t *out, int out_max) {
    int sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sock < 0) { ESP_LOGE(TAG, "socket: %d", errno); return -1; }
    struct timeval tv = {.tv_sec = 1, .tv_usec = 500000};
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

    struct sockaddr_in to = {0};
    to.sin_family = AF_INET;
    to.sin_port = htons(FILE_PORT);
    inet_aton(CHIP_IP, &to.sin_addr);

    int rc = sendto(sock, send_buf, send_len, 0,
                    (struct sockaddr *)&to, sizeof(to));
    if (rc < 0) { ESP_LOGE(TAG, "sendto: %d", errno); close(sock); return -1; }

    int n = recv(sock, out, out_max, 0);
    close(sock);
    if (n < 0) { ESP_LOGW(TAG, "recv timeout"); return -1; }
    return n;
}

/* Pull the [namelen][name] prefix off req.data into a 0-terminated
 * C string. Returns name length (0 = invalid). */
static int parse_name(char *out, size_t out_len) {
    if (req.len < 1) return 0;
    uint8_t nl = req.data[0];
    if (nl == 0 || nl > 63 || nl + 1 > req.len) return 0;
    if (nl + 1 > (int)out_len) return 0;
    for (int i = 0; i < nl; i++) {
        char c = (char)req.data[1 + i];
        if (c == '/' || c == ' ' || c == '\0' || c == '\n') return 0;
        out[i] = c;
    }
    out[nl] = '\0';
    return nl;
}

static void process_command(void) {
    resp.status = 0;
    resp.len = 0;

    switch (req.cmd) {
    case CMD_PING:
        resp.data[0] = req.data[0];
        resp.len = 1;
        break;

    case CMD_GET_WIFI_LIST:
        wifi_get_ap_list(&resp);
        break;

    case CMD_GET_WIFI_STATUS:
        wifi_get_status(&resp);
        break;

    case CMD_GET_WEATHER_DATA:
        if (req.len >= 1) {
            uint8_t last_seq = req.data[0];
            uint8_t current_seq = mqtt_weather_get_seq();

            if (current_seq != last_seq) {
                WeatherData *weather = mqtt_weather_get_data();
                size_t data_size = sizeof(WeatherData);
                if (data_size <= 254) {
                    memcpy(resp.data, weather, data_size);
                    resp.len = data_size;
                    resp.status = WEATHER_STATUS_UPDATED;
                    ESP_LOGI(TAG, "Weather data sent (seq %d -> %d)", last_seq, current_seq);
                } else {
                    resp.status = 0xFF;
                    ESP_LOGE(TAG, "WeatherData too large for IPC");
                }
            } else {
                resp.status = WEATHER_STATUS_NOT_CHANGED;
                ESP_LOGI(TAG, "Weather seq unchanged (%d)", current_seq);
            }
        } else {
            resp.status = 0xFF;
        }
        break;

    case CMD_GET_UNITS:
        strncpy((char *)resp.data, WEATHER_TEMP_UNIT, 7);
        resp.data[7] = '\0';
        strncpy((char *)resp.data + 8, WEATHER_WIND_UNIT, 7);
        resp.data[15] = '\0';
        resp.len = 16;
        resp.status = 0;
        break;

    case CMD_GET_HW_STATE:
        if (req.len >= 1) {
            uint8_t last_seq = req.data[0];
            uint8_t current_seq = hw_get_seq();

            if (current_seq != last_seq) {
                HwState *state = hw_get_state();
                size_t data_size = sizeof(HwState);
                if (data_size <= 254) {
                    memcpy(resp.data, state, data_size);
                    resp.len = data_size;
                    resp.status = HW_STATUS_UPDATED;
                    ESP_LOGI(TAG, "HW state sent (seq %d -> %d)", last_seq, current_seq);
                } else {
                    resp.status = 0xFF;
                }
            } else {
                resp.status = HW_STATUS_NOT_CHANGED;
            }
        } else {
            resp.status = 0xFF;
        }
        break;

    case CMD_SET_BACKLIGHT:
        if (req.len >= 1) {
            hw_set_backlight(req.data[0]);
            resp.status = 0;
        } else {
            resp.status = 0xFF;
        }
        break;

    case CMD_SET_LED_RGB:
        if (req.len >= 3) {
            hw_set_led_rgb(req.data[0], req.data[1], req.data[2]);
            resp.status = 0;
        } else {
            resp.status = 0xFF;
        }
        break;

    case CMD_FILE_LIST: {
        /* Send "LIST" to chip, expect "L name1\nname2\n..." back. */
        uint8_t reply[1500];
        int n = chip_file_rpc((const uint8_t *)"LIST", 4, reply, sizeof(reply));
        if (n < 2 || reply[0] != 'L') { resp.status = 0xFE; resp.len = 0; break; }
        /* Skip "L " then translate newlines to NULs for the Mac side. */
        int src = 2;
        resp.len = 0;
        while (src < n && resp.len < sizeof(resp.data) - 1) {
            uint8_t c = reply[src++];
            if (c == '\n') {
                /* end-of-name separator */
                resp.data[resp.len++] = '\0';
            } else {
                resp.data[resp.len++] = c;
            }
        }
        /* Ensure trailing NUL after last name */
        if (resp.len > 0 && resp.data[resp.len - 1] != '\0' &&
            resp.len < sizeof(resp.data))
            resp.data[resp.len++] = '\0';
        resp.status = 0;
        break;
    }

    case CMD_FILE_OPEN: {
        char name[64];
        if (!parse_name(name, sizeof(name))) { resp.status = 0xFF; break; }
        char cmdbuf[80];
        int cl = snprintf(cmdbuf, sizeof(cmdbuf), "SIZE %s", name);
        uint8_t reply[64];
        int n = chip_file_rpc((uint8_t *)cmdbuf, cl, reply, sizeof(reply));
        if (n < 2) { resp.status = 0xFE; break; }
        if (reply[0] != 'S') { resp.status = 0xFE; resp.len = 0; break; }
        long sz = 0;
        for (int i = 2; i < n && reply[i] >= '0' && reply[i] <= '9'; i++)
            sz = sz * 10 + (reply[i] - '0');
        resp.data[0] = (sz >> 24) & 0xff;
        resp.data[1] = (sz >> 16) & 0xff;
        resp.data[2] = (sz >> 8) & 0xff;
        resp.data[3] = sz & 0xff;
        resp.len = 4;
        resp.status = 0;
        break;
    }

    case CMD_FILE_READ: {
        char name[64];
        int nl = parse_name(name, sizeof(name));
        if (!nl || req.len < 1 + nl + 4) { resp.status = 0xFF; break; }
        uint32_t off = ((uint32_t)req.data[1 + nl] << 24) |
                       ((uint32_t)req.data[2 + nl] << 16) |
                       ((uint32_t)req.data[3 + nl] << 8)  |
                        (uint32_t)req.data[4 + nl];
        char cmdbuf[96];
        int cl = snprintf(cmdbuf, sizeof(cmdbuf), "READ %s %u", name, (unsigned)off);
        uint8_t reply[300];
        int n = chip_file_rpc((uint8_t *)cmdbuf, cl, reply, sizeof(reply));
        if (n < 2 || reply[0] != 'D') { resp.status = 0xFE; resp.len = 0; break; }
        int payload = n - 2; /* skip "D " */
        if (payload > 250) payload = 250;
        memcpy(resp.data, reply + 2, payload);
        resp.len = (uint8_t)payload;
        resp.status = 0;
        break;
    }

    case CMD_FILE_WRITE: {
        char name[64];
        int nl = parse_name(name, sizeof(name));
        if (!nl || req.len < 1 + nl + 4) { resp.status = 0xFF; break; }
        uint32_t off = ((uint32_t)req.data[1 + nl] << 24) |
                       ((uint32_t)req.data[2 + nl] << 16) |
                       ((uint32_t)req.data[3 + nl] << 8)  |
                        (uint32_t)req.data[4 + nl];
        uint8_t *payload = &req.data[1 + nl + 4];
        int paylen = req.len - (1 + nl + 4);
        /* "WRITE <name> <off>\n<body>" */
        uint8_t buf[400];
        int header = snprintf((char *)buf, sizeof(buf), "WRITE %s %u\n", name, (unsigned)off);
        if (header + paylen > (int)sizeof(buf)) { resp.status = 0xFD; break; }
        memcpy(buf + header, payload, paylen);
        uint8_t reply[16];
        int n = chip_file_rpc(buf, header + paylen, reply, sizeof(reply));
        if (n >= 2 && reply[0] == 'O' && reply[1] == 'K') {
            resp.status = 0; resp.len = 0;
        } else {
            resp.status = 0xFC; resp.len = 0;
        }
        break;
    }

    case CMD_GET_TIME: {
        /* Fetch wall-clock from chip-bridge ("TIME" → "T <unix_seconds>")
         * and return Mac-epoch seconds (1904) as 4 big-endian bytes. The
         * Mac has no RTC; this is how it learns the date. */
        uint8_t reply[64];
        int n = chip_file_rpc((const uint8_t *)"TIME", 4, reply, sizeof(reply));
        if (n < 3 || reply[0] != 'T' || reply[1] != ' ') {
            resp.status = 0xFB; resp.len = 0;
            break;
        }
        /* Parse decimal Unix seconds starting at reply+2. */
        unsigned long unix_s = 0;
        for (int i = 2; i < n; i++) {
            if (reply[i] < '0' || reply[i] > '9') break;
            unix_s = unix_s * 10 + (reply[i] - '0');
        }
        /* Mac epoch = 1904-01-01; Unix epoch = 1970-01-01. Delta = 2082844800s. */
        unsigned long mac_s = unix_s + 2082844800UL;
        resp.data[0] = (uint8_t)((mac_s >> 24) & 0xff);
        resp.data[1] = (uint8_t)((mac_s >> 16) & 0xff);
        resp.data[2] = (uint8_t)((mac_s >> 8)  & 0xff);
        resp.data[3] = (uint8_t)( mac_s        & 0xff);
        resp.len = 4;
        resp.status = 0;
        break;
    }

    case CMD_GET_FLEET: {
        fleet_snapshot_t snap;
        udp_input_get_fleet(&snap);
        int pos = 0;
        if (pos < (int)sizeof(resp.data)) resp.data[pos++] = snap.count;
        for (int i = 0; i < snap.count; i++) {
            int nl = strlen(snap.names[i]);
            if (pos + nl + 2 > (int)sizeof(resp.data)) break;
            memcpy(&resp.data[pos], snap.names[i], nl);
            pos += nl;
            resp.data[pos++] = '\0';
            resp.data[pos++] = (uint8_t)snap.status[i];
        }
        resp.len = (uint8_t)pos;
        resp.status = 0;
        break;
    }

    default:
        resp.status = 0xFF;
        break;
    }
}

void umac_ipc_init(void) {
    memset(&req, 0, sizeof(req));
    memset(&resp, 0, sizeof(resp));
}

void umac_ipc_write(uint8_t offset, uint8_t value) {
    if (offset == 0) {
        req.cmd = value;
    } else if (offset == 1) {
        req.len = value;
        process_command();
    } else if (offset < UMAC_IPC_RANGE) {
        req.data[offset - 2] = value;
    }
}

uint8_t umac_ipc_read(uint8_t offset) {
    if (offset == 0) {
        return resp.status;
    } else if (offset == 1) {
        return resp.len;
    } else if (offset < UMAC_IPC_RANGE) {
        return resp.data[offset - 2];
    }
    return 0;
}