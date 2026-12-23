#include "web_ota.h"
#include "github_ota.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/event_groups.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_http_server.h"
#include "esp_ota_ops.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_sntp.h"
#include "nvs.h"
#include "nvs_flash.h"
#include <sys/time.h>
#include <time.h>

static const char *TAG = "web_ota";
static const char *NVS_NS = "ai_gauge";

#define AP_SSID_DEFAULT "AI-Gauge-Setup"
#define WIFI_CONNECTED_BIT BIT0
#define WIFI_FAIL_BIT      BIT1

static EventGroupHandle_t s_wifi_events = NULL;
static app_config_t *s_cfg = NULL;
static app_state_cb_t s_on_update = NULL;
static httpd_handle_t s_server = NULL;
static int s_retry_num = 0;
static char s_ip_str[32] = "AP: " AP_SSID_DEFAULT;
static bool s_ap_mode = true;

static void save_wifi_creds(const char *ssid, const char *pass) {
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_str(h, "ssid", ssid);
        nvs_set_str(h, "pass", pass);
        nvs_commit(h);
        nvs_close(h);
    }
}

static bool load_wifi_creds(char *ssid, size_t ssid_len, char *pass, size_t pass_len) {
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READONLY, &h) != ESP_OK) return false;
    esp_err_t e1 = nvs_get_str(h, "ssid", ssid, &ssid_len);
    esp_err_t e2 = nvs_get_str(h, "pass", pass, &pass_len);
    nvs_close(h);
    return (e1 == ESP_OK && ssid[0] != '\0' && e2 == ESP_OK);
}

static void save_display_settings(void) {
    if (!s_cfg) return;
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_u8(h, "bright", s_cfg->brightness);
        nvs_set_u8(h, "rot", s_cfg->rotation);
        nvs_set_str(h, "brand", s_cfg->brand);
        nvs_set_str(h, "subbrand", s_cfg->subbrand);
        nvs_commit(h);
        nvs_close(h);
    }
}

static void load_display_settings(void) {
    if (!s_cfg) return;
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READONLY, &h) != ESP_OK) return;
    uint8_t b = s_cfg->brightness, r = s_cfg->rotation;
    if (nvs_get_u8(h, "bright", &b) == ESP_OK && b >= 5 && b <= 100) s_cfg->brightness = b;
    if (nvs_get_u8(h, "rot", &r) == ESP_OK && r <= 3) s_cfg->rotation = r;
    size_t l1 = sizeof(s_cfg->brand), l2 = sizeof(s_cfg->subbrand);
    nvs_get_str(h, "brand", s_cfg->brand, &l1);
    nvs_get_str(h, "subbrand", s_cfg->subbrand, &l2);
    nvs_close(h);
}

void web_ota_get_status(char *out, size_t out_len, bool *is_ap) {
    if (out && out_len > 0) {
        snprintf(out, out_len, "%s", s_ip_str);
    }
    if (is_ap) *is_ap = s_ap_mode;
}

static void wifi_event_handler(void *arg, esp_event_base_t base, int32_t id, void *data) {
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        if (s_retry_num < 8) {
            esp_wifi_connect();
            s_retry_num++;
        } else {
            xEventGroupSetBits(s_wifi_events, WIFI_FAIL_BIT);
        }
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *event = (ip_event_got_ip_t *)data;
        snprintf(s_ip_str, sizeof(s_ip_str), IPSTR, IP2STR(&event->ip_info.ip));
        s_ap_mode = false;
        s_retry_num = 0;
        ESP_LOGI(TAG, "Got IP: %s", s_ip_str);
        xEventGroupSetBits(s_wifi_events, WIFI_CONNECTED_BIT);
    }
}

static void start_softap(void) {
    wifi_config_t ap_cfg = { 0 };
    strncpy((char *)ap_cfg.ap.ssid, AP_SSID_DEFAULT, sizeof(ap_cfg.ap.ssid));
    ap_cfg.ap.ssid_len = (uint8_t)strlen(AP_SSID_DEFAULT);
    ap_cfg.ap.channel = 1;
    ap_cfg.ap.max_connection = 4;
    ap_cfg.ap.authmode = WIFI_AUTH_OPEN;

    esp_wifi_set_mode(WIFI_MODE_AP);
    esp_wifi_set_config(WIFI_IF_AP, &ap_cfg);
    esp_wifi_start();

    s_ap_mode = true;
    snprintf(s_ip_str, sizeof(s_ip_str), "AP: 192.168.4.1");
    ESP_LOGI(TAG, "Started SoftAP '%s' (http://192.168.4.1)", AP_SSID_DEFAULT);
}

