; Rwnd's Windows installer. Needs no administrator rights.
;   makensis -DVERSION=2.0.0 -DFILES=<folder with bin, data and obs-plugins> -DOUT=Rwnd-Setup.exe -DROOT=<this repository> rwnd.nsi
Unicode true
!include MUI2.nsh
!include LogicLib.nsh
!include FileFunc.nsh
!include x64.nsh

Name "Rwnd"
OutFile "${OUT}"
RequestExecutionLevel user
InstallDir "$LOCALAPPDATA\Programs\Rwnd"
SetCompressor /SOLID lzma
SetCompressorDictSize 64
ManifestDPIAware true
BrandingText "Rwnd ${VERSION}"
VIProductVersion "${VERSION}.0"
VIAddVersionKey ProductName "Rwnd"
VIAddVersionKey FileDescription "Rwnd Setup"
VIAddVersionKey FileVersion "${VERSION}"
VIAddVersionKey LegalCopyright "GPL-2.0-or-later. Made from OBS Studio."

!define KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\Rwnd"
!define MUI_ICON "${ROOT}/frontend/rwnd/rwnd.ico"
!define MUI_UNICON "${ROOT}/frontend/rwnd/rwnd.ico"
!define MUI_FINISHPAGE_RUN "$INSTDIR\bin\64bit\Rwnd.exe"
!define MUI_FINISHPAGE_RUN_TEXT "Open Rwnd"
!define MUI_FINISHPAGE_RUN_FUNCTION OpenApp
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"

Var Tries

Function OpenApp
  ; OBS finds its data from the folder it starts in
  SetOutPath "$INSTDIR\bin\64bit"
  Exec '"$INSTDIR\bin\64bit\Rwnd.exe"'
FunctionEnd

Function .onInit
  ${IfNot} ${RunningX64}
    MessageBox MB_ICONSTOP "Rwnd needs 64-bit Windows." /SD IDOK
    Abort
  ${EndIf}
FunctionEnd

; waits for Rwnd to close, because Windows won't replace a program that is running
!macro WaitClosed UN
Function ${UN}WaitClosed
  StrCpy $Tries 0
  ${Do}
    ${IfNot} ${FileExists} "$INSTDIR\bin\64bit\Rwnd.exe"
      Return
    ${EndIf}
    ClearErrors
    FileOpen $0 "$INSTDIR\bin\64bit\Rwnd.exe" a
    ${IfNot} ${Errors}
      FileClose $0
      Return
    ${EndIf}
    Sleep 500
    IntOp $Tries $Tries + 1
    ${If} $Tries > 40
      MessageBox MB_RETRYCANCEL|MB_ICONEXCLAMATION "Rwnd is open. Close it, then choose Retry." /SD IDCANCEL IDRETRY again
      Abort
      again:
      StrCpy $Tries 0
    ${EndIf}
  ${Loop}
FunctionEnd
!macroend
!insertmacro WaitClosed ""
!insertmacro WaitClosed "un."

Section
  Call WaitClosed
  ; only Rwnd's own folders: settings live in %APPDATA%\Rwnd and stay
  RMDir /r "$INSTDIR\bin"
  RMDir /r "$INSTDIR\data"
  RMDir /r "$INSTDIR\obs-plugins"
  SetOutPath "$INSTDIR"
  File /r "${FILES}\*"
  WriteUninstaller "$INSTDIR\Uninstall.exe"
  SetOutPath "$INSTDIR\bin\64bit"
  CreateShortcut "$SMPROGRAMS\Rwnd.lnk" "$INSTDIR\bin\64bit\Rwnd.exe"
  ${GetParameters} $1
  ClearErrors
  ${GetOptions} $1 "/UPDATE" $2
  ${If} ${Errors}
    CreateShortcut "$DESKTOP\Rwnd.lnk" "$INSTDIR\bin\64bit\Rwnd.exe"
  ${EndIf}
  WriteRegStr HKCU "${KEY}" DisplayName "Rwnd"
  WriteRegStr HKCU "${KEY}" DisplayVersion "${VERSION}"
  WriteRegStr HKCU "${KEY}" Publisher "Astro Panda"
  WriteRegStr HKCU "${KEY}" DisplayIcon "$INSTDIR\bin\64bit\Rwnd.exe"
  WriteRegStr HKCU "${KEY}" InstallLocation "$INSTDIR"
  WriteRegStr HKCU "${KEY}" UninstallString '"$INSTDIR\Uninstall.exe"'
  WriteRegStr HKCU "${KEY}" QuietUninstallString '"$INSTDIR\Uninstall.exe" /S'
  WriteRegStr HKCU "${KEY}" URLInfoAbout "https://github.com/astro-paanda/rwnd"
  WriteRegDWORD HKCU "${KEY}" NoModify 1
  WriteRegDWORD HKCU "${KEY}" NoRepair 1
  ${GetSize} "$INSTDIR" "/S=0K" $0 $1 $2
  WriteRegDWORD HKCU "${KEY}" EstimatedSize $0

  SetRegView 64
  ReadRegDWORD $0 HKLM "SOFTWARE\Microsoft\VisualStudio\14.0\VC\Runtimes\x64" Installed
  ${If} $0 != 1
    MessageBox MB_YESNO|MB_ICONINFORMATION "Rwnd also needs Microsoft's Visual C++ runtime, which isn't on this PC yet. Open Microsoft's download now?" /SD IDNO IDNO skip
    ExecShell open "https://aka.ms/vs/17/release/vc_redist.x64.exe"
    skip:
  ${EndIf}

  ; an update from inside the app opens it again
  ${GetParameters} $1
  ClearErrors
  ${GetOptions} $1 "/UPDATE" $2
  ${IfNot} ${Errors}
    Call OpenApp
  ${EndIf}
SectionEnd

Section Uninstall
  Call un.WaitClosed
  RMDir /r "$INSTDIR\bin"
  RMDir /r "$INSTDIR\data"
  RMDir /r "$INSTDIR\obs-plugins"
  Delete "$INSTDIR\Uninstall.exe"
  Delete "$INSTDIR\*.txt"
  RMDir "$INSTDIR"
  Delete "$SMPROGRAMS\Rwnd.lnk"
  Delete "$DESKTOP\Rwnd.lnk"
  DeleteRegKey HKCU "${KEY}"
SectionEnd
