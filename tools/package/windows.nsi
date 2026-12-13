; SPDX-License-Identifier: Apache-2.0 OR MIT
; SPDX-FileCopyrightText: 2026 Patrick Gaumond
;
; Windows installer (NSIS 3). Installs the VST3 folder and the CLAP file for all
; users or for you only (docs/FILES_AND_REMOVAL.md). Build it with
; tools/package/windows.sh, which passes the defines below.
;
;   /DVERSION=1.2.3  /DARTEFACTS=<...\DrumPersona_artefacts\Release>
;   /DOUTFILE=<installer.exe>  /DREPO=<repository root>

Unicode true
SetCompressor /SOLID lzma

!ifndef VERSION
  !error "pass /DVERSION=..."
!endif
!ifndef ARTEFACTS
  !error "pass /DARTEFACTS=..."
!endif
!ifndef OUTFILE
  !error "pass /DOUTFILE=..."
!endif
!ifndef REPO
  !error "pass /DREPO=..."
!endif

Name "DrumPersona ${VERSION}"
OutFile "${OUTFILE}"
BrandingText "DrumPersona ${VERSION}"

!define UNINSTALL_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\DrumPersona"

!define MULTIUSER_EXECUTIONLEVEL Highest
!define MULTIUSER_MUI
!define MULTIUSER_INSTALLMODE_COMMANDLINE
!define MULTIUSER_INSTALLMODE_64_BIT 1
!define MULTIUSER_INSTALLMODE_INSTDIR "DrumPersona"
!define MULTIUSER_INSTALLMODE_INSTDIR_REGISTRY_KEY "Software\DrumPersona"
!define MULTIUSER_INSTALLMODE_INSTDIR_REGISTRY_VALUENAME "InstallDir"

!include "MUI2.nsh"
!include "MultiUser.nsh"
!include "x64.nsh"

!define MUI_ICON "${REPO}\branding\DrumPersona.ico"
!define MUI_UNICON "${REPO}\branding\DrumPersona.ico"

!insertmacro MUI_PAGE_LICENSE "${REPO}\LICENSE"
!insertmacro MULTIUSER_PAGE_INSTALLMODE
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"

Var PluginDir

Function .onInit
  ${IfNot} ${RunningX64}
    MessageBox MB_OK|MB_ICONSTOP "DrumPersona needs 64-bit Windows."
    Abort
  ${EndIf}
  !insertmacro MULTIUSER_INIT
FunctionEnd

Function un.onInit
  !insertmacro MULTIUSER_UNINIT
FunctionEnd

Section "DrumPersona"
  SetRegView 64
  ${If} $MultiUser.InstallMode == "AllUsers"
    StrCpy $PluginDir "$COMMONFILES64"
  ${Else}
    StrCpy $PluginDir "$LOCALAPPDATA\Programs\Common"
  ${EndIf}

  ; VST3 (a folder)
  RMDir /r "$PluginDir\VST3\DrumPersona.vst3"
  SetOutPath "$PluginDir\VST3\DrumPersona.vst3"
  File /r "${ARTEFACTS}\VST3\DrumPersona.vst3\*.*"

  ; CLAP (one file)
  SetOutPath "$PluginDir\CLAP"
  File "${ARTEFACTS}\CLAP\DrumPersona.clap"

  ; The uninstaller and what it needs to find the plug-ins again.
  SetOutPath "$INSTDIR"
  File "${REPO}\LICENSE"
  WriteUninstaller "$INSTDIR\Uninstall.exe"
  WriteRegStr SHCTX "Software\DrumPersona" "InstallDir" "$INSTDIR"
  WriteRegStr SHCTX "Software\DrumPersona" "PluginDir" "$PluginDir"
  WriteRegStr SHCTX "${UNINSTALL_KEY}" "DisplayName" "DrumPersona"
  WriteRegStr SHCTX "${UNINSTALL_KEY}" "DisplayVersion" "${VERSION}"
  WriteRegStr SHCTX "${UNINSTALL_KEY}" "Publisher" "Patrick Gaumond"
  WriteRegStr SHCTX "${UNINSTALL_KEY}" "DisplayIcon" "$INSTDIR\Uninstall.exe"
  WriteRegStr SHCTX "${UNINSTALL_KEY}" "UninstallString" '"$INSTDIR\Uninstall.exe" /$MultiUser.InstallMode'
  WriteRegStr SHCTX "${UNINSTALL_KEY}" "QuietUninstallString" '"$INSTDIR\Uninstall.exe" /$MultiUser.InstallMode /S'
  WriteRegDWORD SHCTX "${UNINSTALL_KEY}" "NoModify" 1
  WriteRegDWORD SHCTX "${UNINSTALL_KEY}" "NoRepair" 1
SectionEnd

Section "Uninstall"
  SetRegView 64
  ReadRegStr $PluginDir SHCTX "Software\DrumPersona" "PluginDir"
  ${If} $PluginDir != ""
    RMDir /r "$PluginDir\VST3\DrumPersona.vst3"
    Delete "$PluginDir\CLAP\DrumPersona.clap"
  ${EndIf}

  Delete "$INSTDIR\LICENSE"
  Delete "$INSTDIR\Uninstall.exe"
  RMDir "$INSTDIR"
  DeleteRegKey SHCTX "${UNINSTALL_KEY}"
  DeleteRegKey SHCTX "Software\DrumPersona"

  ; Your data folder is kept unless you say otherwise (a silent uninstall keeps it).
  IfSilent done
  MessageBox MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON1 \
    "Keep your DrumPersona data (your drummers, styles, kits and settings)?" IDYES done
  RMDir /r "$LOCALAPPDATA\DrumPersona"
  done:
SectionEnd