// Minimal JSON float/string parser (avoids pulling extra libs)
static bool json_get_float(const char *json, const char *key, float *out) {
    char pat[40];
    snprintf(pat, sizeof(pat), "\"%s\"", key);
    const char *p = strstr(json, pat);
    if (!p) return false;
    p = strchr(p + strlen(pat), ':');
    if (!p) return false;
    p++;
    while (*p == ' ' || *p == '\t') p++;
    char *end = NULL;
    float v = strtof(p, &end);
    if (end == p) return false;
    *out = v;
    return true;
}

static bool json_get_bool(const char *json, const char *key, bool *out) {
    char pat[40];
    snprintf(pat, sizeof(pat), "\"%s\"", key);
    const char *p = strstr(json, pat);
    if (!p) return false;
    p = strchr(p + strlen(pat), ':');
    if (!p) return false;
    p++;
    while (*p == ' ' || *p == '\t') p++;
    if (strncmp(p, "true", 4) == 0) { *out = true; return true; }
    if (strncmp(p, "false", 5) == 0) { *out = false; return true; }
    return false;
}

static bool json_get_string(const char *json, const char *key, char *out, size_t out_len) {
    char pat[40];
    snprintf(pat, sizeof(pat), "\"%s\"", key);
    const char *p = strstr(json, pat);
    if (!p) return false;
    p = strchr(p + strlen(pat), ':');
    if (!p) return false;
    p++;
    while (*p == ' ' || *p == '\t') p++;
    if (*p != '\"') return false;
    p++;
    size_t i = 0;
    while (*p && *p != '\"' && i + 1 < out_len) {
        out[i++] = *p++;
    }
    out[i] = '\0';
    return true;
}

static int read_req_body(httpd_req_t *req, char *buf, size_t buf_len) {
    if (req->content_len <= 0 || (size_t)req->content_len >= buf_len) return -1;
    size_t got = 0;
    while (got < (size_t)req->content_len) {
        int r = httpd_req_recv(req, buf + got, (size_t)req->content_len - got);
        if (r <= 0) {
            if (r == HTTPD_SOCK_ERR_TIMEOUT) continue;
            return -1;
        }
        got += (size_t)r;
    }
    buf[got] = '\0';
    return (int)got;
}

