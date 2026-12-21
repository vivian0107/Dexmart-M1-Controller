# m1-motion-19: enable connected A0 battery sampling

The operator now requests the connected battery on NUCLEO-G474RE A0. Set M1_BATTERY_INPUT_CONNECTED=1 and retain R1=100000 ohm, R2=5000 ohm and the 54 V declared maximum. A0 is the divider midpoint on PA0; battery-/NUCLEO signal GND must be common. The battery supply is not connected directly to A0.

Motion-17/18 had disabled ADC acquisition because the operator previously confirmed that A0 was unwired. The old approximately 63 V conversion came from a floating ADC, not a validated battery measurement. Enabling sampling now follows the new hardware request; it does not establish measurement accuracy or automatic wire detection.

The existing paired A0/VREFINT sampling, 10 ms sample spacing, one-second trimmed-mean window, measured reference compensation and independent invalid/stale handling are retained. BATTERY records are emitted at 1 Hz with millivolts and validity/reason. No SOC percentage, calibration multiplier or replacement/clamped voltage is introduced. Diagnostics and motor control remain based on motion-18, including its documented CANopen object corrections. Only the firmware identifier and connected-input configuration change.

Example of the record shape after a valid conversion (the number is illustrative, not a measured battery value):

```text
M1M1 BATTERY session=example1 seq=1 valid=1 reason=ok adc=2800 vref_mv=3292 voltage_mv=47271
```

Rebuild and flash the motion-19 HEX to enable acquisition. The AGX codebase already accepts the BATTERY protocol. The normal M1 full profile now requires fresh voltage evidence for readiness and stops on missing/stale evidence during operation; its demo flag is removed. SOC/low-battery percentage remains unknown, so these changes do not add a low-voltage cutoff threshold.

The supplied AGX log failed earlier at opening the configured ST-LINK VCP path. Its device listing contained only SimTech modem ttyUSB ports and no NUCLEO ttyACM/by-id entry. Reconnect the NUCLEO ST-LINK USB to AGX and confirm the actual by-id path before launching or flashing. Do not substitute a modem port for the M1 bridge.

Validation is firmware compilation and source review. Automated tests, physical measurement, flashing and motor operation were not performed for this update.
