#!/usr/bin/env python3
"""Boot-time and guest-tick timing measurements under QEMU TCG.

Measures boot-to-shell wall time over several runs and checks that the
kernel's system tick counter advances monotonically during a known host
sleep interval. Writes tests/out/qemu_perf/metrics.json.
"""
import json
import re
import shutil
import statistics
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from harness import (  # noqa: E402
    HarnessError, QemuMachine, make_newldr_boot_disk, ROOT,
    wait_for_boot_background,
)

BOOT_RUNS = 3
SLEEP_SECONDS = 2.0


def boot_once(out, index):
    run_dir = out / f"run{index}"
    run_dir.mkdir(parents=True, exist_ok=True)
    boot_img, _ = make_newldr_boot_disk(run_dir / "boot.img", run_dir)
    qemu = QemuMachine(boot_img, data_img=None, workdir=run_dir)
    try:
        t0 = time.monotonic()
        qemu.wait_for(
            lambda t: "[hellox-cli]" in t and "HelloX [Version" in t,
            timeout=30.0, desc=f"boot run {index}")
        dt = time.monotonic() - t0

        if index != BOOT_RUNS:
            qemu.close()
            qemu = None
            boot_img.unlink(missing_ok=True)
            return dt, None

        wait_for_boot_background(qemu)
        qemu.wait_quiet(quiet_for=1.0, timeout=8.0)
        cleared = False
        for _ in range(3):
            qemu.send_text("\n")
            time.sleep(0.2)
            try:
                qemu.run_command("cls", prompt="[hellox-cli]", timeout=3.0)
                cleared = True
                break
            except HarnessError:
                pass
        if not cleared:
            raise HarnessError("shell did not respond to 'cls'")

        def read_tick():
            text = qemu.run_command("runtime", prompt="[hellox-cli]", timeout=5.0)
            m = re.findall(r"System tick:\s*(\d+)", text)
            if not m:
                raise HarnessError(f"runtime output missing tick\n{text}")
            return int(m[-1])

        tick0 = read_tick()
        time.sleep(SLEEP_SECONDS)
        tick1 = read_tick()
        qemu.close()
        qemu = None
        boot_img.unlink(missing_ok=True)
        return dt, (tick0, tick1)
    finally:
        if qemu is not None:
            qemu.close()


def main():
    out = ROOT / "tests/out/qemu_perf"
    if out.exists():
        shutil.rmtree(out)
    out.mkdir(parents=True)

    print(f"[qemu/perf] Measuring {BOOT_RUNS} boot runs...")
    times = []
    tick_pair = None
    for i in range(1, BOOT_RUNS + 1):
        dt, ticks = boot_once(out, i)
        times.append(dt)
        if ticks is not None:
            tick_pair = ticks
        print(f"[qemu/perf] run {i}: boot={dt:.3f}s")
        if dt > 20.0:
            raise HarnessError(f"boot time {dt:.3f}s exceeds 20s threshold")

    if tick_pair is None:
        raise HarnessError("no tick measurement")
    tick0, tick1 = tick_pair
    delta = tick1 - tick0
    expected = SLEEP_SECONDS / 0.005  # SYSTEM_TIME_SLICE = 5 ms
    if delta <= 0:
        raise HarnessError(f"tick counter did not advance: {tick0} -> {tick1}")
    if not (50 <= delta <= 2000):
        raise HarnessError(f"implausible tick delta {delta} over {SLEEP_SECONDS}s")

    metrics = {
        "boot_runs_seconds": times,
        "boot_min_seconds": min(times),
        "boot_median_seconds": statistics.median(times),
        "boot_max_seconds": max(times),
        "sleep_host_seconds": SLEEP_SECONDS,
        "tick_start": tick0,
        "tick_end": tick1,
        "tick_delta": delta,
        "expected_ticks": expected,
        "tick_rate_ratio": delta / expected,
    }
    (out / "metrics.json").write_text(json.dumps(metrics, indent=2) + "\n")
    print(f"[qemu/perf] boot min/median/max = "
          f"{min(times):.3f}/{statistics.median(times):.3f}/{max(times):.3f}s")
    print(f"[qemu/perf] guest ticks: {tick0} -> {tick1} "
          f"(delta={delta}, expected={expected:.1f}, "
          f"ratio={delta / expected:.2f})")
    print("[qemu/perf] PASS")


if __name__ == "__main__":
    try:
        main()
    except HarnessError as exc:
        print(f"[qemu/perf] FAIL: {exc}", file=sys.stderr)
        sys.exit(1)
