"""Helpers for building bootable HelloX images and driving QEMU headlessly.

Uses QEMU's human monitor (HMP) over a unix socket:
  * sendkey        -> inject keyboard input
  * pmemsave       -> dump the VGA text buffer at 0xB8000 and assert on it
"""
import os
import re
import select
import shutil
import socket
import struct
import subprocess
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
KERNEL = ROOT / "kernel"
VGA_ADDR = 0xB8000
VGA_SIZE = 80 * 25 * 2


class HarnessError(RuntimeError):
    pass


def require_tool(name):
    path = shutil.which(name)
    if not path:
        raise HarnessError(f"required tool not found in PATH: {name}")
    return path


def run(cmd, cwd=ROOT):
    return subprocess.run(cmd, cwd=cwd, check=True, text=True,
                          stdout=subprocess.PIPE, stderr=subprocess.STDOUT).stdout


def build_raw_image(workdir):
    """Build the direct-boot raw disk image consumed by bootsect.asm.

    Layout (matching realinit.asm direct boot path):
      sector 0      : bootsect (512 B)
      sector 1      : padding (512 B)
      phys 0x1000   : realinit.bin (4 KiB, 8 sectors)
      phys 0x2000   : miniker.bin padded to 64 KiB
      phys 0x12000  : master raw image (objcopy -O binary kernel.elf)
    """
    require_tool("nasm")
    require_tool("objcopy")
    workdir = Path(workdir)
    workdir.mkdir(parents=True, exist_ok=True)

    bootsect = workdir / "bootsect.bin"
    realinit = workdir / "realinit.bin"
    miniker = workdir / "miniker.bin"
    raw = workdir / "kernel.raw"

    run(["nasm", "-f", "bin", str(KERNEL / "arch/x86/bootsect.asm"),
         "-o", str(bootsect)])
    run(["nasm", "-f", "bin", str(KERNEL / "arch/x86/realinit.asm"),
         "-o", str(realinit)])
    run(["nasm", "-f", "bin", str(KERNEL / "arch/x86/miniker.asm"),
         "-o", str(miniker)])
    elf = KERNEL / "kernel.elf"
    if not elf.is_file():
        raise HarnessError(f"kernel ELF not built: {elf}")
    run(["objcopy", "-O", "binary", str(elf), str(raw)])

    bootsect_data = bootsect.read_bytes()
    realinit_data = realinit.read_bytes()
    miniker_data = miniker.read_bytes()
    raw_data = raw.read_bytes()

    if len(bootsect_data) != 512:
        raise HarnessError(f"bootsect size {len(bootsect_data)} != 512")
    if len(realinit_data) != 4096:
        raise HarnessError(f"realinit size {len(realinit_data)} != 4096")
    if len(miniker_data) > 0x10000:
        raise HarnessError(f"miniker too large: {len(miniker_data)}")

    img = bytearray()
    img += bootsect_data
    img += b"\0" * 512
    img += realinit_data
    assert len(img) == 0x1400
    img += miniker_data
    img += b"\0" * (0x10000 - len(miniker_data))
    assert len(img) == 0x11400
    img += raw_data
    if len(img) % 512:
        img += b"\0" * (512 - len(img) % 512)

    # bootsect.asm loads a fixed (DEF_RINIT_LEN + DEF_MAST_LEN) sectors
    # starting at LBA 2; pad the disk image so QEMU can satisfy the whole
    # read when the kernel raw image is smaller than the load window.
    bootsect_src = (KERNEL / "arch/x86/bootsect.asm").read_text(errors="ignore")
    rinit_len = int(re.search(r"%define\s+DEF_RINIT_LEN\s+(\d+)", bootsect_src).group(1))
    mast_len = int(re.search(r"%define\s+DEF_MAST_LEN\s+(\d+)", bootsect_src).group(1))
    min_disk_bytes = (2 + rinit_len + mast_len) * 512
    if len(img) < min_disk_bytes:
        img += b"\0" * (min_disk_bytes - len(img))

    img_path = workdir / "boot.img"
    img_path.write_bytes(img)
    return img_path, len(raw_data)


