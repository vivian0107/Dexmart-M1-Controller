# m1-motion-20: battery range declaration up to 58 V

The operator updated the battery maximum from 54 V to 58 V on 2026-12-21.
M1_BATTERY_FULL_MV is now 58000. The confirmed R1=100 kOhm / R2=5 kOhm divider
and enabled A0 acquisition remain unchanged. At 58 V the divider midpoint is
58/21 = 2.7619 V. The existing 10 percent ADC headroom check therefore requires
a measured VREF+ of at least approximately 3.069 V.

This parameter describes the declared battery range used to validate divider
headroom. It is not a charge-controller setting, an overvoltage cutoff, a clamp
on reported voltage, or an SOC percentage calculation. The measured-reference
conversion, saturation rejection, invalid/stale handling and four-drive control
are unchanged. Raising the declared maximum cannot resolve an ADC saturation
caused by an insufficient reference voltage or another input/acquisition issue.

During earlier passive AGX inspection, the battery record reported adc_saturated.
The operator subsequently measured A0-to-GND at 2.58 V. That is below a 3.3 V
reference but above a 2.5 V reference; the actual VREFP measurement and capacitor
placement/value are still pending. No reference jumper is changed by firmware.

Build Debug and flash the motion-20 HEX to use the new 58 V declaration.
Validation for this update is firmware compilation and source review only;
automated tests, flashing and motor operation were not performed.
