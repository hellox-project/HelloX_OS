# HelloX Linux-side tests

Suites:

| Suite | Script | What it covers |
|---|---|---|
| Build & host tests | `tests/run_build_tests.sh` | Linux build, ELF/raw image contract, raw direct vs FAT32/newldr size limits, boot asm assembly (including both `realinit.asm` modes), case-sensitive path/VS-project/include hygiene, and host-side unit tests for `types.c`, `memory.c`, `string.c`, `ctype.c`, `atox.c`, `rand.c`, `cJSON`, `wildcard.c`, `regexp.c`, `rdxtree.c`. |
| Static verification | `tests/static/run_static_checks.py` | GCC `-fanalyzer` on critical parser/storage/loader/usb/ssh modules, full `-fstack-usage` build and stack report, dynamic-allocation and unsafe-string API inventory, plus SMP static invariants (APIC vectors outside the PIC range with dedicated IDT stubs, protected-mode IDE PIO without BIOS disk services, no PIC reprogramming on the BIOS agent paths, SMP legacy lock, 4K/FBL allocator locks, `smpstat`) under `tests/out/static/`. Rebuilds the normal kernel afterwards. |
| Host sanitizer + fuzz | `tests/host/run_sanitizer_fuzz.sh` | Rebuilds host unit tests with 32-bit ASan/UBSan (leak detection enabled), then runs a deterministic parser mutation fuzz loop (cJSON/wildcard/regexp), cJSON allocator-failure injection, and deep-nesting rejection checks. |
| QEMU integration tests | `tests/run_qemu_tests.sh` | Headless QEMU tests using the FAT32/newldr boot chain (the GCC kernel now includes USB/SSH and exceeds the raw direct-boot size limit): boot smoke test (drivers, keyboard, shell `help`/`version`), FAT32/newldr boot chain (`fat32bs` + `realinit -DHX_USE_NEW_LOADER` + `newldr`), FAT32/AHCI storage (`fs` shell app dir/type/md/rd/copy/del + 200 KB multi-cluster copy verification from host), syslog retry fallback when the boot volume has no SYSLOG directory, USB scenario (QEMU EHCI + USB keyboard enumeration and `USB_Kbd` driver load), network scenario (QEMU e1000 + lwIP interface registration, static IPv4 configuration and ping path, SSH shell command present), deterministic boot with `-icount` + fixed RTC, blkdebug block I/O error injection, boot/tick timing/perf measurements, and the SMP gate (`test_smp.py`: 2/4/8 vCPU boot barrier, `smpstat` per-CPU counters, FAT32/IDE PIO shell operations and repeated scheduling checks with forbidden-output detection). |
| In-kernel self-tests | `tests/run_selftest.sh` | Builds a temporary kernel with `HX_KERNEL_SELFTEST`, boots it via the FAT32/newldr path under both `-smp 1` and `-smp 2`, reports through QEMU `isa-debugcon` (port `0xE9`) and exits via `isa-debug-exit` (port `0x501`). Covers BSS zeroing, memory primitives, `KMemAlloc/KMemFree`, `VirtualAlloc/VirtualFree`, event/mutex/semaphore, sleep/tick, and FAT32 file create/write/read/delete via KAPI. Fails if either the UP or SMP2 run reports any failed check. Restores the normal kernel build afterwards. |
| Windows-built kernel boot (optional) | `tests/qemu/test_windows_kernel_boot.py` | Takes an MSVC `Release\|Win32` `master.dll` via argument or `HX_WIN_MASTER_DLL`, applies the `tools/process` 8-byte jump header, boots it via FAT32/newldr with an AHCI FAT32 data disk, and verifies drivers, shell commands, `fs` copy/delete, and syslog. Not part of `run_qemu_tests.sh` because it needs a Windows build artifact. |

Run everything:

```bash
./tests/run_all.sh
```

Or individually:

```bash
./tests/run_build_tests.sh
./tests/host/run_sanitizer_fuzz.sh
./tests/run_qemu_tests.sh
./tests/run_selftest.sh
PYTHONDONTWRITEBYTECODE=1 python3 tests/static/run_static_checks.py
```

Optional Windows-built kernel boot test:

```bash
PYTHONDONTWRITEBYTECODE=1 python3 tests/qemu/test_windows_kernel_boot.py /path/to/master.dll
```

## Requirements

- `gcc` with 32-bit multilib (`-m32`), `make`
- `nasm`, binutils (`objcopy`, `nm`, `readelf`)
- `python3`
- For QEMU tests: `qemu-system-i386` and `mtools` (`mformat`, `mmd`, `mdir`, `mcopy`)

QEMU tests run with `-accel tcg` and `-m 128`; no host KVM access is required.
Artifacts and logs are written under `tests/out/` (ignored by Git).

## SMP diagnostics

The kernel keeps per-CPU SMP diagnostics (`kernel/include/smp_diag.h`,
`kernel/arch/x86/smpx86.c`) showing boot stage, online state, interrupt,
timer, IPI, schedule and exception counters, spin contention/timeouts, AP
boot timeouts and the last exception.  At the shell, run:

```text
smpstat
```

`tests/qemu/test_smp.py` requires every CPU to reach `online=1 stage=6`,
non-zero interrupt/timer/schedule counters, zero exceptions/timeouts, and
no `INIT ERROR`/`Fault Error`/`Exception`/`BUG:`/`SMP ERROR`/`Unhandled
interrupt`/`Triple fault` output.
