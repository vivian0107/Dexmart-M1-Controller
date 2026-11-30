"""Run the Windows bench client's protocol against the actual portable C engine."""
import os
from contextlib import redirect_stdout, redirect_stderr
import io
from fractions import Fraction
import re
from pathlib import Path
import select
import subprocess
import sys
import time
from types import SimpleNamespace
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from m1_bench import BenchLink, inspect_profile, unit_inventory, limit_inventory, run_feedback, format_run_feedback, position_angle, main


class SimulatorPort:
    def __init__(self, path, mode="--stdio"):
        self.process = subprocess.Popen([path, mode], stdin=subprocess.PIPE,
                                        stdout=subprocess.PIPE, bufsize=0)

    def write(self, data):
        self.process.stdin.write(data)
        self.process.stdin.flush()
        return len(data)

    def read(self, size):
        ready, _, _ = select.select([self.process.stdout], [], [], 0.02)
        return os.read(self.process.stdout.fileno(), size) if ready else b""

    def close(self):
        self.process.terminate()
        self.process.wait(timeout=2)

    def __enter__(self):
        return self

    def __exit__(self, *_args):
        pass  # Test owns the process lifetime.

    def reset_input_buffer(self):
        pass


def run(path):
    # Invalid speeds must fail before opening a serial port or sending ARM.
    for options in (["--rpm", "30"], ["--bench-max-rpm", "4001"],
                    ["--bench-max-rpm", "nan"], ["--bench-max-rpm", "30", "--rpm", "31"],
                    ["--bench-max-rpm", "4000", "--rpm", "-4001"]):
        args = ["m1_bench.py", "--port", "simulator", "--run", "--confirmed-units-per-rpm", "500/3", *options]
        with patch.dict(sys.modules, {"serial": SimpleNamespace(Serial=lambda *_a, **_kw: (_ for _ in ()).throw(AssertionError("serial opened")))}), \
                patch.object(sys, "argv", args), redirect_stderr(io.StringIO()):
            try:
                main()
                raise AssertionError("invalid bench speed accepted")
            except SystemExit as error:
                assert error.code == 2
    scale = Fraction(500, 3)
    sample = dict(target_raw=1666, demand_raw=1500, actual_raw=1166)
    assert format_run_feedback(sample, scale).startswith("RUN actual_rpm=6.996 ")
    sample["actual_raw"] = -1500
    assert format_run_feedback(sample, scale).startswith("RUN actual_rpm=-9.000 ")
    sample["actual_raw"] = 0
    assert format_run_feedback(sample, scale).startswith("RUN actual_rpm=0.000 ")
    assert position_angle(0x7FFFFFF0, 0x80000020, Fraction(10000)) == (48, 1.728)
    assert position_angle(0x80000020, 0x7FFFFFF0, Fraction(10000)) == (-48, -1.728)
    port = SimulatorPort(path)
    try:
        link = BenchLink(port)
        link.request("HELLO")
        link.request("INSPECT 1")
        profile = inspect_profile(link.readbacks)
        assert profile["control_mode"] == 5 and profile["error"] == 0
        assert profile["statusword"] & 0x6F == 0x40
        assert profile["si_velocity"] == 0xFD010300
        link.request("UNITS 1")
        units = unit_inventory(link.readbacks, link.read_errors)
        assert len(units) == 9 and units["608F:1"]["value"] == 10000
        assert units["6092:2"]["value"] == 1
        unsupported = dict(link.readbacks)
        del unsupported[(0x6090, 1)]
        assert unit_inventory(unsupported, {(0x6090, 1): 0x06020000})["6090:1"] == {"abort": "0x06020000"}
        try:
            unit_inventory(unsupported, {})
            raise AssertionError("missing unit object accepted")
        except RuntimeError:
            pass
        link.request("LIMITS 1")
        limits = limit_inventory(link.readbacks, link.read_errors)
        assert limits["max_profile_velocity"] == 500000 and limits["ram_speed_lower"] == 85
        assert limits["producer_heartbeat_ms"] == 0
        link.request("READ 1 24703 0 4")
        assert link.readbacks == {(0x607F, 0): (500000, 4)}
        common = f"{profile['accel']} {profile['decel']} {profile['quick']} {profile['si_velocity']} {profile['factor_num']} {profile['factor_den']}"
        link.request(f"BENCH_CONFIG 1 0 0 {common} 0")
        before = link.state_sequence
        link.request("ARM")
        link.wait_state("ready", before)
        try:
            link.request("RPM 10")
            raise AssertionError("unknown speed units permitted a turn")
        except RuntimeError as error:
            assert "bench_units_or_ready_required" in str(error)
        before = link.state_sequence
        link.request("DISARM")
        link.wait_state("off", before)
        assert link.state["right"] == "0"  # No fake second drive required.

        link = BenchLink(port)
        link.request("HELLO")
        link.request(f"BENCH_CONFIG 1 1 1 {common} 1")  # Synthetic 1 raw/rpm simulator only.
        before = link.state_sequence
        link.request("ARM")
        link.wait_state("ready", before)
        link.request("RPM 10")
        assert run_feedback(link.readbacks, 10) == dict(target_raw=10, demand_raw=10, actual_raw=10)
        assert run_feedback({(i, 0): (0xFFFFFFF6, 4) for i in (0x60FF, 0x606B, 0x606C)}, -10)["actual_raw"] == -10
        deadline = time.monotonic() + 0.3
        while time.monotonic() < deadline:
            link.read_line()
            if link.state and int(link.state["lv"]) == 10:
                break
        assert link.state and int(link.state["lv"]) == 10
        before = link.state_sequence
        link.request("DISARM")
        link.wait_state("off", before)
        print("Bench client + actual C engine: inspect, unit inventory, zero enable, bounded single-drive speed and disable passed")
    finally:
        port.close()

    for rpm in (10, -10, 30, -100, 4000, -4000):
        port = SimulatorPort(path)
        try:
            captured = io.StringIO()
            args = ["m1_bench.py", "--port", "simulator", "--node", "2", "--run",
                    "--confirmed-units-per-rpm", "500/3", "--rpm", str(rpm), "--seconds", "0.15", "--measure-angle"]
            if abs(rpm) > 10:
                args.extend(["--bench-max-rpm", str(abs(rpm))])
            with patch.dict(sys.modules, {"serial": SimpleNamespace(Serial=lambda *_a, **_kw: port)}), \
                    patch.object(sys, "argv", args), redirect_stdout(captured):
                assert main() == 0
            log = captured.getvalue()
            match = re.search(r"ANGLE position_delta=(-?\d+) motor_deg=(-?[\d.]+)", log)
            assert match and int(match[1]) * rpm > 0 and 0 < float(match[2]) * (1 if rpm > 0 else -1) < 9 * abs(rpm)
            assert log.index("PASS: zero-speed feedback and disabled state confirmed.") < match.start()
            assert "ANGLE_SCALE position_units_per_motor_rev=10000" in log
            speeds = [float(value) for value in re.findall(r"RUN actual_rpm=(-?[\d.]+)", log)]
            assert speeds and any(speed * rpm > 0 for speed in speeds)
        finally:
            port.close()
    print("Bench CLI: signed encoder angles measured after confirmed disable in both directions")

    port = SimulatorPort(path, "--stdio-stuck")
    try:
        captured = io.StringIO()
        args = ["m1_bench.py", "--port", "simulator", "--node", "2", "--run",
                "--confirmed-units-per-rpm", "500/3", "--rpm", "1", "--seconds", "0.15"]
        with patch.dict(sys.modules, {"serial": SimpleNamespace(Serial=lambda *_a, **_kw: port)}), \
                patch.object(sys, "argv", args), redirect_stdout(captured):
            assert main() == 1
        log = captured.getvalue()
        assert "RUN actual_rpm=0.000 target_raw=166 demand_raw=166 actual_raw=0" in log
        assert "PASS: zero-speed feedback and disabled state confirmed." in log
        assert "FAIL: target accepted, but no nonzero actual-velocity feedback observed" in log
        assert "Cleanup unconfirmed" not in log
        print("Bench CLI: stationary shaft fails motion test after confirming disable")
    finally:
        port.close()


if __name__ == "__main__":
    run(sys.argv[1])
