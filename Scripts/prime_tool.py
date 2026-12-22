#!/usr/bin/env python3
"""
Native Linux USB tool for HP Prime G1 Rev.C (S3C2416).

Supports:
  1. BXCBOOT0 Recovery Mode (03f0:0441, USB Mass Storage):
       rec-probe                         Read-only probe & unlock verification
       rec-flash <bootloader.rom>        Safe 1 MiB write to 0x00000000..0x000FFFFF
       rec-restore <zip_or_PRIME_OS.ROM> Verify MD5/preamble and restore stock OS ROM
     Safety invariants:
       - Detaches usb-storage via USBDEVFS_DISCONNECT to eliminate the ~7s reset loop.
       - Never writes beyond 1 MiB (0x100000) so PRIME_MASTER.DAT / PRIME_APP.DAT stay intact.
       - Explicitly forbids BXCBOOT0 bootloader update opcodes.

  2. FlintOS HID (FHID v1 over Linux hidraw: cafe:4004 OS, cafe:4005 Loader, cafe:4007 HP 39GII):
       info                              Query clocks, memory limits, NAND BFX, FAT16, battery
       calc <expr>                       Evaluate expression on foreground CalcApp over HID
       bootloader (bl)                   Reboot running FlintOS into Stage-2 HID Loader
       boot <FLINTOS.ROM>                Stream full OS image to DDR RAM with CRC32 and boot
       ota (flash-os) <FLINTOS.ROM>      OTA flash FLINTOS.ROM over HID (auto-enters Stage-2)
       dump-nand <out> --offset X --size Y  Read virtual NAND via Stage-2 BFX (read-only)
       nand-test                         Run non-destructive RW/ECC self-test on last virtual NAND block
       format-fat                        Format HP Prime FAT16 volume (0x00502000+) via Stage-2 Loader
       reboot                            Reboot Stage-2 Loader
       poweroff                          Power off Stage-2 Loader
  3. Stock-compatible firmware bundler:
       bundle --stock <zip_or_dir>       Build unpacked stock-format dir (+ optional zip)
                                         with Stage-2 FlintOS-prime-revc-bootloader.rom and FAT16 FLINTOS.ROM/STOCK_OS.ROM
"""

from __future__ import annotations

import argparse
import ctypes
import errno
import fcntl
import hashlib
import os
import select
import shutil
import struct
import subprocess
import sys
import tempfile
import time
import zipfile
import zlib
from pathlib import Path

# ---------------------------------------------------------------------------
# Linux usbdevfs definitions (64-bit safe ctypes structures)
# ---------------------------------------------------------------------------
def _ioc(direction: int, ioc_type: int, nr: int, size: int) -> int:
    return (direction << 30) | (size << 16) | (ioc_type << 8) | nr


class UsbDevFsBulkTransfer(ctypes.Structure):
    _fields_ = [
        ("ep", ctypes.c_uint),
        ("len", ctypes.c_uint),
        ("timeout", ctypes.c_uint),
        ("data", ctypes.c_void_p),
    ]


class UsbDevFsIoctl(ctypes.Structure):
    _fields_ = [
        ("ifno", ctypes.c_int),
        ("ioctl_code", ctypes.c_int),
        ("data", ctypes.c_void_p),
    ]


USBDEVFS_BULK = _ioc(3, ord("U"), 2, ctypes.sizeof(UsbDevFsBulkTransfer))
USBDEVFS_CLAIMINTERFACE = _ioc(2, ord("U"), 15, ctypes.sizeof(ctypes.c_uint))
USBDEVFS_RELEASEINTERFACE = _ioc(2, ord("U"), 16, ctypes.sizeof(ctypes.c_uint))
USBDEVFS_IOCTL = _ioc(3, ord("U"), 18, ctypes.sizeof(UsbDevFsIoctl))
USBDEVFS_RESET = _ioc(0, ord("U"), 20, 0)
USBDEVFS_DISCONNECT = _ioc(0, ord("U"), 22, 0)

MAX_BULK_IOCTL = 16384  # 16 KiB per usbdevfs ioctl

# ---------------------------------------------------------------------------
# Device & protocol constants
# ---------------------------------------------------------------------------
HP_VID = 0x03F0
PRIME_REC_PID = 0x0441
PRIME_HID_PID = 0x1541
PRIME_G2_PID = 0x2441

FHID_VID = 0xCAFE
FHID_PID_PRIME_OS = 0x4004
FHID_PID_PRIME_BL = 0x4005
FHID_PID_39GII = 0x4007

FHID_REPORT_SIZE = 64
FHID_MAX_PAYLOAD = 56
FHID_OTA_DATA_MAX = 52
FHID_OTA_WINDOW_PACKETS = 64

FHID_MAGIC = b"FH"
FHID_VERSION = 1
FHID_RESP_BIT = 0x80
FHID_FLAG_FIRST = 0x01
FHID_FLAG_LAST = 0x02
FHID_FLAG_ERROR = 0x04

FHID_CMD_PING = 0x01
FHID_CMD_GET_INFO = 0x02
FHID_CMD_CALC_EVAL = 0x10
FHID_CMD_CALC_STATUS = 0x11
FHID_CMD_CALC_ABORT = 0x12
FHID_CMD_OTA_BEGIN = 0x20
FHID_CMD_OTA_DATA = 0x21
FHID_CMD_OTA_COMMIT = 0x22
FHID_CMD_NAND_READ = 0x23
FHID_CMD_FORMAT_FAT = 0x24
FHID_CMD_NAND_SELFTEST = 0x25
FHID_CMD_REBOOT = 0x30
FHID_CMD_POWEROFF = 0x31
FHID_CMD_REBOOT_BL = 0x32

FHID_CAP_INFO = 1 << 0
FHID_CAP_REMOTE_CALC = 1 << 1
FHID_CAP_OTA_FLASH = 1 << 2
FHID_CAP_RAM_BOOT = 1 << 3
FHID_CAP_NAND_RW = 1 << 10
FHID_CAP_FAT_MOUNTED = 1 << 11
FHID_CAP_USB_HS = 1 << 14

FHID_FORMAT_MAGIC = 0x464D5431  # "FMT1"
FHID_NAND_CHUNK_MAX = 4096

FHID_MODELS = {0: "Unknown", 1: "HP 39GII", 2: "HP Prime Rev.C"}
FHID_STAGES = {1: "Bootloader", 2: "OS"}
FHID_STATUS_NAMES = {
    0: "OK", 1: "BAD_CMD", 2: "BAD_ARG", 3: "BUSY",
    4: "TIMEOUT", 5: "CRC_ERR", 6: "IO_ERR", 7: "UNSUPPORTED", 8: "PREAMBLE_ERR",
}

BOT_EP_OUT = 0x02
BOT_EP_IN = 0x81

STAGE2_EP_OUT = 0x02
STAGE2_EP_IN = 0x81

SLOT_1MIB = 0x00100000
DRAM_BASE = 0x30000000
DRAM_LIMIT = 0x31EE0000
STAGE2_BASE = 0x31C00000
IDENT_ARCH = 0x004A3556  # "V5J\0"
IDENT_CPU = 0x36313432   # "2416"

CMD_UNLOCK = 0x0000BECD
PARAM_UNLOCK = 0x0000BEAD
CMD_QUERY_CH = 0x0000BEC5
CMD_PROGRESS = 0x0000BEDC
CMD_REBOOT_REC = 0x0000BEC1

# Forbidden BXCBOOT0 write opcodes — blocked unconditionally.
FORBIDDEN_OPCODES = frozenset((0x0000BEC6, 0x0000BEC7))

# ---------------------------------------------------------------------------
# FlintOS Unified HID (FHID v1) client via Linux /dev/hidraw*
# ---------------------------------------------------------------------------


def read_sysfs(path: Path) -> str:
    try:
        return path.read_text(encoding="utf-8", errors="replace").strip()
    except OSError:
        return ""


