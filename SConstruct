# -*- mode: python; coding: utf-8 -*-
"""
FlintOS unified SCons build system.

Common usage:
    scons -j$(nproc)                          # Build OSLoader.sb + FlintOS.sys + host tools
    scons -j$(nproc) check                    # Run all 5 build-time & host regression checks
    scons host-tests                          # Build & run native host regression tests
    scons edb_flash_loader                    # Flash OSLoader.sb via edb
    scons edb_flash_sys                       # Flash FlintOS.sys via edb
    scons flash                               # Download OSLoader.sb into RAM via sbloader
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
    BoolVariable(
        "usb_charging",
        "Enable experimental USB NiMH battery charging (NEVER enable with alkaline cells)",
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
  (default)             Build OSLoader.sb, FlintOS.sys, rom.elf, sys.elf (and host tools)
  check                 Run reg_verify, edb-host, host-tests, check-memory-layout, check-mmu-asm
  OSLoader.sb           Build Bootloader SB image
  FlintOS.sys           Build FlintOS System image
  reg_verify            Compile-time typed register model static_assert checks
  regmodel-regen        Regenerate Bootloader typed register model from git history
  check-mmu-asm         Verify Bootloader ELF segments and ARM926 CP15 c1/c2 sequences
  check-memory-layout   Verify System ELF segments and reserved Giac slab boundaries
  host-tests            Build and run all native host regression tests
  sbtools-host          Build native elftosb and sbloader
  edb-host              Build native edb flashing utility
  sdl2                  Build optional native desktop SDL2 port (build/sdl2/flintos-sdl2)
  flash                 Download OSLoader.sb to RAM via sbloader (HID recovery mode)
  edb_flash_loader      Flash OSLoader.sb to NAND page 1408 via edb
  edb_flash_sys         Flash FlintOS.sys to NAND page 1984 via edb
  mscmode               Switch calculator into USB MSC data mode via edb
  reboot                Reboot calculator via edb
"""
)
BUILD_DIR = str(seed["build_dir"]).rstrip("/\\") or "build"
USB_CHARGING = bool(seed["usb_charging"])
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
    CPPDEFINES=[f"CONFIG_ENABLE_USB_CHARGING={1 if USB_CHARGING else 0}"],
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
UV_BIN = find_required_tool(
    ["uv"],
    "Install uv (https://docs.astral.sh/uv/) or add it to PATH (needed for CJK glyph generation).",
)

# Export shared build context to SConscripts
Export(
    "arm_env",
    "host_env",
    "BUILD_DIR",
    "BUILD_STAMP",
    "USB_CHARGING",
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
Export("core_info")

hp39gii_out = SConscript("Ports/hp39gii/SConscript")
SConscript("Ports/sdl2/SConscript")
test_out = SConscript("Tests/host/SConscript")

# ---------------------------------------------------------------------------
# Compilation database & aggregate aliases
# ---------------------------------------------------------------------------
default_targets = [
    hp39gii_out["osloader_sb"],
    hp39gii_out["rom_elf"],
    hp39gii_out["flintos_sys"],
    hp39gii_out["sys_elf"],
]
if not IS_WINDOWS:
    default_targets.extend([host_tools["elftosb"], host_tools["sbloader"], host_tools["edb"]])

if GEN_COMPDB:
    compdb = arm_env.CompilationDatabase(f"#/{BUILD_DIR}/compile_commands.json")
    Alias("compdb", compdb)
    default_targets.append(compdb)

Default(default_targets)

check_targets = [
    hp39gii_out["reg_verify"],
    hp39gii_out["check_mmu_asm"],
    hp39gii_out["check_memory_layout"],
    test_out["host_tests"],
]
if not IS_WINDOWS:
    check_targets.append(host_tools["edb"])

Alias("check", check_targets)
