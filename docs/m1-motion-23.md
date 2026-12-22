# m1-motion-23: retain measured reference on saturated battery input

Motion-22 stopped an acquisition pair as soon as A0 saturated. Its BATTERY
record consequently had no VREFINT measurement (`vref_mv=0`). After the operator
corrected common-ground wiring, the meter reported A0=2.572 V relative to the
same NUCLEO GND and battery terminal voltage=52.4 V, while ADC still reported
4093..4095. A contemporaneous reference reading is needed to isolate this
mismatch; the earlier 3.297 V reference was measured with A0 grounded.

Each pair now samples VREFINT before A0. Both raw values reach the existing
converter before a failed pair is rejected, preserving the measured reference
in an A0 saturation report. Reference failures and rail hits still invalidate
the whole window before trimming. No invalid value is averaged into a valid
report. Timing, nonblocking acquisition, discard-first workaround, divider,
limits, wire schema and host readiness policy are unchanged.

This is an observability correction, not proof that physical saturation has
been resolved. At the nominal 21:1 divider, 2.572 V implies 54.012 V, which also
differs from the operator's 52.4 V terminal reading. Divider accuracy remains
unaccepted pending actual resistor measurements or calibration.

Validation: STM32CubeIDE 2.2.0 Debug compilation passed with 0 errors and 0
warnings (text 76004, data 508, BSS 9464 bytes). The diff was reviewed. Automated
tests and motor operation were not run. Deployment must verify the firmware
version and capture passive
BATTERY records before accepting the input.

## Deployment status (2026-12-21)

The HEX was transferred to AGX and its source commit is `03077b4`. Programming
has NOT occurred. Before an update could proceed, the serial port stopped
returning both streaming records and HELLO/INFO responses. The stable ST-LINK
serial device remains enumerated and has no other owner.

Two read-only SWD attach attempts reported target voltage `1.532934 V` and
`unable to connect to the target`, including a retry at 100 kHz. The earlier
working sessions reported approximately 3.29 V. This is a debugger-reported
target voltage, not a new independent meter measurement of the 3V3 header.
No program/erase/reset command was attempted in this condition. The last
verified running firmware remains motion-22.

The operator asked to stop requesting manual meter measurements. Further
deployment requires restoration of target power/connectivity; neither battery
voltage accuracy nor the reference-first acquisition has been accepted on
hardware. Motor operation was not performed.

## Replacement NUCLEO verified (2026-12-22)

After the operator reported successfully programming another board, AGX
enumerated ST-LINK `003D00393335511635383531` at
`/dev/serial/by-id/usb-STMicroelectronics_STLINK-V3_003D00393335511635383531-if02`
(`ttyACM0`). Codebase commit `73cdadca` updates the full-stack and camera
profiles to this replacement on branch `feature/m1`; their installed YAML
symlinks were also verified.

With no runtime/serial owner, a passive capture reported state=off and a valid
battery record: `adc=3120 vref_mv=3287 voltage_mv=52590 valid=1 reason=ok`.
The rounded raw/reference values imply approximately 2.504 V at A0. Read-only
HELLO/INFO then identified `firmware=m1-motion-23` and quad/streaming support.
The port was closed afterward. No ARM, MOVE or other motor command was sent.

The operator performed the replacement-board programming. This verification
does not assert that the assistant flashed or byte-verified that board, that the
divider is calibrated, or that four-drive motion/full-stack startup has passed.
The original board's OC/low-voltage fault remains a separate hardware issue.
