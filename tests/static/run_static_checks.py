#!/usr/bin/env python3
"""Static verification checks for the kernel.

1. GCC -fanalyzer on critical parsing / storage / loader / network modules.
2. Full kernel rebuild with -fstack-usage, summarize stack usage and flag
   dynamic/unbounded frame functions; restore the normal kernel build.
3. Simple dynamic-memory/unsafe-string-API inventory for review.

Reports are written under tests/out/static/.
"""
import os
import re
import shutil
import subprocess
import sys
from collections import Counter
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
KERNEL = ROOT / "kernel"
OUT = ROOT / "tests/out/static"
NPROC = max(1, os.cpu_count() or 1)

COMMON_CFLAGS = [
    "-m32", "-std=gnu99", "-O1", "-fno-builtin", "-fno-stack-protector",
    "-fno-pie", "-fno-strict-aliasing", "-fno-asynchronous-unwind-tables",
    "-D__GCC__", "-D_POSIX_", "-D_M_IX86", "-DMEM_LIBC_MALLOC",
    "-DHAVE_CONFIG_H",
    f"-I{KERNEL / 'include'}", f"-I{KERNEL / 'config'}",
    f"-I{KERNEL / 'lib/sys'}", f"-I{KERNEL / 'lib'}",
    f"-I{KERNEL / 'usb'}", f"-I{KERNEL / 'syscall'}",
    f"-I{KERNEL / 'netcore'}", f"-I{KERNEL / 'network'}",
    f"-I{KERNEL / 'fs'}", f"-I{KERNEL / 'arch/x86'}",
    f"-I{KERNEL / 'drivers/x86'}",
    "-Wno-endif-labels", "-Wno-ignored-qualifiers",
    "-Wno-unused-parameter", "-Wno-unused-variable",
    "-Wno-parentheses", "-Wno-shift-overflow",
]

ANALYZE_SOURCES = [
    "kernel/lib/memory.c",
    "kernel/lib/string.c",
    "kernel/lib/wildcard.c",
    "kernel/lib/regexp.c",
    "kernel/lib/rdxtree.c",
    "kernel/lib/cjson/cjson.c",
    "kernel/fs/fat32.c",
    "kernel/fs/fatmgr.c",
    "kernel/fs/fat322.c",
    "kernel/netcore/cfgload.c",
    "kernel/netcore/dhcp_srv/dhcp_srv.c",
    "kernel/appldr/apploader_pe.c",
    "kernel/appldr/apploader_elf.c",
    "kernel/ssh/ssh_pkt.c",
    "kernel/ssh/sshsha.c",
    "kernel/usb/usb.c",
    "kernel/usb/usb_storage.c",
]


def run(cmd, cwd=ROOT, timeout=None):
    return subprocess.run(cmd, cwd=cwd, text=True, errors="replace",
                          stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                          timeout=timeout)


def analyzer_check():
    print("[static] Running GCC -fanalyzer on critical sources...")
    logs = OUT / "analyzer"
    logs.mkdir(parents=True, exist_ok=True)
    tmp_obj = OUT / "analyzer.o"
    total_warnings = 0
    warning_types = Counter()
    per_file = []

    for rel in ANALYZE_SOURCES:
        src = ROOT / rel
        if not src.is_file():
            print(f"[static] skip missing {rel}")
            continue
        cmd = ["gcc", *COMMON_CFLAGS, "-fanalyzer", "-Wall", "-Wextra",
               "-c", rel, "-o", str(tmp_obj)]
        try:
            r = run(cmd, timeout=120)
            output = r.stdout
            rc = r.returncode
        except subprocess.TimeoutExpired as exc:
            output = (exc.stdout or "") + "\nTIMEOUT after 120s\n"
            rc = -1
        log_path = logs / (rel.replace("/", "_") + ".log")
        log_path.write_text(output, errors="replace")
        warnings = []
        for line in output.splitlines():
            m = re.search(r"\[(-W[^\]]+)\]", line)
            if "warning:" in line:
                warnings.append(line)
                if m:
                    warning_types[m.group(1)] += 1
        total_warnings += len(warnings)
        per_file.append((rel, len(warnings), rc))
        print(f"[static] analyzer {rel}: {len(warnings)} warning(s), rc={rc}")

    tmp_obj.unlink(missing_ok=True)
    summary = []
    summary.append(f"analyzed files: {len(per_file)}")
    summary.append(f"total analyzer warnings: {total_warnings}")
    for kind, count in warning_types.most_common():
        summary.append(f"  {kind}: {count}")
    summary.append("per-file warning counts:")
    for rel, count, rc in per_file:
        summary.append(f"  {count:4d}  rc={rc}  {rel}")
    (OUT / "analyzer_summary.txt").write_text("\n".join(summary) + "\n")
    print("\n".join(summary[:20]))
    return total_warnings


