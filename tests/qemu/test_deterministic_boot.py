#!/usr/bin/env python3
"""Deterministic QEMU boot check (icount + fixed RTC, repeated runs).

Boots the same converted kernel twice with QEMU's deterministic icount
virtual clock and fixed RTC, verifies both reach the shell and produce
identical version/build-date output.
"""
import re
import shutil
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from harness import (  # noqa: E402
    HarnessError, QemuMachine, make_newldr_boot_disk, ROOT,
    wait_for_boot_background,
)

DET_ARGS = [
    "-smp", "1",
    "-icount", "shift=0,align=off,sleep=off",
    "-rtc", "base=2026-01-01,clock=vm",
]


def run_once(out, index):
    run_dir = out / f"run{index}"
    run_dir.mkdir(parents=True, exist_ok=True)
    boot_img, _ = make_newldr_boot_disk(run_dir / "boot.img", run_dir)
    qemu = QemuMachine(boot_img, data_img=None, workdir=run_dir,
                       extra_args=DET_ARGS)
    try:
        t0 = time.monotonic()
        boot_screen = qemu.wait_for(
            lambda t: "[hellox-cli]" in t and "HelloX [Version" in t,
            timeout=30.0, desc="deterministic boot to shell")
        boot_time = time.monotonic() - t0
        for token in ("Load driver [Key board] OK.",
                      "Load driver [FAT32_FS] OK.",
                      "Load driver [IDE_HD] OK.",
                      "[hellox-cli]"):
            if token not in "\n".join(qemu.history):
                raise HarnessError(f"missing boot marker {token!r}\n{boot_screen}")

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
        ver_text = qemu.run_command("version", prompt="[hellox-cli]", timeout=5.0)
        m = re.search(r"Build date:[^\r\n]*", ver_text)
        if not m:
            raise HarnessError(f"missing build date in version output\n{ver_text}")
        build_line = m.group(0).strip()
        session = "\n".join(qemu.history)
        for token in ("INIT ERROR", "Fault Error", "Exception", "BUG:"):
            if token in session:
                raise HarnessError(f"fatal marker seen: {token!r}")
        qemu.close()
        qemu = None
        boot_img.unlink(missing_ok=True)
        return boot_time, build_line
    finally:
        if qemu is not None:
            qemu.close()


def main():
    out = ROOT / "tests/out/qemu_deterministic"
    if out.exists():
        shutil.rmtree(out)
    out.mkdir(parents=True)

    print("[qemu/deterministic] Booting twice with icount + fixed RTC...")
    t1, b1 = run_once(out, 1)
    t2, b2 = run_once(out, 2)
    if b1 != b2:
        raise HarnessError(f"version output differs: {b1!r} vs {b2!r}")
    print(f"[qemu/deterministic] run1={t1:.3f}s run2={t2:.3f}s "
          f"build='{b1}' identical")
    print("[qemu/deterministic] PASS")


if __name__ == "__main__":
    try:
        main()
    except HarnessError as exc:
        print(f"[qemu/deterministic] FAIL: {exc}", file=sys.stderr)
        sys.exit(1)
