#include <stdio.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "esp_ota_ops.h"
#include "nvs_flash.h"
#include "gc9b72.h"
#include "gauge_ui.h"
#include "web_ota.h"

static const char *TAG = "main";

static app_config_t s_cfg = {
    .session_pct = 0.0f,
    .week_pct    = 0.0f,
    .brightness  = 85,
    .rotation    = 1, // 90° CW so 12 o'clock stands upright in assembled Radar 360 case
    .brand       = "DORMAENG",
    .subbrand    = "CHRONOMETER",
    .status      = "Booting...",
    .ap_mode     = true,
    .demo_mode   = false,
};

static const uint8_t s_madctl_table[4] = { 0x00, 0x60, 0xC0, 0xA0 };
static const uint8_t s_bright_steps[4] = { 100, 65, 30, 10 };
static int s_bright_idx = 0;
static volatile bool s_rot_dirty = false;

static void on_config_update(const app_config_t *cfg) {
    gc9b72_set_backlight(cfg->brightness);
    // Defer SPI MADCTL command to render_task so only one task ever touches DC/SPI
    s_rot_dirty = true;
}

static void button_init(void) {
    gpio_config_t btn = {
        .pin_bit_mask = (1ULL << PIN_BUTTON),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&btn);
}

static void render_task(void *arg) {
    uint16_t *fb = (uint16_t *)heap_caps_malloc(
        GC9B72_WIDTH * GC9B72_HEIGHT * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!fb) {
        fb = (uint16_t *)malloc(GC9B72_WIDTH * GC9B72_HEIGHT * 2);
    }
    if (!fb) {
        ESP_LOGE(TAG, "Failed to allocate framebuffer!");
        vTaskDelete(NULL);
        return;
    }

    int64_t btn_down_us = 0;
    bool btn_was_down = false;

    while (1) {
        // Button handling (short press: cycle brightness, long press >=4s: reset Wi-Fi to AP)
        bool btn_down = (gpio_get_level(PIN_BUTTON) == 0);
        int64_t now_us = esp_timer_get_time();
        if (btn_down && !btn_was_down) {
            btn_down_us = now_us;
        } else if (!btn_down && btn_was_down) {
            int64_t held_ms = (now_us - btn_down_us) / 1000;
            if (held_ms >= 4000) {
                ESP_LOGW(TAG, "Long press -> clearing Wi-Fi creds & restarting in AP mode");
                web_ota_force_ap_reset();
            } else if (held_ms >= 40) {
                s_bright_idx = (s_bright_idx + 1) % 4;
                s_cfg.brightness = s_bright_steps[s_bright_idx];
                gc9b72_set_backlight(s_cfg.brightness);
                ESP_LOGI(TAG, "Brightness -> %u%%", s_cfg.brightness);
            }
        }
        btn_was_down = btn_down;

        // Read current local time (KST UTC+9)
        struct timeval tv;
        gettimeofday(&tv, NULL);
        struct tm timeinfo;
        localtime_r(&tv.tv_sec, &timeinfo);

        clock_state_t cs;
        cs.hour        = timeinfo.tm_hour;
        cs.minute      = timeinfo.tm_min;
        cs.second      = timeinfo.tm_sec;
        cs.millis      = (int)(tv.tv_usec / 1000);
        cs.stop2go     = true; // Authentic Swiss Railway Stop2Go (58.5s sweep + 1.5s pause at 12)
        cs.dark_mode   = false;
        cs.time_synced = (timeinfo.tm_year + 1900 >= 2024);
        snprintf(cs.brand, sizeof(cs.brand), "%s", s_cfg.brand);
        snprintf(cs.subbrand, sizeof(cs.subbrand), "%s", s_cfg.subbrand);

        if (s_rot_dirty) {
            s_rot_dirty = false;
            gc9b72_set_rotation(s_madctl_table[s_cfg.rotation & 3]);
        }

        gauge_ui_render_clock(fb, &cs);
        gc9b72_push_framebuffer(fb);

        vTaskDelay(pdMS_TO_TICKS(55)); // smooth sweeping second hand
    }
}

void app_main(void) {
    ESP_LOGI(TAG, "Vintage Analog Clock (radar21en) starting...");
    esp_ota_mark_app_valid_cancel_rollback();

    setenv("TZ", "KST-9", 1);
    tzset();

    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);

    button_init();
    ESP_ERROR_CHECK(gc9b72_init());
    gc9b72_set_backlight(s_cfg.brightness);
    gauge_ui_init();

    // Start render task immediately
    xTaskCreatePinnedToCore(render_task, "render", 8192, NULL, 5, NULL, 1);

    // Start Wi-Fi + Web UI + SNTP + /api/time + /api/ota
    web_ota_start(&s_cfg, on_config_update);
    on_config_update(&s_cfg);

    ESP_LOGI(TAG, "Ready!");
}
