#!/usr/bin/env python3
"""Linux build/artifact sanity checks.

Verifies the ELF/raw image contract, boot assembly outputs, case-sensitive
path hygiene (so a Windows checkout is not broken), Makefile.am/VS project
references, and kernel include-path casing.
"""
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
KERNEL = ROOT / "kernel"

failures = []
checks = 0


def check(cond, msg):
    global checks
    checks += 1
    if not cond:
        failures.append(msg)
        print("FAIL:", msg)


def run(cmd, **kw):
    return subprocess.run(cmd, cwd=ROOT, check=True, text=True,
                          stdout=subprocess.PIPE, stderr=subprocess.STDOUT, **kw).stdout


def parse_symbols(elf):
    out = run(["nm", "-n", str(elf)])
    syms = {}
    for line in out.splitlines():
        parts = line.split()
        if len(parts) >= 3:
            try:
                addr = int(parts[0], 16)
            except ValueError:
                continue
            syms[parts[2]] = addr
    return syms


def parse_defines(path):
    text = path.read_text(errors="ignore")
    defs = {}
    for m in re.finditer(r"%define\s+(\w+)\s+([^\s;]+)", text, re.I):
        defs[m.group(1)] = m.group(2)
    for m in re.finditer(r"(\w+)\s+equ\s+(0x[0-9a-fA-F]+|\d+)", text):
        defs.setdefault(m.group(1), m.group(2))
    return defs


def to_int(s):
    return int(s, 0)


