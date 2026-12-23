#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"

typedef struct {
    float session_pct;
    float week_pct;
    uint8_t brightness;    // 5..100
    uint8_t rotation;      // 0..3
    char brand[24];
    char subbrand[24];
    char status[32];
    bool ap_mode;
    bool demo_mode;
} app_config_t;

typedef void (*app_state_cb_t)(const app_config_t *cfg);

esp_err_t web_ota_start(app_config_t *cfg, app_state_cb_t on_update);
void web_ota_force_ap_reset(void);
void web_ota_get_status(char *out, size_t out_len, bool *is_ap);
