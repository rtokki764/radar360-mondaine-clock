#include "gc9b72.h"
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/spi_master.h"
#include "driver/gpio.h"
#include "driver/ledc.h"
#include "esp_log.h"

static const char *TAG = "gc9b72";
static spi_device_handle_t s_spi = NULL;

static void lcd_cmd(uint8_t cmd) {
    gpio_set_level(PIN_LCD_DC, 0);
    spi_transaction_t t;
    memset(&t, 0, sizeof(t));
    t.length = 8;
    t.tx_buffer = &cmd;
    spi_device_polling_transmit(s_spi, &t);
}

static void lcd_data(const uint8_t *data, size_t len) {
    if (len == 0) return;
    gpio_set_level(PIN_LCD_DC, 1);
    spi_transaction_t t;
    memset(&t, 0, sizeof(t));
    t.length = len * 8;
    t.tx_buffer = data;
    spi_device_polling_transmit(s_spi, &t);
}

static void lcd_cmd_data(uint8_t cmd, const uint8_t *data, size_t len) {
    lcd_cmd(cmd);
    if (data && len > 0) {
        lcd_data(data, len);
    }
}

typedef struct {
    uint8_t cmd;
    uint8_t len;
    uint8_t data[32];
} lcd_init_cmd_t;

// Exact GC9B72 init sequence verified on GeekMagic Radar 360 (RD03)
// Source: scottbambrick/esphome-geekmagic-radar-360 (radar-360.yaml)
static const lcd_init_cmd_t s_init_cmds[] = {
    {0xFE, 0, {}},
    {0xEF, 0, {}},
    {0x80, 1, {0x19}},
    {0x82, 1, {0x09}},
    {0x83, 1, {0x03}},
    {0x88, 1, {0x00}},
    {0x89, 1, {0x38}},
    {0x8A, 1, {0x40}},
    {0x8B, 1, {0x0A}},
    {0x8C, 1, {0x00}},
    {0x81, 1, {0xFF}},
    {0x84, 1, {0xFF}},
    {0x85, 1, {0xFF}},
    {0x86, 1, {0xFF}},
    {0x87, 1, {0xFF}},
    {0x8E, 1, {0xFF}},
    {0x8F, 1, {0xFF}},
    {0x98, 1, {0x3E}},
    {0x99, 1, {0x3E}},
    {0x7D, 1, {0x72}},
    {0x70, 10, {0x02, 0x03, 0x03, 0x06, 0x03, 0x03, 0x09, 0x07, 0x09, 0x03}},
    {0x90, 4, {0x06, 0x06, 0x01, 0x01}},
    {0x93, 3, {0x02, 0xFF, 0x00}},
    {0xCB, 1, {0x02}},
    {0xFB, 2, {0x00, 0x00}},
    {0xF6, 1, {0xC0}},
    {0x6C, 7, {0x00, 0x00, 0x22, 0x00, 0xCC, 0x04, 0x58}},
    {0xAA, 2, {0x0B, 0x00}},
    {0xEC, 1, {0x07}},
    {0xF9, 1, {0x40}},
    {0xEB, 2, {0x01, 0x67}},
    {0x74, 6, {0x01, 0x60, 0x00, 0x00, 0x00, 0x00}},
    {0xB5, 3, {0x14, 0x14, 0x14}},
    {0x6E, 32, {
        0x0B, 0x0B, 0x09, 0x09, 0x13, 0x13, 0x11, 0x11,
        0x16, 0x15, 0x01, 0x04, 0x00, 0x0D, 0x1D, 0x00,
        0x00, 0x1D, 0x0D, 0x00, 0x04, 0x08, 0x15, 0x16,
        0x12, 0x12, 0x14, 0x14, 0x0A, 0x0A, 0x0C, 0x0C
    }},
    {0x60, 4, {0x38, 0x1C, 0x13, 0x56}},
    {0x61, 4, {0xF8, 0x0A, 0x13, 0x56}},
    {0x62, 4, {0xF8, 0x0B, 0x13, 0x56}},
    {0x63, 4, {0x38, 0x1C, 0x13, 0x56}},
    {0x64, 6, {0x38, 0x20, 0x72, 0xF8, 0x13, 0x56}},
    {0x65, 6, {0x78, 0x1A, 0x70, 0x0B, 0x56, 0x13}},
    {0x66, 6, {0x38, 0x24, 0x72, 0xFC, 0x13, 0x56}},
    {0x68, 7, {0xB3, 0x08, 0x0E, 0x08, 0x0E, 0x0A, 0x0A}},
    {0x69, 7, {0xB3, 0x08, 0x0E, 0x08, 0x0E, 0x0A, 0x0A}},
    {0x6A, 2, {0x00, 0x00}},
    {0x3A, 1, {0x05}}, // RGB565
    {0x7C, 2, {0xB6, 0x29}},
    {0xAC, 1, {0x40}},
    {0xC3, 1, {0x1A}},
    {0xC4, 1, {0x24}},
    {0xC9, 1, {0x2F}},
    {0xF0, 6, {0x11, 0x17, 0x08, 0x06, 0x05, 0x38}},
    {0xF1, 6, {0x4D, 0x72, 0x72, 0x2D, 0x34, 0x8F}},
    {0xF2, 6, {0x11, 0x17, 0x08, 0x06, 0x05, 0x38}},
    {0xF3, 6, {0x4D, 0x72, 0x72, 0x2D, 0x34, 0x8F}},
    {0xB4, 1, {0x0A}},
    {0x35, 1, {0x00}}, // TE on
    {0xFE, 0, {}},
    {0xEE, 0, {}},
};

