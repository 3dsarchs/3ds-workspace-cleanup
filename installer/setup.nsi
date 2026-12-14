; SPDX-License-Identifier: MIT
; Build from the root with python installer/build.py. NSIS 3.11+, UTF-8.
Target amd64-unicode
RequestExecutionLevel user
ManifestSupportedOS Win10
SetCompressor /SOLID lzma
SetDateSave off
CRCCheck force
!include MUI2.nsh
!include LogicLib.nsh
!include WinVer.nsh

!define APP "3DS Workspace Cleanup"
!define EXE "3DS-Workspace-Cleanup-x64.exe"
!define VERSION "0.2.0-alpha.1"
!define DIR "$LOCALAPPDATA\Programs\${APP}"
!define KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\3DSWorkspaceCleanup"
!define LINK "$SMPROGRAMS\${APP}.lnk"
Name "${APP} ${VERSION}"
OutFile "../dist/3DS-Workspace-Cleanup-Setup-x64.exe"
InstallDir "${DIR}"
BrandingText "3DS Architects  |  ${VERSION}"
VIProductVersion "0.2.0.1"
VIAddVersionKey /LANG=1033 "ProductName" "${APP}"
VIAddVersionKey /LANG=1033 "ProductVersion" "${VERSION}"
VIAddVersionKey /LANG=1033 "FileVersion" "${VERSION}"
VIAddVersionKey /LANG=1033 "FileDescription" "${APP} | Per-user setup (x64)"
VIAddVersionKey /LANG=1033 "LegalCopyright" "(c) 2026 3DS Architects contributors. MIT."
VIAddVersionKey /LANG=1033 "CompanyName" "3DS Architects contributors"

!define MUI_ABORTWARNING
!define MUI_WELCOMEPAGE_TITLE "${APP}"
!define MUI_WELCOMEPAGE_TEXT "$(Welcome)"
!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "Spanish"
!insertmacro MUI_LANGUAGE "English"

LangString Welcome ${LANG_SPANISH} "Vista previa de solo lectura para Windows x64.$\r$\n$\r$\nSe instalará para tu usuario en:$\r$\n$INSTDIR$\r$\n$\r$\nAgrega un acceso en Inicio. No abre la aplicación, no analiza archivos y no crea tareas programadas."
LangString Welcome ${LANG_ENGLISH} "Read-only preview for Windows x64.$\r$\n$\r$\nInstall for your user only in:$\r$\n$INSTDIR$\r$\n$\r$\nAdds a Start menu shortcut. Does not launch the app, scan files or schedule jobs."
LangString Unsupported ${LANG_SPANISH} "Se necesita Windows 10 u 11 x64."
LangString Unsupported ${LANG_ENGLISH} "Requires Windows 10 or 11 x64."
LangString Exists ${LANG_SPANISH} "La instalación ya existe o la ruta no es segura. Desinstalá la versión anterior y revisá la carpeta antes de reintentar."
LangString Exists ${LANG_ENGLISH} "Installation already exists or the location is unsafe. Uninstall the old version and check the folder before retrying."
LangString Failed ${LANG_SPANISH} "No se completó la operación. Cerrá la aplicación, revisá los permisos de la carpeta y volvé a intentarlo."
LangString Failed ${LANG_ENGLISH} "Operation incomplete. Close the app, check folder permissions and try again."

; Decline redirected application directories and invalid paths. Never use a
; directory passed by a caller as the uninstall target.
!macro GuardLocation bad
  StrCmp "$LOCALAPPDATA" "" ${bad}
  StrCmp "$SMPROGRAMS" "" ${bad}
  StrCmp "$INSTDIR" "${DIR}" +2
    Goto ${bad}
  System::Call 'kernel32::GetFileAttributesW(w "$LOCALAPPDATA\Programs")i.r1'
  ${If} $1 != -1
    IntOp $1 $1 & 0x400
    IntCmp $1 0 +2
      Goto ${bad}
  ${EndIf}
  System::Call 'kernel32::GetFileAttributesW(w "$INSTDIR")i.r1'
  ${If} $1 != -1
    IntOp $1 $1 & 0x400
    IntCmp $1 0 +2
      Goto ${bad}
  ${EndIf}
!macroend

Function .onInit
  SetShellVarContext current
  SetRegView 64
  StrCpy $INSTDIR "${DIR}"
  ${IfNot} ${AtLeastWin10}
    MessageBox MB_ICONSTOP|MB_OK "$(Unsupported)" /SD IDOK
    SetErrorLevel 1
    Abort
  ${EndIf}
FunctionEnd

Section "${APP}"
  !insertmacro GuardLocation existing
  IfFileExists "$INSTDIR\${EXE}" existing
  IfFileExists "$INSTDIR\Uninstall.exe" existing
  IfFileExists "${LINK}" existing
  ReadRegStr $0 HKCU "${KEY}" "InstallLocation"
  StrCmp $0 "" +2
    Goto existing
  ClearErrors
  SetOutPath "$INSTDIR"
  IfErrors failed
  SetOverwrite off
  File "../dist/${EXE}"
  IfErrors failed
  WriteUninstaller "$INSTDIR\Uninstall.exe"
  IfErrors rollback
  CreateShortCut "${LINK}" "$INSTDIR\${EXE}"
  IfErrors rollback
  WriteRegStr HKCU "${KEY}" "DisplayName" "${APP}"
  WriteRegStr HKCU "${KEY}" "DisplayVersion" "${VERSION}"
  WriteRegStr HKCU "${KEY}" "DisplayIcon" "$INSTDIR\${EXE}"
  WriteRegStr HKCU "${KEY}" "Publisher" "3DS Architects contributors"
  WriteRegStr HKCU "${KEY}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKCU "${KEY}" "UninstallString" '"$INSTDIR\Uninstall.exe"'
  WriteRegDWORD HKCU "${KEY}" "NoModify" 1
  WriteRegDWORD HKCU "${KEY}" "NoRepair" 1
  IfErrors rollback
  Goto done
existing:
  MessageBox MB_ICONSTOP|MB_OK "$(Exists)" /SD IDOK
  SetErrorLevel 2
  Abort
rollback:
  DeleteRegKey HKCU "${KEY}"
  Delete "${LINK}"
  Delete "$INSTDIR\Uninstall.exe"
  Delete "$INSTDIR\${EXE}"
failed:
  MessageBox MB_ICONSTOP|MB_OK "$(Failed)" /SD IDOK
  SetErrorLevel 1
  Abort
done:
SectionEnd

Section "Uninstall"
  SetShellVarContext current
  SetRegView 64
  !insertmacro GuardLocation failed
  ReadRegStr $0 HKCU "${KEY}" "InstallLocation"
  StrCmp "$0" "$INSTDIR" +2
    Goto failed
  ClearErrors
  Delete "$INSTDIR\${EXE}"
  IfErrors failed
  Delete "${LINK}"
  IfErrors failed
  Delete "$INSTDIR\Uninstall.exe"
  IfErrors failed
  DeleteRegKey HKCU "${KEY}"
  IfErrors failed
  SetOutPath "$TEMP"
  ; Non-recursive: any reports or other files keep this directory alive.
  RMDir "$INSTDIR"
  SetErrorLevel 0
  Goto done
failed:
  MessageBox MB_ICONSTOP|MB_OK "$(Failed)" /SD IDOK
  SetErrorLevel 1
  Abort
done:
SectionEnd
