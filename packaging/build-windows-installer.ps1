# Genera el instalador NSIS y el ZIP de Catholic Formation en Windows nativo.
#
# Uso (PowerShell, desde la raíz del proyecto):
#   powershell -ExecutionPolicy Bypass -File packaging\build-windows-installer.ps1 [-SkipBuild]
#
# Requiere:
#   - CMake y Qt 6 (MSVC o MinGW) accesible mediante CMAKE_PREFIX_PATH (o Qt instalado
#     en la ruta por defecto) y compilador configurado.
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

$Makensis = "${env:ProgramFiles(x86)}\NSIS\makensis.exe"
if (-not (Test-Path $Makensis)) { $Makensis = "$env:ProgramFiles\NSIS\makensis.exe" }
if (-not (Test-Path $Makensis)) { $Makensis = "makensis" }

if (-not $SkipBuild) {
    Write-Host "==> Configurando y compilando Catholic Formation ($Version) en Windows"
    cmake -S $Root -B $BuildDir -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF
    if ($LASTEXITCODE -ne 0) { throw "cmake configure falló con código $LASTEXITCODE" }
    cmake --build $BuildDir --config Release --parallel
    if ($LASTEXITCODE -ne 0) { throw "cmake build falló con código $LASTEXITCODE" }
}

Write-Host "==> Desplegando dependencias Qt en $SourceDir"
if (Test-Path $SourceDir) { Remove-Item -Recurse -Force $SourceDir }
cmake --install $BuildDir --config Release --prefix $SourceDir
if ($LASTEXITCODE -ne 0) { throw "cmake --install falló con código $LASTEXITCODE" }

# Verifica que windeployqt haya dejado las DLL de Qt en bin/; si no, usa windeployqt directamente.
$Windeployqt = Get-Command windeployqt -ErrorAction SilentlyContinue
if ($Windeployqt -and -not (Test-Path "$SourceDir\bin\Qt6Core.dll")) {
    & $Windeployqt.Source --release --qmldir "$Root\src\qml" "$SourceDir\bin\catholic-formation.exe"
    if ($LASTEXITCODE -ne 0) { throw "windeployqt falló con código $LASTEXITCODE" }
}
if (-not (Test-Path "$SourceDir\bin\Qt6Core.dll")) {
    throw "No se desplegaron las DLL de Qt en $SourceDir\bin (comprueba windeployqt / qtpaths)."
}

# Traducciones de Qt (qtbase/qtdeclarative es, ca) junto a la aplicación.
$TranslationsSrc = $null
if ($Windeployqt) {
    $QtBinDir = Split-Path -Parent $Windeployqt.Source
    $QtPrefix = Split-Path -Parent $QtBinDir
    $TranslationsSrc = Join-Path $QtPrefix "translations"
}
if ($TranslationsSrc -and (Test-Path $TranslationsSrc)) {
    $TranslationsDst = "$SourceDir\bin\translations"
    New-Item -ItemType Directory -Force -Path $TranslationsDst | Out-Null
    foreach ($name in @("qtbase_es.qm", "qtbase_ca.qm", "qtdeclarative_es.qm", "qtdeclarative_ca.qm")) {
        $src = Join-Path $TranslationsSrc $name
        if (Test-Path $src) { Copy-Item $src $TranslationsDst -Force }
    }
}

Copy-Item "$Root\packaging\LEEME.txt" "$SourceDir\LEEME.txt" -Force
Copy-Item "$Root\LICENSE" "$SourceDir\LICENSE.txt" -Force

Write-Host "==> Creando ZIP"
if (Test-Path $ZipFile) { Remove-Item -Force $ZipFile }
Compress-Archive -Path $SourceDir -DestinationPath $ZipFile -CompressionLevel Optimal

Write-Host "==> Generando instalador NSIS para la versión $Version"
& $Makensis "-DAPP_VERSION=$Version" "-DSOURCE_DIR=$SourceDir" "-DOUTPUT_FILE=$SetupFile" "$Root\packaging\catholic-formation.nsi"
if ($LASTEXITCODE -ne 0) { throw "NSIS falló con código $LASTEXITCODE" }

foreach ($artifact in @($SetupFile, $ZipFile)) {
    if (-not (Test-Path $artifact)) { throw "No se generó el archivo esperado: $artifact" }
}
Write-Host "==> Artefactos creados:"
Get-Item $SetupFile, $ZipFile | Select-Object Name, Length, LastWriteTime
