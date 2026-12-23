#include "gauge_ui.h"
#include "gc9b72.h"
#include "christmas_bg.h"
#include <math.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define CX 180.0f
#define CY 180.0f
#define NUM_SNOW 38
#define NUM_SPARKLES 10
#define SHELF_Y 246

typedef struct {
    float x, y, r, speed, drift, phase, alpha;
} snowflake_t;

typedef struct {
    float x, y, size, phase, speed;
    uint8_t r, g, b;
} sparkle_t;

typedef struct {
    int x0, x1, y_top;
    float speed, phase, amp;
} char_bob_t;

static snowflake_t s_snow[NUM_SNOW];
static sparkle_t s_sparkles[NUM_SPARKLES];
static bool s_fx_init = false;
static uint32_t s_rng = 0x12252026U;
static float s_anim_t = 0.0f;

// 4 adorable 3D characters peeking behind the shelf edge (exact cropped 360x360 coordinates)
static const char_bob_t s_chars[4] = {
    {  70, 126, 182, 2.4f, 0.0f, 3.0f }, // Elf
    { 127, 177, 174, 2.9f, 1.4f, 3.5f }, // Reindeer
    { 178, 222, 172, 2.1f, 2.8f, 2.8f }, // Snowman
    { 223, 286, 175, 2.6f, 4.1f, 3.2f }, // Santa
};

static float randf(void) {
    s_rng = s_rng * 1664525U + 1013904223U;
    return (float)(s_rng >> 8) / (float)(1 << 24);
}

static void fx_init(void) {
    if (s_fx_init) return;
    for (int i = 0; i < NUM_SNOW; i++) {
        bool far = (i < 22);
        s_snow[i].x = randf() * 360.0f;
        s_snow[i].y = randf() * 360.0f;
        s_snow[i].r = far ? (1.1f + randf() * 1.1f) : (2.2f + randf() * 1.9f);
        s_snow[i].speed = far ? (0.45f + randf() * 0.55f) : (0.95f + randf() * 1.05f);
        s_snow[i].drift = 0.25f + randf() * 0.65f;
        s_snow[i].phase = randf() * 6.28318f;
        s_snow[i].alpha = far ? (0.35f + randf() * 0.28f) : (0.58f + randf() * 0.34f);
    }

    // Subtle twinkling sparkles scattered around the dial
    const float sx[NUM_SPARKLES] = { 96, 268, 72, 290, 128, 232, 82, 278, 152, 212 };
    const float sy[NUM_SPARKLES] = { 76,  80, 140, 134, 152, 150, 292, 288, 312, 316 };
    for (int i = 0; i < NUM_SPARKLES; i++) {
        s_sparkles[i].x = sx[i];
        s_sparkles[i].y = sy[i];
        s_sparkles[i].size = 3.0f + (i % 3) * 1.2f;
        s_sparkles[i].phase = randf() * 6.28318f;
        s_sparkles[i].speed = 1.6f + randf() * 1.8f;
        if (i % 3 == 0) {
            s_sparkles[i].r = 255; s_sparkles[i].g = 236; s_sparkles[i].b = 170; // warm gold
        } else {
            s_sparkles[i].r = 255; s_sparkles[i].g = 255; s_sparkles[i].b = 255; // crisp snow glint
        }
    }
    s_fx_init = true;
}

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
    float dx = (float)x - CX;
    float dy = (float)y - CY;
    if (dx * dx + dy * dy > 180.0f * 180.0f) return;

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

// Gentle independent bobbing motion for each of the 4 peeking characters
static void animate_characters(uint16_t *fb, float t) {
    for (int i = 0; i < 4; i++) {
        const char_bob_t *ch = &s_chars[i];
        int dy = (int)roundf((0.5f - 0.5f * cosf(t * ch->speed + ch->phase)) * ch->amp);
        if (dy == 0) continue;

        // Shift character slice downward by dy px, clipped cleanly behind the shelf edge
        for (int y = SHELF_Y - 1; y >= ch->y_top; y--) {
            int src_y = y - dy;
            uint16_t *dst_row = fb + y * GC9B72_WIDTH;
            if (src_y < ch->y_top) {
                // Fill uncovered top edge with the smooth mint pixel directly above
                const uint16_t *fill_row = CHRISTMAS_BG + (ch->y_top - 1) * GC9B72_WIDTH;
                memcpy(dst_row + ch->x0, fill_row + ch->x0, (size_t)(ch->x1 - ch->x0 + 1) * 2);
            } else {
                const uint16_t *src_row = CHRISTMAS_BG + src_y * GC9B72_WIDTH;
                memcpy(dst_row + ch->x0, src_row + ch->x0, (size_t)(ch->x1 - ch->x0 + 1) * 2);
            }
        }
    }
}

