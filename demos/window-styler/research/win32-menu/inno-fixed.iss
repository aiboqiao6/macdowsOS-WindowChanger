; ISCC /O<output> [/DLanguageDialog | /DStyledPrompt | /DMissingDisk | /DCustomPage] inno-fixed.iss
; StyledPrompt needs Inno 6.7. Keep the system title and use a VCL client style.
; Only MissingDisk has a temporary text resource. Run its EXE without the .bin.
; No files are installed. Stop on the directory page even if Next is pressed.
[Setup]
AppName=WindowChanger Frame Probe
AppVersion=1
DefaultDirName={tmp}\UnusedFrameProbe
PrivilegesRequired=lowest
UsePreviousAppDir=no
UsePreviousLanguage=no
DisableWelcomePage=yes
DisableDirPage=no
#ifdef StyledPrompt
WizardStyle=modern dark windows11
#else
WizardStyle=modern
#endif
WizardResizable=no
Uninstallable=no
CreateUninstallRegKey=no
#ifdef LanguageDialog
ShowLanguageDialog=yes
#else
ShowLanguageDialog=no
#endif

#ifdef LanguageDialog
OutputBaseFilename=LanguageProbe
#elif defined(StyledPrompt)
OutputBaseFilename=StyledProbe
#elif defined(MissingDisk)
DiskSpanning=yes
OutputBaseFilename=DiskProbe
#elif defined(CustomPage)
OutputBaseFilename=PageProbe
#else
OutputBaseFilename=FolderProbe
#endif

[Languages]
Name: "en"; MessagesFile: "compiler:Default.isl"
Name: "de"; MessagesFile: "compiler:Languages\German.isl"

[Code]
#ifdef CustomPage
var
  InputPage: TInputQueryWizardPage;
  Step: Integer;

function FrameMenu(Wnd: HWND): LongWord;
  external 'GetMenu@user32.dll stdcall';
function SystemMenu(Wnd: HWND; Reset: Boolean): LongWord;
  external 'GetSystemMenu@user32.dll stdcall';
function MenuFlags(Menu, Command, Flags: LongWord): LongWord;
  external 'GetMenuState@user32.dll stdcall';
function EnableCommand(Menu, Command, Flags: LongWord): Integer;
  external 'EnableMenuItem@user32.dll stdcall';

procedure InitializeWizard;
begin
  InputPage := CreateInputQueryPage(wpWelcome, 'Frame probe', 'Input', 'Check the custom page.');
  InputPage.Add('Value', False);
  InputPage.Values[0] := 'unchanged';
end;

procedure CurPageChanged(CurPageID: Integer);
begin
  if (CurPageID = InputPage.ID) and (Step = 0) then
    PostMessage(WizardForm.NextButton.Handle, $00F5, 0, 0);
end;

function NextButtonClick(CurPageID: Integer): Boolean;
var
  Sys, Row: LongWord;
begin
  Result := CurPageID = wpWelcome;
  if CurPageID <> InputPage.ID then Exit;
  Sys := SystemMenu(WizardForm.Handle, False);
  Row := FrameMenu(WizardForm.Handle);
  Log(Format('Frame step=%d row=%d close=%d lamp=%d input=%s', [Step, Row,
    MenuFlags(Sys, $F060, 0), MenuFlags(Row, $EFA0, 0), InputPage.Values[0]]));
  if Step >= 2 then Exit;
  Step := Step + 1;
  WizardForm.CancelButton.Enabled := Step <> 1;
  EnableCommand(Sys, $F060, Ord(Step = 1));
  PostMessage(WizardForm.NextButton.Handle, $00F5, 0, 0);
end;
#else
function NextButtonClick(CurPageID: Integer): Boolean;
begin
  Result := CurPageID < wpSelectDir;
end;

#ifdef MissingDisk
[Files]
Source: "inno-fixed.iss"; DestName: "probe.txt"; Flags: dontcopy

[Code]
procedure InitializeWizard;
begin
  ExtractTemporaryFile('probe.txt');
end;
#elif !defined(LanguageDialog) && !defined(StyledPrompt)
procedure CurPageChanged(CurPageID: Integer);
begin
  if CurPageID = wpSelectDir then
    PostMessage(WizardForm.DirBrowseButton.Handle, $00F5, 0, 0);  { BM_CLICK }
end;
#endif
#endif
