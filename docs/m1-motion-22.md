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

## Actual AGX readback (2026-12-21)

After the operator stopped ROS launch, the updater found no runtime or serial
owner, held the serial port exclusively, and confirmed fresh four-drive feedback:
all healthy, disabled, stationary, with zero errors. The single expected ST-LINK
`0038001A3235511837333439` was selected. OpenOCD program/verify/reset succeeded;
BOOT and read-only INFO both identified `m1-motion-22`.

HEX SHA-256:
`c16745f7196e274f10c7da90d60a1e116418d084946e4642aa1265e73e3303bc`.
AGX log: `~/m1_motion22_flash_20261221.log`.

Repeated passive records remain `valid=0 reason=adc_saturated adc=4095
vref_mv=0 voltage_mv=NA`. Matching the reference settings did NOT resolve the
observed saturation. No motor operation was performed. A0-to-board-GND isolation
is pending. Zero reference in this record means the A0 fault stopped acquisition
before VREFINT was sampled; it does not measure VREF+ as zero.

## Ground and external-signal isolation (2026-12-21)

The operator clarified that the first purported grounded measurement actually
had no wire connected. That 4095 result must not be classified as a grounded
ADC failure. After the operator explicitly connected A0 to the same board GND,
a fresh five-second capture at 16:51:55 produced five records with `adc=0
vref_mv=3297 valid=0 reason=no_signal`. Zero input is intentionally not admitted
as a usable battery voltage; the ADC responded correctly at ground.

After the operator reconnected the divider, a fresh five-second capture at
16:56:28 produced `adc=4090`, `4094`, then `4095`, all invalid/saturated. The
external signal is not yet accepted. A new meter measurement of the disconnected
divider output relative to the same board GND is pending. No additional firmware
change or motor command was made for these captures.
