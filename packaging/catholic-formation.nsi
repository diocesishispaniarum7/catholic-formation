/*
 * Windows installer for Catholic Formation (NSIS, MUI2, English UI).
 *
 * Installs to C:\Program Files\CatholicFormation with the executable at
 * bin\catholic-formation.exe, creates "Catholic Formation" shortcuts on the
 * Desktop and in Start Menu -> Utilidades, and registers an uninstaller under
 * Software\Microsoft\Windows\CurrentVersion\Uninstall\CatholicFormation.
 *
 * Upgrade / safety guarantees:
 *   - Cleans up legacy "Formación católica" (1.0) shortcuts and registry entry.
 *   - Runs any previous uninstaller BEFORE overwriting files.
 *   - Copies legacy catequesi.db files from the installation folder(s) into the
 *     user's %APPDATA% data folder BEFORE running old uninstallers (which used
 *     to delete $INSTDIR recursively). Never overwrites an existing user DB.
 *   - The uninstaller never deletes the user's database or QSettings.
 *
 * Build from the project root (normally via build-windows-installer.sh):
 *   makensis -DAPP_VERSION=2.0.0 packaging/catholic-formation.nsi
 *
 * Supports silent install (/S) and silent uninstall (/S).
 */

; Fedora's mingw-nsis is patched to support multiple target architectures via
; the "Target" command (absent in upstream Windows NSIS). It must run before
; any include so MUI2's default plugins are scanned for amd64-unicode.
; build-windows-installer.sh passes -DMINGW_NSIS_AMD64=1 when supported.
!ifdef MINGW_NSIS_AMD64
  Target amd64-unicode
!endif

!include "LogicLib.nsh"
!include "MUI2.nsh"

; ---------------------------------------------------------------------------
; Application constants
; ---------------------------------------------------------------------------

!ifndef APP_VERSION
  !define APP_VERSION "2.0.0"
!endif

; NSIS resolves relative paths against the script directory.
!define PROJECT_DIR ".."

!ifndef SOURCE_DIR
  !define SOURCE_DIR "${PROJECT_DIR}/dist/catholic-formation-${APP_VERSION}-win64"
!endif

!ifndef OUTPUT_FILE
  !define OUTPUT_FILE "${PROJECT_DIR}/dist/catholic-formation-${APP_VERSION}-win64-setup.exe"
!endif

!define APP_NAME        "Catholic Formation"
!define APP_EXE         "bin\catholic-formation.exe"
!define APP_PUBLISHER   "Juan Miguel Martin"
!define APP_CONTACT     "diocesis.hispaniarum7@gmail.com"
!define APP_HOMEPAGE    "https://github.com/diocesishispaniarum7/catholic-formation"
!define APP_REG_KEY     "Software\Microsoft\Windows\CurrentVersion\Uninstall\CatholicFormation"
!define OLD_REG_KEY     "Software\Microsoft\Windows\CurrentVersion\Uninstall\FormacionCatolica"
!define APP_SHORTCUT    "Catholic Formation"
!define OLD_SHORTCUT    "Formación católica"
!define OLD_SHORTCUT_ASCII "Formacion catolica"
!define APP_MENU_FOLDER "Utilidades"

; ---------------------------------------------------------------------------
; General settings
; ---------------------------------------------------------------------------

Name "${APP_NAME}"
Caption "Install ${APP_NAME}"
BrandingText "${APP_PUBLISHER}"
OutFile "${OUTPUT_FILE}"
InstallDir "$PROGRAMFILES64\CatholicFormation"
InstallDirRegKey HKLM "${APP_REG_KEY}" "InstallLocation"
RequestExecutionLevel admin

Unicode true
SetCompressor /SOLID lzma
SetCompressorDictSize 64
SetDatablockOptimize on
CRCCheck on
XPStyle on

VIProductVersion "${APP_VERSION}.0"
VIAddVersionKey /LANG=1033 "ProductName"     "${APP_NAME}"
VIAddVersionKey /LANG=1033 "ProductVersion"  "${APP_VERSION}"
VIAddVersionKey /LANG=1033 "FileVersion"     "${APP_VERSION}"
VIAddVersionKey /LANG=1033 "CompanyName"     "${APP_PUBLISHER}"
VIAddVersionKey /LANG=1033 "FileDescription" "${APP_NAME} Setup"
VIAddVersionKey /LANG=1033 "LegalCopyright"  "Copyright (C) ${APP_PUBLISHER}"
VIAddVersionKey /LANG=1033 "Comments"        "Contact: ${APP_CONTACT}"

; ---------------------------------------------------------------------------
; MUI2 pages and branding
; ---------------------------------------------------------------------------

