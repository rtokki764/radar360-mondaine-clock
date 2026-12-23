#pragma once

#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"

#define APP_VERSION "1.1.0"
#define DEFAULT_OTA_MANIFEST_URL "https://raw.githubusercontent.com/rtokki764/radar360-mondaine-clock/main/ota/version.json"

void github_ota_init(void);
void github_ota_trigger_check(void);
void github_ota_start_auto_task(void);
void github_ota_set_url(const char *url);
void github_ota_get_info(char *url_out, size_t url_len,
                         char *status_out, size_t status_len,
                         char *remote_ver_out, size_t rv_len);
