# Genera el instalador NSIS y el ZIP de Catholic Formation en Windows nativo.
#
# Uso (PowerShell, desde la raíz del proyecto):
#   powershell -ExecutionPolicy Bypass -File packaging\build-windows-installer.ps1 [-SkipBuild]
#
# Requiere:
#   - CMake y Qt 6 (MSVC o MinGW) accesible mediante CMAKE_PREFIX_PATH / QT_ROOT_DIR
#     (o Qt en el PATH) y compilador configurado.
#   - NSIS (makensis).

param(
    [switch]$SkipBuild
)

$ErrorActionPreference = "Stop"

$Root = Split-Path -Parent $PSScriptRoot
$VersionMatch = Select-String -Path "$Root\CMakeLists.txt" -Pattern '^\s*VERSION\s+([0-9]+\.[0-9]+\.[0-9]+)' | Select-Object -First 1
$Version = if ($VersionMatch) { $VersionMatch.Matches[0].Groups[1].Value } else { "2.0.0" }

$BuildDir = "$Root\build\windows-native"
$SourceDir = "$Root\dist\catholic-formation-$Version-win64"
$ZipFile = "$Root\dist\catholic-formation-$Version-win64.zip"
$SetupFile = "$Root\dist\catholic-formation-$Version-win64-setup.exe"