def main():
    elf = KERNEL / "kernel.elf"
    check(elf.is_file(), f"missing built kernel: {elf}")
    if not elf.is_file():
        report()
        return

    # ------------------------------------------------------------------
    # ELF / raw image contract
    # ------------------------------------------------------------------
    syms = parse_symbols(elf)
    for name in ("__OS_Entry", "__bss_start", "_end",
                 "SmpDiagShow", "__legacy_crit_lock"):
        check(name in syms, f"missing ELF symbol: {name}")
    entry = syms.get("__OS_Entry", 0)
    bss_start = syms.get("__bss_start", 0)
    end = syms.get("_end", 0)
    check(end > bss_start > 0, "invalid BSS symbol range")

    sections = run(["readelf", "-W", "-S", str(elf)])
    sec_addr = {}
    for line in sections.splitlines():
        m = re.match(r"\s*\[\s*\d+\]\s+(\S+)\s+\S+\s+([0-9a-fA-F]+)", line)
        if m:
            sec_addr[m.group(1)] = int(m.group(2), 16)
    check(sec_addr.get(".text") == 0x110000,
          f".text address is {sec_addr.get('.text', 0):#x}, expected 0x110000")
    for sec in (".text", ".rodata", ".data", ".bss"):
        if sec in sec_addr:
            check(sec_addr[sec] % 0x1000 == 0,
                  f"section {sec} not page aligned: {sec_addr[sec]:#x}")

    tmpdir = Path(tempfile.mkdtemp(prefix="hx-build-"))
    try:
        raw_path = tmpdir / "kernel.raw"
        run(["objcopy", "-O", "binary", str(elf), str(raw_path)])
        raw = raw_path.read_bytes()
        raw_len = len(raw)
        check(raw_len > 0, "objcopy produced empty raw image")

        # Entry stub at the very beginning of the raw image must jump to
        # __OS_Entry (miniker transfers control to physical 0x110000).
        check(len(raw) >= 5 and raw[0] == 0xE9,
              "raw image does not start with a near JMP entry stub")
        if len(raw) >= 5 and raw[0] == 0xE9:
            rel = struct.unpack("<i", raw[1:5])[0]
            target = 0x110000 + 5 + rel
            check(target == entry,
                  f"entry stub target {target:#x} != __OS_Entry {entry:#x}")

        bootsect_defs = parse_defines(KERNEL / "arch/x86/bootsect.asm")
        realinit_defs = parse_defines(KERNEL / "arch/x86/realinit.asm")
        rinit_len = to_int(bootsect_defs.get("DEF_RINIT_LEN", "0"))
        mast_len = to_int(bootsect_defs.get("DEF_MAST_LEN", "0"))
        mast_size = to_int(realinit_defs.get("con_mast_size", "0"))
        check(rinit_len == 8, f"DEF_RINIT_LEN={rinit_len}, expected 8 sectors")
        check(mast_len > 0, "cannot parse DEF_MAST_LEN from bootsect.asm")
        check(mast_size > 0, "cannot parse con_mast_size from realinit.asm")

        # The direct raw boot path has a hard real-mode limit; when the
        # kernel exceeds it, it must be booted through FAT32 + newldr.
        if raw_len <= mast_size:
            # Boot sector loads from LBA2 to physical 0x1000; master is placed
            # at physical 0x12000; therefore (rinit + mast) sectors must cover
            # 0x12000 - 0x1000 + raw_len bytes.
            need_bytes = (0x12000 - 0x1000) + raw_len
            need_sectors = (need_bytes + 511) // 512
            have_sectors = rinit_len + mast_len
            check(have_sectors >= need_sectors,
                  f"bootsect loads {have_sectors} sectors, needs {need_sectors}")
            print(f"kernel raw: {raw_len} bytes (raw direct limit {mast_size}, "
                  f"margin {mast_size - raw_len} bytes)")
            print(f"bootsect: {have_sectors} sectors loaded, "
                  f"{need_sectors} needed (margin {(have_sectors - need_sectors) * 512} bytes)")
        else:
            newldr_src = (KERNEL / "arch/x86/newldr.asm").read_text(errors="ignore")
            m = re.search(r"%define\s+__OSK_MAX_SIZE\s*\(\s*(0x[0-9a-fA-F]+)", newldr_src)
            check(m is not None, "cannot parse __OSK_MAX_SIZE from newldr.asm")
            newldr_max = int(m.group(1), 16) if m else 0
            check(raw_len <= newldr_max,
                  f"raw size {raw_len} exceeds newldr limit {newldr_max}")
            print(f"kernel raw: {raw_len} bytes (exceeds raw direct limit "
                  f"{mast_size}; FAT32/newldr required, margin "
                  f"{newldr_max - raw_len} bytes)")

        # ------------------------------------------------------------------
        # Boot assembly (shared and Windows paths)
        # ------------------------------------------------------------------
        nasm = shutil.which("nasm")
        check(nasm is not None, "nasm not found in PATH")
        if nasm is not None:
            files = [
                ("bootsect.asm", [], 512),
                ("realinit.asm", [], 4096),
                ("realinit.asm", ["-DHX_USE_NEW_LOADER"], 4096),
                ("miniker.asm", [], None),
                ("fat32bs.asm", [], 512),
                ("newldr.asm", [], None),
            ]
            outputs = {}
            for i, (name, flags, exact_size) in enumerate(files):
                out = tmpdir / f"asm_{i}.bin"
                run([nasm, "-f", "bin", *flags, str(KERNEL / "arch/x86" / name),
                     "-o", str(out)])
                data = out.read_bytes()
                key = (name, tuple(flags))
                outputs[key] = data
                if exact_size is not None:
                    check(len(data) == exact_size,
                          f"{name} {flags} size {len(data)} != {exact_size}")
                else:
                    check(0 < len(data) <= 0x10000,
                          f"{name} {flags} unexpected size {len(data)}")
            check(outputs[("realinit.asm", ())] !=
                  outputs[("realinit.asm", ("-DHX_USE_NEW_LOADER",))],
                  "realinit.asm direct/newldr variants are identical")

            # SMP static contract checks.
            apic_h = (KERNEL / "arch/x86/apic.h").read_text(errors="ignore")
            apic_vecs = {}
            for name in ("INTERRUPT_VECTOR_APICTMR",
                         "INTERRUPT_VECTOR_IPI_IS",
                         "INTERRUPT_VECTOR_IPI_TLBF"):
                m = re.search(rf"#define\s+{name}\s+(0x[0-9a-fA-F]+|\d+)",
                              apic_h)
                if m:
                    apic_vecs[name] = int(m.group(1), 0)
            check(len(apic_vecs) == 3,
                  f"cannot parse APIC vector defines: {apic_vecs}")
            if len(apic_vecs) == 3:
                for name, vec in apic_vecs.items():
                    check(not (0x20 <= vec <= 0x2F),
                          f"{name}=0x{vec:x} collides with legacy PIC vectors")
                check(len(set(apic_vecs.values())) == 3,
                      f"APIC vectors not distinct: {apic_vecs}")

            miniker_src = (KERNEL / "arch/x86/miniker.asm").read_text(
                errors="ignore")
            for sym in ("np_apic_tmr", "np_apic_ipi", "np_apic_tlb",
                        "gl_apic_int_stub"):
                check(sym in miniker_src,
                      f"miniker.asm missing APIC IDT stub symbol {sym}")

            idebase_src = (KERNEL / "drivers/x86/idebase.c").read_text(
                errors="ignore")
            check("BIOSReadSector(" not in idebase_src and
                  "BIOSWriteSector(" not in idebase_src,
                  "idebase.c still routes disk I/O through SMP-unsafe BIOS")
            check("ide_spin_lock" in idebase_src,
                  "idebase.c missing PIO spin lock")

            realinit_src = (KERNEL / "arch/x86/realinit.asm").read_text(
                errors="ignore")
            try:
                real_entry = realinit_src.index("__REALCODE_BEGIN:")
                bios_begin = realinit_src.index("__BIOS_BEGIN:", real_entry)
                real_block = realinit_src[real_entry:bios_begin]
                check("call __REINIT_8259_EX" not in real_block,
                      "real-mode BIOS agent still reprograms shared PIC")
                check("sti" not in real_block,
                      "real-mode BIOS agent enables interrupts")
                pm_begin = realinit_src.index("__PM_BEGIN:")
                mret = re.search(r"\bret\b[^\n]*Return to master",
                                 realinit_src[pm_begin:])
                pm_end = (pm_begin + mret.end() if mret
                          else pm_begin + 1200)
                ret_block = realinit_src[pm_begin:pm_end]
                check("np_init8259" not in ret_block and
                      "call ebx" not in ret_block,
                      "BIOS return path still reprograms shared PIC")
            except ValueError as exc:
                check(False, f"realinit.asm SMP structure check failed: {exc}")

            syn_mech = (KERNEL / "arch/x86/syn_mech.h").read_text(
                errors="ignore")
            check("__legacy_crit_lock" in syn_mech,
                  "syn_mech.h missing SMP legacy critical-section lock")
            smp_diag_h = (KERNEL / "include/smp_diag.h")
            check(smp_diag_h.is_file(), "missing smp_diag.h diagnostics header")
            shell_src = (KERNEL / "shell/shell.c").read_text(errors="ignore")
            check("smpstat" in shell_src and "SmpDiagShow" in shell_src,
                  "shell missing smpstat diagnostics command")

        # ------------------------------------------------------------------
        # Case-sensitive path hygiene
        # ------------------------------------------------------------------
        symlinks = [str(p.relative_to(ROOT)) for p in KERNEL.rglob("*") if p.is_symlink()]
        check(not symlinks, f"symlinks under kernel/: {symlinks[:5]}")

        try:
            tracked = subprocess.check_output(
                ["git", "ls-files", "-z"], cwd=ROOT).decode().split("\0")
            seen = {}
            for path in tracked:
                if not path:
                    continue
                low = path.lower()
                if low in seen and seen[low] != path:
                    check(False, f"case-only duplicate tracked paths: {seen[low]} / {path}")
                seen[low] = path
        except Exception as exc:
            check(False, f"git ls-files failed: {exc}")

        # Makefile.am sources must exist relative to their Makefile.am.
        bad_sources = []
        for mf in KERNEL.rglob("Makefile.am"):
            text = mf.read_text(errors="ignore")
            for m in re.finditer(r"_SOURCES\s*=\s*((?:[^\n\\]|\\\n)*)", text):
                block = m.group(1).replace("\\\n", " ")
                for line in block.splitlines():
                    line = line.split("#", 1)[0]
                    for tok in line.split():
                        tok = tok.strip()
                        if not tok or tok.startswith("$") or "=" in tok:
                            continue
                        if not tok.endswith((".c", ".C", ".h", ".H", ".S", ".s", ".asm")):
                            continue
                        if not (mf.parent / tok).exists():
                            bad_sources.append(f"{mf.relative_to(ROOT)}:{tok}")
        check(not bad_sources, f"missing Makefile.am sources: {bad_sources[:10]}")

        # VS project source/header references must resolve (case-insensitive).
        legacy_missing = {"dispaly\\BIOSVGA.H"}
        missing_vs = []
        for proj in (KERNEL / "master.vcxproj", KERNEL / "master.vcxproj.filters"):
            text = proj.read_text(encoding="utf-8-sig", errors="ignore")
            for kind, val in re.findall(
                    r"<(ClCompile|ClInclude)\s+Include=\"([^\"]+)\"", text):
                rel = val.replace("\\", "/")
                p = KERNEL / rel
                if p.exists():
                    continue
                parent = p.parent
                base = p.name.lower()
                if parent.is_dir() and any(n.lower() == base for n in os.listdir(parent)):
                    continue
                if val not in legacy_missing:
                    missing_vs.append(f"{proj.name}:{val}")
        check(not missing_vs, f"missing VS project references: {missing_vs[:10]}")

        # Kernel #include casing and path separators.
        all_files = [p for p in KERNEL.rglob("*") if p.is_file()]
        files_lower = {p.name.lower() for p in all_files}
        dirs_lower = {p.name.lower() for p in KERNEL.rglob("*") if p.is_dir()}
        include_re = re.compile(
            r"^[ \t]*#[ \t]*include[ \t]*[<\"]([^>\"]+)[>\"]")
        bad_includes = []
        for p in all_files:
            if p.suffix not in (".c", ".C", ".h", ".H"):
                continue
            data = p.read_bytes()
            for lineno, raw_line in enumerate(data.splitlines(), 1):
                line = raw_line.decode("latin-1")
                m = include_re.match(line)
                if not m:
                    continue
                inc = m.group(1)
                if "\\" in inc:
                    bad_includes.append(
                        f"{p.relative_to(ROOT)}:{lineno}: backslash include {inc}")
                    continue
                parts = inc.split("/")
                for comp in parts:
                    low = comp.lower()
                    if comp == low:
                        continue
                    if comp in (".", ".."):
                        continue
                    if (low in files_lower) or (low in dirs_lower):
                        bad_includes.append(
                            f"{p.relative_to(ROOT)}:{lineno}: case mismatch {inc}")
                        break
        check(not bad_includes, f"include case/separator issues: {bad_includes[:10]}")
    finally:
        shutil.rmtree(tmpdir, ignore_errors=True)

    report()


def report():
    print(f"Build checks: {checks} checks, {len(failures)} failure(s)")
    if failures:
        sys.exit(1)


if __name__ == "__main__":
    main()
