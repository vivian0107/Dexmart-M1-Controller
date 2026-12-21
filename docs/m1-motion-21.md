# m1-motion-21: apply the ADC idle-conversion workaround

ST ES0430 Rev 10, section 2.7.9, documents an incorrect first ADC conversion
when more than 1 ms has elapsed since calibration or the previous conversion:
https://www.st.com/resource/en/errata_sheet/es0430-stm32g471xx473xx474xx483xx484xx-device-errata-stmicroelectronics.pdf#page=17

The previous 10 ms distributed sampling was exposed to that condition. Each
channel now runs temporarily in hardware-continuous mode. Polling discards the
first observed conversion, then retains a later conversion before stopping the
ADC and moving to the other channel. Overwrite mode permits intermediate results
to be replaced while CAN/UART work runs; no busy loop, ADC interrupt or new delay
is introduced. Hardware conversion continues between the discarded and retained
results, so a delayed poll cannot create a >1 ms conversion gap within the pair.

The retained A0 and VREFINT values still use the existing paired window, trimmed
mean, reference validation and saturation/freshness checks. A retained rail hit
still invalidates the entire window before trimming. Its actual A0 count is now
preserved in an invalid BATTERY record instead of the earlier default zero. No
reference voltage is fabricated if acquisition stops before reading VREFINT.

The declared battery maximum remains 58 V, R1=100 kOhm and R2=5 kOhm. Host BATTERY
schema, motor control, CAN configuration and safety policies are unchanged.
The operator measured A0=2.58 V and VREFP=3.286 V; these imply approximately 3215
ADC counts and 54.18 V at the divider's nominal ratio. They do not rule out fast
transients. Before this update, a passive AGX capture still reported saturation
and INFO identified motion-19. The erratum matches the old sampling design;
physical confirmation of the workaround remains necessary.

Validation: compile Debug and inspect the source diff. Automated tests and motor
operation are not run. Flashing/readback status is recorded separately in the
release manifest; this note does not assert a physical result.
