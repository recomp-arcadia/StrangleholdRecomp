#!/usr/bin/env python3
"""
Clean-Room XDVDFS (Xbox 360 GDFX/ISO) extraction helper for StrangleholdRecomp.

Extracts files from a user-supplied Xbox 360 ISO into a gitignored local working
directory (default: ./local_game_data) without ever placing proprietary assets
into tracked repository paths.

Usage:
  python tools/extract_game_data.py --iso "/path/to/Stranglehold.iso" --xex-only
  python tools/extract_game_data.py --iso "/path/to/Stranglehold.iso" --full
"""

from __future__ import annotations

import argparse
import os
import struct
import sys
from pathlib import Path
from typing import BinaryIO, Iterator, Tuple

XDVDFS_MAGIC = b"MICROSOFT*XBOX*MEDIA"
SECTOR_SIZE = 2048
KNOWN_PARTITION_OFFSETS = (
    ("XGD2", 0x0FD90000),
    ("XGD3", 0x02080000),
    ("XGD1", 0x18300000),
    ("RAW_XDVDFS", 0x00000000),
)


def find_xdvdfs_partition(fp: BinaryIO, file_size: int) -> Tuple[str, int, int, int]:
    """Locate the XDVDFS partition base offset, root sector, and root size."""
    for label, base in KNOWN_PARTITION_OFFSETS:
        hdr_off = base + 32 * SECTOR_SIZE
        if hdr_off + SECTOR_SIZE > file_size:
            continue
        fp.seek(hdr_off)
        hdr = fp.read(64)
        if len(hdr) >= 28 and hdr[:20] == XDVDFS_MAGIC:
            root_sector, root_size = struct.unpack("<II", hdr[20:28])
            return label, base, root_sector, root_size
    raise RuntimeError(
        "No valid XDVDFS (MICROSOFT*XBOX*MEDIA) partition found in the supplied ISO."
    )


def iter_xdvdfs_entries(
    fp: BinaryIO, base: int, sector: int, size: int, prefix: str = ""
) -> Iterator[Tuple[str, bool, int, int]]:
    """Yield (relative_posix_path, is_dir, start_sector, byte_size) for all entries."""
    if sector == 0 or size == 0:
        return
    fp.seek(base + sector * SECTOR_SIZE)
    data = fp.read(size)
    stack = [0]
    visited = set()

    while stack:
        off = stack.pop()
        if off in visited or off + 14 > len(data):
            continue
        visited.add(off)
        left, right, fsec, fsz, attr, nlen = struct.unpack("<HHIIBB", data[off : off + 14])
        name = data[off + 14 : off + 14 + nlen].decode("ascii", errors="replace")

        if left and left != 0xFFFF:
            stack.append(left * 4)
        if right and right != 0xFFFF:
            stack.append(right * 4)

        if not name or name in (".", ".."):
            continue

        rel_path = f"{prefix}/{name}" if prefix else name
        is_dir = bool(attr & 0x10)
        yield (rel_path, is_dir, fsec, fsz)
        if is_dir:
            yield from iter_xdvdfs_entries(fp, base, fsec, fsz, rel_path)


def extract_file(fp: BinaryIO, base: int, sector: int, size: int, dest: Path) -> None:
    dest.parent.mkdir(parents=True, exist_ok=True)
    fp.seek(base + sector * SECTOR_SIZE)
    remaining = size
    chunk_size = 4 * 1024 * 1024
    with open(dest, "wb") as out:
        while remaining > 0:
            chunk = fp.read(min(chunk_size, remaining))
            if not chunk:
                raise EOFError(f"Unexpected EOF while extracting {dest}")
            out.write(chunk)
            remaining -= len(chunk)


def resolve_iso_path(iso_arg: str) -> Path:
    p = Path(iso_arg)
    if p.is_file():
        return p
    if p.is_dir():
        isos = sorted(p.glob("*.iso"))
        if len(isos) == 1:
            return isos[0]
        if len(isos) > 1:
            raise RuntimeError(
                f"Multiple .iso files found in {p}; please pass an explicit --iso file path."
            )
    raise FileNotFoundError(f"ISO file not found: {iso_arg}")


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Clean-Room XDVDFS extractor for user-supplied Stranglehold Xbox 360 ISOs."
    )
    parser.add_argument(
        "--iso",
        required=True,
        help="Path to the Stranglehold .iso file (or directory containing a single .iso).",
    )
    parser.add_argument(
        "--out",
        default="local_game_data",
        help="Destination directory (default: local_game_data, gitignored).",
    )
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument(
        "--xex-only",
        action="store_true",
        help="Extract only default.xex (fast, sufficient for rexglue codegen).",
    )
    mode.add_argument(
        "--full",
        action="store_true",
        help="Extract the entire XDVDFS tree (excluding $SystemUpdate unless --include-update).",
    )
    parser.add_argument(
        "--include-update",
        action="store_true",
        help="Include $SystemUpdate when running with --full.",
    )
    parser.add_argument(
        "--force",
        action="store_true",
        help="Overwrite existing extracted files even if size matches.",
    )
    args = parser.parse_args()

    iso_path = resolve_iso_path(args.iso)
    out_dir = Path(args.out).resolve()
    xex_only = args.xex_only or not args.full

    iso_size = iso_path.stat().st_size
    print(f"[extract] ISO: {iso_path} ({iso_size / (1024**3):.3f} GiB)")
    print(f"[extract] Output: {out_dir}")

    with open(iso_path, "rb") as fp:
        label, base, root_sec, root_sz = find_xdvdfs_partition(fp, iso_size)
        print(
            f"[extract] Found {label} XDVDFS partition at 0x{base:08X} "
            f"(root_sector={root_sec}, root_size={root_sz})"
        )

        extracted_count = 0
        skipped_count = 0
        extracted_bytes = 0

        for rel_path, is_dir, fsec, fsz in iter_xdvdfs_entries(fp, base, root_sec, root_sz):
            if is_dir:
                continue
            if not args.include_update and rel_path.startswith("$SystemUpdate/"):
                continue
            if xex_only and rel_path.lower() != "default.xex":
                continue

            dest = out_dir / Path(*rel_path.split("/"))
            if not args.force and dest.exists() and dest.stat().st_size == fsz:
                print(f"[skip]    {rel_path} ({fsz:,} bytes, already present)")
                skipped_count += 1
                continue

            print(f"[extract] {rel_path} ({fsz:,} bytes)")
            extract_file(fp, base, fsec, fsz, dest)
            extracted_count += 1
            extracted_bytes += fsz

    print(
        f"[done] Extracted {extracted_count} file(s) ({extracted_bytes / (1024**2):.2f} MiB), "
        f"skipped {skipped_count} existing file(s)."
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
