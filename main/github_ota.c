#include "github_ota.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_http_client.h"
#include "esp_https_ota.h"
#include "esp_crt_bundle.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "nvs.h"

static const char *TAG = "github_ota";
static const char *NVS_NS = "ai_gauge";

static char s_manifest_url[192] = DEFAULT_OTA_MANIFEST_URL;
static char s_status[64] = "Idle";
static char s_remote_ver[24] = "";
static volatile bool s_checking = false;
static bool s_auto_started = false;

static int parse_semver(const char *s, int *maj, int *min, int *pat) {
    *maj = *min = *pat = 0;
    if (!s) return 0;
    if (*s == 'v' || *s == 'V') s++;
    return sscanf(s, "%d.%d.%d", maj, min, pat);
}

static bool is_newer_version(const char *remote, const char *local) {
    int rmaj, rmin, rpat, lmaj, lmin, lpat;
    if (parse_semver(remote, &rmaj, &rmin, &rpat) < 2) return false;
    parse_semver(local, &lmaj, &lmin, &lpat);
    if (rmaj != lmaj) return rmaj > lmaj;
    if (rmin != lmin) return rmin > lmin;
    return rpat > lpat;
}

static bool json_extract_str(const char *json, const char *key, char *out, size_t out_len) {
    char pat[40];
    snprintf(pat, sizeof(pat), "\"%s\"", key);
    const char *p = strstr(json, pat);
    if (!p) return false;
    p = strchr(p + strlen(pat), ':');
    if (!p) return false;
    p++;
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    if (*p != '\"') return false;
    p++;
    size_t i = 0;
    while (*p && *p != '\"' && i + 1 < out_len) {
        out[i++] = *p++;
    }
    out[i] = '\0';
    return i > 0;
}

static void save_url_nvs(const char *url) {
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_str(h, "ota_url", url);
        nvs_commit(h);
        nvs_close(h);
    }
}

void github_ota_init(void) {
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READONLY, &h) == ESP_OK) {
        size_t len = sizeof(s_manifest_url);
        if (nvs_get_str(h, "ota_url", s_manifest_url, &len) == ESP_OK && s_manifest_url[0] != '\0') {
            ESP_LOGI(TAG, "Loaded OTA URL: %s", s_manifest_url);
        } else {
            strncpy(s_manifest_url, DEFAULT_OTA_MANIFEST_URL, sizeof(s_manifest_url) - 1);
        }
        nvs_close(h);
    }
}

void github_ota_set_url(const char *url) {
    if (!url || url[0] == '\0') return;
    snprintf(s_manifest_url, sizeof(s_manifest_url), "%s", url);
    save_url_nvs(s_manifest_url);
    ESP_LOGI(TAG, "Updated OTA URL: %s", s_manifest_url);
}

void github_ota_get_info(char *url_out, size_t url_len,
                         char *status_out, size_t status_len,
                         char *remote_ver_out, size_t rv_len) {
    if (url_out && url_len) snprintf(url_out, url_len, "%s", s_manifest_url);
    if (status_out && status_len) snprintf(status_out, status_len, "%s", s_status);
    if (remote_ver_out && rv_len) snprintf(remote_ver_out, rv_len, "%s", s_remote_ver);
}

typedef struct {
    char *buf;
    int cap;
    int len;
} http_buf_t;

static esp_err_t http_event_cb(esp_http_client_event_t *evt) {
    http_buf_t *hb = (http_buf_t *)evt->user_data;
    if (evt->event_id == HTTP_EVENT_ON_DATA && hb && evt->data_len > 0) {
        int space = hb->cap - 1 - hb->len;
        if (space > 0) {
            int n = evt->data_len < space ? evt->data_len : space;
            memcpy(hb->buf + hb->len, evt->data, (size_t)n);
            hb->len += n;
            hb->buf[hb->len] = '\0';
        }
    }
    return ESP_OK;
}

