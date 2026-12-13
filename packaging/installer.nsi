; Flight Deck Windows installer (NSIS 3). Built by packaging/build_windows.sh:
;   makensis -DVERSION=1.0.0 -DSRCDIR=../dist/FlightDeck -DOUTFILE=../dist/FlightDeck-1.0.0-Setup.exe packaging/installer.nsi
; With -DFOUNDRY it is the installer of the Foundry engine build instead (FlightDeck-Foundry.exe and its models),
; installed as a separate program ("Flight Deck Foundry") next to the Godot build.
;
; It installs for the current user (no administrator prompt), so the game can update itself: the in-game updater
; runs the new installer as  Setup.exe /S /UPDATE /PID=<game's process id> /DIR=<game folder>  and quits. With
; /UPDATE the installer waits for that process to end, installs into /DIR, keeps only the shortcuts the player
; already has, and starts the game again. (/DIR rather than NSIS's /D=, because Godot quotes arguments that hold
; "=" or spaces and NSIS ignores a quoted /D=; the quotes are stripped here before the options are read.)
Unicode true
Target amd64-unicode           ; a 64-bit installer: no 32-bit runtime needed (Proton, Wine)
!include "MUI2.nsh"
!include "x64.nsh"
!include "FileFunc.nsh"
!include "LogicLib.nsh"
!include "WordFunc.nsh"

!ifndef VERSION
  !define VERSION "1.0.0"
!endif
!ifndef SRCDIR
  !define SRCDIR "..\dist\FlightDeck"
!endif
!ifndef OUTFILE
  !define OUTFILE "..\dist\FlightDeck-${VERSION}-Setup.exe"
!endif
!ifdef FOUNDRY
  !define APPNAME "Flight Deck Foundry"
  !define APPKEY "FlightDeckFoundry"
  !define EXE "FlightDeck-Foundry.exe"
!else
  !define APPNAME "Flight Deck"
  !define APPKEY "FlightDeck"
  !define EXE "FlightDeck.exe"
!endif
!define UNINSTKEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\${APPKEY}"

Name "${APPNAME}"
OutFile "${OUTFILE}"
InstallDir "$LOCALAPPDATA\Programs\${APPNAME}"
InstallDirRegKey HKCU "Software\${APPKEY}" "InstallDir"
RequestExecutionLevel user
SetCompressor /SOLID lzma
BrandingText "${APPNAME} ${VERSION}"
VIProductVersion "${VERSION}.0"
VIAddVersionKey "ProductName" "${APPNAME}"
VIAddVersionKey "FileDescription" "${APPNAME} installer"
VIAddVersionKey "FileVersion" "${VERSION}"
VIAddVersionKey "ProductVersion" "${VERSION}"
VIAddVersionKey "LegalCopyright" ""

!define MUI_ICON "flightdeck.ico"
!define MUI_UNICON "flightdeck.ico"
!define MUI_ABORTWARNING
!define MUI_WELCOMEPAGE_TITLE "${APPNAME} ${VERSION}"
!ifdef FOUNDRY
  !define MUI_WELCOMEPAGE_TEXT "WW2 Pacific carrier flight sim: the F4U Corsair and SBD Dauntless off a US carrier, the A6M Zero and B5N Kate off a Japanese one.$\r$\n$\r$\nThis is the Foundry engine build, a preview of the game's next engine (Vulkan 1.3). It installs as its own program, next to Flight Deck."
!else
  !define MUI_WELCOMEPAGE_TEXT "WW2 Pacific carrier flight sim: the F4U Corsair and SBD Dauntless off a US carrier, the A6M Zero and B5N Kate off a Japanese one.$\r$\n$\r$\nThis will install Flight Deck on your computer."
!endif
!define MUI_FINISHPAGE_RUN "$INSTDIR\${EXE}"
!define MUI_FINISHPAGE_RUN_TEXT "Fly now"
!define MUI_FINISHPAGE_SHOWREADME "$INSTDIR\PLAYING.txt"
!define MUI_FINISHPAGE_SHOWREADME_TEXT "Show controls and tips"
!define MUI_FINISHPAGE_SHOWREADME_NOTCHECKED

!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_COMPONENTS
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"

Var Updating   ; 1 when the game started this installer to update itself

Section "${APPNAME} (required)" SecGame
  SectionIn RO
  SetOutPath "$INSTDIR"
!ifndef FOUNDRY
  File "${SRCDIR}\FlightDeck.png"
!endif
  ; the game's files: retried for a while if Windows still holds them (an update right after the game quit)
  StrCpy $R5 0
  SetOverwrite try
  ${Do}
    ClearErrors
    File "${SRCDIR}\${EXE}"
!ifndef FOUNDRY
    File "${SRCDIR}\*.dll"
!endif
    ${IfNot} ${Errors}
      ${Break}
    ${EndIf}
    IntOp $R5 $R5 + 1
    ${If} $R5 >= 30
      MessageBox MB_ICONSTOP "${APPNAME} is still running, so it could not be updated. Close it and run the installer again." /SD IDOK
      SetErrorLevel 2
      Quit
    ${EndIf}
    Sleep 1000
  ${Loop}
  SetOverwrite on
!ifdef FOUNDRY
  RMDir /r "$INSTDIR\assets"            ; the models of the version being replaced
  SetOutPath "$INSTDIR\assets\models"
  File "${SRCDIR}\assets\models\*.glb"
  SetOutPath "$INSTDIR"
