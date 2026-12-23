; Lobby Tapes per-user installer: no admin rights, installs to
; %LOCALAPPDATA%\Programs\Lobby Tapes, Start menu shortcut, uninstall entry.
; Built by tools/package.sh with:
;   makensis -DLIST=<file lists dir> -DVER=0.1.0 -DNUM=57 -DOUT=<setup.exe> installer/lobbytapes.nsi
; Recordings and settings are never touched on update; uninstall keeps recordings.

Unicode true
SetCompressor /SOLID lzma
RequestExecutionLevel user
ManifestDPIAware true

!include "MUI2.nsh"
!include "FileFunc.nsh"

!define APP "Lobby Tapes"
!define EXE "LobbyTapes.exe"
!define UNINST_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\LobbyTapes"
; What the app was called up to build 104. That version is replaced, not left next to this one.
!define OLD_APP "Game Layers"
!define OLD_EXE "GameLayers.exe"
!define OLD_UNINST_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\GameLayers"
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

!define MUI_ICON "${__FILEDIR__}\..\client\res\lobbytapes.ico"
!define MUI_UNICON "${__FILEDIR__}\..\client\res\lobbytapes.ico"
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

; Closes a running copy like the tray's Quit does; it finishes any recording first. Windows doesn't let anyone
; write to a program that's still running, so this also sees a copy that closed its window but got stuck after that.
; Two minutes is far more than saving a match takes. After that a silent setup ends it: a match that was
; still being saved is finished by the next start.
!macro CloseCopy DIR FILE NAME
  !define ID ${__LINE__}
  IfFileExists "${DIR}\${FILE}" 0 closed_${ID}
  ask_${ID}:
    ExecWait '"${DIR}\${FILE}" --quit' $5
    StrCpy $4 120  ; half seconds
  look_${ID}:
    ClearErrors
    FileOpen $5 "${DIR}\${FILE}" a
    IfErrors 0 free_${ID}
    Sleep 500
    IntOp $4 $4 - 1
    IntCmp $4 0 stuck_${ID} stuck_${ID} look_${ID}
  stuck_${ID}:
    MessageBox MB_OKCANCEL|MB_ICONINFORMATION "${NAME} is still closing. It may be saving a match: give it a moment, then press OK." /SD IDCANCEL IDOK ask_${ID}
    IfSilent +2
      Abort
    nsExec::Exec '"$SYSDIR\taskkill.exe" /F /IM "${FILE}"'
    Pop $5
    Sleep 2000
    ClearErrors
    FileOpen $5 "${DIR}\${FILE}" a
    IfErrors 0 free_${ID}
    Abort
  free_${ID}:
    FileClose $5
  closed_${ID}:
  !undef ID
!macroend

Function CloseRunning
  !insertmacro CloseCopy "$INSTDIR" "${EXE}" "${APP}"
  ; A copy that runs from another folder.
  FindWindow $0 "LobbyTapesMain"
  IntCmp $0 0 done
    MessageBox MB_OKCANCEL|MB_ICONINFORMATION "${APP} is still running. Quit it from the tray icon (next to the clock), then press OK." /SD IDCANCEL IDOK +2
    Abort
  done:
FunctionEnd

Function un.CloseRunning
  IfFileExists "$INSTDIR\${EXE}" 0 +2
    ExecWait '"$INSTDIR\${EXE}" --quit'
FunctionEnd

Function ReplaceOldName
  ReadRegStr $1 HKCU "${OLD_UNINST_KEY}" "InstallLocation"
  StrCmp $1 "" done
  ReadRegStr $2 HKCU "${RUN_KEY}" "${OLD_APP}"
  ; Its own uninstaller closes it (a recording in progress is saved) and takes away only its own files.
  ; Silent, it leaves settings and recordings; the app takes those over when it starts.
  IfFileExists "$1\Uninstall ${OLD_APP}.exe" 0 done
    ; Build 104 could get stuck while closing, and its uninstaller doesn't notice.
    !insertmacro CloseCopy "$1" "${OLD_EXE}" "${OLD_APP}"
    ExecWait '"$1\Uninstall ${OLD_APP}.exe" /S _?=$1' $3
    IntCmp $3 0 0 done done
    Delete "$1\Uninstall ${OLD_APP}.exe"
    RMDir "$1"
  StrCmp $2 "" done
    WriteRegStr HKCU "${RUN_KEY}" "${APP}" '"$INSTDIR\${EXE}" --tray'
  done:
FunctionEnd

Section "Install"
  Call CloseRunning
  Call ReplaceOldName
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
  ; Downloaded updates and the app's own videos are part of the program, not yours.
  RMDir /r "$LOCALAPPDATA\LobbyTapes\updates"
  RMDir /r "$LOCALAPPDATA\LobbyTapes\media"
  IfSilent done
  MessageBox MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON2 "Also remove your settings, logs and Crew Clips sign-in?$\r$\n$\r$\nYour recordings are kept either way (Videos\LobbyTapes)." IDNO done
    RMDir /r "$LOCALAPPDATA\LobbyTapes"
  done:
SectionEnd
