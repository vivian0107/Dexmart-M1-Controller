# m1-motion-16: independent four-M1 drive diagnostics

Correction (2026-12-15): motion-16 contains a diagnostic operation initializer
bug. The current/alarm monitor interpretations below are not verified on the
vehicle. Use [motion-18](m1-motion-18.md) for the verified object mappings and
the diagnostic reply-routing fix introduced in motion-17.

This version adds read-only display diagnostics for every configured M1. Existing STATE, INFO and battery record schemas remain compatible. The new DRIVE record carries a separate sequence, CAN node and independent validity/age for each measurement.

| Display | CANopen source | Wire type | Conversion |
| --- | --- | --- | --- |
| Motor output current | 3046:0B, Monitor Data11 | unsigned16 | raw / 10 A |
| Driver torque estimate | 6077:00 | signed16 | raw / 10 percent rated |
| Current M1 alarm code | 3046:04, Monitor Data04 | unsigned16 | hexadecimal and decimal; zero means no reported alarm |
| CANopen error register | existing 1001:00 in STATE | unsigned8 | hexadecimal bit field; distinct from the alarm code |

DEXMART CANopen v8 page 63 maps M1 Monitor Data to 3046 and its subindices to Data1..Data32. The operator's A_HMI monitor screen identifies Data11 as output current in 0.1 A and Data04 as the current alarm state. Pages 141, 144 and 173 describe signed 6077 torque and a 0.1 percent rated scale (1000 = 100 percent). Some torque-mode table notes say rated current while the explanatory section says rated torque; the UI labels this as the driver's rated-percent estimate. No physical N m conversion or independent torque calibration is asserted. No unsupported 603F object or historical 1003 entry is substituted for the current M1 alarm.

At most one diagnostic read is appended after a MOVE's core feedback, or after one complete idle core polling cycle. Diagnostic reads time out after 40 ms and back off for 5 seconds on timeout, abort or malformed data. Such a display-read failure clears only that field; motion SDO errors, CAN transport loss, drive errors and emergency stops retain their existing handling. No diagnostic write, fault reset or EEPROM update is issued.

Diagnostic leases expire after 2500 ms, separately from the unchanged 400 ms core feedback lease, 500 ms motion-command watchdog and bounded stop checks. Console reports are kept away from pending diagnostic reads and new SDO timestamps. One wheel's DRIVE record is emitted every 125 ms, so four wheels are reported nominally every 500 ms. Actual measurement cadence depends on bus/command load. UART input, CAN loss, STOP, DISARM and ESTOP remain on their existing paths.

Example record (current 1.2 A, torque -25 percent, no reported alarm):

```text
M1M1 DRIVE session=example1 seq=1 node=1 current_valid=1 current_raw=12 current_age_ms=20 torque_valid=1 torque_raw=-250 torque_age_ms=40 alarm_valid=1 alarm_code=0 alarm_age_ms=60
```

The host subtracts the MCU-reported age rather than renewing an old measurement every time a record is emitted. New sessions, changed node configurations, board reboots and transport loss clear cached evidence. Invalid or expired data is not displayed as zero. Older hosts ignore DRIVE; newer hosts paired with motion-15 show the new fields as unavailable while keeping existing RPM/error-register feedback.

Compilation: STM32CubeIDE 2.2.0 Debug, 0 errors and 0 warnings. Automated tests and physical motor/diagnostic validation were not run, at the operator's request. No flashing or motor operation was performed. Flash the motion-16 HEX, rebuild AGX codebase feature/m1 and rebuild the C2 frontend to enable the complete path. See codebase docs/operations/dexmart_m1_drive_diagnostics.md for commands.
