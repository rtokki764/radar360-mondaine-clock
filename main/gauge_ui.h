#pragma once

#include <stdint.h>
#include <stdbool.h>

typedef struct {
    int   hour;            // 0..23
    int   minute;          // 0..59
    int   second;          // 0..59
    int   millis;          // 0..999
    bool  stop2go;         // true = 58.5s sweep + 1.5s pause at 12 o'clock
    bool  dark_mode;       // false = classic warm white, true = matte black
    bool  time_synced;
    char  brand[24];       // e.g. "MONDAINE"
    char  subbrand[24];    // e.g. "SBB CFF FFS"
} clock_state_t;

void gauge_ui_init(void);
void gauge_ui_render_clock(uint16_t *fb, const clock_state_t *state);
