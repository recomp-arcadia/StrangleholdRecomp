#!/usr/bin/env python3
"""
Clean-Room Windows build helper for StrangleholdRecomp.

Automatically locates Visual Studio Build Tools (vcvars64, CMake, Ninja) and
LLVM/Clang, sets REXGLUE_SDK if needed, and invokes CMake configure/build.
"""

from __future__ import annotations

import argparse
import os
import subprocess
import sys
import tempfile
from pathlib import Path


def find_vs_buildtools() -> Path | None:
    vswhere = Path(r"C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe")
    if vswhere.is_file():
        res = subprocess.run(
            [str(vswhere), "-latest", "-products", "*", "-property", "installationPath"],
            capture_output=True,
            text=True,
        )
        if res.returncode == 0 and res.stdout.strip():
            p = Path(res.stdout.strip().splitlines()[0])
            if p.is_dir():
                return p
    return None


def main() -> int:
    default_preset = "win-amd64" if sys.platform == "win32" else "linux-amd64"
    parser = argparse.ArgumentParser(description="Build helper for StrangleholdRecomp.")
    parser.add_argument("--preset", default=default_preset, help="CMake configure preset.")
    parser.add_argument(
        "--config",
        default="Debug",
        choices=("Debug", "RelWithDebInfo", "Release"),
        help="Build configuration.",
    )
    parser.add_argument("--configure-only", action="store_true", help="Only run cmake configure.")
    parser.add_argument("--build-only", action="store_true", help="Only run cmake build.")
    parser.add_argument("-j", "--jobs", type=int, default=0, help="Parallel build jobs (0 = auto).")
    parser.add_argument(
        "--sdk",
        default=os.environ.get("REXGLUE_SDK", ""),
        help="Path to ReXGlue SDK (defaults to REXGLUE_SDK env var).",
    )
    parser.add_argument(
        "--installer-only",
        action="store_true",
        help="Build only StrangleholdRecomp and self-test (no ReXGlue SDK required).",
    )
    parser.add_argument("--verbose", action="store_true", help="Pass --verbose to cmake --build.")
    args = parser.parse_args()

    if sys.platform != "win32":
        env = os.environ.copy()
        jobs = args.jobs if args.jobs > 0 else max(1, min(os.cpu_count() or 4, 6))
        if args.installer_only:
            env.pop("REXGLUE_SDK", None)
            cfg_cmd = [
                "cmake", "-S", ".", "-B", "out/build/ci-installer",
                "-G", "Ninja Multi-Config", "-DSTRANGLEHOLD_INSTALLER_ONLY=ON",
            ]
            bld_cmd = [
                "cmake", "--build", "out/build/ci-installer",
                "--config", args.config,
                "--target", "StrangleholdRecomp", "stranglehold_asset_selftest",
                "-j", str(jobs),
            ]
            if args.verbose:
                bld_cmd.append("--verbose")
            if subprocess.run(cfg_cmd, env=env).returncode != 0:
                return 1
            return subprocess.run(bld_cmd, env=env).returncode

        if args.sdk and Path(args.sdk).is_dir():
            env["REXGLUE_SDK"] = args.sdk
        if not args.build_only:
            if subprocess.run(["cmake", "--preset", args.preset], env=env).returncode != 0:
                return 1
        if not args.configure_only:
            build_preset = f"{args.preset}-{args.config.lower()}"
            bld_cmd = ["cmake", "--build", "--preset", build_preset, "-j", str(jobs)]
            if args.verbose:
                bld_cmd.append("--verbose")
            return subprocess.run(bld_cmd, env=env).returncode
        return 0

    vs = find_vs_buildtools()
    extra_paths: list[str] = []

    llvm_bin = Path(r"C:\Program Files\LLVM\bin")
    if llvm_bin.is_dir():
        extra_paths.append(str(llvm_bin))

    vcvars = None
    if vs is not None:
        cand_vcvars = vs / "VC" / "Auxiliary" / "Build" / "vcvars64.bat"
        if cand_vcvars.is_file():
            vcvars = cand_vcvars
        for rel in (
            r"Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin",
            r"Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja",
        ):
            d = vs / rel
            if d.is_dir():
                extra_paths.append(str(d))

    lines: list[str] = ["@echo off"]
    if vcvars is not None:
        lines.append(f'call "{vcvars}" >nul || exit /b %ERRORLEVEL%')
    if extra_paths:
        lines.append("set PATH=" + ";".join(extra_paths) + ";%PATH%")
    if args.installer_only:
        lines.append("set REXGLUE_SDK=")
        lines.append(
            'cmake -S . -B out/build/ci-installer -G "Ninja Multi-Config" '
            "-DCMAKE_CXX_COMPILER=clang++ -DSTRANGLEHOLD_INSTALLER_ONLY=ON || exit /b %ERRORLEVEL%"
        )
        lines.append(
            f"cmake --build out/build/ci-installer --config {args.config} "
            "--target StrangleholdRecomp stranglehold_asset_selftest -j 4 || exit /b %ERRORLEVEL%"
        )
    else:
        if args.sdk and Path(args.sdk).is_dir():
            lines.append(f"set REXGLUE_SDK={args.sdk}")

        if not args.build_only:
            lines.append(f"cmake --preset {args.preset} || exit /b %ERRORLEVEL%")

        if not args.configure_only:
            build_preset = f"{args.preset}-{args.config.lower()}"
            jobs = args.jobs if args.jobs > 0 else max(1, min(os.cpu_count() or 4, 8))
            bcmd = f"cmake --build --preset {build_preset} -j {jobs}"
            if args.verbose:
                bcmd += " --verbose"
            lines.append(f"{bcmd} || exit /b %ERRORLEVEL%")

    script_text = "\r\n".join(lines) + "\r\n"
    print("[build] Executing build script:", flush=True)
    for l in lines[1:]:
        print(f"  {l}", flush=True)

    with tempfile.NamedTemporaryFile("w", suffix=".cmd", delete=False, encoding="utf-8") as tf:
        tf.write(script_text)
        tmp_path = tf.name
    try:
        proc = subprocess.run(["cmd.exe", "/d", "/c", tmp_path])
        return proc.returncode
    finally:
        try:
            os.unlink(tmp_path)
        except OSError:
            pass


if __name__ == "__main__":
    sys.exit(main())