static const char INDEX_HTML[] =
"<!DOCTYPE html><html lang='ko'><head><meta charset='utf-8'>"
"<meta name='viewport' content='width=device-width,initial-scale=1'>"
"<title>Vintage Analog Clock</title>"
"<style>"
"body{font-family:system-ui,sans-serif;background:#12100e;color:#f4e6d0;margin:0;padding:18px;max-width:460px;margin:auto}"
"h1{font-size:20px;color:#f5b041;margin:0 0 14px}"
".card{background:#1c1815;border:1px solid #3a2f25;border-radius:12px;padding:14px;margin-bottom:14px}"
"label{display:block;font-size:13px;color:#cbb598;margin:8px 0 4px}"
"input[type=text],input[type=password],input[type=file]{width:100%;box-sizing:border-box;padding:8px;border-radius:8px;border:1px solid #4a3c2f;background:#12100e;color:#f4e6d0}"
"input[type=range]{width:100%;accent-color:#f5a623}"
"button{background:#d9822b;color:#12100e;border:none;border-radius:8px;padding:9px 14px;font-weight:700;cursor:pointer;margin-top:10px}"
".row{display:flex;justify-content:space-between;align-items:center;font-size:13px}"
".muted{color:#9c876c;font-size:12px}"
"</style></head><body>"
"<h1>Vintage Clock · Radar 360</h1>"
"<div class='card'><div class='row'><span>상태</span><span id='st'>로딩 중...</span></div>"
"<button onclick='syncTime()'>현재 브라우저 시간 맞추기</button>"
"<div id='tmsg' class='muted' style='margin-top:6px'></div>"
"<label>밝기 (%): <b id='bv'>85</b></label><input id='b' type='range' min='5' max='100' value='85'>"
"<label>상단 제목</label><input id='br' type='text' maxlength='20' placeholder='DORMAENG'>"
"<label>서브 제목</label><input id='sb' type='text' maxlength='20' placeholder='CHRONOMETER'>"
"<button onclick='apply()'>설정 적용</button></div>"
"<div class='card'><b>Wi-Fi 설정 (저장 시 NTP 자동 동기화)</b>"
"<label>SSID</label><input id='ssid' type='text'>"
"<label>비밀번호</label><input id='pass' type='password'>"
"<button onclick='saveWifi()'>저장 & 재부팅</button></div>"
"<div class='card'><b>GitHub 자동 업데이트 (Pull OTA)</b>"
"<div class='row'><span>현재 버전</span><b id='ver'>v1.0.0</b></div>"
"<div class='row' style='margin-top:4px'><span>상태</span><span id='ost' class='muted'>Idle</span></div>"
"<label>version.json URL</label><input id='ourl' type='text'>"
"<button onclick='saveOtaUrl()'>URL 저장</button> "
"<button onclick='checkOta()'>지금 업데이트 확인</button></div>"
"<div class='card'><b>수동 무선 OTA 업로드 (Push OTA)</b>"
"<input id='ota' type='file' accept='.bin'>"
"<button onclick='uploadOta()'>펌웨어 업로드</button>"
"<div id='omsg' class='muted' style='margin-top:6px'></div></div>"
"<script>"
"async function load(){const r=await fetch('/api/status');const j=await r.json();"
"st.textContent=j.ip;b.value=j.brightness;bv.textContent=j.brightness;"
"br.value=j.brand;sb.value=j.subbrand;ver.textContent='v'+j.version;"
"ost.textContent=j.ota_status;ourl.value=j.ota_url;}"
"b.oninput=()=>bv.textContent=b.value;"
"async function syncTime(){const epoch=Math.floor(Date.now()/1000);"
"const r=await fetch('/api/time',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({epoch})});"
"tmsg.textContent=r.ok?'시간 동기화 완료!':'실패: '+r.status;}"
"async function apply(){await fetch('/api/usage',{method:'POST',headers:{'Content-Type':'application/json'},"
"body:JSON.stringify({brightness:+b.value,brand:br.value,subbrand:sb.value})});}"
"async function saveOtaUrl(){await fetch('/api/ota/url',{method:'POST',headers:{'Content-Type':'application/json'},"
"body:JSON.stringify({url:ourl.value})});ost.textContent='URL 저장됨';}"
"async function checkOta(){await fetch('/api/ota/check',{method:'POST'});ost.textContent='확인 중...';"
"setTimeout(load,2500);}"
"async function saveWifi(){await fetch('/api/wifi',{method:'POST',headers:{'Content-Type':'application/json'},"
"body:JSON.stringify({ssid:ssid.value,pass:pass.value})});alert('저장됨! 재부팅 후 Wi-Fi 및 NTP 시간에 연결됩니다.');}"
"async function uploadOta(){const f=ota.files[0];if(!f)return;omsg.textContent='업로드 중...';"
"const r=await fetch('/api/ota',{method:'POST',headers:{'Content-Type':'application/octet-stream'},body:f});"
"omsg.textContent=r.ok?'성공! 재부팅 중...':'실패: '+r.status;}"
"load();</script></body></html>";

