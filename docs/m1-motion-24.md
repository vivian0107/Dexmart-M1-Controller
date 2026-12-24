# m1-motion-24: confirmed 30:1 external gearbox

The operator confirmed a 30:1 gearbox and 440 mm tyre diameter on 2026-12-23.
Vehicle MOVE conversion now uses 30 motor-shaft revolutions per wheel revolution
on both sides, replacing 10:1. The effective track remains 0.739 m.

At the configured 3000 motor rpm ceiling, wheel speed is 100 rpm and theoretical
straight-line speed is 2.3038346 m/s (8.2938 km/h). Combined translation/steering
still scales all targets together at the configured motor rpm limit.

BOOT and INFO identify `m1-motion-24`; INFO includes `gear_ratio=30`. The updated
codebase checks this field before configuring four-drive operation. Update and
rebuild codebase together with this firmware so received body speed and outgoing
vehicle commands use the same gearbox ratio.

Raw motor-speed scaling remains 500/3 units per motor rpm. Single-motor bench
RPM and encoder motor-angle commands do not acquire an extra gearbox factor.
Battery, diagnostic and STATE schemas, CAN IDs, mounting signs, yaw command
ceiling and stop/watchdog behavior are unchanged.

Build artifacts are `M1CN016RE_Controller_m1-motion-24.hex` and `.elf` in the
project root. They are generated locally and ignored by Git. Stop ROS before
programming, and restart it only after the firmware and host updates are both
complete. Building the image does not flash or move the vehicle.

Validation: incremental STM32CubeIDE Debug build passed without compiler warnings
or errors (text 76028, data 508, BSS 9464 bytes). Both native CANopen/geometry
and motion-controller checks passed. The host's four focused INFO/feedback
checks and both 3000 rpm YAML consistency checks passed offline. No flashing or
physical motor operation was performed.

SHA-256 of the generated HEX:
`b5858918d50fc1487005914ed07b559a3f0eab1e404a997427ea05af123486f8`.

## Deployment on laki3 (2026-12-24)

Programmed from AGX `100.78.219.39` with OpenOCD 0.11.0, selecting replacement
ST-LINK `003D00393335511635383531`. Before programming, ROS was stopped, the
serial port was unused, and all four drives reported disabled/off, zero actual
velocity and zero errors. Debugger-reported target voltage was approximately
3.28 V.

The uploaded HEX matched the SHA-256 above. The previous full 512 KiB Flash was
backed up on AGX at
`/home/laki3/.cache/m1-motion24-20261224-peteqodx/stm32-before-motion24.bin`,
SHA-256 `89b9ed429bcee25568f936261a9d84a47342cf42837013d980a1598f287ccd25`.
Programming completed and OpenOCD reported `Verified OK`, then reset the target.

The first HELLO did not respond. Passive STATE/BATTERY traffic was present;
after newline framing synchronization, HELLO and INFO completed successfully.
Actual INFO reported `firmware=m1-motion-24`, `quad=1`, `streaming_feedback=1`
and `gear_ratio=30`. Passive battery feedback was valid at 53710 mV. The MCU
remained off/unconfigured, ready for the next runtime startup to configure it.
No ARM, MOVE or motor-operation test was sent.

AGX source HEAD was codebase `5f991e8b`, and its installed runtime contained the
30:1 firmware compatibility check. ROS was left stopped. The backup, OpenOCD
logs and `deployment.json` remain in the cache directory above. This establishes
programming, Flash verification and version readback; it does not establish
physical speed, battery calibration or navigation acceptance.
