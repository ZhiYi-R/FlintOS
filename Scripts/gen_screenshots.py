"""Capture authentic FlintOS 256x127 4bpp screenshots via EmuGII.Cli.

Formats a temporary clean virtual NAND image once (so FatFs mounts cleanly with
no checkFS prompt or VARS! warning), runs scripted key sequences for 10 curated
FlintOS screens (using strictly distinct keys per invocation due to EmuGII.Cli
key-schedule handling), and writes borderless pure-grayscale 2x integer-upscaled
(512x254, PNG mode L) screenshots into Docs/Images/.

Run from the repository root::

    uv run --project Scripts python Scripts/gen_screenshots.py
"""

from __future__ import annotations

import argparse
import shutil
import subprocess
import sys
import tempfile
from dataclasses import dataclass
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parent.parent
DEFAULT_LOADER = ROOT / "build" / "hp39gii" / "Bootloader" / "FlintOS-hp39gii-rom.elf"
DEFAULT_SYS = ROOT / "build" / "hp39gii" / "System" / "FlintOS-hp39gii.sys"
DEFAULT_OUT_DIR = ROOT / "Docs" / "Images"
DEFAULT_CLI = ROOT.parent / "EmuGII" / "src" / "EmuGII.Cli" / "bin" / "Release" / "net10.0" / "EmuGII.Cli"

KeyEvent = tuple[int, str, int]  # (at_ms, Hp39Key_name, hold_ms)


@dataclass(frozen=True)
class ShotSpec:
    filename: str
    run_ms: int
    keys: tuple[KeyEvent, ...]
    use_nand: bool = True
    description: str = ""


SHOTS: tuple[ShotSpec, ...] = (
    ShotSpec(
        filename="screen_boot.png",
        run_ms=1050,
        keys=(),
        use_nand=False,
        description="Bootloader Concept B splash + progress bar",
    ),
    ShotSpec(
        filename="screen_desktop_apps.png",
        run_ms=3200,
        keys=((1000, "Home", 1500),),
        description="4bpp Chinese desktop Apps launcher",
    ),
    ShotSpec(
        filename="screen_sys.png",
        run_ms=3600,
        keys=((1000, "Home", 1500), (2700, "F4", 180)),
        description="System status monitor (Sys)",
    ),
    ShotSpec(
        filename="screen_info.png",
        run_ms=3600,
        keys=((1000, "Home", 1500), (2700, "F6", 180)),
        description="About & shortcut reference (Info) with Concept B emblem",
    ),
    ShotSpec(
        filename="screen_calc_cas.png",
        run_ms=8500,
        keys=(
            (2400, "Shift", 150),
            (2700, "F1", 150),
            (3000, "Down", 150),
            (3300, "Right", 150),
            (3600, "F5", 150),
            (3900, "Num1", 150),
            (4200, "Divide", 150),
            (4500, "XtThetaN", 150),
            (4800, "X2", 150),
            (5100, "Add", 150),
            (5400, "Num4", 150),
            (5800, "Enter", 150),
        ),
        description="Calc 2D natural symbolic integration int(1/(x^2+4), x)",
    ),
    ShotSpec(
        filename="screen_calc_templates.png",
        run_ms=3500,
        keys=((2500, "Shift", 150), (2800, "F1", 150)),
        description="Calc SHIFT+F1 4x3 visual math template palette",
    ),
    ShotSpec(
        filename="screen_plot2d.png",
        run_ms=4300,
        keys=((2500, "Plot", 150), (3200, "Num5", 150), (3600, "Right", 150)),
        description="2D function plot f1=sin(x) with live dy/dx slope",
    ),
    ShotSpec(
        filename="screen_sysplot_bode.png",
        run_ms=4800,
        keys=((2500, "Shift", 150), (2800, "F6", 150)),
        description="s-domain Bode plot for 10/(s*(s+1)*(s+5)) with PM/GM",
    ),
    ShotSpec(
        filename="screen_ee_formulas.png",
        run_ms=3800,
        keys=((2500, "Shift", 150), (2800, "F5", 150)),
        description="Electrical engineering formula browser (196 formulas)",
    ),
    ShotSpec(
        filename="screen_surface3d.png",
        run_ms=5000,
        keys=((1000, "Home", 1500), (2700, "Num3", 180)),
        description="Standalone 3D surface plotter z=sin(x)*cos(y)",
    ),
)


def validate_distinct_keys(shots: tuple[ShotSpec, ...]) -> None:
    """EmuGII.Cli overwrites duplicate keys inside its foreach loop."""
    for shot in shots:
        names = [k[1].lower() for k in shot.keys]
        if len(names) != len(set(names)):
            raise ValueError(f"{shot.filename} repeats a key name: {names}")


