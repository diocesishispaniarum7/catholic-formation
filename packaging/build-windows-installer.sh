#!/usr/bin/env bash
# Compila (MinGW cruzado desde Linux), despliega y genera los instaladores de
# Windows de Catholic Formation en dist/:
#   - dist/catholic-formation-<version>-win64/          carpeta desplegada
#   - dist/catholic-formation-<version>-win64.zip       paquete ZIP
#   - dist/catholic-formation-<version>-win64-setup.exe instalador NSIS
#
# Uso:
#   ./packaging/build-windows-installer.sh [--skip-build]
#
# Requisitos en Fedora:
#   sudo dnf install mingw64-gcc-c++ mingw64-binutils \
#       mingw64-qt6-qtbase mingw64-qt6-qtdeclarative mingw64-qt6-qtshadertools \
#       mingw64-qt6-qtsvg mingw64-nsis cmake ninja-build python3

set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
VERSION="$(sed -n 's/^[[:space:]]*VERSION[[:space:]]\+\([0-9][0-9.]*\).*/\1/p' "${ROOT}/CMakeLists.txt" | head -n1)"
VERSION="${VERSION:-2.0.0}"

BUILD_DIR="${ROOT}/build/windows-mingw"
SOURCE_DIR="${ROOT}/dist/catholic-formation-${VERSION}-win64"
ZIP_FILE="${ROOT}/dist/catholic-formation-${VERSION}-win64.zip"
SETUP_FILE="${ROOT}/dist/catholic-formation-${VERSION}-win64-setup.exe"
MAKENSIS="${MAKENSIS:-makensis}"
MINGW_SYSROOT="${MINGW_SYSROOT:-/usr/x86_64-w64-mingw32/sys-root/mingw}"
QT_TOOLCHAIN="${QT_TOOLCHAIN_FILE:-${MINGW_SYSROOT}/lib/cmake/Qt6/qt.toolchain.cmake}"

SKIP_BUILD=0
for arg in "$@"; do
    case "${arg}" in
        --skip-build) SKIP_BUILD=1 ;;
        -h|--help)
            sed -n '2,15p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'
            exit 0
            ;;
        *)
            printf 'Opción no reconocida: %s\n' "${arg}" >&2
            exit 2
            ;;
    esac
done

log() { printf '==> %s\n' "$*"; }

mkdir -p "${ROOT}/dist"

if [[ "${SKIP_BUILD}" -eq 0 ]]; then
    log "1/4 Compilando Catholic Formation para Windows (MinGW x86_64)"
    [[ -f "${QT_TOOLCHAIN}" ]] || {
        printf 'No se encontró el toolchain de Qt para MinGW: %s\n' "${QT_TOOLCHAIN}" >&2
        exit 1
    }
    GENERATOR="Unix Makefiles"
    if command -v ninja >/dev/null 2>&1; then
        GENERATOR="Ninja"
    fi
    cmake -S "${ROOT}" -B "${BUILD_DIR}" -G "${GENERATOR}" \
        -DCMAKE_TOOLCHAIN_FILE="${QT_TOOLCHAIN}" \
        -DCMAKE_BUILD_TYPE=Release \
        -DBUILD_TESTING=OFF
    cmake --build "${BUILD_DIR}" --parallel
else
    log "1/4 Compilación omitida (--skip-build)"
fi

log "2/4 Desplegando dependencias Qt en ${SOURCE_DIR}"
python3 "${ROOT}/packaging/deploy-windows.py" \
    --build-dir "${BUILD_DIR}" \
    --output "${SOURCE_DIR}" \
    --sysroot "${MINGW_SYSROOT}"

log "3/4 Creando archivo ZIP"
rm -f "${ZIP_FILE}"
python3 - "${SOURCE_DIR}" "${ZIP_FILE}" <<'PY'
import os
import sys
import zipfile

