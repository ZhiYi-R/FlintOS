#!/usr/bin/env python3
"""Validate the FlintOS.sys ELF memory layout.

This is a host-side regression check for the fixed Giac slab at
0x02000000..0x02006FFF. It intentionally uses only binutils and Python's
standard library so it can run in CI without the firmware booting.
"""

import argparse
import re
import subprocess
import sys

RESERVED_START = 0x02000000
RESERVED_END = 0x02007000  # exclusive (28 KiB Giac fixed slabs: tab16 + tab24 + tab32)


def run_tool(tool_prefix: str, tool: str, args: list[str]) -> str:
    cmd = [f"{tool_prefix}{tool}", *args]
    try:
        proc = subprocess.run(cmd, check=True, text=True, capture_output=True)
    except FileNotFoundError:
        raise SystemExit(f"error: required tool not found: {cmd[0]}")
    except subprocess.CalledProcessError as exc:
        raise SystemExit(f"error: {' '.join(cmd)} failed:\n{exc.stderr or exc.stdout}")
    return proc.stdout


def read_symbols(tool_prefix: str, elf: str) -> dict[str, int]:
    out = run_tool(tool_prefix, "nm", ["-n", elf])
    symbols: dict[str, int] = {}
    for line in out.splitlines():
        match = re.match(r"^([0-9A-Fa-f]{8})\s+[A-Za-z]\s+(\S+)\s*$", line)
        if match:
            symbols[match.group(2)] = int(match.group(1), 16)
    return symbols




def read_sections(tool_prefix: str, elf: str) -> dict[str, dict[str, int | str]]:
    out = run_tool(tool_prefix, "readelf", ["-W", "-S", elf])
    sections: dict[str, dict[str, int | str]] = {}
    pattern = re.compile(
        r"^\s*\[\s*\d+\]\s+(\S+)\s+(\S+)\s+"
        r"([0-9A-Fa-f]+)\s+[0-9A-Fa-f]+\s+([0-9A-Fa-f]+)"
    )
    for line in out.splitlines():
        match = pattern.match(line)
        if match:
            sections[match.group(1)] = {
                "type": match.group(2),
                "addr": int(match.group(3), 16),
                "size": int(match.group(4), 16),
            }
    return sections


def read_load_segments(tool_prefix: str, elf: str) -> list[dict[str, int | str]]:
    out = run_tool(tool_prefix, "readelf", ["-W", "-l", elf])
    segments: list[dict[str, int | str]] = []
    for line in out.splitlines():
        parts = line.split()
        if not parts or parts[0] != "LOAD" or len(parts) < 8:
            continue
        try:
            segments.append(
                {
                    "offset": int(parts[1], 16),
                    "vaddr": int(parts[2], 16),
                    "paddr": int(parts[3], 16),
                    "filesz": int(parts[4], 16),
                    "memsz": int(parts[5], 16),
                    # readelf prints executable flags as two tokens ("R E").
                    "flags": "".join(parts[6:-1]),
                }
            )
        except ValueError:
            continue
    return segments


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("elf", help="path to System ELF (e.g. build/hp39gii/System/FlintOS-hp39gii-sys.elf)")
    parser.add_argument("--tool-prefix", default="arm-none-eabi-", help="binutils prefix")
    args = parser.parse_args()

    symbols = read_symbols(args.tool_prefix, args.elf)
    segments = read_load_segments(args.tool_prefix, args.elf)
    sections = read_sections(args.tool_prefix, args.elf)

    required = [
        "__init_data",
        "__data_start",
        "__data_end",
        "_sbss",
        "_ebss",
        "SYSTEM_STACK",
        "__HEAP_START",
    ]
    errors: list[str] = []
    for name in required:
        if name not in symbols:
            errors.append(f"missing linker symbol {name}")

    if not segments:
        errors.append("no LOAD segments found")

    init_section = sections.get(".init.text")
    if init_section is None:
        errors.append("missing .init.text section")
    elif init_section["addr"] != 0x00100000 or init_section["size"] < 8:
        errors.append(
            ".init.text is not the expected non-empty image prefix: "
            f"addr 0x{init_section['addr']:08x}, size 0x{init_section['size']:x}"
        )

    sysinfo_section = sections.get(".sysinfo.data")
    if sysinfo_section is None:
        errors.append("missing .sysinfo.data timestamp section")
    elif sysinfo_section["size"] < 16:
        errors.append(f".sysinfo.data timestamp section is too small: 0x{sysinfo_section['size']:x} bytes")

    if errors:
        for error in errors:
            print(f"error: {error}")
        return 1

    data_start = symbols["__data_start"]
    data_end = symbols["__data_end"]
    bss_start = symbols["_sbss"]
    bss_end = symbols["_ebss"]
    system_stack = symbols["SYSTEM_STACK"]
    heap_start = symbols["__HEAP_START"]
    init_data = symbols["__init_data"]

    if data_start < RESERVED_END:
        errors.append(
            f".data starts at 0x{data_start:08x}, inside/below the Giac reserved end 0x{RESERVED_END:08x}"
        )

    if not data_start <= data_end <= bss_start <= bss_end:
        errors.append(
            "unexpected data/BSS ordering: "
            f"data 0x{data_start:08x}..0x{data_end:08x}, bss 0x{bss_start:08x}..0x{bss_end:08x}"
        )

    if system_stack % 8:
        errors.append(f"SYSTEM_STACK is not 8-byte aligned: 0x{system_stack:08x}")

    if heap_start < system_stack:
        errors.append(
            f"heap starts below SYSTEM_STACK: heap 0x{heap_start:08x}, stack 0x{system_stack:08x}"
        )

    data_segment = None
    for segment in segments:
        vaddr = int(segment["vaddr"])
        memsz = int(segment["memsz"])
        flags = str(segment["flags"])
        writable = "W" in flags
        executable = "X" in flags or "E" in flags

        if writable and executable:
            errors.append(f"RWX LOAD segment at vaddr 0x{vaddr:08x}")

        if writable and memsz and vaddr < RESERVED_END and vaddr + memsz > RESERVED_START:
            errors.append(
                "writable LOAD segment overlaps Giac fixed storage: "
                f"0x{vaddr:08x}..0x{vaddr + memsz:08x} intersects "
                f"0x{RESERVED_START:08x}..0x{RESERVED_END:08x}"
            )

        if vaddr == data_start:
            data_segment = segment

    if data_segment is None:
        errors.append(f"no LOAD segment starts at __data_start 0x{data_start:08x}")
    elif int(data_segment["paddr"]) != init_data:
        errors.append(
            "__init_data does not match the .data LMA: "
            f"symbol 0x{init_data:08x}, segment paddr 0x{int(data_segment['paddr']):08x}"
        )

    if errors:
        for error in errors:
            print(f"error: {error}")
        return 1

    print(
        "memory layout OK: "
        f"data=0x{data_start:08x}..0x{data_end:08x}, "
        f"bss=0x{bss_start:08x}..0x{bss_end:08x}, "
        f"heap=0x{heap_start:08x}, reserved Giac slab untouched"
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
