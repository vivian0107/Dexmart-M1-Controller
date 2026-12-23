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