function Import-MsvcEnvironment {
    if (Get-Command cl.exe -ErrorAction SilentlyContinue) { return }
    $VsWhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    if (-not (Test-Path $VsWhere)) {
        Write-Host "==> vswhere no encontrado; se omite vcvars64 (puede tratarse de MinGW)"
        return
    }
    $VsPath = & $VsWhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath | Select-Object -First 1
    if (-not $VsPath) { return }
    $VcVars = Join-Path $VsPath "VC\Auxiliary\Build\vcvars64.bat"
    if (-not (Test-Path $VcVars)) { return }

    Write-Host "==> Cargando entorno MSVC desde $VcVars"
    # Wrapper .bat sin espacios en la ruta para evitar problemas de quoting de cmd.exe.
    $TmpBat = Join-Path $env:TEMP "catholic-formation-vcvars-$PID.bat"
    Set-Content -Path $TmpBat -Value "@echo off`r`ncall `"$VcVars`" >nul`r`nset`r`n" -Encoding ASCII
    try {
        $EnvLines = & cmd.exe /d /c $TmpBat
    } finally {
        Remove-Item $TmpBat -Force -ErrorAction SilentlyContinue
    }
    foreach ($Line in $EnvLines) {
        $Idx = $Line.IndexOf('=')
        if ($Idx -gt 0) {
            $Name = $Line.Substring(0, $Idx)
            $Value = $Line.Substring($Idx + 1)
            [System.Environment]::SetEnvironmentVariable($Name, $Value, 'Process')
        }
    }
}

Import-MsvcEnvironment

if (-not $SkipBuild) {
    Write-Host "==> Configurando y compilando Catholic Formation ($Version) en Windows"
    $CmakeArgs = @(
        "-S", $Root,
        "-B", $BuildDir,
        "-DCMAKE_BUILD_TYPE=Release",
        "-DBUILD_TESTING=OFF",
        "-DCATHOLIC_FORMATION_QT_DEPLOY=OFF",
        "-DZLIB_USE_STATIC_LIBS=ON"
    )
    $PrefixPath = if ($env:CMAKE_PREFIX_PATH) { $env:CMAKE_PREFIX_PATH } elseif ($env:QT_ROOT_DIR) { $env:QT_ROOT_DIR } else { "" }
    if ($PrefixPath) { $CmakeArgs += "-DCMAKE_PREFIX_PATH=$PrefixPath" }

    & cmake @CmakeArgs
    if ($LASTEXITCODE -ne 0) { throw "cmake configure falló con código $LASTEXITCODE" }
    & cmake --build $BuildDir --config Release --parallel
    if ($LASTEXITCODE -ne 0) { throw "cmake build falló con código $LASTEXITCODE" }
}

$ExePath = "$SourceDir\bin\catholic-formation.exe"

Write-Host "==> Instalando ejecutable en $SourceDir"
$StageDir = "$BuildDir\install-stage"
if (Test-Path $StageDir) { Remove-Item -Recurse -Force $StageDir }
& cmake --install $BuildDir --config Release --prefix $StageDir
if ($LASTEXITCODE -ne 0) { throw "cmake --install falló con código $LASTEXITCODE" }

if (Test-Path $SourceDir) { Remove-Item -Recurse -Force $SourceDir }
New-Item -ItemType Directory -Force -Path "$SourceDir\bin" | Out-Null
if (-not (Test-Path "$StageDir\bin\catholic-formation.exe")) {
    throw "No se encontró $StageDir\bin\catholic-formation.exe tras cmake --install"
}
Copy-Item "$StageDir\bin\catholic-formation.exe" $ExePath -Force

# windeployqt (ruta explícita, Qt en PATH o QT_ROOT_DIR).
$Windeployqt = $null
$Cmd = Get-Command windeployqt.exe -ErrorAction SilentlyContinue
if (-not $Cmd) { $Cmd = Get-Command windeployqt -ErrorAction SilentlyContinue }
if ($Cmd) { $Windeployqt = $Cmd.Source }
if (-not $Windeployqt -and $env:QT_ROOT_DIR -and (Test-Path "$env:QT_ROOT_DIR\bin\windeployqt.exe")) {
    $Windeployqt = "$env:QT_ROOT_DIR\bin\windeployqt.exe"
}
if (-not $Windeployqt) { throw "windeployqt no encontrado (añade <Qt>/bin al PATH o define QT_ROOT_DIR)" }

Write-Host "==> Desplegando Qt en $SourceDir\bin con $Windeployqt"
& $Windeployqt --release --compiler-runtime --qmldir "$Root\src\qml" $ExePath
if ($LASTEXITCODE -ne 0) { throw "windeployqt falló con código $LASTEXITCODE" }

# qt.conf junto al .exe (mismo formato que deploy-windows.py para MinGW).
$QtConf = @"
[Paths]
Prefix = .
Plugins = .
QmlImports = qml
Qml2Imports = qml
Translations = translations
"@
Set-Content -Path "$SourceDir\bin\qt.conf" -Value $QtConf -Encoding ASCII

# Traducciones de Qt (qtbase/qtdeclarative es, ca) en bin/translations/.
$QtBinDir = Split-Path -Parent $Windeployqt
$QtPrefix = Split-Path -Parent $QtBinDir
$OffscreenPlugin = Join-Path $QtPrefix "plugins\platforms\qoffscreen.dll"
if (Test-Path $OffscreenPlugin) {
    Copy-Item $OffscreenPlugin "$SourceDir\bin\platforms\" -Force
}
$TranslationsSrc = Join-Path $QtPrefix "translations"
if (Test-Path $TranslationsSrc) {
    $TranslationsDst = "$SourceDir\bin\translations"
    New-Item -ItemType Directory -Force -Path $TranslationsDst | Out-Null
    foreach ($name in @("qtbase_es.qm", "qtbase_ca.qm", "qtdeclarative_es.qm", "qtdeclarative_ca.qm")) {
        $src = Join-Path $TranslationsSrc $name
        if (Test-Path $src) { Copy-Item $src $TranslationsDst -Force }
    }
}

# Validación estricta del despliegue antes de empaquetar.
foreach ($Required in @(
    "bin\catholic-formation.exe",
    "bin\Qt6Core.dll",
    "bin\Qt6Gui.dll",
    "bin\Qt6Qml.dll",
    "bin\Qt6Quick.dll",
    "bin\Qt6Sql.dll",
    "bin\platforms\qwindows.dll",
    "bin\sqldrivers\qsqlite.dll",
    "bin\qt.conf"
)) {
    if (-not (Test-Path "$SourceDir\$Required")) { throw "Falta en el despliegue: $Required" }
}
if (-not (Test-Path "$SourceDir\bin\qml\QtQuick")) {
    throw "Falta en el despliegue: bin\qml\QtQuick (módulos QML no desplegados)"
}

Copy-Item "$Root\packaging\LEEME.txt" "$SourceDir\LEEME.txt" -Force
Copy-Item "$Root\LICENSE" "$SourceDir\LICENSE.txt" -Force

Write-Host "==> Creando ZIP"
if (Test-Path $ZipFile) { Remove-Item -Force $ZipFile }
# Usamos ZipArchive con rutas relativas '/' (Compress-Archive en Windows PowerShell 5.1 usa '\\').
Add-Type -AssemblyName System.IO.Compression
Add-Type -AssemblyName System.IO.Compression.FileSystem
$ZipStream = [System.IO.File]::Open($ZipFile, [System.IO.FileMode]::CreateNew)
try {
    $Archive = New-Object System.IO.Compression.ZipArchive($ZipStream, [System.IO.Compression.ZipArchiveMode]::Create)
    try {
        $ParentDir = Split-Path -Parent $SourceDir
        $Files = Get-ChildItem -Path $SourceDir -Recurse -File | Sort-Object FullName
        foreach ($File in $Files) {
            $EntryName = $File.FullName.Substring($ParentDir.Length + 1).Replace('\', '/')
            [System.IO.Compression.ZipFileExtensions]::CreateEntryFromFile(
                $Archive, $File.FullName, $EntryName, [System.IO.Compression.CompressionLevel]::Optimal
            ) | Out-Null
        }
    } finally {
        $Archive.Dispose()
    }
} finally {
    $ZipStream.Dispose()
}

Write-Host "==> Generando instalador NSIS para la versión $Version"
$Makensis = $null
$Cmd = Get-Command makensis.exe -ErrorAction SilentlyContinue
if ($Cmd) { $Makensis = $Cmd.Source }
foreach ($Candidate in @(
    "${env:ProgramFiles(x86)}\NSIS\makensis.exe",
    "$env:ProgramFiles\NSIS\makensis.exe",
    "$env:ProgramData\chocolatey\bin\makensis.exe"
)) {
    if (-not $Makensis -and (Test-Path $Candidate)) { $Makensis = $Candidate }
}
if (-not $Makensis) {
    throw "makensis (NSIS) no encontrado. Instala NSIS (p. ej. 'choco install nsis' o desde https://nsis.sourceforge.io/) y vuelve a ejecutar."
}
Write-Host "==> Usando makensis: $Makensis"

& $Makensis "-DWIN_NATIVE" "-DAPP_VERSION=$Version" "-DSOURCE_DIR=$SourceDir" "-DOUTPUT_FILE=$SetupFile" "$Root\packaging\catholic-formation.nsi"
if ($LASTEXITCODE -ne 0) { throw "NSIS falló con código $LASTEXITCODE" }

foreach ($artifact in @($SetupFile, $ZipFile)) {
    if (-not (Test-Path $artifact)) { throw "No se generó el archivo esperado: $artifact" }
}
Write-Host "==> Artefactos creados:"
Get-Item $SetupFile, $ZipFile | Select-Object Name, Length, LastWriteTime