static esp_err_t handle_index(httpd_req_t *req) {
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    return httpd_resp_send(req, INDEX_HTML, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t handle_status(httpd_req_t *req) {
    char ota_url[192], ota_st[64], remote_ver[24];
    github_ota_get_info(ota_url, sizeof(ota_url), ota_st, sizeof(ota_st), remote_ver, sizeof(remote_ver));
    char resp[640];
    snprintf(resp, sizeof(resp),
             "{\"version\":\"%s\",\"remote_version\":\"%s\",\"ota_status\":\"%s\",\"ota_url\":\"%s\","
             "\"session\":%.1f,\"week\":%.1f,\"brightness\":%u,\"rotation\":%u,"
             "\"brand\":\"%s\",\"subbrand\":\"%s\",\"ip\":\"%s\",\"ap\":%s,\"demo\":%s}",
             APP_VERSION, remote_ver, ota_st, ota_url,
             s_cfg->session_pct, s_cfg->week_pct, s_cfg->brightness, s_cfg->rotation,
             s_cfg->brand, s_cfg->subbrand, s_ip_str,
             s_ap_mode ? "true" : "false", s_cfg->demo_mode ? "true" : "false");
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_sendstr(req, resp);
}

static esp_err_t handle_usage(httpd_req_t *req) {
    char body[512];
    if (read_req_body(req, body, sizeof(body)) < 0) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Bad body");
    }
    float v = 0;
    bool flag = false;
    bool save_disp = false;
    if (json_get_float(body, "session", &v)) {
        if (v < 0) v = 0;
        if (v > 100) v = 100;
        s_cfg->session_pct = v;
        s_cfg->demo_mode = false;
    }
    if (json_get_float(body, "week", &v)) {
        if (v < 0) v = 0;
        if (v > 100) v = 100;
        s_cfg->week_pct = v;
        s_cfg->demo_mode = false;
    }
    if (json_get_float(body, "brightness", &v)) {
        if (v < 5) v = 5;
        if (v > 100) v = 100;
        s_cfg->brightness = (uint8_t)v;
        save_disp = true;
    }
    if (json_get_float(body, "rotation", &v)) {
        int r = ((int)v) & 3;
        s_cfg->rotation = (uint8_t)r;
        save_disp = true;
    }
    if (json_get_bool(body, "demo", &flag)) {
        s_cfg->demo_mode = flag;
    }
    if (json_get_string(body, "brand", s_cfg->brand, sizeof(s_cfg->brand))) save_disp = true;
    if (json_get_string(body, "subbrand", s_cfg->subbrand, sizeof(s_cfg->subbrand))) save_disp = true;

    if (save_disp) save_display_settings();
    if (s_on_update) s_on_update(s_cfg);

    httpd_resp_set_type(req, "application/json");
    return httpd_resp_sendstr(req, "{\"ok\":true}");
}

static void reboot_task(void *arg) {
    vTaskDelay(pdMS_TO_TICKS(800));
    esp_restart();
}

static esp_err_t handle_wifi(httpd_req_t *req) {
    char body[256];
    if (read_req_body(req, body, sizeof(body)) < 0) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Bad body");
    }
    char ssid[64] = {0}, pass[64] = {0};
    if (!json_get_string(body, "ssid", ssid, sizeof(ssid)) || ssid[0] == '\0') {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Missing ssid");
    }
    json_get_string(body, "pass", pass, sizeof(pass));
    save_wifi_creds(ssid, pass);

    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, "{\"ok\":true}");
    xTaskCreate(reboot_task, "reboot", 2048, NULL, 5, NULL);
    return ESP_OK;
}

static esp_err_t handle_ota(httpd_req_t *req) {
    esp_ota_handle_t ota_handle = 0;
    const esp_partition_t *update_part = esp_ota_get_next_update_partition(NULL);
    if (!update_part) {
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "No OTA partition");
    }

    esp_err_t err = esp_ota_begin(update_part, OTA_WITH_SEQUENTIAL_WRITES, &ota_handle);
    if (err != ESP_OK) {
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "OTA begin failed");
    }

    char *buf = (char *)malloc(4096);
    if (!buf) {
        esp_ota_abort(ota_handle);
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "OOM");
    }

    int remaining = req->content_len;
    while (remaining > 0) {
        int to_read = remaining > 4096 ? 4096 : remaining;
        int r = httpd_req_recv(req, buf, to_read);
        if (r < 0) {
            if (r == HTTPD_SOCK_ERR_TIMEOUT) continue;
            free(buf);
            esp_ota_abort(ota_handle);
            return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Recv failed");
        }
        if (r == 0) break;
        err = esp_ota_write(ota_handle, buf, (size_t)r);
        if (err != ESP_OK) {
            free(buf);
            esp_ota_abort(ota_handle);
            return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Write failed");
        }
        remaining -= r;
    }
    free(buf);

    err = esp_ota_end(ota_handle);
    if (err != ESP_OK) {
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "OTA end failed");
    }
    err = esp_ota_set_boot_partition(update_part);
    if (err != ESP_OK) {
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Set boot failed");
    }

    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, "{\"ok\":true,\"rebooting\":true}");
    xTaskCreate(reboot_task, "ota_reboot", 2048, NULL, 5, NULL);
    return ESP_OK;
}

static esp_err_t handle_time(httpd_req_t *req) {
    char body[128];
    if (read_req_body(req, body, sizeof(body)) < 0) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Bad body");
    }
    const char *p = strstr(body, "\"epoch\"");
    if (!p) return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Missing epoch");
    p = strchr(p + 7, ':');
    if (!p) return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Bad epoch");
    long long epoch = strtoll(p + 1, NULL, 10);
    if (epoch < 1700000000LL) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid epoch");
    }
    struct timeval tv = { .tv_sec = (time_t)epoch, .tv_usec = 0 };
    settimeofday(&tv, NULL);
    ESP_LOGI(TAG, "Time manually set to epoch %lld", epoch);
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_sendstr(req, "{\"ok\":true}");
}

