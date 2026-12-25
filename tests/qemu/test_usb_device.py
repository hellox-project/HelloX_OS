#!/usr/bin/env python3
"""QEMU USB scenario test for the GCC kernel (EHCI + USB keyboard).

Boots through FAT32/newldr with a QEMU EHCI controller and a USB keyboard,
then verifies that the EHCI driver scans the bus, detects the USB keyboard,
loads the USB keyboard driver, and that the shell stays responsive.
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

FORBIDDEN = [
    "INIT ERROR",
    "Fault Error",
    "Exception",
    "BUG:",
    "USB error: all controllers failed lowlevel init",
    "Failed to load USB driver [USB_Kbd]",
    "could not open logging file",
]


def main():
    out = ROOT / "tests/out/qemu_usb"
    if out.exists():
        shutil.rmtree(out)
    out.mkdir(parents=True)

    print("[qemu/usb] Building FAT32/newldr boot disk...")
    boot_img, _ = make_newldr_boot_disk(out / "boot.img", out)

    extra_args = [
        "-device", "usb-ehci,id=ehci",
        "-device", "usb-kbd,bus=ehci.0",
    ]

    qemu = None
    try:
        print("[qemu/usb] Starting QEMU with EHCI + USB keyboard...")
        qemu = QemuMachine(boot_img, data_img=None, workdir=out,
                           extra_args=extra_args)
        boot_screen = qemu.wait_for(
            lambda t: "[hellox-cli]" in t and "HelloX [Version" in t,
            timeout=30.0, desc="kernel boot to shell prompt")
        all_boot = "\n".join(qemu.history)
        for token in ("Load driver [Key board] OK.",
                      "Load driver [FAT32_FS] OK.",
                      "Load driver [IDE_HD] OK.",
                      "[hellox-cli]"):
            if token not in all_boot:
                raise HarnessError(f"missing boot marker: {token!r}\n"
                                   f"--- screen ---\n{boot_screen}")

        print("[qemu/usb] Waiting for EHCI bus scan and USB keyboard driver...")
        qemu.wait_for_history(
            lambda h: "Load USB driver [USB_Kbd] OK." in h,
            timeout=25.0, desc="USB keyboard driver load")
        session = "\n".join(qemu.history)
        for token in ("USB EHCI[0]:", "Scanning bus 0 for devices...",
                      "Found USB keyboard device",
                      "Load USB driver [USB_Kbd] OK."):
            if token not in session:
                raise HarnessError(f"missing USB marker: {token!r}\n"
                                   f"--- screen ---\n{qemu.screen_text()}")
        for token in FORBIDDEN:
            if token in session:
                raise HarnessError(f"forbidden USB/boot output: {token!r}")
        print("[qemu/usb] EHCI scan + USB keyboard driver OK")

        wait_for_boot_background(qemu)
        qemu.wait_quiet(quiet_for=1.0, timeout=10.0)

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

        help_text = qemu.run_command("help", prompt="[hellox-cli]", timeout=5.0)
        if "The following commands are available currently" not in help_text:
            raise HarnessError(f"help output missing\n{help_text}")
        for cmd in ("version", "help", "fs", "ssh"):
            if cmd not in help_text:
                raise HarnessError(f"help output missing {cmd!r}\n{help_text}")

        qemu.run_command("cls", prompt="[hellox-cli]", timeout=3.0)
        ver_text = qemu.run_command("version", prompt="[hellox-cli]", timeout=5.0)
        if "Build date:" not in ver_text or "HelloX [Version" not in ver_text:
            raise HarnessError(f"version output unexpected\n{ver_text}")
        print("[qemu/usb] Shell responsive after USB initialization OK")

        qemu.close()
        qemu = None
    finally:
        if qemu is not None:
            qemu.close()

    boot_img.unlink(missing_ok=True)
    print("[qemu/usb] PASS")


if __name__ == "__main__":
    try:
        main()
    except HarnessError as exc:
        print(f"[qemu/usb] FAIL: {exc}", file=sys.stderr)
        sys.exit(1)
