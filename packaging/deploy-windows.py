#!/usr/bin/env python3
"""Deploy Catholic Formation for Windows into a self-contained folder.

Works for MinGW cross-builds on Linux (where windeployqt is not available) and
copies everything under a single layout matching CMake's RUNTIME bin folder:

    <output>/
        LEEME.txt
        LICENSE.txt
        bin/
            catholic-formation.exe
            qt.conf
            Qt6*.dll, MinGW runtime DLLs, third-party DLLs
            platforms/, sqldrivers/, styles/, imageformats/, iconengines/,
            tls/, generic/, networkinformation/
            qml/
            translations/

The installed executable lives in bin/catholic-formation.exe. All DLLs are
placed next to it in bin/ so Windows resolves them through the application
directory, and plugins/QML are found through bin/qt.conf.

Usage:
    python3 packaging/deploy-windows.py \
        --build-dir build/windows-mingw \
        --output dist/catholic-formation-2.0.0-win64

Options / environment:
    --exe PATH         Explicit path to catholic-formation.exe.
    --sysroot PATH     MinGW sysroot (env MINGW_SYSROOT; default
                       /usr/x86_64-w64-mingw32/sys-root/mingw).
    --objdump PATH     MinGW objdump (env MINGW_OBJDUMP; default
                       x86_64-w64-mingw32-objdump).
"""

from __future__ import annotations

import argparse
import os
import shutil
import subprocess
import sys

REPO_ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# Windows system libraries (never bundled). API sets (api-ms-win-*, ext-ms-*)
# and driver libraries (*.drv) are handled separately below.
SYSTEM_DLLS = {
    "advapi32.dll", "authz.dll", "bcrypt.dll", "bcryptprimitives.dll",
    "cfgmgr32.dll", "clbcatq.dll", "combase.dll", "comctl32.dll", "comdlg32.dll",
    "credui.dll", "crypt32.dll", "cryptbase.dll", "d2d1.dll", "d3d9.dll",
    "d3d10.dll", "d3d11.dll", "d3d12.dll", "d3dcompiler_47.dll", "dcomp.dll",
    "dbghelp.dll", "dciman32.dll", "devobj.dll", "dhcpcsvc.dll", "dhcpcsvc6.dll",
    "dinput8.dll", "dnsapi.dll", "dpapi.dll", "dsound.dll", "dwrite.dll", "dwmapi.dll",
    "dxgi.dll", "dxva2.dll", "esent.dll", "evr.dll", "fmifs.dll", "gdi32.dll",
    "gdi32full.dll", "glu32.dll", "hid.dll", "imagehlp.dll", "imm32.dll",
    "iertutil.dll", "iphlpapi.dll", "kernel32.dll", "kernelbase.dll",
    "logoncli.dll", "lz32.dll", "mapi32.dll", "mfplat.dll", "mfreadwrite.dll",
    "mfuuid.dll", "mpr.dll", "msasn1.dll", "mscms.dll", "msctf.dll", "msimg32.dll", "msi.dll",
    "msvcp_win.dll", "msvcrt.dll", "mswsock.dll", "ncrypt.dll", "netapi32.dll",
    "netutils.dll", "normaliz.dll", "ntdll.dll", "ntmarta.dll", "opengl32.dll",
    "ole32.dll", "oleacc.dll", "oleaut32.dll", "pdh.dll", "powrprof.dll",
    "profapi.dll", "propsys.dll", "psapi.dll", "rasapi32.dll", "rasman.dll",
    "rpcrt4.dll", "rtworkq.dll", "schannel.dll", "samcli.dll", "secur32.dll", "setupapi.dll",
    "shcore.dll", "shell32.dll", "shlwapi.dll", "slc.dll", "snmpapi.dll",
    "spinf.dll", "sspicli.dll", "sxs.dll", "tbs.dll", "threadpoollib.dll",
    "ucrtbase.dll", "urlmon.dll", "user32.dll", "userenv.dll", "usp10.dll", "uxtheme.dll",
    "version.dll", "w32p.dll", "wevtapi.dll", "win32u.dll", "windows.storage.dll",
    "windowscodecs.dll", "winhttp.dll", "wininet.dll", "winmm.dll", "winnsi.dll",
    "winspool.drv", "winsrvext.dll", "winsta.dll", "wintrust.dll", "wlanapi.dll",
    "wldap32.dll", "ws2_32.dll", "wsock32.dll", "wtsapi32.dll", "xmlite.dll",
    "xmllite.dll",
}

