#!/usr/bin/env python3
"""QEMU integration smoke test for the Linux-built kernel.

Exercises:
  * FAT32/newldr boot chain (fat32bs -> realinit/newldr -> OSKERNL.BIN)
  * driver initialization log (keyboard/mouse/IDE/AHCI/FAT32/COM)
  * keyboard input -> shell -> help/version commands
  * FAT32 mount and syslog write to C:\\SYSLOG on the boot volume
"""
import shutil
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from harness import (  # noqa: E402
    HarnessError, QemuMachine, fat32_offset, make_fat32_disk,
    make_newldr_boot_disk, mtools_extract, mtools_list, ROOT,
    wait_for_boot_background,
)

FORBIDDEN_BOOT = [
    "INIT ERROR",
    "Fault Error",
    "Exception",
    "BUG:",
    "No AHCI controller found",
    "Failed to load driver [AHCI]",
    "_CreateFile: failed",
    "could not open logging file",
]

REQUIRED_BOOT = [
    "HelloX [Version",
    "Load driver [Key board] OK.",
    "Load driver [Mouse] OK.",
    "Load driver [FAT32_FS] OK.",
    "Load driver [IDE_HD] OK.",
    "Load driver [AHCI] OK.",
    "Load driver [COM_Int] OK.",
    "[hellox-cli]",
]


def main():
    out = ROOT / "tests/out/qemu"
    if out.exists():
        shutil.rmtree(out)
    out.mkdir(parents=True)

    print("[qemu] Building FAT32/newldr boot disk...")
    boot_img, boot_lba = make_newldr_boot_disk(out / "boot.img", out)
    boot_offset = fat32_offset(boot_lba)

    print("[qemu] Creating MBR + FAT32 AHCI data disk...")
    disk_img, _ = make_fat32_disk(out / "fat32.img", out)

    qemu = None
    try:
        print("[qemu] Starting QEMU...")
        qemu = QemuMachine(boot_img, disk_img, out)

        boot_screen = qemu.wait_for(
            lambda t: ("[hellox-cli]" in t and
                       "Load driver [AHCI] OK." in t and
                       "HelloX [Version" in t),
            timeout=30.0, desc="kernel boot to shell prompt")
        all_boot = "\n".join(qemu.history)
        for token in REQUIRED_BOOT:
            if token not in all_boot:
                raise HarnessError(f"missing boot marker: {token!r}\n"
                                   f"--- screen ---\n{boot_screen}")
        for token in FORBIDDEN_BOOT:
            if token in all_boot:
                raise HarnessError(f"forbidden boot output: {token!r}\n"
                                   f"--- screen ---\n{boot_screen}")
        print("[qemu] Boot log and driver initialization OK")

        # Let late background threads (network/syslog) settle.
        wait_for_boot_background(qemu)
        qemu.wait_quiet(quiet_for=1.0, timeout=10.0)

        # Flush any stale input/console race, then clear the screen.
        cleared = False
        for _ in range(3):
            qemu.send_text("\n")
            time.sleep(0.2)
            qemu.send_text("cls\n")
            try:
                qemu.wait_for(
                    lambda t: ("[hellox-cli]" in t and
                               "Load driver [Key board]" not in t),
                    timeout=3.0, desc="cls prompt")
                cleared = True
                break
            except HarnessError:
                pass
        if not cleared:
            raise HarnessError("shell did not respond to 'cls' input")

        # Keyboard + shell: help output.
        qemu.send_text("help\n")
        help_text = qemu.wait_for(
            lambda t: "The following commands are available currently" in t,
            timeout=5.0, desc="help output")
        for cmd in ("version", "help", "fs", "network", "ssh",
                    "runtime", "sysinfo"):
            if cmd not in help_text:
                raise HarnessError(f"help output missing command {cmd!r}\n"
                                   f"{help_text}")
        print("[qemu] Keyboard + shell help OK")

        # Keyboard + shell: version output (distinct 'Build date:' marker).
        qemu.send_text("cls\n")
        qemu.wait_for(
            lambda t: "[hellox-cli]" in t and "Load driver" not in t,
            timeout=3.0, desc="cls before version")
        qemu.send_text("version\n")
        ver_text = qemu.wait_for(
            lambda t: "Build date:" in t,
            timeout=5.0, desc="version output")
        if "HelloX [Version" not in ver_text:
            raise HarnessError(f"version output missing version line\n{ver_text}")
        print("[qemu] Keyboard + shell version OK")

        # No fatal output anywhere during the session.
        session = "\n".join(qemu.history)
        for token in ("INIT ERROR", "Fault Error", "Exception", "BUG:"):
            if token in session:
                raise HarnessError(f"fatal marker seen during test: {token!r}")

        qemu.close()
        qemu = None
    finally:
        if qemu is not None:
            qemu.close()

    # Verify the guest wrote syslog to the FAT32 boot volume (C:).
    print("[qemu] Verifying FAT32 boot volume contents on host...")
    root_entries = [e.upper() for e in mtools_list(boot_img, boot_offset, "::")]
    if "SYSLOG" not in root_entries or "SYSCFG" not in root_entries:
        raise HarnessError(f"FAT32 root entries unexpected: {root_entries}")

    log_entries = mtools_list(boot_img, boot_offset, "::/SYSLOG")
    log_files = [e for e in log_entries if e.upper().endswith(".LOG")]
    if not log_files:
        raise HarnessError(f"no syslog file written to C:\\SYSLOG: {log_entries}")

    extracted = out / "syslog_000000.log"
    mtools_extract(boot_img, boot_offset, f"::/SYSLOG/{log_files[0]}", extracted)
    data = extracted.read_bytes()
    if len(data) == 0:
        raise HarnessError("syslog file is empty")
    if b"HelloX world starts." not in data:
        raise HarnessError("syslog file does not contain expected startup log; "
                           f"contents head={data[:200]!r}")
    print(f"[qemu] FAT32 mount + syslog OK "
          f"({log_files[0]}, {len(data)} bytes)")

    # Keep logs and extracted syslog, drop the large generated disk images.
    disk_img.unlink(missing_ok=True)
    boot_img.unlink(missing_ok=True)
    print("[qemu] PASS")


if __name__ == "__main__":
    try:
        main()
    except HarnessError as exc:
        print(f"[qemu] FAIL: {exc}", file=sys.stderr)
        sys.exit(1)
