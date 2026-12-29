#include "gauge_ui.h"
#include "gc9b72.h"
#include "zodiac_bg.h"
#include <math.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define CX 180.0f
#define CY 180.0f
#define SKY_R 71.0f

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

// Clipped blend strictly inside the inner cerulean sky disc
static inline void blend_pixel_sky(uint16_t *fb, int x, int y, uint8_t r, uint8_t g, uint8_t b, float alpha) {
    float dx = (float)x - CX;
    float dy = (float)y - CY;
    if (dx * dx + dy * dy > (SKY_R - 0.5f) * (SKY_R - 0.5f)) return;
    blend_pixel(fb, x, y, r, g, b, alpha);
}

static void draw_aa_circle_sky(uint16_t *fb, float cx, float cy, float rad,
                               uint8_t r, uint8_t g, uint8_t b, float alpha) {
    int minx = (int)floorf(cx - rad - 1.5f);
    int maxx = (int)ceilf(cx + rad + 1.5f);
    int miny = (int)floorf(cy - rad - 1.5f);
    int maxy = (int)ceilf(cy + rad + 1.5f);
    for (int y = miny; y <= maxy; y++) {
        for (int x = minx; x <= maxx; x++) {
            float d = sqrtf((x - cx) * (x - cx) + (y - cy) * (y - cy));
            float cov = clampf(rad + 0.5f - d, 0.0f, 1.0f);
            if (cov > 0.0f) blend_pixel_sky(fb, x, y, r, g, b, cov * alpha);
        }
    }
}

static void draw_aa_line_sky(uint16_t *fb, float x0, float y0, float x1, float y1,
                             float half_w, uint8_t r, uint8_t g, uint8_t b, float alpha) {
    int minx = (int)floorf(fminf(x0, x1) - half_w - 1.5f);
    int maxx = (int)ceilf(fmaxf(x0, x1) + half_w + 1.5f);
    int miny = (int)floorf(fminf(y0, y1) - half_w - 1.5f);
    int maxy = (int)ceilf(fmaxf(y0, y1) + half_w + 1.5f);
    float vx = x1 - x0, vy = y1 - y0;
    float len2 = vx * vx + vy * vy;
    for (int y = miny; y <= maxy; y++) {
        for (int x = minx; x <= maxx; x++) {
            float t = (len2 < 1e-5f) ? 0.0f : clampf(((x - x0) * vx + (y - y0) * vy) / len2, 0.0f, 1.0f);
            float d = sqrtf((x - (x0 + t * vx)) * (x - (x0 + t * vx)) + (y - (y0 + t * vy)) * (y - (y0 + t * vy)));
            float cov = clampf(half_w + 0.5f - d, 0.0f, 1.0f);
            if (cov > 0.0f) blend_pixel_sky(fb, x, y, r, g, b, cov * alpha);
        }
    }
}

static void draw_aa_circle(uint16_t *fb, float cx, float cy, float rad,
                           uint8_t r, uint8_t g, uint8_t b, float alpha) {
    int minx = (int)floorf(cx - rad - 1.5f);
    int maxx = (int)ceilf(cx + rad + 1.5f);
    int miny = (int)floorf(cy - rad - 1.5f);
    int maxy = (int)ceilf(cy + rad + 1.5f);
    for (int y = miny; y <= maxy; y++) {
        for (int x = minx; x <= maxx; x++) {
            float d = sqrtf((x - cx) * (x - cx) + (y - cy) * (y - cy));
            float cov = clampf(rad + 0.5f - d, 0.0f, 1.0f);
            if (cov > 0.0f) blend_pixel(fb, x, y, r, g, b, cov * alpha);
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
            float sdf = fmaxf(fmaxf(r_start - u, u - r_end), v - hw);
            float cov = clampf(0.5f - sdf, 0.0f, 1.0f);
            if (cov > 0.0f) blend_pixel(fb, x, y, cr, cg, cb, cov * alpha);
        }
    }
}

// --- Real 12 Zodiac Constellations (normalized local coords [-1..+1], true star patterns + edges) ---
typedef struct { float x, y; } pt2_t;
typedef struct { int a, b; } edge_t;
typedef struct {
    const pt2_t *stars;
    int n_stars;
    const edge_t *edges;
    int n_edges;
} constellation_t;