def find_usb_device(
    vid: int,
    pid: int,
    want_if_tuple: tuple[int, int, int] | None = None,
) -> tuple[str, int, str]:
    """Return (/dev/bus/usb/BBB/DDD, interface_number, sysfs_path)."""
    sys_usb = Path("/sys/bus/usb/devices")
    matches: list[tuple[str, int, str]] = []

    for dev_dir in sorted(sys_usb.iterdir()):
        id_v = read_sysfs(dev_dir / "idVendor")
        id_p = read_sysfs(dev_dir / "idProduct")
        if not id_v or not id_p:
            continue
        try:
            dv, dp = int(id_v, 16), int(id_p, 16)
        except ValueError:
            continue
        if dv != vid or dp != pid:
            continue

        busnum = read_sysfs(dev_dir / "busnum")
        devnum = read_sysfs(dev_dir / "devnum")
        if not busnum or not devnum:
            continue

        if want_if_tuple is None:
            matches.append((f"/dev/bus/usb/{int(busnum):03d}/{int(devnum):03d}", 0, str(dev_dir)))
            continue

        prefix = dev_dir.name + ":"
        for child in sorted(sys_usb.iterdir()):
            if not child.name.startswith(prefix):
                continue
            try:
                cls = int(read_sysfs(child / "bInterfaceClass"), 16)
                sub = int(read_sysfs(child / "bInterfaceSubClass"), 16)
                proto = int(read_sysfs(child / "bInterfaceProtocol"), 16)
                ifno = int(read_sysfs(child / "bInterfaceNumber"), 16)
            except ValueError:
                continue
            if (cls, sub, proto) == want_if_tuple:
                matches.append(
                    (f"/dev/bus/usb/{int(busnum):03d}/{int(devnum):03d}", ifno, str(dev_dir))
                )
                break

    if not matches:
        if vid == HP_VID and pid == PRIME_REC_PID:
            # Helpful diagnostics for wrong mode / model
            for dev_dir in sorted(sys_usb.iterdir()):
                try:
                    dv = int(read_sysfs(dev_dir / "idVendor"), 16)
                    dp = int(read_sysfs(dev_dir / "idProduct"), 16)
                except ValueError:
                    continue
                if dv == HP_VID and dp == PRIME_G2_PID:
                    raise RuntimeError("Detected HP Prime G2 (03f0:2441); refusing G1 operation.")
                if dv == HP_VID and dp == PRIME_HID_PID:
                    raise RuntimeError(
                        "Detected HP Prime G1 in Normal HID mode (03f0:1541). "
                        "Enter Recovery Mode with Symb + Reset for 03f0:0441 MSC."
                    )
            raise RuntimeError("HP Prime Recovery Mode (03f0:0441 MSC) not found.")
        raise RuntimeError(
            f"USB device {vid:04x}:{pid:04x}"
            + (f" interface {want_if_tuple[0]:02x}/{want_if_tuple[1]:02x}/{want_if_tuple[2]:02x}" if want_if_tuple else "")
            + " not found."
        )
    return matches[0]


class UsbDevFs:
    def __init__(self, dev_path: str, ifno: int = 0, detach_kernel: bool = False) -> None:
        self.dev_path = dev_path
        self.ifno = ifno
        self.fd = os.open(dev_path, os.O_RDWR)
        self._claimed = False
        try:
            if detach_kernel:
                ctl = UsbDevFsIoctl(ifno=ifno, ioctl_code=USBDEVFS_DISCONNECT, data=None)
                try:
                    fcntl.ioctl(self.fd, USBDEVFS_IOCTL, ctl)
                except OSError as e:
                    if e.errno != errno.ENODATA:
                        raise
            if_arg = ctypes.c_uint(ifno)
            fcntl.ioctl(self.fd, USBDEVFS_CLAIMINTERFACE, if_arg)
            self._claimed = True
        except Exception:
            os.close(self.fd)
            raise

    def close(self) -> None:
        if self.fd < 0:
            return
        if self._claimed:
            try:
                if_arg = ctypes.c_uint(self.ifno)
                fcntl.ioctl(self.fd, USBDEVFS_RELEASEINTERFACE, if_arg)
            except OSError:
                pass
            self._claimed = False
        os.close(self.fd)
        self.fd = -1

    def __enter__(self) -> "UsbDevFs":
        return self

    def __exit__(self, *_: object) -> None:
        self.close()

    def reset_bus(self) -> None:
        fcntl.ioctl(self.fd, USBDEVFS_RESET, 0)

    def bulk_write(self, ep: int, data: bytes | bytearray | memoryview, timeout_ms: int = 5000) -> int:
        view = memoryview(data)
        total = 0
        while total < len(view):
            chunk = bytes(view[total : total + MAX_BULK_IOCTL])
            buf = ctypes.create_string_buffer(chunk, len(chunk))
            bt = UsbDevFsBulkTransfer(ep=ep, len=len(chunk), timeout=timeout_ms, data=ctypes.addressof(buf))
            try:
                n = fcntl.ioctl(self.fd, USBDEVFS_BULK, bt)
            except OSError as e:
                raise OSError(e.errno, f"{e.strerror} (ep=0x{ep:02x}, len={len(chunk)})") from e
            if n < 0:
                raise OSError(f"bulk_write ep=0x{ep:02x} failed: {n}")
            total += n
            if n < len(chunk):
                break
        return total

    def bulk_read(self, ep: int, length: int, timeout_ms: int = 5000) -> bytes:
        out = bytearray()
        while len(out) < length:
            want = min(length - len(out), MAX_BULK_IOCTL)
            buf = ctypes.create_string_buffer(want)
            bt = UsbDevFsBulkTransfer(ep=ep, len=want, timeout=timeout_ms, data=ctypes.addressof(buf))
            try:
                n = fcntl.ioctl(self.fd, USBDEVFS_BULK, bt)
            except OSError as e:
                raise OSError(e.errno, f"{e.strerror} (ep=0x{ep:02x}, len={want})") from e
            if n < 0:
                raise OSError(f"bulk_read ep=0x{ep:02x} failed: {n}")
            if n == 0:
                break
            out.extend(buf.raw[:n])
            if n < want:
                break
        return bytes(out)

    def bulk_read_exact(self, ep: int, length: int, timeout_ms: int = 5000) -> bytes:
        out = bytearray()
        while len(out) < length:
            chunk = self.bulk_read(ep, length - len(out), timeout_ms=timeout_ms)
            if not chunk:
                raise RuntimeError(f"Short bulk_read on ep=0x{ep:02x}: got {len(out)}/{length}")
            out.extend(chunk)
        return bytes(out)


# ---------------------------------------------------------------------------
# BXCBOOT0 Recovery Mode BOT client
# ---------------------------------------------------------------------------
class BxcBoot0Bot:
    def __init__(self, usb: UsbDevFs) -> None:
        self.usb = usb
        self._tag = 1

    def scsi(
        self,
        cdb: bytes,
        data_out: bytes | None = None,
        data_in_len: int = 0,
        timeout_ms: int = 5000,
    ) -> tuple[int, bytes]:
        if data_out is not None and data_in_len > 0:
            raise ValueError("BOT command cannot be both IN and OUT")
        tag = self._tag
        self._tag = (self._tag + 1) & 0xFFFFFFFF
        if data_out is not None:
            xfer_len = len(data_out)
            flags = 0x00
        else:
            xfer_len = data_in_len
            flags = 0x80 if data_in_len > 0 else 0x00
        cdb_pad = cdb + bytes(16 - len(cdb))
        # Build exact 31-byte CBW: sig(4) tag(4) len(4) flags(1) lun(1) cb_len(1) cb(16)
        cbw = struct.pack("<4sIIBBB", b"USBC", tag, xfer_len, flags, 0, len(cdb)) + cdb_pad
        assert len(cbw) == 31
        self.usb.bulk_write(BOT_EP_OUT, cbw, timeout_ms=timeout_ms)

        payload = b""
        if data_out is not None:
            written = self.usb.bulk_write(BOT_EP_OUT, data_out, timeout_ms=timeout_ms)
            if written != len(data_out):
                raise RuntimeError(f"Short BOT DATA OUT: {written}/{len(data_out)}")
        elif data_in_len > 0:
            payload = self.usb.bulk_read(BOT_EP_IN, data_in_len, timeout_ms=timeout_ms)

        csw = self.usb.bulk_read_exact(BOT_EP_IN, 13, timeout_ms=timeout_ms)
        sig, csw_tag, _residue, status = struct.unpack("<4sIIB", csw)
        if sig != b"USBS" or csw_tag != tag:
            raise RuntimeError(f"Bad BOT CSW: sig={sig!r} tag={csw_tag} expected={tag}")
        return status, payload

    def vendor_send_recv(self, cmd: int, param: int, extra: bytes = b"") -> tuple[int, int, bytes]:
        if cmd in FORBIDDEN_OPCODES:
            raise RuntimeError(f"Refusing forbidden BXCBOOT0 opcode 0x{cmd:08X}")
        payload = struct.pack("<II", cmd, param) + extra.ljust(256, b"\x00")[:256]
        assert len(payload) == 264
        st, _ = self.scsi(bytes([0x88]) + bytes(9), data_out=payload)
        if st != 0:
            raise RuntimeError(f"Vendor send 0x{cmd:08X} CSW status={st}")
        time.sleep(0.020)
        st, resp = self.scsi(bytes([0x89]) + bytes(9), data_in_len=264)
        if st != 0 or len(resp) < 8:
            raise RuntimeError(f"Vendor recv 0x{cmd:08X} CSW status={st} len={len(resp)}")
        rcmd, rparam = struct.unpack_from("<II", resp, 0)
        return rcmd, rparam, resp[8:]

    def vendor_send_only(self, cmd: int, param: int) -> int:
        if cmd in FORBIDDEN_OPCODES:
            raise RuntimeError(f"Refusing forbidden BXCBOOT0 opcode 0x{cmd:08X}")
        payload = struct.pack("<II", cmd, param) + bytes(256)
        st, _ = self.scsi(bytes([0x88]) + bytes(9), data_out=payload)
        time.sleep(0.020)
        return st

    def unlock(self, retries: int = 5) -> None:
        last_err: Exception | None = None
        for attempt in range(1, retries + 1):
            try:
                rcmd, rparam, _ = self.vendor_send_recv(CMD_UNLOCK, PARAM_UNLOCK)
                if rcmd == (0x80000000 | CMD_UNLOCK) and rparam == (0x80000000 | PARAM_UNLOCK):
                    return
                last_err = RuntimeError(f"Unexpected unlock resp: 0x{rcmd:08X} / 0x{rparam:08X}")
            except Exception as e:
                last_err = e
            if attempt < retries:
                time.sleep(0.100)
        raise RuntimeError(f"BXCBOOT0 unlock failed after {retries} attempts: {last_err}")

    def set_progress(self, pct: int) -> None:
        pct = max(0, min(100, pct))
        for _ in range(3):
            try:
                rcmd, _, _ = self.vendor_send_recv(CMD_PROGRESS, pct)
                if rcmd == (0x80000000 | CMD_PROGRESS):
                    return
            except Exception:
                time.sleep(0.020)

    def write_sectors(self, lba: int, data: bytes, retries: int = 3) -> None:
        if len(data) % 512 != 0:
            raise ValueError("WRITE(10) data must be a multiple of 512 bytes")
        if lba < 0 or (lba * 512 + len(data)) > SLOT_1MIB:
            raise RuntimeError(
                f"Refusing write outside 1 MiB boot slot: "
                f"0x{lba * 512:08X}..0x{lba * 512 + len(data) - 1:08X}"
            )
        nsec = len(data) // 512
        # Ensure exact 10-byte CDB for WRITE(10): op(1) flags(1) lba(4) group(1) len(2) ctrl(1)
        cdb = struct.pack(">BBIBHB", 0x2A, 0, lba, 0, nsec, 0)
        assert len(cdb) == 10
        last_err: Exception | None = None
        for attempt in range(1, retries + 1):
            try:
                st, _ = self.scsi(cdb, data_out=data, timeout_ms=10000)
                if st == 0:
                    return
                last_err = RuntimeError(f"WRITE(10) LBA={lba} CSW status={st}")
            except Exception as e:
                last_err = e
            time.sleep(0.050)
        raise RuntimeError(f"WRITE(10) LBA={lba} failed after {retries} tries: {last_err}")

    def sync_cache(self) -> None:
        try:
            self.scsi(bytes([0x35]) + bytes(9), timeout_ms=5000)
        except Exception:
            pass

    def reboot(self) -> None:
        try:
            self.vendor_send_only(CMD_REBOOT_REC, 0)
        except Exception:
            pass


