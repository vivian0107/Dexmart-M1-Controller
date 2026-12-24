#!/usr/bin/env python3
"""Windows/AGX USB bench test for ONE M1: node 1, CAN 1 Mbit/s by default.

Default: reads only. --enable tests zero-speed enable/disable. --run additionally
requires an explicitly confirmed raw-units-per-motor-rpm ratio. No EEPROM writes.
--units additionally inventories Factor Group objects, without enabling the drive.
"""
import argparse
from fractions import Fraction
import json
import math
import time
import uuid


def unit_ratio(text):
    try:
        value = Fraction(text)
    except (ValueError, ZeroDivisionError) as error:
        raise argparse.ArgumentTypeError("expected a positive N or N/D ratio") from error
    if value <= 0 or max(value.numerator, value.denominator) > 0xFFFFFFFF:
        raise argparse.ArgumentTypeError("ratio must be positive and fit 32-bit numerator/denominator")
    return value


def fields(line):
    result = {}
    for item in line.split()[2:]:
        key, sep, value = item.partition("=")
        if not sep or not key or not value or key in result:
            return {}
        result[key] = value
    return result


def read_object(text):
    try:
        index, sub, size = (int(part, 0) for part in text.split(":"))
    except ValueError as error:
        raise argparse.ArgumentTypeError("expected INDEX:SUB:SIZE, e.g. 0x1401:1:4") from error
    if not 1 <= index <= 0xFFFF or not 0 <= sub <= 255 or size not in (1, 2, 4):
        raise argparse.ArgumentTypeError("index 1..0xFFFF, sub 0..255, size 1/2/4 only")
    return index, sub, size


class BenchLink:
    def __init__(self, port, raw=False):
        self.port = port
        self.raw = raw
        self.session = uuid.uuid4().hex[:16]
        self.sequence = 0
        self.buffer = bytearray()
        self.readbacks = {}
        self.read_errors = {}
        self.state = None
        self.state_sequence = 0
        self.state_at = 0

    def read_line(self):
        end = self.buffer.find(b"\n")
        if end < 0:
            data = self.port.read(256)
            self.buffer.extend(data)
            if len(self.buffer) > 2048:
                self.buffer.clear()
                raise RuntimeError("serial framing overflow")
            end = self.buffer.find(b"\n")
        if end < 0:
            return None
        line = bytes(self.buffer[:end]).decode("ascii", errors="replace").strip()
        del self.buffer[:end + 1]
        if self.raw:
            print(line, flush=True)
        f = fields(line)
        if line.startswith("M1M1 STATE ") and f.get("session") == self.session:
            try:
                seq = int(f["seq"])
                if seq > self.state_sequence:
                    self.state, self.state_sequence, self.state_at = f, seq, time.monotonic()
            except (ValueError, KeyError):
                pass
        return line

    def request(self, command, timeout=3.5):
        self.sequence += 1
        seq, verb = self.sequence, command.split()[0]
        if verb in {"INSPECT", "UNITS", "LIMITS", "READ"}:
            self.readbacks.clear()
            self.read_errors.clear()
        self.port.write(f"M1M1 {self.session} {seq} {command}\n".encode("ascii"))
        deadline = time.monotonic() + timeout
        accepted = False
        while time.monotonic() < deadline:
            line = self.read_line()
            if line is None:
                continue
            if line.startswith("M1M1 BOOT "):
                raise RuntimeError("STM32 rebooted during test; no automatic restart")
            f = fields(line)
            if f.get("session") != self.session or f.get("seq") != str(seq):
                continue
            if line.startswith("M1M1 READ ") and verb in {"INSPECT", "UNITS", "LIMITS", "READ", "RPM"}:
                index, sub, size, value = (int(f[k]) for k in ("index", "sub", "size", "value"))
                self.readbacks[(index, sub)] = (value, size)
            if line.startswith("M1M1 READ_ERROR ") and verb in {"UNITS", "LIMITS", "READ"}:
                self.read_errors[(int(f["index"]), int(f["sub"]))] = int(f["abort"])
            if not line.startswith("M1M1 ACK ") or set(f) != {"session", "seq", "cmd", "status", "reason"} or f["cmd"] != verb:
                continue
            status, reason = f["status"], f["reason"]
            if status == "accepted" and reason == "pending" and not accepted:
                accepted = True  # Never extend the deadline on duplicate ACKs.
            elif status in {"failed", "rejected"}:
                raise RuntimeError(f"{verb}: {status}/{reason}")
            elif status == "complete":
                expected = {"HELLO": "session_open", "INSPECT": "inspected", "UNITS": "inspected", "LIMITS": "inspected", "READ": "inspected", "BENCH_CONFIG": "bench_configured", "BENCH_LIMIT": "bench_limit_set",
                            "ARM": "ready", "RPM": "targets_written", "DISARM": "standstill_feedback"}
                if reason != expected.get(verb) or (verb in {"INSPECT", "UNITS", "LIMITS", "READ", "ARM", "RPM", "DISARM"} and not accepted):
                    continue
                return
        raise RuntimeError(f"{verb}: acknowledgement timeout")

    def emergency(self):
        self.sequence += 1
        try:
            self.port.write(f"M1M1 {self.session} {self.sequence} ESTOP\n".encode("ascii"))
        except Exception:
            pass  # Independent MCU command watchdog still expires nonzero motion.

    def wait_state(self, state, before, timeout=1):
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            if self.state_sequence > before and self.state and self.state.get("state") == state:
                f = self.state
                if f.get("lf") == "1" and int(f["lv"]) == 0:
                    return
            self.read_line()
        raise RuntimeError(f"no fresh {state}/zero-speed drive feedback")