RUNTIME_MINGW = (
    "libgcc_s_seh-1.dll",
    "libstdc++-6.dll",
    "libwinpthread-1.dll",
)

# Plugin categories to bundle: map of category -> None (all *.dll) or a set of
# allowed file names.
PLUGINS = {
    "platforms": {"qwindows.dll", "qoffscreen.dll", "qminimal.dll"},
    "sqldrivers": {"qsqlite.dll"},
    "styles": None,
    "imageformats": None,
    "iconengines": None,
    "tls": {"qcertonlybackend.dll", "qschannelbackend.dll"},
    "generic": None,
    "networkinformation": None,
}

QML_SEED_MODULES = ("QML", "QtCore", "QtQml", "QtQuick", "Qt")

QT_TRANSLATION_FILES = tuple(
    f"{prefix}_{lang}.qm"
    for lang in ("es", "ca")
    for prefix in ("qtbase", "qtdeclarative")
)

QT_CONF = """[Paths]
Prefix = .
Plugins = .
QmlImports = qml
Translations = translations
"""


def log(message: str) -> None:
    print(f"==> {message}")


def fail(message: str) -> None:
    print(f"ERROR: {message}", file=sys.stderr)
    sys.exit(1)


def is_system_dll(name: str) -> bool:
    lower = name.lower()
    return (
        lower in SYSTEM_DLLS
        or lower.startswith("api-ms-win-")
        or lower.startswith("ext-ms-")
        or lower.endswith(".drv")
    )


def pe_dependencies(path: str, objdump: str) -> list[str]:
    try:
        output = subprocess.check_output(
            [objdump, "-p", path], text=True, errors="replace"
        )
    except (OSError, subprocess.CalledProcessError) as exc:
        fail(f"objdump failed on {path}: {exc}")
    deps = []
    for line in output.splitlines():
        stripped = line.strip()
        if stripped.startswith("DLL Name:"):
            deps.append(stripped.split(":", 1)[1].strip())
    return deps


def all_pe_files(root: str) -> list[str]:
    result = []
    for directory, _, names in os.walk(root):
        for name in names:
            if name.lower().endswith((".exe", ".dll")):
                result.append(os.path.join(directory, name))
    return result


def find_dll(name: str, search_dirs: list[str]) -> str | None:
    lower = name.lower()
    for directory in search_dirs:
        candidate = os.path.join(directory, name)
        if os.path.isfile(candidate):
            return candidate
        # Case-insensitive match for sysroot folders.
        if os.path.isdir(directory):
            for entry in os.listdir(directory):
                if entry.lower() == lower:
                    return os.path.join(directory, entry)
    return None


def qml_module_ignore(directory: str, names: list[str]) -> list[str]:
    ignored = []
    is_qt_root = os.path.basename(os.path.normpath(directory)) == "Qt"
    for name in names:
        if name in ("designer", "tooling"):
            ignored.append(name)
        elif name.endswith(".qmltypes"):
            ignored.append(name)
        elif is_qt_root and name == "test":
            ignored.append(name)
    return ignored


def qml_depends(module_dir: str) -> set[str]:
    deps: set[str] = set()
    for directory, _, names in os.walk(module_dir):
        if "qmldir" not in names:
            continue
        qmldir_path = os.path.join(directory, "qmldir")
        with open(qmldir_path, encoding="utf-8", errors="replace") as handle:
            for line in handle:
                stripped = line.strip()
                if stripped.startswith("depends "):
                    parts = stripped.split()
                    if len(parts) >= 2:
                        deps.add(parts[1])
    return deps