def _create_fat32_partition(part, dirs=(), files=None, label="HEXDATA"):
    """Create a 64 MiB FAT32 volume image, optionally seeded with dirs/files."""
    for tool in ("mformat", "mmd", "mcopy"):
        require_tool(tool)
    part = Path(part)
    part_size = 64 * 1024 * 1024
    with open(part, "wb") as fp:
        fp.truncate(part_size)

    run(["mformat", "-i", str(part), "-F", "-v", label, "::"])
    if dirs:
        run(["mmd", "-i", str(part)] + [f"::/{d}" for d in dirs])
    if files:
        for dst, src in files.items():
            run(["mcopy", "-o", "-i", str(part), str(src), f"::/{dst}"])
    return part_size


def _wrap_mbr_disk(path, part, part_size, mbr_code=None):
    """Wrap a FAT32 volume in an MBR disk with an active 0x0C partition."""
    start_lba = 2048
    sectors = part_size // 512
    if mbr_code is None:
        mbr = bytearray(512)
    else:
        mbr = bytearray(mbr_code)
        if len(mbr) != 512:
            raise HarnessError(f"MBR boot code must be 512 bytes, got {len(mbr)}")
    entry = bytearray(16)
    entry[0] = 0x80
    entry[1:4] = b"\xfe\xff\xff"
    entry[4] = 0x0C
    entry[5:8] = b"\xfe\xff\xff"
    entry[8:12] = struct.pack("<I", start_lba)
    entry[12:16] = struct.pack("<I", sectors)
    mbr[446:462] = entry
    mbr[510:512] = b"\x55\xaa"

    path = Path(path)
    with open(path, "wb") as out:
        out.write(mbr)
        out.truncate(start_lba * 512)
        out.seek(start_lba * 512)
        with open(part, "rb") as src:
            shutil.copyfileobj(src, out)
    return path, start_lba


def make_fat32_disk(path, workdir, dirs=("SYSLOG", "SYSCFG"), files=None,
                    label="HEXDATA"):
    """Create an MBR disk with one active FAT32 partition (C: for the kernel)."""
    require_tool("mdir")
    workdir = Path(workdir)
    part = workdir / "fatpart.img"
    part_size = _create_fat32_partition(part, dirs=dirs, files=files,
                                        label=label)
    result = _wrap_mbr_disk(path, part, part_size)
    part.unlink(missing_ok=True)
    return result


def convert_pe_master(dll_path, raw_path):
    """Convert a PE master image using tools/process's 8-byte jump header.

    process writes:
      offset 0..2 : 90 90 90
      offset 3    : E9 (jmp rel32)
      offset 4..7 : AddressOfEntryPoint - 8 (little endian)
    over the first 8 bytes of the image without changing its size.
    """
    data = bytearray(Path(dll_path).read_bytes())
    if len(data) < 0x40 or data[:2] != b"MZ":
        raise HarnessError(f"not a MZ/PE file: {dll_path}")
    e_lfanew = struct.unpack_from("<I", data, 0x3C)[0]
    if data[e_lfanew:e_lfanew + 4] != b"PE\0\0":
        raise HarnessError(f"missing PE signature: {dll_path}")
    opt = e_lfanew + 24
    magic = struct.unpack_from("<H", data, opt)[0]
    if magic != 0x10B:
        raise HarnessError(f"expected PE32 optional header, got 0x{magic:04x}")
    entry = struct.unpack_from("<I", data, opt + 16)[0]
    section_alignment = struct.unpack_from("<I", data, opt + 32)[0]
    file_alignment = struct.unpack_from("<I", data, opt + 36)[0]
    image_base = struct.unpack_from("<I", data, opt + 28)[0]
    size_of_image = struct.unpack_from("<I", data, opt + 56)[0]
    if section_alignment != file_alignment:
        raise HarnessError(
            f"PE file is not a flat image: SectionAlignment=0x{section_alignment:x} "
            f"FileAlignment=0x{file_alignment:x}")
    if len(data) != size_of_image:
        raise HarnessError(
            f"PE size 0x{len(data):x} != SizeOfImage 0x{size_of_image:x}")
    if entry < 8:
        raise HarnessError(f"invalid entry point 0x{entry:x}")
    struct.pack_into("<BBBBI", data, 0, 0x90, 0x90, 0x90, 0xE9, entry - 8)
    out = Path(raw_path)
    out.write_bytes(data)
    return {
        "entry": entry,
        "image_base": image_base,
        "size": len(data),
        "section_alignment": section_alignment,
        "file_alignment": file_alignment,
    }