def inspect_profile(readbacks):
    expected = {(0x303D, 11): 2, (0x1001, 0): 1, (0x6041, 0): 2, (0x6061, 0): 1,
                (0x606C, 0): 4, (0x60A9, 0): 4, (0x6096, 1): 4, (0x6096, 2): 4,
                (0x6083, 0): 4, (0x6084, 0): 4, (0x6085, 0): 4}
    for key, size in expected.items():
        if key not in readbacks or readbacks[key][1] != size:
            raise RuntimeError(f"missing/invalid readback: {key[0]:04X}:{key[1]}")
    get = lambda index, sub=0: readbacks[(index, sub)][0]
    return dict(control_mode=get(0x303D, 11), error=get(0x1001), statusword=get(0x6041),
                mode_display=get(0x6061), velocity_raw=get(0x606C), si_velocity=get(0x60A9),
                factor_num=get(0x6096, 1), factor_den=get(0x6096, 2),
                accel=get(0x6083), decel=get(0x6084), quick=get(0x6085))


def unit_inventory(readbacks, read_errors):
    expected = {(0x60A8, 0)} | {(index, sub) for index in range(0x608F, 0x6093) for sub in (1, 2)}
    if set(readbacks) & set(read_errors) or set(readbacks) | set(read_errors) != expected:
        raise RuntimeError("incomplete or inconsistent unit inventory")
    result = {}
    for index, sub in sorted(expected):
        key = f"{index:04X}:{sub}"
        if (index, sub) in read_errors:
            result[key] = dict(abort=f"0x{read_errors[(index, sub)]:08X}")
        else:
            value, size = readbacks[(index, sub)]
            if size != 4:
                raise RuntimeError(f"invalid unit readback size: {key}")
            result[key] = dict(value=value)
    return result


def signed32(value):
    return value if value < 0x80000000 else value - 0x100000000


def limit_inventory(readbacks, read_errors):
    expected = {(0x6040, 0): ("controlword", 2), (0x607F, 0): ("max_profile_velocity", 4),
                (0x6080, 0): ("max_motor_speed", 4), (0x6081, 0): ("profile_velocity", 4),
                (0x605A, 0): ("quick_stop_option", 2), (0x605D, 0): ("halt_option", 2),
                (0x6086, 0): ("motion_profile_type", 2), (0x303E, 1): ("ram_speed_upper", 2),
                (0x303E, 2): ("ram_speed_lower", 2), (0x303D, 14): ("ram_below_min_behavior", 2),
                (0x3045, 17): ("ram_watch_data_selection", 2), (0x1017, 0): ("producer_heartbeat_ms", 2)}
    if set(readbacks) & set(read_errors) or (set(readbacks) | set(read_errors)) != set(expected):
        raise RuntimeError("incomplete or inconsistent limit inventory")
    result = {}
    for key, (name, size) in expected.items():
        if key in read_errors:
            result[name] = dict(abort=f"0x{read_errors[key]:08X}")
        else:
            value, actual_size = readbacks[key]
            if actual_size != size:
                raise RuntimeError(f"invalid limit readback size: {key[0]:04X}:{key[1]}")
            result[name] = value
    return result


def run_feedback(readbacks, expected):
    values = {}
    for index, name in ((0x60FF, "target_raw"), (0x606B, "demand_raw"), (0x606C, "actual_raw")):
        value, size = readbacks.get((index, 0), (None, None))
        if size != 4:
            raise RuntimeError(f"missing run readback: {index:04X}:0; rebuild/flash m1-motion-4 or newer")
        values[name] = signed32(value)
    if values["target_raw"] != expected:
        raise RuntimeError("target readback differs from the requested raw value")
    return values


def format_run_feedback(feedback, scale):
    actual_rpm = feedback["actual_raw"] * scale.denominator / scale.numerator
    return f"RUN actual_rpm={actual_rpm:.3f} " + " ".join(f"{k}={v}" for k, v in feedback.items())


