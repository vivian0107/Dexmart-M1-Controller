"""Run the Windows bench client's protocol against the actual portable C engine."""
import os
from pathlib import Path
import select
import subprocess
import sys
import time

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from m1_bench import BenchLink, inspect_profile, unit_inventory


class SimulatorPort:
    def __init__(self, path):
        self.process = subprocess.Popen([path, "--stdio"], stdin=subprocess.PIPE,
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


def run(path):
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


if __name__ == "__main__":
    run(sys.argv[1])
