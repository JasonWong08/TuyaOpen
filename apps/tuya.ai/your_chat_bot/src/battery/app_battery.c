/**
 * @file app_battery.c
 * @brief app_battery module is used to
 * @version 0.1
 * @copyright Copyright (c) 2021-2025 Tuya Inc. All Rights Reserved.
 */
#include "app_battery.h"

#include "tal_api.h"

#include "tkl_adc.h"


/***********************************************************
************************macro define************************
***********************************************************/
#define GET_BATTERY_TIME_MS          (5 * 60 * 1000) // 5 minutes

#define ADC_BATTERY_ADC_PIN TUYA_GPIO_NUM_13
// ADC channel number get from tkl_adc.c file
#define ADC_BATTERY_ADC_CHANNEL 15

/***********************************************************
***********************typedef define***********************
***********************************************************/

/***********************************************************
********************function declaration********************
***********************************************************/

/***********************************************************
***********************variable define**********************
***********************************************************/
static TUYA_ADC_BASE_CFG_T sg_adc_cfg = {
    .ch_list.data = 1 << ADC_BATTERY_ADC_CHANNEL,
    .ch_nums      = 1, // adc Number of channel lists
    .width        = 12,
    .mode         = TUYA_ADC_CONTINUOUS,
    .type         = TUYA_ADC_INNER_SAMPLE_VOL,
    .conv_cnt     = 1,
};

static TIMER_ID sg_battery_timer_id = NULL;

volatile static bool sg_is_charging = false;

static uint8_t sg_battery_percentage = 50;

#define BVC_MAP_CNT 11
static const int32_t bvc_map[] = {
    2800, 3100, 3280, 3440, 3570, 3680, 3780, 3880, 3980, 4090, 4200,
};

/***********************************************************
***********************function define**********************
***********************************************************/

static void __battery_status_process(void)
{
    OPERATE_RET rt            = OPRT_OK;
    int32_t     battery_value = 0;

    if (sg_is_charging) {
        PR_INFO("battery is charging");
        // TODO: Update DP

        // Update UI
        return;
    }

    TUYA_CALL_ERR_LOG(tkl_adc_read_voltage(TUYA_ADC_NUM_0, &battery_value, 1));
    if (OPRT_OK != rt) {
        PR_ERR("read battery adc failed");
        return;
    }
    battery_value = battery_value / 1000; // convert to mV

    PR_INFO("battery voltage: %d mV", battery_value);

    // 2M/510K
    battery_value = battery_value * 4; // voltage divider ratio

    // WAIT todo convert voltage to percentage
    sg_battery_percentage = 100;
    for (uint8_t i = 0; i < BVC_MAP_CNT - 1; i++) {
        if (battery_value >= bvc_map[i]) {
            sg_battery_percentage = i * 10;
        }
    }

    // TODO: update dp

    // Update UI

    return;
}

static void __battery_timer_cb(TIMER_ID timer_id, void *arg)
{
    __battery_status_process();
    return;
}

OPERATE_RET app_battery_init(void)
{
    OPERATE_RET rt = OPRT_OK;

    PR_DEBUG("battery init");

    TUYA_CALL_ERR_RETURN(tkl_adc_init(TUYA_ADC_NUM_0, &sg_adc_cfg));

    // Create battery status timer
    TUYA_CALL_ERR_RETURN(tal_sw_timer_create(__battery_timer_cb, NULL, &sg_battery_timer_id));
    TUYA_CALL_ERR_RETURN(tal_sw_timer_start(sg_battery_timer_id, GET_BATTERY_TIME_MS, TAL_TIMER_CYCLE));
    TUYA_CALL_ERR_RETURN(tal_sw_timer_trigger(sg_battery_timer_id));

    return rt;
}

void app_battery_get_status(uint8_t *percentage, bool *is_charging)
{
    if (NULL == percentage || NULL == is_charging) {
        return;
    }

    *percentage  = sg_battery_percentage;
    *is_charging = sg_is_charging;

    return;
}