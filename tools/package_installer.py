#!/usr/bin/env python3
"""
Clean-Room Windows Portable Release Packager for StrangleholdRecomp.

Creates a RecompLauncher-compatible portable ZIP archive
(`out/dist/StrangleholdRecomp-Windows-x64.zip`) containing ONLY:
  - StrangleholdRecomp.exe (native Win32 GUI/RecompLauncher wrapper & local builder)
  - recomplauncher.json (RecompLauncher metadata at the top level)
  - README.md (documentation & Clean-Room notice)

Optionally includes Clean-Room source directories with `--include-sources`.
Strictly refuses to package any copyrighted game files, default.xex, generated/
recompiled C++, local_game_data/, config.toml, or prebuilt stranglehold.exe.
"""

from __future__ import annotations

import argparse
import io
import json
import os
import sys
import tarfile
import zipfile
from pathlib import Path

FORBIDDEN_EXTS = {
    ".iso", ".xiso", ".xex", ".xex2", ".xbe", ".god", ".stfs", ".svod",
    ".xxx", ".upk", ".umap", ".tfc", ".pcc", ".bik", ".bk2", ".xma", ".xma2",
    ".dll", ".so", ".pdb", ".lib", ".obj", ".o", ".bin", ".img",
    ".ger", ".eng", ".fra", ".ita", ".spa", ".int",
}

FORBIDDEN_NAMES = {
    "stranglehold",
    "stranglehold.exe",
    "default.xex",
    "coalesced.ini",
    "config.toml",
}

ROOT_ALLOWED_FILES = {
    ".gitignore",
    "ARCHITECTURE.md",
    "CMakeLists.txt",
    "CMakePresets.json",
    "README.md",
    "README_de.md",
    "ROADMAP.md",
    "config.toml.example",
    "recomplauncher.json",
    "stranglehold_manifest.toml",
}

ROOT_ALLOWED_DIRS = {
    "config",
    "installer",
    "src",
    "tests",
    "tools",
}


def audit_and_collect(repo_root: Path) -> list[tuple[Path, str]]:
    items: list[tuple[Path, str]] = []

    for name in sorted(ROOT_ALLOWED_FILES):
        fp = repo_root / name
        if fp.is_file():
            items.append((fp, name))

    for dname in sorted(ROOT_ALLOWED_DIRS):
        dpath = repo_root / dname
        if not dpath.is_dir():
            continue
        for root, dirs, files in os.walk(dpath):
            dirs[:] = sorted(d for d in dirs if d not in ("__pycache__", "generated"))
            for fn in sorted(files):
                fp = Path(root) / fn
                rel = fp.relative_to(repo_root).as_posix()
                ext = fp.suffix.lower()
                if ext in FORBIDDEN_EXTS or fn.lower() in FORBIDDEN_NAMES:
                    raise RuntimeError(f"CLEAN-ROOM VIOLATION: forbidden file detected: {rel}")
                items.append((fp, rel))

    return items


def make_linux_recomplauncher_json(src_path: Path) -> bytes:
    data = json.loads(src_path.read_text(encoding="utf-8"))
    data["start"]["program"] = ["StrangleholdRecomp"]
    data["prepare"]["program"] = ["StrangleholdRecomp"]
    data["prepare"]["done"] = [
        "{data}/build/stranglehold",
        "{data}/build/build_version.txt",
    ]
    if "exit_codes" in data and "3" in data["exit_codes"]:
        data["exit_codes"]["3"] = (
            "Stranglehold has not been built yet. Run Set Up to compile stranglehold from your copy."
        )
    return (json.dumps(data, indent=2) + "\n").encode("utf-8")


def main() -> int:
    parser = argparse.ArgumentParser(description="Package Clean-Room StrangleholdRecomp release.")
    parser.add_argument(
        "--platform",
        default="windows-x64",
        choices=("windows-x64", "linux-x64"),
        help="Target release platform (default: windows-x64).",
    )
    parser.add_argument(
        "--setup-exe",
        default=None,
        help="Path to built Release StrangleholdRecomp binary.",
    )
    parser.add_argument(
        "--out",
        default=None,
        help="Output archive path (.zip for Windows, .tar.gz for Linux).",
    )
    parser.add_argument(
        "--include-sources",
        action="store_true",
        help="Also include Clean-Room source files in the archive.",
    )
    args = parser.parse_args()

    is_linux = args.platform == "linux-x64"
    default_exe = (
        "out/build/linux-amd64/Release/StrangleholdRecomp"
        if is_linux
        else "out/build/win-amd64/Release/StrangleholdRecomp.exe"
    )
    default_out = (
        "out/dist/StrangleholdRecomp-Linux-x86_64.tar.gz"
        if is_linux
        else "out/dist/StrangleholdRecomp-Windows-x64.zip"
    )
    exe_arg = args.setup_exe or default_exe
    out_arg = args.out or default_out

    repo_root = Path(__file__).resolve().parent.parent
    setup_exe = (repo_root / exe_arg).resolve() if not Path(exe_arg).is_absolute() else Path(exe_arg)
    out_archive = (repo_root / out_arg).resolve() if not Path(out_arg).is_absolute() else Path(out_arg)

    if not setup_exe.is_file():
        print(f"[ERROR] Executable not found: {setup_exe}", file=sys.stderr)
        print("        Build it first with: python tools/build.py --installer-only --config Release", file=sys.stderr)
        return 1

    clean_items = audit_and_collect(repo_root)
    out_archive.parent.mkdir(parents=True, exist_ok=True)

    if is_linux:
        linux_manifest = make_linux_recomplauncher_json(repo_root / "recomplauncher.json")
        with tarfile.open(out_archive, "w:gz") as tf:
            ti_exe = tf.gettarinfo(str(setup_exe), arcname="StrangleholdRecomp")
            ti_exe.mode = 0o755
            with open(setup_exe, "rb") as fp:
                tf.addfile(ti_exe, fp)

            ti_json = tarfile.TarInfo("recomplauncher.json")
            ti_json.size = len(linux_manifest)
            ti_json.mode = 0o644
            tf.addfile(ti_json, io.BytesIO(linux_manifest))

            readme_fp = repo_root / "README.md"
            if not readme_fp.is_file():
                raise FileNotFoundError(f"Required release file missing: {readme_fp}")
            tf.add(str(readme_fp), arcname="README.md")

            entry_count = 2
            if args.include_sources:
                for fp, arcname in clean_items:
                    if arcname in ("recomplauncher.json", "README.md"):
                        continue
                    tf.add(str(fp), arcname=arcname)
                    entry_count += 1
        exe_label = "StrangleholdRecomp"
    else:
        with zipfile.ZipFile(out_archive, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=9) as zf:
            zf.write(setup_exe, "StrangleholdRecomp.exe")
            if args.include_sources:
                for fp, arcname in clean_items:
                    zf.write(fp, arcname)
                entry_count = len(clean_items)
            else:
                for name in ("recomplauncher.json", "README.md"):
                    fp = repo_root / name
                    if not fp.is_file():
                        raise FileNotFoundError(f"Required release file missing: {fp}")
                    zf.write(fp, name)
                entry_count = 2
        exe_label = "StrangleholdRecomp.exe"

    arc_sz = out_archive.stat().st_size
    print(f"[OK] Packaged Clean-Room release: {out_archive} ({arc_sz / 1024:.1f} KiB)")
    print(f"     Entries: {exe_label} + {entry_count} Clean-Room files")
    print("     Clean-Room audit: 0 proprietary assets, 0 generated files, 0 game binaries")
    return 0


if __name__ == "__main__":
    sys.exit(main())