// 0: Capricornus (12시 염소)
static const pt2_t s_cap[] = { {-0.9,-0.2},{-0.2,-0.1},{0.8,-0.5},{0.4,0.6},{-0.4,0.4} };
static const edge_t e_cap[] = { {0,1},{1,2},{2,3},{3,4},{4,0} };
// 1: Aquarius (1시 물병)
static const pt2_t s_aqr[] = { {-0.8,-0.4},{-0.2,-0.5},{0.1,-0.1},{0.7,-0.2},{-0.3,0.4},{0.4,0.5} };
static const edge_t e_aqr[] = { {0,1},{1,2},{2,3},{2,4},{4,5} };
// 2: Pisces (2시 물고기)
static const pt2_t s_psc[] = { {-0.8,0.0},{-0.3,-0.4},{0.2,0.5},{0.8,0.1},{0.5,-0.5} };
static const edge_t e_psc[] = { {0,1},{1,2},{2,3},{3,4} };
// 3: Aries (3시 양)
static const pt2_t s_ari[] = { {-0.8,-0.3},{-0.1,-0.1},{0.5,0.2},{0.8,0.5} };
static const edge_t e_ari[] = { {0,1},{1,2},{2,3} };
// 4: Taurus (4시 황소)
static const pt2_t s_tau[] = { {-0.8,-0.6},{-0.2,-0.1},{0.1,0.1},{-0.2,0.3},{-0.8,0.6},{0.7,0.3} };
static const edge_t e_tau[] = { {0,1},{1,2},{2,3},{3,4},{2,5} };
// 5: Gemini (5시 쌍둥이)
static const pt2_t s_gem[] = { {-0.5,-0.8},{0.4,-0.7},{-0.4,0.0},{0.3,0.0},{-0.6,0.8},{0.5,0.7} };
static const edge_t e_gem[] = { {0,1},{0,2},{2,4},{1,3},{3,5},{2,3} };
// 6: Cancer (6시 게)
static const pt2_t s_cnc[] = { {0.0,0.0},{-0.6,-0.7},{0.6,-0.7},{-0.3,0.7},{0.4,0.7} };
static const edge_t e_cnc[] = { {1,0},{2,0},{0,3},{0,4} };
// 7: Leo (7시 사자)
static const pt2_t s_leo[] = { {-0.7,0.4},{-0.3,-0.2},{-0.5,-0.6},{0.0,-0.8},{0.3,-0.4},{0.8,0.4},{0.1,0.5} };
static const edge_t e_leo[] = { {2,3},{3,4},{4,1},{1,0},{0,6},{6,5},{5,4} };
// 8: Virgo (8시 처녀)
static const pt2_t s_vir[] = { {-0.7,-0.4},{-0.1,-0.3},{0.2,0.2},{0.8,0.5},{-0.2,0.5},{0.5,-0.5} };
static const edge_t e_vir[] = { {0,1},{1,2},{2,3},{1,4},{2,5} };
// 9: Libra (9시 천칭)
static const pt2_t s_lib[] = { {0.0,-0.7},{-0.7,0.0},{0.7,0.0},{-0.4,0.7},{0.4,0.7} };
static const edge_t e_lib[] = { {0,1},{0,2},{1,2},{1,3},{2,4} };
// 10: Scorpio (10시 전갈)
static const pt2_t s_sco[] = { {-0.7,-0.6},{-0.3,-0.3},{0.0,-0.1},{0.3,0.3},{0.6,0.6},{0.8,0.2},{0.6,-0.1} };
static const edge_t e_sco[] = { {0,1},{1,2},{2,3},{3,4},{4,5},{5,6} };
// 11: Sagittarius (11시 사수)
static const pt2_t s_sgr[] = { {-0.7,0.4},{-0.2,0.4},{0.3,0.4},{0.3,-0.2},{-0.2,-0.2},{0.7,-0.5},{-0.4,-0.6} };
static const edge_t e_sgr[] = { {0,1},{1,2},{2,3},{3,4},{4,1},{3,5},{4,6} };

static const constellation_t s_zodiac[12] = {
    { s_cap, 5, e_cap, 5 }, { s_aqr, 6, e_aqr, 5 }, { s_psc, 5, e_psc, 4 },
    { s_ari, 4, e_ari, 3 }, { s_tau, 6, e_tau, 5 }, { s_gem, 6, e_gem, 6 },
    { s_cnc, 5, e_cnc, 4 }, { s_leo, 7, e_leo, 7 }, { s_vir, 6, e_vir, 5 },
    { s_lib, 5, e_lib, 5 }, { s_sco, 7, e_sco, 6 }, { s_sgr, 7, e_sgr, 7 },
};