source_dir = os.path.normpath(sys.argv[1])
zip_path = sys.argv[2]
parent = os.path.dirname(source_dir)
with zipfile.ZipFile(zip_path, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as zf:
    for root, dirs, files in os.walk(source_dir):
        dirs.sort()
        for name in sorted(files):
            full = os.path.join(root, name)
            arc = os.path.relpath(full, parent).replace(os.sep, "/")
            zf.write(full, arc)
PY

log "4/4 Compilando instalador NSIS"
if ! command -v "${MAKENSIS}" >/dev/null 2>&1; then
    printf 'No se encontró makensis (NSIS).\n' >&2
    printf 'Instala NSIS (en Fedora: mingw-nsis-base mingw64-nsis).\n' >&2
    exit 1
fi

# Algunas distribuciones (p. ej. mingw-nsis en Fedora sin mingw32-nsis) solo
# instalan stubs/plugins amd64-unicode, mientras makensis inicia buscando el
# stub por defecto x86-unicode (zlib-x86-unicode) antes de leer el script.
# En ese caso se crea un NSISDIR local en build/ que enlaza los stubs reales y
# usa el objetivo amd64-unicode nativo mediante "Target amd64-unicode".
NSIS_DIR_VALUE="${NSISDIR:-}"
NSIS_SHARE="${NSIS_SHARE_DIR:-/usr/share/nsis}"
if ! env NSISDIR="${NSIS_DIR_VALUE}" "${MAKENSIS}" -NOCONFIG -VERSION >/dev/null 2>&1; then
    if [[ -d "${NSIS_SHARE}/Stubs" ]] && compgen -G "${NSIS_SHARE}/Stubs/*-amd64-unicode" >/dev/null; then
        MIRROR="${ROOT}/build/nsis-stubs"
        rm -rf "${MIRROR}"
        mkdir -p "${MIRROR}/Stubs" "${MIRROR}/Plugins"
        for item in Include Contrib Bin; do
            if [[ -e "${NSIS_SHARE}/${item}" ]]; then
                ln -sfn "${NSIS_SHARE}/${item}" "${MIRROR}/${item}"
            fi
        done
        # Todos los archivos reales de Stubs (incluye "uninst" y los *-amd64-unicode).
        for f in "${NSIS_SHARE}"/Stubs/*; do
            ln -sfn "${f}" "${MIRROR}/Stubs/$(basename "${f}")"
        done
        # Alias *-x86-unicode solo para que CEXEBuild pase la inicialización.
        for stub in "${NSIS_SHARE}"/Stubs/*-amd64-unicode; do
            name="$(basename "${stub}")"
            ln -sfn "${stub}" "${MIRROR}/Stubs/${name/-amd64-unicode/-x86-unicode}"
        done
        # Solo plugins reales (sin falsos x86-unicode, que se rechazarían).
        for plugdir in "${NSIS_SHARE}"/Plugins/*-unicode; do
            [[ -d "${plugdir}" ]] || continue
            ln -sfn "${plugdir}" "${MIRROR}/Plugins/$(basename "${plugdir}")"
        done
        NSIS_DIR_VALUE="${MIRROR}"
        log "Usando espejo local de stubs NSIS en ${MIRROR}"
    else
        printf 'makensis no puede leer sus stubs NSIS. Instala mingw32-nsis o mingw-nsis-base.\n' >&2
        exit 1
    fi
fi

NSIS_EXTRA_DEFINES=()
if [[ -n "${NSIS_DIR_VALUE}" ]]; then
    NSIS_BASE_CMD=(env NSISDIR="${NSIS_DIR_VALUE}" "${MAKENSIS}" -NOCONFIG)
else
    NSIS_BASE_CMD=("${MAKENSIS}" -NOCONFIG)
fi

# makensis parcheado por Fedora acepta "Target amd64-unicode" (64 bits nativo).
if "${NSIS_BASE_CMD[@]}" -CMDHELP Target 2>/dev/null | grep -q 'Target'; then
    NSIS_EXTRA_DEFINES+=("-DMINGW_NSIS_AMD64=1")
fi

"${NSIS_BASE_CMD[@]}" -V3 \
    "${NSIS_EXTRA_DEFINES[@]}" \
    "-DAPP_VERSION=${VERSION}" \
    "-DSOURCE_DIR=${SOURCE_DIR}" \
    "-DOUTPUT_FILE=${SETUP_FILE}" \
    "${ROOT}/packaging/catholic-formation.nsi"

for artifact in "${SETUP_FILE}" "${ZIP_FILE}" "${SOURCE_DIR}/bin/catholic-formation.exe"; do
    if [[ ! -f "${artifact}" ]]; then
        printf 'No se generó el archivo esperado: %s\n' "${artifact}" >&2
        exit 1
    fi
done

log "Artefactos de Windows listos en dist/"
ls -lh "${SETUP_FILE}" "${ZIP_FILE}"
