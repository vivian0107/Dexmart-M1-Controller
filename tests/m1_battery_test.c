#include "m1_battery.h"
#include "m1_battery_config.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

int main(void) {
    /* Synthetic resistor/reference values for arithmetic tests, not hardware defaults. */
    M1_BatteryConfig c={180000,10000,54000,1};
    M1_BatterySample s; char line[220];
    s=m1_battery_convert(&c,3135,1500,1650,100);
    assert(s.valid && s.reference_mv==3300 && s.voltage_mv>47900 && s.voltage_mv<48100);
    m1_battery_format(&s,"M1M1","testlink",1,110,line,sizeof(line));
    assert(strstr(line,"valid=1 reason=ok") && strstr(line,"vref_mv=3300"));
    assert(!strstr(line,"percent"));
    m1_battery_format(&s,"M1M1","testlink",2,100u+M1_BATTERY_SAMPLE_STALE_MS+1u,line,sizeof(line));
    assert(strstr(line,"valid=0 reason=adc_stale") && strstr(line,"voltage_mv=NA"));
    s=m1_battery_convert(&c,3135,0,1650,0); assert(!s.valid && !strcmp(s.reason,"invalid_reference"));
    s=m1_battery_convert(&c,3135,1500,0,0); assert(!s.valid);
    s=m1_battery_convert(&c,4095,1500,1650,0); assert(!s.valid && !strcmp(s.reason,"adc_saturated"));
    s=m1_battery_convert(&c,0,1500,1650,0); assert(!s.valid && !strcmp(s.reason,"no_signal"));
    s=m1_battery_convert(&c,3135,1800,1500,0); /* 2.5 V actual VREF+, not 3.3 V */
    assert(!s.valid && s.reference_mv==2500 && !strcmp(s.reason,"divider_range"));
    c.R1=240000;
    s=m1_battery_convert(&c,3145,1800,1500,0);
    assert(s.valid && s.voltage_mv>47900 && s.voltage_mv<48100);
    c.R1=0; s=m1_battery_convert(&c,3135,1500,1650,0); assert(!s.valid);
    c.R1=NAN; s=m1_battery_convert(&c,3135,1500,1650,0); assert(!s.valid);
    c.R1=180000; c.R2=0; s=m1_battery_convert(&c,3135,1500,1650,0); assert(!s.valid);
    c.R2=10000; c.verified=0; s=m1_battery_convert(&c,3135,1500,1650,0); assert(!s.valid);
    puts("M1 battery: divider, live VREF+, invalid input, uncalibrated and stale samples passed");
    return 0;
}