def parse_su_files():
    entries = []
    for p in KERNEL.rglob("*.su"):
        try:
            text = p.read_text(errors="ignore")
        except OSError:
            continue
        for line in text.splitlines():
            parts = line.split("\t")
            if len(parts) != 3:
                continue
            loc, size_s, kind = parts
            try:
                size = int(size_s)
            except ValueError:
                continue
            fields = loc.split(":")
            func = ":".join(fields[3:]) if len(fields) > 3 else loc
            entries.append((size, kind, func, loc))
    return entries


def stack_usage_check():
    print("[static] Rebuilding kernel with -fstack-usage...")
    r = run(["make", "-C", "kernel", "clean"])
    if r.returncode != 0:
        print(r.stdout[-2000:])
        raise RuntimeError("make clean failed")
    r = run(["make", "-C", "kernel", f"-j{NPROC}", "HX_SELFTEST_CFLAGS=-fstack-usage"])
    if r.returncode != 0:
        print(r.stdout[-4000:])
        raise RuntimeError("stack-usage build failed")
    entries = parse_su_files()
    # Remove .su artifacts before restoring the normal build.
    for p in KERNEL.rglob("*.su"):
        p.unlink(missing_ok=True)
    try:
        print("[static] Restoring normal kernel build...")
        run(["make", "-C", "kernel", "clean"])
        r = run(["make", "-C", "kernel", f"-j{NPROC}"])
        if r.returncode != 0:
            print(r.stdout[-4000:])
            raise RuntimeError("normal rebuild failed")
    except Exception as exc:
        print(f"[static] WARNING: normal rebuild issue: {exc}")

    kinds = Counter(kind for _, kind, _, _ in entries)
    entries_sorted = sorted(entries, key=lambda e: e[0], reverse=True)
    lines = []
    lines.append(f"functions with stack usage info: {len(entries)}")
    lines.append("frame kinds: " + ", ".join(
        f"{k}={v}" for k, v in kinds.most_common()))
    lines.append("top 25 functions by frame size:")
    for size, kind, func, loc in entries_sorted[:25]:
        lines.append(f"  {size:6d}  {kind:18s} {func}  ({loc})")
    unbounded = [e for e in entries if "unbounded" in e[1]]
    lines.append(f"dynamic/unbounded frame functions: {len(unbounded)}")
    for size, kind, func, loc in sorted(unbounded, key=lambda e: e[0], reverse=True)[:25]:
        lines.append(f"  {size:6d}  {kind:18s} {func}  ({loc})")
    large = [e for e in entries if e[0] >= 4096]
    lines.append(f"functions with frame >= 4096 bytes: {len(large)}")
    for size, kind, func, loc in sorted(large, key=lambda e: e[0], reverse=True)[:25]:
        lines.append(f"  {size:6d}  {kind:18s} {func}  ({loc})")
    report = "\n".join(lines) + "\n"
    (OUT / "stack_usage.txt").write_text(report)
    print("\n".join(lines[:35]))
    return len(entries), len(unbounded), len(large)


def inventory_check():
    print("[static] Counting dynamic-allocation and bounded-string API usage...")
    patterns = {
        "dynamic_alloc": re.compile(r"\b(_hx_malloc|_hx_calloc|_hx_realloc|malloc|calloc|realloc)\s*\("),
        "strcpy_strcat": re.compile(r"\b(strcpy|strcat|sprintf|vsprintf)\s*\("),
        "bounded_copy": re.compile(r"\b(strncpy|strncat|snprintf|memcpy|memmove)\s*\("),
    }
    counts = {name: Counter() for name in patterns}
    for p in KERNEL.rglob("*"):
        if p.suffix.lower() not in (".c", ".h"):
            continue
        try:
            text = p.read_text(encoding="latin-1")
        except OSError:
            continue
        rel = p.relative_to(ROOT).as_posix()
        for name, rx in patterns.items():
            n = len(rx.findall(text))
            if n:
                counts[name][rel] = n
    lines = []
    for name, counter in counts.items():
        total = sum(counter.values())
        lines.append(f"{name}: total={total} files={len(counter)}")
        for rel, n in counter.most_common(12):
            lines.append(f"  {n:4d}  {rel}")
    (OUT / "api_inventory.txt").write_text("\n".join(lines) + "\n")
    print("\n".join(lines[:20]))


