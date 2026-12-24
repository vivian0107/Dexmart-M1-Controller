# Serial ownership during runtime and bench diagnostics

Use one reader for the NUCLEO ST-LINK VCP. Stop ROS before running the Python
bench tool or a passive serial capture. Concurrent readers can consume each
other's ACK, STATE or BATTERY records even when neither sends motion commands.

The bench tool now opens pyserial with `exclusive=True`. On Linux, this
coordinates with the updated codebase M1 transport's advisory flock; a second
cooperating reader is rejected. Windows serial ports already use exclusive
access. Readers that ignore advisory locks still must not run concurrently.

This changes only the host Python tool. It does not change motion-24 firmware
or require another STM32 flash. Close the reader when diagnosis finishes before
starting the normal runtime.