# ---------------------------------------------------------------------------
# Preamble validation
# ---------------------------------------------------------------------------
def parse_and_validate_preamble(data: bytes, allow_stage2: bool = True, require_stage3: bool = False) -> dict[str, int]:
    if len(data) < 32:
        raise RuntimeError(f"ROM too small ({len(data)} bytes)")
    entry, res0, copy_size, load_addr, load_size, cpu_arch, cpuid, res1 = struct.unpack_from("<8I", data, 0)
    if cpu_arch != IDENT_ARCH or cpuid != IDENT_CPU:
        raise RuntimeError(
            f"Bad preamble ident: arch=0x{cpu_arch:08X} cpuid=0x{cpuid:08X} "
            f"(expected 0x{IDENT_ARCH:08X}/0x{IDENT_CPU:08X})"
        )
    if res0 != 0 or res1 != 0:
        raise RuntimeError(f"Non-zero reserved preamble words: res0=0x{res0:X} res1=0x{res1:X}")
    if copy_size != load_size or copy_size < 32:
        raise RuntimeError(f"Invalid preamble sizes: copy=0x{copy_size:X} load=0x{load_size:X}")

    if require_stage3:
        if load_addr != DRAM_BASE:
            raise RuntimeError(f"Stage-3 load_addr=0x{load_addr:08X}, expected 0x{DRAM_BASE:08X}")
        if load_addr + len(data) > STAGE2_BASE:
            raise RuntimeError(
                f"Stage-3 image overlaps Stage-2 loader: end=0x{load_addr + len(data):08X} > 0x{STAGE2_BASE:08X}"
            )
        if copy_size != len(data):
            raise RuntimeError(f"Stage-3 size mismatch: preamble=0x{copy_size:X} file=0x{len(data):X}")
    else:
        if not (DRAM_BASE <= load_addr < 0x31E00000):
            raise RuntimeError(f"Invalid load_addr=0x{load_addr:08X}")
        if load_addr + load_size > DRAM_LIMIT:
            raise RuntimeError(f"Image exceeds DRAM limit: end=0x{load_addr + load_size:08X}")
        if not allow_stage2 and load_addr >= STAGE2_BASE:
            raise RuntimeError(f"Unexpected Stage-2 load_addr=0x{load_addr:08X}")

    if not (load_addr + 32 <= entry < load_addr + copy_size):
        raise RuntimeError(
            f"Entrypoint 0x{entry:08X} outside [0x{load_addr + 32:08X}, 0x{load_addr + copy_size:08X})"
        )

    return {
        "entry": entry,
        "copy_size": copy_size,
        "load_addr": load_addr,
        "load_size": load_size,
        "cpu_arch": cpu_arch,
        "cpuid": cpuid,
    }


