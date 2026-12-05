#!/usr/bin/env bash
# Clean-Room Self-Contained Linux (x86_64 / Steam Deck) Packager for StrangleholdRecomp.
#
# Bundles the compiled binary, RecompLauncher metadata (recomplauncher.json),
# README.md, and all non-core shared libraries into lib/, then verifies
# RPATH ($ORIGIN:$ORIGIN/lib) via readelf -d and runtime resolution via ldd.

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"

BINARY=""
VERSION="dev"
OUT_ARCHIVE=""
MODE="installer"
EXTRA_LIB_DIRS=()

usage() {
  cat <<'EOF'
Usage: scripts/package_linux.sh [options]
  --binary <path>         Path to compiled binary (default: build-installer/Release/StrangleholdRecomp)
  --version <ver>         Release version tag (default: dev)
  --out <path>            Output .tar.gz path (default: dist/StrangleholdRecomp-<ver>-Linux-x86_64.tar.gz)
  --extra-lib-dir <dir>   Optional directory containing extra .so libraries (e.g. SDL3, rex*, fmt, spdlog)
  --mode <installer|game> Packaging mode (default: installer)
EOF
}

while [[ $# -gt 0 ]]; do
  case "$1" in
    --binary) BINARY="$2"; shift 2 ;;
    --version) VERSION="$2"; shift 2 ;;
    --out) OUT_ARCHIVE="$2"; shift 2 ;;
    --extra-lib-dir) EXTRA_LIB_DIRS+=("$2"); shift 2 ;;
    --mode) MODE="$2"; shift 2 ;;
    -h|--help) usage; exit 0 ;;
    *) echo "[ERROR] Unknown argument: $1" >&2; usage; exit 1 ;;
  esac
done

if [[ -z "${BINARY}" ]]; then
  if [[ "${MODE}" == "game" ]]; then
    BINARY="${REPO_ROOT}/out/build/linux-amd64/Release/stranglehold"
  else
    BINARY="${REPO_ROOT}/build-installer/Release/StrangleholdRecomp"
  fi
fi

if [[ -z "${OUT_ARCHIVE}" ]]; then
  OUT_ARCHIVE="${REPO_ROOT}/dist/StrangleholdRecomp-${VERSION}-Linux-x86_64.tar.gz"
fi

if [[ ! -f "${BINARY}" ]]; then
  echo "[ERROR] Binary not found: ${BINARY}" >&2
  exit 1
fi

for tool in ldd readelf python3 tar; do
  if ! command -v "${tool}" >/dev/null 2>&1; then
    echo "[ERROR] Required tool not found in PATH: ${tool}" >&2
    exit 1
  fi
done

BIN_NAME="$(basename "${BINARY}")"
if [[ "${MODE}" == "installer" ]]; then
  STAGE_BIN_NAME="StrangleholdRecomp"
else
  STAGE_BIN_NAME="${BIN_NAME}"
fi

STAGE_DIR="$(mktemp -d /tmp/stranglehold_pkg_linux_XXXXXX)"
cleanup() { rm -rf "${STAGE_DIR}"; }
trap cleanup EXIT

mkdir -p "${STAGE_DIR}/lib"
cp -L "${BINARY}" "${STAGE_DIR}/${STAGE_BIN_NAME}"
chmod 0755 "${STAGE_DIR}/${STAGE_BIN_NAME}"

# Copy any sibling .so* files from the binary's directory and --extra-lib-dir into lib/
BIN_DIR="$(cd "$(dirname "${BINARY}")" && pwd)"
SEARCH_DIRS=("${BIN_DIR}")
if [[ -d "${BIN_DIR}/lib" ]]; then
  SEARCH_DIRS+=("${BIN_DIR}/lib")
fi
for d in "${EXTRA_LIB_DIRS[@]+"${EXTRA_LIB_DIRS[@]}"}"; do
  if [[ -d "${d}" ]]; then
    SEARCH_DIRS+=("${d}")
  fi
done

is_core_system_lib() {
  local base="$1"
  case "${base}" in
    linux-vdso.so*|ld-linux*.so*) return 0 ;;
    libc.so*|libm.so*|libdl.so*|libpthread.so*|librt.so*|libresolv.so*|libutil.so*) return 0 ;;
    libnss_*.so*|libanl.so*|libcrypt.so*) return 0 ;;
    libGL.so*|libGLX.so*|libGLdispatch.so*|libEGL.so*|libGLESv2.so*|libvulkan.so*|libOpenGL.so*) return 0 ;;
    libX11.so*|libX11-xcb.so*|libXext.so*|libXau.so*|libXdmcp.so*|libxcb*.so*|libdrm.so*) return 0 ;;
    libasound.so*|libpulse*.so*|libpipewire*.so*|libwayland-*.so*) return 0 ;;
    libstdc++.so*|libgcc_s.so*) return 0 ;;
    *) return 1 ;;
  esac
}