// Draw subtle 3D recessed inner vignette shadow around the cerulean sky disc
static void draw_sky_3d_depth(uint16_t *fb) {
    for (int y = (int)(CY - SKY_R); y <= (int)(CY + SKY_R); y++) {
        for (int x = (int)(CX - SKY_R); x <= (int)(CX + SKY_R); x++) {
            float dx = (float)x - CX;
            float dy = (float)y - CY;
            float r = sqrtf(dx * dx + dy * dy);
            if (r > SKY_R - 0.5f || r < SKY_R - 14.0f) continue;
            float t = (r - (SKY_R - 14.0f)) / 14.0f; // 0..1 near edge
            // Slightly deeper shadow on top-left for realistic 3D recessed rim lighting
            float light_bias = 0.72f + 0.28f * ((-dx - dy) / (SKY_R * 1.4f));
            float a = clampf(t * t * 0.34f * light_bias, 0.0f, 0.42f);
            blend_pixel_sky(fb, x, y, 12, 24, 68, a);
        }
    }
}

// 14 subtle twinkling background stars rotating along with the 24-hour celestial sky
static void draw_rotating_bg_stars(uint16_t *fb, float rot24_rad, float twinkle_t) {
    static const float bg_ang_deg[14] = { 12, 38, 67, 94, 121, 148, 174, 203, 229, 256, 281, 308, 332, 352 };
    static const float bg_rad_off[14] = { 34, 54, 24, 58, 38, 52, 29, 60, 44, 21, 56, 36, 48, 62 };
    for (int i = 0; i < 14; i++) {
        float ang = bg_ang_deg[i] * (float)(M_PI / 180.0) + rot24_rad;
        float sx = CX + cosf(ang) * bg_rad_off[i];
        float sy = CY + sinf(ang) * bg_rad_off[i];
        float tw = 0.50f + 0.50f * sinf(twinkle_t * 2.5f + (float)i * 1.7f);
        float rad = (i % 3 == 0) ? 1.5f : 1.0f;
        draw_aa_circle_sky(fb, sx, sy, rad + 0.9f, 255, 236, 175, 0.20f * tw);
        draw_aa_circle_sky(fb, sx, sy, rad, 255, 248, 210, 0.85f * tw);
    }
}

// Draw the 12 real zodiac constellations gliding along a LARGE 24-hour sky arc
// (rising on the right, crossing above the lit house, setting on the left!)
// Only ~2–3 large, crystal-clear constellations appear at a time — never crowded.
static void draw_rotating_constellations(uint16_t *fb, float rot24_rad, float twinkle_t) {
    const float pivot_x = CX;
    const float pivot_y = CY + 136.0f; // celestial pole shifted low for a grand wide horizon arc
    const float orbit_r = 166.0f;      // spacious 24h ring so only 2–3 constellations fill the sky
    const float c_scale = 20.5f;       // ~2x bigger & unmistakably clear!

    for (int i = 0; i < 12; i++) {
        // Each constellation occupies 30° of the 24-hour cycle (2 hours each across the zenith!)
        float base_ang = -M_PI * 0.5f + ((float)i / 12.0f) * (2.0f * (float)M_PI) + rot24_rad;
        float ox = pivot_x + cosf(base_ang) * orbit_r;
        float oy = pivot_y + sinf(base_ang) * orbit_r;

        // Skip constellations far outside the visible sky disc for fast rendering
        float dx = ox - CX;
        float dy = oy - CY;
        if (dx * dx + dy * dy > (SKY_R + c_scale + 6.0f) * (SKY_R + c_scale + 6.0f)) continue;

        float ca = cosf(base_ang + M_PI * 0.5f);
        float sa = sinf(base_ang + M_PI * 0.5f);
        const constellation_t *c = &s_zodiac[i];

        // Crisp glowing golden constellation lines
        for (int e = 0; e < c->n_edges; e++) {
            float x0 = ox + (c->stars[c->edges[e].a].x * ca - c->stars[c->edges[e].a].y * sa) * c_scale;
            float y0 = oy + (c->stars[c->edges[e].a].x * sa + c->stars[c->edges[e].a].y * ca) * c_scale;
            float x1 = ox + (c->stars[c->edges[e].b].x * ca - c->stars[c->edges[e].b].y * sa) * c_scale;
            float y1 = oy + (c->stars[c->edges[e].b].x * sa + c->stars[c->edges[e].b].y * ca) * c_scale;
            draw_aa_line_sky(fb, x0, y0, x1, y1, 0.70f, 255, 226, 132, 0.84f);
        }

        // Bold glowing golden stars with gentle twinkle
        for (int s = 0; s < c->n_stars; s++) {
            float sx = ox + (c->stars[s].x * ca - c->stars[s].y * sa) * c_scale;
            float sy = oy + (c->stars[s].x * sa + c->stars[s].y * ca) * c_scale;
            float tw = 0.75f + 0.25f * sinf(twinkle_t * 2.0f + (float)(i * 3 + s) * 1.1f);
            draw_aa_circle_sky(fb, sx, sy, 3.2f, 255, 212, 85, 0.34f * tw);
            draw_aa_circle_sky(fb, sx, sy, 2.0f, 255, 242, 148, 0.98f * tw);
        }
    }
}

