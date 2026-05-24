/* OTA receiver — device-pull style.
 *
 * Trigger: POST http://<cyd>/ota/pull?url=http://10.42.0.1:8000/disk.bin
 *
 * The CYD streams the URL into the LittleFS partition, then reboots.
 *
 * Known limitation: works once per CYD boot. Second /ota/pull on the same
 * boot fails because xTaskCreate runs out of contiguous heap after umac
 * has been running. Cure: power-cycle the CYD before each OTA. The "task-
 * spawn-failed" error in the curl output is explicit when this happens.
 */

#include "esp_http_client.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_partition.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <string.h>

static const char *TAG = "ota";

#define OTA_CHUNK 4096

typedef struct {
    char url[256];
} ota_job_t;

static void ota_pull_task(void *arg) {
    ota_job_t *job = (ota_job_t *)arg;
    ESP_LOGI(TAG, "OTA pull start: %s  (free heap=%u)",
             job->url, (unsigned)esp_get_free_heap_size());

    const esp_partition_t *part = esp_partition_find_first(
        ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_LITTLEFS, "disk");
    if (!part) { ESP_LOGE(TAG, "no disk partition"); goto done; }

    esp_http_client_config_t cfg = {
        .url = job->url, .timeout_ms = 30000, .buffer_size = OTA_CHUNK,
    };
    esp_http_client_handle_t client = esp_http_client_init(&cfg);
    if (!client) { ESP_LOGE(TAG, "client_init failed"); goto done; }
    if (esp_http_client_open(client, 0) != ESP_OK) {
        ESP_LOGE(TAG, "open failed");
        esp_http_client_cleanup(client); goto done;
    }
    int total = esp_http_client_fetch_headers(client);
    int status = esp_http_client_get_status_code(client);
    ESP_LOGI(TAG, "HTTP %d, content-length=%d", status, total);
    if (status != 200 || total <= 0 || (uint32_t)total > part->size) {
        ESP_LOGE(TAG, "bad resp (status=%d size=%d)", status, total);
        esp_http_client_close(client); esp_http_client_cleanup(client); goto done;
    }
    ESP_LOGI(TAG, "erasing %u bytes", (unsigned)part->size);
    if (esp_partition_erase_range(part, 0, part->size) != ESP_OK) {
        ESP_LOGE(TAG, "erase failed");
        esp_http_client_close(client); esp_http_client_cleanup(client); goto done;
    }
    char *buf = malloc(OTA_CHUNK);
    if (!buf) {
        ESP_LOGE(TAG, "buf malloc failed");
        esp_http_client_close(client); esp_http_client_cleanup(client); goto done;
    }
    int offset = 0, last_log = 0;
    while (offset < total) {
        int want = total - offset;
        if (want > OTA_CHUNK) want = OTA_CHUNK;
        int n = esp_http_client_read(client, buf, want);
        if (n <= 0) { ESP_LOGW(TAG, "read=%d at %d/%d", n, offset, total); break; }
        if (esp_partition_write(part, offset, buf, n) != ESP_OK) {
            ESP_LOGE(TAG, "write failed at %d", offset); break;
        }
        offset += n;
        if (offset - last_log >= 262144) {
            ESP_LOGI(TAG, "progress %d/%d (%d%%)", offset, total, (offset*100)/total);
            last_log = offset;
        }
    }
    free(buf);
    esp_http_client_close(client);
    esp_http_client_cleanup(client);
    if (offset == total) {
        ESP_LOGI(TAG, "OTA complete (%d bytes), rebooting", offset);
        vTaskDelay(pdMS_TO_TICKS(500));
        esp_restart();
    } else {
        ESP_LOGE(TAG, "OTA incomplete (%d/%d)", offset, total);
    }
done:
    free(job);
    vTaskDelete(NULL);
}

static esp_err_t ota_pull_handler(httpd_req_t *req) {
    size_t qlen = httpd_req_get_url_query_len(req);
    if (qlen == 0 || qlen > 250) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "missing ?url=");
        return ESP_FAIL;
    }
    char query[256];
    if (httpd_req_get_url_query_str(req, query, sizeof(query)) != ESP_OK) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "bad query");
        return ESP_FAIL;
    }
    ota_job_t *job = calloc(1, sizeof(*job));
    if (!job) {
        ESP_LOGE(TAG, "job alloc failed (free heap=%u)",
                 (unsigned)esp_get_free_heap_size());
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "oom-job");
        return ESP_FAIL;
    }
    if (httpd_query_key_value(query, "url", job->url, sizeof(job->url)) != ESP_OK) {
        free(job);
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "missing url");
        return ESP_FAIL;
    }
    BaseType_t res = xTaskCreate(ota_pull_task, "ota_pull", 6144, job, 5, NULL);
    if (res != pdPASS) {
        free(job);
        ESP_LOGE(TAG, "xTaskCreate failed (free heap=%u) — power-cycle CYD",
                 (unsigned)esp_get_free_heap_size());
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR,
                            "task-spawn-failed-power-cycle-cyd");
        return ESP_FAIL;
    }
    httpd_resp_sendstr(req, "started — watch logs\n");
    return ESP_OK;
}

static esp_err_t ota_root_handler(httpd_req_t *req) {
    httpd_resp_sendstr(req,
        "cydintosh OTA (device-pull)\n"
        "  POST /ota/pull?url=<http url>  — fetch URL into LittleFS, reboot\n"
        "  Note: works once per boot. Power-cycle for repeat OTAs.\n");
    return ESP_OK;
}

void ota_server_start(void) {
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.server_port = 80;
    config.recv_wait_timeout = 10;
    config.send_wait_timeout = 10;
    config.max_uri_handlers = 4;
    httpd_handle_t server = NULL;
    if (httpd_start(&server, &config) != ESP_OK) {
        ESP_LOGE(TAG, "httpd_start failed");
        return;
    }
    httpd_uri_t root = {
        .uri = "/", .method = HTTP_GET, .handler = ota_root_handler, .user_ctx = NULL,
    };
    httpd_uri_t pull = {
        .uri = "/ota/pull", .method = HTTP_POST,
        .handler = ota_pull_handler, .user_ctx = NULL,
    };
    httpd_register_uri_handler(server, &root);
    httpd_register_uri_handler(server, &pull);
    ESP_LOGI(TAG, "OTA server up on :80");
}
