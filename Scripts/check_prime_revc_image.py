#!/usr/bin/env python3
"""Verify HP Prime Rev.C FLINTOS.ROM and FlintOS-prime-revc-bootloader.rom images."""

import struct
import subprocess
import sys

DRAM_BASE = 0x30000000
DRAM_LIMIT = 0x31EE0000
STAGE2_BASE = 0x31C00000
STAGE2_SLOT_SIZE = 0x00100000
STAGE2_BSS_START = 0x31D00000
STAGE2_BSS_LIMIT = 0x31EC0000
STAGE2_STACK_TOP = 0x31EDFFF8
VECTOR_BASE = 0x31FFFF00
MIN_HEAP_BYTES = 16 * 1024 * 1024


def read_symbols(elf_path: str) -> dict[str, int]:
    out = subprocess.check_output(["arm-none-eabi-nm", "-n", elf_path], text=True)
    syms: dict[str, int] = {}
    for line in out.splitlines():
        parts = line.split()
        if len(parts) == 3:
            try:
                syms[parts[2]] = int(parts[0], 16)
            except ValueError:
                pass
    return syms


def check_loader(elf_path: str, rom_path: str) -> int:
    with open(rom_path, "rb") as f:
        data = f.read()
    if len(data) != STAGE2_SLOT_SIZE:
        print(
            f"FAIL: loader {rom_path} size={len(data)}, expected exact {STAGE2_SLOT_SIZE} bytes",
            file=sys.stderr,
        )
        return 1

    entry, res0, copy_size, load_addr, load_size, cpu_arch, cpuid, res1 = struct.unpack_from(
        "<8I", data, 0
    )
    if cpu_arch != 0x004A3556 or cpuid != 0x36313432:
        print(
            f"FAIL: bad loader preamble ident arch=0x{cpu_arch:08X} cpuid=0x{cpuid:08X}",
            file=sys.stderr,
        )
        return 1
    if load_addr != STAGE2_BASE:
        print(
            f"FAIL: loader load_addr=0x{load_addr:08X}, expected 0x{STAGE2_BASE:08X}",
            file=sys.stderr,
        )
        return 1
    if res0 != 0 or res1 != 0:
        print("FAIL: non-zero reserved loader preamble words", file=sys.stderr)
        return 1
    if copy_size != STAGE2_SLOT_SIZE or load_size != STAGE2_SLOT_SIZE:
        print(
            f"FAIL: loader preamble size mismatch copy=0x{copy_size:X} load=0x{load_size:X}",
            file=sys.stderr,
        )
        return 1
    if entry != STAGE2_BASE + 32 or not (STAGE2_BASE + 32 <= entry < STAGE2_BASE + STAGE2_SLOT_SIZE):
        print(
            f"FAIL: loader entrypoint=0x{entry:08X}, expected 0x{STAGE2_BASE + 32:08X}",
            file=sys.stderr,
        )
        return 1

    syms = read_symbols(elf_path)
    img_size = syms.get("__loader_image_size", 0)
    bss_start = syms.get("__bss_start", 0)
    bss_end = syms.get("__bss_end", 0)
    stack_top = syms.get("__loader_stack_top", 0)

    if img_size <= 32 or img_size > STAGE2_SLOT_SIZE:
        print(f"FAIL: __loader_image_size={img_size} out of bounds", file=sys.stderr)
        return 1
    if not (STAGE2_BSS_START <= bss_start <= bss_end <= STAGE2_BSS_LIMIT):
        print(
            f"FAIL: loader bss out of bounds 0x{bss_start:08X}..0x{bss_end:08X}",
            file=sys.stderr,
        )
        return 1
    if stack_top != STAGE2_STACK_TOP:
        print(
            f"FAIL: __loader_stack_top=0x{stack_top:08X}, expected 0x{STAGE2_STACK_TOP:08X}",
            file=sys.stderr,
        )
        return 1

    print(
        f"FlintOS-prime-revc-bootloader.rom (Bootloader) OK: image={img_size} B (padded to {len(data)} B) "
        f"entry=0x{entry:08X} bss=0x{bss_start:08X}..0x{bss_end:08X} "
        f"stack_top=0x{stack_top:08X}"
    )
    return 0


