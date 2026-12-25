#!/usr/bin/env python3
"""In-kernel self-test runner.

Builds a temporary selftest kernel (HX_SELFTEST=1 adds kernel/shell/selftest.h
to shell.c), boots it through the FAT32/newldr path, collects results from
QEMU's isa-debugcon port (0xE9) and uses isa-debug-exit (0x501) for pass/fail.
The normal kernel build is restored in all cases.
"""
import os
import shutil
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from harness import (  # noqa: E402
    HarnessError, ROOT, make_newldr_boot_disk, require_tool,
)

SHELL_OBJ = ROOT / "kernel/shell/shell.o"
SHELL_LIB = ROOT / "kernel/shell/libshell.a"
KERNEL_ELF = ROOT / "kernel/kernel.elf"
NPROC = max(1, os.cpu_count() or 1)


def run(cmd, **kw):
    return subprocess.run(cmd, cwd=ROOT, check=True, text=True,
                          stdout=subprocess.PIPE, stderr=subprocess.STDOUT, **kw)


def rebuild_normal():
    for p in (SHELL_OBJ, SHELL_LIB, KERNEL_ELF):
        p.unlink(missing_ok=True)
    run(["make", "-C", "kernel", f"-j{NPROC}"])


def build_selftest():
    run(["make", "-C", "kernel", f"-j{NPROC}"])
    for p in (SHELL_OBJ, SHELL_LIB, KERNEL_ELF):
        p.unlink(missing_ok=True)
    run(["make", "-C", "kernel", "HX_SELFTEST_CFLAGS=-DHX_KERNEL_SELFTEST", f"-j{NPROC}"])


def run_selftest_qemu(qemu, out, boot_img, smp_args, tag):
    debug_log = out / f"debugcon_{tag}.log"
    qemu_log = out / f"qemu_{tag}.log"
    cmd = [
        qemu,
        "-accel", "tcg",
        "-m", "128",
        *smp_args,
        "-drive", f"file={boot_img},format=raw,if=ide,index=0,media=disk",
        "-boot", "c",
        "-display", "none",
        "-serial", "null",
        "-no-reboot",
        "-chardev", f"file,id=st_dbg,path={debug_log}",
        "-device", "isa-debugcon,iobase=0xe9,chardev=st_dbg",
        "-device", "isa-debug-exit,iobase=0x501,iosize=0x04",
    ]
    timeout = False
    with open(qemu_log, "wb") as lf:
        try:
            proc = subprocess.run(cmd, cwd=ROOT, stdin=subprocess.DEVNULL,
                                  stdout=lf, stderr=subprocess.STDOUT,
                                  timeout=60)
            rc = proc.returncode
        except subprocess.TimeoutExpired:
            timeout = True
            rc = None

    output = debug_log.read_text(errors="replace") if debug_log.exists() else ""
    print(f"[selftest:{tag}] output:")
    print(output, end="" if output.endswith("\n") else "\n")

    if timeout:
        raise HarnessError(f"[{tag}] selftest kernel timed out (no isa-debug-exit)")
    # isa-debug-exit returns (value << 1) | 1: value 0 -> rc 1, value 1 -> rc 3.
    if rc != 1:
        raise HarnessError(
            f"[{tag}] selftest kernel reported failure (qemu rc={rc}); "
            f"debugcon output above; qemu log:\n"
            f"{qemu_log.read_text(errors='replace')[-2000:]}")
    if "[selftest] PASS" not in output:
        raise HarnessError(f"[{tag}] selftest PASS marker missing in debugcon output")
    if "[FAIL]" in output:
        raise HarnessError(f"[{tag}] selftest output contains [FAIL]")
    if "[PASS] " not in output:
        raise HarnessError(f"[{tag}] selftest output contains no [PASS] results")
    return output


def main():
    qemu = require_tool("qemu-system-i386")
    out = ROOT / "tests/out/selftest"
    if out.exists():
        shutil.rmtree(out)
    out.mkdir(parents=True)

    boot_img = out / "boot.img"

    try:
        print("[selftest] Building selftest kernel (HX_SELFTEST=1)...")
        build_selftest()

        print("[selftest] Building FAT32 newldr boot disk...")
        make_newldr_boot_disk(boot_img, out)

        print("[selftest] Booting QEMU (1 vCPU)...")
        run_selftest_qemu(qemu, out, boot_img, [], "up")

        print("[selftest] Booting QEMU (2 vCPU SMP)...")
        run_selftest_qemu(qemu, out, boot_img, ["-smp", "2"], "smp2")

        print("[selftest] PASS")
    finally:
        print("[selftest] Restoring normal kernel build...")
        rebuild_normal()
        boot_img.unlink(missing_ok=True)


if __name__ == "__main__":
    try:
        main()
    except (HarnessError, subprocess.CalledProcessError) as exc:
        print(f"[selftest] FAIL: {exc}", file=sys.stderr)
        sys.exit(1)
