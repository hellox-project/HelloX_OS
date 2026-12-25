#!/usr/bin/env python3
"""FAT32 + AHCI storage test through the in-kernel fs shell application.

Seeds an AHCI FAT32 disk with known files, drives the `fs` application via
keyboard input (dir/type/copy/del/md/rd), then verifies the resulting files
from the host with mtools, including a 200 KB multi-cluster copy.
"""
import hashlib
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

HELLO_CONTENT = b"HelloX storage test\r\n"
BIG_SIZE = 200000


def make_big_pattern():
    return bytes(((i * 37 + 11) & 0xFF) for i in range(BIG_SIZE))


def main():
    out = ROOT / "tests/out/qemu_storage"
    if out.exists():
        shutil.rmtree(out)
    out.mkdir(parents=True)

    print("[qemu/storage] Building FAT32/newldr boot disk and seeded AHCI disk...")
    boot_img, boot_lba = make_newldr_boot_disk(out / "boot.img", out)
    boot_offset = fat32_offset(boot_lba)

    hello_src = out / "hello.txt"
    hello_src.write_bytes(HELLO_CONTENT)
    big_src = out / "big.bin"
    big_data = make_big_pattern()
    big_src.write_bytes(big_data)
    delete_src = out / "delete.txt"
    delete_src.write_bytes(b"delete me\r\n")

    disk_img, start_lba = make_fat32_disk(
        out / "fat32.img", out,
        dirs=("SYSLOG", "SYSCFG"),
        files={
            "HELLO.TXT": hello_src,
            "BIG.BIN": big_src,
            "DELETE.TXT": delete_src,
        },
    )
    offset = fat32_offset(start_lba)

    qemu = None
    try:
        print("[qemu/storage] Starting QEMU...")
        qemu = QemuMachine(boot_img, data_img=disk_img, workdir=out)
        qemu.wait_for(
            lambda t: ("[hellox-cli]" in t and
                       "Load driver [AHCI] OK." in t and
                       "HelloX [Version" in t),
            timeout=30.0, desc="kernel boot to shell prompt")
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

        # Enter the fs application and switch to the seeded AHCI volume (D:).
        qemu.run_command("fs", prompt="[fs_view]", timeout=5.0)
        fslist_text = qemu.run_command("fslist", prompt="[fs_view]", timeout=5.0)
        if "HEXDATA" not in fslist_text:
            raise HarnessError(f"AHCI data volume not listed\n{fslist_text}")
        qemu.run_command("use D:", prompt="[fs_view]", timeout=5.0)

        dir_text = qemu.run_command("dir", prompt="[fs_view]", timeout=5.0)
        for name in ("SYSLOG", "SYSCFG", "HELLO", "BIG", "DELETE"):
            if name not in dir_text:
                raise HarnessError(f"dir output missing {name!r}\n{dir_text}")
        print("[qemu/storage] fs dir OK")

        type_text = qemu.run_command("type HELLO.TXT",
                                     prompt="[fs_view]", timeout=5.0)
        if "HelloX storage test" not in type_text:
            raise HarnessError(f"type output unexpected\n{type_text}")
        print("[qemu/storage] fs type OK")

        qemu.run_command("md NEWDIR", prompt="[fs_view]", timeout=5.0)
        dir_text = qemu.run_command("dir", prompt="[fs_view]", timeout=5.0)
        if "NEWDIR" not in dir_text:
            raise HarnessError(f"md NEWDIR not visible in dir\n{dir_text}")
        qemu.run_command("rd NEWDIR", prompt="[fs_view]", timeout=5.0)

        qemu.run_command("copy HELLO.TXT HELLO2.TXT",
                         prompt="[fs_view]", timeout=10.0)
        qemu.run_command("del DELETE.TXT", prompt="[fs_view]", timeout=10.0)

        print("[qemu/storage] Copying large multi-cluster file...")
        qemu.run_command("copy BIG.BIN BIGCOPY.BIN",
                         prompt="[fs_view]", timeout=30.0)
        qemu.run_command("copy BIGCOPY.BIN BIGCOPY2.BIN",
                         prompt="[fs_view]", timeout=30.0)
        print("[qemu/storage] fs copy/del OK")

        qemu.run_command("exit", prompt="[hellox-cli]", timeout=5.0)
        qemu.close()
        qemu = None
    finally:
        if qemu is not None:
            qemu.close()

    print("[qemu/storage] Verifying files on host...")
    root_entries = [e.upper() for e in mtools_list(disk_img, offset, "::")]
    for name in ("HELLO2.TXT", "BIGCOPY.BIN", "BIGCOPY2.BIN", "SYSLOG"):
        if name not in root_entries:
            raise HarnessError(f"expected file {name} missing: {root_entries}")
    if "DELETE.TXT" in root_entries:
        raise HarnessError("DELETE.TXT was not deleted")
    if "NEWDIR" in root_entries:
        raise HarnessError("NEWDIR was not removed")

    got_hello = mtools_extract(disk_img, offset, "::/HELLO2.TXT",
                               out / "hello2.txt").read_bytes()
    if got_hello != HELLO_CONTENT:
        raise HarnessError(f"HELLO2.TXT content mismatch: {got_hello!r}")

    for name in ("BIGCOPY.BIN", "BIGCOPY2.BIN"):
        got = mtools_extract(disk_img, offset, f"::/{name}",
                             out / name.lower()).read_bytes()
        if len(got) != BIG_SIZE or got != big_data:
            raise HarnessError(
                f"{name} mismatch: size {len(got)} expected {BIG_SIZE}, "
                f"sha256 {hashlib.sha256(got).hexdigest()} vs "
                f"{hashlib.sha256(big_data).hexdigest()}")
    print("[qemu/storage] Multi-cluster copy data integrity OK")

    # syslog is written to C: (the newldr boot volume).
    log_entries = mtools_list(boot_img, boot_offset, "::/SYSLOG")
    log_files = [e for e in log_entries if e.upper().endswith(".LOG")]
    if not log_files:
        raise HarnessError(f"syslog missing on boot volume: {log_entries}")

    disk_img.unlink(missing_ok=True)
    boot_img.unlink(missing_ok=True)
    print("[qemu/storage] PASS")


if __name__ == "__main__":
    try:
        main()
    except HarnessError as exc:
        print(f"[qemu/storage] FAIL: {exc}", file=sys.stderr)
        sys.exit(1)
