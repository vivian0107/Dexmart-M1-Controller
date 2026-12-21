#ifndef M1_BATTERY_CONFIG_H
#define M1_BATTERY_CONFIG_H

/* Battery+ -- R1 -- A0 (PA0) -- R2 -- Battery-/GND.
 * Ohms, NOT kilo-ohms. Defaults match 2nd-ugv's 100k/5k divider (ratio 21).
 * VERIFIED means the actual M1 divider wiring/values have been confirmed.
 * A multimeter comparison is still needed to assess physical accuracy.
 * At 58 V, A0 must stay below the actual VREF+ with component/transient margin.
 */
#define R1_OHM 100000.0
#define R2_OHM 5000.0
#define M1_BATTERY_DIVIDER_VERIFIED 1 /* Operator confirmed the 100k/5k divider. */
#define M1_BATTERY_INPUT_CONNECTED 1 /* Enable the operator-requested A0 battery input (2026-12-21). */
#define M1_BATTERY_FULL_MV 58000u

/* 2nd-ugv's distributed sampling and trimmed mean. */
#define M1_BATTERY_REPORT_MS 1000u
#define M1_BATTERY_SAMPLE_INTERVAL_MS 10u
#define M1_BATTERY_MAX_SAMPLES 128u
#define M1_BATTERY_MIN_SAMPLES 20u
#define M1_BATTERY_TRIM_PERCENT 10u
/* Allow reporting a completed 1 s window between subsequent conversions. */
#define M1_BATTERY_SAMPLE_STALE_MS 1500u

#if M1_BATTERY_MIN_SAMPLES == 0 || M1_BATTERY_MAX_SAMPLES < M1_BATTERY_MIN_SAMPLES || M1_BATTERY_TRIM_PERCENT >= 50
#error "Invalid battery sampling window or trim configuration"
#endif

/* A maximum voltage alone does not define state of charge. No voltage/max-voltage percentage. */
#endif
