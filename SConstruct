# -*- mode: python; coding: utf-8 -*-
"""
FlintOS unified SCons build system.

Common usage:
    scons -j$(nproc)                          # Build build/<port>/ FlintOS-<port>* + host tools
    scons -j$(nproc) port=hp39gii             # Select target port explicitly
    scons -j$(nproc) check                    # Run all build-time & host regression checks
    scons -j$(nproc) manual                   # Build Chinese PDF manuals under build/manual/
    scons host-tests                          # Build & run native host regression tests
    scons edb_flash_loader                    # Flash FlintOS-hp39gii-OSLoader.sb via edb
    scons edb_flash_sys                       # Flash FlintOS-hp39gii.sys via edb
    scons flash                               # Download FlintOS-hp39gii-OSLoader.sb into RAM via sbloader
    scons usb_charging=1 build_dir=build-chg  # Experimental NiMH USB charging build
    scons build_stamp="CI build 42"           # Custom UI build stamp
    scons V=1                                 # Show full compiler/linker commands
"""

import os
import platform
import shutil
import sys

EnsureSConsVersion(4, 0)
EnsurePythonVersion(3, 10)

# ---------------------------------------------------------------------------
# Command-line configuration variables
# ---------------------------------------------------------------------------
vars = Variables(None, ARGUMENTS)
vars.AddVariables(
    ("port", "Target embedded board port under Ports/ (e.g. hp39gii)", "hp39gii"),
    BoolVariable(
        "sdl2_compact",
        "Build SDL2 port in 131x64 1bpp compact display mode",
        False,
    ),
    BoolVariable(
        "sdl2_prime",
        "Build SDL2 port in 320x240 RGB565 HP Prime touch mode",
        False,
    ),
    BoolVariable(
        "usb_charging",
        "Enable experimental USB NiMH battery charging on HP 39GII (NEVER enable with alkaline cells)",
        False,
    ),
    BoolVariable(
        "prime_nand_ro",
        "Lock HP Prime Rev.C NAND read-only (hardware nWP low + write rejected)",
        False,
    ),
    BoolVariable(
        "prime_bl_gpio",
        "Drive HP Prime Rev.C backlight (GPB1) as plain GPIO instead of Timer 1 PWM",
        False,
    ),
    ("build_stamp", "Build stamp shown in the system UI", "Development build"),
    ("build_dir", "Output directory for all build artifacts", "build"),
    BoolVariable("compile_commands", "Generate build/compile_commands.json", True),
    BoolVariable("V", "Verbose command output", False),
    ("arm_prefix", "ARM bare-metal toolchain prefix", "arm-none-eabi-"),
)

