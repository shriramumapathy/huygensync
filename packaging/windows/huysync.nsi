; UNTESTED: written on Linux, never built or run locally. Built by the windows-latest CI job with makensis.
;
; HuygenSync's Windows installer (NSIS, zlib licence). Per user, no administrator: the programs go to
; %LOCALAPPDATA%\Programs\HuygenSync; the app starts the engine itself (huysyncd, no window), so nothing is
; installed as a service. A Start menu entry opens the app; a login entry starts it
; in the notification area. The WebView2 runtime is part of Windows 11 and of current Windows 10: if it
; is missing, the installer says where to get it.
;
;   makensis /DSTAGE=<folder cmake --install put bin\ in> /DVERSION=0.1.0 huysync.nsi

Unicode true
!include "MUI2.nsh"

!ifndef STAGE
  !error "STAGE must name the folder 'cmake --install' wrote (it has bin\huysync-app.exe)"
!endif
!ifndef VERSION
  !define VERSION "0.0.0"
!endif

Name "HuygenSync"
OutFile "HuygenSync-${VERSION}-setup.exe"
InstallDir "$LOCALAPPDATA\Programs\HuygenSync"
InstallDirRegKey HKCU "Software\HuygenSync" "InstallDir"
RequestExecutionLevel user
SetCompressor /SOLID lzma

!define MUI_ICON "${STAGE}\bin\huysync.ico"
!define MUI_UNICON "${STAGE}\bin\huysync.ico"
!define MUI_FINISHPAGE_RUN "$INSTDIR\huysync-app.exe"
!define MUI_FINISHPAGE_RUN_TEXT "Open HuygenSync"
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"

!define UNINSTALL_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\HuygenSync"

Function .onInit
  ; WebView2: the runtime registers its version under this key (per machine or per user).
  ReadRegStr $0 HKLM "SOFTWARE\WOW6432Node\Microsoft\EdgeUpdate\Clients\{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}" "pv"
  StrCmp $0 "" 0 done
  ReadRegStr $0 HKCU "Software\Microsoft\EdgeUpdate\Clients\{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}" "pv"
  StrCmp $0 "" 0 done
  MessageBox MB_OKCANCEL|MB_ICONINFORMATION \
    "HuygenSync shows its window with Microsoft's WebView2 runtime, which this computer does not have yet.$\n$\nInstall it from https://developer.microsoft.com/microsoft-edge/webview2/ (the Evergreen bootstrapper), then open HuygenSync. Continue installing?" \
    IDOK done
  Abort
done:
FunctionEnd

Section "HuygenSync"
  ; A running copy keeps its files open: ask it to quit (the engine it started gives the outputs back).
  nsExec::Exec '"$INSTDIR\huysyncctl.exe" shutdown'
  Sleep 1500
  SetOutPath "$INSTDIR"
  File "${STAGE}\bin\huysync-app.exe"
  File "${STAGE}\bin\huysyncd.exe"
  File /nonfatal "${STAGE}\bin\huysyncctl.exe"
  File /nonfatal "${STAGE}\bin\*.dll"  ; FFmpeg's LGPL DLLs (Watch), beside the program
  File /nonfatal "${STAGE}\bin\FFmpeg-LICENSE.txt"
  File "${STAGE}\bin\huysync.ico"
  SetOutPath "$INSTDIR\webui"
  File /r "${STAGE}\bin\webui\*.*"
  SetOutPath "$INSTDIR"

  WriteRegStr HKCU "Software\HuygenSync" "InstallDir" "$INSTDIR"
  ; Starts with Windows, in the notification area.
  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Run" "HuygenSync" '"$INSTDIR\huysync-app.exe" --hidden'
  CreateShortCut "$SMPROGRAMS\HuygenSync.lnk" "$INSTDIR\huysync-app.exe" "" "$INSTDIR\huysync.ico"

  WriteUninstaller "$INSTDIR\uninstall.exe"
  WriteRegStr HKCU "${UNINSTALL_KEY}" "DisplayName" "HuygenSync"
  WriteRegStr HKCU "${UNINSTALL_KEY}" "DisplayVersion" "${VERSION}"
  WriteRegStr HKCU "${UNINSTALL_KEY}" "Publisher" "HuygenSync"
  WriteRegStr HKCU "${UNINSTALL_KEY}" "DisplayIcon" "$INSTDIR\huysync.ico"
  WriteRegStr HKCU "${UNINSTALL_KEY}" "UninstallString" '"$INSTDIR\uninstall.exe"'
  WriteRegDWORD HKCU "${UNINSTALL_KEY}" "NoModify" 1
  WriteRegDWORD HKCU "${UNINSTALL_KEY}" "NoRepair" 1
SectionEnd

Section "Uninstall"
  nsExec::Exec '"$INSTDIR\huysyncctl.exe" shutdown'
  Sleep 1500
  DeleteRegValue HKCU "Software\Microsoft\Windows\CurrentVersion\Run" "HuygenSync"
  Delete "$SMPROGRAMS\HuygenSync.lnk"
  RMDir /r "$INSTDIR\webui"
  Delete "$INSTDIR\*.exe"
  Delete "$INSTDIR\*.dll"
  Delete "$INSTDIR\huysync.ico"
  RMDir "$INSTDIR"
  DeleteRegKey HKCU "${UNINSTALL_KEY}"
  DeleteRegKey HKCU "Software\HuygenSync"
  ; The settings in %LOCALAPPDATA%\HuygenSync stay: reinstalling keeps the speakers and their delays.
SectionEnd
