#ifndef M1_BATTERY_H
#define M1_BATTERY_H
#include <stddef.h>
#include <stdint.h>

typedef struct {
    double R1, R2;
    uint32_t full_mv;
    int verified;
} M1_BatteryConfig;
typedef struct {
    uint16_t adc_raw, vref_raw;
    uint32_t reference_mv, voltage_mv, sampled_at;
    uint8_t valid;
    const char *reason;
} M1_BatterySample;
M1_BatterySample m1_battery_convert(const M1_BatteryConfig *, uint16_t adc_raw,
    uint16_t vref_raw, uint16_t factory_vref_raw, uint32_t now);
/* Keep fractional ADC counts through divider/reference compensation. */
M1_BatterySample m1_battery_convert_mean(const M1_BatteryConfig *, double adc_mean,
    double vref_mean, uint16_t factory_vref_raw, uint32_t now);
void m1_battery_format(const M1_BatterySample *, const char *prefix, const char *session,
    uint32_t sequence, uint32_t now, char *output, size_t capacity);
#endif
