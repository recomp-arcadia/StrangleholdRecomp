#!/usr/bin/env python3
"""
Embeds ONLY the Clean-Room CMake/C++ host source files (no game assets, no XEX,
no generated code) into a C++ header (`embedded_sources.h`) as a compressed ZIP
byte array so `StrangleholdRecomp-Setup.exe` works as a single standalone file.
"""

from __future__ import annotations

import argparse
import hashlib
import io
import os
import sys
import zipfile
from pathlib import Path

FORBIDDEN_EXTS = {
    ".iso", ".xiso", ".xex", ".xex2", ".xbe", ".god", ".stfs", ".svod",
    ".xxx", ".upk", ".umap", ".tfc", ".pcc", ".bik", ".bk2", ".xma", ".xma2",
    ".exe", ".dll", ".so", ".pdb", ".lib", ".obj", ".o", ".bin", ".img",
    ".ger", ".eng", ".fra", ".ita", ".spa", ".int",
}

FORBIDDEN_NAMES = {
    "stranglehold",
    "stranglehold.exe",
    "default.xex",
    "coalesced.ini",
    "config.toml",
}

ROOT_FILES = (
    "CMakeLists.txt",
    "CMakePresets.json",
    "stranglehold_manifest.toml",
    "config.toml.example",
)

SOURCE_DIRS = (
    "config",
    "src",
)


def _write_zip_entry(zf: zipfile.ZipFile, arcname: str, data: bytes) -> None:
    """Write a ZIP entry with a fixed, valid DOS timestamp to avoid tar.exe EINVAL on Windows."""
    zinfo = zipfile.ZipInfo(filename=arcname, date_time=(2025, 1, 1, 0, 0, 0))
    zinfo.compress_type = zipfile.ZIP_DEFLATED
    zinfo.external_attr = 0o644 << 16
    zf.writestr(zinfo, data)


def build_zip_bytes(repo_root: Path) -> tuple[bytes, int, str]:
    buf = io.BytesIO()
    count = 0
    digest = hashlib.sha256()
    with zipfile.ZipFile(buf, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=9) as zf:
        for name in ROOT_FILES:
            fp = repo_root / name
            if not fp.is_file():
                raise FileNotFoundError(f"Required Clean-Room file missing: {fp}")
            data = fp.read_bytes()
            _write_zip_entry(zf, name, data)
            digest.update(name.encode("utf-8") + b"\0")
            digest.update(data)
            count += 1

        for dname in SOURCE_DIRS:
            dpath = repo_root / dname
            if not dpath.is_dir():
                continue
            for root, dirs, files in os.walk(dpath):
                dirs[:] = sorted(d for d in dirs if d not in ("__pycache__", "generated"))
                for fn in sorted(files):
                    fp = Path(root) / fn
                    rel = fp.relative_to(repo_root).as_posix()
                    if fp.suffix.lower() in FORBIDDEN_EXTS or fn.lower() in FORBIDDEN_NAMES:
                        raise RuntimeError(f"CLEAN-ROOM VIOLATION: forbidden file {rel}")
                    data = fp.read_bytes()
                    _write_zip_entry(zf, rel, data)
                    digest.update(rel.encode("utf-8") + b"\0")
                    digest.update(data)
                    count += 1

    return buf.getvalue(), count, digest.hexdigest()


def main() -> int:
    parser = argparse.ArgumentParser(description="Generate embedded_sources.h for standalone installer.")
    parser.add_argument("--repo-root", required=True, help="Repository root directory.")
    parser.add_argument("--out", required=True, help="Output header path (embedded_sources.h).")
    args = parser.parse_args()

    repo_root = Path(args.repo_root).resolve()
    out_path = Path(args.out).resolve()
    out_path.parent.mkdir(parents=True, exist_ok=True)

    data, count, src_sha256 = build_zip_bytes(repo_root)

    lines = [
        "// Auto-generated Clean-Room source bundle (NO copyrighted game assets or recompiled code).",
        "#pragma once",
        "#include <cstddef>",
        "#include <cstdint>",
        "",
        "namespace stranglehold::installer {",
        f'inline constexpr char kEmbeddedSourcesSha256[] = "{src_sha256}";',
        f"inline constexpr std::size_t kEmbeddedSourcesFileCount = {count};",
        f"inline constexpr std::size_t kEmbeddedSourcesZipSize = {len(data)};",
        "inline constexpr std::uint8_t kEmbeddedSourcesZip[] = {",
    ]
    for i in range(0, len(data), 16):
        chunk = data[i : i + 16]
        lines.append("  " + ", ".join(f"0x{b:02x}" for b in chunk) + ",")
    lines.append("};")
    lines.append("}  // namespace stranglehold::installer")
    lines.append("")

    content = "\n".join(lines)
    if out_path.is_file() and out_path.read_text(encoding="utf-8") == content:
        return 0
    out_path.write_text(content, encoding="utf-8")
    print(f"[embed] Embedded {count} Clean-Room files ({len(data):,} bytes) into {out_path}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
