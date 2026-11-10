/**
 * @file cute_eye.c
 * @brief Own the CUTE face buffer and keep expression tokens off the second UART.
 *
 * The panel is the AiCore 0.96" ST7735S (ModuleTests/AiCoreDisplay):
 * SCLK GPIO8, MOSI GPIO4, CS GPIO45, DC GPIO2, RST GPIO46, BL GPIO6.
 * Landscape 160x80 uses MADCTL 0xA8 and a Y gap of 24. Backlight is on when
 * the pin is low. Pixel bytes go out high byte first.
 */

#include <stdbool.h>
#include <string.h>

#include "tal_api.h"
#include "tal_system.h"

#include "cute_eye.h"
#include "cute_eye_draw.h"
#include "cute_eye_state.h"

#if defined(PLATFORM_ESP32)
#include "driver/gpio.h"
#include "driver/spi_master.h"
#define CUTE_EYE_PANEL 1
#else
#define CUTE_EYE_PANEL 0
#endif

#define CUTE_EYE_FB_W 160
#define CUTE_EYE_FB_H 80

#if CUTE_EYE_PANEL
#define CUTE_EYE_PIN_SCLK 8
#define CUTE_EYE_PIN_MOSI 4
#define CUTE_EYE_PIN_CS   45
#define CUTE_EYE_PIN_DC   2
#define CUTE_EYE_PIN_RST  46
#define CUTE_EYE_PIN_BL   6
#define CUTE_EYE_Y_GAP    24

#define ST7735_SWRESET 0x01
#define ST7735_SLPOUT  0x11
#define ST7735_INVOFF  0x20
#define ST7735_DISPON  0x29
#define ST7735_CASET   0x2A
#define ST7735_RASET   0x2B
#define ST7735_RAMWR   0x2C
#define ST7735_MADCTL  0x36
#define ST7735_COLMOD  0x3A
#define ST7735_FRMCTR1 0xB1
#define ST7735_FRMCTR2 0xB2
#define ST7735_FRMCTR3 0xB3
#define ST7735_INVCTR  0xB4
#define ST7735_PWCTR1  0xC0
#define ST7735_PWCTR2  0xC1
#define ST7735_PWCTR3  0xC2
#define ST7735_PWCTR4  0xC3
#define ST7735_PWCTR5  0xC4
#define ST7735_VMCTR1  0xC5
#define ST7735_GMCTRP1 0xE0
#define ST7735_GMCTRN1 0xE1
#endif

static CUTE_EYE_STATE_T s_eye;
static uint16_t        *s_fb;
static int              s_fb_w;
static int              s_fb_h;
static bool             s_ready;
#if CUTE_EYE_PANEL
static bool                s_panel_ready;
static bool                s_panel_tried;
static spi_device_handle_t s_spi;
#endif

static uint32_t cute_eye_now(void)
{
    return (uint32_t)tal_system_get_millisecond();
}

#if CUTE_EYE_PANEL
static void cute_eye_gpio_out(gpio_num_t pin, int level)
{
    gpio_config_t cfg;

    memset(&cfg, 0, sizeof(cfg));
    cfg.pin_bit_mask = 1ULL << pin;
    cfg.mode         = GPIO_MODE_OUTPUT;
    gpio_config(&cfg);
    gpio_set_level(pin, level);
}

static void cute_eye_spi_bytes(const void *data, int nbytes)
{
    spi_transaction_t tx;

    if (nbytes <= 0 || !s_spi) {
        return;
    }
    memset(&tx, 0, sizeof(tx));
    tx.length    = (size_t)nbytes * 8;
    tx.tx_buffer = data;
    spi_device_polling_transmit(s_spi, &tx);
}

static void cute_eye_cmd(uint8_t cmd)
{
    gpio_set_level(CUTE_EYE_PIN_DC, 0);
    cute_eye_spi_bytes(&cmd, 1);
    gpio_set_level(CUTE_EYE_PIN_DC, 1);
}

static void cute_eye_cmd_data(uint8_t cmd, const uint8_t *data, int len)
{
    cute_eye_cmd(cmd);
    if (data && len > 0) {
        cute_eye_spi_bytes(data, len);
    }
}

static void cute_eye_panel_hw_reset(void)
{
    cute_eye_gpio_out(CUTE_EYE_PIN_CS, 1);
    cute_eye_gpio_out(CUTE_EYE_PIN_DC, 1);
    cute_eye_gpio_out(CUTE_EYE_PIN_RST, 1);
    cute_eye_gpio_out(CUTE_EYE_PIN_BL, 1);
    tal_system_sleep(10);
    gpio_set_level(CUTE_EYE_PIN_RST, 0);
    tal_system_sleep(100);
    gpio_set_level(CUTE_EYE_PIN_RST, 1);
    tal_system_sleep(100);
}

