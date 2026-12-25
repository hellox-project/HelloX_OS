#!/usr/bin/env python3
"""Boot test for an MSVC-built kernel image (master.dll).

Usage:
  python3 tests/qemu/test_windows_kernel_boot.py /path/to/master.dll
  HX_WIN_MASTER_DLL=/path/to/master.dll python3 tests/qemu/test_windows_kernel_boot.py

The MSVC Release|Win32 build produces a flat PE image with matching
SectionAlignment/FileAlignment. tools/process converts it for booting by
overwriting the first 8 bytes with NOPs + a relative jump to the PE entry
point; convert_pe_master() reproduces that layout. The resulting OSKERNL.BIN
is loaded through the FAT32/newldr boot chain and the test verifies boot,
keyboard/shell commands, FAT32/AHCI storage operations, and syslog output.
"""
import os
import shutil
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from harness import (  # noqa: E402
    HarnessError, QemuMachine, convert_pe_master, fat32_offset,
    make_fat32_disk, make_newldr_boot_disk, mtools_extract, mtools_list, ROOT,
    wait_for_boot_background,
)

HELLO_CONTENT = b"HelloX Windows kernel test\r\n"

REQUIRED_BOOT = [
    "HelloX [Version",
    "Load driver [Key board] OK.",
    "Load driver [FAT32_FS] OK.",
    "Load driver [AHCI] OK.",
    "[hellox-cli]",
]

FORBIDDEN = [
    "INIT ERROR",
    "Fault Error",
    "Exception",
    "BUG:",
    "could not open logging file",
]