# Read variables into a lightweight seed environment
seed = Environment(tools=[], variables=vars)
Help(vars.GenerateHelpText(seed))
Help(
    """
Targets / Aliases:
  (default)             Build build/<port>/ (FlintOS-<port>-OSLoader.sb, FlintOS-<port>.sys, ELFs) and host tools
  check                 Run reg_verify, edb-host, host-tests, check-memory-layout, check-mmu-asm
  OSLoader.sb           Build Bootloader SB image (alias for FlintOS-<port>-OSLoader.sb)
  FlintOS.sys           Build FlintOS System image (alias for FlintOS-<port>.sys)
  reg_verify            Compile-time typed register model static_assert checks
  regmodel-regen        Regenerate Bootloader typed register model from git history
  check-mmu-asm         Verify Bootloader ELF segments and ARM926 CP15 c1/c2 sequences
  check-memory-layout   Verify System ELF segments and reserved Giac slab boundaries
  host-tests            Build and run all native host regression tests
  sbtools-host          Build native elftosb and sbloader
  edb-host              Build native edb flashing utility
  sdl2                  Build optional native desktop SDL2 port (build/sdl2/flintos-sdl2)
  manual                Build Chinese PDF manuals (build/manual/FlintOS-Operation-Manual.pdf, FlintOS-Function-Manual.pdf)
  manual-operation      Build Chinese Operation Manual PDF only
  manual-function       Build Chinese Function Manual PDF only
  flash                 Download FlintOS-hp39gii-OSLoader.sb to RAM via sbloader (HID recovery mode)
  edb_flash_loader      [Legacy EDB] Flash FlintOS-hp39gii-OSLoader.sb to NAND page 1408 (FHID v2 devices use FlintOS Manager)
  edb_flash_sys         [Legacy EDB] Flash FlintOS-hp39gii.sys to NAND page 1984 (FHID v2 devices use FlintOS Manager)
  mscmode               [Legacy EDB] Switch legacy EDB bootloader into USB MSC data mode
  reboot                [Legacy EDB] Reboot legacy EDB bootloader
"""
)
BUILD_DIR = str(seed["build_dir"]).rstrip("/\\") or "build"
TARGET_PORT = str(seed["port"]).strip() or "hp39gii"
SDL2_COMPACT = bool(seed["sdl2_compact"])
SDL2_PRIME = bool(seed["sdl2_prime"])
USB_CHARGING = bool(seed["usb_charging"])
PRIME_NAND_RO = bool(seed["prime_nand_ro"])
PRIME_BL_GPIO = bool(seed["prime_bl_gpio"])
BUILD_STAMP = str(seed["build_stamp"])
VERBOSE = bool(seed["V"])
ARM_PREFIX = str(seed["arm_prefix"])
GEN_COMPDB = bool(seed["compile_commands"])
IS_WINDOWS = platform.system() == "Windows"

# Keep .sconsign.dblite cleanly inside build_dir instead of repo root
os.makedirs(BUILD_DIR, exist_ok=True)
SConsignFile(os.path.join(BUILD_DIR, ".sconsign"))
Decider("MD5-timestamp")

ROOT_DIR = Dir("#").abspath

# ---------------------------------------------------------------------------
# Helpers shared with SConscripts
# ---------------------------------------------------------------------------
def configure_pretty_output(env):
    if VERBOSE:
        return
    env["CCCOMSTR"] = "  [CC]      $TARGET"
    env["CXXCOMSTR"] = "  [CXX]     $TARGET"
    env["ASCOMSTR"] = "  [AS]      $TARGET"
    env["ASPPCOMSTR"] = "  [AS]      $TARGET"
    env["ARCOMSTR"] = "  [AR]      $TARGET"
    env["RANLIBCOMSTR"] = "  [RANLIB]  $TARGET"
    env["LINKCOMSTR"] = "  [LD]      $TARGET"


def find_required_tool(names, hint):
    for name in names:
        found = shutil.which(name)
        if found:
            return found
    print(f"error: required tool not found ({', '.join(names)}). {hint}", file=sys.stderr)
    Exit(1)


def compile_objs(env, sources, obj_root):
    """Compile repo-relative sources into explicit targets under obj_root (never pollutes source tree)."""
    objs = []
    for src in sources:
        rel = src.replace("\\", "/").lstrip("./")
        stem, _ = os.path.splitext(rel)
        target = f"#/{obj_root}/{stem}.o"
        objs.extend(env.Object(target=target, source=File(f"#/{rel}")))
    return objs


def glob_sources(rel_dir, exts=(".c", ".cpp", ".cc", ".S")):
    """Deterministically collect source files directly inside rel_dir (non-recursive)."""
    abs_dir = os.path.join(ROOT_DIR, rel_dir)
    if not os.path.isdir(abs_dir):
        return []
    found = []
    for entry in sorted(os.listdir(abs_dir)):
        if entry.endswith(exts):
            found.append(f"{rel_dir}/{entry}")
    return found


# ---------------------------------------------------------------------------
# Base environments (Cross ARM bare-metal + Native Host)
# ---------------------------------------------------------------------------
common_tools = ["default"]
if GEN_COMPDB:
    common_tools.append("compilation_db")