static void cute_eye_panel_init_seq(void)
{
    static const uint8_t frm1[]  = {0x05, 0x3C, 0x3C};
    static const uint8_t frm3[]  = {0x05, 0x3C, 0x3C, 0x05, 0x3C, 0x3C};
    static const uint8_t inv[]   = {0x03};
    static const uint8_t pwr1[]  = {0x0E, 0x0E, 0x04};
    static const uint8_t pwr2[]  = {0xC0};
    static const uint8_t pwr3[]  = {0x0D, 0x00};
    static const uint8_t pwr4[]  = {0x8D, 0x2A};
    static const uint8_t pwr5[]  = {0x8D, 0xEE};
    static const uint8_t vcom[]  = {0x04};
    static const uint8_t color[] = {0x05};
    static const uint8_t gamma_p[] = {
        0x05, 0x1A, 0x0B, 0x15, 0x3D, 0x38, 0x2E, 0x30, 0x2D, 0x28, 0x30, 0x3B, 0x00, 0x01, 0x02, 0x10};
    static const uint8_t gamma_n[] = {
        0x05, 0x1A, 0x0B, 0x15, 0x36, 0x2E, 0x28, 0x2B, 0x2B, 0x28, 0x30, 0x3B, 0x00, 0x01, 0x02, 0x10};
    static const uint8_t madctl[] = {0xA8};

    gpio_set_level(CUTE_EYE_PIN_CS, 0);
    cute_eye_cmd(ST7735_SWRESET);
    cute_eye_cmd(ST7735_SLPOUT);
    cute_eye_cmd_data(ST7735_FRMCTR1, frm1, sizeof(frm1));
    cute_eye_cmd_data(ST7735_FRMCTR2, frm1, sizeof(frm1));
    cute_eye_cmd_data(ST7735_FRMCTR3, frm3, sizeof(frm3));
    cute_eye_cmd_data(ST7735_INVCTR, inv, sizeof(inv));
    cute_eye_cmd_data(ST7735_PWCTR1, pwr1, sizeof(pwr1));
    cute_eye_cmd_data(ST7735_PWCTR2, pwr2, sizeof(pwr2));
    cute_eye_cmd_data(ST7735_PWCTR3, pwr3, sizeof(pwr3));
    cute_eye_cmd_data(ST7735_PWCTR4, pwr4, sizeof(pwr4));
    cute_eye_cmd_data(ST7735_PWCTR5, pwr5, sizeof(pwr5));
    cute_eye_cmd_data(ST7735_VMCTR1, vcom, sizeof(vcom));
    cute_eye_cmd_data(ST7735_COLMOD, color, sizeof(color));
    cute_eye_cmd_data(ST7735_GMCTRP1, gamma_p, sizeof(gamma_p));
    cute_eye_cmd_data(ST7735_GMCTRN1, gamma_n, sizeof(gamma_n));
    cute_eye_cmd(ST7735_INVOFF);
    cute_eye_cmd(ST7735_SLPOUT);
    tal_system_sleep(120);
    cute_eye_cmd(ST7735_DISPON);
    gpio_set_level(CUTE_EYE_PIN_CS, 1);

    gpio_set_level(CUTE_EYE_PIN_CS, 0);
    cute_eye_cmd_data(ST7735_MADCTL, madctl, sizeof(madctl));
    gpio_set_level(CUTE_EYE_PIN_CS, 1);
}

static void cute_eye_swap565(uint16_t *fb, int n)
{
    int i;

    for (i = 0; i < n; i++) {
        uint16_t c = fb[i];
        fb[i]      = (uint16_t)((c << 8) | (c >> 8));
    }
}

static void cute_eye_window(void)
{
    uint8_t  caset[4];
    uint8_t  raset[4];
    uint16_t x0 = 0;
    uint16_t x1 = (uint16_t)(CUTE_EYE_FB_W - 1);
    uint16_t y0 = CUTE_EYE_Y_GAP;
    uint16_t y1 = (uint16_t)(CUTE_EYE_Y_GAP + CUTE_EYE_FB_H - 1);

    caset[0] = (uint8_t)(x0 >> 8);
    caset[1] = (uint8_t)(x0 & 0xFF);
    caset[2] = (uint8_t)(x1 >> 8);
    caset[3] = (uint8_t)(x1 & 0xFF);
    raset[0] = (uint8_t)(y0 >> 8);
    raset[1] = (uint8_t)(y0 & 0xFF);
    raset[2] = (uint8_t)(y1 >> 8);
    raset[3] = (uint8_t)(y1 & 0xFF);
    cute_eye_cmd_data(ST7735_CASET, caset, 4);
    cute_eye_cmd_data(ST7735_RASET, raset, 4);
    cute_eye_cmd(ST7735_RAMWR);
}

