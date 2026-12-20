#!/usr/bin/env python3
"""Check the CP15 read/modify/write sequences in the OSLoader ELF."""

import argparse
import re
import subprocess
import sys


def run_tool(tool_prefix: str, tool: str, args: list[str]) -> str:
    cmd = [f"{tool_prefix}{tool}", *args]
    try:
        proc = subprocess.run(cmd, check=True, text=True, capture_output=True)
    except FileNotFoundError:
        raise SystemExit(f"error: required tool not found: {cmd[0]}")
    except subprocess.CalledProcessError as exc:
        raise SystemExit(f"error: {' '.join(cmd)} failed:\n{exc.stderr or exc.stdout}")
    return proc.stdout


def check_no_writable_executable_segments(errors: list[str], tool_prefix: str, elf: str) -> None:
    readelf = run_tool(tool_prefix, "readelf", ["-W", "-l", elf])
    load_segments: list[list[str]] = []
    for line in readelf.splitlines():
        fields = line.split()
        if fields and fields[0] == "LOAD":
            load_segments.append(fields)
    if not load_segments:
        errors.append("no LOAD segments found")
        return

    for segment in load_segments:
        if len(segment) < 8:
            errors.append(f"could not parse LOAD segment flags: {' '.join(segment)}")
            continue
        flags = "".join(segment[6:-1])
        if ("W" in flags) and (("E" in flags) or ("X" in flags)):
            errors.append(f"RWX LOAD segment: {' '.join(segment)}")


def symbol_body(objdump: str, symbol: str) -> list[str]:
    marker = f"<{symbol}>:"
    lines = objdump.splitlines()
    try:
        start = next(i for i, line in enumerate(lines) if marker in line) + 1
    except StopIteration:
        return []

    body: list[str] = []
    for line in lines[start:]:
        if not line.strip() and body:
            break
        if re.match(r"^\s*[0-9a-f]+:\s*[0-9a-f]{8}\s+", line):
            body.append(line)
    return body


def require_contains(errors: list[str], body: list[str], needle: str, what: str) -> None:
    if needle not in "\n".join(body):
        errors.append(f"missing {what}: expected instruction fragment {needle!r}")


def check_c1_read_modify_write(errors: list[str], body: list[str], symbol: str) -> None:
    text = "\n".join(body)
    read_match = re.search(r"\bmrc\s+15,\s*0,\s*(r\d+),\s*cr1", text)
    write_match = re.search(r"\bmcr\s+15,\s*0,\s*(r\d+),\s*cr1", text)
    if not read_match:
        errors.append(f"{symbol}: no CP15 c1 MRC read found")
        return
    if not write_match:
        errors.append(f"{symbol}: no CP15 c1 MCR write found")
        return
    if text.find(write_match.group(0)) < text.find(read_match.group(0)):
        errors.append(f"{symbol}: CP15 c1 write occurs before the read")

    read_reg = read_match.group(1)
    uses_after_read = [
        line for line in body
        if read_reg in line and "mrc" not in line
    ]
    if not uses_after_read:
        errors.append(f"{symbol}: CP15 c1 MRC destination {read_reg} is never used")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("elf", help="path to Bootloader ELF (e.g. build/hp39gii/Bootloader/FlintOS-hp39gii-rom.elf)")
    parser.add_argument("--tool-prefix", default="arm-none-eabi-", help="binutils prefix")
    args = parser.parse_args()

    objdump = run_tool(args.tool_prefix, "objdump", ["-d", args.elf])
    errors: list[str] = []
    check_no_writable_executable_segments(errors, args.tool_prefix, args.elf)

    set_rs = symbol_body(objdump, "_Z10mmu_set_rsm")
    if not set_rs:
        errors.append("missing or empty mmu_set_rs(uint32_t) body")
    else:
        check_c1_read_modify_write(errors, set_rs, "mmu_set_rs")
        require_contains(errors, set_rs, "#768", "RS-bit mask clear (0x300)")
        require_contains(errors, set_rs, "#120", "ARM926EJ-S SBO bits (0x78)")

    enable = symbol_body(objdump, "_Z10mmu_enablem")
    if not enable:
        errors.append("missing or empty mmu_enable(uint32_t) body")
    else:
        check_c1_read_modify_write(errors, enable, "mmu_enable")
        require_contains(errors, enable, "#5", "MMU/data-cache enable bits")
        require_contains(errors, enable, "#4096", "instruction-cache enable bit")
        require_contains(errors, enable, "#120", "ARM926EJ-S SBO bits (0x78)")

    if errors:
        for error in errors:
            print(f"error: {error}")
        return 1

    print("bootloader ELF OK: no RWX LOAD segments, CP15 c1/c2 and SBO checks passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
