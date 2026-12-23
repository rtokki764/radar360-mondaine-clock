#pragma once

#include <stdint.h>
#include "esp_err.h"

#define GC9B72_WIDTH   360
#define GC9B72_HEIGHT  360

// GeekMagic Radar 360 (RD03) verified pin mapping
#define PIN_LCD_CLK    12
#define PIN_LCD_MOSI   11
#define PIN_LCD_DC     13
#define PIN_LCD_RST    8
#define PIN_LCD_TE     15   // optional panel tearing effect output
#define PIN_LCD_BL     5    // ACTIVE LOW, PWM dimmable
#define PIN_BUTTON     38   // ACTIVE LOW, external pull-up

esp_err_t gc9b72_init(void);
void gc9b72_set_backlight(uint8_t percent);
void gc9b72_set_rotation(uint8_t madctl);
void gc9b72_push_framebuffer(const uint16_t *fb);