static void backlight_init(void) {
    ledc_timer_config_t timer_cfg = {
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .duty_resolution = LEDC_TIMER_10_BIT,
        .timer_num = LEDC_TIMER_0,
        .freq_hz = 20000,
        .clk_cfg = LEDC_AUTO_CLK,
    };
    ledc_timer_config(&timer_cfg);

    ledc_channel_config_t ch_cfg = {
        .gpio_num = PIN_LCD_BL,
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .channel = LEDC_CHANNEL_0,
        .intr_type = LEDC_INTR_DISABLE,
        .timer_sel = LEDC_TIMER_0,
        .duty = 1023, // Active LOW: 1023 = OFF initially
        .hpoint = 0,
    };
    ledc_channel_config(&ch_cfg);
}

void gc9b72_set_backlight(uint8_t percent) {
    if (percent > 100) percent = 100;
    // Active LOW: 0% -> 1023, 100% -> 0
    uint32_t duty = 1023 - ((uint32_t)percent * 1023) / 100;
    ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, duty);
    ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0);
}

void gc9b72_set_rotation(uint8_t madctl) {
    lcd_cmd_data(0x36, &madctl, 1);
}

static void lcd_set_window(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1) {
    uint8_t col[4] = { (uint8_t)(x0 >> 8), (uint8_t)(x0 & 0xFF), (uint8_t)(x1 >> 8), (uint8_t)(x1 & 0xFF) };
    uint8_t row[4] = { (uint8_t)(y0 >> 8), (uint8_t)(y0 & 0xFF), (uint8_t)(y1 >> 8), (uint8_t)(y1 & 0xFF) };
    lcd_cmd_data(0x2A, col, 4);
    lcd_cmd_data(0x2B, row, 4);
}

esp_err_t gc9b72_init(void) {
    backlight_init();

    // DC & RST GPIOs
    gpio_config_t io_cfg = {
        .pin_bit_mask = (1ULL << PIN_LCD_DC) | (1ULL << PIN_LCD_RST),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&io_cfg);

    // SPI2 bus (CS tied low on board, MISO unused)
    spi_bus_config_t buscfg = {
        .mosi_io_num = PIN_LCD_MOSI,
        .miso_io_num = -1,
        .sclk_io_num = PIN_LCD_CLK,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = GC9B72_WIDTH * 40 * 2, // 40-line DMA chunk
    };
    esp_err_t err = spi_bus_initialize(SPI2_HOST, &buscfg, SPI_DMA_CH_AUTO);
    if (err != ESP_OK) return err;

    spi_device_interface_config_t devcfg = {
        .clock_speed_hz = 20 * 1000 * 1000, // 20 MHz verified stable
        .mode = 0,
        .spics_io_num = -1, // CS hard-wired low
        .queue_size = 4,
    };
    err = spi_bus_add_device(SPI2_HOST, &devcfg, &s_spi);
    if (err != ESP_OK) return err;

    // Hardware reset
    gpio_set_level(PIN_LCD_RST, 1);
    vTaskDelay(pdMS_TO_TICKS(10));
    gpio_set_level(PIN_LCD_RST, 0);
    vTaskDelay(pdMS_TO_TICKS(20));
    gpio_set_level(PIN_LCD_RST, 1);
    vTaskDelay(pdMS_TO_TICKS(120));

    // Send verified init sequence
    for (size_t i = 0; i < sizeof(s_init_cmds) / sizeof(s_init_cmds[0]); i++) {
        lcd_cmd_data(s_init_cmds[i].cmd, s_init_cmds[i].data, s_init_cmds[i].len);
    }

    // MADCTL: RGB order, default rotation 90° CW for assembled Radar 360 case
    gc9b72_set_rotation(0x60);

    // Inversion OFF (verified for Radar 360)
    lcd_cmd(0x20);

    // Sleep out
    lcd_cmd(0x11);
    vTaskDelay(pdMS_TO_TICKS(120));

    // Display ON
    lcd_cmd(0x29);
    vTaskDelay(pdMS_TO_TICKS(20));

    ESP_LOGI(TAG, "GC9B72 360x360 initialized OK (20 MHz SPI)");
    return ESP_OK;
}

void gc9b72_push_framebuffer(const uint16_t *fb) {
    // Full frame: 360 x 360 RGB565 (already byte-swapped for SPI big-endian)
    lcd_set_window(0, 0, GC9B72_WIDTH - 1, GC9B72_HEIGHT - 1);
    lcd_cmd(0x2C); // RAMWR
    gpio_set_level(PIN_LCD_DC, 1);

    const int chunk_rows = 40;
    const size_t chunk_bytes = GC9B72_WIDTH * chunk_rows * 2;
    const uint8_t *ptr = (const uint8_t *)fb;
    int y = 0;
    while (y < GC9B72_HEIGHT) {
        int rows = GC9B72_HEIGHT - y;
        if (rows > chunk_rows) rows = chunk_rows;
        size_t bytes = (size_t)rows * GC9B72_WIDTH * 2;
        (void)chunk_bytes;

        spi_transaction_t t;
        memset(&t, 0, sizeof(t));
        t.length = bytes * 8;
        t.tx_buffer = ptr;
        spi_device_polling_transmit(s_spi, &t);

        ptr += bytes;
        y += rows;
    }
}
