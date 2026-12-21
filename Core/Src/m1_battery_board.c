#include "main.h"
#include "m1_battery_board.h"
#include "m1_battery_config.h"

/* A0 = CN8 pin 1 = PA0 / ADC1_IN1. ADC1 is owned by this module.
 * Match 2nd-ugv's synchronous /4 ADC clock, independent mode and 247.5-cycle
 * sampling. Retain M1's nonblocking A0/VREFINT pairs and idle workaround. */
typedef struct { uint16_t raw, vref; } BatteryReading;
static ADC_HandleTypeDef adc;
static M1_BatterySample sample;
static BatteryReading readings[M1_BATTERY_MAX_SAMPLES];
static uint32_t started_at,next_at,pair_at,window_at;
static uint16_t count,a0_raw;
static uint8_t initialized,pending,channel,window_fault,discard_first;
static const M1_BatteryConfig config={R1_OHM,R2_OHM,M1_BATTERY_FULL_MV,M1_BATTERY_DIVIDER_VERIFIED};

static void invalid(const char *reason,uint32_t now) {
    sample.valid=0; sample.reason=reason; sample.sampled_at=now;
    pending=0; channel=0; window_fault=1; discard_first=0;
}
static void finish_window(uint32_t now) {
    unsigned i,j,trim,kept;
    uint32_t raw_sum=0,vref_sum=0;
    if(!window_fault) {
        if(count<M1_BATTERY_MIN_SAMPLES) invalid("adc_insufficient_samples",now);
        else {
            /* Bounded insertion sort (at most 128 pairs), once per window.
             * Keep each A0 sample paired with its actual reference sample. */
            for(i=1;i<count;++i) {
                const BatteryReading value=readings[i]; j=i;
                while(j && readings[j-1].raw>value.raw) {
                    readings[j]=readings[j-1]; --j;
                }
                readings[j]=value;
            }
            trim=(unsigned)count*M1_BATTERY_TRIM_PERCENT/100u;
            kept=(unsigned)count-2u*trim;
            for(i=trim;i<(unsigned)count-trim;++i) {
                raw_sum+=readings[i].raw; vref_sum+=readings[i].vref;
            }
            sample=m1_battery_convert_mean(&config,(double)raw_sum/kept,
                (double)vref_sum/kept,*VREFINT_CAL_ADDR,now);
        }
    }
    count=0; window_fault=0; window_at=now; next_at=now;
}
void M1_BatteryBoard_Init(void) {
    GPIO_InitTypeDef pin={0}; RCC_PeriphCLKInitTypeDef clock={0};
    ADC_MultiModeTypeDef multimode={0};
    initialized=0; count=0; invalid("adc_init_failed",HAL_GetTick());
    if(!M1_BATTERY_INPUT_CONNECTED) {
        invalid("input_disconnected",HAL_GetTick());
        return;
    }
    clock.PeriphClockSelection=RCC_PERIPHCLK_ADC12;
    clock.Adc12ClockSelection=RCC_ADC12CLKSOURCE_SYSCLK;
    if(HAL_RCCEx_PeriphCLKConfig(&clock)!=HAL_OK) return;
    __HAL_RCC_GPIOA_CLK_ENABLE(); __HAL_RCC_ADC12_CLK_ENABLE();
    pin.Pin=GPIO_PIN_0; pin.Mode=GPIO_MODE_ANALOG; pin.Pull=GPIO_NOPULL;
    HAL_GPIO_Init(GPIOA,&pin);
    adc.Instance=ADC1;
    adc.Init.ClockPrescaler=ADC_CLOCK_SYNC_PCLK_DIV4;
    adc.Init.Resolution=ADC_RESOLUTION_12B;
    adc.Init.DataAlign=ADC_DATAALIGN_RIGHT;
    adc.Init.GainCompensation=0;
    adc.Init.ScanConvMode=ADC_SCAN_DISABLE;
    adc.Init.EOCSelection=ADC_EOC_SINGLE_CONV;
    /* ES0430 2.7.9: idle gaps >1 ms can corrupt the first conversion.
     * Hardware-continuous conversion keeps the retained result consecutive,
     * even when CAN/UART work delays this nonblocking poll. */
    adc.Init.LowPowerAutoWait=DISABLE; adc.Init.ContinuousConvMode=ENABLE;
    adc.Init.NbrOfConversion=1; adc.Init.DiscontinuousConvMode=DISABLE;
    adc.Init.ExternalTrigConv=ADC_SOFTWARE_START;
    adc.Init.ExternalTrigConvEdge=ADC_EXTERNALTRIGCONVEDGE_NONE;
    /* Intermediate continuous results are intentionally overwritten. */
    adc.Init.DMAContinuousRequests=DISABLE; adc.Init.Overrun=ADC_OVR_DATA_OVERWRITTEN;
    adc.Init.OversamplingMode=DISABLE;
    if(HAL_ADC_Init(&adc)!=HAL_OK) return;
    multimode.Mode=ADC_MODE_INDEPENDENT;
    if(HAL_ADCEx_MultiModeConfigChannel(&adc,&multimode)!=HAL_OK ||
        HAL_ADCEx_Calibration_Start(&adc,ADC_SINGLE_ENDED)!=HAL_OK) return;
    LL_ADC_SetCommonPathInternalCh(__LL_ADC_COMMON_INSTANCE(ADC1),LL_ADC_PATH_INTERNAL_VREFINT);
    initialized=1; window_fault=0; window_at=HAL_GetTick(); next_at=window_at+1;
    sample.reason="not_sampled";
}
void M1_BatteryBoard_Poll(void) {
    const uint32_t now=HAL_GetTick();
    if(!initialized) return;
    if(pending) {
        if(__HAL_ADC_GET_FLAG(&adc,ADC_FLAG_EOC)) {
            const uint32_t raw=HAL_ADC_GetValue(&adc);
            if(discard_first) {
                /* Keep ADC running: the next observed result follows another
                 * hardware conversion, with no software idle gap between them. */
                discard_first=0; started_at=now; return;
            }
            if(HAL_ADC_Stop(&adc)!=HAL_OK) { invalid("adc_error",now); return; }
            pending=0;
            /* Reject a retained rail hit BEFORE trimming the sample window. */
            if(!channel) {
                if(raw>=4090) {
                    /* Preserve the triggering A0 count; VREF was not sampled. */
                    sample=m1_battery_convert(&config,(uint16_t)raw,0,*VREFINT_CAL_ADDR,now);
                    invalid("adc_saturated",now); return;
                }
                a0_raw=(uint16_t)raw; channel=1; next_at=now;
            } else {
                const uint32_t calibration=*VREFINT_CAL_ADDR;
                if(!raw || raw>4095 || !calibration || calibration>4095 ||
                    3000u*calibration<1800u*raw || 3000u*calibration>3600u*raw) {
                    sample=m1_battery_convert(&config,a0_raw,(uint16_t)raw,
                        *VREFINT_CAL_ADDR,now);
                    invalid("invalid_reference",now); return;
                }
                readings[count++]=(BatteryReading){a0_raw,(uint16_t)raw};
                channel=0; next_at=pair_at+M1_BATTERY_SAMPLE_INTERVAL_MS;
            }
        } else if(now-started_at>=10) {
            (void)HAL_ADC_Stop(&adc); invalid("adc_timeout",now);
        }
        return;
    }
    /* Close a window after its in-progress pair finishes (10 ms timeout).
     * No busy polling or delay calls can block CAN/watchdog service. */
    if(!channel && now-window_at>=M1_BATTERY_REPORT_MS) { finish_window(now); return; }
    if(window_fault || count>=M1_BATTERY_MAX_SAMPLES || now-next_at>=0x80000000u) return;
    {
        ADC_ChannelConfTypeDef c={0};
        c.Channel=channel?ADC_CHANNEL_VREFINT:ADC_CHANNEL_1;
        c.Rank=ADC_REGULAR_RANK_1; c.SamplingTime=ADC_SAMPLETIME_247CYCLES_5;
        c.SingleDiff=ADC_SINGLE_ENDED; c.OffsetNumber=ADC_OFFSET_NONE;
        if(HAL_ADC_ConfigChannel(&adc,&c)!=HAL_OK || HAL_ADC_Start(&adc)!=HAL_OK) {
            (void)HAL_ADC_Stop(&adc); invalid("adc_error",now); return;
        }
        if(!channel) pair_at=now;
        discard_first=1; pending=1; started_at=now;
    }
}
M1_BatterySample M1_BatteryBoard_Sample(void) { return sample; }