// Stationary foreground dark cobalt curved hill + cozy house shifted LEFT (clear of hands!)
// with warm glowing lit yellow windows and subtle 3D shading
static void draw_fixed_hill_and_lit_house(uint16_t *fb) {
    // Smooth dark cobalt hill with gentle 3D top rim highlight
    const uint8_t hr = 28, hg = 50, hb = 122;
    const float hill_cy = 274.0f;
    const float hill_r  = 86.0f;
    for (int y = 186; y <= 252; y++) {
        for (int x = 108; x <= 252; x++) {
            float d = sqrtf((x - CX) * (x - CX) + (y - hill_cy) * (y - hill_cy));
            if (d <= hill_r + 0.5f) {
                float cov = clampf(hill_r + 0.5f - d, 0.0f, 1.0f);
                // Slight vertical gradient for cozy 3D depth
                float shade = clampf((float)(y - 186) / 66.0f, 0.0f, 1.0f);
                uint8_t cr = (uint8_t)(hr + (1.0f - shade) * 14.0f);
                uint8_t cg = (uint8_t)(hg + (1.0f - shade) * 20.0f);
                uint8_t cb = (uint8_t)(hb + (1.0f - shade) * 24.0f);
                blend_pixel_sky(fb, x, y, cr, cg, cb, cov);
            }
        }
    }

    // Crisp architectural peaked-roof house shifted to the LEFT slope (center x=148, clear of clock hands!)
    const int hcx = 148;
    const int hx0 = hcx - 10, hx1 = hcx + 10, hy0 = 198, hy1 = 219;

    // House walls (sharp rectangular silhouette with subtle left-to-right 3D shading)
    for (int y = hy0; y <= hy1; y++) {
        for (int x = hx0; x <= hx1; x++) {
            int lit = (x < hcx + 2) ? 6 : -2;
            blend_pixel_sky(fb, x, y, hr + lit, hg + lit, hb + lit + 2, 1.0f);
        }
    }
    // Overhanging pitched triangular roof (extends 3px past both walls so it reads unmistakably as a house!)
    for (int row = 0; row <= 13; row++) {
        int y = hy0 - row;
        int half = 13 - row;
        for (int x = hcx - half; x <= hcx + half; x++) {
            blend_pixel_sky(fb, x, y, hr - 6, hg - 6, hb - 8, 1.0f);
        }
    }
    // Cute chimney on left-top roof slope
    for (int y = 186; y <= 194; y++) {
        for (int x = hcx - 8; x <= hcx - 5; x++) {
            blend_pixel_sky(fb, x, y, hr - 6, hg - 6, hb - 8, 1.0f);
        }
    }
    // Crisp glowing golden 4-pane window (gentle warm glow strictly around window panes)
    for (int y = 202; y <= 212; y++) {
        for (int x = hcx - 7; x <= hcx + 7; x++) {
            float d = sqrtf((float)((x - hcx) * (x - hcx) + (y - 207) * (y - 207)));
            float glow = clampf(1.0f - d / 8.5f, 0.0f, 1.0f) * 0.28f;
            blend_pixel_sky(fb, x, y, 255, 214, 82, glow);
        }
    }
    // 2x2 warm yellow window panes with crisp dark window frame cross
    for (int y = 203; y <= 206; y++) {
        for (int x = hcx - 5; x <= hcx - 1; x++) blend_pixel_sky(fb, x, y, 255, 228, 102, 1.0f);
        for (int x = hcx + 1; x <= hcx + 5; x++) blend_pixel_sky(fb, x, y, 255, 228, 102, 1.0f);
    }
    for (int y = 208; y <= 211; y++) {
        for (int x = hcx - 5; x <= hcx - 1; x++) blend_pixel_sky(fb, x, y, 255, 228, 102, 1.0f);
        for (int x = hcx + 1; x <= hcx + 5; x++) blend_pixel_sky(fb, x, y, 255, 228, 102, 1.0f);
    }
}

