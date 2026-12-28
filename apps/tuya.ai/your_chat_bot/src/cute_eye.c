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
#include <stdio.h>
#include <string.h>

#include "tal_api.h"
#include "tal_system.h"

#include "cute_eye.h"
#include "cute_eye_draw.h"
#include "cute_eye_state.h"

#if defined(PLATFORM_ESP32)
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/idf_additions.h"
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
/* Speaker tasks sit at FreeRTOS priority 4. Draw below them.
 * The SPI ISR belongs to the core that opened the bus, so stay on core 0. */
#define CUTE_EYE_FRAME_MS  50
#define CUTE_EYE_TASK_PRIO 2
#define CUTE_EYE_TASK_CORE 0
/* One full frame is 25KB. Smaller DMA bursts leave room for Wi-Fi on this core. */
#define CUTE_EYE_SPI_CHUNK 2560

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
static MUTEX_HANDLE     s_draw_mu;
#if CUTE_EYE_PANEL
static uint8_t             *s_dma_buf;
static bool                s_panel_ready;
static bool                s_panel_tried;
static bool                s_anim_on;
static volatile bool       s_paint_busy;
static volatile uint32_t   s_draw_ms;
static portMUX_TYPE        s_paint_mux = portMUX_INITIALIZER_UNLOCKED;
static spi_device_handle_t s_spi;
#endif

static uint32_t cute_eye_now(void)
{
    return (uint32_t)tal_system_get_millisecond();
}

static void cute_eye_lock(void)
{
    if (s_draw_mu) {
        tal_mutex_lock(s_draw_mu);
    }
}

static void cute_eye_unlock(void)
{
    if (s_draw_mu) {
        tal_mutex_unlock(s_draw_mu);
    }
}

#if CUTE_EYE_PANEL
/* Non-blocking. The timer fallback must not wait on a frame the anim task is already painting. */
static bool cute_eye_paint_claim(void)
{
    bool claimed = false;

    taskENTER_CRITICAL(&s_paint_mux);
    if (!s_paint_busy) {
        s_paint_busy = true;
        claimed      = true;
    }
    taskEXIT_CRITICAL(&s_paint_mux);
    return claimed;
}

static void cute_eye_paint_release(void)
{
    taskENTER_CRITICAL(&s_paint_mux);
    s_paint_busy = false;
    taskEXIT_CRITICAL(&s_paint_mux);
}
#endif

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

static bool cute_eye_spi_bytes(const void *data, int nbytes)
{
    const uint8_t *p = data;

    if (nbytes <= 0 || !s_spi || !data) {
        return false;
    }
    while (nbytes > 0) {
        spi_transaction_t tx;
        int               n = nbytes > CUTE_EYE_SPI_CHUNK ? CUTE_EYE_SPI_CHUNK : nbytes;
        const void       *src = p;
        esp_err_t         err;

        /* SPI DMA cannot read the PSRAM framebuffer. Bounce each chunk through internal RAM. */
        if (s_dma_buf) {
            memcpy(s_dma_buf, p, (size_t)n);
            src = s_dma_buf;
        }
        memset(&tx, 0, sizeof(tx));
        tx.length    = (size_t)n * 8;
        tx.tx_buffer = src;
        /* Queue the transfer and wait. Polling spins and stalls the other core's SPI ISR. */
        err = spi_device_transmit(s_spi, &tx);
        if (err != ESP_OK) {
            return false;
        }
        p += n;
        nbytes -= n;
    }
    return true;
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
    bus.max_transfer_sz = CUTE_EYE_SPI_CHUNK;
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
    if (!cute_eye_spi_bytes(s_fb, n * (int)sizeof(uint16_t))) {
        static bool s_spi_warned;

        if (!s_spi_warned) {
            s_spi_warned = true;
            PR_WARN("cute eye: SPI frame send failed");
        }
    }
    gpio_set_level(CUTE_EYE_PIN_CS, 1);
#else
    return;
#endif
}

static void cute_eye_render(void)
{
    CUTE_EYE_STATE_T snap;
    uint32_t         now;

    if (!s_ready || !s_fb) {
        return;
    }
    now = cute_eye_now();
    /* Gaze and Jr updates only need the lock for the step. Paint must not hold it. */
    cute_eye_lock();
    cute_eye_state_step(&s_eye, now);
    snap = s_eye;
    cute_eye_unlock();
#if CUTE_EYE_PANEL
    if (!cute_eye_paint_claim()) {
        return;
    }
#endif
    cute_eye_draw_frame(s_fb, s_fb_w, s_fb_h, &snap, now);
    cute_eye_flush();
#if CUTE_EYE_PANEL
    s_draw_ms = now;
    cute_eye_paint_release();
#endif
}

