; Game Layers per-user installer: no admin rights, installs to
; %LOCALAPPDATA%\Programs\Game Layers, Start menu shortcut, uninstall entry.
; Built by tools/package.sh with:
;   makensis -DLIST=<file lists dir> -DVER=0.1.0 -DNUM=57 -DOUT=<setup.exe> installer/gamelayers.nsi
; Recordings and settings are never touched on update; uninstall keeps recordings.

Unicode true
SetCompressor /SOLID lzma
RequestExecutionLevel user
ManifestDPIAware true

!include "MUI2.nsh"
!include "FileFunc.nsh"

!define APP "Game Layers"
!define EXE "GameLayers.exe"
!define UNINST_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\GameLayers"
!define RUN_KEY "Software\Microsoft\Windows\CurrentVersion\Run"

Name "${APP}"
OutFile "${OUT}"
InstallDir "$LOCALAPPDATA\Programs\${APP}"
InstallDirRegKey HKCU "${UNINST_KEY}" "InstallLocation"
BrandingText "${APP} ${VER} build ${NUM}"
VIProductVersion "${VER}.${NUM}"
VIAddVersionKey "ProductName" "${APP}"
VIAddVersionKey "FileDescription" "${APP} setup"
VIAddVersionKey "FileVersion" "${VER} build ${NUM}"
VIAddVersionKey "ProductVersion" "${VER} build ${NUM}"
VIAddVersionKey "CompanyName" "${APP}"
VIAddVersionKey "LegalCopyright" "${APP}"

!define MUI_ICON "${__FILEDIR__}\..\client\res\gamelayers.ico"
!define MUI_UNICON "${__FILEDIR__}\..\client\res\gamelayers.ico"
!define MUI_ABORTWARNING
!define MUI_WELCOMEPAGE_TITLE "Install ${APP}"
!define MUI_WELCOMEPAGE_TEXT "${APP} records your games automatically: League of Legends with kills, deaths and objectives marked, and any other full-screen game.$\r$\n$\r$\nThis is build ${NUM}. It installs for you only, without administrator rights. If ${APP} is running it is closed first (a recording in progress is saved).$\r$\n$\r$\nYour recordings and settings are kept."
!define MUI_FINISHPAGE_RUN "$INSTDIR\${EXE}"
!define MUI_FINISHPAGE_RUN_TEXT "Start ${APP}"

!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"

Function CloseRunning
  ; Ask a running copy to quit like the tray's Quit does; it finishes any recording first.
  IfFileExists "$INSTDIR\${EXE}" 0 +2
    ExecWait '"$INSTDIR\${EXE}" --quit'
  FindWindow $0 "GameLayersMain"
  IntCmp $0 0 done
    MessageBox MB_OKCANCEL|MB_ICONINFORMATION /SD IDCANCEL "${APP} is still running. Quit it from the tray icon (next to the clock), then press OK." IDOK +2
    Abort
  done:
FunctionEnd

Function un.CloseRunning
  IfFileExists "$INSTDIR\${EXE}" 0 +2
    ExecWait '"$INSTDIR\${EXE}" --quit'
FunctionEnd

Section "Install"
  Call CloseRunning
  SetOutPath "$INSTDIR"
  !include "${LIST}\files.nsh"
  WriteUninstaller "$INSTDIR\Uninstall ${APP}.exe"

  CreateShortcut "$SMPROGRAMS\${APP}.lnk" "$INSTDIR\${EXE}" "" "$INSTDIR\${EXE}" 0
  ; An existing "start with Windows" entry follows the app to where it is now.
  ReadRegStr $0 HKCU "${RUN_KEY}" "${APP}"
  StrCmp $0 "" +2
    WriteRegStr HKCU "${RUN_KEY}" "${APP}" '"$INSTDIR\${EXE}" --tray'

  WriteRegStr HKCU "${UNINST_KEY}" "DisplayName" "${APP}"
  WriteRegStr HKCU "${UNINST_KEY}" "DisplayVersion" "${VER} build ${NUM}"
  WriteRegStr HKCU "${UNINST_KEY}" "Publisher" "${APP}"
  WriteRegStr HKCU "${UNINST_KEY}" "DisplayIcon" "$INSTDIR\${EXE}"
  WriteRegStr HKCU "${UNINST_KEY}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKCU "${UNINST_KEY}" "UninstallString" '"$INSTDIR\Uninstall ${APP}.exe"'
  WriteRegStr HKCU "${UNINST_KEY}" "QuietUninstallString" '"$INSTDIR\Uninstall ${APP}.exe" /S'
  WriteRegDWORD HKCU "${UNINST_KEY}" "NoModify" 1
  WriteRegDWORD HKCU "${UNINST_KEY}" "NoRepair" 1
  ${GetSize} "$INSTDIR" "/S=0K" $0 $1 $2
  IntFmt $0 "0x%08X" $0
  WriteRegDWORD HKCU "${UNINST_KEY}" "EstimatedSize" "$0"
SectionEnd

Section "Uninstall"
  Call un.CloseRunning
  ; Only the files this installer put there, never the whole folder (it may be one you chose).
  !include "${LIST}\unfiles.nsh"
  Delete "$INSTDIR\Uninstall ${APP}.exe"
  RMDir "$INSTDIR\licenses"
  RMDir "$INSTDIR"
  Delete "$SMPROGRAMS\${APP}.lnk"
  DeleteRegValue HKCU "${RUN_KEY}" "${APP}"
  DeleteRegKey HKCU "${UNINST_KEY}"
  IfSilent done
  MessageBox MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON2 "Also remove your settings, logs and friend server sign-in?$\r$\n$\r$\nYour recordings are kept either way (Videos\GameLayers)." IDNO done
    RMDir /r "$LOCALAPPDATA\GameLayers"
  done:
SectionEnd