static void draw_sparkles(uint16_t *fb, float t) {
    for (int i = 0; i < NUM_SPARKLES; i++) {
        sparkle_t *sp = &s_sparkles[i];
        float pulse = 0.5f + 0.5f * sinf(t * sp->speed + sp->phase);
        float a = pulse * pulse * 0.85f;
        if (a < 0.08f) continue;
        float len = sp->size * (0.6f + 0.6f * pulse);
        draw_aa_line(fb, sp->x - len, sp->y, sp->x + len, sp->y, 0.55f, sp->r, sp->g, sp->b, a);
        draw_aa_line(fb, sp->x, sp->y - len, sp->x, sp->y + len, 0.55f, sp->r, sp->g, sp->b, a);
        draw_aa_circle(fb, sp->x, sp->y, 1.3f, 255, 255, 255, a);
    }
}

static inline float clock_frac_to_rad(float frac) {
    return (-90.0f + frac * 360.0f) * (float)(M_PI / 180.0);
}

void gauge_ui_init(void) {
    fx_init();
}

void gauge_ui_render_clock(uint16_t *fb, const clock_state_t *state) {
    if (!fb) return;
    if (!s_fx_init) fx_init();
    s_anim_t += 0.055f;

    // 1. Blit 3D papercraft Christmas clock dial
    memcpy(fb, CHRISTMAS_BG, GC9B72_WIDTH * GC9B72_HEIGHT * 2);

    // 2. Playful independent bobbing animation for Elf, Reindeer, Snowman & Santa
    animate_characters(fb, s_anim_t);

    // 3. Gently twinkling white & warm-gold sparkles
    draw_sparkles(fb, s_anim_t);

    // 4. Layered drifting snowflakes (depth parallax)
    for (int i = 0; i < NUM_SNOW; i++) {
        s_snow[i].y += s_snow[i].speed;
        s_snow[i].phase += 0.042f;
        float draw_x = s_snow[i].x + sinf(s_snow[i].phase) * (7.5f * s_snow[i].drift);
        if (s_snow[i].y > 366.0f) {
            s_snow[i].y = -6.0f;
            s_snow[i].x = randf() * 360.0f;
        }
        draw_aa_circle(fb, draw_x, s_snow[i].y, s_snow[i].r, 255, 255, 255, s_snow[i].alpha);
    }

    // 5. Smooth 3D-shaded watch hands
    float sec_f  = ((float)state->second + (float)state->millis * 0.001f) / 60.0f;
    float min_f  = ((float)state->minute + sec_f) / 60.0f;
    float hour_f = ((float)(state->hour % 12) + min_f) / 12.0f;

    float ang_h = clock_frac_to_rad(hour_f);
    float ang_m = clock_frac_to_rad(min_f);
    float ang_s = clock_frac_to_rad(sec_f);

    // Hour hand (3D soft shadow + matte charcoal body + slight top bevel highlight)
    draw_aa_rot_trapezoid(fb, ang_h, -18.0f, 84.0f, 5.4f, 3.6f, 2.5f, 4.0f, 0, 0, 0, 0.24f);
    draw_aa_rot_trapezoid(fb, ang_h, -18.0f, 84.0f, 5.4f, 3.6f, 0.0f, 0.0f, 32, 34, 38, 1.0f);
    draw_aa_rot_trapezoid(fb, ang_h, -12.0f, 80.0f, 1.5f, 0.9f, -0.8f, -0.8f, 92, 96, 104, 0.35f);

    // Minute hand
    draw_aa_rot_trapezoid(fb, ang_m, -22.0f, 126.0f, 4.2f, 2.6f, 3.0f, 4.5f, 0, 0, 0, 0.24f);
    draw_aa_rot_trapezoid(fb, ang_m, -22.0f, 126.0f, 4.2f, 2.6f, 0.0f, 0.0f, 28, 30, 34, 1.0f);
    draw_aa_rot_trapezoid(fb, ang_m, -14.0f, 120.0f, 1.2f, 0.7f, -0.7f, -0.7f, 92, 96, 104, 0.35f);

    // Festive crimson sweeping second hand
    draw_aa_rot_trapezoid(fb, ang_s, -26.0f, 138.0f, 1.4f, 1.0f, 2.0f, 2.5f, 0, 0, 0, 0.20f);
    draw_aa_rot_trapezoid(fb, ang_s, -26.0f, 138.0f, 1.4f, 1.0f, 0.0f, 0.0f, 214, 46, 46, 1.0f);

    // Glossy 3D warm-gold center cap
    draw_aa_circle(fb, CX + 1.5f, CY + 2.5f, 9.5f, 0, 0, 0, 0.24f);
    draw_aa_circle(fb, CX, CY, 8.8f, 38, 32, 26, 1.0f);
    draw_aa_circle(fb, CX, CY, 6.4f, 224, 180, 74, 1.0f);
    draw_aa_circle(fb, CX - 1.8f, CY - 1.8f, 2.2f, 255, 240, 185, 0.80f);
}
