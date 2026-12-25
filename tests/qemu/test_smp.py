#!/usr/bin/env python3
"""SMP stability and diagnostics gate (2/4/8 vCPU QEMU scenarios).

Each scenario boots the FAT32/newldr kernel with multiple CPUs, checks the
AP boot barrier marker, queries the in-kernel `smpstat` diagnostic command
and validates per-CPU online/interrupt/timer/scheduler counters and zero
lock/boot timeouts.  The 2-core and 4-core scenarios also drive the shell
and the FAT32/IDE protected-mode PIO path under parallel background load.
"""
import re
import shutil
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from harness import (  # noqa: E402
    HarnessError, QemuMachine, make_newldr_boot_disk, ROOT,
)

HELLO_CONTENT = "HelloX SMP gate\r\n"
FORBIDDEN = (
    "INIT ERROR",
    "Fault Error",
    "Exception",
    "BUG:",
    "SMP ERROR",
    "Spin lock time out",
    "Fatal error",
    "Unhandled interrupt",
    "Triple fault",
)


def clear_to_shell(qemu):
    """Wait for startup background output to settle and clear the screen."""
    try:
        qemu.wait_for_history(lambda h: "[GetSavedConfig]" in h, timeout=6.0,
                              desc="network config probe")
    except HarnessError:
        pass
    time.sleep(0.5)
    for _ in range(4):
        qemu.send_text("\n")
        time.sleep(0.2)
        try:
            qemu.run_command("cls", prompt="[hellox-cli]", timeout=3.0)
            return
        except HarnessError:
            time.sleep(0.3)
    raise HarnessError("shell did not respond to 'cls' under SMP")


SMP_BLOCK_BEGIN = "===== SMP diagnostics ====="
SMP_BLOCK_END = "==========================="


def extract_last_smpstat(text):
    """Return only the newest smpstat block from the VGA screen text."""
    idx = text.rfind(SMP_BLOCK_BEGIN)
    if idx < 0:
        raise HarnessError(f"smpstat header missing\n{text}")
    end = text.find(SMP_BLOCK_END, idx)
    if end < 0:
        raise HarnessError(f"smpstat footer missing\n{text}")
    end += len(SMP_BLOCK_END)
    return text[idx:end]


def parse_smpstat(text, smp):
    """Validate the smpstat output for all CPUs and return parsed counters."""
    block = extract_last_smpstat(text)
    if f"CPUs detected: {smp}," not in block:
        raise HarnessError(f"smpstat did not report {smp} CPUs\n{block}")
    if "AP boot timeouts: 0," not in block:
        raise HarnessError(f"AP boot timeout reported\n{block}")
    if "spin timeouts: 0," not in block:
        raise HarnessError(f"spin lock timeout reported\n{block}")
    if "last exception:" in block:
        raise HarnessError(f"exception recorded in diagnostics\n{block}")

    rows = {}
    pattern = re.compile(
        r"CPU\[(\d+)\]: online=1 stage=6 ints=(\d+) timer=(\d+) "
        r"ipi=(\d+) sched=(\d+) exc=(\d+)")
    for match in pattern.finditer(block):
        cpu = int(match.group(1))
        rows[cpu] = tuple(int(match.group(i)) for i in range(2, 7))
    if set(rows) != set(range(smp)):
        raise HarnessError(
            f"expected CPU rows 0..{smp - 1}, got {sorted(rows)}\n{block}")
    for cpu in range(smp):
        ints, timer, _ipi, sched, exc = rows[cpu]
        if ints <= 0 or timer <= 0 or sched <= 0:
            raise HarnessError(
                f"CPU[{cpu}] inactive counters ints={ints} "
                f"timer={timer} sched={sched}\n{block}")
        if exc != 0:
            raise HarnessError(f"CPU[{cpu}] exception counter {exc}\n{block}")
    if block.count("current:") != smp:
        raise HarnessError(
            f"missing/duplicate current-thread info\n{block}")
    return rows, block