def make_newldr_boot_disk(path, workdir, oskernl_path=None,
                          dirs=("SYSLOG", "SYSCFG"), label="HXBOOT",
                          files=None):
    """Build a FAT32 boot disk for the Windows-shared newldr boot chain.

    Layout:
      MBR sector   : fat32bs.asm boot code + active FAT32 partition entry
      FAT32 root   : OSLOADR.BIN = realinit(newldr mode) + miniker(64K slot)
                                  + newldr, and OSKERNL.BIN = kernel raw image
    If oskernl_path is given, that raw image is used instead of objcopy(kernel.elf).
    """
    require_tool("nasm")
    workdir = Path(workdir)
    workdir.mkdir(parents=True, exist_ok=True)

    realinit = workdir / "realinit_newldr.bin"
    miniker = workdir / "miniker_newldr.bin"
    newldr = workdir / "newldr.bin"
    fat32bs = workdir / "fat32bs.bin"

    run(["nasm", "-f", "bin", "-DHX_USE_NEW_LOADER",
         str(KERNEL / "arch/x86/realinit.asm"), "-o", str(realinit)])
    run(["nasm", "-f", "bin", str(KERNEL / "arch/x86/miniker.asm"),
         "-o", str(miniker)])
    run(["nasm", "-f", "bin", str(KERNEL / "arch/x86/newldr.asm"),
         "-o", str(newldr)])
    run(["nasm", "-f", "bin", str(KERNEL / "arch/x86/fat32bs.asm"),
         "-o", str(fat32bs)])
    if oskernl_path is not None:
        oskernl = Path(oskernl_path)
        if not oskernl.is_file():
            raise HarnessError(f"OSKERNL image not found: {oskernl}")
    else:
        require_tool("objcopy")
        oskernl = workdir / "oskernl.bin"
        elf = KERNEL / "kernel.elf"
        if not elf.is_file():
            raise HarnessError(f"kernel ELF not built: {elf}")
        run(["objcopy", "-O", "binary", str(elf), str(oskernl)])

    ri = realinit.read_bytes()
    mi = miniker.read_bytes()
    nl = newldr.read_bytes()
    if len(ri) != 4096:
        raise HarnessError(f"realinit size {len(ri)} != 4096")
    if len(mi) > 0x10000:
        raise HarnessError(f"miniker too large: {len(mi)}")

    osloadr = bytearray()
    osloadr += ri
    osloadr += mi
    if len(osloadr) > 0x11000:
        raise HarnessError("miniker overlaps newldr slot")
    osloadr += b"\0" * (0x11000 - len(osloadr))
    osloadr += nl
    osloadr_path = workdir / "osloadr.bin"
    osloadr_path.write_bytes(osloadr)

    part = workdir / "fatpart_newldr.img"
    boot_files = {"OSLOADR.BIN": osloadr_path, "OSKERNL.BIN": oskernl}
    if files:
        boot_files.update(files)
    part_size = _create_fat32_partition(
        part,
        dirs=dirs,
        files=boot_files,
        label=label,
    )
    mbr_code = fat32bs.read_bytes()
    result = _wrap_mbr_disk(path, part, part_size, mbr_code=mbr_code)
    part.unlink(missing_ok=True)
    return result


def fat32_offset(start_lba):
    return start_lba * 512


def mtools_list(image, offset, path):
    out = run(["mdir", "-b", "-i", f"{image}@@{offset}", path])
    entries = []
    for line in out.splitlines():
        line = line.strip()
        if not line:
            continue
        # mdir -b prints paths like ::/SYSLOG/000000.LOG
        path_part = line.replace("\\", "/").rstrip("/")
        name = path_part.rsplit("/", 1)[-1]
        if name and name not in (".", ".."):
            entries.append(name)
    return entries


def mtools_extract(image, offset, mpath, dest):
    run(["mcopy", "-o", "-i", f"{image}@@{offset}", mpath, str(dest)])
    return Path(dest)