#if CUTE_EYE_PANEL
static void cute_eye_task(void *arg)
{
    (void)arg;
    /* Open the bus on this core so the SPI ISR stays with the painter. */
    if (!s_panel_tried) {
        s_panel_tried = true;
        s_panel_ready = cute_eye_panel_open();
        if (!s_panel_ready) {
            PR_WARN("cute eye: panel init failed, face stays in memory");
        }
    }
    for (;;) {
        static uint32_t s_stack_log_ms;
        uint32_t        now = cute_eye_now();

        cute_eye_render();
        if (s_stack_log_ms == 0 || (uint32_t)(now - s_stack_log_ms) >= 5000u) {
            s_stack_log_ms = now;
            PR_INFO("cute eye: stack free %u", (unsigned)uxTaskGetStackHighWaterMark(NULL));
        }
        vTaskDelay(pdMS_TO_TICKS(CUTE_EYE_FRAME_MS));
    }
}

static void cute_eye_anim_start(void)
{
    BaseType_t ok;

    if (s_anim_on) {
        return;
    }
    if (!s_draw_mu && tal_mutex_create_init(&s_draw_mu) != OPRT_OK) {
        PR_ERR("cute eye: mutex failed");
        return;
    }
    ok = xTaskCreatePinnedToCore(cute_eye_task, "cute_eye", 8192, NULL, CUTE_EYE_TASK_PRIO, NULL, CUTE_EYE_TASK_CORE);
    if (ok != pdPASS) {
        PR_ERR("cute eye: anim task failed");
        return;
    }
    s_anim_on = true;
    PR_NOTICE("cute eye: drawing on core %d every %d ms", CUTE_EYE_TASK_CORE, CUTE_EYE_FRAME_MS);
}
#endif

void cute_eye_set_round(bool on)
{
    cute_eye_lock();
    s_eye.round_eyes = on;
    cute_eye_unlock();
}

bool cute_eye_is_round(void)
{
    bool on;

    cute_eye_lock();
    on = s_eye.round_eyes;
    cute_eye_unlock();
    return on;
}

