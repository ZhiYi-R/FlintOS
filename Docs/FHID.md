# FlintOS USB HID Protocol (FHID v2)

FlintOS firmware and FlintOS Manager communicate over a single vendor-defined USB HID interface. Wire reports are 64 bytes with no report ID. Host HID APIs that prepend a report-ID byte use a 65-byte buffer starting with `0x00`; that leading byte is stripped on the wire.

## Frame format

All multi-byte integers are little-endian.

| Bytes | Meaning |
| --- | --- |
| 0 | `F` (`0x46`) |
| 1 | `H` (`0x48`) |
| 2 | wire version (`2`) |
| 3 | kind in bits 0..6; final-fragment flag in bit 7 |
| 4 | opcode (nonzero) |
| 5 | payload length in this frame (`0..54`) |
| 6..7 | transaction ID (`u16`, nonzero) |
| 8..9 | fragment index (`u16`) |
| 10..63 | payload, zero-padded to 64 bytes |

Kinds: `Request = 0`, `Response = 1`, `Ack = 2`. Non-final `Request` and `Response` frames carry 54 payload bytes. Zero-length payloads are valid for single-frame requests (`fragment = 0`, final) and `Ack` frames (always final and empty). Receivers require 64-byte normalized reports and ignore trailing padding; encoders reject out-of-range fields.

Opcodes: `Hello = 0x01`, `Info = 0x02`, `Power = 0x03`, `CalcStart = 0x10`, `CalcPoll = 0x11`, `CalcCancel = 0x12`, `DiskInfo = 0x20`, `DiskFormat = 0x21`, `DiskSelfTest = 0x22`, `FileList = 0x30`, `FileMutate = 0x31`, `StreamOpen = 0x40`, `StreamRead = 0x41`, `StreamWrite = 0x42`, `StreamClose = 0x43`. Any other nonzero opcode is decoded so the device can reply with `Unsupported`.

## RPC rules

One RPC runs at a time. Request and response fragments count independently from zero, up to 2060 logical bytes per direction (including the leading response status byte).

The device sends an `Ack` after every second non-final request fragment (`1, 3, 5, ...`), keeping at most two OUT reports in flight. Each `Ack` echoes the opcode, transaction ID, and accepted fragment index. The final request fragment produces the response directly; response fragments are read by the host without `Ack`.

Every response starts with a 1-byte status: `OK = 0`, `BadCmd = 1`, `BadArg = 2`, `Busy = 3`, `Timeout = 4`, `CrcErr = 5`, `IoErr = 6`, `Unsupported = 7`, `InvalidImage = 8`, `NotFound = 9`, `Denied = 10`. Payload layouts below omit this leading status byte.

Fragment `0` starts a new request. Out-of-order fragments, mismatched transaction IDs or opcodes, malformed reports, and messages over 2060 bytes discard the partial request. USB disconnect, reset, or unconfiguration aborts partial requests and active streams. `Hello` is read-only and leaves active streams untouched.

## Common values

Protocol version: `0x0200`. Models: `HP 39GII = 1`, `HP Prime Rev.C = 2`. Stages: `Bootloader = 1`, `OS = 2`.

Maximum stream chunk: 2048 bytes. CRC32 is standard IEEE CRC32 (reflected polynomial `0xedb88320`, initial/final XOR `0xffffffff`, empty input = `0`). Stream chunk CRCs are cumulative from offset `0` of the opened range. Write `StreamOpen` carries the final CRC32 of the entire stream (including `0` for empty writes).

Capability bits in `Hello` and `Info`:

| Bit | Meaning | Bit | Meaning |
| --- | --- | --- | --- |
| 0 | Info | 11 | FAT mounted |
| 1 | Remote calculation | 12 | `FLINTOS.ROM` present |
| 2 | System image write | 13 | `STOCK_OS.ROM` present |
| 3 | RAM image boot | 14 | USB High Speed active |
| 4 | NAND read | 15 | File read and listing |
| 5 | FAT format | 16 | File write and mutation |
| 6 | NAND self-test | 17 | Raw NAND restore (system region) |
| 7 | Reboot | 18 | Loader image write |
| 8 | Power off | 19 | Log (reserved) |
| 9 | Reboot to bootloader | 20 | Screenshot (reserved) |
| 10 | NAND writable | | |

