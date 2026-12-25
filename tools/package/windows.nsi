; SPDX-License-Identifier: Apache-2.0 OR MIT
; SPDX-FileCopyrightText: 2026 Patrick Gaumond
;
; Windows installer (NSIS 3). Installs the VST3 folder and the CLAP file, the ones you choose on the
; components page (both by default), for all users or for you only (docs/FILES_AND_REMOVAL.md). Build it
; with tools/package/windows.sh, which passes the defines below.
;
;   /DVERSION=1.2.3  /DARTEFACTS=<...\DrumPersona_artefacts\Release>
;   /DOUTFILE=<installer.exe>  /DREPO=<repository root>
;
; From the command line, a silent install takes the formats as /FORMATS=vst3, /FORMATS=clap or
; /FORMATS=vst3,clap (both when it is not given), and the folder as /CurrentUser or /AllUsers:
;
;   DrumPersona-1.2.3-Windows-x64.exe /S /CurrentUser /FORMATS=clap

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
!include "LogicLib.nsh"
!include "Sections.nsh"
!include "FileFunc.nsh"

!insertmacro GetParameters
!insertmacro GetOptions

!define MUI_ICON "${REPO}\branding\DrumPersona.ico"
!define MUI_UNICON "${REPO}\branding\DrumPersona.ico"
!define MUI_COMPONENTSPAGE_SMALLDESC

!insertmacro MUI_PAGE_LICENSE "${REPO}\LICENSE"
!insertmacro MULTIUSER_PAGE_INSTALLMODE
!define MUI_PAGE_CUSTOMFUNCTION_LEAVE ComponentsLeave
!insertmacro MUI_PAGE_COMPONENTS
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"

Var PluginDir

Function un.onInit
  !insertmacro MULTIUSER_UNINIT
FunctionEnd

; Where the plug-ins go: the common folder of all users, or yours.
Section "-Folder"
  SetRegView 64
  ${If} $MultiUser.InstallMode == "AllUsers"
    StrCpy $PluginDir "$COMMONFILES64"
  ${Else}
    StrCpy $PluginDir "$LOCALAPPDATA\Programs\Common"
  ${EndIf}
SectionEnd

; A format you leave out is left as it is: another copy of it already installed stays.
Section "VST3" SecVST3
  RMDir /r "$PluginDir\VST3\DrumPersona.vst3"
  SetOutPath "$PluginDir\VST3\DrumPersona.vst3"
  File /r "${ARTEFACTS}\VST3\DrumPersona.vst3\*.*"
SectionEnd

Section "CLAP" SecCLAP
  SetOutPath "$PluginDir\CLAP"
  File "${ARTEFACTS}\CLAP\DrumPersona.clap"
SectionEnd

; The uninstaller and what it needs to find the plug-ins again.
Section "-Uninstaller"
  SetRegView 64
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

; These two use the sections (SecVST3 and SecCLAP are known from their Section on).
Function .onInit
  ${IfNot} ${RunningX64}
    MessageBox MB_OK|MB_ICONSTOP "DrumPersona needs 64-bit Windows." /SD IDOK
    Abort
  ${EndIf}
  !insertmacro MULTIUSER_INIT

  ; /FORMATS=vst3, /FORMATS=clap or /FORMATS=vst3,clap: the formats to install (both when it is not given).
  ${GetParameters} $R1
  ClearErrors
  ${GetOptions} $R1 "/FORMATS=" $R0
  ${IfNot} ${Errors}
    ${If} $R0 == "vst3"
      !insertmacro UnselectSection ${SecCLAP}
    ${ElseIf} $R0 == "clap"
      !insertmacro UnselectSection ${SecVST3}
    ${ElseIf} $R0 == "vst3,clap"
    ${OrIf} $R0 == "clap,vst3"
      ; both stay ticked
    ${Else}
      MessageBox MB_OK|MB_ICONSTOP "Unknown formats '$R0'. Use /FORMATS=vst3, /FORMATS=clap or /FORMATS=vst3,clap." /SD IDOK
      SetErrorLevel 2
      Abort
    ${EndIf}
  ${EndIf}
FunctionEnd

; At least one format: an installer that installs nothing is a mistake.
Function ComponentsLeave
  SectionGetFlags ${SecVST3} $R0
  SectionGetFlags ${SecCLAP} $R1
  IntOp $R0 $R0 | $R1
  IntOp $R0 $R0 & ${SF_SELECTED}
  ${If} $R0 == 0
    MessageBox MB_OK|MB_ICONEXCLAMATION "Choose at least one format: VST3 or CLAP."
    Abort
  ${EndIf}
FunctionEnd

!insertmacro MUI_FUNCTION_DESCRIPTION_BEGIN
  !insertmacro MUI_DESCRIPTION_TEXT ${SecVST3} "The VST3 plug-in, for the hosts that read VST3."
  !insertmacro MUI_DESCRIPTION_TEXT ${SecCLAP} "The CLAP plug-in, for the hosts that read CLAP."
!insertmacro MUI_FUNCTION_DESCRIPTION_END

; Whichever of the two is there goes, whatever was chosen when it was installed.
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
