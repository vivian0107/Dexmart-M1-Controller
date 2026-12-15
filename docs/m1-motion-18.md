# m1-motion-18: diagnostics from documented CANopen objects

Source: operator-supplied DEXMART CANopen manual v8, 2026-01-15, 173 pages.
SHA256: 359fdc39a5f160879a39346d881dc7f55649180104e1b63a4efbd7269ac6c018.
Pages 44-45 and 63 identify the monitor object and PDO mappings; pages 141,
144 and 173 document the standard current and torque objects and units.

| Display | Source | Interpretation |
| --- | --- | --- |
| Motor current magnitude | 6078:00 and 6075:00 | abs(signed16 per mille) * unsigned32 rated current in mA / 1000000 A |
| Torque percent rated | 6077:00 | signed16, raw / 10 percent rated |
| Current M1 alarm code | 3046:02 | actual drives reply with a 16-bit SDO monitor value |
| CANopen error register | existing 1001:00 | existing core feedback, separate from the detailed M1 alarm |

The manual identifies 3046:0A as Shunt I, but the inspected table does not
establish its conversion to amperes. Do not use 3046:0B as motor current or
3046:04 as an alarm code. The standard 6078/6075 combination avoids assuming
a shunt-monitor scale or a fixed motor current rating.

The existing M1M1 DRIVE wire schema is preserved. current_raw is the unsigned
current magnitude rounded to 0.1 A; the host already divides it by 10. Current
direction is not represented in this display. Both current and rated-current
samples must be valid and no older than 2500 ms. The reported current age is
the older dependency's age. Missing, zero, failed or stale rated current, and
values outside the unsigned16 wire range, produce current_valid=0. No nominal
23 A default is introduced. All four optional objects use bounded diagnostic
reads and independent failure/backoff; core motion feedback is unchanged.

Read-only checks on 2026-12-15, with launch stopped and the board reporting
disabled/zero speed, succeeded for CAN nodes 1-4. Every 6075 reply was 23000 mA;
6078 replies were 0 or -2 per mille; 3046:02 replies were zero. For comparison,
6079:00 returned DC-link voltages 47800, 47770, 47550 and 47950 mV. These are
driver bus voltages, not measurements from the unconnected battery A0 input.
The operator's battery-terminal meter reading was 47.7 V. No motor enable,
target, fault reset or EEPROM write was issued by these checks.

The disconnected-A0 handling from motion-17 remains: input_connected=0,
valid=0, reason=input_disconnected, voltage_mv=NA. It must not publish the
previous floating-ADC result as a measured battery voltage.

Validation includes the native C motion suite with four independent nodes,
current conversion/rounding, signed input magnitude, zero current, expired or
zero rated current, overflow rejection and unaffected core feedback. Debug
ELF/HEX compile in the existing CubeIDE project. The host protocol regression
uses this C simulator through a pseudo-terminal and checks all four diagnostics
in the actual C2 payload without ARM. No updated firmware has been flashed by
the agent; physical accuracy while driving remains unverified.

In CubeIDE select Debug and M1CAN Bench Debug, then download
Debug/M1CN016RE_Controller.elf. The resulting firmware must identify itself as
m1-motion-18. Existing deployed M1 host/C2 software understands this wire schema.
