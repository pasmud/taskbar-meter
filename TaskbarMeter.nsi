Unicode true
RequestExecutionLevel user
SetCompressor /SOLID zlib
ManifestDPIAware true

!include "MUI2.nsh"
!include "x64.nsh"

!define VERSION "1.0.2"
!ifdef SMOKE_TEST
    !define APP "Taskbar Meter Packaging Test"
    !define ID "TaskbarMeterPackagingTest"
!else
    !define APP "Taskbar Meter"
    !define ID "TaskbarMeter"
!endif
!define ARP "Software\Microsoft\Windows\CurrentVersion\Uninstall\${ID}"
!define RUN "Software\Microsoft\Windows\CurrentVersion\Run"
!define HOMEPAGE "https://github.com/pasmud/taskbar-meter"

Name "${APP}"
OutFile "build\${ID}Setup.exe"
InstallDir "$LOCALAPPDATA\Programs\${ID}"
BrandingText "${APP}  ${VERSION}"
VIProductVersion "${VERSION}.0"
VIAddVersionKey "ProductName" "${APP}"
VIAddVersionKey "FileDescription" "Offline setup for ${APP} (Windows x64)"
VIAddVersionKey "FileVersion" "${VERSION}"
VIAddVersionKey "ProductVersion" "${VERSION}"
VIAddVersionKey "LegalCopyright" "${HOMEPAGE}"

!define MUI_WELCOMEPAGE_TITLE "Install ${APP}"
!define MUI_WELCOMEPAGE_TEXT "See live CPU, memory, GPU, disk and network usage on your taskbar.$\r$\n$\r$\nSetup adds the app to your Start menu for this Windows account. Everything you need is included.$\r$\n$\r$\nIf the meter is open, right-click it and choose Exit before continuing."
!define MUI_WELCOMEPAGE_BUTTON "Install"
!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_INSTFILES
!define MUI_FINISHPAGE_RUN "$INSTDIR\TaskbarMeter.exe"
!define MUI_FINISHPAGE_RUN_TEXT "Open ${APP}"
!define MUI_FINISHPAGE_TEXT "Drag the strip along your taskbar to move it. Hover to see the last minute of activity.$\r$\n$\r$\nTo launch automatically, right-click the strip and choose Start at sign-in."
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"

Function .onInit
    ${IfNot} ${RunningX64}
        MessageBox MB_OK|MB_ICONSTOP "Taskbar Meter requires 64-bit Windows." /SD IDOK
        SetErrorLevel 1
        Abort
    ${EndIf}
    SetShellVarContext current
    SetRegView 64
    StrCpy $INSTDIR "$LOCALAPPDATA\Programs\${ID}"
FunctionEnd

Function un.onInit
    SetShellVarContext current
    SetRegView 64
FunctionEnd

Section "Install"
    SetOutPath "$INSTDIR"
    SetOverwrite on
    ClearErrors
    File "build\TaskbarMeter.exe"
    IfErrors failure
    WriteUninstaller "$INSTDIR\Uninstall.exe"
    IfErrors failure
    CreateShortcut "$SMPROGRAMS\${APP}.lnk" "$INSTDIR\TaskbarMeter.exe"
    IfErrors failure
    WriteRegStr HKCU "${ARP}" "DisplayName" "${APP}"
    WriteRegStr HKCU "${ARP}" "DisplayVersion" "${VERSION}"
    WriteRegStr HKCU "${ARP}" "DisplayIcon" "$INSTDIR\TaskbarMeter.exe"
    WriteRegStr HKCU "${ARP}" "InstallLocation" "$INSTDIR"
    WriteRegStr HKCU "${ARP}" "URLInfoAbout" "${HOMEPAGE}"
    WriteRegStr HKCU "${ARP}" "UninstallString" '"$INSTDIR\Uninstall.exe"'
    WriteRegStr HKCU "${ARP}" "QuietUninstallString" '"$INSTDIR\Uninstall.exe" /S'
    WriteRegDWORD HKCU "${ARP}" "NoModify" 1
    WriteRegDWORD HKCU "${ARP}" "NoRepair" 1
    IfErrors failure
    Goto done
    failure:
        SetErrorLevel 1
        Abort "Setup could not finish. Close Taskbar Meter and try again."
    done:
SectionEnd

Section "Uninstall"
    retry:
    ClearErrors
    Delete "$INSTDIR\TaskbarMeter.exe"
    IfErrors 0 removed
    MessageBox MB_RETRYCANCEL|MB_ICONEXCLAMATION "Right-click Taskbar Meter, choose Exit, then select Retry." /SD IDCANCEL IDRETRY retry
    SetErrorLevel 1
    Abort "Taskbar Meter is still in use."
    removed:
    ReadRegStr $0 HKCU "${RUN}" "${APP}"
    StrCmp $0 '"$INSTDIR\TaskbarMeter.exe"' 0 keepOtherStartup
    DeleteRegValue HKCU "${RUN}" "${APP}"
    keepOtherStartup:
    Delete "$SMPROGRAMS\${APP}.lnk"
    DeleteRegKey HKCU "${ARP}"
    DeleteRegValue HKCU "Software\${ID}" "Position"
    DeleteRegKey /ifempty HKCU "Software\${ID}"
    Delete "$INSTDIR\Uninstall.exe"
    RMDir "$INSTDIR"
SectionEnd
