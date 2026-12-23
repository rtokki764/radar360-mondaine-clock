#include "gauge_ui.h"
#include "gc9b72.h"
#include "font.h"
#include <math.h>
#include <string.h>
#include "esp_heap_caps.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define CX 180.0f
#define CY 180.0f

// Pre-rendered static Mondaine dial stored in PSRAM (259 KB)
static uint16_t *s_bg_light = NULL;

static inline uint16_t rgb_to_565_be(uint8_t r, uint8_t g, uint8_t b) {
    uint16_t c = ((uint16_t)(r & 0xF8) << 8) | ((uint16_t)(g & 0xFC) << 3) | (b >> 3);
    return (uint16_t)((c >> 8) | (c << 8));
}

static inline void unpack_565_be(uint16_t c, uint8_t *r, uint8_t *g, uint8_t *b) {
    uint16_t v = (uint16_t)((c >> 8) | (c << 8));
    *r = (uint8_t)((v >> 8) & 0xF8);
    *g = (uint8_t)((v >> 3) & 0xFC);
    *b = (uint8_t)((v << 3) & 0xF8);
}

static inline float clampf(float v, float lo, float hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

static inline void blend_pixel(uint16_t *fb, int x, int y, uint8_t r, uint8_t g, uint8_t b, float alpha) {
    if (x < 0 || x >= GC9B72_WIDTH || y < 0 || y >= GC9B72_HEIGHT || alpha <= 0.004f) return;
    if (alpha >= 0.996f) {
        fb[y * GC9B72_WIDTH + x] = rgb_to_565_be(r, g, b);
        return;
    }
    uint8_t br, bg, bb;
    unpack_565_be(fb[y * GC9B72_WIDTH + x], &br, &bg, &bb);
    float inv = 1.0f - alpha;
    fb[y * GC9B72_WIDTH + x] = rgb_to_565_be(
        (uint8_t)(br * inv + r * alpha),
        (uint8_t)(bg * inv + g * alpha),
        (uint8_t)(bb * inv + b * alpha)
    );
}

// Signed-distance anti-aliased oriented rectangle (for razor-sharp Swiss batons & hands)
static void draw_aa_rot_trapezoid(uint16_t *fb, float angle_rad,
                                  float r_start, float r_end,
                                  float hw_start, float hw_end,
                                  float ox, float oy,
                                  uint8_t cr, uint8_t cg, uint8_t cb, float alpha) {
    float ux = cosf(angle_rad);
    float uy = sinf(angle_rad);
    float nx = -uy;
    float ny = ux;

    float max_r = fmaxf(fabsf(r_start), fabsf(r_end)) + fmaxf(hw_start, hw_end) + 3.0f;
    int minx = (int)floorf(CX + ox - max_r);
    int maxx = (int)ceilf(CX + ox + max_r);
    int miny = (int)floorf(CY + oy - max_r);
    int maxy = (int)ceilf(CY + oy + max_r);
    if (minx < 0) minx = 0;
    if (miny < 0) miny = 0;
    if (maxx >= GC9B72_WIDTH) maxx = GC9B72_WIDTH - 1;
    if (maxy >= GC9B72_HEIGHT) maxy = GC9B72_HEIGHT - 1;

    float len = r_end - r_start;
    if (len <= 0.001f) return;

    for (int y = miny; y <= maxy; y++) {
        float dy = (float)y - (CY + oy);
        for (int x = minx; x <= maxx; x++) {
            float dx = (float)x - (CX + ox);
            float u = dx * ux + dy * uy;
            if (u < r_start - 1.5f || u > r_end + 1.5f) continue;

            float v = fabsf(dx * nx + dy * ny);
            float t = clampf((u - r_start) / len, 0.0f, 1.0f);
            float hw = hw_start + (hw_end - hw_start) * t;
            if (v > hw + 1.5f) continue;

            float du = fmaxf(r_start - u, u - r_end);
            float dv = v - hw;
            float sdf = fmaxf(du, dv);
            float cov = clampf(0.5f - sdf, 0.0f, 1.0f);
            if (cov > 0.0f) {
                blend_pixel(fb, x, y, cr, cg, cb, cov * alpha);
            }
        }
    }
}

static void draw_aa_circle(uint16_t *fb, float cx, float cy, float rad,
                           uint8_t r, uint8_t g, uint8_t b, float alpha) {
    int minx = (int)floorf(cx - rad - 1.5f);
    int maxx = (int)ceilf(cx + rad + 1.5f);
    int miny = (int)floorf(cy - rad - 1.5f);
    int maxy = (int)ceilf(cy + rad + 1.5f);
    if (minx < 0) minx = 0;
    if (miny < 0) miny = 0;
    if (maxx >= GC9B72_WIDTH) maxx = GC9B72_WIDTH - 1;
    if (maxy >= GC9B72_HEIGHT) maxy = GC9B72_HEIGHT - 1;

    for (int y = miny; y <= maxy; y++) {
        for (int x = minx; x <= maxx; x++) {
            float dx = (float)x - cx;
            float dy = (float)y - cy;
            float d = sqrtf(dx * dx + dy * dy);
            float cov = clampf(rad + 0.5f - d, 0.0f, 1.0f);
            if (cov > 0.0f) {
                blend_pixel(fb, x, y, r, g, b, cov * alpha);
            }
        }
    }
}

static void draw_aa_line(uint16_t *fb, float x0, float y0, float x1, float y1,
                         float half_w, uint8_t r, uint8_t g, uint8_t b, float alpha) {
    int minx = (int)floorf(fminf(x0, x1) - half_w - 2.0f);
    int maxx = (int)ceilf(fmaxf(x0, x1) + half_w + 2.0f);
    int miny = (int)floorf(fminf(y0, y1) - half_w - 2.0f);
    int maxy = (int)ceilf(fmaxf(y0, y1) + half_w + 2.0f);
    if (minx < 0) minx = 0;
    if (miny < 0) miny = 0;
    if (maxx >= GC9B72_WIDTH) maxx = GC9B72_WIDTH - 1;
    if (maxy >= GC9B72_HEIGHT) maxy = GC9B72_HEIGHT - 1;

    float vx = x1 - x0, vy = y1 - y0;
    float len2 = vx * vx + vy * vy;
    for (int y = miny; y <= maxy; y++) {
        for (int x = minx; x <= maxx; x++) {
            float t = (len2 < 1e-5f) ? 0.0f : clampf(((x - x0) * vx + (y - y0) * vy) / len2, 0.0f, 1.0f);
            float cx = x0 + t * vx, cy = y0 + t * vy;
            float d = sqrtf((x - cx) * (x - cx) + (y - cy) * (y - cy));
            float cov = clampf(half_w + 0.5f - d, 0.0f, 1.0f);
            if (cov > 0.0f) {
                blend_pixel(fb, x, y, r, g, b, cov * alpha);
            }
        }
    }
}

static void draw_char(uint16_t *fb, int x, int y, char c, int scale,
                      uint8_t r, uint8_t g, uint8_t b, float alpha) {
    if (c < 0x20 || c > 0x7E) return;
    const uint8_t *glyph = FONT5X7[c - 0x20];
    for (int col = 0; col < 5; col++) {
        uint8_t bits = glyph[col];
        for (int row = 0; row < 7; row++) {
            if (bits & (1 << row)) {
                for (int sy = 0; sy < scale; sy++) {
                    for (int sx = 0; sx < scale; sx++) {
                        blend_pixel(fb, x + col * scale + sx, y + row * scale + sy, r, g, b, alpha);
                    }
                }
            }
        }
    }
}

static void draw_text_at(uint16_t *fb, int x, int y, const char *str, int scale,
                         uint8_t r, uint8_t g, uint8_t b, float alpha, int spacing) {
    int cw = 5 * scale + spacing;
    for (size_t i = 0; str[i]; i++) {
        draw_char(fb, x + (int)i * cw, y, str[i], scale, r, g, b, alpha);
    }
}

static void draw_text_centered(uint16_t *fb, int cx, int cy, const char *str, int scale,
                               uint8_t r, uint8_t g, uint8_t b, float alpha, int spacing) {
    int len = (int)strlen(str);
    if (len == 0) return;
    int cw = 5 * scale + spacing;
    int total_w = len * cw - spacing;
    int total_h = 7 * scale;
    draw_text_at(fb, cx - total_w / 2, cy - total_h / 2, str, scale, r, g, b, alpha, spacing);
}

// Draw the iconic tiny red SBB CFF FFS double-arrow emblem next to the legend
static void draw_sbb_logo_line(uint16_t *fb, int cx, int cy) {
    const int box_w = 24, box_h = 11;
    const int gap = 6;
    const char *lbl = "SBB CFF FFS";
    int text_w = 11 * 6 - 1; // scale 1, spacing 1
    int total_w = box_w + gap + text_w;
    int bx = cx - total_w / 2;
    int by = cy - box_h / 2;

    // Red rectangle emblem
    for (int y = by; y < by + box_h; y++) {
        for (int x = bx; x < bx + box_w; x++) {
            blend_pixel(fb, x, y, 206, 22, 24, 1.0f);
        }
    }
    // White double-arrow / cross emblem inside red box (classic SBB mark)
    float my = (float)by + box_h * 0.5f;
    float mx = (float)bx + box_w * 0.5f;
    draw_aa_line(fb, bx + 4.0f, my, bx + box_w - 4.0f, my, 0.85f, 255, 255, 255, 1.0f);
    draw_aa_line(fb, mx, by + 2.5f, mx, by + box_h - 2.5f, 0.85f, 255, 255, 255, 1.0f);
    draw_aa_line(fb, bx + 4.5f, my, bx + 8.0f, by + 2.5f, 0.7f, 255, 255, 255, 1.0f);
    draw_aa_line(fb, bx + 4.5f, my, bx + 8.0f, by + box_h - 2.5f, 0.7f, 255, 255, 255, 1.0f);
    draw_aa_line(fb, bx + box_w - 4.5f, my, bx + box_w - 8.0f, by + 2.5f, 0.7f, 255, 255, 255, 1.0f);
    draw_aa_line(fb, bx + box_w - 4.5f, my, bx + box_w - 8.0f, by + box_h - 2.5f, 0.7f, 255, 255, 255, 1.0f);

    // "SBB CFF FFS" text in crisp charcoal
    draw_text_at(fb, bx + box_w + gap, cy - 3, lbl, 1, 24, 24, 26, 0.96f, 1);
}

static inline float clock_frac_to_rad(float frac) {
    return (-90.0f + frac * 360.0f) * (float)(M_PI / 180.0);
}

void gauge_ui_init(void) {
    if (s_bg_light) return;
    s_bg_light = (uint16_t *)heap_caps_malloc(
        GC9B72_WIDTH * GC9B72_HEIGHT * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_bg_light) {
        s_bg_light = (uint16_t *)malloc(GC9B72_WIDTH * GC9B72_HEIGHT * 2);
    }
    if (!s_bg_light) return;

    // 1. Iconic warm matte ivory dial (Mondaine railway enamel look) with subtle outer shadow
    for (int y = 0; y < GC9B72_HEIGHT; y++) {
        for (int x = 0; x < GC9B72_WIDTH; x++) {
            float dx = (float)x - CX;
            float dy = (float)y - CY;
            float r = sqrtf(dx * dx + dy * dy);

            if (r > 179.5f) {
                s_bg_light[y * GC9B72_WIDTH + x] = 0;
                continue;
            }

            // Slight warm ivory gradient (brighter center, subtle vignette near bezel)
            float edge = clampf((r - 135.0f) / 45.0f, 0.0f, 1.0f);
            float shade = 1.0f - 0.14f * edge * edge;
            uint8_t br = (uint8_t)(248.0f * shade);
            uint8_t bg = (uint8_t)(246.0f * shade);
            uint8_t bb = (uint8_t)(239.0f * shade);

            s_bg_light[y * GC9B72_WIDTH + x] = rgb_to_565_be(br, bg, bb);
        }
    }

    // 2. Authentic Swiss Railway Clock indices (60 ticks: thick batons at hours, clean dashes at minutes)
    const float r_outer = 166.0f;
    for (int i = 0; i < 60; i++) {
        float ang = clock_frac_to_rad((float)i / 60.0f);
        if (i % 5 == 0) {
            // Iconic thick black rectangular hour baton
            draw_aa_rot_trapezoid(s_bg_light, ang, 128.0f, r_outer, 6.4f, 6.4f,
                                  0.0f, 0.0f, 18, 18, 20, 1.0f);
        } else {
            // Crisp black rectangular minute tick
            draw_aa_rot_trapezoid(s_bg_light, ang, 152.0f, r_outer, 2.3f, 2.3f,
                                  0.0f, 0.0f, 20, 20, 22, 1.0f);
        }
    }

    // 3. MONDAINE + red SBB CFF FFS mark centered under 12 o'clock
    draw_text_centered(s_bg_light, (int)CX, 98, "MONDAINE", 2, 20, 20, 22, 0.96f, 2);
    draw_sbb_logo_line(s_bg_light, (int)CX, 118);
}

void gauge_ui_render_clock(uint16_t *fb, const clock_state_t *state) {
    if (!s_bg_light) gauge_ui_init();
    if (!s_bg_light || !fb) return;

    // Blit pre-rendered ivory railway dial
    memcpy(fb, s_bg_light, GC9B72_WIDTH * GC9B72_HEIGHT * 2);

    // Authentic Mondaine Stop2Go movement:
    // Sweeps 360° in 58.5 seconds, then pauses at 12 o'clock for 1.5 seconds!
    float sec_elapsed = (float)state->second + (float)state->millis * 0.001f;
    float sec_f;
    if (state->stop2go) {
        if (sec_elapsed >= 58.5f) {
            sec_f = 0.0f; // Iconic pause at 12 o'clock
        } else {
            sec_f = sec_elapsed / 58.5f;
        }
    } else {
        sec_f = sec_elapsed / 60.0f;
    }

    // Minute hand snaps cleanly on minute boundary in Stop2Go mode
    float min_f = state->stop2go
        ? ((float)state->minute / 60.0f)
        : (((float)state->minute + sec_f) / 60.0f);
    float hour_f = ((float)(state->hour % 12) + ((float)state->minute / 60.0f)) / 12.0f;

    float ang_h = clock_frac_to_rad(hour_f);
    float ang_m = clock_frac_to_rad(min_f);
    float ang_s = clock_frac_to_rad(sec_f);

    // Hour hand (thick iconic tapered black bar) + subtle realistic depth shadow
    draw_aa_rot_trapezoid(fb, ang_h, -26.0f, 102.0f, 9.6f, 6.4f, 2.0f, 3.0f, 0, 0, 0, 0.16f);
    draw_aa_rot_trapezoid(fb, ang_h, -26.0f, 102.0f, 9.6f, 6.4f, 0.0f, 0.0f, 14, 14, 16, 1.0f);

    // Minute hand (long iconic tapered black bar) + subtle realistic depth shadow
    draw_aa_rot_trapezoid(fb, ang_m, -32.0f, 148.0f, 7.6f, 4.6f, 2.5f, 3.5f, 0, 0, 0, 0.16f);
    draw_aa_rot_trapezoid(fb, ang_m, -32.0f, 148.0f, 7.6f, 4.6f, 0.0f, 0.0f, 14, 14, 16, 1.0f);

    // Iconic Swiss Railway RED sweeping second hand with solid red lollipop circle
    float ux = cosf(ang_s);
    float uy = sinf(ang_s);
    const float lolli_r = 104.0f;
    const float lolli_rad = 13.0f;
    const uint8_t rr = 216, rg = 22, rb = 24;

    // Soft shadow under red second hand
    draw_aa_rot_trapezoid(fb, ang_s, -44.0f, lolli_r + 2.0f, 2.6f, 2.6f, 2.0f, 3.0f, 0, 0, 0, 0.18f);
    draw_aa_circle(fb, CX + ux * lolli_r + 2.0f, CY + uy * lolli_r + 3.0f, lolli_rad, 0, 0, 0, 0.18f);

    // Red shaft & counterweight tail
    draw_aa_rot_trapezoid(fb, ang_s, -44.0f, lolli_r + 2.0f, 2.6f, 2.6f, 0.0f, 0.0f, rr, rg, rb, 1.0f);
    // Iconic solid red lollipop disc
    draw_aa_circle(fb, CX + ux * lolli_r, CY + uy * lolli_r, lolli_rad, rr, rg, rb, 1.0f);

    // Red center cap
    draw_aa_circle(fb, CX, CY, 6.2f, rr, rg, rb, 1.0f);
    draw_aa_circle(fb, CX, CY, 2.2f, 255, 195, 195, 0.55f);
}