def read_u32(link, node, index, sub=0):
    link.request(f"READ {node} {index} {sub} 4")
    key = (index, sub)
    if key in link.read_errors:
        raise RuntimeError(f"read {index:04X}:{sub} aborted: 0x{link.read_errors[key]:08X}")
    value, size = link.readbacks.get(key, (None, None))
    if size != 4:
        raise RuntimeError(f"missing readback: {index:04X}:{sub}")
    return value


def position_scale(link, node):
    gear_num, gear_den, feed_num, feed_den = (
        read_u32(link, node, index, sub)
        for index, sub in ((0x6091, 1), (0x6091, 2), (0x6092, 1), (0x6092, 2)))
    if min(gear_num, gear_den, feed_num, feed_den) <= 0:
        raise RuntimeError("position scale requires nonzero 6091/6092 numerator and denominator")
    return Fraction(feed_num * gear_den, feed_den * gear_num)


def position_angle(start, end, units_per_motor_rev):
    # Modular subtraction handles a 32-bit position counter crossing its sign
    # boundary; the short bench run must stay within half the counter range.
    delta = signed32((end - start) & 0xFFFFFFFF)
    if abs(delta) == 0x80000000:
        raise RuntimeError("ambiguous half-range position change")
    return delta, float(Fraction(delta * 360) / units_per_motor_rev)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", required=True, help="ST-LINK VCP, for example COM7")
    parser.add_argument("--node", type=int, default=1)
    action = parser.add_mutually_exclusive_group()
    action.add_argument("--units", action="store_true", help="read Factor Group objects; no enable or motion")
    action.add_argument("--limits", action="store_true", help="read speed limits and control settings; no enable or motion")
    action.add_argument("--read-object", action="append", type=read_object, help="read INDEX:SUB:SIZE while disabled; repeatable; no writes")
    action.add_argument("--enable", action="store_true", help="zero-speed enable/disable; motor may develop holding torque")
    action.add_argument("--run", action="store_true", help="short low-speed run, followed by confirmed disable")
    parser.add_argument("--confirmed-units-per-rpm", type=unit_ratio, help="verified raw units per MOTOR rpm, N or N/D; no default")
    parser.add_argument("--rpm", type=float, default=10)
    parser.add_argument("--bench-max-rpm", type=float, default=10,
                        help="explicit single-motor test ceiling, 10..4000 motor rpm; above 100 requires m1-motion-10 firmware")
    parser.add_argument("--seconds", type=float, default=1)
    parser.add_argument("--measure-angle", action="store_true", help="with --run: read 6064 before/after and report motor angle from 6091/6092")
    parser.add_argument("--raw", action="store_true", help="print STM32 protocol lines")
    args = parser.parse_args()
    if args.measure_angle and not args.run:
        parser.error("--measure-angle requires --run")
    if not 1 <= args.node <= 127:
        parser.error("node must be 1..127")
    if not math.isfinite(args.bench_max_rpm) or not 10 <= args.bench_max_rpm <= 4000:
        parser.error("--bench-max-rpm must be within 10..4000 motor rpm")
    if args.bench_max_rpm != 10 and not args.run:
        parser.error("--bench-max-rpm above 10 requires --run")
    if not math.isfinite(args.rpm) or not 0 < abs(args.rpm) <= args.bench_max_rpm or not math.isfinite(args.seconds) or not 0 < args.seconds <= 1.5:
        parser.error("bench limit: nonzero rpm within +/-bench-max-rpm (default 10) and duration within (0,1.5] seconds")
    scale = args.confirmed_units_per_rpm
    if args.run and (scale is None or scale <= 0 or max(scale.numerator, scale.denominator) > 0xFFFFFFFF):
        parser.error("--run requires --confirmed-units-per-rpm N/D from actual drive settings/measurement")
    try:
        import serial
    except ImportError:
        parser.error("Install pyserial: python -m pip install pyserial")
    try:
        serial_port = serial.Serial(args.port, 115200, timeout=0.02, write_timeout=0.2, exclusive=True)
    except serial.SerialException as error:
        print(f"FAIL: cannot open {args.port}: {error}. Close ROS or other diagnostic readers first.")
        return 1
    with serial_port as port:
        time.sleep(0.3)
        port.reset_input_buffer()
        link = BenchLink(port, args.raw)
        touched = False
        try:
            link.request("HELLO")
            link.request(f"INSPECT {args.node}")
            p = inspect_profile(link.readbacks)
            print(json.dumps(dict(node=args.node, can_bps=1000000, **p), indent=2))
            print("PASS: STM32 read numeric CANopen objects from the selected M1.")
            if args.read_object:
                for index, sub, size in args.read_object:
                    link.request(f"READ {args.node} {index} {sub} {size}")
                    key = (index, sub)
                    if key in link.read_errors:
                        result = dict(abort=f"0x{link.read_errors[key]:08X}")
                    elif link.readbacks.get(key, (None, None))[1] == size:
                        result = dict(value=link.readbacks[key][0])
                    else:
                        raise RuntimeError(f"missing readback for {index:04X}:{sub}")
                    print(json.dumps(dict(object=f"{index:04X}:{sub}", **result)))
                print("Read-only object query complete.")
                return 0
            if args.units:
                link.request(f"UNITS {args.node}")
                print(json.dumps(dict(unit_objects=unit_inventory(link.readbacks, link.read_errors)), indent=2))
                print("Read-only unit inventory complete; raw units per motor rpm still require verification.")
                return 0
            if args.limits:
                link.request(f"LIMITS {args.node}")
                print(json.dumps(dict(limit_objects=limit_inventory(link.readbacks, link.read_errors)), indent=2))
                print("Read-only speed limit inventory complete.")
                return 0
            if not (args.enable or args.run):
                return 0
            if p["control_mode"] != 5 or p["error"] or (p["statusword"] & 0x6F) != 0x40 or p["velocity_raw"]:
                raise RuntimeError("drive must be Control Mode 5, fault-free, disabled and stationary before enable")
            if any(p[k] <= 0 for k in ("accel", "decel", "quick", "si_velocity", "factor_num", "factor_den")):
                raise RuntimeError("drive profile/unit settings are incomplete; check vendor setup")
            if args.measure_angle:
                units_per_rev = position_scale(link, args.node)
                if units_per_rev >= 0x80000000:
                    raise RuntimeError("position scale too large for unambiguous short-run angle measurement")
                position_start = read_u32(link, args.node, 0x6064)
                print(f"ANGLE_SCALE position_units_per_motor_rev={units_per_rev} source=6091,6092")
            num, den = (scale.numerator, scale.denominator) if args.run else (0, 0)
            link.request(f"BENCH_CONFIG {args.node} {num} {den} {p['accel']} {p['decel']} {p['quick']} {p['si_velocity']} {p['factor_num']} {p['factor_den']} {int(args.run)}")
            touched = True
            if args.bench_max_rpm > 10:
                # Old firmware rejects this command before ARM; do not silently
                # bypass its 10 rpm limit or fall back to production CONFIG.
                link.request(f"BENCH_LIMIT {args.bench_max_rpm:g}")
            before = link.state_sequence
            link.request("ARM")
            link.wait_state("ready", before)
            print("PASS: selected M1 reports Operation Enabled in PV mode at zero speed.")
            if args.run:
                deadline = time.monotonic() + args.seconds
                observed = False
                expected = math.trunc(args.rpm * scale.numerator / scale.denominator)
                print(f"Requested motor_rpm={args.rpm:g}; writing 60FF target_raw={expected}.")
                while time.monotonic() < deadline:
                    for index in (0x60FF, 0x606B, 0x606C):
                        link.readbacks.pop((index, 0), None)
                    link.request(f"RPM {args.rpm:.6f}", timeout=0.3)
                    feedback = run_feedback(link.readbacks, expected)
                    print(format_run_feedback(feedback, scale))
                    if feedback["actual_raw"]:
                        observed = True
                    tick = time.monotonic() + 0.1
                    while time.monotonic() < tick:
                        link.read_line()
                        if link.state and link.state.get("lf") == "1" and int(link.state["lv"]):
                            observed = True
                if observed:
                    print("PASS: nonzero actual-velocity feedback observed; visually confirm shaft motion.")
            before = link.state_sequence
            link.request("DISARM")
            link.wait_state("off", before)
            touched = False
            print("PASS: zero-speed feedback and disabled state confirmed.")
            if args.measure_angle:
                # DISARM is confirmed before opening a new passive session.
                # HELLO clears the MCU configuration, not the drive position.
                link = BenchLink(port, args.raw)
                link.request("HELLO")
                position_end = read_u32(link, args.node, 0x6064)
                delta, degrees = position_angle(position_start, position_end, units_per_rev)
                print(f"ANGLE position_delta={delta} motor_deg={degrees:.3f} source=6064")
            if args.run and not observed:
                raise RuntimeError("target accepted, but no nonzero actual-velocity feedback observed; see RUN target/demand/actual above")
            return 0
        except (Exception, KeyboardInterrupt) as error:
            if touched:
                try:
                    before = link.state_sequence
                    link.request("DISARM")
                    link.wait_state("off", before)
                    print("Cleanup: zero-speed feedback and disabled state confirmed.")
                except (Exception, KeyboardInterrupt) as cleanup_error:
                    link.emergency()
                    print(f"Cleanup unconfirmed: {cleanup_error}; ESTOP sent; cut STO/power if needed.")
            print(f"FAIL: {error}")
            return 1


if __name__ == "__main__":
    raise SystemExit(main())
