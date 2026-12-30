# Changelog

All notable changes to this project will be documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

### Fixed
- GitHub Actions failed at the `Install Qt` step with `The packages ['qtdeclarative'] were not found` because `qtdeclarative` was listed in `install-qt-action` `modules` even though Qt QML/Quick is included in the base `aqt` package; workflows now pass only `qtshadertools` and use Qt `6.8.3` with explicit per-OS architectures.
- `ci.yml` now initializes the MSVC environment (`vcvars64.bat` via `vswhere`) on Windows so Ninja presets find `cl.exe`/`link.exe`, and passes `CMAKE_PREFIX_PATH` from `QT_ROOT_DIR`.

### Changed
- `release.yml` and `ci.yml` now target Windows and Linux only (macOS CI/release jobs are not configured). `release.yml` builds and publishes the official project packages (NSIS setup + ZIP on Windows via `build-windows-installer.ps1`, AppImage on Linux via `build-appimage.sh`) plus `SHA256SUMS.txt` from a single `publish` job with per-tag `concurrency`, preserving manual release notes on reruns. Supports `workflow_dispatch` dry-run builds on branches without touching releases.
- `build-windows-installer.ps1` now deploys Qt deterministically into `bin/` with `windeployqt --compiler-runtime` and `bin/qt.conf`, validates required plugins (`qwindows.dll`, `qsqlite.dll`) and QML modules before packaging, links zlib statically (vcpkg `x64-windows-static-md`) and bundles `qoffscreen.dll` for headless smoke tests.
- `build-appimage.sh` restricts bundled Qt SQL drivers to SQLite (`libqsqlite.so`) via a filtered plugin view so Qt's third-party SQL plugins (Mimer, ODBC, PostgreSQL) with unavailable client libraries do not break AppImage builds, and verifies `qmlimportscanner` unconditionally.
- Added `CATHOLIC_FORMATION_QT_DEPLOY` CMake option (ON by default).
- Updated GitHub Actions to Node 24 releases (`actions/checkout@v7`, `actions/upload-artifact@v7`, `actions/download-artifact@v8`).

## [2.0.0] - 2026-12-29

### Added
- English UI dictionary and language selector option (English, Español, Català) in Settings.
- Qt standard dialog/control translations (`qtbase` and `qtdeclarative` catalogs) loaded for Spanish and Catalan and bundled in Windows packages (`bin/translations/`).
- `packaging/catholic-formation.metainfo.xml` (AppStream metadata) installed alongside the Linux `.desktop` entry.
- `packaging/version.rc.in` embedding Windows VERSIONINFO metadata and `Catholic Formation` branding into `catholic-formation.exe`.
- `packaging/deploy-windows.py` for MinGW Windows deployment with recursive PE DLL dependency resolution via `objdump`, full QML module closure, filtered plugins and `bin/qt.conf` (`QmlImports`).
- `SECURITY.md`, `.github/CODEOWNERS` and YAML issue templates (`bug_report.yml`, `feature_request.yml`).
- Regression tests for database location, copy-migration safety and Qt translation loading.

### Changed
- Application display name is now **Catholic Formation** everywhere (`QApplication::applicationDisplayName`, window title, installer, desktop file, icons and shortcuts); executable and targets use kebab-case `catholic-formation` (`catholic-formation.exe`).
- Default UI language is now English (`en`); Settings offers English (default), Español and Català, persisted in `QSettings` (`"language"`).
- Database now lives in per-user application data (`QStandardPaths::AppDataLocation`: `%APPDATA%\CatholicFormation\catholic-formation\catequesi.db` on Windows) instead of next to the executable, avoiding `Program Files` permission errors and data loss on uninstall. Existing databases from 1.x locations are migrated by **copy** (originals kept). `CATEQUESI_DB` still overrides the path.
- Version bumped to 2.0.0; CMake `project(VERSION)` is the single source of truth (`CATHOLIC_FORMATION_VERSION`), also embedded in Windows VERSIONINFO and NSIS/CPack metadata.
- Packaging moved from `installer/` to `packaging/`; NSIS script renamed to `packaging/catholic-formation.nsi` (MUI2 in English, application icon, shortcuts in Desktop and Start Menu `Utilidades`, silent upgrade cleaning legacy 1.0 shortcuts/uninstall entries and rescuing legacy DBs before old uninstallers run; uninstaller never deletes user data). Installed readme renamed to `packaging/LEEME.txt`.
- CMake install now deploys Qt dependencies (`qt_generate_deploy_qml_app_script`) on native Windows/macOS when `windeployqt`/`macdeployqt` is available, and configures CPack (`NSIS;ZIP` on Windows, `DragNDrop` on macOS, `TGZ` on Linux) with `catholic-formation-2.0.0-*` file names on all platforms.
- Linux `.desktop` entry now uses `Name=Catholic Formation` and `Exec=catholic-formation` with localized comments.

### Fixed
- Database initialization failures now show a `QMessageBox::critical` dialog and exit cleanly instead of failing silently.
- AppImage build script (`packaging/build-appimage.sh`) now builds in `build/appimage/` (inside `build/` per guide §11), passes executable/desktop/icon explicitly to a single `linuxdeploy` invocation with the Qt plugin, uses `NO_STRIP=1` so the plugin's outdated `strip` no longer fails on modern ELF `.relr.dyn` sections, verifies with `qmlimportscanner` that QML imports resolve inside the AppDir, and packages with `appimagetool`.
- Windows and Linux icons were non-square or malformed (`programa_icon.png` 428×437 installed under `hicolor/256x256`, `.ico` entries 31×32/47×48/…/251×256): `assets/programa_icon.ico` now has standard square sizes 16–256 px (and rebuilds reliably via `OBJECT_DEPENDS`), and Linux installs a square 256×256 `packaging/catholic-formation.png`.
- `build-windows-installer.sh` previously failed to find the deployed folder or NSIS script after renaming; it now cross-compiles MinGW in `build/windows-mingw`, deploys with `deploy-windows.py` and builds both the ZIP (single top-level `catholic-formation-2.0.0-win64/` folder) and NSIS setup in one command (including a local `NSISDIR` mirror and `Target amd64-unicode` when only `amd64` NSIS stubs are installed). `.ps1` updated for native Windows deploy and `Compress-Archive`.
- CI and release workflows were missing `zlib1g-dev` and `qtshadertools`; `release.yml` also overrode CPack generators with `-G` (breaking PowerShell on `NSIS;ZIP`) and ran a redundant `cmake --install`. It now relies on `CMakeLists.txt` generators and uploads only `build/packages/*`.
- Missing Spanish translations (dropdown settings dialog, settings section buttons, spreadsheet error messages) and missing English field labels.
- Excel import now also recognizes column headers and dropdown option values in English.
- Removed unused variable warning in `src/xlsx.cpp`.

## [1.0.0] - 2026-12-26

### Added
- Initial desktop application for parish catechesis data management (Qt 6 + QML).
- Local SQLite storage, record CRUD, search/filter views, Excel import/export, and PDF/print support.
- Spanish/Catalan UI.