# Inherit PATH and uv/compiler environment cleanly
inherited_env = {
    k: v
    for k, v in os.environ.items()
    if k in ("PATH", "HOME", "USER", "TMPDIR", "TEMP", "TMP", "UV_CACHE_DIR", "UV_PROJECT_ENVIRONMENT", "PKG_CONFIG_PATH")
}

arm_env = Environment(
    ENV=inherited_env,
    tools=common_tools,
    CC=f"{ARM_PREFIX}gcc",
    CXX=f"{ARM_PREFIX}g++",
    AS=f"{ARM_PREFIX}gcc",
    ASPP=f"{ARM_PREFIX}gcc",
    AR=f"{ARM_PREFIX}gcc-ar",
    RANLIB=f"{ARM_PREFIX}gcc-ranlib",
    LINK=f"{ARM_PREFIX}g++",
    OBJCOPY=f"{ARM_PREFIX}objcopy",
    SIZE=f"{ARM_PREFIX}size",
    PROGSUFFIX="",
)
arm_env.Append(
    CPPPATH=[Dir("#"), Dir("#/Include")],
)
arm_env["ARFLAGS"] = ["rcs"]
configure_pretty_output(arm_env)

host_env = Environment(
    ENV=inherited_env,
    tools=["default"],
)
configure_pretty_output(host_env)

PYTHON3 = sys.executable
UV_BIN = shutil.which("uv")

# Export shared build context to SConscripts
Export(
    "arm_env",
    "host_env",
    "BUILD_DIR",
    "BUILD_STAMP",
    "TARGET_PORT",
    "SDL2_COMPACT",
    "SDL2_PRIME",
    "USB_CHARGING",
    "PRIME_NAND_RO",
    "PRIME_BL_GPIO",
    "IS_WINDOWS",
    "VERBOSE",
    "PYTHON3",
    "UV_BIN",
    "ROOT_DIR",
    "compile_objs",
    "glob_sources",
    "configure_pretty_output",
)

# ---------------------------------------------------------------------------
# Sub-builds
# ---------------------------------------------------------------------------
host_tools = SConscript("tools/SConscript")
Export("host_tools")

core_info = SConscript("Core/SConscript")
classic_frontend = SConscript("Frontends/classic/SConscript")
prime_frontend = SConscript("Frontends/prime/SConscript")
Export("core_info", "classic_frontend", "prime_frontend")

port_sconscript = f"Ports/{TARGET_PORT}/SConscript"
if not os.path.isfile(os.path.join(ROOT_DIR, port_sconscript)):
    print(f"error: unknown port '{TARGET_PORT}' (missing {port_sconscript})", file=sys.stderr)
    Exit(1)
port_out = SConscript(port_sconscript)
SConscript("Ports/sdl2/SConscript")
SConscript("Docs/manual/SConscript")
test_out = SConscript("Tests/host/SConscript")

# ---------------------------------------------------------------------------
# Compilation database & aggregate aliases
# ---------------------------------------------------------------------------
default_targets = [
    port_out[k]
    for k in ("osloader_sb", "rom_elf", "flintos_sys", "sys_elf", "flintos_rom", "loader_elf", "prime_bootloader_rom")
    if k in port_out
]
if not IS_WINDOWS:
    default_targets.extend([host_tools["elftosb"], host_tools["sbloader"], host_tools["edb"]])

if GEN_COMPDB:
    compdb = arm_env.CompilationDatabase(f"#/{BUILD_DIR}/compile_commands.json")
    Alias("compdb", compdb)
    default_targets.append(compdb)

Default(default_targets)

check_targets = [
    port_out[k]
    for k in ("reg_verify", "check_mmu_asm", "check_memory_layout", "check_prime_image", "check_prime_loader")
    if k in port_out
] + [test_out["host_tests"]]
if not IS_WINDOWS:
    check_targets.append(host_tools["edb"])

Alias("check", check_targets)