# Collect non-core shared libraries resolved via ldd
collect_deps_for_elf() {
  local target_elf="$1"
  local extra_ld=""
  for d in "${SEARCH_DIRS[@]}"; do
    extra_ld="${extra_ld:+${extra_ld}:}${d}"
  done
  LD_LIBRARY_PATH="${extra_ld}${LD_LIBRARY_PATH:+:${LD_LIBRARY_PATH}}" ldd "${target_elf}" 2>/dev/null \
    | awk '/=> \// { print $3 }' || true
}

for dir in "${SEARCH_DIRS[@]}"; do
  while IFS= read -r -d '' so_file; do
    base="$(basename "${so_file}")"
    if ! is_core_system_lib "${base}" && [[ ! -e "${STAGE_DIR}/lib/${base}" ]]; then
      cp -L "${so_file}" "${STAGE_DIR}/lib/${base}"
      chmod 0755 "${STAGE_DIR}/lib/${base}"
    fi
  done < <(find "${dir}" -maxdepth 1 \( -type f -o -type l \) -name '*.so*' -print0 2>/dev/null)
done

# Iteratively resolve transitive non-core dependencies
changed=1
while [[ "${changed}" -eq 1 ]]; do
  changed=0
  for elf in "${STAGE_DIR}/${STAGE_BIN_NAME}" "${STAGE_DIR}/lib"/*.so*; do
    [[ -e "${elf}" ]] || continue
    while IFS= read -r dep_path; do
      [[ -n "${dep_path}" && -f "${dep_path}" ]] || continue
      base="$(basename "${dep_path}")"
      if ! is_core_system_lib "${base}" && [[ ! -e "${STAGE_DIR}/lib/${base}" ]]; then
        cp -L "${dep_path}" "${STAGE_DIR}/lib/${base}"
        chmod 0755 "${STAGE_DIR}/lib/${base}"
        changed=1
      fi
    done < <(collect_deps_for_elf "${elf}")
  done
done

# Remove lib/ if empty (e.g. static C++ runtime installer), keep if populated
LIB_COUNT="$(find "${STAGE_DIR}/lib" -maxdepth 1 -type f | wc -l)"
if [[ "${LIB_COUNT}" -eq 0 ]]; then
  rmdir "${STAGE_DIR}/lib"
fi

# Generate Linux-adapted recomplauncher.json
python3 - "${REPO_ROOT}/recomplauncher.json" "${STAGE_DIR}/recomplauncher.json" <<'EOF'
import json, sys
from pathlib import Path

src, dst = Path(sys.argv[1]), Path(sys.argv[2])
data = json.loads(src.read_text(encoding="utf-8"))
assert "linux" in data.get("system", {}), "recomplauncher.json missing system.linux"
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
dst.write_text(json.dumps(data, indent=2) + "\n", encoding="utf-8")
EOF
chmod 0644 "${STAGE_DIR}/recomplauncher.json"

cp "${REPO_ROOT}/README.md" "${STAGE_DIR}/README.md"
chmod 0644 "${STAGE_DIR}/README.md"

# Verify RPATH/RUNPATH via readelf -d
echo "=== [verify] readelf -d ${STAGE_BIN_NAME} (RPATH/RUNPATH) ==="
RPATH_OUT="$(readelf -d "${STAGE_DIR}/${STAGE_BIN_NAME}" | grep -E 'RPATH|RUNPATH' || true)"
echo "${RPATH_OUT}"
if [[ "${RPATH_OUT}" != *'$ORIGIN:$ORIGIN/lib'* ]]; then
  echo "[ERROR] Expected RPATH/RUNPATH '\$ORIGIN:\$ORIGIN/lib' not found in ${STAGE_BIN_NAME}!" >&2
  exit 1
fi

# Verify runtime library resolution with clean LD_LIBRARY_PATH via ldd
echo "=== [verify] ldd ${STAGE_BIN_NAME} (clean LD_LIBRARY_PATH) ==="
LDD_OUT="$(env -u LD_LIBRARY_PATH ldd "${STAGE_DIR}/${STAGE_BIN_NAME}")"
echo "${LDD_OUT}"
if echo "${LDD_OUT}" | grep -q "not found"; then
  echo "[ERROR] Unresolved shared library dependencies detected!" >&2
  exit 1
fi

# Clean-Room check on staged files
if find "${STAGE_DIR}" -type f \( -iname '*.iso' -o -iname '*.xex' -o -iname '*.xxx' -o -iname '*.bik' -o -iname 'Coalesced.ini' -o -iname 'config.toml' \) | grep -q .; then
  echo "[ERROR] CLEAN-ROOM VIOLATION: forbidden file found in staging directory!" >&2
  exit 1
fi

mkdir -p "$(dirname "${OUT_ARCHIVE}")"
tar -czf "${OUT_ARCHIVE}" -C "${STAGE_DIR}" .
ARC_BYTES="$(wc -c < "${OUT_ARCHIVE}")"
echo "[OK] Packaged self-contained Linux x86_64 release: ${OUT_ARCHIVE} (${ARC_BYTES} bytes, ${LIB_COUNT} bundled lib(s))"
