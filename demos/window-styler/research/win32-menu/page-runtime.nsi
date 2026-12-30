; Compile with /DOUTPUT=<file> and /Dclassic, /Dmodern or /Darabic. No install actions.
Unicode true
RequestExecutionLevel user
Name "WindowChanger Page Probe"
OutFile "${OUTPUT}"
InstallDir "$TEMP\UnusedFrameProbe"
!include "WinMessages.nsh"
!include "LogicLib.nsh"

!ifdef arabic
  !define modern
!endif
!ifdef modern
  !define MUI_CUSTOMFUNCTION_ABORT OnCancel
  !include "MUI2.nsh"
  !ifdef arabic
    !define MUI_PAGE_CUSTOMFUNCTION_SHOW WelcomeShow
    !insertmacro MUI_PAGE_WELCOME
  !endif
  !define MUI_PAGE_CUSTOMFUNCTION_SHOW DirectoryShow
  !define MUI_PAGE_CUSTOMFUNCTION_LEAVE DirectoryLeave
  !insertmacro MUI_PAGE_DIRECTORY
  !define MUI_PAGE_CUSTOMFUNCTION_SHOW ComponentsShow
  !define MUI_PAGE_CUSTOMFUNCTION_LEAVE BlockInstall
  !insertmacro MUI_PAGE_COMPONENTS
  !insertmacro MUI_PAGE_INSTFILES
  !ifdef arabic
    !insertmacro MUI_LANGUAGE "Arabic"
  !else
    !insertmacro MUI_LANGUAGE "English"
  !endif
!else
  Page directory "" DirectoryShow DirectoryLeave
  Page components "" ComponentsShow BlockInstall
  Page instfiles
!endif

Section "Empty"
  Quit
SectionEnd

Var Stage
Function .onInit
  StrCpy $Stage 0
FunctionEnd

!macro Record event
  System::Call 'user32::GetMenu(p $HWNDPARENT) p.r0'
  System::Call 'user32::GetSystemMenu(p $HWNDPARENT, i 0) p.r1'
  System::Call 'user32::GetMenuState(p r1, i 0xF060, i 0) i.r2'
  System::Call 'user32::GetMenuState(p r0, i 0xEFA0, i 0) i.r3'
  GetDlgItem $4 $HWNDPARENT 1
  GetDlgItem $5 $HWNDPARENT 2
  GetDlgItem $6 $HWNDPARENT 3
  System::Call 'user32::GetWindowLongW(p $HWNDPARENT, i -20) i.r8'
  System::Call 'user32::GetMenuItemID(p r0, i 0) i.r9'
  FileOpen $7 "$TEMP\page.log" a
  FileSeek $7 0 END
  FileWrite $7 "${event} stage=$Stage row=$0 close=$2 red=$3 next=$4 cancel=$5 back=$6 ex=$8 first=$9$\r$\n"
  FileClose $7
!macroend

!ifdef arabic
Function WelcomeShow
  !insertmacro Record welcome
  System::Call 'user32::PostMessageW(p r4, i ${BM_CLICK}, p 0, p 0)'
FunctionEnd
!endif

Function DirectoryShow
  !insertmacro Record directory
  ${If} $Stage == 0
    StrCpy $Stage 1
    System::Call 'user32::PostMessageW(p r4, i ${BM_CLICK}, p 0, p 0)'
  ${ElseIf} $Stage == 2
    System::Call 'user32::EnableMenuItem(p r1, i 0xF060, i 0)'
    StrCpy $Stage 3
    System::Call 'user32::PostMessageW(p r5, i ${BM_CLICK}, p 0, p 0)'
  ${EndIf}
FunctionEnd

Function DirectoryLeave
  !insertmacro Record leave
FunctionEnd

Function ComponentsShow
  !insertmacro Record components
  ${If} $Stage == 1
    ; The new page can revoke close after navigation has returned.
    System::Call 'user32::EnableMenuItem(p r1, i 0xF060, i 1)'
    StrCpy $Stage 2
    System::Call 'user32::PostMessageW(p r6, i ${BM_CLICK}, p 0, p 0)'
  ${EndIf}
FunctionEnd

Function BlockInstall
  Abort
FunctionEnd

!ifdef modern
Function OnCancel
!else
Function .onUserAbort
!endif
  !insertmacro Record cancel
  ${If} $Stage == 3
    StrCpy $Stage 4
    Abort
  ${EndIf}
FunctionEnd