def run_cli(
    cli: Path,
    loader: Path,
    sys_img: Path,
    run_ms: int,
    keys: tuple[KeyEvent, ...],
    nand: Path | None = None,
    pgm_out: Path | None = None,
) -> subprocess.CompletedProcess[str]:
    cmd = [
        str(cli),
        "--loader", str(loader),
        "--sys", str(sys_img),
        "--ms", str(run_ms),
    ]
    if nand is not None:
        cmd.extend(["--nand", str(nand)])
    if pgm_out is not None:
        cmd.extend(["--pgm", str(pgm_out)])
    for at_ms, key_name, hold_ms in keys:
        cmd.extend(["--key", str(at_ms), key_name, str(hold_ms)])

    res = subprocess.run(cmd, text=True, capture_output=True, check=False)
    if res.returncode != 0:
        sys.stderr.write(res.stdout)
        sys.stderr.write(res.stderr)
        raise RuntimeError(f"EmuGII.Cli failed (exit {res.returncode}): {' '.join(cmd)}")
    return res


def format_clean_nand(cli: Path, loader: Path, sys_img: Path, clean_nand: Path) -> None:
    print(f"Formatting clean virtual NAND: {clean_nand}")
    res = run_cli(
        cli=cli,
        loader=loader,
        sys_img=sys_img,
        run_ms=5500,
        keys=((1500, "F2", 200),),
        nand=clean_nand,
    )
    if not clean_nand.exists() or clean_nand.stat().st_size == 0:
        raise RuntimeError("Clean NAND file was not created by EmuGII.Cli")
    for line in res.stderr.splitlines():
        if "NAND" in line or "LCD On" in line or "MMU=" in line:
            print(f"  {line}")


def save_png_2x_grayscale(pgm_path: Path, png_path: Path, scale: int = 2) -> tuple[tuple[int, int], int]:
    with Image.open(pgm_path) as im:
        gray = im.convert("L")
        up = gray.resize((gray.width * scale, gray.height * scale), Image.Resampling.NEAREST)
        png_path.parent.mkdir(parents=True, exist_ok=True)
        up.save(png_path, format="PNG", optimize=True)
        uniq = len(set(up.get_flattened_data()))
        return up.size, uniq


def resolve_cli(explicit: str | None) -> Path:
    if explicit:
        p = Path(explicit).expanduser().resolve()
        if not p.is_file():
            raise FileNotFoundError(f"EmuGII.Cli not found at {p}")
        return p
    if DEFAULT_CLI.is_file():
        return DEFAULT_CLI
    found = shutil.which("EmuGII.Cli")
    if found:
        return Path(found)
    raise FileNotFoundError(
        f"EmuGII.Cli not found (checked {DEFAULT_CLI} and PATH). Pass --cli <path>."
    )


def main() -> None:
    parser = argparse.ArgumentParser(description="Capture FlintOS screenshots via EmuGII.Cli")
    parser.add_argument("--cli", help="Path to EmuGII.Cli executable")
    parser.add_argument("--loader", type=Path, default=DEFAULT_LOADER)
    parser.add_argument("--sys", dest="sys_img", type=Path, default=DEFAULT_SYS)
    parser.add_argument("--out-dir", type=Path, default=DEFAULT_OUT_DIR)
    parser.add_argument("--work-dir", type=Path, help="Temp directory for virtual NAND and PGMs")
    parser.add_argument("--scale", type=int, default=2, help="Integer nearest-neighbor upscale factor")
    parser.add_argument("--only", nargs="*", help="Only capture matching filenames (e.g. screen_calc_cas.png)")
    args = parser.parse_args()

    validate_distinct_keys(SHOTS)
    cli = resolve_cli(args.cli)
    if not args.loader.is_file():
        raise FileNotFoundError(f"Loader not found: {args.loader}")
    if not args.sys_img.is_file():
        raise FileNotFoundError(f"System image not found: {args.sys_img}")

    selected = SHOTS
    if args.only:
        want = set(args.only)
        selected = tuple(s for s in SHOTS if s.filename in want)
        if not selected:
            raise ValueError(f"No matching shots for --only {args.only}")

    def execute_in(work: Path) -> None:
        clean_nand = work / "clean.nand"
        need_nand = any(s.use_nand for s in selected)
        if need_nand:
            if not clean_nand.exists():
                format_clean_nand(cli, args.loader, args.sys_img, clean_nand)

        for shot in selected:
            run_nand: Path | None = None
            if shot.use_nand:
                run_nand = work / "run.nand"
                shutil.copy2(clean_nand, run_nand)
            pgm_path = work / f"{Path(shot.filename).stem}.pgm"
            if pgm_path.exists():
                pgm_path.unlink()

            run_cli(
                cli=cli,
                loader=args.loader,
                sys_img=args.sys_img,
                run_ms=shot.run_ms,
                keys=shot.keys,
                nand=run_nand,
                pgm_out=pgm_path,
            )
            png_path = args.out_dir / shot.filename
            size, uniq = save_png_2x_grayscale(pgm_path, png_path, scale=args.scale)
            print(f"wrote {png_path.relative_to(ROOT) if png_path.is_relative_to(ROOT) else png_path} "
                  f"size={size[0]}x{size[1]} mode=L uniq={uniq}")

    if args.work_dir:
        args.work_dir.mkdir(parents=True, exist_ok=True)
        execute_in(args.work_dir)
    else:
        with tempfile.TemporaryDirectory(prefix="flintos_shots_") as tmp:
            execute_in(Path(tmp))


if __name__ == "__main__":
    main()
