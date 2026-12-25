#!/usr/bin/env python3
"""Boot regression: no writable syslog location.

Boots via FAT32/newldr with a boot volume that has no SYSLOG/SYSCFG
directories and no AHCI data disk. The syslog background thread retries
opening its log file and eventually gives up; the shell must still remain
responsive afterwards.
"""
import shutil
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from harness import (  # noqa: E402
    HarnessError, QemuMachine, make_newldr_boot_disk, ROOT,
    wait_for_boot_background,
)


def main():
    out = ROOT / "tests/out/qemu_no_disk"
    if out.exists():
        shutil.rmtree(out)
    out.mkdir(parents=True)

    print("[qemu/no-disk] Building FAT32/newldr boot disk without SYSLOG dirs...")
    boot_img, _ = make_newldr_boot_disk(out / "boot.img", out, dirs=())

    qemu = None
    try:
        print("[qemu/no-disk] Starting QEMU without a data disk...")
        qemu = QemuMachine(boot_img, data_img=None, workdir=out)
        qemu.wait_for(
            lambda t: "[hellox-cli]" in t and "HelloX [Version" in t,
            timeout=30.0, desc="kernel boot to shell prompt")

        print("[qemu/no-disk] Waiting for syslog retry loop to give up...")
        qemu.wait_for(
            lambda t: "could not open logging file" in t,
            timeout=25.0, desc="syslog background thread failure message")
        wait_for_boot_background(qemu)
        qemu.wait_quiet(quiet_for=0.8, timeout=8.0)

        # Shell must still accept input after the syslog thread gives up.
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
            raise HarnessError("shell unresponsive after syslog failure")

        help_text = qemu.run_command("help", prompt="[hellox-cli]", timeout=5.0)
        if "The following commands are available currently" not in help_text:
            raise HarnessError(f"help failed after syslog failure\n{help_text}")
        qemu.run_command("cls", prompt="[hellox-cli]", timeout=3.0)
        ver_text = qemu.run_command("version", prompt="[hellox-cli]", timeout=5.0)
        if "Build date:" not in ver_text:
            raise HarnessError(f"version failed after syslog failure\n{ver_text}")

        session = "\n".join(qemu.history)
        for token in ("INIT ERROR", "Fault Error", "Exception", "BUG:"):
            if token in session:
                raise HarnessError(f"fatal marker seen: {token!r}")

        qemu.close()
        qemu = None
    finally:
        if qemu is not None:
            qemu.close()

    boot_img.unlink(missing_ok=True)
    print("[qemu/no-disk] PASS")


if __name__ == "__main__":
    try:
        main()
    except HarnessError as exc:
        print(f"[qemu/no-disk] FAIL: {exc}", file=sys.stderr)
        sys.exit(1)