def main():
    dll_arg = sys.argv[1] if len(sys.argv) > 1 else os.environ.get(
        "HX_WIN_MASTER_DLL")
    if not dll_arg:
        print("usage: test_windows_kernel_boot.py /path/to/master.dll",
              file=sys.stderr)
        return 2
    dll = Path(dll_arg)
    if not dll.is_file():
        raise HarnessError(f"master DLL not found: {dll}")

    out = ROOT / "tests/out/qemu_windows_kernel"
    if out.exists():
        shutil.rmtree(out)
    out.mkdir(parents=True)

    print(f"[qemu/win-kernel] Converting {dll} with process-tool semantics...")
    raw = out / "oskernl_win.bin"
    info = convert_pe_master(dll, raw)
    if info["image_base"] != 0x110000:
        raise HarnessError(
            f"unexpected PE ImageBase 0x{info['image_base']:x}, "
            "expected 0x110000")
    if info["size"] > 2 * 1024 * 1024:
        raise HarnessError(
            f"kernel image size {info['size']} exceeds newldr 2 MiB limit")
    print(f"[qemu/win-kernel] entry=0x{info['entry']:08x} "
          f"size={info['size']} align=0x{info['section_alignment']:x}")

    print("[qemu/win-kernel] Building FAT32/newldr boot disk + AHCI data disk...")
    boot_img, _ = make_newldr_boot_disk(
        out / "boot.img", out, oskernl_path=raw)

    hello_src = out / "hello.txt"
    hello_src.write_bytes(HELLO_CONTENT)
    delete_src = out / "delete.txt"
    delete_src.write_bytes(b"delete me\r\n")
    disk_img, data_lba = make_fat32_disk(
        out / "fat32.img", out,
        dirs=("SYSLOG", "SYSCFG"),
        files={"HELLO.TXT": hello_src, "DELETE.TXT": delete_src},
    )
    data_offset = fat32_offset(data_lba)

    qemu = None
    try:
        print("[qemu/win-kernel] Starting QEMU...")
        qemu = QemuMachine(boot_img, data_img=disk_img, workdir=out)
        boot_screen = qemu.wait_for(
            lambda t: ("[hellox-cli]" in t and
                       "HelloX [Version" in t and
                       "Load driver [AHCI] OK." in t and
                       "Load driver [FAT32_FS] OK." in t),
            timeout=45.0, desc="Windows-built kernel boot to shell")
        all_boot = "\n".join(qemu.history)
        for token in REQUIRED_BOOT:
            if token not in all_boot:
                raise HarnessError(
                    f"missing boot marker: {token!r}\n"
                    f"--- screen ---\n{boot_screen}")
        for token in FORBIDDEN:
            if token in all_boot:
                raise HarnessError(
                    f"forbidden output: {token!r}\n"
                    f"--- screen ---\n{boot_screen}")
        print("[qemu/win-kernel] Boot chain and driver log OK")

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
        print("[qemu/win-kernel] Keyboard + shell OK")

        qemu.run_command("fs", prompt="[fs_view]", timeout=5.0)
        dir_text = qemu.run_command("dir", prompt="[fs_view]", timeout=5.0)
        for name in ("SYSLOG", "SYSCFG", "HELLO", "DELETE"):
            if name not in dir_text:
                raise HarnessError(f"dir output missing {name!r}\n{dir_text}")

        type_text = qemu.run_command("type HELLO.TXT",
                                     prompt="[fs_view]", timeout=5.0)
        if "HelloX Windows kernel test" not in type_text:
            raise HarnessError(f"type output unexpected\n{type_text}")

        qemu.run_command("md NEWDIR", prompt="[fs_view]", timeout=5.0)
        dir_text = qemu.run_command("dir", prompt="[fs_view]", timeout=5.0)
        if "NEWDIR" not in dir_text:
            raise HarnessError(f"md NEWDIR not visible in dir\n{dir_text}")
        qemu.run_command("rd NEWDIR", prompt="[fs_view]", timeout=5.0)
        qemu.run_command("copy HELLO.TXT HELLO2.TXT",
                         prompt="[fs_view]", timeout=10.0)
        qemu.run_command("del DELETE.TXT", prompt="[fs_view]", timeout=10.0)
        qemu.run_command("exit", prompt="[hellox-cli]", timeout=5.0)
        print("[qemu/win-kernel] FAT32/AHCI fs commands OK")

        qemu.close()
        qemu = None
    finally:
        if qemu is not None:
            qemu.close()

    print("[qemu/win-kernel] Verifying files and syslog on AHCI disk...")
    root_entries = [e.upper() for e in mtools_list(disk_img, data_offset, "::")]
    for name in ("HELLO2.TXT", "SYSLOG", "SYSCFG"):
        if name not in root_entries:
            raise HarnessError(
                f"expected entry {name} missing: {root_entries}")
    for name in ("DELETE.TXT", "NEWDIR"):
        if name in root_entries:
            raise HarnessError(f"{name} was not removed from disk")

    got_hello = mtools_extract(disk_img, data_offset, "::/HELLO2.TXT",
                               out / "hello2.txt").read_bytes()
    if got_hello != HELLO_CONTENT:
        raise HarnessError(f"HELLO2.TXT content mismatch: {got_hello!r}")

    log_entries = mtools_list(disk_img, data_offset, "::/SYSLOG")
    log_files = [e for e in log_entries if e.upper().endswith(".LOG")]
    if not log_files:
        raise HarnessError(f"no syslog file on AHCI disk: {log_entries}")
    extracted = out / "win_syslog.log"
    mtools_extract(disk_img, data_offset, f"::/SYSLOG/{log_files[0]}",
                   extracted)
    data = extracted.read_bytes()
    if not data or b"HelloX world starts." not in data:
        raise HarnessError(f"syslog content unexpected: {data[:200]!r}")
    print(f"[qemu/win-kernel] FAT32 copy/delete + syslog OK ({len(data)} bytes)")

    boot_img.unlink(missing_ok=True)
    disk_img.unlink(missing_ok=True)
    print("[qemu/win-kernel] PASS")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except HarnessError as exc:
        print(f"[qemu/win-kernel] FAIL: {exc}", file=sys.stderr)
        sys.exit(1)
