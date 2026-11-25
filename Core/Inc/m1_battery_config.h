#ifndef M1_BATTERY_CONFIG_H
#define M1_BATTERY_CONFIG_H

/* Battery+ -- R1 -- A0 (PA0) -- R2 -- Battery-/GND.
 * Ohms, NOT kilo-ohms. Zero means unknown, never a usable divider.
 * Fill measured values and verify against a multimeter before setting VERIFIED.
 * At 54 V, A0 must stay below the actual VREF+ with component/transient margin.
 */
#define R1_OHM 0.0
#define R2_OHM 0.0
#define M1_BATTERY_DIVIDER_VERIFIED 0
#define M1_BATTERY_FULL_MV 54000u

/* A maximum voltage alone does not define state of charge. No V/54 percent. */
#endif