static esp_err_t handle_ota_check(httpd_req_t *req) {
    github_ota_trigger_check();
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_sendstr(req, "{\"ok\":true,\"checking\":true}");
}

static esp_err_t handle_ota_url(httpd_req_t *req) {
    char body[300];
    if (read_req_body(req, body, sizeof(body)) < 0) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Bad body");
    }
    char url[192] = {0};
    if (!json_get_string(body, "url", url, sizeof(url))) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Missing url");
    }
    github_ota_set_url(url);
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_sendstr(req, "{\"ok\":true}");
}

static void start_http_server(void) {
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.stack_size = 8192;
    config.max_uri_handlers = 12;
    if (httpd_start(&s_server, &config) != ESP_OK) {
        ESP_LOGE(TAG, "Failed to start HTTP server");
        return;
    }
    const httpd_uri_t uris[] = {
        { .uri = "/",              .method = HTTP_GET,  .handler = handle_index     },
        { .uri = "/api/status",    .method = HTTP_GET,  .handler = handle_status    },
        { .uri = "/api/usage",     .method = HTTP_POST, .handler = handle_usage     },
        { .uri = "/api/time",      .method = HTTP_POST, .handler = handle_time      },
        { .uri = "/api/wifi",      .method = HTTP_POST, .handler = handle_wifi      },
        { .uri = "/api/ota",       .method = HTTP_POST, .handler = handle_ota       },
        { .uri = "/api/ota/check", .method = HTTP_POST, .handler = handle_ota_check },
        { .uri = "/api/ota/url",   .method = HTTP_POST, .handler = handle_ota_url   },
    };
    for (size_t i = 0; i < sizeof(uris) / sizeof(uris[0]); i++) {
        httpd_register_uri_handler(s_server, &uris[i]);
    }
    ESP_LOGI(TAG, "HTTP server started (with Push + GitHub Pull OTA)");
}

static void start_sntp_kst(void) {
    setenv("TZ", "KST-9", 1);
    tzset();
    esp_sntp_setoperatingmode(ESP_SNTP_OPMODE_POLL);
    esp_sntp_setservername(0, "pool.ntp.org");
    esp_sntp_setservername(1, "time.google.com");
    esp_sntp_init();
    ESP_LOGI(TAG, "SNTP started (TZ=KST-9)");
}

void web_ota_force_ap_reset(void) {
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) == ESP_OK) {
        nvs_erase_key(h, "ssid");
        nvs_erase_key(h, "pass");
        nvs_commit(h);
        nvs_close(h);
    }
    esp_restart();
}

esp_err_t web_ota_start(app_config_t *cfg, app_state_cb_t on_update) {
    s_cfg = cfg;
    s_on_update = on_update;
    load_display_settings();
    github_ota_init();

    s_wifi_events = xEventGroupCreate();
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();
    esp_netif_create_default_wifi_ap();

    wifi_init_config_t wcfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&wcfg));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &wifi_event_handler, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, &wifi_event_handler, NULL));

    char ssid[64] = {0}, pass[64] = {0};
    if (load_wifi_creds(ssid, sizeof(ssid), pass, sizeof(pass))) {
        wifi_config_t sta_cfg = { 0 };
        strncpy((char *)sta_cfg.sta.ssid, ssid, sizeof(sta_cfg.sta.ssid));
        strncpy((char *)sta_cfg.sta.password, pass, sizeof(sta_cfg.sta.password));
        sta_cfg.sta.threshold.authmode = pass[0] ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;

        ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
        ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &sta_cfg));
        ESP_ERROR_CHECK(esp_wifi_start());

        EventBits_t bits = xEventGroupWaitBits(s_wifi_events,
                                               WIFI_CONNECTED_BIT | WIFI_FAIL_BIT,
                                               pdFALSE, pdFALSE, pdMS_TO_TICKS(15000));
        if (!(bits & WIFI_CONNECTED_BIT)) {
            ESP_LOGW(TAG, "STA connect failed, falling back to SoftAP");
            esp_wifi_stop();
            start_softap();
        } else {
            start_sntp_kst();
            github_ota_start_auto_task();
        }
    } else {
        setenv("TZ", "KST-9", 1);
        tzset();
        start_softap();
    }

    start_http_server();
    return ESP_OK;
}
