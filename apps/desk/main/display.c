#include "display.h"

#include "sdkconfig.h"

#if !CONFIG_DESK_OLED

esp_err_t display_start(void)
{
    return ESP_OK;
}

#else

#include <stdbool.h>
#include <string.h>

#include "desk.h"
#include "driver/i2c_master.h"
#include "esp_lcd_io_i2c.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_ssd1306.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "display";

#define W 128
#define H 64

/* SSD1306 page layout: one byte = 8 vertical pixels, bit 0 at the top. */
static uint8_t s_fb[W * H / 8];
static esp_lcd_panel_handle_t s_panel;

static void px(int x, int y)
{
    if (x >= 0 && x < W && y >= 0 && y < H) {
        s_fb[(y / 8) * W + x] |= (uint8_t)(1u << (y % 8));
    }
}

static void rect(int x, int y, int w, int h)
{
    for (int i = x; i < x + w; i++) {
        for (int j = y; j < y + h; j++) {
            px(i, j);
        }
    }
}

/* Seven-segment digits: no font table needed for the big height. */
#define DW 20 /* digit width */
#define DH 40 /* digit height */
#define T 5   /* segment thickness */

static void digit(int x, int y, int d)
{
    /* segments a b c d e f g */
    static const uint8_t seg[10] = {0x3f, 0x06, 0x5b, 0x4f, 0x66, 0x6d, 0x7d, 0x07, 0x7f, 0x6f};
    const uint8_t s = seg[d % 10];
    const int mid = y + (DH - T) / 2;
    if (s & 0x01) rect(x, y, DW, T);                       /* a */
    if (s & 0x02) rect(x + DW - T, y, T, DH / 2);          /* b */
    if (s & 0x04) rect(x + DW - T, y + DH / 2, T, DH / 2); /* c */
    if (s & 0x08) rect(x, y + DH - T, DW, T);              /* d */
    if (s & 0x10) rect(x, y + DH / 2, T, DH / 2);          /* e */
    if (s & 0x20) rect(x, y, T, DH / 2);                   /* f */
    if (s & 0x40) rect(x, mid, DW, T);                     /* g */
}

/* 5x7 glyphs (columns, bit 0 at the top) for the few words shown. */
static const char k_chars[] = " ACDEFGIKMNOPRSTW";
static const uint8_t k_glyphs[][5] = {
    {0x00, 0x00, 0x00, 0x00, 0x00}, {0x7e, 0x11, 0x11, 0x11, 0x7e}, {0x3e, 0x41, 0x41, 0x41, 0x22},
    {0x7f, 0x41, 0x41, 0x22, 0x1c}, {0x7f, 0x49, 0x49, 0x49, 0x41}, {0x7f, 0x09, 0x09, 0x09, 0x01},
    {0x3e, 0x41, 0x49, 0x49, 0x7a}, {0x00, 0x41, 0x7f, 0x41, 0x00}, {0x7f, 0x08, 0x14, 0x22, 0x41},
    {0x7f, 0x02, 0x0c, 0x02, 0x7f}, {0x7f, 0x04, 0x08, 0x10, 0x7f}, {0x3e, 0x41, 0x41, 0x41, 0x3e},
    {0x7f, 0x09, 0x09, 0x09, 0x06}, {0x7f, 0x09, 0x19, 0x29, 0x46}, {0x46, 0x49, 0x49, 0x49, 0x31},
    {0x01, 0x01, 0x7f, 0x01, 0x01}, {0x3f, 0x40, 0x38, 0x40, 0x3f},
};

static void text(int x, int y, const char *s, int scale)
{
    for (; *s; s++) {
        const char *p = strchr(k_chars, *s);
        const int g = p ? (int)(p - k_chars) : 0;
        for (int c = 0; c < 5; c++) {
            for (int r = 0; r < 7; r++) {
                if (k_glyphs[g][c] & (1u << r)) {
                    rect(x + c * scale, y + r * scale, scale, scale);
                }
            }
        }
        x += 6 * scale;
    }
}

static void arrow(int x, int y, bool up)
{
    for (int r = 0; r < 8; r++) {
        const int row = up ? y + r : y + 7 - r;
        rect(x + 7 - r, row, 2 * r + 1, 1);
    }
}

