/**
 * @file second_uart.c
 * @brief Second UART (UART1) to robot MCU via tal_uart; pins from tkl_uart (S3: GPIO17/18).
 *
 * @copyright Copyright (c) 2021-2026 Tuya Inc. All Rights Reserved.
 */

#include <stdio.h>
#include <string.h>

#include "tal_api.h"
#include "tal_mutex.h"
#include "tal_system.h"
#include "tal_thread.h"
#include "tal_uart.h"

#include "quaddle_robot_bridge.h"
#include "second_uart.h"
#include "cute_eye.h"

#if defined(ENABLE_CHAT_BOT_ROBOT_SECOND_UART) && ENABLE_CHAT_BOT_ROBOT_SECOND_UART

#define ROBOT_UART_PORT TUYA_UART_NUM_1

#define SECOND_UART_LAST_MAX 128

static bool   s_initialized;
static bool   s_boot_xas_online;
static bool   s_boot_xas_offline;
static MUTEX_HANDLE s_tx_mutex;
static THREAD_HANDLE s_rx_thread;
static char   s_last_cmd[SECOND_UART_LAST_MAX];
static size_t s_last_len;

static void __second_uart_rx_task(void *args)
{
    (void)args;

    while (s_initialized) {
        int available = tal_uart_get_rx_data_size(ROBOT_UART_PORT);
        if (available > 0) {
            uint8_t data[32];
            int     read_len = tal_uart_read(ROBOT_UART_PORT, data,
                                             (available > (int)sizeof(data)) ? sizeof(data) : (uint32_t)available);
            if (read_len > 0) {
                for (int i = 0; i < read_len; i++) {
                    quaddle_robot_bridge_handle_robot_rx((char)data[i]);
                }
            }
        }
        tal_system_sleep(20);
    }
}

static void __second_uart_start_rx_task(void)
{
    OPERATE_RET rt;
    THREAD_CFG_T cfg = {
        .priority   = THREAD_PRIO_5,
        .stackDepth = 2048,
        .thrdname   = "robot_uart_rx",
    };

    if (s_rx_thread) {
        return;
    }

    TUYA_CALL_ERR_LOG(tal_thread_create_and_start(&s_rx_thread, NULL, NULL, __second_uart_rx_task, NULL, &cfg));
}

static void __second_uart_log_tx(const uint8_t *data, size_t length)
{
    char   escaped[SECOND_UART_LAST_MAX * 2];
    size_t out = 0;

    if (!data || length == 0) {
        return;
    }
    /* w%ssid%password is a credential line. Log that it was sent, not the secret. */
    if (length >= 2 && data[0] == 'w' && data[1] == '%') {
        PR_NOTICE("second_uart: TX UART%d GPIO%d/%d %u bytes: \"w%%<wifi credential>\"",
                  (int)SECOND_UART_HW_PORT, (int)SECOND_UART_TX_PIN, (int)SECOND_UART_RX_PIN, (unsigned)length);
        return;
    }
    for (size_t i = 0; i < length && out + 1 < sizeof(escaped); i++) {
        if (data[i] == '\n') {
            if (out + 2 >= sizeof(escaped)) {
                break;
            }
            escaped[out++] = '\\';
            escaped[out++] = 'n';
        } else if (data[i] == '\r') {
            if (out + 2 >= sizeof(escaped)) {
                break;
            }
            escaped[out++] = '\\';
            escaped[out++] = 'r';
        } else if (data[i] >= 0x20 && data[i] <= 0x7e) {
            escaped[out++] = (char)data[i];
        } else {
            if (out + 4 >= sizeof(escaped)) {
                break;
            }
            snprintf(&escaped[out], sizeof(escaped) - out, "\\x%02X", data[i]);
            out += 4;
        }
    }
    escaped[out] = '\0';
    PR_NOTICE("second_uart: TX UART%d GPIO%d/%d %u bytes: \"%s\"", (int)SECOND_UART_HW_PORT, (int)SECOND_UART_TX_PIN,
              (int)SECOND_UART_RX_PIN, (unsigned)length, escaped);
}

static bool __second_uart_same_as_last(const void *data, size_t len)
{
    return (s_last_len == len && len > 0 && memcmp(s_last_cmd, data, len) == 0);
}

static void __second_uart_remember(const void *data, size_t len)
{
    if (len >= SECOND_UART_LAST_MAX) {
        len = SECOND_UART_LAST_MAX - 1;
    }
    memcpy(s_last_cmd, data, len);
    s_last_cmd[len] = '\0';
    s_last_len      = len;
}

static OPERATE_RET __second_uart_ensure_init(void)
{
    if (s_initialized) {
        return OPRT_OK;
    }
    return second_uart_init();
}