def copy_qml_modules(qml_src: str, qml_dest: str) -> None:
    pending = list(QML_SEED_MODULES)
    copied: set[str] = set()
    while pending:
        module_uri = pending.pop()
        if module_uri in copied:
            continue
        rel_dir = module_uri.replace(".", "/")
        source_dir = os.path.join(qml_src, rel_dir)
        if not os.path.isdir(source_dir):
            # Not all depends entries are filesystem modules (e.g. QML builtin).
            continue
        target_dir = os.path.join(qml_dest, rel_dir)
        shutil.copytree(
            source_dir, target_dir, ignore=qml_module_ignore, dirs_exist_ok=True
        )
        copied.add(module_uri)
        for dep in qml_depends(source_dir):
            if dep not in copied:
                pending.append(dep)
    log(f"QML modules copied: {len(copied)}")


def copy_qt_translations(bin_dir: str, sysroot: str) -> None:
    candidates = [
        "/usr/share/qt6/translations",
        "/usr/lib64/qt6/translations",
        os.path.join(sysroot, "share", "qt6", "translations"),
        os.path.join(sysroot, "lib", "qt6", "translations"),
    ]
    try:
        qmake = subprocess.check_output(
            ["qmake6", "-query", "QT_INSTALL_TRANSLATIONS"],
            text=True,
            stderr=subprocess.DEVNULL,
        ).strip()
        if qmake:
            candidates.insert(0, qmake)
    except (OSError, subprocess.CalledProcessError):
        pass

    dest = os.path.join(bin_dir, "translations")
    os.makedirs(dest, exist_ok=True)
    missing = []
    for file_name in QT_TRANSLATION_FILES:
        source = None
        for directory in candidates:
            candidate = os.path.join(directory, file_name)
            if os.path.isfile(candidate):
                source = candidate
                break
        if source is None:
            missing.append(file_name)
        else:
            shutil.copy2(source, os.path.join(dest, file_name))
    if missing:
        log(f"WARNING: Qt translation files not found and skipped: {missing}")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--build-dir",
        default=os.path.join(REPO_ROOT, "build", "windows-mingw"),
    )
    parser.add_argument("--exe", default=None)
    parser.add_argument("--output", required=True)
    parser.add_argument(
        "--sysroot",
        default=os.environ.get(
            "MINGW_SYSROOT", "/usr/x86_64-w64-mingw32/sys-root/mingw"
        ),
    )
    parser.add_argument(
        "--objdump", default=os.environ.get("MINGW_OBJDUMP", "x86_64-w64-mingw32-objdump")
    )
    args = parser.parse_args()

    objdump = args.objdump
    if shutil.which(objdump) is None:
        fail(f"MinGW objdump not found: {objdump} (install mingw64-binutils)")

    exe_path = args.exe or os.path.join(args.build_dir, "catholic-formation.exe")
    if not os.path.isfile(exe_path):
        fail(
            f"Executable not found: {exe_path}\n"
            "Build the Windows target first (see packaging/build-windows-installer.sh)."
        )

    sysroot = os.path.abspath(args.sysroot)
    qt_plugins = os.path.join(sysroot, "lib", "qt6", "plugins")
    qml_src = os.path.join(sysroot, "lib", "qt6", "qml")
    for required in (qt_plugins, qml_src):
        if not os.path.isdir(required):
            fail(f"Qt MinGW folder not found: {required}")

    output_dir = os.path.abspath(args.output)
    if os.path.isdir(output_dir):
        shutil.rmtree(output_dir)
    bin_dir = os.path.join(output_dir, "bin")
    os.makedirs(bin_dir)

    log(f"Copying executable to {bin_dir}")
    shutil.copy2(exe_path, os.path.join(bin_dir, "catholic-formation.exe"))

    with open(os.path.join(bin_dir, "qt.conf"), "w", encoding="utf-8") as handle:
        handle.write(QT_CONF)

    log("Copying Qt plugins")
    for category, allowed in PLUGINS.items():
        source_dir = os.path.join(qt_plugins, category)
        if not os.path.isdir(source_dir):
            if allowed is None or "qsqlite.dll" in allowed or "qwindows.dll" in allowed:
                fail(f"Required plugin directory missing: {source_dir}")
            continue
        target_dir = os.path.join(bin_dir, category)
        os.makedirs(target_dir, exist_ok=True)
        for entry in sorted(os.listdir(source_dir)):
            if not entry.lower().endswith(".dll"):
                continue
            if allowed is not None and entry.lower() not in allowed:
                continue
            shutil.copy2(os.path.join(source_dir, entry), os.path.join(target_dir, entry))

    for must in (
        os.path.join(bin_dir, "platforms", "qwindows.dll"),
        os.path.join(bin_dir, "sqldrivers", "qsqlite.dll"),
    ):
        if not os.path.isfile(must):
            fail(f"Essential Qt plugin missing after copy: {must}")

    log("Copying QML modules")
    copy_qml_modules(qml_src, os.path.join(bin_dir, "qml"))

    log("Copying Qt translations (.qm)")
    copy_qt_translations(bin_dir, sysroot)

    log("Closing DLL dependencies with objdump")
    search_dirs = [
        os.path.join(sysroot, "bin"),
        os.path.join(sysroot, "lib", "qt6", "bin"),
    ]
    pending = all_pe_files(output_dir)
    visited: set[str] = set()
    while pending:
        current = pending.pop()
        key = os.path.normcase(os.path.abspath(current))
        if key in visited:
            continue
        visited.add(key)
        for dep in pe_dependencies(current, objdump):
            lower = dep.lower()
            if is_system_dll(dep):
                continue
            dest = os.path.join(bin_dir, lower)
            if os.path.exists(dest):
                continue
            existing = find_dll(lower, [bin_dir])
            if existing is not None:
                continue
            source = find_dll(dep, search_dirs)
            if source is None:
                continue
            dest = os.path.join(bin_dir, os.path.basename(source))
            shutil.copy2(source, dest)
            pending.append(dest)

    for runtime in RUNTIME_MINGW:
        source = find_dll(runtime, search_dirs)
        dest = os.path.join(bin_dir, runtime)
        if source and not os.path.exists(dest):
            shutil.copy2(source, dest)

    log("Verifying all PE dependencies are resolved")
    present = {
        entry.lower()
        for entry in os.listdir(bin_dir)
        if os.path.isfile(os.path.join(bin_dir, entry))
    }
    unresolved: dict[str, set[str]] = {}
    for pe_file in all_pe_files(output_dir):
        for dep in pe_dependencies(pe_file, objdump):
            lower = dep.lower()
            if is_system_dll(dep) or lower in present:
                continue
            unresolved.setdefault(dep, set()).add(
                os.path.relpath(pe_file, output_dir)
            )
    if unresolved:
        for dep, users in sorted(unresolved.items()):
            print(
                f"  Missing {dep} (required by {', '.join(sorted(users))})",
                file=sys.stderr,
            )
        fail("Unresolved DLL dependencies remain in the Windows package.")

    leeme_src = os.path.join(REPO_ROOT, "packaging", "LEEME.txt")
    if os.path.isfile(leeme_src):
        shutil.copy2(leeme_src, os.path.join(output_dir, "LEEME.txt"))
    license_src = os.path.join(REPO_ROOT, "LICENSE")
    if os.path.isfile(license_src):
        shutil.copy2(license_src, os.path.join(output_dir, "LICENSE.txt"))

    total = sum(
        os.path.getsize(os.path.join(directory, name))
        for directory, _, names in os.walk(output_dir)
        for name in names
    )
    log(f"Deploy complete: {output_dir} ({total / 1024 / 1024:.1f} MB)")


if __name__ == "__main__":
    main()
