#!/usr/bin/env bash
# Construye el AppImage de Catholic Formation (Linux x86_64) en dist/.
# Todos los archivos temporales se generan dentro de build/appimage (guía §11).
# Requiere: cmake, compilador C++17, Qt 6, curl, strip y patchelf
# (o FUSE / APPIMAGE_EXTRACT_AND_RUN=1 para ejecutar AppImages).
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
VERSION="$(sed -n 's/^[[:space:]]*VERSION[[:space:]]\+\([0-9][0-9.]*\).*/\1/p' "${ROOT}/CMakeLists.txt" | head -n1)"
VERSION="${VERSION:-2.0.0}"

WORK="$ROOT/build/appimage"
BUILD_DIR="$WORK/build"
APPDIR="$WORK/AppDir"
DIST_DIR="$ROOT/dist"
OUTPUT="$DIST_DIR/catholic-formation-${VERSION}-x86_64.AppImage"

mkdir -p "$WORK" "$DIST_DIR"

if [[ -z "${CMAKE_PREFIX_PATH:-}" && -n "${QT_ROOT_DIR:-}" ]]; then
    export CMAKE_PREFIX_PATH="$QT_ROOT_DIR"
fi

echo "==> 1/5 Configurando y compilando (Release)"
cmake -S "$ROOT" -B "$BUILD_DIR" \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX=/usr \
    -DBUILD_TESTING=OFF
cmake --build "$BUILD_DIR" --parallel "$(nproc)"

echo "==> 2/5 Preparando AppDir"
rm -rf "$APPDIR"
DESTDIR="$APPDIR" cmake --install "$BUILD_DIR"

DESKTOP_FILE="$APPDIR/usr/share/applications/catholic-formation.desktop"
ICON_FILE="$APPDIR/usr/share/icons/hicolor/256x256/apps/catholic-formation.png"

echo "==> 3/5 Descargando herramientas AppImage (si faltan)"
download() {
    local dest="$1" url="$2"
    if [[ ! -x "$dest" ]]; then
        echo "    descargando $(basename "$dest")…"
        curl -fL --retry 3 -o "$dest" "$url"
        chmod +x "$dest"
    fi
}

export APPIMAGE_EXTRACT_AND_RUN=1
download "$WORK/linuxdeploy" \
    "https://github.com/linuxdeploy/linuxdeploy/releases/download/continuous/linuxdeploy-x86_64.AppImage"
download "$WORK/linuxdeploy-plugin-qt.AppImage" \
    "https://github.com/linuxdeploy/linuxdeploy-plugin-qt/releases/download/continuous/linuxdeploy-plugin-qt-x86_64.AppImage"
download "$WORK/appimagetool" \
    "https://github.com/AppImage/AppImageKit/releases/download/continuous/appimagetool-x86_64.AppImage"

echo "==> 4/5 Desplegando Qt y módulos QML"
# El plugin de Qt incluye un 'strip' antiguo que no reconoce secciones
# .relr.dyn de toolchains modernos; NO_STRIP es una opción oficial del plugin.
export NO_STRIP=1
QMAKE_BIN="$(command -v qmake6 || command -v qmake-qt6 || command -v qmake || true)"
if [[ -z "$QMAKE_BIN" ]]; then
    echo "ERROR: no se encuentra qmake en PATH" >&2
    exit 1
fi
# Qt oficial (aqt) incluye drivers SQL de terceros (Mimer, ODBC, PostgreSQL…)
# cuyas bibliotecas cliente no existen en el sistema de build, y
# linuxdeploy-plugin-qt despliega todo lo que haya en plugins/sqldrivers.
# La aplicación solo usa SQLite: exponemos a linuxdeploy un qmake wrapper que
# redirige QT_INSTALL_PLUGINS a una vista filtrada (todo igual salvo sqldrivers,
# que solo contiene libqsqlite.so), sin modificar el árbol de Qt original.
REAL_QMAKE="$QMAKE_BIN"
QT_PLUGINS_SRC="$("$REAL_QMAKE" -query QT_INSTALL_PLUGINS)"
FILTERED_QT_PLUGINS="$WORK/qt-plugins"
rm -rf "$FILTERED_QT_PLUGINS" "$WORK/qmake-wrapper"
mkdir -p "$FILTERED_QT_PLUGINS" "$WORK/qmake-wrapper"