static void ota_check_task(void *arg) {
    s_checking = true;
    snprintf(s_status, sizeof(s_status), "Checking...");
    char fetch_url[256];
    long long cb = (long long)(esp_timer_get_time() / 1000000LL);
    snprintf(fetch_url, sizeof(fetch_url), "%s%scb=%lld",
             s_manifest_url, strchr(s_manifest_url, '?') ? "&" : "?", cb);
    ESP_LOGI(TAG, "Checking manifest: %s", fetch_url);

    char body[768] = {0};
    http_buf_t hb = { .buf = body, .cap = sizeof(body), .len = 0 };

    esp_http_client_config_t cfg = {
        .url = fetch_url,
        .timeout_ms = 12000,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .event_handler = http_event_cb,
        .user_data = &hb,
        .max_redirection_count = 5,
    };

    esp_http_client_handle_t client = esp_http_client_init(&cfg);
    if (!client) {
        snprintf(s_status, sizeof(s_status), "HTTP init error");
        s_checking = false;
        vTaskDelete(NULL);
        return;
    }

    esp_err_t err = esp_http_client_perform(client);
    int code = esp_http_client_get_status_code(client);
    esp_http_client_cleanup(client);

    if (err != ESP_OK || code != 200 || hb.len == 0) {
        snprintf(s_status, sizeof(s_status), "Check failed (HTTP %d)", code);
        ESP_LOGW(TAG, "Manifest fetch failed: err=%s code=%d", esp_err_to_name(err), code);
        s_checking = false;
        vTaskDelete(NULL);
        return;
    }

    char remote_ver[24] = {0};
    char bin_url[256] = {0};
    if (!json_extract_str(body, "version", remote_ver, sizeof(remote_ver)) ||
        !json_extract_str(body, "url", bin_url, sizeof(bin_url))) {
        snprintf(s_status, sizeof(s_status), "Invalid version.json");
        ESP_LOGW(TAG, "Invalid JSON: %s", body);
        s_checking = false;
        vTaskDelete(NULL);
        return;
    }

    snprintf(s_remote_ver, sizeof(s_remote_ver), "%s", remote_ver);
    ESP_LOGI(TAG, "Local v%s / Remote v%s", APP_VERSION, remote_ver);

    if (!is_newer_version(remote_ver, APP_VERSION)) {
        snprintf(s_status, sizeof(s_status), "Up to date (v%s)", APP_VERSION);
        s_checking = false;
        vTaskDelete(NULL);
        return;
    }

    snprintf(s_status, sizeof(s_status), "Updating to v%s...", remote_ver);
    ESP_LOGI(TAG, "Downloading OTA from: %s", bin_url);

    esp_http_client_config_t ota_http = {
        .url = bin_url,
        .timeout_ms = 20000,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .keep_alive_enable = true,
        .max_redirection_count = 5,
    };
    esp_https_ota_config_t ota_cfg = {
        .http_config = &ota_http,
    };

    err = esp_https_ota(&ota_cfg);
    if (err == ESP_OK) {
        snprintf(s_status, sizeof(s_status), "Updated! Rebooting...");
        ESP_LOGI(TAG, "GitHub Pull OTA success! Rebooting into v%s", remote_ver);
        vTaskDelay(pdMS_TO_TICKS(1000));
        esp_restart();
    } else {
        snprintf(s_status, sizeof(s_status), "OTA failed (%s)", esp_err_to_name(err));
        ESP_LOGE(TAG, "esp_https_ota failed: %s", esp_err_to_name(err));
    }

    s_checking = false;
    vTaskDelete(NULL);
}

void github_ota_trigger_check(void) {
    if (s_checking) return;
    xTaskCreate(ota_check_task, "gh_ota", 8192, NULL, 4, NULL);
}

static void auto_poll_task(void *arg) {
    // Wait 12s after Wi-Fi connect for NTP/DHCP to settle
    vTaskDelay(pdMS_TO_TICKS(12000));
    while (1) {
        github_ota_trigger_check();
        // Check again every 6 hours
        vTaskDelay(pdMS_TO_TICKS(6UL * 60UL * 60UL * 1000UL));
    }
}

void github_ota_start_auto_task(void) {
    if (s_auto_started) return;
    s_auto_started = true;
    xTaskCreate(auto_poll_task, "gh_ota_poll", 3072, NULL, 3, NULL);
}
