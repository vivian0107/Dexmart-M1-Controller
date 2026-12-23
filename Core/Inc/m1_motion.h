#ifndef M1_MOTION_H
#define M1_MOTION_H
#include "m1_canopen.h"

/* External gearbox: motor-shaft revolutions per wheel revolution. */
#define M1_VEHICLE_GEAR_RATIO 30u

/* M1M1: opt-in single bench, two-drive CONFIG or four-drive CONFIG4.
 * No defaults authorize movement.
 * CiA402 SDO control avoids reliance on unverified PDO mappings.
 * All calls run on the main loop. Call tick at least every 10 ms.
 */
typedef int (*M1_MotionSend)(void *, const M1_Frame *);
typedef void (*M1_MotionEmit)(void *, const char *);
typedef void (*M1_MotionFlush)(void *);
typedef struct {
    uint8_t nodes[4]; /* left front, right front, left rear, right rear */
    int signs[4];
    uint8_t motor_count;
    uint32_t units_num, units_den, accel, decel, quick_decel;
    uint32_t si_velocity, factor_num, factor_den;
    double limit_rpm;
    int commissioned;
} M1_MotionConfig;
typedef enum { M1_OFF, M1_ARMING, M1_READY, M1_STOPPING, M1_FAULT } M1_MotionState;
typedef struct {
    uint16_t sw;
    uint8_t mode, error, valid;
    int32_t velocity;
    uint32_t at[4]; /* status, mode, error, velocity; independent leases */
    uint16_t alarm_code;
    int16_t current_permille, torque_raw;
    uint32_t rated_current_ma;
    uint8_t diagnostic_valid;
    uint32_t diagnostic_at[4], diagnostic_retry[4]; /* current, torque, alarm, rated current */
} M1_MotionNode;
typedef struct {
    uint16_t index;
    uint8_t node, sub, size, write, check;
    uint32_t value, mask;
} M1_MotionOp;
typedef struct {
    void *user;
    M1_MotionSend send;
    M1_MotionEmit emit;
    M1_MotionFlush flush;
    M1_MotionConfig config;
    M1_MotionNode nodes[4];
    M1_MotionState state;
    M1_MotionOp ops[128], current;
    unsigned count, cursor, poll_cursor, diagnostic_cursor, diagnostic_core_cursor, diagnostic_report_slot;
    uint32_t now, sent_at, quiet_until, operation_at, command_at, report_at, sequence;
    uint32_t request_sequence, operation_sequence, diagnostic_sequence, diagnostic_report_at;
    uint8_t configured, pending, pending_operation, operation, moving, stopping_disable, link_ok;
    uint8_t bench, inspecting, bench_run;
    uint8_t stop_refresh_remaining;
    uint32_t bench_started_at;
    char session[25], verb[16], reason[40], line[256];
    uint16_t line_size;
    uint8_t discard;
} M1_Motion;
void m1_motion_init(M1_Motion *, M1_MotionSend, M1_MotionEmit, M1_MotionFlush, void *);
void m1_motion_tick(M1_Motion *, uint32_t);
void m1_motion_receive(M1_Motion *, const M1_Frame *, uint32_t);
void m1_motion_input(M1_Motion *, uint8_t);
void m1_motion_transport(M1_Motion *, int);
void m1_motion_input_lost(M1_Motion *);
int m1_motion_frame_allowed(const M1_Frame *);
#endif
