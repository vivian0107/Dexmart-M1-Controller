# m1-motion-14 stop feedback update

The 2026-12-01 four-drive C2 log showed a 300 ms host input watchdog stop,
followed by stale feedback on all four drives and a failed standstill check.
The host also repeatedly requested STOP for a continuous neutral joystick
stream. The host-side neutral-stream and concurrent-STOP fixes are on the
codebase `feature/m1` branch; this firmware supplies the matching MCU fix.

When a stop transition has not completed, refresh each configured drive's real
0x6041, 0x6061, 0x1001 and 0x606C values before retrying the transition check.
This prevents waiting for one drive from starving the others' feedback.
Background refresh replies do not advance the queued stop operation.

If the final sample still contains a nonzero actual velocity, read all feedback
again within the original 3000 ms operation deadline. There is no nonzero-speed
tolerance: the captured left-front raw value 166 (about 0.996 motor rpm) must
return to zero. Persistent motion fails with `standstill_unconfirmed`.
Missing/malformed/aborted SDO replies still fail. The SDO timeout remains 100 ms,
feedback freshness remains 400 ms and nonzero-command expiry remains 500 ms.
ESTOP and a new disable request still preempt the current operation.

BOOT and INFO identify `m1-motion-14` and `stop_feedback_refresh=1`, in addition
to the existing four-drive, streaming and 33 km/h capabilities. The matching
host refuses the formal manual-test profile without this capability. Single
motor Python bench commands remain compatible.

Built with STM32CubeIDE 2.2.0, Debug, for NUCLEO-G474RE: 0 errors, 0 warnings.
No automated or physical tests were run, per operator request. Compilation
does not establish physical stopping performance. Update the host and flash
the matching HEX with runtime stopped and motor power/STO removed; keep USB
power for programming. No flashing or motor operation was performed here.
