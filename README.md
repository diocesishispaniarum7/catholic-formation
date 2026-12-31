# Catholic Formation

**Catholic Formation** (`catholic-formation` en línea de comandos y archivos) es una aplicación de escritorio para la gestión de datos de catequesis de una parroquia, desarrollada con Qt 6 (QML) y C++17. Está pensada como una herramienta sencilla y universal para que cualquier sacerdote o responsable de catequesis pueda descargarla y usarla en su parroquia.

- **Versión:** 2.0.0 (`project(VERSION)` en `CMakeLists.txt` es la única fuente de verdad).
- **Idiomas de interfaz:** **English** (por defecto), **Español** y **Català**, seleccionables en *Settings* y guardados automáticamente en `QSettings` (clave `"language"`). Las traducciones estándar de Qt (diálogos, botones, controles) también se localizan al cambiar de idioma.

## Características

- Formulario de inscripción de datos.
- Base de datos completa y vistas por categorías (datos personales, familiares, escolares, parroquiales, inscripción a catequesis y actualización de datos).
- Búsqueda, alta, edición y eliminación de registros.
- Exportación e importación en Excel (`.xlsx`) (encabezados reconocidos en catalán, castellano e inglés).
- Exportación a PDF e impresión A4 del formulario.
- Base de datos local SQLite por usuario (segura con el programa instalado en `Program Files`).
- Desplegables configurables desde la aplicación.

## Tecnologías

- C++17
- Qt 6 (Core, Gui, Widgets, Qml, Quick, QuickControls2, QuickDialogs2, PrintSupport, Sql)
- QML para la interfaz (estilo `Basic`)
- SQLite (driver `QSQLITE` de Qt)
- CMake (Presets y CPack) y Ninja

## Requisitos

- Qt 6.5 o superior
- CMake 3.21 o superior
- Compilador C++17
- zlib

En Fedora, por ejemplo:

```bash
sudo dnf install qt6-qtbase-devel qt6-qtdeclarative-devel zlib-devel cmake ninja-build gcc-c++
```

En Ubuntu/Debian:

```bash
sudo apt-get install qt6-base-dev qt6-declarative-dev qt6-tools-dev zlib1g-dev cmake ninja-build g++
```

## Compilar y ejecutar

Con CMake Presets (recomendado, guía §12.1):

```bash
cmake --preset dev
cmake --build --preset dev
./build/dev/catholic-formation
```

Otros presets disponibles: `release` (Release) y `ci` (RelWithDebInfo, usado en CI).

## Pruebas

```bash
ctest --preset dev --output-on-failure
# o con el preset de CI:
cmake --preset ci && cmake --build --preset ci
ctest --preset ci --output-on-failure
```

Se ejecutan dos pruebas CTest sobre directorios temporales aislados:

- `smoke_test`: integración de la interfaz QML (incluido el selector de idiomas y los traductores estándar de Qt), el backend, la importación/exportación y la ubicación/migración de la base de datos.
- `core_test`: robustez del lector XLSX ante archivos corruptos o XML inválido, localización de selects en `familiars`, `optionsstore`, importación atómica con rollback y codificación UTF-8 de errores, y exportación PDF con comprobación real de escritura.

## Datos y base de datos

La base de datos (`catequesi.db`) **no** se guarda junto al ejecutable: se almacena en la carpeta de datos del usuario (`QStandardPaths::AppDataLocation`), de modo que la aplicación funciona correctamente instalada en `C:\Program Files` y los datos sobreviven a desinstalaciones y actualizaciones:

- **Windows:** `%APPDATA%\CatholicFormation\catholic-formation\catequesi.db`
- **Linux:** `~/.local/share/CatholicFormation/catholic-formation/catequesi.db`
- **macOS:** `~/Library/Application Support/CatholicFormation/catholic-formation/catequesi.db`

Detalles:

- Si no existe, se crea automáticamente al arrancar con el esquema necesario y vacía.
- **Migración desde la versión 1.x:** si aún no existe una base de datos en la nueva ubicación, se copia automáticamente la que existiera junto al ejecutable (`catequesi.db` o `../catequesi.db` relativo al `.exe`, o en el directorio de trabajo). **El archivo original no se borra ni se sobrescribe.** El instalador de Windows también rescata la base de datos antes de ejecutar el desinstalador antiguo.
- Si falla la apertura de la base de datos, la aplicación muestra un mensaje de error (`QMessageBox`) en lugar de continuar sin datos.
- Variable de entorno `CATEQUESI_DB`: permite forzar una ruta de archivo SQLite concreta (útil para pruebas o perfiles portables).
- Preferencias (`QSettings`): organización `CatholicFormation`, aplicación `catholic-formation`.

## Paquetes e instaladores (`packaging/`)

Todos los archivos y scripts de empaquetado viven en `packaging/` (no se usa una carpeta `installer/` en la raíz, siguiendo la guía Qt 6 §3 y §11). Los artefactos finales se generan en `dist/` con el prefijo `catholic-formation-2.0.0-`:

- **Windows (desde Linux, MinGW cruzado):**

  ```bash
  ./packaging/build-windows-installer.sh
  ```

  Compila en `build/windows-mingw` con el toolchain Qt de MinGW, despliega con `packaging/deploy-windows.py` (cierra recursivamente las DLL vía `objdump`, copia plugins y módulos QML completos y traducciones `.qm` de Qt, y escribe `bin/qt.conf` con `QmlImports`), y genera:
  - `dist/catholic-formation-2.0.0-win64/` (carpeta autocontenida)
  - `dist/catholic-formation-2.0.0-win64.zip`
  - `dist/catholic-formation-2.0.0-win64-setup.exe` (instalador NSIS MUI2 en inglés, `packaging/catholic-formation.nsi`)

  Requisitos en Fedora: `mingw64-gcc-c++ mingw64-binutils mingw64-qt6-qtbase mingw64-qt6-qtdeclarative mingw64-qt6-qtshadertools mingw64-qt6-qtsvg mingw-nsis-base mingw64-nsis cmake ninja-build python3`. Si el `makensis` instalado no encuentra el stub `x86-unicode` por defecto pero tiene stubs/plugins `amd64-unicode` (paquete `mingw-nsis` de Fedora), el script crea automáticamente un `NSISDIR` espejo local en `build/nsis-stubs` sin `root` y activa `Target amd64-unicode` mediante `-DMINGW_NSIS_AMD64=1` (bloque `!ifdef` en el `.nsi`, inofensivo en NSIS oficial de Windows). El ZIP contiene una única carpeta raíz `catholic-formation-2.0.0-win64/`. Usa `--skip-build` para reempaquetar sin recompilar.

- **Windows (compilación nativa en Windows con PowerShell):**

  ```powershell
  powershell -ExecutionPolicy Bypass -File packaging\build-windows-installer.ps1
  ```

  Instala a `C:\Program Files\CatholicFormation` con el programa en `bin\catholic-formation.exe`, accesos directos **«Catholic Formation»** en el Escritorio y en `Inicio -> Utilidades`, y entrada en *Aplicaciones instaladas*. Al actualizar desde 1.0 elimina las entradas/accesos antiguos «Formación católica» y conserva los datos. El desinstalador **nunca** borra la base de datos ni las preferencias del usuario.

- **AppImage (Linux x86_64):**

  ```bash
  ./packaging/build-appimage.sh
  ```

  Compila en `build/appimage`, despliega con `linuxdeploy` + plugin Qt en una sola pasada (`NO_STRIP=1` para evitar el `strip` antiguo del plugin), verifica con `qmlimportscanner` que todos los módulos QML se resuelven dentro de la AppDir y genera `dist/catholic-formation-2.0.0-x86_64.AppImage` con `appimagetool`.

- **CPack (builds locales multiplataforma):**

  ```bash
  cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
  cmake --build build --parallel
  cpack --config build/CPackConfig.cmake -C Release -B build/packages
  ```

  Generadores por defecto: `NSIS;ZIP` en Windows, `DragNDrop` en macOS y `TGZ` en Linux. En Windows/macOS nativos se ejecuta `qt_generate_deploy_qml_app_script()` durante `install()` cuando hay `windeployqt`/`macdeployqt` disponible (opción `CATHOLIC_FORMATION_QT_DEPLOY`, activada por defecto; `build-windows-installer.ps1` la desactiva para ejecutar él mismo `windeployqt` y dejar una estructura plana en `bin/`).

### CI y Releases en GitHub Actions

- **CI (`.github/workflows/ci.yml`):** compila con CMake (`preset ci`) y ejecuta `ctest` en `ubuntu-latest` y `windows-latest` (MSVC) con Qt `6.8.3` vía `jurplel/install-qt-action@v4` y `modules: 'qtshadertools'` (`qtbase` y `qtdeclarative` forman parte del paquete base de `aqt` y **no** se pasan en `modules`).
- **Release (`.github/workflows/release.yml`):**
  - Al hacer `git push origin vX.Y.Z` (tag `v*`), compila y prueba en Windows y Linux y publica **una única release** con los paquetes oficiales del proyecto: instalador NSIS + ZIP de Windows, AppImage de Linux y `SHA256SUMS.txt` (no se generan paquetes para macOS).
  - Publicación centralizada en un solo job (`publish`, con `concurrency` por tag) para evitar carreras al subir adjuntos. Si la release ya existe, conserva el título y las notas escritas a mano y solo reemplaza los archivos adjuntos.
  - Permite ejecución manual (`workflow_dispatch`): sobre una **rama** (p. ej. `main`) compila, prueba y sube artefactos descargables del run **sin tocar ninguna release** (ideal para probar el empaquetado); sobre un **tag** publica/actualiza la release de ese tag.

## Estructura del proyecto

- `src/core/`: núcleo C++ (configuración, base de datos, i18n, opciones, Excel y modelos).
- `src/ui/`: fachada QML (`appbackend`) y generación del formulario PDF/impresión (`formdocument`).
- `src/main.cpp` y `src/qml/`: punto de entrada e interfaz QML (con tokens de diseño en `Theme.js`).
- `assets/`: recursos gráficos e icono Windows (`programa_icon.ico`).
- `tests/`: pruebas de integración y robustez (`smoke_test.cpp`, `core_test.cpp`).
- `packaging/`: `.desktop`, AppStream (`metainfo.xml`), icono Linux 256×256 (`catholic-formation.png`), script NSIS, `LEEME.txt`, `deploy-windows.py`, `version.rc.in` y scripts de empaquetado.
- `docs/`: documentación adicional (capturas, etc.).
- `.github/`: workflows CI/release, plantillas de issues y PR, `dependabot.yml`.
- `build/`: directorio de compilación (ignorado por git).

## Contribuir

Consulta [CONTRIBUTING.md](CONTRIBUTING.md) y el [CODE_OF_CONDUCT.md](CODE_OF_CONDUCT.md). Para comunicar vulnerabilidades, revisa [SECURITY.md](SECURITY.md).

## Licencia

Este proyecto se distribuye bajo la licencia MIT. Consulta el archivo [LICENSE](LICENSE).

## Autor y contacto

- Autor: Juan Miguel Martin
- Contacto: diocesis.hispaniarum7@gmail.com
- Repositorio: https://github.com/diocesishispaniarum7/catholic-formation
