#include "m1_battery.h"
#include "m1_battery_config.h"
#include <math.h>
#include <stdio.h>

M1_BatterySample m1_battery_convert(const M1_BatteryConfig *c, uint16_t raw,
    uint16_t vref, uint16_t calibration, uint32_t now) {
    return m1_battery_convert_mean(c,(double)raw,(double)vref,calibration,now);
}
M1_BatterySample m1_battery_convert_mean(const M1_BatteryConfig *c, double raw,
    double vref, uint16_t calibration, uint32_t now) {
    M1_BatterySample s={0};
    double ratio, voltage, reference;
    s.sampled_at=now; s.reason="invalid_reference";
    if(isfinite(raw) && raw>=0 && raw<=4095) s.adc_raw=(uint16_t)(raw+0.5);
    if(isfinite(vref) && vref>=0 && vref<=4095) s.vref_raw=(uint16_t)(vref+0.5);
    /* G474 VREFINT calibration is measured at VREF+ = 3000 mV, 12-bit. */
    if(!isfinite(vref) || vref<=0 || vref>4095 || !calibration || calibration>4095) return s;
    reference=3000.0*calibration/vref;
    if(!isfinite(reference) || reference<1800 || reference>3600) return s;
    s.reference_mv=(uint32_t)(reference+0.5);
    s.reason="divider_unconfigured";
    if(!c || !c->verified || !isfinite(c->R1) || !isfinite(c->R2) || c->R1<=0 || c->R2<=0 || !c->full_mv) return s;
    ratio=1.0+c->R1/c->R2;
    s.reason="divider_range";
    /* Software admission only; physical protection must exist before wiring.
     * Reserve 10% of the measured ADC reference at the declared full voltage. */
    if(!isfinite(ratio) || ratio<=1 || (double)c->full_mv/ratio>0.90*reference) return s;
    s.reason="adc_saturated";
    if(!isfinite(raw) || raw<0 || raw>=4090) return s;
    s.reason="no_signal";
    if(!raw) return s;
    voltage=raw*reference*ratio/4095.0;
    s.reason="out_of_range";
    if(!isfinite(voltage) || voltage>UINT32_MAX-0.5) return s;
    s.voltage_mv=(uint32_t)(voltage+0.5); s.valid=1; s.reason="ok";
    return s;
}
void m1_battery_format(const M1_BatterySample *s, const char *prefix, const char *session,
    uint32_t sequence, uint32_t now, char *output, size_t capacity) {
    const int fresh=s->valid && now-s->sampled_at<=M1_BATTERY_SAMPLE_STALE_MS;
    char voltage[16];
    const char *reason=s->valid && !fresh?"adc_stale":s->reason?s->reason:"not_sampled";
    if(fresh) snprintf(voltage,sizeof(voltage),"%lu",(unsigned long)s->voltage_mv);
    else snprintf(voltage,sizeof(voltage),"NA");
    snprintf(output,capacity,"%s BATTERY session=%s seq=%lu valid=%u reason=%s adc=%u vref_mv=%lu voltage_mv=%s",
        prefix,session && session[0]?session:"none",(unsigned long)sequence,fresh?1u:0u,
        reason,s->adc_raw,(unsigned long)s->reference_mv,voltage);
}