def check_os(elf_path: str, rom_path: str) -> int:
    with open(rom_path, "rb") as f:
        data = f.read()
    if len(data) < 32:
        print(f"FAIL: {rom_path} too small ({len(data)} bytes)", file=sys.stderr)
        return 1

    entry, res0, copy_size, load_addr, load_size, cpu_arch, cpuid, res1 = struct.unpack_from(
        "<8I", data, 0
    )
    if cpu_arch != 0x004A3556 or cpuid != 0x36313432:
        print(
            f"FAIL: bad preamble ident arch=0x{cpu_arch:08X} cpuid=0x{cpuid:08X}",
            file=sys.stderr,
        )
        return 1
    if load_addr != DRAM_BASE:
        print(f"FAIL: load_addr=0x{load_addr:08X}, expected 0x{DRAM_BASE:08X}", file=sys.stderr)
        return 1
    if res0 != 0 or res1 != 0:
        print("FAIL: non-zero reserved preamble words", file=sys.stderr)
        return 1
    if copy_size != load_size or copy_size != len(data):
        print(
            f"FAIL: preamble size mismatch copy={copy_size} load={load_size} file={len(data)}",
            file=sys.stderr,
        )
        return 1
    if not (DRAM_BASE + 32 <= entry < DRAM_BASE + len(data)):
        print(f"FAIL: entrypoint 0x{entry:08X} outside loaded image", file=sys.stderr)
        return 1

    syms = read_symbols(elf_path)
    missing_float = [name for name in ("_printf_float", "_scanf_float") if name not in syms]
    if missing_float:
        print(
            f"FAIL: missing required newlib-nano float symbols: {', '.join(missing_float)}",
            file=sys.stderr,
        )
        return 1
    bss_start = syms.get("__bss_start", 0)
    bss_end = syms.get("__bss_end", 0)
    heap_start = syms.get("__HEAP_START", 0)
    heap_end = syms.get("__HEAP_END", 0)

    if bss_end >= DRAM_LIMIT or heap_end > DRAM_LIMIT or heap_end >= VECTOR_BASE:
        print(
            f"FAIL: memory layout out of bounds bss_end=0x{bss_end:08X} heap_end=0x{heap_end:08X}",
            file=sys.stderr,
        )
        return 1
    if bss_end >= STAGE2_BASE:
        print(
            f"FAIL: Stage-3 bss_end=0x{bss_end:08X} overlaps Stage-2 base 0x{STAGE2_BASE:08X}",
            file=sys.stderr,
        )
        return 1

    free_heap = heap_end - heap_start
    if free_heap < MIN_HEAP_BYTES:
        print(
            f"FAIL: free DDR heap {free_heap} < {MIN_HEAP_BYTES} bytes",
            file=sys.stderr,
        )
        return 1

    print(
        f"FLINTOS.ROM OK: size={len(data)} entry=0x{entry:08X} "
        f"bss=0x{bss_start:08X}..0x{bss_end:08X} "
        f"heap=0x{heap_start:08X}..0x{heap_end:08X} ({free_heap // (1024 * 1024)} MiB free)"
    )
    return 0


def main() -> int:
    args = sys.argv[1:]
    is_loader = False
    if "--loader" in args:
        is_loader = True
        args.remove("--loader")
    if len(args) != 2:
        print(f"usage: {sys.argv[0]} [--loader] <elf> <ROM>", file=sys.stderr)
        return 2
    return check_loader(args[0], args[1]) if is_loader else check_os(args[0], args[1])


if __name__ == "__main__":
    raise SystemExit(main())