def flash_1mib_slot(data: bytes, label: str, dry_run: bool, no_reboot: bool) -> int:
    if len(data) > SLOT_1MIB:
        raise RuntimeError(
            f"Refusing to flash {len(data)} bytes (> 1 MiB slot {SLOT_1MIB} bytes)! "
            f"This would overwrite PRIME_MASTER.DAT at 0x00100000."
        )
    pre = parse_and_validate_preamble(data, allow_stage2=True)
    padded = data + (b"\xFF" * (SLOT_1MIB - len(data))) if len(data) < SLOT_1MIB else data
    sha = hashlib.sha256(padded).hexdigest()

    print(f"Image   : {label}")
    print(f"Raw size: {len(data)} bytes (0x{len(data):X}) -> slot size {len(padded)} bytes (0x{len(padded):X})")
    print(f"SHA-256 : {sha}")
    print(
        f"Preamble: entry=0x{pre['entry']:08X} load=0x{pre['load_addr']:08X} "
        f"copy=0x{pre['copy_size']:X} arch=V5J cpu=2416"
    )
    print(f"Target  : virtual NAND 0x00000000..0x{SLOT_1MIB - 1:08X} (1 MiB boot slot ONLY)")

    if dry_run:
        print("DRY-RUN : validation OK; USB device NOT touched.")
        return 0

    dev_path, ifno, _ = find_usb_device(HP_VID, PRIME_REC_PID, want_if_tuple=(0x08, 0x06, 0x50))
    print(f"Device  : {dev_path} (if={ifno}, detaching usb-storage)")
    with UsbDevFs(dev_path, ifno=ifno, detach_kernel=True) as usb:
        bot = BxcBoot0Bot(usb)
        bot.unlock(retries=5)
        time.sleep(0.100)
        bot.set_progress(0)
        time.sleep(0.100)

        chunk_sz = 0x4000  # 16 KiB = 32 sectors
        total = len(padded)
        last_pct = 0
        for off in range(0, total, chunk_sz):
            chunk = padded[off : off + chunk_sz]
            bot.write_sectors(off // 512, chunk, retries=3)
            pct = ((off + len(chunk)) * 100) // total
            if pct > last_pct and pct < 100:
                last_pct = pct
                bot.set_progress(pct)
            print(f"\rWriting : {off + len(chunk):>7d}/{total} bytes ({pct:3d}%)", end="", flush=True)
        print()

        bot.sync_cache()
        time.sleep(0.100)
        bot.set_progress(100)
        time.sleep(0.100)
        if not no_reboot:
            print("Reboot  : sending 0x0000BEC1...")
            bot.reboot()
        else:
            print("Reboot  : skipped (--no-reboot)")
    return 0


# ---------------------------------------------------------------------------
# Recovery subcommands
# ---------------------------------------------------------------------------
def cmd_rec_probe(_: argparse.Namespace) -> int:
    dev_path, ifno, sysfs = find_usb_device(HP_VID, PRIME_REC_PID, want_if_tuple=(0x08, 0x06, 0x50))
    print(f"Found   : {dev_path} (if={ifno}, sysfs={sysfs})")
    with UsbDevFs(dev_path, ifno=ifno, detach_kernel=True) as usb:
        bot = BxcBoot0Bot(usb)

        st_tur, _ = bot.scsi(bytes([0x00]) + bytes(5))
        st_inq, inq = bot.scsi(bytes([0x12, 0, 0, 0, 36, 0]), data_in_len=36)
        vendor = inq[8:16].decode("ascii", "replace").strip() if len(inq) >= 16 else "?"
        product = inq[16:32].decode("ascii", "replace").strip() if len(inq) >= 32 else "?"
        rev = inq[32:36].decode("ascii", "replace").strip() if len(inq) >= 36 else "?"
        print(f"TUR     : CSW={st_tur}")
        print(f"INQUIRY : CSW={st_inq} vendor='{vendor}' product='{product}' rev='{rev}'")

        st_cap, cap = bot.scsi(bytes([0x25]) + bytes(9), data_in_len=8)
        if st_cap == 0 and len(cap) == 8:
            last_lba, blk_sz = struct.unpack(">II", cap)
            size_mib = ((last_lba + 1) * blk_sz) / (1024 * 1024)
            print(f"CAPACITY: last_lba={last_lba} blk_size={blk_sz} ({size_mib:.2f} MiB virtual disk)")
        else:
            print(f"CAPACITY: CSW={st_cap} len={len(cap)}")

        bot.unlock(retries=3)
        print("UNLOCK  : 0x0000BECD/0x0000BEAD -> 0x8000BECD/0x8000BEAD (OK)")

        rcmd, rparam, _ = bot.vendor_send_recv(CMD_QUERY_CH, 0)
        print(f"QUERY_CH: ch=0 -> cmd=0x{rcmd:08X} param=0x{rparam:08X}")
        print("Probe OK (read-only, 0 bytes written).")
    return 0


def cmd_rec_flash(args: argparse.Namespace) -> int:
    rom_path = Path(args.rom).expanduser()
    data = rom_path.read_bytes()
    return flash_1mib_slot(data, str(rom_path), dry_run=args.dry_run, no_reboot=args.no_reboot)


def cmd_rec_restore(args: argparse.Namespace) -> int:
    src = Path(args.source).expanduser()
    if src.suffix.lower() == ".zip":
        with zipfile.ZipFile(src) as z:
            rom_name = next((n for n in z.namelist() if Path(n).name.upper() == "PRIME_OS.ROM"), None)
            if not rom_name:
                raise RuntimeError(f"No PRIME_OS.ROM found inside {src}")
            data = z.read(rom_name)
            actual_md5 = hashlib.md5(data).hexdigest()

            md5_name = next((n for n in z.namelist() if Path(n).name.upper() == "PRIME_FW.MD5"), None)
            if md5_name:
                expected_md5 = None
                for line in z.read(md5_name).decode("utf-8", "replace").splitlines():
                    parts = line.strip().split()
                    if len(parts) >= 2 and Path(parts[1].lstrip("*")).name.upper() == "PRIME_OS.ROM":
                        expected_md5 = parts[0].lower()
                        break
                if expected_md5 is not None:
                    if actual_md5 != expected_md5:
                        raise RuntimeError(
                            f"PRIME_OS.ROM MD5 mismatch: actual={actual_md5} expected={expected_md5}"
                        )
                    print(f"MD5 OK  : {actual_md5} (verified against {md5_name})")
                else:
                    print(f"MD5     : {actual_md5} (no entry in {md5_name})")
            else:
                print(f"MD5     : {actual_md5}")
            label = f"{src}:{rom_name}"
    else:
        data = src.read_bytes()
        print(f"MD5     : {hashlib.md5(data).hexdigest()}")
        label = str(src)

    return flash_1mib_slot(data, label, dry_run=args.dry_run, no_reboot=args.no_reboot)


# ---------------------------------------------------------------------------
# FHID v1 Client over Linux /dev/hidraw*
# ---------------------------------------------------------------------------
def find_hidraw_devices(target_pids: tuple[int, ...]) -> list[tuple[str, int, int]]:
    """Return list of (/dev/hidrawN, vid, pid) matching FHID_VID and target_pids."""
    out: list[tuple[str, int, int]] = []
    hid_root = Path("/sys/class/hidraw")
    if not hid_root.is_dir():
        return out
    for entry in sorted(hid_root.iterdir()):
        uevent = entry / "device" / "uevent"
        if not uevent.is_file():
            continue
        text = read_sysfs(uevent)
        hid_id = ""
        for line in text.splitlines():
            if line.startswith("HID_ID="):
                hid_id = line.split("=", 1)[1].strip()
                break
        parts = hid_id.split(":")
        if len(parts) != 3:
            continue
        try:
            vid = int(parts[1], 16)
            pid = int(parts[2], 16)
        except ValueError:
            continue
        if vid == FHID_VID and pid in target_pids:
            dev_path = f"/dev/{entry.name}"
            if Path(dev_path).exists():
                out.append((dev_path, vid, pid))
    return out


class FhidClient:
    def __init__(self, path: str, vid: int, pid: int) -> None:
        self.path = path
        self.vid = vid
        self.pid = pid
        self.fd = os.open(path, os.O_RDWR | os.O_NONBLOCK)

    def close(self) -> None:
        if self.fd >= 0:
            os.close(self.fd)
            self.fd = -1

    def __enter__(self) -> "FhidClient":
        return self

    def __exit__(self, *_: object) -> None:
        self.close()

    def write_packet(self, cmd: int, seq: int = 0, flags: int = FHID_FLAG_FIRST | FHID_FLAG_LAST, payload: bytes = b"") -> None:
        if len(payload) > FHID_MAX_PAYLOAD:
            raise ValueError(f"FHID payload too large: {len(payload)}")
        hdr = struct.pack("<2sBBBBH", FHID_MAGIC, FHID_VERSION, cmd, seq & 0xFF, flags, len(payload))
        report = (hdr + payload).ljust(FHID_REPORT_SIZE, b"\x00")
        # The FlintOS report descriptor has no Report ID (64-byte report).
        # hidraw therefore expects exactly the report bytes; adding a leading
        # zero makes Linux reject the output report with EPROTO.
        wire = report
        n = os.write(self.fd, wire)
        if n != len(wire):
            raise RuntimeError(f"Short hidraw write: {n}/{len(wire)}")

    def read_packet(self, timeout_s: float = 5.0) -> tuple[int, int, int, bytes]:
        deadline = time.monotonic() + timeout_s
        while True:
            rem = deadline - time.monotonic()
            if rem <= 0:
                raise TimeoutError(f"Timed out waiting for FHID response on {self.path}")
            r, _, _ = select.select([self.fd], [], [], rem)
            if not r:
                raise TimeoutError(f"Timed out waiting for FHID response on {self.path}")
            raw = os.read(self.fd, 65)
            if len(raw) == 65 and raw[0] == 0:
                raw = raw[1:]
            if len(raw) < 8:
                continue
            magic, ver, cmd, seq, flags, plen = struct.unpack_from("<2sBBBBH", raw, 0)
            if magic != FHID_MAGIC or ver != FHID_VERSION or plen > FHID_MAX_PAYLOAD:
                continue
            return cmd, seq, flags, raw[8 : 8 + plen]

    def send_message(self, cmd: int, data: bytes = b"") -> None:
        if not data:
            self.write_packet(cmd, 0, FHID_FLAG_FIRST | FHID_FLAG_LAST, b"")
            return
        off = 0
        seq = 0
        while off < len(data):
            chunk = data[off : off + FHID_MAX_PAYLOAD]
            flags = 0
            if off == 0:
                flags |= FHID_FLAG_FIRST
            if off + len(chunk) >= len(data):
                flags |= FHID_FLAG_LAST
            self.write_packet(cmd, seq, flags, chunk)
            off += len(chunk)
            seq = (seq + 1) & 0xFF

    def recv_message(self, expected_cmd: int, timeout_s: float = 5.0) -> tuple[int, bytes]:
        want = expected_cmd | FHID_RESP_BIT
        buf = bytearray()
        started = False
        while True:
            cmd, _, flags, payload = self.read_packet(timeout_s=timeout_s)
            if cmd != want:
                continue
            if flags & FHID_FLAG_FIRST:
                buf.clear()
                started = True
            elif not started:
                continue
            buf.extend(payload)
            if flags & FHID_FLAG_LAST:
                if not buf:
                    raise RuntimeError(f"Empty FHID response for cmd 0x{expected_cmd:02X}")
                return buf[0], bytes(buf[1:])

    def req_status(self, cmd: int, payload: bytes = b"", timeout_s: float = 5.0) -> tuple[int, int, int]:
        self.send_message(cmd, payload)
        st, body = self.recv_message(cmd, timeout_s=timeout_s)
        v0, v1 = (struct.unpack_from("<II", body, 0) if len(body) >= 8 else (0, 0))
        return st, v0, v1

    def ping(self, timeout_s: float = 3.0) -> tuple[int, int, int, int]:
        self.write_packet(FHID_CMD_PING)
        cmd, _, _, payload = self.read_packet(timeout_s=timeout_s)
        if cmd != (FHID_CMD_PING | FHID_RESP_BIT) or len(payload) < 12:
            raise RuntimeError(f"Invalid PING response: cmd=0x{cmd:02X} len={len(payload)}")
        st, model, stage, _, proto_ver, _, caps = struct.unpack_from("<BBBBHHI", payload, 0)
        return st, model, stage, caps

    def get_info(self, timeout_s: float = 5.0) -> dict[str, object]:
        self.write_packet(FHID_CMD_GET_INFO)
        st, body = self.recv_message(FHID_CMD_GET_INFO, timeout_s=timeout_s)
        if st != 0 or len(body) < 128:
            raise RuntimeError(f"GET_INFO failed: status={FHID_STATUS_NAMES.get(st, st)} len={len(body)}")
        (
            proto_ver, model_id, stage, caps,
            cpu_hz, hclk_hz, pclk_hz, batt_mv,
            heap_free, heap_total, stg_free_kb, stg_total_kb,
            nand_virt, flintos_sz, stock_sz, uptime_ms,
            dram_base, dram_limit, loader_base, _,
        ) = struct.unpack_from("<HBB17I", body, 0)
        fw_ver = body[72:104].split(b"\x00", 1)[0].decode("utf-8", errors="replace")
        plat = body[104:128].split(b"\x00", 1)[0].decode("utf-8", errors="replace")
        return {
            "proto_ver": proto_ver,
            "model_id": model_id,
            "stage": stage,
            "caps": caps,
            "cpu_hz": cpu_hz,
            "hclk_hz": hclk_hz,
            "pclk_hz": pclk_hz,
            "batt_mv": batt_mv,
            "heap_free": heap_free,
            "heap_total": heap_total,
            "storage_free_kb": stg_free_kb,
            "storage_total_kb": stg_total_kb,
            "nand_virt": nand_virt,
            "flintos_sz": flintos_sz,
            "stock_sz": stock_sz,
            "uptime_ms": uptime_ms,
            "dram_base": dram_base,
            "dram_limit": dram_limit,
            "loader_base": loader_base,
            "fw_version": fw_ver,
            "platform_name": plat,
        }


def try_open_fhid(pids: tuple[int, ...]) -> FhidClient | None:
    for path, vid, pid in find_hidraw_devices(pids):
        try:
            return FhidClient(path, vid, pid)
        except OSError:
            continue
    return None


def open_fhid_any() -> FhidClient:
    cli = try_open_fhid((FHID_PID_PRIME_BL, FHID_PID_PRIME_OS, FHID_PID_39GII))
    if cli is None:
        raise RuntimeError(
            f"No FlintOS HID device ({FHID_VID:04x}:{FHID_PID_PRIME_OS:04x}/"
            f"{FHID_PID_PRIME_BL:04x}/{FHID_PID_39GII:04x}) found. Check udev rules."
        )
    return cli


def ensure_prime_stage2(timeout_s: float = 20.0) -> FhidClient:
    cli = try_open_fhid((FHID_PID_PRIME_BL,))
    if cli is not None:
        return cli
    os_cli = try_open_fhid((FHID_PID_PRIME_OS,))
    if os_cli is None:
        raise RuntimeError(
            f"No HP Prime Rev.C FlintOS HID device ({FHID_VID:04x}:{FHID_PID_PRIME_OS:04x} or "
            f"{FHID_VID:04x}:{FHID_PID_PRIME_BL:04x}) found."
        )
    print("Rebooting running FlintOS into Stage-2 Loader (HID)...")
    with os_cli:
        try:
            os_cli.req_status(FHID_CMD_REBOOT_BL, timeout_s=3.0)
        except (OSError, TimeoutError):
            pass
    time.sleep(0.4)
    deadline = time.monotonic() + timeout_s
    while time.monotonic() < deadline:
        cli = try_open_fhid((FHID_PID_PRIME_BL,))
        if cli is not None:
            time.sleep(0.25)
            try:
                st, _, stage, _ = cli.ping(timeout_s=2.0)
                if st == 0 and stage == 1:
                    return cli
            except (OSError, RuntimeError, TimeoutError):
                pass
            cli.close()
        time.sleep(0.2)
    raise RuntimeError(f"Timed out waiting for Stage-2 HID Loader ({FHID_VID:04x}:{FHID_PID_PRIME_BL:04x}) after {timeout_s:.0f}s.")


def _stream_image_hid(cli: FhidClient, data: bytes, load_addr: int, target: int) -> int:
    host_crc = zlib.crc32(data) & 0xFFFFFFFF
    req = struct.pack("<B3sIII", target, b"\x00\x00\x00", load_addr, len(data), host_crc)
    st, _, _ = cli.req_status(FHID_CMD_OTA_BEGIN, req, timeout_s=5.0)
    if st != 0:
        raise RuntimeError(f"OTA_BEGIN rejected: {FHID_STATUS_NAMES.get(st, st)}")

    t0 = time.monotonic()
    sent = 0
    seq = 0
    pkt_in_win = 0
    total = len(data)
    while sent < total:
        chunk = data[sent : sent + FHID_OTA_DATA_MAX]
        is_last = (sent + len(chunk) >= total) or (pkt_in_win + 1 >= FHID_OTA_WINDOW_PACKETS)
        flags = 0
        if pkt_in_win == 0:
            flags |= FHID_FLAG_FIRST
        if is_last:
            flags |= FHID_FLAG_LAST
        payload = struct.pack("<I", sent) + chunk
        cli.write_packet(FHID_CMD_OTA_DATA, seq, flags, payload)
        sent += len(chunk)
        seq = (seq + 1) & 0xFF
        pkt_in_win += 1

        if is_last:
            pkt_in_win = 0
            cmd, _, _, ack = cli.read_packet(timeout_s=10.0)
            if cmd != (FHID_CMD_OTA_DATA | FHID_RESP_BIT) or len(ack) < 12:
                raise RuntimeError(f"Bad OTA_DATA ACK: cmd=0x{cmd:02X} len={len(ack)}")
            ast, next_off, run_crc = struct.unpack_from("<B3sII", ack, 0)[0], *struct.unpack_from("<II", ack, 4)
            if ast != 0 or next_off != sent:
                raise RuntimeError(
                    f"OTA_DATA failed: status={FHID_STATUS_NAMES.get(ast, ast)} next={next_off} sent={sent}"
                )
            elapsed = max(1e-6, time.monotonic() - t0)
            rate = (sent / 1024.0) / elapsed
            pct = (sent * 100) // total
            print(f"\rLoading : {sent:>7d}/{total} bytes ({pct:3d}%) @ {rate:6.1f} KiB/s", end="", flush=True)
    print()
    if run_crc != host_crc:
        raise RuntimeError(f"CRC mismatch after upload: device=0x{run_crc:08X} host=0x{host_crc:08X}")
    return host_crc


def cmd_bootloader(_: argparse.Namespace) -> int:
    with ensure_prime_stage2():
        print(f"Stage-2 HID Loader ready ({FHID_VID:04x}:{FHID_PID_PRIME_BL:04x}).")
    return 0


def cmd_info(_: argparse.Namespace) -> int:
    with open_fhid_any() as cli:
        info = cli.get_info()
        caps = int(info["caps"])
        print(f"Device   : {info['platform_name']} ({FHID_MODELS.get(int(info['model_id']), 'Unknown')})")
        print(f"Stage    : {FHID_STAGES.get(int(info['stage']), 'Unknown')} ({cli.vid:04x}:{cli.pid:04x} @ {cli.path})")
        print(f"Protocol : FHID v{int(info['proto_ver']) >> 8}.{int(info['proto_ver']) & 0xFF}")
        print(f"Firmware : {info['fw_version']}")
        print(f"USB speed: {'High-Speed' if (caps & FHID_CAP_USB_HS) else 'Full-Speed'}")
        print(f"Clocks   : CPU={int(info['cpu_hz']) // 1000000} MHz HCLK={int(info['hclk_hz']) // 1000000} MHz PCLK={int(info['pclk_hz']) // 1000000} MHz")
        print(f"Memory   : free={int(info['heap_free']) // 1024} KiB / total={int(info['heap_total']) // 1024} KiB")
        print(f"Storage  : free={info['storage_free_kb']} KiB / total={info['storage_total_kb']} KiB")
        print(f"Battery  : {info['batt_mv']} mV  Uptime: {info['uptime_ms']} ms")
        if int(info["nand_virt"]) > 0:
            rw = "RW" if (caps & FHID_CAP_NAND_RW) else "RO"
            print(f"NAND BFX : {int(info['nand_virt']) // (1024 * 1024)} MiB ({rw})")
        print(f"Files    : FLINTOS.ROM={info['flintos_sz']} B  STOCK_OS.ROM={info['stock_sz']} B")
    return 0


def cmd_calc(args: argparse.Namespace) -> int:
    expr_bytes = args.expr.encode("utf-8")
    flags = 0
    if args.approx:
        flags |= 1 << 0
    if args.deg:
        flags |= (1 << 1) | (1 << 2)
    elif args.rad:
        flags |= 1 << 1
    payload = struct.pack("<BBH", flags, 0, len(expr_bytes)) + expr_bytes
    with open_fhid_any() as cli:
        cli.send_message(FHID_CMD_CALC_EVAL, payload)
        st, body = cli.recv_message(FHID_CMD_CALC_EVAL, timeout_s=65.0)
        if st != 0 or len(body) < 12:
            raise RuntimeError(f"CALC_EVAL failed: status={FHID_STATUS_NAMES.get(st, st)}")
        calc_st, is_approx, out_len, alt_len, _, elapsed_ms = struct.unpack_from("<BBHHHI", body, 0)
        out = body[12 : 12 + out_len].decode("utf-8", errors="replace")
        alt = body[12 + out_len : 12 + out_len + alt_len].decode("utf-8", errors="replace")
        print(f"Result : {out}")
        if alt:
            print(f"Alt    : {alt}")
        print(f"Status : {calc_st}  Approx={bool(is_approx)}  Elapsed={elapsed_ms} ms")
    return 0


def cmd_boot(args: argparse.Namespace) -> int:
    rom_path = Path(args.rom).expanduser()
    data = rom_path.read_bytes()
    pre = parse_and_validate_preamble(data, allow_stage2=False, require_stage3=True)
    with ensure_prime_stage2() as cli:
        host_crc = _stream_image_hid(cli, data, pre["load_addr"], 0)
        creq = struct.pack("<B3sII", 0, b"\x00\x00\x00", pre["entry"], host_crc)
        cli.send_message(FHID_CMD_OTA_COMMIT, creq)
        st, body = cli.recv_message(FHID_CMD_OTA_COMMIT, timeout_s=15.0)
        v0, _ = (struct.unpack_from("<II", body, 3) if len(body) >= 11 else (0, 0))
        if st != 0:
            raise RuntimeError(f"OTA_COMMIT(BootRam) failed: {FHID_STATUS_NAMES.get(st, st)}")
        print(f"Booting: jumping to 0x{v0:08X}")
    return 0


def parse_int_auto(s: str) -> int:
    return int(s, 0)


def cmd_dump_nand(args: argparse.Namespace) -> int:
    out_path = Path(args.output).expanduser()
    offset = args.offset
    total = args.size
    if offset < 0 or total <= 0:
        raise RuntimeError("offset must be >= 0 and size must be > 0")

    with ensure_prime_stage2() as cli, open(out_path, "wb") as f:
        done = 0
        t0 = time.monotonic()
        while done < total:
            chunk_len = min(total - done, FHID_NAND_CHUNK_MAX)
            req = struct.pack("<II", offset + done, chunk_len)
            cli.send_message(FHID_CMD_NAND_READ, req)
            st, body = cli.recv_message(FHID_CMD_NAND_READ, timeout_s=15.0)
            if st != 0 or len(body) < 8 + chunk_len:
                raise RuntimeError(f"NAND_READ failed at 0x{offset + done:08X}: status={FHID_STATUS_NAMES.get(st, st)}")
            dev_crc, rlen = struct.unpack_from("<II", body, 0)
            data = body[8 : 8 + chunk_len]
            host_crc = zlib.crc32(data) & 0xFFFFFFFF
            if rlen != chunk_len or host_crc != dev_crc:
                raise RuntimeError(f"NAND chunk CRC mismatch at 0x{offset + done:08X}")
            f.write(data)
            done += chunk_len
            elapsed = max(1e-6, time.monotonic() - t0)
            rate = (done / 1024.0) / elapsed
            pct = (done * 100) // total
            print(f"\rDumping : {done:>8d}/{total} bytes ({pct:3d}%) @ {rate:6.1f} KiB/s", end="", flush=True)
        print()
    print(f"Saved   : {out_path} ({total} bytes)")
    return 0


def cmd_nand_test(_: argparse.Namespace) -> int:
    with ensure_prime_stage2() as cli:
        cli.write_packet(FHID_CMD_NAND_SELFTEST)
        st, body = cli.recv_message(FHID_CMD_NAND_SELFTEST, timeout_s=15.0)
        if len(body) < 48:
            raise RuntimeError(f"Unexpected NAND self-test diag len={len(body)} (status={st})")
        (
            d_step, lock_mode, nfstat, nfsblk, nfeblk, nfcont,
            gpldat, nand_st, ecc_err0, nfconf, boot_nfcont, boot_nfconf,
        ) = struct.unpack_from("<12I", body, 0)
        print(f"Status     : {'PASS' if (st == 0 and d_step == 0) else 'FAIL'} (st={st}, step=0x{d_step:X}, LockMode={lock_mode})")
        print(f"NFSTAT     : 0x{nfstat:08X}  NAND_ST=0x{nand_st:02X}  ECCERR0=0x{ecc_err0:08X}")
        print(f"Lock       : NFSBLK=0x{nfsblk:08X}  NFEBLK=0x{nfeblk:08X}  NFCONT=0x{nfcont:08X}  GPLDAT=0x{gpldat:08X}")
        print(f"Config     : NFCONF=0x{nfconf:08X}  BootNFCONT=0x{boot_nfcont:08X}  BootNFCONF=0x{boot_nfconf:08X}")
        if st != 0 or d_step != 0:
            raise RuntimeError(f"NAND tail-block self-test failed at step 0x{d_step:X}")
    return 0


def cmd_format_fat(args: argparse.Namespace) -> int:
    if not args.yes:
        raise RuntimeError("format-fat destroys existing FAT16 contents; pass --yes to confirm.")
    with ensure_prime_stage2() as cli:
        st, fresult, sectors = cli.req_status(FHID_CMD_FORMAT_FAT, struct.pack("<I", FHID_FORMAT_MAGIC), timeout_s=60.0)
        if st != 0:
            raise RuntimeError(f"FORMAT_FAT failed: status={FHID_STATUS_NAMES.get(st, st)} fresult={fresult}")
        print(f"FAT16 formatted OK: {sectors} sectors ({(sectors * 512) / (1024 * 1024):.1f} MiB)")
    return 0


def cmd_flash_os(args: argparse.Namespace) -> int:
    rom_path = Path(args.rom).expanduser()
    data = rom_path.read_bytes()
    pre = parse_and_validate_preamble(data, allow_stage2=False, require_stage3=True)
    action = 1 if args.no_boot else 2
    with ensure_prime_stage2() as cli:
        host_crc = _stream_image_hid(cli, data, pre["load_addr"], 1)
        print("Flashing: writing 0:/FLINTOS.ROM and verifying CRC32...")
        creq = struct.pack("<B3sII", action, b"\x00\x00\x00", pre["entry"], host_crc)
        cli.send_message(FHID_CMD_OTA_COMMIT, creq)
        st, body = cli.recv_message(FHID_CMD_OTA_COMMIT, timeout_s=120.0)
        rb_crc, rb_sz = (struct.unpack_from("<II", body, 3) if len(body) >= 11 else (0, 0))
        if st != 0:
            raise RuntimeError(f"OTA_COMMIT failed: {FHID_STATUS_NAMES.get(st, st)} (0x{rb_crc:08X}/{rb_sz})")
        print(f"Flash OK: 0:/FLINTOS.ROM verified by readback CRC32 0x{rb_crc:08X}")
        if action == 2:
            print("Booting : jumping into new FLINTOS.ROM")
    return 0


def cmd_reboot(_: argparse.Namespace) -> int:
    with open_fhid_any() as cli:
        cli.req_status(FHID_CMD_REBOOT)
    print("Reboot command sent.")
    return 0


def cmd_poweroff(_: argparse.Namespace) -> int:
    with open_fhid_any() as cli:
        cli.req_status(FHID_CMD_POWEROFF)
    print("Power-off command sent.")
    return 0


# ---------------------------------------------------------------------------
# Stock-compatible HP Prime G1 firmware bundler
# ---------------------------------------------------------------------------
PRIME_APP_HEADER_SIZE = 0x2000


def _load_stock_entries(stock_path: Path) -> dict[str, bytes]:
    entries: dict[str, bytes] = {}
    if stock_path.is_file() and stock_path.suffix.lower() == ".zip":
        with zipfile.ZipFile(stock_path) as z:
            for info in z.infolist():
                if info.is_dir():
                    continue
                name = Path(info.filename).name
                if not name:
                    continue
                entries[name] = z.read(info.filename)
    elif stock_path.is_dir():
        for p in sorted(stock_path.iterdir()):
            if p.is_file():
                entries[p.name] = p.read_bytes()
    else:
        raise RuntimeError(f"Stock firmware source not found or unsupported: {stock_path}")
    return entries


def _find_entry_ci(entries: dict[str, bytes], target: str) -> tuple[str, bytes] | tuple[None, None]:
    tu = target.upper()
    for name, data in entries.items():
        if name.upper() == tu:
            return name, data
    return None, None


def _patch_prime_app_fat16(app_bytes: bytes, files_to_inject: dict[str, bytes]) -> bytes:
    if len(app_bytes) <= PRIME_APP_HEADER_SIZE + 512:
        raise RuntimeError(f"PRIME_APP.DAT too small ({len(app_bytes)} bytes)")
    header = app_bytes[:PRIME_APP_HEADER_SIZE]
    fat_slice = app_bytes[PRIME_APP_HEADER_SIZE:]
    if fat_slice[54:62] != b"FAT16   " or fat_slice[510:512] != b"\x55\xAA":
        raise RuntimeError("Invalid FAT16 boot sector at PRIME_APP.DAT+0x2000")

    mcopy = shutil.which("mcopy")
    if not mcopy:
        raise RuntimeError("Required tool 'mcopy' (mtools) not found in PATH.")

    mt_env = {**os.environ, "MTOOLS_SKIP_CHECK": "1"}
    with tempfile.TemporaryDirectory(prefix="prime_fat16_") as tmp:
        tmp_dir = Path(tmp)
        fat_path = tmp_dir / "fat16.img"
        fat_path.write_bytes(fat_slice)

        for dos_name, payload in files_to_inject.items():
            src_file = tmp_dir / f"in_{dos_name}"
            src_file.write_bytes(payload)
            proc = subprocess.run(
                [mcopy, "-i", str(fat_path), "-o", str(src_file), f"::{dos_name}"],
                env=mt_env,
                capture_output=True,
                text=True,
            )
            if proc.returncode != 0:
                raise RuntimeError(
                    f"mcopy inject ::{dos_name} failed ({proc.returncode}): "
                    f"{proc.stderr.strip() or proc.stdout.strip()}"
                )

            rb_file = tmp_dir / f"rb_{dos_name}"
            proc_rb = subprocess.run(
                [mcopy, "-i", str(fat_path), f"::{dos_name}", str(rb_file)],
                env=mt_env,
                capture_output=True,
                text=True,
            )
            if proc_rb.returncode != 0:
                raise RuntimeError(
                    f"mcopy readback ::{dos_name} failed ({proc_rb.returncode}): "
                    f"{proc_rb.stderr.strip() or proc_rb.stdout.strip()}"
                )
            src_sha = hashlib.sha256(payload).hexdigest()
            rb_sha = hashlib.sha256(rb_file.read_bytes()).hexdigest()
            if src_sha != rb_sha:
                raise RuntimeError(
                    f"Readback SHA-256 mismatch for ::{dos_name}: src={src_sha} rb={rb_sha}"
                )

        updated_fat = fat_path.read_bytes()

    patched = header + updated_fat
    if len(patched) != len(app_bytes):
        raise RuntimeError(
            f"Patched PRIME_APP.DAT size mismatch: got {len(patched)}, expected {len(app_bytes)}"
        )
    return patched


def _build_synthetic_fat16_app(fat_size_mb: int = 16) -> bytes:
    fat_size_bytes = fat_size_mb << 20
    mkfs = shutil.which("mkfs.vfat") or shutil.which("mkfs.fat")
    mformat = shutil.which("mformat")
    if not mkfs and not mformat:
        raise RuntimeError("Need mkfs.vfat/mkfs.fat or mformat in PATH to build synthetic PRIME_APP.DAT")

    with tempfile.TemporaryDirectory(prefix="prime_synth_fat16_") as tmp:
        fat_path = Path(tmp) / "fat16.img"
        with fat_path.open("wb") as f:
            f.truncate(fat_size_bytes)

        if mkfs:
            cmd = [mkfs, "-F", "16", "-n", "FLINTOS", str(fat_path)]
            env = os.environ
        else:
            cmd = [mformat, "-i", str(fat_path), "-F", "-v", "FLINTOS", "::"]
            env = {**os.environ, "MTOOLS_SKIP_CHECK": "1"}

        proc = subprocess.run(cmd, env=env, capture_output=True, text=True)
        if proc.returncode != 0:
            raise RuntimeError(
                f"FAT16 format failed ({proc.returncode}): "
                f"{proc.stderr.strip() or proc.stdout.strip()}"
            )
        fat_bytes = fat_path.read_bytes()

    if len(fat_bytes) != fat_size_bytes:
        raise RuntimeError(f"Synthetic FAT16 size mismatch: got {len(fat_bytes)}, expected {fat_size_bytes}")
    if fat_bytes[54:62] != b"FAT16   " or fat_bytes[510:512] != b"\x55\xAA":
        raise RuntimeError("Synthetic image is missing valid FAT16 boot sector signature")
    return (b"\x00" * PRIME_APP_HEADER_SIZE) + fat_bytes


def cmd_bundle(args: argparse.Namespace) -> int:
    stock_arg = args.stock
    loader_path = Path(args.loader).expanduser()
    os_path = Path(args.os).expanduser()
    out_dir = Path(args.out_dir).expanduser()
    out_zip = Path(args.out_zip).expanduser() if args.out_zip else None
    direct_mode = bool(args.direct)
    standalone_mode = direct_mode and not stock_arg

    if not direct_mode and not stock_arg:
        raise RuntimeError("--stock is required unless --direct is specified")

    # 1. Read and validate inputs
    os_rom = os_path.read_bytes()
    os_pre = parse_and_validate_preamble(os_rom, allow_stage2=False, require_stage3=True)

    if standalone_mode:
        if os_pre["load_addr"] != 0x30000000:
            raise RuntimeError(
                f"OS ROM load_addr=0x{os_pre['load_addr']:08X}, expected 0x30000000 for Emu_G1_Linux"
            )
        if len(os_rom) > (64 << 20):
            raise RuntimeError(f"OS ROM exceeds Emu_G1_Linux 64 MiB limit ({len(os_rom)} bytes)")
        prime_os_out = os_rom
        prime_os_pre = os_pre
        emu_os_at = 0x80000
        app_target = 0x00500000
        if emu_os_at + len(prime_os_out) < app_target:
            master_bytes = b"\xFF" * (app_target - (emu_os_at + len(prime_os_out)))
        else:
            master_bytes = b"\xFF" * 4096
        prime_app_out = _build_synthetic_fat16_app(16)
        stock_entries = {
            "PRIME_OS.ROM": prime_os_out,
            "PRIME_MASTER.DAT": master_bytes,
            "PRIME_APP.DAT": prime_app_out,
        }
        stock_os_name = "PRIME_OS.ROM"
        stock_app_name = "PRIME_APP.DAT"
        stock_os_bytes = prime_os_out
    else:
        stock_path = Path(stock_arg).expanduser()
        stock_entries = _load_stock_entries(stock_path)
        stock_os_name, stock_os_bytes = _find_entry_ci(stock_entries, "PRIME_OS.ROM")
        stock_app_name, stock_app_bytes = _find_entry_ci(stock_entries, "PRIME_APP.DAT")
        if stock_os_name is None or stock_os_bytes is None:
            raise RuntimeError(f"Stock firmware missing PRIME_OS.ROM: {stock_path}")
        if stock_app_name is None or stock_app_bytes is None:
            raise RuntimeError(f"Stock firmware missing PRIME_APP.DAT: {stock_path}")
        if len(stock_os_bytes) > SLOT_1MIB:
            raise RuntimeError(f"Stock PRIME_OS.ROM exceeds 1 MiB ({len(stock_os_bytes)} bytes)")
        parse_and_validate_preamble(stock_os_bytes, allow_stage2=True)

        if direct_mode:
            if len(os_rom) > (64 << 20):
                raise RuntimeError(f"OS ROM exceeds Emu_G1_Linux 64 MiB limit ({len(os_rom)} bytes)")
            prime_os_out = os_rom
            prime_os_pre = os_pre
            prime_app_out = stock_app_bytes
        else:
            loader_raw = loader_path.read_bytes()
            if len(loader_raw) > SLOT_1MIB:
                raise RuntimeError(f"Loader {loader_path} exceeds 1 MiB ({len(loader_raw)} bytes)")
            prime_os_pre = parse_and_validate_preamble(loader_raw, allow_stage2=True)
            prime_os_out = (
                loader_raw + (b"\xFF" * (SLOT_1MIB - len(loader_raw)))
                if len(loader_raw) < SLOT_1MIB
                else loader_raw
            )
            # 2. Patch PRIME_APP.DAT FAT16 with FLINTOS.ROM and STOCK_OS.ROM
            prime_app_out = _patch_prime_app_fat16(
                stock_app_bytes,
                {
                    "FLINTOS.ROM": os_rom,
                    "STOCK_OS.ROM": stock_os_bytes,
                },
            )

    # 3. Write unpacked bundle directory (remove stale version_* files when switching modes)
    out_dir.mkdir(parents=True, exist_ok=True)
    if direct_mode:
        for stale in out_dir.glob("version_*"):
            if stale.is_file():
                stale.unlink()

    written: dict[str, bytes] = {}
    md5_template_name, md5_template_bytes = _find_entry_ci(stock_entries, "Prime_FW.md5")

    for name in sorted(stock_entries):
        if direct_mode and name.startswith("version_"):
            continue  # Avoid clobbering Emu_G1_Linux stock firmwares/<version>/ directory
        if name == stock_os_name:
            data = prime_os_out
            out_name = "PRIME_OS.ROM"
        elif name == stock_app_name:
            data = prime_app_out
            out_name = "PRIME_APP.DAT"
        elif md5_template_name is not None and name == md5_template_name:
            continue  # Recompute after writing all files
        else:
            data = stock_entries[name]
            out_name = name
        (out_dir / out_name).write_bytes(data)
        written[out_name] = data

    # 4. Recompute Prime_FW.md5 preserving original line order & CRLF format
    actual_md5 = {name: hashlib.md5(data).hexdigest() for name, data in written.items()}
    if md5_template_bytes is not None:
        lines_out: list[str] = []
        seen_names: set[str] = set()
        for raw_line in md5_template_bytes.decode("utf-8", "replace").splitlines():
            stripped = raw_line.strip()
            if not stripped:
                continue
            parts = stripped.split(None, 1)
            if len(parts) != 2:
                lines_out.append(raw_line)
                continue
            old_digest, file_field = parts[0].lower(), parts[1]
            star = "*" if file_field.startswith("*") else ""
            fname = file_field.lstrip("*")
            if direct_mode and fname.startswith("version_"):
                continue
            match_name = next((n for n in actual_md5 if n.upper() == fname.upper()), None)
            if match_name is None:
                raise RuntimeError(f"Prime_FW.md5 lists missing file: {fname}")
            new_digest = actual_md5[match_name]
            if match_name.upper() not in ("PRIME_OS.ROM", "PRIME_APP.DAT") and new_digest != old_digest:
                raise RuntimeError(
                    f"Stock file MD5 mismatch for {match_name}: actual={new_digest} expected={old_digest}"
                )
            lines_out.append(f"{new_digest} {star}{match_name}")
            seen_names.add(match_name)
        for name in sorted(actual_md5):
            if name not in seen_names:
                lines_out.append(f"{actual_md5[name]} *{name}")
        md5_text = "\r\n".join(lines_out) + "\r\n"
        md5_out_name = md5_template_name or "Prime_FW.md5"
    else:
        lines_out = [f"{actual_md5[name]} *{name}" for name in sorted(actual_md5)]
        md5_text = "\r\n".join(lines_out) + "\r\n"
        md5_out_name = "Prime_FW.md5"

    md5_bytes = md5_text.encode("utf-8")
    (out_dir / md5_out_name).write_bytes(md5_bytes)
    written[md5_out_name] = md5_bytes

    # 5. Optionally pack into flat ZIP matching official HP Prime G1 archive layout
    if out_zip is not None:
        out_zip.parent.mkdir(parents=True, exist_ok=True)
        with zipfile.ZipFile(out_zip, "w", compression=zipfile.ZIP_DEFLATED) as z:
            for name in sorted(written):
                z.writestr(name, written[name])

    mode_label = (
        "direct-standalone (Emu_G1_Linux)"
        if standalone_mode
        else ("direct (Emu_G1_Linux)" if direct_mode else "stage2-dualboot (hardware)")
    )
    print(f"Bundle mode : {mode_label}")
    print(f"Bundle dir  : {out_dir} ({len(written)} files)")
    if out_zip is not None:
        print(f"Bundle zip  : {out_zip} ({out_zip.stat().st_size} bytes)")
    print(
        f"PRIME_OS.ROM: {len(prime_os_out)} B (entry=0x{prime_os_pre['entry']:08X} "
        f"load=0x{prime_os_pre['load_addr']:08X} md5={actual_md5['PRIME_OS.ROM']})"
    )
    print(f"PRIME_APP.DAT: {len(prime_app_out)} B (md5={actual_md5['PRIME_APP.DAT']})")
    if direct_mode:
        emu_ver = hashlib.sha256(prime_os_out).hexdigest()[:12]
        print(f"Emu_G1 dir  : firmwares/{emu_ver}/ (stock version_* omitted)")
    else:
        print(
            f"  ::FLINTOS.ROM  {len(os_rom):>8d} B  sha256={hashlib.sha256(os_rom).hexdigest()}  "
            f"(entry=0x{os_pre['entry']:08X})"
        )
        print(
            f"  ::STOCK_OS.ROM {len(stock_os_bytes):>8d} B  sha256={hashlib.sha256(stock_os_bytes).hexdigest()}"
        )
    return 0


def build_parser() -> argparse.ArgumentParser:
    p = argparse.ArgumentParser(description="HP Prime G1 Rev.C native Linux USB tool")
    sub = p.add_subparsers(dest="command", required=True)

    sp = sub.add_parser("rec-probe", help="Read-only probe of BXCBOOT0 Recovery Mode (03f0:0441)")
    sp.set_defaults(func=cmd_rec_probe)

    sp = sub.add_parser("rec-flash", help="Safely flash 1 MiB bootloader image to 0x00000000")
    sp.add_argument("rom", help="Path to FlintOS-prime-revc-bootloader.rom (<= 1 MiB)")
    sp.add_argument("--dry-run", action="store_true", help="Validate image without touching USB")
    sp.add_argument("--no-reboot", action="store_true", help="Skip 0x0000BEC1 reboot after flashing")
    sp.set_defaults(func=cmd_rec_flash)

    sp = sub.add_parser("rec-restore", help="Restore stock PRIME_OS.ROM from firmware zip or file")
    sp.add_argument("source", help="Path to HP Prime G1 firmware .zip or PRIME_OS.ROM")
    sp.add_argument("--dry-run", action="store_true", help="Verify MD5/preamble without touching USB")
    sp.add_argument("--no-reboot", action="store_true", help="Skip 0x0000BEC1 reboot after flashing")
    sp.set_defaults(func=cmd_rec_restore)

    sp = sub.add_parser("info", help="Query FlintOS HID info (cafe:4004/4005/4007 FHID v1)")
    sp.set_defaults(func=cmd_info)

    sp = sub.add_parser("calc", help="Evaluate expression on foreground CalcApp over HID")
    sp.add_argument("expr", help="Expression to evaluate")
    sp.add_argument("--approx", action="store_true", help="Force approximate evaluation")
    g = sp.add_mutually_exclusive_group()
    g.add_argument("--deg", action="store_true", help="Override angle mode to DEG")
    g.add_argument("--rad", action="store_true", help="Override angle mode to RAD")
    sp.set_defaults(func=cmd_calc)

    sp = sub.add_parser("bootloader", aliases=["bl"], help="Reboot running FlintOS into Stage-2 HID Loader")
    sp.set_defaults(func=cmd_bootloader)

    sp = sub.add_parser("boot", help="Load full Stage-3 FLINTOS.ROM into DDR RAM over HID and boot")
    sp.add_argument("rom", help="Path to FLINTOS.ROM")
    sp.set_defaults(func=cmd_boot)

    sp = sub.add_parser("ota", aliases=["flash-os"], help="OTA flash FLINTOS.ROM over HID (auto-enters Stage-2)")
    sp.add_argument("rom", help="Path to Stage-3 FLINTOS.ROM")
    sp.add_argument("--no-boot", action="store_true", help="Do not boot after flashing and verification")
    sp.set_defaults(func=cmd_flash_os)

    sp = sub.add_parser("dump-nand", help="Read virtual NAND via Stage-2 BFX map (read-only)")
    sp.add_argument("output", help="Destination binary file")
    sp.add_argument("--offset", type=parse_int_auto, required=True, help="Virtual byte offset (e.g. 0x0)")
    sp.add_argument("--size", type=parse_int_auto, required=True, help="Byte length to read (e.g. 0x100000)")
    sp.set_defaults(func=cmd_dump_nand)

    sp = sub.add_parser("nand-test", help="Run non-destructive RW/ECC self-test on last virtual NAND block")
    sp.set_defaults(func=cmd_nand_test)

    sp = sub.add_parser("format-fat", help="Format HP Prime FAT16 volume (0x00502000+) via Stage-2 Loader")
    sp.add_argument("--yes", action="store_true", help="Confirm formatting FAT16 volume")
    sp.set_defaults(func=cmd_format_fat)

    sp = sub.add_parser("reboot", help="Reboot Stage-2 Loader")
    sp.set_defaults(func=cmd_reboot)

    sp = sub.add_parser("poweroff", help="Power off Stage-2 Loader")
    sp.set_defaults(func=cmd_poweroff)

    sp = sub.add_parser("bundle", help="Build stock-format HP Prime G1 firmware dir (+ optional zip)")
    sp.add_argument(
        "--stock",
        default=None,
        help="Official HP Prime G1 firmware .zip or directory (optional with --direct)",
    )
    sp.add_argument(
        "--loader",
        default="build/Prime/RevC/FlintOS-prime-revc-bootloader.rom",
        help="FlintOS-prime-revc-bootloader.rom path",
    )
    sp.add_argument("--os", default="build/Prime/RevC/FLINTOS.ROM", help="Stage-3 FLINTOS.ROM path")
    sp.add_argument("--out-dir", default="build/Prime/RevC/bundle", help="Output unpacked firmware dir")
    sp.add_argument("--out-zip", default=None, help="Optional output flat .zip path")
    sp.add_argument(
        "--direct",
        action="store_true",
        help="Package FLINTOS.ROM directly as PRIME_OS.ROM for Emu_G1_Linux (QEMU)",
    )
    sp.set_defaults(func=cmd_bundle)

    return p


def main() -> int:
    parser = build_parser()
    args = parser.parse_args()
    try:
        return int(args.func(args))
    except Exception as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