Power actions: `Reboot = 1`, `Bootloader = 2`, `Off = 3`.
Stream resources: `File = 1`, `Nand = 2`, `SystemImage = 3`, `LoaderImage = 4`, `RamImage = 5`, `Log = 6`, `Screenshot = 7`.
Stream access: `Read = 0`, `Write = 1`.
Close actions: `Abort = 0`, `Finish = 1`, `FinishAndBoot = 2`.

## Commands

### Hello (`0x01`)

Request: empty. Response: `[model:u8, stage:u8, protocol_version:u16, caps:u32]`.

### Info (`0x02`)

Request: empty. Response: 128 bytes (unavailable fields are zero).

| Offset | Fields |
| --- | --- |
| 0 | `protocol_version:u16, model:u8, stage:u8, caps:u32` |
| 8 | `cpu_hz:u32, hclk_hz:u32, pclk_hz:u32, battery_mv:u32` |
| 24 | `heap_free_bytes:u32, heap_total_bytes:u32, storage_free_kib:u32, storage_total_kib:u32` |
| 40 | `nand_virtual_bytes:u32, flintos_rom_bytes:u32, stock_rom_bytes:u32, uptime_ms:u32` |
| 56 | `dram_base:u32, dram_limit:u32, loader_base:u32, reserved:u32` |
| 72 | `firmware_version:char[32], platform_name:char[24]` (NUL-terminated) |

### Power (`0x03`)

Request: `[action:u8]`. Response: empty. Action runs after the response is queued.

### CalcStart (`0x10`)

Request: `[flags:u8, zero:u8, length:u16, expression:UTF-8]`. `length` is `1..191`, matches the trailing byte count, and contains no NUL. Flags: bit 0 = approximate, bit 1 = angle override, bit 2 = degrees (`1`) or radians (`0`), bit 3 = history sync hint. Response: empty or `Busy`.

### CalcPoll (`0x11`)

Request: empty. Returns `Busy` while running and `NotFound` when idle. Completed jobs are consumed and return `[calc_status:u8, is_approx:u8, out_len:u16, alt_len:u16, zero:u16, elapsed_ms:u32, output, alternate]` (UTF-8 without NUL). Calc statuses: `0` ok, `1` syntax error, `2` aborted, `3` out of memory, `4` evaluation error, `5` result too large.

### CalcCancel (`0x12`)

Request: empty. Response: empty. Cancellation is asynchronous; `CalcPoll` returns the aborted result once the worker stops.

### DiskInfo (`0x20`)

Request: empty. Response: `[blocks:u32, pages_per_block:u32, page_size:u32, address_kind:u8]`. `address_kind = 0` for physical NAND (HP 39GII), `1` for virtual BFX NAND (HP Prime Rev.C). Both use 64 pages × 2048 bytes per block.

### DiskFormat (`0x21`)

Request: `[magic:u32]` (`0x464d5431`, `"FMT1"`). Response: `[sector_count:u32]` (512-byte sectors).

### DiskSelfTest (`0x22`)

Request: empty. Response (returned on both pass and fail): twelve `u32` fields — `step`, `lock_mode`, `nfstat`, `nfsblk`, `nfeblk`, `nfcont`, `gpldat`, `nand_status`, `ecc_err0`, `nfconf`, `boot_nfcont`, `boot_nfconf`.

### FileList (`0x30`)

Request: `[cursor:u32, path:UTF-8]`. Cursor `0` opens a listing; nonzero continues it. EOF returns `[0xffffffff:u32]`. Otherwise returns `[next:u32, kind:u8, size:u32, name:UTF-8]` (`0` = file, `1` = directory).

