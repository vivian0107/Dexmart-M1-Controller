#include "main.h"
#include "m1_battery_board.h"
#include "m1_battery_config.h"

/* A0 = CN8 pin 1 = PA0 / ADC1_IN1 (ST UM2505).
 * Single conversions are checked without waiting, so CAN/watchdogs keep running.
 * Long sample time accommodates a divider; actual settling/filtering still needs
 * verification with the final R1/R2 and board reference (JP8).
 */
static ADC_HandleTypeDef adc;
static M1_BatterySample sample;
static uint32_t started_at,next_at,sum_raw,sum_vref;
static uint8_t initialized,pending,channel,pairs;
static const M1_BatteryConfig config={R1_OHM,R2_OHM,M1_BATTERY_FULL_MV,M1_BATTERY_DIVIDER_VERIFIED};

static void invalid(const char *reason) {
    sample.valid=0; sample.reason=reason;
    pending=0; channel=0; pairs=0; sum_raw=sum_vref=0;
    next_at=HAL_GetTick()+100;
}
void M1_BatteryBoard_Init(void) {
    GPIO_InitTypeDef pin={0}; RCC_PeriphCLKInitTypeDef clock={0};
    initialized=0; invalid("adc_init_failed");
    __HAL_RCC_GPIOA_CLK_ENABLE(); __HAL_RCC_ADC12_CLK_ENABLE();
    clock.PeriphClockSelection=RCC_PERIPHCLK_ADC12;
    clock.Adc12ClockSelection=RCC_ADC12CLKSOURCE_SYSCLK;
    if(HAL_RCCEx_PeriphCLKConfig(&clock)!=HAL_OK) return;
    pin.Pin=GPIO_PIN_0; pin.Mode=GPIO_MODE_ANALOG; pin.Pull=GPIO_NOPULL;
    HAL_GPIO_Init(GPIOA,&pin);
    adc.Instance=ADC1;
    adc.Init.ClockPrescaler=ADC_CLOCK_ASYNC_DIV16;
    adc.Init.Resolution=ADC_RESOLUTION_12B;
    adc.Init.DataAlign=ADC_DATAALIGN_RIGHT;
    adc.Init.ScanConvMode=ADC_SCAN_DISABLE;
    adc.Init.EOCSelection=ADC_EOC_SINGLE_CONV;
    adc.Init.LowPowerAutoWait=DISABLE; adc.Init.ContinuousConvMode=DISABLE;
    adc.Init.NbrOfConversion=1; adc.Init.DiscontinuousConvMode=DISABLE;
    adc.Init.ExternalTrigConv=ADC_SOFTWARE_START;
    adc.Init.ExternalTrigConvEdge=ADC_EXTERNALTRIGCONVEDGE_NONE;
    adc.Init.DMAContinuousRequests=DISABLE; adc.Init.Overrun=ADC_OVR_DATA_PRESERVED;
    adc.Init.OversamplingMode=DISABLE;
    if(HAL_ADC_Init(&adc)!=HAL_OK || HAL_ADCEx_Calibration_Start(&adc,ADC_SINGLE_ENDED)!=HAL_OK) return;
    /* Enable VREFINT once and let it settle before the first conversion. */
    LL_ADC_SetCommonPathInternalCh(__LL_ADC_COMMON_INSTANCE(ADC1),LL_ADC_PATH_INTERNAL_VREFINT);
    initialized=1; invalid("not_sampled");
}
void M1_BatteryBoard_Poll(void) {
    uint32_t now=HAL_GetTick();
    if(!initialized) return;
    if(pending) {
        if(__HAL_ADC_GET_FLAG(&adc,ADC_FLAG_EOC)) {
            const uint32_t raw=HAL_ADC_GetValue(&adc);
            if(HAL_ADC_Stop(&adc)!=HAL_OK) { invalid("adc_error"); return; }
            pending=0;
            if(channel==0) { sum_raw+=raw; channel=1; }
            else {
                sum_vref+=raw; channel=0; ++pairs;
                if(pairs==8) {
                    sample=m1_battery_convert(&config,(uint16_t)((sum_raw+4)/8),
                        (uint16_t)((sum_vref+4)/8),*VREFINT_CAL_ADDR,now);
                    pairs=0; sum_raw=sum_vref=0;
                }
                next_at=now+10;
            }
        } else if(now-started_at>=10) { (void)HAL_ADC_Stop(&adc); invalid("adc_timeout"); }
        return;
    }
    if(now-next_at>=0x80000000u) return;
    {
        ADC_ChannelConfTypeDef c={0};
        c.Channel=channel?ADC_CHANNEL_VREFINT:ADC_CHANNEL_1;
        c.Rank=ADC_REGULAR_RANK_1; c.SamplingTime=ADC_SAMPLETIME_640CYCLES_5;
        c.SingleDiff=ADC_SINGLE_ENDED; c.OffsetNumber=ADC_OFFSET_NONE;
        if(HAL_ADC_ConfigChannel(&adc,&c)!=HAL_OK || HAL_ADC_Start(&adc)!=HAL_OK) {
            invalid("adc_error"); return;
        }
        pending=1; started_at=now;
    }
}
M1_BatterySample M1_BatteryBoard_Sample(void) { return sample; }
