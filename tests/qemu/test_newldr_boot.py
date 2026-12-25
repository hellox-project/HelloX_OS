#!/usr/bin/env python3
"""FAT32 + newldr boot chain test (shared with the Windows boot path).

Uses fat32bs.asm as the MBR boot code, realinit.asm built with
-DHX_USE_NEW_LOADER, newldr.asm, OSLOADR.BIN and OSKERNL.BIN on a FAT32
partition, then verifies boot to the shell plus keyboard commands.
"""
import shutil
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from harness import (  # noqa: E402
    HarnessError, QemuMachine, fat32_offset, make_newldr_boot_disk,
    mtools_extract, mtools_list, ROOT, wait_for_boot_background,
)

REQUIRED_BOOT = [
    "HelloX [Version",
    "Load driver [Key board] OK.",
    "Load driver [FAT32_FS] OK.",
    "Load driver [IDE_HD] OK.",
    "[hellox-cli]",
]

FORBIDDEN = [
    "INIT ERROR",
    "Fault Error",
    "Exception",
    "BUG:",
    "_CreateFile: failed",
    "could not open logging file",
]


def main():
    out = ROOT / "tests/out/qemu_newldr"
    if out.exists():
        shutil.rmtree(out)
    out.mkdir(parents=True)

    print("[qemu/newldr] Building FAT32 newldr boot disk...")
    boot_img, start_lba = make_newldr_boot_disk(out / "boot.img", out)
    offset = fat32_offset(start_lba)

    qemu = None
    try:
        print("[qemu/newldr] Starting QEMU...")
        qemu = QemuMachine(boot_img, data_img=None, workdir=out)
        boot_screen = qemu.wait_for(
            lambda t: ("[hellox-cli]" in t and
                       "Load driver [FAT32_FS] OK." in t and
                       "HelloX [Version" in t),
            timeout=30.0, desc="newldr boot to shell")
        all_boot = "\n".join(qemu.history)
        for token in REQUIRED_BOOT:
            if token not in all_boot:
                raise HarnessError(f"missing boot marker: {token!r}\n"
                                   f"--- screen ---\n{boot_screen}")
        for token in FORBIDDEN:
            if token in all_boot:
                raise HarnessError(f"forbidden output: {token!r}\n"
                                   f"--- screen ---\n{boot_screen}")
        print("[qemu/newldr] Boot chain and driver log OK")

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
        for cmd in ("version", "help", "fs"):
            if cmd not in help_text:
                raise HarnessError(f"help output missing {cmd!r}\n{help_text}")

        qemu.run_command("cls", prompt="[hellox-cli]", timeout=3.0)
        ver_text = qemu.run_command("version", prompt="[hellox-cli]", timeout=5.0)
        if "Build date:" not in ver_text or "HelloX [Version" not in ver_text:
            raise HarnessError(f"version output unexpected\n{ver_text}")
        print("[qemu/newldr] Keyboard + shell OK")

        for token in ("INIT ERROR", "Fault Error", "Exception", "BUG:"):
            if token in "\n".join(qemu.history):
                raise HarnessError(f"fatal marker seen: {token!r}")

        qemu.close()
        qemu = None
    finally:
        if qemu is not None:
            qemu.close()

    print("[qemu/newldr] Verifying SYSLOG on FAT32 boot partition...")
    log_entries = mtools_list(boot_img, offset, "::/SYSLOG")
    log_files = [e for e in log_entries if e.upper().endswith(".LOG")]
    if not log_files:
        raise HarnessError(f"no syslog file on boot partition: {log_entries}")
    extracted = out / "boot_syslog.log"
    mtools_extract(boot_img, offset, f"::/SYSLOG/{log_files[0]}", extracted)
    data = extracted.read_bytes()
    if not data or b"HelloX world starts." not in data:
        raise HarnessError(f"boot partition syslog unexpected: {data[:200]!r}")
    print(f"[qemu/newldr] FAT32 mount + syslog OK ({len(data)} bytes)")

    boot_img.unlink(missing_ok=True)
    print("[qemu/newldr] PASS")


if __name__ == "__main__":
    try:
        main()
    except HarnessError as exc:
        print(f"[qemu/newldr] FAIL: {exc}", file=sys.stderr)
        sys.exit(1)