!endif
  File "${SRCDIR}\PLAYING.txt"
  File "/oname=FlightDeck.ico" "flightdeck.ico"
  WriteUninstaller "$INSTDIR\Uninstall.exe"
  WriteRegStr HKCU "Software\${APPKEY}" "InstallDir" "$INSTDIR"
  WriteRegStr HKCU "${UNINSTKEY}" "DisplayName" "${APPNAME}"
  WriteRegStr HKCU "${UNINSTKEY}" "DisplayVersion" "${VERSION}"
  WriteRegStr HKCU "${UNINSTKEY}" "Publisher" "${APPNAME}"
  WriteRegStr HKCU "${UNINSTKEY}" "DisplayIcon" "$INSTDIR\FlightDeck.ico"
  WriteRegStr HKCU "${UNINSTKEY}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKCU "${UNINSTKEY}" "UninstallString" '"$INSTDIR\Uninstall.exe"'
  WriteRegStr HKCU "${UNINSTKEY}" "QuietUninstallString" '"$INSTDIR\Uninstall.exe" /S'
  WriteRegDWORD HKCU "${UNINSTKEY}" "NoModify" 1
  WriteRegDWORD HKCU "${UNINSTKEY}" "NoRepair" 1
SectionEnd

Section "Start menu shortcuts" SecStart
  SetShellVarContext current
  CreateDirectory "$SMPROGRAMS\${APPNAME}"
  CreateShortcut "$SMPROGRAMS\${APPNAME}\${APPNAME}.lnk" "$INSTDIR\${EXE}" "" "$INSTDIR\FlightDeck.ico"
!ifndef FOUNDRY
  CreateShortcut "$SMPROGRAMS\${APPNAME}\${APPNAME} (Vulkan).lnk" "$INSTDIR\${EXE}" "--rendering-driver vulkan" "$INSTDIR\FlightDeck.ico"
!endif
  CreateShortcut "$SMPROGRAMS\${APPNAME}\Controls and tips.lnk" "$INSTDIR\PLAYING.txt"
  CreateShortcut "$SMPROGRAMS\${APPNAME}\Uninstall ${APPNAME}.lnk" "$INSTDIR\Uninstall.exe"
SectionEnd

Section "Desktop shortcut" SecDesk
  SetShellVarContext current
  CreateShortcut "$DESKTOP\${APPNAME}.lnk" "$INSTDIR\${EXE}" "" "$INSTDIR\FlightDeck.ico"
SectionEnd

!insertmacro MUI_FUNCTION_DESCRIPTION_BEGIN
  !insertmacro MUI_DESCRIPTION_TEXT ${SecGame} "The game."
!ifdef FOUNDRY
  !insertmacro MUI_DESCRIPTION_TEXT ${SecStart} "Start menu entries."
!else
  !insertmacro MUI_DESCRIPTION_TEXT ${SecStart} "Start menu entries, including one that starts the game with Vulkan instead of Direct3D 12."
!endif
  !insertmacro MUI_DESCRIPTION_TEXT ${SecDesk} "A desktop shortcut."
!insertmacro MUI_FUNCTION_DESCRIPTION_END

Function .onInit
  ${IfNot} ${RunningX64}
    MessageBox MB_ICONSTOP "${APPNAME} needs 64-bit Windows."
    Abort
  ${EndIf}
  SetRegView 64
  StrCpy $Updating 0
  ${GetParameters} $R0
  ${WordReplace} $R0 '"' "" "+" $R0
  ClearErrors
  ${GetOptions} $R0 "/UPDATE" $R1
  ${IfNot} ${Errors}
    StrCpy $Updating 1
    ClearErrors
    ${GetOptions} $R0 "/DIR=" $R1
    ${IfNot} ${Errors}
    ${AndIf} $R1 != ""
      StrCpy $INSTDIR $R1
    ${EndIf}
    ; keep the player's choice of shortcuts: only refresh the ones that are there
    SetShellVarContext current
    ${IfNot} ${FileExists} "$DESKTOP\${APPNAME}.lnk"
      SectionSetFlags ${SecDesk} 0
    ${EndIf}
    ${IfNot} ${FileExists} "$SMPROGRAMS\${APPNAME}\${APPNAME}.lnk"
      SectionSetFlags ${SecStart} 0
    ${EndIf}
    ; the game quits right after starting us: wait (up to 60 s) for its process to end
    ClearErrors
    ${GetOptions} $R0 "/PID=" $R1
    ${IfNot} ${Errors}
      System::Call 'kernel32::OpenProcess(i 0x00100000, i 0, i $R1) p .r2'
      ${If} $2 P<> 0
        System::Call 'kernel32::WaitForSingleObject(p r2, i 60000) i .r3'
        System::Call 'kernel32::CloseHandle(p r2)'
      ${EndIf}
    ${EndIf}
  ${EndIf}
FunctionEnd

Function .onInstSuccess
  ${If} $Updating == 1
    Exec '"$INSTDIR\${EXE}"'
  ${EndIf}
FunctionEnd

Function un.onInit
  SetRegView 64
FunctionEnd

Section "Uninstall"
  SetShellVarContext current
  Delete "$DESKTOP\${APPNAME}.lnk"
  RMDir /r "$SMPROGRAMS\${APPNAME}"
  Delete "$INSTDIR\${EXE}"
!ifdef FOUNDRY
  RMDir /r "$INSTDIR\assets"
!else
  Delete "$INSTDIR\*.dll"
!endif
  Delete "$INSTDIR\PLAYING.txt"
  Delete "$INSTDIR\FlightDeck.ico"
  Delete "$INSTDIR\FlightDeck.png"
  Delete "$INSTDIR\Uninstall.exe"
  RMDir "$INSTDIR"
  DeleteRegKey HKCU "${UNINSTKEY}"
  DeleteRegKey HKCU "Software\${APPKEY}"
SectionEnd