void cute_eye_init(void)
{
    if (s_ready) {
        return;
    }
    cute_eye_state_init(&s_eye);
    s_fb_w = CUTE_EYE_FB_W;
    s_fb_h = CUTE_EYE_FB_H;
#if CUTE_EYE_PANEL
    /* Keep the 25KB frame in PSRAM. SPI still needs a small internal DMA bounce buffer. */
    s_fb = heap_caps_malloc((size_t)s_fb_w * (size_t)s_fb_h * sizeof(uint16_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    s_dma_buf = heap_caps_malloc(CUTE_EYE_SPI_CHUNK, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA);
    if (!s_dma_buf) {
        PR_ERR("cute eye: DMA bounce buffer alloc failed");
        if (s_fb) {
            heap_caps_free(s_fb);
            s_fb = NULL;
        }
        s_fb = heap_caps_malloc((size_t)s_fb_w * (size_t)s_fb_h * sizeof(uint16_t),
                                MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA);
    }
#endif
    if (!s_fb) {
        s_fb = tal_malloc((size_t)s_fb_w * (size_t)s_fb_h * sizeof(uint16_t));
#if CUTE_EYE_PANEL
        if (s_fb) {
            PR_WARN("cute eye: framebuffer is not in PSRAM");
        }
#endif
    }
    if (!s_fb) {
        PR_ERR("cute eye: framebuffer alloc failed");
        return;
    }
#if CUTE_EYE_PANEL
    PR_NOTICE("cute eye: framebuffer %u bytes in PSRAM, DMA bounce %u bytes",
              (unsigned)((size_t)s_fb_w * (size_t)s_fb_h * sizeof(uint16_t)),
              (unsigned)(s_dma_buf ? CUTE_EYE_SPI_CHUNK : 0));
#endif
    memset(s_fb, 0, (size_t)s_fb_w * (size_t)s_fb_h * sizeof(uint16_t));
    s_ready = true;
#if CUTE_EYE_PANEL
    cute_eye_anim_start();
#else
    PR_NOTICE("cute eye: local face ready (%dx%d)", s_fb_w, s_fb_h);
#endif
}

void cute_eye_poll(void)
{
    uint32_t now;

    if (!s_ready) {
        cute_eye_init();
    }
    now = cute_eye_now();
#if CUTE_EYE_PANEL
    /* The anim task owns the panel while it keeps painting. A second raster on this
     * timer would block Jr updates. Draw here only after the task has stopped. */
    if (s_anim_on && s_paint_busy) {
        return;
    }
    if (s_anim_on && s_draw_ms != 0 && (uint32_t)(now - s_draw_ms) < 200u) {
        return;
    }
    {
        static uint32_t s_poll_ms;

        if (s_poll_ms != 0 && (uint32_t)(now - s_poll_ms) < CUTE_EYE_FRAME_MS) {
            return;
        }
        s_poll_ms = now;
    }
#endif
    cute_eye_render();
}

static bool __cute_eye_parse_jr_line(const char *cmd, int *hx, int *ry)
{
    const char *p = cmd;
    int         x = 0;
    int         y = 0;

    if (!cmd || !hx || !ry) {
        return false;
    }
    while (*p == ' ' || *p == '\t') {
        p++;
    }
    if (p[0] != 'J' || p[1] != 'r') {
        return false;
    }
    p += 2;
    if (*p != ' ' && *p != '\t') {
        return false;
    }
    if (sscanf(p, "%d %d", &x, &y) != 2) {
        return false;
    }
    *hx = x;
    *ry = y;
    return true;
}

static int __cute_eye_apply(const char *cmd)
{
    char     tok[16];
    uint32_t now;
    int      hx = 0;
    int      ry = 0;

    if (!cmd) {
        return 0;
    }
    if (__cute_eye_parse_jr_line(cmd, &hx, &ry)) {
        if (!s_ready) {
            cute_eye_init();
        }
        now = cute_eye_now();
        cute_eye_lock();
        cute_eye_state_set_jr_gaze(&s_eye, hx, ry, now);
        cute_eye_unlock();
        return 1;
    }
    cute_eye_copy_token(cmd, tok, sizeof(tok));
    if (tok[0] == '\0') {
        return 0;
    }
    if (!s_ready) {
        cute_eye_init();
    }
    now = cute_eye_now();
    cute_eye_lock();
    if (cute_eye_is_color_token(tok)) {
        cute_eye_state_apply_token(&s_eye, tok, now);
        cute_eye_unlock();
        return 2;
    }
    if (!cute_eye_is_expression_token(tok)) {
        cute_eye_unlock();
        return 0;
    }
    cute_eye_state_apply_token(&s_eye, tok, now);
#if CUTE_EYE_PANEL
    if (!s_anim_on) {
        cute_eye_unlock();
        cute_eye_render();
        return 1;
    }
#else
    if (s_ready && s_fb) {
        cute_eye_state_step(&s_eye, now);
        cute_eye_draw_frame(s_fb, s_fb_w, s_fb_h, &s_eye, now);
        cute_eye_flush();
    }
#endif
    cute_eye_unlock();
    return 1;
}

/* Body draws the face until we send XAS. XAs hands drawing back to the body. */
static bool s_upper_owns_face = false;

void cute_eye_note_sent_line(const char *str)
{
    const char *p;

    if (!str) {
        return;
    }
    p = str;
    while (*p) {
        if ((*p == 'X' || *p == 'x') && (p[1] == 'A' || p[1] == 'a')) {
            p += 2;
            while (*p && *p != '~' && *p != '\n' && *p != '\r' && *p != ' ') {
                if (*p == 'S') {
                    s_upper_owns_face = true;
                } else if (*p == 's') {
                    s_upper_owns_face = false;
                }
                p++;
            }
            continue;
        }
        p++;
    }
}

bool cute_eye_upper_owns_face(void)
{
    return s_upper_owns_face;
}

bool cute_eye_take_command(const char *cmd)
{
    int kind = __cute_eye_apply(cmd);

    if (kind == 2) {
        PR_NOTICE("cute eye: local color \"%s\" (still sent for the body ack)", cmd);
        return false;
    }
    if (kind == 1) {
        /* The all-in-one plays these. XAS keeps them on this board. */
        if (!s_upper_owns_face) {
            PR_NOTICE("cute eye: send expression \"%s\" to the body", cmd);
            return false;
        }
        PR_NOTICE("cute eye: local \"%s\"", cmd);
        return true;
    }
    return false;
}

bool cute_eye_accept_line(const char *cmd)
{
    int  kind = __cute_eye_apply(cmd);
    int  hx;
    int  ry;

    if (kind == 0) {
        return false;
    }
    /* Jr gaze streams at stick rate; keep the log quiet. */
    if (!__cute_eye_parse_jr_line(cmd, &hx, &ry)) {
        PR_NOTICE("cute eye: \"%s\"", cmd);
    }
    return true;
}

void cute_eye_set_jr_gaze(int hx, int ry)
{
    uint32_t now;

    if (!s_ready) {
        cute_eye_init();
    }
    now = cute_eye_now();
    cute_eye_lock();
    cute_eye_state_set_jr_gaze(&s_eye, hx, ry, now);
    cute_eye_unlock();
}