def run_one(smp, iteration, out_root, full_storage):
    out = out_root / f"smp{smp}_iter{iteration}"
    if out.exists():
        shutil.rmtree(out)
    out.mkdir(parents=True)

    hello_src = out / "hello.txt"
    hello_src.write_bytes(HELLO_CONTENT.encode("ascii"))
    boot_img, _ = make_newldr_boot_disk(
        out / "boot.img", out, files={"HELLO.TXT": hello_src})

    qemu = None
    try:
        qemu = QemuMachine(boot_img, data_img=None, workdir=out,
                           extra_args=["-smp", str(smp)])
        boot_screen = qemu.wait_for(
            lambda t: ("[hellox-cli]" in t and
                       "HelloX [Version" in t and
                       f"SMP: {smp} CPU(s) online, AP boot complete." in
                       "\n".join(qemu.history)),
            timeout=35.0, desc=f"{smp}-CPU boot and AP barrier")
        boot_hist = "\n".join(qemu.history)
        if f"SMP: {smp} CPU(s) online, AP boot complete." not in boot_hist:
            raise HarnessError(f"missing SMP online marker\n{boot_screen}")
        for token in FORBIDDEN:
            if token in boot_hist or token in boot_screen:
                raise HarnessError(f"forbidden boot output: {token!r}")

        clear_to_shell(qemu)

        stat_text = qemu.run_command("smpstat", prompt="[hellox-cli]",
                                     timeout=10.0)
        _rows, stat_block = parse_smpstat(stat_text, smp)
        (out / "smpstat.txt").write_text(stat_block + "\n")
        print(f"[qemu/smp] {smp} CPU boot + smpstat counters OK "
              f"(iter {iteration})")

        ver_text = qemu.run_command("version", prompt="[hellox-cli]",
                                    timeout=8.0)
        if "Build date:" not in ver_text or "HelloX [Version" not in ver_text:
            raise HarnessError(f"version command failed\n{ver_text}")

        sysinfo_text = qemu.run_command("sysinfo", prompt="[hellox-cli]",
                                        timeout=8.0)
        if f"{smp} processors in system" not in sysinfo_text:
            raise HarnessError(f"sysinfo CPU count unexpected\n{sysinfo_text}")
        (out / "sysinfo.txt").write_text(sysinfo_text + "\n")

        if full_storage:
            qemu.run_command("fs", prompt="[fs_view]", timeout=8.0)
            fslist_text = qemu.run_command("fslist", prompt="[fs_view]",
                                           timeout=8.0)
            if "HXBOOT" not in fslist_text:
                raise HarnessError(f"boot volume not listed\n{fslist_text}")
            dir_text = qemu.run_command("dir", prompt="[fs_view]", timeout=8.0)
            for name in ("HELLO", "SYSLOG", "SYSCFG"):
                if name not in dir_text:
                    raise HarnessError(f"dir missing {name!r}\n{dir_text}")
            type_text = qemu.run_command("type HELLO.TXT", prompt="[fs_view]",
                                         timeout=8.0)
            if "HelloX SMP gate" not in type_text:
                raise HarnessError(f"type HELLO.TXT unexpected\n{type_text}")
            qemu.run_command("copy HELLO.TXT HELLO2.TXT",
                             prompt="[fs_view]", timeout=15.0)
            qemu.run_command("del HELLO2.TXT", prompt="[fs_view]", timeout=15.0)
            qemu.run_command("exit", prompt="[hellox-cli]", timeout=8.0)
            print(f"[qemu/smp] {smp} CPU FAT32/IDE PIO shell operations OK")

        # Exercise repeated scheduling/IPI path and re-check counters.
        for repeat in range(2):
            stat_text = qemu.run_command("smpstat", prompt="[hellox-cli]",
                                         timeout=10.0)
            _rows, stat_block = parse_smpstat(stat_text, smp)
            with open(out / "smpstat.txt", "a") as stat_fp:
                stat_fp.write(f"\n--- repeat {repeat + 1} ---\n")
                stat_fp.write(stat_block + "\n")
            qemu.run_command("version", prompt="[hellox-cli]", timeout=8.0)
        time.sleep(0.5)
        if qemu.proc.poll() is not None:
            raise HarnessError(f"QEMU exited unexpectedly rc={qemu.proc.returncode}")
        (out / "final_screen.txt").write_text(qemu.screen_text() + "\n")

        session = "\n".join(qemu.history)
        for token in FORBIDDEN:
            if token in session:
                raise HarnessError(f"forbidden runtime output: {token!r}")
        print(f"[qemu/smp] {smp} CPU runtime/scheduler stability OK "
              f"(iter {iteration})")
    finally:
        if qemu is not None:
            qemu.close()
        boot_img.unlink(missing_ok=True)


def main():
    out_root = ROOT / "tests/out/qemu_smp"
    if out_root.exists():
        shutil.rmtree(out_root)
    out_root.mkdir(parents=True)

    matrix = [
        (2, 3, True),
        (4, 2, True),
        (8, 1, False),
    ]
    for smp, iterations, full_storage in matrix:
        for iteration in range(1, iterations + 1):
            print(f"[qemu/smp] Booting {smp} vCPU (iteration {iteration})...")
            run_one(smp, iteration, out_root,
                    full_storage and iteration == 1)
    print("[qemu/smp] PASS")


if __name__ == "__main__":
    try:
        main()
    except HarnessError as exc:
        print(f"[qemu/smp] FAIL: {exc}", file=sys.stderr)
        sys.exit(1)