OPERATE_RET second_uart_init(void)
{
    TAL_UART_CFG_T cfg;

    if (s_initialized) {
        return OPRT_OK;
    }

    if (!s_tx_mutex) {
        OPERATE_RET mutex_rt = tal_mutex_create_init(&s_tx_mutex);
        if (mutex_rt != OPRT_OK) {
            PR_ERR("second_uart: create mutex failed %d", mutex_rt);
            return mutex_rt;
        }
    }

    memset(&cfg, 0, sizeof(cfg));
    cfg.rx_buffer_size    = SECOND_UART_BUF_SIZE;
    cfg.open_mode         = 0;
    cfg.base_cfg.baudrate = SECOND_UART_BAUD_RATE;
    cfg.base_cfg.parity   = TUYA_UART_PARITY_TYPE_NONE;
    cfg.base_cfg.databits = TUYA_UART_DATA_LEN_8BIT;
    cfg.base_cfg.stopbits = TUYA_UART_STOP_LEN_1BIT;
    cfg.base_cfg.flowctrl = TUYA_UART_FLOWCTRL_NONE;

    OPERATE_RET rt = tal_uart_init(ROBOT_UART_PORT, &cfg);
    if (rt == OPRT_INVALID_PARM) {
        PR_WARN("second_uart: tal_uart_init UART%d returned %d (port busy?)", (int)ROBOT_UART_PORT, rt);
        s_initialized = true;
        __second_uart_start_rx_task();
        return OPRT_OK;
    }
    if (rt != OPRT_OK) {
        PR_ERR("second_uart: tal_uart_init UART%d failed %d", (int)ROBOT_UART_PORT, rt);
        return rt;
    }

    s_initialized = true;
    s_last_len    = 0;
    __second_uart_start_rx_task();
    PR_NOTICE("second_uart: ready UART%d TX=GPIO%d RX=GPIO%d @ %d baud", (int)SECOND_UART_HW_PORT,
              (int)SECOND_UART_TX_PIN, (int)SECOND_UART_RX_PIN, SECOND_UART_BAUD_RATE);
    return OPRT_OK;
}

OPERATE_RET second_uart_send_boot_xas(bool network_up)
{
    OPERATE_RET rt;

    if (network_up) {
        if (s_boot_xas_online) {
            return OPRT_OK;
        }
    } else if (s_boot_xas_offline || s_boot_xas_online) {
        return OPRT_OK;
    }

    if (!s_initialized) {
        rt = second_uart_init();
        if (rt != OPRT_OK) {
            return rt;
        }
    }

    rt = second_uart_send_string_force("XAS~");
    if (rt != OPRT_OK) {
        PR_ERR("second_uart: boot \"XAS~\" failed");
        return rt;
    }
    if (network_up) {
        s_boot_xas_online = true;
        PR_NOTICE("second_uart: sent UART \"XAS~\" after network up");
    } else {
        s_boot_xas_offline = true;
        PR_NOTICE("second_uart: sent UART \"XAS~\" without network");
    }
    return OPRT_OK;
}

void second_uart_deinit(void)
{
    if (!s_initialized) {
        return;
    }
    tal_uart_deinit(ROBOT_UART_PORT);
    s_initialized = false;
    s_last_len    = 0;
}

static OPERATE_RET __second_uart_send_data(const uint8_t *data, size_t length, bool force)
{
    int written;

    if (!data || length == 0) {
        return OPRT_INVALID_PARM;
    }

    OPERATE_RET rt = __second_uart_ensure_init();
    if (rt != OPRT_OK) {
        return rt;
    }

    if (!force && __second_uart_same_as_last(data, length)) {
        PR_DEBUG("second_uart: skip duplicate (%u bytes)", (unsigned)length);
        return OPRT_OK;
    }

    if (s_tx_mutex) {
        tal_mutex_lock(s_tx_mutex);
    }

    written = tal_uart_write(ROBOT_UART_PORT, data, (uint32_t)length);
    if (written < 0 || (size_t)written != length) {
        PR_WARN("second_uart: wrote %d of %u", written, (unsigned)length);
        if (s_tx_mutex) {
            tal_mutex_unlock(s_tx_mutex);
        }
        return OPRT_COM_ERROR;
    }

    __second_uart_remember(data, length);
    __second_uart_log_tx(data, length);
    if (s_tx_mutex) {
        tal_mutex_unlock(s_tx_mutex);
    }
    return OPRT_OK;
}

OPERATE_RET second_uart_send_data(const uint8_t *data, size_t length)
{
    return __second_uart_send_data(data, length, false);
}

OPERATE_RET second_uart_send_data_force(const uint8_t *data, size_t length)
{
    return __second_uart_send_data(data, length, true);
}

OPERATE_RET second_uart_send_test(const char *cmd)
{
    s_last_len = 0;
    return second_uart_send_string(cmd ? cmd : "kbkF 3");
}

static OPERATE_RET __second_uart_send_string(const char *str, bool force)
{
    char   buf[SECOND_UART_LAST_MAX];
    size_t n;

    if (!str) {
        return OPRT_INVALID_PARM;
    }
    if (cute_eye_take_command(str)) {
        return OPRT_OK;
    }

    n = strlen(str);
    if (n + 2 >= sizeof(buf)) {
        return OPRT_INVALID_PARM;
    }
    memcpy(buf, str, n);
    if (n == 0 || buf[n - 1] != '\n') {
        buf[n++] = '\n';
    }
    buf[n] = '\0';
    return __second_uart_send_data((const uint8_t *)buf, n, force);
}

OPERATE_RET second_uart_send_string(const char *str)
{
    return __second_uart_send_string(str, false);
}

OPERATE_RET second_uart_send_string_force(const char *str)
{
    return __second_uart_send_string(str, true);
}

OPERATE_RET second_uart_send_line(const char *str)
{
    return second_uart_send_string(str);
}

OPERATE_RET second_uart_send_stand_up_command(void)
{
    return second_uart_send_string(ROBOT_STAND_UP_CMD);
}

OPERATE_RET second_uart_send_rest_command(void)
{
    return second_uart_send_string(ROBOT_REST_CMD);
}

#endif /* ENABLE_CHAT_BOT_ROBOT_SECOND_UART */