Paths are canonical absolute UTF-8 strings (`1..255` bytes) with no empty segments, `.` / `..`, NUL, `\`, `:`, control characters, or trailing `.` / space. `/` is valid for listing only. `/FHID.TMP` and `/.fhid-upload.tmp` are reserved (case-insensitive). Mutators and file writes deny `/FLINTOS.ROM`, `/STOCK_OS.ROM`, and protected config files (`/flintos_config.*`, `/existos_config.*`).

### FileMutate (`0x31`)

Request: `[op:u8, length:u16, path:bytes, tail:bytes]`. Ops: `1` mkdir, `2` delete, `3` recursive delete, `4` rename (`tail` is the destination path). Returns empty on success after syncing storage, or `Busy` while a stream is active.

### StreamOpen (`0x40`)

Request: `[resource:u8, access:u8, flags:u16, base:u32, size:u32, crc32:u32, key:UTF-8]`. Read streams require `crc32 = 0`. One stream can be active at a time (`Busy` if already open). Response: `[id:u32, actual_size:u32, max_chunk:u16]` (`id` is monotonic and nonzero).

### StreamRead (`0x41`)

Request: `[id:u32, offset:u32, count:u16]` (`count` in `1..2048`, sequential `offset`). Response: `[crc32:u32, flags:u32, data]`. On HP 39GII raw NAND reads, `flags` bit 0 marks an uncorrectable ECC page.

### StreamWrite (`0x42`)

Request: `[id:u32, offset:u32, crc32:u32, data]` (`1..2048` bytes, sequential `offset`). Cumulative `crc32` is checked before writing to the backend. Response: `[next_offset:u32]`.

### StreamClose (`0x43`)

Request: `[id:u32, action:u8]`. `id = 0` with `Abort` is an idempotent abort (returns `OK` even if no stream is open). Otherwise `id` must match the active stream.

`Finish` and `FinishAndBoot` require all bytes in the opened range to be transferred, and write streams must match the `StreamOpen` CRC32 (`CrcErr` aborts the stream). On success they return `[cumulative_crc32:u32]`. `FinishAndBoot` applies to writable `SystemImage` and `RamImage` streams (`RamImage` requires `FinishAndBoot`); the boot callback runs after the response is queued. Backend read/write errors abort the stream.

## Supported devices and commands

| Device / Stage | USB VID:PID | Capabilities |
| --- | --- | --- |
| HP Prime Rev.C OS | `CAFE:4009` | `Hello`, `Info`, `Power`, `Calc*`, `FileList`/`FileMutate`, `File` streams (write requires writable FAT) |
| HP Prime Rev.C Bootloader | `CAFE:400A` | `Hello`, `Info`, `Power`, `DiskInfo`, `DiskFormat`, `DiskSelfTest`, `Nand` read, `FileList`/`File` read, `SystemImage` write, `RamImage` write |
| HP 39GII OS | `CAFE:4008` | `Hello`, `Info`, `Power`, `Calc*`, `FileList`/`FileMutate`, `File` streams |
| HP 39GII Bootloader (maintenance) | `CAFE:4008` | `Hello`, `Info`, `Power`, `DiskInfo`, `FileList`/`File` read (when FTL FAT mounts), raw `Nand` read, raw `Nand` write (blocks `31..159`), `SystemImage` write, `LoaderImage` write |

HP 39GII bootloader notes:

* Storage commands are active only after entering maintenance mode (`F2`, `F3`, reboot-to-bootloader, or missing system image).
* Raw NAND addresses are absolute byte offsets. Reads are 2048-byte page-aligned chunks (one page per `StreamRead`); erased pages return `0xFF`, and ECC failures set `flags` bit 0 while returning the buffer.
* Raw NAND writes require block-aligned ranges inside blocks `31..159`.
* `SystemImage` writes start at base `0`, up to `VM_ROM_SIZE` (4 MiB), check the first-page magic (`0xef5ae0ef`, `0xfecdafde`) before erasing, read back every page, and reboot on `FinishAndBoot`.
* `LoaderImage` writes target block 22 (up to 128 KiB), verify the `STMP` header at offset 20 and exact 16-byte block count at offset 28, program with STMP metadata + readback, and write NCB/DBBT/LDLB records on `Finish`. Reboot separately via `Power`.
* Image and raw NAND writes expect `min(2048, size - offset)` bytes per `StreamWrite` at page-aligned offsets; trailing partial pages are `0xFF`-padded.
* Bootloader FAT browsing is read-only and closes on USB reset or OS handoff.