static inline float clock_frac_to_rad(float frac) {
    return (-90.0f + frac * 360.0f) * (float)(M_PI / 180.0);
}

static float s_twinkle_t = 0.0f;

void gauge_ui_init(void) {
}

void gauge_ui_render_clock(uint16_t *fb, const clock_state_t *state) {
    if (!fb) return;
    s_twinkle_t += 0.06f;

    // 1. Blit centered Zodiac outer dial (12 characters + 1..12 + 05..60 + clean sky)
    memcpy(fb, ZODIAC_BG, GC9B72_WIDTH * GC9B72_HEIGHT * 2);

    // 2. 3D recessed shadow-box rim depth inside sky circle
    draw_sky_3d_depth(fb);

    // 3. Rotate scattered background stars + REAL 12 zodiac constellations (360° per 24 hours)
    float day_frac = ((float)state->hour + (float)state->minute / 60.0f + (float)state->second / 3600.0f) / 24.0f;
    float rot24_rad = -day_frac * 2.0f * (float)M_PI;
    draw_rotating_bg_stars(fb, rot24_rad, s_twinkle_t);
    draw_rotating_constellations(fb, rot24_rad, s_twinkle_t);

    // 4. Stationary dark cobalt curved hill + cozy lit house shifted LEFT (clear of hands!)
    draw_fixed_hill_and_lit_house(fb);

    // 5. Longer, bolder 3D-shaded analog watch hands
    float sec_f  = ((float)state->second + (float)state->millis * 0.001f) / 60.0f;
    float min_f  = ((float)state->minute + sec_f) / 60.0f;
    float hour_f = ((float)(state->hour % 12) + min_f) / 12.0f;

    float ang_h = clock_frac_to_rad(hour_f);
    float ang_m = clock_frac_to_rad(min_f);
    float ang_s = clock_frac_to_rad(sec_f);

    // Hour hand (longer, bolder, 3D shadow + subtle bevel)
    draw_aa_rot_trapezoid(fb, ang_h, -18.0f, 92.0f, 5.8f, 5.0f, 2.5f, 4.0f, 0, 0, 0, 0.34f);
    draw_aa_rot_trapezoid(fb, ang_h, -18.0f, 92.0f, 5.8f, 5.0f, 0.0f, 0.0f, 22, 24, 28, 1.0f);
    draw_aa_rot_trapezoid(fb, ang_h, -12.0f, 88.0f, 1.6f, 1.2f, -0.9f, -0.9f, 90, 96, 108, 0.38f);
    draw_aa_circle(fb, CX + cosf(ang_h) * 92.0f, CY + sinf(ang_h) * 92.0f, 5.0f, 22, 24, 28, 1.0f);

    // Minute hand (longer, bolder, 3D shadow + subtle bevel)
    draw_aa_rot_trapezoid(fb, ang_m, -22.0f, 134.0f, 4.8f, 4.0f, 3.0f, 4.5f, 0, 0, 0, 0.34f);
    draw_aa_rot_trapezoid(fb, ang_m, -22.0f, 134.0f, 4.8f, 4.0f, 0.0f, 0.0f, 20, 22, 26, 1.0f);
    draw_aa_rot_trapezoid(fb, ang_m, -14.0f, 130.0f, 1.3f, 0.9f, -0.8f, -0.8f, 92, 98, 110, 0.38f);
    draw_aa_circle(fb, CX + cosf(ang_m) * 134.0f, CY + sinf(ang_m) * 134.0f, 4.0f, 20, 22, 26, 1.0f);

    // Longer, bolder bright red second hand with 3D shadow
    draw_aa_rot_trapezoid(fb, ang_s, -36.0f, 144.0f, 1.9f, 1.5f, 2.0f, 3.0f, 0, 0, 0, 0.28f);
    draw_aa_rot_trapezoid(fb, ang_s, -36.0f, 144.0f, 1.9f, 1.5f, 0.0f, 0.0f, 224, 38, 38, 1.0f);

    // Glossy 3D warm-gold center cap
    draw_aa_circle(fb, CX + 1.5f, CY + 2.5f, 8.2f, 0, 0, 0, 0.30f);
    draw_aa_circle(fb, CX, CY, 7.6f, 28, 24, 20, 1.0f);
    draw_aa_circle(fb, CX, CY, 5.6f, 228, 184, 76, 1.0f);
    draw_aa_circle(fb, CX - 1.5f, CY - 1.5f, 2.0f, 255, 244, 188, 0.85f);
}
