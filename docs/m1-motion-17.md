# m1-motion-17: correct diagnostic reply routing

Superseded by [motion-18](m1-motion-18.md), which uses the subsequently supplied
manual and successful read-only object checks to enable documented diagnostics.

The motion-16 diagnostic operation initializer placed CHECK_DIAGNOSTIC in the
mask member instead of the check member. Normal SDO replies were therefore not
stored as diagnostic samples. Use designated members to route replies through
the existing independent 40 ms timeout, field validity and retry handling.

On 2026-12-15 the vehicle was queried with launch stopped and all four wheels
disabled with zero reported speed. Firmware INFO confirmed motion-16. Explicit
read-only SDO queries succeeded for every node: 6077:00 returned zero or signed
-3, and 3046:04 returned zero. This establishes communication with the objects;
it does not establish physical torque calibration or alarm-code semantics.

3046:0B returned 4600 on every disabled drive. Its interpretation as output
current at 0.1 A/count is unverified on this vehicle. Motion-17 continues to
record that raw response but reports current_valid=0 until the monitor object
and unit are confirmed. It must not display this as a measured 460 A. A zero
3046:04 response similarly does not establish that object's alarm semantics;
alarm_valid remains zero until its mapping is documented. The separate
CANopen 1001 error register remains available. Signed 6077 torque has its own
validity and can populate after updating firmware.

Battery capture: adc about 3750, VREF+ about 3292 mV, voltage about 63306 mV.
The firmware uses ADC/4095 * VREF+ * (1 + 100000/5000); C2 divides mV by 1000.
The operator measured 47.7 V with a meter. With the configured divider, that
would require about 2.271 V at A0 and ADC about 2825. A0-to-ground measurement
was subsequently clarified: the operator confirmed A0 is NOT connected. The
ADC was therefore floating, not sampling the battery divider. The board now
uses M1_BATTERY_INPUT_CONNECTED=0 and reports valid=0,
reason=input_disconnected, voltage_mv=NA without starting ADC acquisition.
Connecting and verifying the physical divider is required before enabling
this flag. The configured resistor values alone do not establish a connected
measurement. No calibration multiplier, voltage clamp, battery
percentage or replacement reading has been introduced. The reported 63 V is
not a validated measurement of the battery.

Validation: a simulated four-node regression reproduces missing diagnostic
samples with the old initializer, and passes with the fix. It verifies signed
torque, raw monitor samples, withheld unverified current/alarm, diagnostic timeout expiry
and continued core feedback without motor enable or write operations. The
existing stop-failure assertion now expects the implementation's specific
standstill_unconfirmed reason while still requiring Fault and no successful
recovery. Firmware has not been flashed by the agent.