static void render(const desk_view_t *v)
{
    memset(s_fb, 0, sizeof(s_fb));
    if (v->link != DESK_LINK_READY || !v->have_height) {
        text(22, 12, "NO DESK", 2);
        if (v->link == DESK_LINK_PAIRING) {
            text(43, 40, "PAIRING", 1);
        } else if (v->link == DESK_LINK_CONNECTING || v->link == DESK_LINK_SETUP) {
            text(34, 40, "CONNECTING", 1);
        }
        return;
    }
    /* cm with one decimal, e.g. 107.3 */
    int tenths = (int)v->height_mm;  /* mm = tenths of a cm */
    if (tenths < 0) tenths = 0;
    if (tenths > 9999) tenths = 9999;
    const int digits[4] = {tenths / 1000, tenths / 100 % 10, tenths / 10 % 10, tenths % 10};
    int x = 2;
    const int y = 12;
    for (int i = 0; i < 4; i++) {
        if (i == 0 && digits[0] == 0) {
            x += DW + 3;  /* no leading zero below 100 cm */
            continue;
        }
        if (i == 3) {
            rect(x, y + DH - T, T, T);  /* decimal point */
            x += T + 3;
        }
        digit(x, y, digits[i]);
        x += DW + 3;
    }
    text(W - 13, y + DH - 7, "CM", 1);
    if (v->moving || v->speed != 0) {
        const bool up = v->moving ? v->target_mm > v->height_mm : v->speed > 0;
        arrow(W - 16, 0, up);
    }
}

static void display_task(void *arg)
{
    (void)arg;
    desk_view_t v, shown = {0};
    bool first = true;
    for (;;) {
        desk_view(&v);
        const bool changed = first || v.link != shown.link || v.have_height != shown.have_height ||
                             v.height_mm != shown.height_mm || v.moving != shown.moving ||
                             (v.speed != 0) != (shown.speed != 0);
        if (changed) {
            render(&v);
            esp_lcd_panel_draw_bitmap(s_panel, 0, 0, W, H, s_fb);
            shown = v;
            first = false;
        }
        vTaskDelay(pdMS_TO_TICKS(200));
    }
}

esp_err_t display_start(void)
{
    i2c_master_bus_handle_t bus;
    const i2c_master_bus_config_t bc = {
        .i2c_port = I2C_NUM_0,
        .sda_io_num = CONFIG_DESK_OLED_SDA,
        .scl_io_num = CONFIG_DESK_OLED_SCL,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    esp_err_t err = i2c_new_master_bus(&bc, &bus);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "I2C bus failed: %s", esp_err_to_name(err));
        return err;
    }
    esp_lcd_panel_io_handle_t io;
    const esp_lcd_panel_io_i2c_config_t ioc = {
        .dev_addr = CONFIG_DESK_OLED_ADDR,
        .scl_speed_hz = 400000,
        .control_phase_bytes = 1,
        .dc_bit_offset = 6,
        .lcd_cmd_bits = 8,
        .lcd_param_bits = 8,
    };
    err = esp_lcd_new_panel_io_i2c(bus, &ioc, &io);
    if (err != ESP_OK) {
        return err;
    }
    esp_lcd_panel_ssd1306_config_t sc = {.height = H};
    const esp_lcd_panel_dev_config_t pc = {
        .bits_per_pixel = 1,
        .reset_gpio_num = -1,
        .vendor_config = &sc,
    };
    err = esp_lcd_new_panel_ssd1306(io, &pc, &s_panel);
    if (err == ESP_OK) err = esp_lcd_panel_reset(s_panel);
    if (err == ESP_OK) err = esp_lcd_panel_init(s_panel);
    if (err == ESP_OK) err = esp_lcd_panel_disp_on_off(s_panel, true);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "SSD1306 not found at 0x%02x: %s", CONFIG_DESK_OLED_ADDR, esp_err_to_name(err));
        return err;
    }
    if (xTaskCreate(display_task, "display", 3072, NULL, 2, NULL) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    ESP_LOGI(TAG, "SSD1306 on SDA %d / SCL %d", CONFIG_DESK_OLED_SDA, CONFIG_DESK_OLED_SCL);
    return ESP_OK;
}

#endif