static bool cute_eye_panel_open(void)
{
    spi_bus_config_t             bus;
    spi_device_interface_config_t dev;
    esp_err_t                    err;

    memset(&bus, 0, sizeof(bus));
    bus.mosi_io_num     = CUTE_EYE_PIN_MOSI;
    bus.miso_io_num     = -1;
    bus.sclk_io_num     = CUTE_EYE_PIN_SCLK;
    bus.quadwp_io_num   = -1;
    bus.quadhd_io_num   = -1;
    bus.max_transfer_sz = CUTE_EYE_FB_W * CUTE_EYE_FB_H * (int)sizeof(uint16_t);
    err                 = spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO);
    if (err != ESP_OK) {
        PR_ERR("cute eye: SPI2 init failed (%d)", (int)err);
        return false;
    }

    memset(&dev, 0, sizeof(dev));
    dev.clock_speed_hz = 40 * 1000 * 1000;
    dev.mode           = 0;
    dev.spics_io_num   = -1;
    dev.queue_size     = 1;
    err                = spi_bus_add_device(SPI2_HOST, &dev, &s_spi);
    if (err != ESP_OK) {
        PR_ERR("cute eye: SPI device add failed (%d)", (int)err);
        spi_bus_free(SPI2_HOST);
        return false;
    }

    cute_eye_panel_hw_reset();
    cute_eye_panel_init_seq();
    gpio_set_level(CUTE_EYE_PIN_BL, 0);
    PR_NOTICE("cute eye: ST7735S 160x80 SCLK %d MOSI %d CS %d DC %d RST %d BL %d", CUTE_EYE_PIN_SCLK,
              CUTE_EYE_PIN_MOSI, CUTE_EYE_PIN_CS, CUTE_EYE_PIN_DC, CUTE_EYE_PIN_RST, CUTE_EYE_PIN_BL);
    return true;
}
#endif

static void cute_eye_flush(void)
{
#if CUTE_EYE_PANEL
    int n;

    if (!s_fb || !s_panel_ready) {
        return;
    }
    n = s_fb_w * s_fb_h;
    cute_eye_swap565(s_fb, n);
    gpio_set_level(CUTE_EYE_PIN_CS, 0);
    cute_eye_window();
    cute_eye_spi_bytes(s_fb, n * (int)sizeof(uint16_t));
    gpio_set_level(CUTE_EYE_PIN_CS, 1);
#else
    return;
#endif
}

void cute_eye_init(void)
{
    if (s_ready) {
        return;
    }
    cute_eye_state_init(&s_eye);
    s_fb_w = CUTE_EYE_FB_W;
    s_fb_h = CUTE_EYE_FB_H;
    s_fb   = tal_malloc((size_t)s_fb_w * (size_t)s_fb_h * sizeof(uint16_t));
    if (!s_fb) {
        PR_ERR("cute eye: framebuffer alloc failed");
        return;
    }
    memset(s_fb, 0, (size_t)s_fb_w * (size_t)s_fb_h * sizeof(uint16_t));
    s_ready = true;
#if CUTE_EYE_PANEL
    if (!s_panel_tried) {
        s_panel_tried = true;
        s_panel_ready = cute_eye_panel_open();
        if (!s_panel_ready) {
            PR_WARN("cute eye: panel init failed, face stays in memory");
        }
    }
#else
    PR_NOTICE("cute eye: local face ready (%dx%d)", s_fb_w, s_fb_h);
#endif
}

void cute_eye_poll(void)
{
    if (!s_ready) {
        cute_eye_init();
    }
    if (!s_ready || !s_fb) {
        return;
    }
    cute_eye_state_step(&s_eye, cute_eye_now());
    cute_eye_draw_frame(s_fb, s_fb_w, s_fb_h, &s_eye);
    cute_eye_flush();
}

bool cute_eye_take_command(const char *cmd)
{
    char     tok[16];
    uint32_t now;

    cute_eye_copy_token(cmd, tok, sizeof(tok));
    if (!s_ready) {
        cute_eye_init();
    }
    now = cute_eye_now();
    if (cute_eye_is_color_token(tok)) {
        cute_eye_state_apply_token(&s_eye, tok, now);
        PR_NOTICE("cute eye: local color \"%s\" (still sent for the body ack)", tok);
        return false;
    }
    if (!cute_eye_is_expression_token(tok)) {
        return false;
    }
    cute_eye_state_apply_token(&s_eye, tok, now);
    if (s_ready && s_fb) {
        cute_eye_draw_frame(s_fb, s_fb_w, s_fb_h, &s_eye);
        cute_eye_flush();
    }
    PR_NOTICE("cute eye: local \"%s\"", tok);
    return true;
}