for plugin_dir in "$QT_PLUGINS_SRC"/*; do
    [[ -e "$plugin_dir" ]] || continue
    name="$(basename "$plugin_dir")"
    if [[ "$name" == "sqldrivers" ]]; then
        mkdir -p "$FILTERED_QT_PLUGINS/sqldrivers"
        for drv in "$plugin_dir"/libqsqlite.so; do
            if [[ -e "$drv" ]]; then
                ln -s "$drv" "$FILTERED_QT_PLUGINS/sqldrivers/$(basename "$drv")"
            fi
        done
    else
        ln -s "$plugin_dir" "$FILTERED_QT_PLUGINS/$name"
    fi
done

{
    echo '#!/usr/bin/env bash'
    printf 'REAL_QMAKE=%q\n' "$REAL_QMAKE"
    printf 'FILTERED_PLUGINS=%q\n' "$FILTERED_QT_PLUGINS"
    cat <<'EOF'
out="$(env -u LD_LIBRARY_PATH "$REAL_QMAKE" "$@")" || exit $?
if [[ " $* " == *" -query "* ]]; then
    while IFS= read -r line; do
        case "$line" in
            QT_INSTALL_PLUGINS:*) printf 'QT_INSTALL_PLUGINS:%s\n' "$FILTERED_PLUGINS" ;;
            *) printf '%s\n' "$line" ;;
        esac
    done <<< "$out"
else
    printf '%s\n' "$out"
fi
EOF
} > "$WORK/qmake-wrapper/qmake"
chmod +x "$WORK/qmake-wrapper/qmake"
export QMAKE="$WORK/qmake-wrapper/qmake"
export APPIMAGE_EXTRACT_AND_RUN=1
export QML_SOURCES_PATHS="$ROOT/src/qml"
export EXTRA_PLATFORM_PLUGINS="libqoffscreen.so;libqminimal.so"
# Evitar que linuxdeploy ejecute binarios/plugins encontrados en un squashfs-root previo.
rm -rf "$WORK/squashfs-root"

"$WORK/linuxdeploy" \
    --appdir "$APPDIR" \
    --executable "$APPDIR/usr/bin/catholic-formation" \
    --desktop-file "$DESKTOP_FILE" \
    --icon-file "$ICON_FILE" \
    --plugin qt

# Verificar que los imports QML se resuelven dentro de la propia AppDir
# (no contra los módulos QML del sistema que construye).
QMAKE_PREFIX="$("$QMAKE_BIN" -query QT_INSTALL_PREFIX 2>/dev/null || true)"
IMPORT_SCANNER=""
for candidate in \
    "$("$QMAKE_BIN" -query QT_HOST_LIBEXECS 2>/dev/null)/qmlimportscanner" \
    "$("$QMAKE_BIN" -query QT_INSTALL_LIBEXECS 2>/dev/null)/qmlimportscanner" \
    "$(dirname "$QMAKE_BIN")/../libexec/qmlimportscanner" \
    "${QMAKE_PREFIX}/libexec/qmlimportscanner" \
    "$(dirname "$QMAKE_BIN")/qmlimportscanner"; do
    if [[ -n "$candidate" && -x "$candidate" ]]; then
        IMPORT_SCANNER="$candidate"
        break
    fi
done
if [[ -z "$IMPORT_SCANNER" ]]; then
    echo "ERROR: no se encuentra qmlimportscanner para verificar los módulos QML" >&2
    exit 1
fi
if [[ -x "$IMPORT_SCANNER" ]]; then
    python3 - "$IMPORT_SCANNER" "$APPDIR" <<'PY'
import json
import os
import subprocess
import sys

scanner, appdir = sys.argv[1], sys.argv[2]
qml_dir = os.path.join(appdir, "usr", "qml")
out = subprocess.check_output(
    [scanner, "-rootPath", os.path.join(appdir, "usr"), "-importPath", qml_dir],
    text=True,
)
# qmlimportscanner puede mezclar líneas de diagnóstico antes/del JSON.
start = out.find("[")
data = json.loads(out[start:]) if start >= 0 else []
missing = []
for entry in data:
    for imp in entry.get("imports", []):
        name = imp.get("name", "")
        if not name or name.startswith("."):
            continue
        rel = name.replace(".", "/")
        if not (os.path.isdir(os.path.join(qml_dir, rel))
                or os.path.isfile(os.path.join(qml_dir, name + ".qml"))
                or os.path.isdir(os.path.join(appdir, "usr", "qml", rel))):
            missing.append((entry.get("uri", "?"), name))
if missing:
    for uri, name in sorted(set(missing)):
        print(f"ERROR: módulo QML no incluido en AppDir: {name} (usado en {uri})", file=sys.stderr)
    sys.exit(1)
print(f"Verificación QML OK ({len(data)} componentes escaneados).")
PY
fi

echo "==> 5/5 Generando AppImage"
ARCH=x86_64 "$WORK/appimagetool" "$APPDIR" "$OUTPUT"
chmod +x "$OUTPUT"

echo
echo "AppImage generado: $OUTPUT"
ls -lh "$OUTPUT"