def wait_for_boot_background(qemu, timeout=6.0):
    """Wait for the delayed PPPoE startup config probe output if present.

    oemgr.c sleeps 1s before probing C:\\SYSCFG\\PPPOE.CFG and prints a
    failure line when it is missing.  If that background print lands while
    the shell is reading keyboard input it can shift the console cursor and
    corrupt the command line.  Wait for the probe before clearing the screen
    and issuing commands.
    """
    try:
        qemu.wait_for_history(
            lambda h: "[GetSavedConfig]" in h,
            timeout=timeout, desc="background PPPoE config probe")
    except HarnessError:
        pass


class QemuMachine:
    def __init__(self, boot_img, data_img=None, workdir=None,
                 mem_mb=128, accel="tcg", boot_timeout=30.0, extra_args=None):
        self.qemu = require_tool("qemu-system-i386")
        self.workdir = Path(workdir)
        self.workdir.mkdir(parents=True, exist_ok=True)
        self.boot_img = Path(boot_img)
        self.data_img = Path(data_img) if data_img is not None else None
        self.sock_path = self.workdir / "monitor.sock"
        self.log_path = self.workdir / "qemu.log"
        self.dump_path = self.workdir / "vga.bin"
        self.history = []
        if self.sock_path.exists():
            self.sock_path.unlink()

        args = [
            self.qemu,
            "-accel", accel,
            "-m", str(mem_mb),
            "-drive", f"file={self.boot_img},format=raw,if=ide,index=0,media=disk",
            "-boot", "c",
            "-display", "none",
            "-serial", "null",
            "-monitor", f"unix:{self.sock_path},server,nowait",
            "-no-reboot",
            "-no-shutdown",
        ]
        if self.data_img is not None:
            args += [
                "-device", "ich9-ahci,id=ahci",
                "-drive", f"file={self.data_img},format=raw,if=none,id=ahci_disk,cache=writethrough",
                "-device", "ide-hd,drive=ahci_disk,bus=ahci.0",
            ]
        if extra_args:
            args += list(extra_args)
        self.log_fp = open(self.log_path, "wb")
        self.proc = subprocess.Popen(args, cwd=ROOT,
                                     stdin=subprocess.DEVNULL,
                                     stdout=self.log_fp,
                                     stderr=subprocess.STDOUT)

        deadline = time.time() + 10.0
        while time.time() < deadline:
            if self.proc.poll() is not None:
                raise HarnessError(
                    f"qemu exited early rc={self.proc.returncode}\n"
                    f"{self.log_tail()}")
            if self.sock_path.exists():
                try:
                    self.sock = socket.socket(socket.AF_UNIX)
                    self.sock.connect(str(self.sock_path))
                    break
                except OSError:
                    self.sock.close()
            time.sleep(0.05)
        else:
            self.close()
            raise HarnessError("timeout connecting to QEMU monitor socket")

    def log_tail(self, lines=40):
        try:
            data = self.log_path.read_text(errors="replace").splitlines()
            return "\n".join(data[-lines:])
        except OSError:
            return ""

    def _drain(self, wait=0.0):
        deadline = time.time() + wait
        while True:
            timeout = max(0.0, deadline - time.time())
            r, _, _ = select.select([self.sock], [], [], timeout)
            if not r:
                break
            try:
                chunk = self.sock.recv(65536)
            except OSError:
                break
            if not chunk:
                break

    def cmd(self, text):
        self._drain(0.0)
        self.sock.sendall((text + "\n").encode("ascii"))
        self._drain(0.02)

    def screen_text(self):
        if self.proc.poll() is not None:
            raise HarnessError(
                f"qemu exited rc={self.proc.returncode}\n{self.log_tail()}")
        for attempt in range(3):
            if self.dump_path.exists():
                self.dump_path.unlink()
            self.cmd(f'pmemsave {VGA_ADDR} {VGA_SIZE} "{self.dump_path}"')
            deadline = time.time() + 3.0
            while time.time() < deadline:
                if (self.dump_path.exists() and
                        self.dump_path.stat().st_size == VGA_SIZE):
                    break
                time.sleep(0.02)
            else:
                time.sleep(0.1)
                continue
            break
        else:
            raise HarnessError("pmemsave did not produce a VGA dump")
        data = self.dump_path.read_bytes()
        lines = []
        for row in range(25):
            chars = []
            for col in range(80):
                ch = data[(row * 80 + col) * 2]
                chars.append(chr(ch) if 32 <= ch < 127 else " ")
            lines.append("".join(chars).rstrip())
        # Drop trailing blank lines for convenient comparisons.
        while lines and lines[-1] == "":
            lines.pop()
        return "\n".join(lines)

    @staticmethod
    def _key_name(ch):
        if ch == "\n":
            return "ret"
        if ch == " ":
            return "spc"
        if ch.isalpha():
            return ch.lower() if ch.islower() else "shift-" + ch.lower()
        if ch.isdigit():
            return ch
        special = {
            ".": "dot", "/": "slash", "-": "minus", "\\": "backslash",
            ":": "shift-semicolon", ";": "semicolon", ",": "comma",
            "_": "shift-minus", "=": "equal",
        }
        if ch in special:
            return special[ch]
        raise HarnessError(f"unsupported key char: {ch!r}")

    def send_text(self, text, per_key=0.04):
        for ch in text:
            self.cmd("sendkey " + self._key_name(ch))
            if ch == "\n":
                time.sleep(max(per_key, 0.1))
            else:
                time.sleep(per_key)

    def wait_for(self, predicate, timeout, desc):
        deadline = time.time() + timeout
        last = ""
        while time.time() < deadline:
            if self.proc.poll() is not None:
                raise HarnessError(
                    f"qemu exited while waiting for {desc} rc={self.proc.returncode}\n"
                    f"{self.log_tail()}")
            text = self.screen_text()
            last = text
            if text:
                self.history.append(text)
            if predicate(text):
                return text
            time.sleep(0.25)
        raise HarnessError(
            f"timeout waiting for {desc}\n--- last screen ---\n{last}\n"
            f"--- qemu log ---\n{self.log_tail()}")

    def wait_for_history(self, predicate, timeout, desc):
        """Wait until predicate matches the accumulated screen history."""
        return self.wait_for(
            lambda _text: predicate("\n".join(self.history)), timeout, desc)

    def run_command(self, cmd, prompt="[hellox-cli]", timeout=10.0):
        """Type a command line and wait until a fresh prompt is printed."""
        before = self.screen_text()
        self.send_text(cmd + "\n")
        deadline = time.time() + timeout
        last = ""
        while time.time() < deadline:
            if self.proc.poll() is not None:
                raise HarnessError(
                    f"qemu exited while running {cmd!r} rc={self.proc.returncode}\n"
                    f"{self.log_tail()}")
            text = self.screen_text()
            last = text
            if text:
                self.history.append(text)
            lines = [ln.rstrip() for ln in text.splitlines() if ln.strip()]
            if (text != before and lines and
                    lines[-1].strip().endswith(prompt)):
                return text
            time.sleep(0.2)
        raise HarnessError(
            f"timeout running command {cmd!r} (prompt {prompt!r})\n"
            f"--- last screen ---\n{last}\n--- qemu log ---\n{self.log_tail()}")

    def wait_quiet(self, quiet_for=1.0, timeout=10.0):
        deadline = time.time() + timeout
        last = self.screen_text()
        changed_at = time.time()
        while time.time() < deadline:
            time.sleep(0.25)
            cur = self.screen_text()
            if cur != last:
                last = cur
                changed_at = time.time()
            elif time.time() - changed_at >= quiet_for:
                return cur
        return last

    def close(self):
        try:
            if getattr(self, "proc", None) is not None and self.proc.poll() is None:
                try:
                    self.sock.sendall(b"quit\n")
                except Exception:
                    pass
                try:
                    self.proc.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    self.proc.terminate()
                    try:
                        self.proc.wait(timeout=3)
                    except subprocess.TimeoutExpired:
                        self.proc.kill()
                        self.proc.wait(timeout=3)
        finally:
            try:
                self.sock.close()
            except Exception:
                pass
            try:
                self.log_fp.close()
            except Exception:
                pass
