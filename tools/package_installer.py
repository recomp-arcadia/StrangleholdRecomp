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
import os
import sys
import zipfile
from pathlib import Path

FORBIDDEN_EXTS = {
    ".iso", ".xiso", ".xex", ".xex2", ".xbe", ".god", ".stfs", ".svod",
    ".xxx", ".upk", ".umap", ".tfc", ".pcc", ".bik", ".bk2", ".xma", ".xma2",
    ".dll", ".pdb", ".lib", ".obj", ".o", ".bin", ".img",
    ".ger", ".eng", ".fra", ".ita", ".spa", ".int",
}

FORBIDDEN_NAMES = {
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


def main() -> int:
    parser = argparse.ArgumentParser(description="Package Clean-Room StrangleholdRecomp Windows release.")
    parser.add_argument(
        "--setup-exe",
        default="out/build/win-amd64/Release/StrangleholdRecomp.exe",
        help="Path to built Release StrangleholdRecomp.exe.",
    )
    parser.add_argument(
        "--out",
        default="out/dist/StrangleholdRecomp-Windows-x64.zip",
        help="Output ZIP path.",
    )
    parser.add_argument(
        "--include-sources",
        action="store_true",
        help="Also include Clean-Room source files in the ZIP.",
    )
    args = parser.parse_args()

    repo_root = Path(__file__).resolve().parent.parent
    setup_exe = (repo_root / args.setup_exe).resolve() if not Path(args.setup_exe).is_absolute() else Path(args.setup_exe)
    out_zip = (repo_root / args.out).resolve() if not Path(args.out).is_absolute() else Path(args.out)

    if not setup_exe.is_file():
        print(f"[ERROR] Executable not found: {setup_exe}", file=sys.stderr)
        print("        Build it first with: python tools/build.py --installer-only --config Release", file=sys.stderr)
        return 1

    clean_items = audit_and_collect(repo_root)
    out_zip.parent.mkdir(parents=True, exist_ok=True)

    with zipfile.ZipFile(out_zip, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=9) as zf:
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

    zip_sz = out_zip.stat().st_size
    print(f"[OK] Packaged Clean-Room release: {out_zip} ({zip_sz / 1024:.1f} KiB)")
    print(f"     Entries: StrangleholdRecomp.exe + {entry_count} Clean-Room files")
    print("     Clean-Room audit: 0 proprietary assets, 0 generated files, 0 game binaries")
    return 0


if __name__ == "__main__":
    sys.exit(main())