!define MUI_ICON   "${PROJECT_DIR}/assets/programa_icon.ico"
!define MUI_UNICON "${PROJECT_DIR}/assets/programa_icon.ico"
!define MUI_FINISHPAGE_RUN "$INSTDIR\bin\catholic-formation.exe"
!define MUI_FINISHPAGE_RUN_TEXT "Launch ${APP_NAME}"

!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH

!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES

!insertmacro MUI_LANGUAGE "English"

Var UserDataDir
Var OldInstallDir

; ---------------------------------------------------------------------------
; Helpers
; ---------------------------------------------------------------------------

; Resolves the roaming %APPDATA% of the current user even when SetShellVarContext
; is "all" (under "all", $APPDATA points to ProgramData).
Function ResolveUserDataDir
  SetShellVarContext current
  StrCpy $UserDataDir "$APPDATA\CatholicFormation\catholic-formation"
  SetShellVarContext all
FunctionEnd

; Copies a legacy catequesi.db from folder $0 into $UserDataDir if the user
; does not already have a database there. 1.0 ran bin\appFormacion_catolica.exe,
; so its live database was normally in bin\. Preserves $0.
Function RescueDbFromDir
  IfFileExists "$UserDataDir\catequesi.db" done 0
  IfFileExists "$0\bin\catequesi.db" 0 checkRoot
    CreateDirectory "$UserDataDir"
    CopyFiles /SILENT "$0\bin\catequesi.db" "$UserDataDir\catequesi.db"
    Goto done
  checkRoot:
  IfFileExists "$0\catequesi.db" 0 done
    CreateDirectory "$UserDataDir"
    CopyFiles /SILENT "$0\catequesi.db" "$UserDataDir\catequesi.db"
  done:
FunctionEnd

!macro RemoveOldShortcuts
  SetShellVarContext all
  Delete "$DESKTOP\${OLD_SHORTCUT}.lnk"
  Delete "$SMPROGRAMS\${APP_MENU_FOLDER}\${OLD_SHORTCUT}.lnk"
  Delete "$SMPROGRAMS\${OLD_SHORTCUT}.lnk"
  Delete "$DESKTOP\${OLD_SHORTCUT_ASCII}.lnk"
  Delete "$SMPROGRAMS\${APP_MENU_FOLDER}\${OLD_SHORTCUT_ASCII}.lnk"
  Delete "$SMPROGRAMS\${OLD_SHORTCUT_ASCII}.lnk"
  SetShellVarContext current
  Delete "$DESKTOP\${OLD_SHORTCUT}.lnk"
  Delete "$SMPROGRAMS\${APP_MENU_FOLDER}\${OLD_SHORTCUT}.lnk"
  Delete "$SMPROGRAMS\${OLD_SHORTCUT}.lnk"
  Delete "$DESKTOP\${OLD_SHORTCUT_ASCII}.lnk"
  Delete "$SMPROGRAMS\${APP_MENU_FOLDER}\${OLD_SHORTCUT_ASCII}.lnk"
  Delete "$SMPROGRAMS\${OLD_SHORTCUT_ASCII}.lnk"
!macroend

; ---------------------------------------------------------------------------
; Installer callbacks
; ---------------------------------------------------------------------------

Function .onInit
  SetRegView 64

  ; Recover a previous 2.x installation folder if present.
  ReadRegStr $0 HKLM "${APP_REG_KEY}" "InstallLocation"
  ${If} $0 != ""
    StrCpy $INSTDIR $0
  ${EndIf}

  ; Locate legacy 1.0 installation folder ("Formacion catolica").
  StrCpy $OldInstallDir ""
  ReadRegStr $0 HKLM "${OLD_REG_KEY}" "InstallLocation"
  ${If} $0 != ""
    StrCpy $OldInstallDir $0
  ${ElseIf} ${FileExists} "$PROGRAMFILES64\Formacion catolica\uninstall.exe"
    StrCpy $OldInstallDir "$PROGRAMFILES64\Formacion catolica"
  ${EndIf}

  Call ResolveUserDataDir
  ${If} $OldInstallDir != ""
    StrCpy $0 $OldInstallDir
    Call RescueDbFromDir
  ${EndIf}
FunctionEnd

; ---------------------------------------------------------------------------
; Sections
; ---------------------------------------------------------------------------

