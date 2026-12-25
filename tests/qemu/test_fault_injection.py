#!/usr/bin/env python3
"""QEMU fault-injection test using blkdebug on the AHCI data disk.

Injects an EIO read error on the FAT32 partition boot sector of the AHCI
data disk. Verifies the kernel reports the mount failure, remains alive
without fatal exceptions, and keeps the shell responsive.
"""
import shutil
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from harness import (  # noqa: E402
    HarnessError, QemuMachine, make_fat32_disk, make_newldr_boot_disk, ROOT,
    wait_for_boot_background,
)

FORBIDDEN = ["INIT ERROR", "Fault Error", "Exception", "BUG:"]


def main():
    out = ROOT / "tests/out/qemu_fault"
    if out.exists():
        shutil.rmtree(out)
    out.mkdir(parents=True)

    print("[qemu/fault] Building newldr boot disk + blkdebug data disk...")
    boot_img, _ = make_newldr_boot_disk(out / "boot.img", out)
    data_img, _ = make_fat32_disk(out / "data.img", out, label="BDDATA")
    bd_conf = out / "blkdebug.conf"
    bd_conf.write_text(
        '[inject-error]\n'
        'event = "read_aio"\n'
        'errno = "5"\n'
        'sector = "2048"\n'
        'once = "on"\n'
    )

    extra_args = [
        "-device", "ich9-ahci,id=ahci",
        "-drive", f"file=blkdebug:{bd_conf}:{data_img},format=raw,"
                  "if=none,id=ahci_disk,cache=writethrough",
        "-device", "ide-hd,drive=ahci_disk,bus=ahci.0",
    ]

    qemu = None
    try:
        print("[qemu/fault] Starting QEMU with block I/O error injection...")
        qemu = QemuMachine(boot_img, data_img=None, workdir=out,
                           extra_args=extra_args)
        qemu.wait_for(
            lambda t: "[hellox-cli]" in t and "HelloX [Version" in t,
            timeout=30.0, desc="kernel boot despite injected disk I/O error")

        qemu.wait_for_history(
            lambda h: ("Can not read sector 0" in h or
                       "InitFat32" in h or "read sector" in h),
            timeout=20.0, desc="FAT32 mount failure log from injected I/O error")
        session = "\n".join(qemu.history)
        for token in FORBIDDEN:
            if token in session:
                raise HarnessError(f"fatal output under fault injection: {token!r}")
        print("[qemu/fault] Injected I/O error handled without fatal exception")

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
            raise HarnessError("shell did not respond after fault injection")
        ver = qemu.run_command("version", prompt="[hellox-cli]", timeout=5.0)
        if "Build date:" not in ver:
            raise HarnessError(f"version failed after fault injection\n{ver}")

        qemu.run_command("fs", prompt="[fs_view]", timeout=5.0)
        fslist = qemu.run_command("fslist", prompt="[fs_view]", timeout=5.0)
        if "BDDATA" in fslist:
            raise HarnessError(f"faulted volume unexpectedly mounted\n{fslist}")
        qemu.run_command("exit", prompt="[hellox-cli]", timeout=5.0)
        print("[qemu/fault] Shell and fs still responsive, faulted volume not mounted")

        session = "\n".join(qemu.history)
        for token in FORBIDDEN:
            if token in session:
                raise HarnessError(f"fatal marker seen: {token!r}")

        qemu.close()
        qemu = None
    finally:
        if qemu is not None:
            qemu.close()

    boot_img.unlink(missing_ok=True)
    data_img.unlink(missing_ok=True)
    print("[qemu/fault] PASS")


if __name__ == "__main__":
    try:
        main()
    except HarnessError as exc:
        print(f"[qemu/fault] FAIL: {exc}", file=sys.stderr)
        sys.exit(1)
