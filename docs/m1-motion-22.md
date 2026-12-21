# m1-motion-22: align battery ADC settings with 2nd-ugv

The operator identified `D:/code/2nd-ugv` as the working battery reader. The
reference is `Core/Src/main.c` and `Core/Src/stm32g4xx_hal_msp.c` at commit
`6458135`. `D:/stm32/dog` has no enabled ADC battery reader.

M1 now uses the reference's synchronous ADC clock divided by four, explicit
independent mode, zero gain compensation and 247.5-cycle sampling. At M1's
170 MHz HCLK this selects a 42.5 MHz ADC clock. The ADC kernel clock source is
selected before enabling its peripheral clock.

The reference uses single conversions and a fixed 3.3 V reference. M1 retains
nonblocking continuous/discard-first acquisition for the ST ES0430 section
2.7.9 idle-conversion workaround, and paired factory-calibrated VREFINT readings
for voltage conversion. The comparison does not establish which setting caused
the earlier saturation, nor does compilation establish correct physical input.

The confirmed divider remains 100 kOhm / 5 kOhm, the declared battery maximum
58 V, the report period one second and the trim 10% at either end. Failed,
saturated and stale readings remain invalid. The BATTERY protocol and host
readiness policy are unchanged. No percentage estimate, motor command or
readiness exception is introduced.

Validation: STM32CubeIDE 2.2.0 Debug compilation passed with 0 errors and 0
warnings (text 76076, data 508, BSS 9464 bytes). The source diff was reviewed.
Automated tests and motor operation were not run. A later flash must verify INFO
identifies motion-22 and capture
the passive BATTERY records. At the operator's previously measured A0=2.58 V and
VREF+=3.286 V, the nominal expected reading is about 3215 counts / 54.18 V.
Grounded-input isolation is still needed if raw ADC remains 4095. Never report
the saturation resolved without actual readback.

ST errata:
https://www.st.com/resource/en/errata_sheet/es0430-stm32g471xx473xx474xx483xx484xx-device-errata-stmicroelectronics.pdf#page=17