Section "Application" SEC_APP
  SectionIn RO

  SetRegView 64

  ; Rescue databases right before uninstalling previous versions (the user may
  ; have changed $INSTDIR on the directory page).
  Call ResolveUserDataDir
  StrCpy $0 $INSTDIR
  Call RescueDbFromDir
  ${If} $OldInstallDir != ""
    ${If} $OldInstallDir != $INSTDIR
      StrCpy $0 $OldInstallDir
      Call RescueDbFromDir
    ${EndIf}
  ${EndIf}

  ; Run previous uninstallers silently and synchronously (_?= keeps them in
  ; place and makes ExecWait wait until they finish).
  IfFileExists "$INSTDIR\uninstall.exe" 0 noCurrentUninst
    ExecWait '"$INSTDIR\uninstall.exe" /S _?=$INSTDIR' $1
  noCurrentUninst:
  ${If} $OldInstallDir != ""
    ${If} $OldInstallDir != $INSTDIR
      IfFileExists "$OldInstallDir\uninstall.exe" 0 noOldUninst
        ExecWait '"$OldInstallDir\uninstall.exe" /S _?=$OldInstallDir' $1
      noOldUninst:
    ${EndIf}
  ${EndIf}

  DeleteRegKey HKLM "${OLD_REG_KEY}"
  RMDir "$PROGRAMFILES64\Formacion catolica"
  !insertmacro RemoveOldShortcuts

  SetOutPath "$INSTDIR"
!ifdef WIN_NATIVE
  File /r "${SOURCE_DIR}\*"
!else
  File /r "${SOURCE_DIR}/*"
!endif
  WriteUninstaller "$INSTDIR\uninstall.exe"

  ; All-users shortcuts: Desktop and Start Menu -> Utilidades.
  SetShellVarContext all
  CreateDirectory "$SMPROGRAMS\${APP_MENU_FOLDER}"
  CreateShortCut "$SMPROGRAMS\${APP_MENU_FOLDER}\${APP_SHORTCUT}.lnk" \
                 "$INSTDIR\${APP_EXE}" "" "$INSTDIR\${APP_EXE}" 0
  CreateShortCut "$DESKTOP\${APP_SHORTCUT}.lnk" \
                 "$INSTDIR\${APP_EXE}" "" "$INSTDIR\${APP_EXE}" 0
  SetShellVarContext current

  ; Add/Remove Programs entry.
  WriteRegStr HKLM "${APP_REG_KEY}" "DisplayName"     "${APP_NAME}"
  WriteRegStr HKLM "${APP_REG_KEY}" "DisplayVersion"  "${APP_VERSION}"
  WriteRegStr HKLM "${APP_REG_KEY}" "Publisher"       "${APP_PUBLISHER}"
  WriteRegStr HKLM "${APP_REG_KEY}" "Contact"         "${APP_CONTACT}"
  WriteRegStr HKLM "${APP_REG_KEY}" "HelpLink"        "mailto:${APP_CONTACT}"
  WriteRegStr HKLM "${APP_REG_KEY}" "URLInfoAbout"    "${APP_HOMEPAGE}"
  WriteRegStr HKLM "${APP_REG_KEY}" "DisplayIcon"     "$INSTDIR\${APP_EXE},0"
  WriteRegStr HKLM "${APP_REG_KEY}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKLM "${APP_REG_KEY}" "UninstallString" '"$INSTDIR\uninstall.exe"'
  WriteRegStr HKLM "${APP_REG_KEY}" "QuietUninstallString" '"$INSTDIR\uninstall.exe" /S'
  WriteRegDWORD HKLM "${APP_REG_KEY}" "NoModify" 1
  WriteRegDWORD HKLM "${APP_REG_KEY}" "NoRepair" 1
SectionEnd

; ---------------------------------------------------------------------------
; Uninstaller
; ---------------------------------------------------------------------------

Section "Uninstall"
  SetRegView 64

  SetShellVarContext all
  Delete "$DESKTOP\${APP_SHORTCUT}.lnk"
  Delete "$SMPROGRAMS\${APP_MENU_FOLDER}\${APP_SHORTCUT}.lnk"
  RMDir "$SMPROGRAMS\${APP_MENU_FOLDER}"
  Delete "$DESKTOP\${OLD_SHORTCUT}.lnk"
  Delete "$SMPROGRAMS\${APP_MENU_FOLDER}\${OLD_SHORTCUT}.lnk"

  SetShellVarContext current
  Delete "$DESKTOP\${APP_SHORTCUT}.lnk"
  Delete "$SMPROGRAMS\${APP_MENU_FOLDER}\${APP_SHORTCUT}.lnk"
  RMDir "$SMPROGRAMS\${APP_MENU_FOLDER}"

  DeleteRegKey HKLM "${APP_REG_KEY}"

  ; Note: user data in %APPDATA%\CatholicFormation is intentionally preserved.
  RMDir /r "$INSTDIR"
SectionEnd