def smp_static_check():
    """Verify the invariants that keep SMP builds safe and diagnosable."""
    print("[static] Checking SMP static invariants...")
    findings = []

    def need(cond, msg):
        if not cond:
            findings.append(msg)

    apic_h = (KERNEL / "arch/x86/apic.h").read_text(errors="ignore")
    vectors = {}
    for name in ("INTERRUPT_VECTOR_APICTMR", "INTERRUPT_VECTOR_IPI_IS",
                 "INTERRUPT_VECTOR_IPI_TLBF"):
        m = re.search(rf"#define\s+{name}\s+(0x[0-9a-fA-F]+|\d+)", apic_h)
        if m:
            vectors[name] = int(m.group(1), 0)
    need(len(vectors) == 3, f"APIC vectors parse failed: {vectors}")
    for name, vec in vectors.items():
        need(not (0x20 <= vec <= 0x2F), f"{name}=0x{vec:x} overlaps PIC")
    need(len(set(vectors.values())) == len(vectors),
         f"APIC vectors not distinct: {vectors}")

    miniker = (KERNEL / "arch/x86/miniker.asm").read_text(errors="ignore")
    for sym in ("np_apic_tmr", "np_apic_ipi", "np_apic_tlb",
                "gl_apic_int_stub"):
        need(sym in miniker, f"miniker.asm missing {sym}")
    need("times 60 dd np_inth_tmp" in miniker,
         "miniker.asm IDT table split for vectors 0x40..0x42 missing")

    idebase = (KERNEL / "drivers/x86/idebase.c").read_text(errors="ignore")
    need("BIOSReadSector(" not in idebase and
         "BIOSWriteSector(" not in idebase,
         "idebase.c still calls BIOS disk services")
    need("ide_spin_lock" in idebase, "idebase.c IDE PIO lock missing")

    realinit = (KERNEL / "arch/x86/realinit.asm").read_text(errors="ignore")
    try:
        start = realinit.index("__REALCODE_BEGIN:")
        end = realinit.index("__BIOS_BEGIN:", start)
        block = realinit[start:end]
        need("call __REINIT_8259_EX" not in block,
             "BIOS agent still calls __REINIT_8259_EX")
        need("sti" not in block, "BIOS agent enables interrupts")
        pm = realinit.index("__PM_BEGIN:")
        mret = re.search(r"\bret\b[^\n]*Return to master",
                         realinit[pm:])
        pm_end = pm + mret.end() if mret else pm + 1200
        ret_block = realinit[pm:pm_end]
        need("np_init8259" not in ret_block and
             not re.search(r"\bcall\s+ebx\b", ret_block),
             "BIOS return path still reprograms shared PIC")
    except ValueError as exc:
        findings.append(f"realinit.asm layout check failed: {exc}")

    syn = (KERNEL / "arch/x86/syn_mech.h").read_text(errors="ignore")
    need("__legacy_crit_lock" in syn,
         "legacy SMP critical section lock missing")
    need("__ENTER_CRITICAL_SECTION_UP(NULL,dwFlags)" not in
         syn.split("#else", 1)[0],
         "legacy critical section still aliases UP path under SMP")

    kmem = (KERNEL / "kernel/kmemmgr.c").read_text(errors="ignore")
    need("g_4kPoolSpinLock" in kmem, "4K allocator lock missing")
    fbl = (KERNEL / "kernel/mem_fbl.c").read_text(errors="ignore")
    need("ReleaseAndCombine(pControlBlock, lpBuffer);" in fbl,
         "FBL free path changed unexpectedly")

    shell = (KERNEL / "shell/shell.c").read_text(errors="ignore")
    need("smpstat" in shell and "SmpDiagShow" in shell,
         "smpstat shell diagnostics command missing")

    out_lines = ["SMP static checks: " +
                 ("PASS" if not findings else "FAIL")]
    out_lines.extend(f"  FAIL: {f}" for f in findings)
    (OUT / "smp_static.txt").write_text("\n".join(out_lines) + "\n")
    print("\n".join(out_lines))
    if findings:
        raise RuntimeError("SMP static invariants failed: " +
                           "; ".join(findings[:5]))


def main():
    if OUT.exists():
        shutil.rmtree(OUT)
    OUT.mkdir(parents=True)
    analyzer_warnings = analyzer_check()
    nfuncs, unbounded, large = stack_usage_check()
    inventory_check()
    smp_static_check()
    print(f"[static] SUMMARY: analyzer_warnings={analyzer_warnings}, "
          f"stack_functions={nfuncs}, dynamic_unbounded={unbounded}, "
          f"frames_ge_4k={large}")
    (OUT / "SUMMARY.txt").write_text(
        f"analyzer_warnings={analyzer_warnings}\n"
        f"stack_functions={nfuncs}\n"
        f"dynamic_unbounded={unbounded}\n"
        f"frames_ge_4k={large}\n")


if __name__ == "__main__":
    try:
        main()
    except Exception as exc:
        print(f"[static] FAIL: {exc}", file=sys.stderr)
        sys.exit(1)
