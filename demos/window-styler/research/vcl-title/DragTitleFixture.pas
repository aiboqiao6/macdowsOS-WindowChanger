program DragTitleFixture;
{$mode delphi}{$H+}{$codepage utf8}
{$apptype console}
uses
  Interfaces, Windows, Forms, Controls, StdCtrls, ExtCtrls, Buttons, Graphics, Classes, SysUtils,
  LMessages, WindowChangerDragTitle;

type
  TSkinCommand = class(TGraphicControl)
  private
    FGroup: Integer;
  public
    Clicks: Integer;
    procedure Click; override;
  published
    property OnClick;
    property GroupIndex: Integer read FGroup write FGroup;
  end;

  TSkinEvents = class
    Close, Minimize, Maximize: TSkinCommand;
    Closed, Minimized: Integer;
    procedure CloseClick(Sender: TObject);
    procedure MinClick(Sender: TObject);
    procedure MaxClick(Sender: TObject);
  end;

  TTrackedCommand = class(TSpeedButton)
  public
    Watched: Boolean;
    Reshown, Reenabled: Integer;
    procedure WndProc(var Message: TLMessage); override;
  end;

  TObservedBar = class(TPanel)
  public
    SourceClose, SourceMin: TSpeedButton;
    Recorded, Valid: Boolean;
    procedure Paint; override;
  end;

  TSkinBar = class(TPanel)
  private
    FTarget: TWinControl;
  published
    property DraggedControl: TWinControl read FTarget write FTarget;
  end;

  TMovingBar = class(TSkinBar)
  protected
    procedure MouseDown(Button: TMouseButton; Shift: TShiftState; X, Y: Integer); override;
  end;

  TCommands = class
    Close, Minimize, Help: TSpeedButton;
    Closed, Minimized, Helped: Integer;
    procedure Original(Sender: TObject);
  end;

procedure TTrackedCommand.WndProc(var Message: TLMessage);
begin
  inherited;
  if not Watched then Exit;
  if (Message.Msg = CM_VISIBLECHANGED) and Visible then Inc(Reshown);
  if (Message.Msg = CM_ENABLEDCHANGED) and Enabled then Inc(Reenabled);
end;

procedure TCommands.Original(Sender: TObject);
begin
  if Sender = Close then Inc(Closed)
  else if Sender = Minimize then Inc(Minimized)
  else if Sender = Help then Inc(Helped)
  else raise Exception.Create('wrong command sender');
end;

procedure Check(Valid: Boolean; const Detail: string);
begin
  if not Valid then raise Exception.Create('FAIL ' + Detail);
  WriteLn('PASS ', Detail);
  Flush(Output);
end;

function InsetWidth: Integer;
begin
  Result := MulDiv(8, Screen.PixelsPerInch, 96);
end;

function SlotWidth: Integer;
begin
  Result := MulDiv(20, Screen.PixelsPerInch, 96);
end;

function Button(Owner: TComponent; Parent: TWinControl; Commands: TCommands): TSpeedButton;
begin
  Result := TSpeedButton.Create(Owner);
  Result.Align := alRight;
  Result.OnClick := Commands.Original;
  Result.Parent := Parent;
end;

function Group(Bar: TWinControl): TPanel;
var I: Integer;
begin
  Result := nil;
  for I := 0 to Bar.ControlCount - 1 do
    if Bar.Controls[I] is TPanel then begin
      if Result <> nil then raise Exception.Create('duplicate group');
      Result := TPanel(Bar.Controls[I]);
    end;
end;

function Key(Panel: TPanel; Color: TColor): TSpeedButton;
var I: Integer;
begin
  Result := nil;
  if Panel = nil then Exit;
  for I := 0 to Panel.ControlCount - 1 do
    if (Panel.Controls[I] is TSpeedButton) and
       (TSpeedButton(Panel.Controls[I]).Font.Color = Color) then
      Result := TSpeedButton(Panel.Controls[I]);
end;

procedure TObservedBar.Paint;
var Pair: TPanel;
begin
  if not Recorded and Showing then begin
    Recorded := True;
    Pair := Group(Self);
    Valid := (Pair <> nil) and (Pair.Left = 0) and Pair.Visible and
      (Key(Pair, $00575FFF).Left = InsetWidth) and
      (Key(Pair, $002EBDFF).Left = InsetWidth + Key(Pair, $00575FFF).Width) and
      (Pair.ControlCount = 2) and not SourceClose.Enabled and not SourceClose.Visible and
      not SourceMin.Enabled and not SourceMin.Visible;
  end;
  inherited;
end;

procedure CheckColors(Panel: TPanel);
var
  Image: TBitmap;
  X, Y, Reds, Yellows: Integer;
  Color: TColor;
begin
  Reds := 0;
  Yellows := 0;
  Image := TBitmap.Create;
  try
    Image.SetSize(Panel.Width, Panel.Height);
    Panel.PaintTo(Image.Canvas, 0, 0);
    for Y := 0 to Image.Height - 1 do
      for X := 0 to Image.Width - 1 do begin
        Color := ColorToRGB(Image.Canvas.Pixels[X,Y]);
        if Color = $00575FFF then Inc(Reds);
        if Color = $002EBDFF then Inc(Yellows);
      end;
    WriteLn('offscreen pixels red=', Reds, ' yellow=', Yellows);
    Check((Reds > 0) and (Yellows > 0), 'native button rendering includes both light colors');
  finally
    Image.Free;
  end;
end;

// Model the skin's own drag callback. No mouse movement or global input.
procedure TMovingBar.MouseDown(Button: TMouseButton; Shift: TShiftState; X, Y: Integer);
var P: TPoint;
begin
  inherited;
  if (Button <> mbLeft) or (DraggedControl = nil) then Exit;
  P := ClientToScreen(Point(X,Y));
  MouseCapture := False;
  SendMessage(DraggedControl.Handle, WM_NCLBUTTONDOWN, HTCAPTION, MakeLParam(P.X,P.Y));
end;

type
  TTrace = function(Wnd: HWND; Msg: UINT; W: WPARAM; L: LPARAM; Id, Data: NativeUInt): LRESULT; stdcall;
function TraceWindow(Wnd: HWND; Callback: TTrace; Id, Data: NativeUInt): BOOL;
  stdcall; external 'comctl32.dll' name 'SetWindowSubclass';
function TraceNext(Wnd: HWND; Msg: UINT; W: WPARAM; L: LPARAM): LRESULT;
  stdcall; external 'comctl32.dll' name 'DefSubclassProc';
var Moves, Entered, Returned: Integer;
function TraceMove(Wnd: HWND; Msg: UINT; W: WPARAM; L: LPARAM; Id, Data: NativeUInt): LRESULT; stdcall;
begin
  case Msg of
    WM_SYSCOMMAND: if (W and $fff0) = SC_MOVE then Inc(Moves);
    WM_ENTERSIZEMOVE: begin
      Inc(Entered);
      PostMessage(Wnd,WM_LBUTTONUP,0,0);
    end;
    WM_EXITSIZEMOVE: Inc(Returned);
  end;
  Result := TraceNext(Wnd,Msg,W,L);
end;

procedure DragTarget;
var Host, Child: TForm;
    Bar: TMovingBar;
    Cmd: TCommands;
    Title: TDragTitle;
    Saved, Held: TKeyboardState;
    Pt: LPARAM;
    Pair: TPanel;
begin
  Host := TForm.CreateNew(nil);
  Cmd := TCommands.Create;
  try
    Host.Show;
    Child := TForm.CreateNew(Host);
    Child.PopupParent := Host;
    Child.BorderStyle := bsNone;
    Child.Width := 480;
    Bar := TMovingBar.Create(Child);
    Bar.Align := alTop;
    Bar.BevelOuter := bvNone;
    Bar.Parent := Child;
    Bar.DraggedControl := Child;
    Cmd.Close := Button(Child, Bar, Cmd);
    Cmd.Help := Button(Child, Bar, Cmd);
    Title := TDragTitle.Create(Child);
    Check(Title.Attach(Bar,Cmd.Close), 'aligned drag title before show');
    Child.Show;
    Application.ProcessMessages;
    Pair := Group(Bar);
    Check(TraceWindow(Child.Handle,@TraceMove,1,0), 'trace child system move');
    Windows.SetActiveWindow(Child.Handle);
    Pt := MakeLParam(Bar.ClientWidth div 2,Bar.ClientHeight div 2);
    Check(GetKeyboardState(Saved), 'save isolated input');
    Held := Saved;
    Held[VK_LBUTTON] := Held[VK_LBUTTON] or $80;
    try
      Check(SetKeyboardState(Held), 'hold private left button');
      SendMessage(Bar.Handle,WM_LBUTTONDOWN,MK_LBUTTON,Pt);
    finally
      SetKeyboardState(Saved);
    end;
    SendMessage(Bar.Handle,WM_LBUTTONUP,0,Pt);
    WriteLn('system moves=', Moves, ' entered=',Entered,' exited=',Returned);
    Check((Moves=1) and (Entered=1) and (Returned=1) and (GetCapture=0) and
          (Cmd.Closed=0) and (Cmd.Helped=0), 'original empty strip starts only system move');
    Bar.DraggedControl := Host;
    Key(Pair,$00575FFF).Click;
    WriteLn('other owner closes=', Cmd.Closed);
    Check((Cmd.Closed=0) and not Title.Attach(Bar,Cmd.Close) and Cmd.Close.Visible and
          Cmd.Close.Enabled and (Group(Bar)=nil), 'reject foreign target and return original command');
    Bar.DraggedControl := Child;
    Check(Title.Attach(Bar,Cmd.Close), 'restore child target');
    Cmd.Help.Click;
    Key(Group(Bar),$00575FFF).Click;
    Check((Cmd.Closed=1) and (Cmd.Helped=1) and (Moves=1), 'help and close retain their handlers');
  finally
    Host.Free;
    Cmd.Free;
  end;
end;

procedure Mirror;
var
  Form: TForm;
  Bar, Pair: TPanel;
  Cmd: TCommands;
  Title: TDragTitle;
  OriginalStyle: LongInt;
  A, B: TRect;
begin
  Cmd := TCommands.Create;
  Form := TForm.CreateNew(nil);
  try
    Form.BorderStyle := bsNone;
    Form.Width := 500;
    Bar := TPanel.Create(Form);
    Bar.BevelOuter := bvNone;
    Bar.Align := alTop;
    Bar.Parent := Form;
    Cmd.Minimize := Button(Form, Bar, Cmd);
    Cmd.Close := Button(Form, Bar, Cmd);
    Title := TDragTitle.Create(Form);
    OriginalStyle := GetWindowLong(Bar.Handle, GWL_EXSTYLE);
    SetWindowLong(Bar.Handle, GWL_EXSTYLE, OriginalStyle or WS_EX_LAYOUTRTL);
    Cmd.Minimize.Align := alLeft;
    Cmd.Close.Align := alLeft;
    Check(Title.Attach(Bar, Cmd.Close, Cmd.Minimize), 'mirrored native drag bar accepts opposite commands');
    Form.Show;
    Application.ProcessMessages;
    Pair := Group(Bar);
    Check(GetWindowRect(Bar.Handle, A) and GetWindowRect(Pair.Handle, B), 'read native window edges');
    WriteLn('mirrored bar edge=',A.Left,' panel edge=',B.Left,' logical panel left=',Pair.Left);
    Check((Pair.Align = alRight) and (Pair.Left + Pair.Width = Bar.ClientWidth) and
          (A.Left = B.Left), 'mirrored group reaches the physical left edge');
    Check(Title.SetCommandVisible(Cmd.Close, False) and (Pair.Width = InsetWidth + SlotWidth) and
      GetWindowRect(Pair.Handle, B) and (A.Left = B.Left) and
      (Key(Pair, $002EBDFF).Align = alClient), 'mirrored yellow alone reaches the left edge');
    Key(Pair, $002EBDFF).Click;
    Check((Cmd.Minimized = 1) and (Cmd.Closed = 0), 'mirrored single light dispatches minimize');
    Title.Detach;
    Check(not Cmd.Close.Visible and Cmd.Close.Enabled and Cmd.Minimize.Visible,
      'detach retains hidden original close');
    SetWindowLong(Bar.Handle, GWL_EXSTYLE, OriginalStyle);
    Cmd.Minimize.Align := alRight;
    Cmd.Close.Align := alRight;
    Check(Title.Attach(Bar, Cmd.Close, Cmd.Minimize) and (Group(Bar).Left = 0),
      'direction restoration returns to the normal edge');
    Check(not Key(Group(Bar), $00575FFF).Visible and
      (Group(Bar).Width = InsetWidth + SlotWidth) and Title.SetCommandVisible(Cmd.Close, True),
      'initially hidden close has no slot until requested');
    Key(Group(Bar), $00575FFF).Free;
    Check((Group(Bar) = nil) and Cmd.Close.Enabled and Cmd.Close.Visible and
      Cmd.Minimize.Enabled and Cmd.Minimize.Visible, 'deleting a light retires the pair and restores commands');
    Cmd.Minimize.Visible := False;
    Cmd.Close.Visible := False;
    Check(Title.Attach(Bar, Cmd.Close, Cmd.Minimize) and not Group(Bar).Visible,
      'initially hidden pair reserves no row');
    Check(Title.SetCommandVisible(Cmd.Close, True) and Title.SetCommandVisible(Cmd.Minimize, True)
      and Group(Bar).Visible, 'new row after external deletion');
    Group(Bar).Free;
    Check((Group(Bar) = nil) and Cmd.Close.Enabled and Cmd.Close.Visible and
      Cmd.Minimize.Enabled and Cmd.Minimize.Visible, 'external group destruction restores both commands');
  finally
    Form.Free;
    Cmd.Free;
  end;
end;

procedure CommandsChanged;
var
  Host, Child: TForm;
  Bar, Row, ChildBar: TPanel;
  Title, ChildTitle: TDragTitle;
  Cmd, ChildCmd: TCommands;
  Red, Yellow, ChildRed: TSpeedButton;
  Editor: TEdit;
  OriginalClose, OriginalMin: TTrackedCommand;
  function Tracked: TTrackedCommand;
  begin
    Result := TTrackedCommand.Create(Host);
    Result.Align := alRight;
    Result.OnClick := Cmd.Original;
    Result.Parent := Bar;
  end;
begin
  Cmd := TCommands.Create;
  ChildCmd := TCommands.Create;
  Host := TForm.CreateNew(nil);
  try
    Host.BorderStyle := bsNone;
    Bar := TPanel.Create(Host);
    Bar.BevelOuter := bvNone;
    Bar.Align := alTop;
    Bar.Parent := Host;
    OriginalClose := Tracked;
    OriginalMin := Tracked;
    Cmd.Close := OriginalClose;
    Cmd.Minimize := OriginalMin;
    Cmd.Help := Button(Host, Bar, Cmd);
    Editor := TEdit.Create(Host);
    Editor.Align := alClient;
    Editor.Parent := Bar;
    Editor.Text := 'selection';
    Title := TDragTitle.Create(Host);
    Check(Title.Attach(Bar, Cmd.Close, Cmd.Minimize), 'owner title connected before show');
    Host.Show;
    Child := TForm.CreateNew(Host);
    Child.PopupParent := Host;
    Child.BorderStyle := bsNone;
    ChildBar := TPanel.Create(Child);
    ChildBar.BevelOuter := bvNone;
    ChildBar.Align := alTop;
    ChildBar.Parent := Child;
    ChildCmd.Close := Button(Child, ChildBar, ChildCmd);
    ChildTitle := TDragTitle.Create(Child);
    Check(ChildTitle.Attach(ChildBar, ChildCmd.Close, nil, ChildCmd.Original),
      'owned close-only title with command bridge');
    Child.Show;
    Application.ProcessMessages;
    Row := Group(Bar);
    Red := Key(Row, $00575FFF);
    Yellow := Key(Row, $002EBDFF);
    ChildRed := Key(Group(ChildBar), $00575FFF);
    OriginalClose.Watched := True;
    OriginalMin.Watched := True;
    Editor.SelStart := 1;
    Editor.SelLength := 3;
    Check(not Title.SetCommandEnabled(nil, False) and
      not Title.SetCommandEnabled(Cmd.Help, False) and
      not Title.SetCommandEnabled(ChildCmd.Close, False) and
      Cmd.Help.Enabled and ChildRed.Enabled, 'reject foreign and unrelated commands');
    Check(Title.SetCommandEnabled(Cmd.Close, False) and not Red.Enabled and
      Yellow.Enabled and ChildRed.Enabled, 'disable close without affecting other commands');
    Red.Click;
    Yellow.Click;
    ChildRed.Click;
    Check((Cmd.Closed = 0) and (Cmd.Minimized = 1) and (ChildCmd.Closed = 1),
      'disabled red cannot invoke while child close and minimize stay live');
    Check(ChildTitle.SetCommandEnabled(ChildCmd.Close, False) and not ChildRed.Enabled and
      Title.SetCommandEnabled(Cmd.Close, True) and Red.Enabled and
      Title.SetCommandEnabled(Cmd.Minimize, False) and not Yellow.Enabled,
      'swap command state independently on the two windows');
    Check(not Title.SetCommandVisible(ChildCmd.Close, False) and
      not Title.SetCommandVisible(Cmd.Help, False), 'reject foreign visibility events');
    Red.Perform(LM_LBUTTONDOWN, MK_LBUTTON, MakeLParam(Red.Width div 2, Red.Height div 2));
    Check(Title.SetCommandVisible(Cmd.Minimize, False) and (Row.Width = InsetWidth + SlotWidth) and
      not Yellow.Visible and (Red.Align = alClient), 'red alone fills its slot');
    Red.Perform(LM_LBUTTONUP, 0, MakeLParam(Red.Width div 2, Red.Height div 2));
    Check((Cmd.Closed = 0) and Title.SetCommandVisible(Cmd.Close, False) and
      not Row.Visible and (Editor.Left = 0), 'relayout cancels old release and returns all space');
    Check(Title.Attach(Bar, Cmd.Close, Cmd.Minimize) and not Row.Visible and
      Title.SetCommandEnabled(Cmd.Minimize, True) and not Yellow.Enabled,
      'hidden commands stay suppressed across skin and permission changes');
    Yellow.Click;
    Red.Click;
    Check((Cmd.Closed = 0) and (Cmd.Minimized = 1) and
      Title.SetCommandVisible(Cmd.Minimize, True) and (Row.Left = 0) and
      (Row.Width = InsetWidth + SlotWidth) and Yellow.Enabled and (Yellow.Left = InsetWidth) and
      (Yellow.Width = Row.Width), 'yellow alone uses new state at the leading edge');
    Check(Title.SetCommandEnabled(Cmd.Minimize, False) and Title.SetCommandVisible(Cmd.Close, True) and
      (Red.Left = InsetWidth) and (Yellow.Left = InsetWidth + Red.Width) and
      (Row.Width = InsetWidth + 2 * SlotWidth), 'restore both slots without replacing controls');
    Check(ChildTitle.SetCommandVisible(ChildCmd.Close, False) and not Group(ChildBar).Visible and
      ChildTitle.SetCommandVisible(ChildCmd.Close, True) and not ChildRed.Enabled,
      'child visibility independent of owner');
    Bar.Color := clNavy;
    Cmd.Minimize.Hint := 'new minimize hint';
    Check(Title.Attach(Bar, Cmd.Close, Cmd.Minimize) and
      (Group(Bar) = Row) and (Row.Left = 0) and (Key(Row, $00575FFF) = Red) and
      (Key(Row, $002EBDFF) = Yellow) and (Yellow.Hint = Cmd.Minimize.Hint) and
      Red.Enabled and not Yellow.Enabled, 'skin refresh preserves command states and both controls');
    Red.Perform(LM_LBUTTONDOWN, MK_LBUTTON, MakeLParam(Red.Width div 2, Red.Height div 2));
    Bar.Color := clOlive;
    Check(Title.Attach(Bar, Cmd.Close, Cmd.Minimize) and (Key(Row, $00575FFF) = Red),
      'refresh while holding red reuses the lamp');
    Red.Perform(LM_LBUTTONUP, 0, MakeLParam(Red.Width div 2, Red.Height div 2));
    Check(Cmd.Closed = 0, 'refresh cancels the old mouse release');
    Red.Perform(LM_LBUTTONDOWN, MK_LBUTTON, MakeLParam(Red.Width div 2, Red.Height div 2));
    Check(Title.SetCommandEnabled(Cmd.Close, False) and Title.SetCommandEnabled(Cmd.Close, True),
      'close permission round trip while pressed');
    Red.Perform(LM_LBUTTONUP, 0, MakeLParam(Red.Width div 2, Red.Height div 2));
    Check(Cmd.Closed = 0, 'permission change cancels the old mouse release');
    Row.Enabled := False;
    Red.Click;
    Row.Enabled := True;
    Check(Title.SetCommandEnabled(Cmd.Minimize, False), 'unchanged command event accepted');
    Yellow.Click;
    ChildRed.Click;
    Red.Click;
    Cmd.Help.Click;
    Application.ProcessMessages;
    Check((Cmd.Closed = 1) and (Cmd.Minimized = 1) and (Cmd.Helped = 1) and
      (ChildCmd.Closed = 1) and (Editor.SelStart = 1) and (Editor.SelLength = 3),
      'disabled group and child ignore clicks, help and selection preserved');
    Check((OriginalClose.Reshown + OriginalClose.Reenabled + OriginalMin.Reshown +
      OriginalMin.Reenabled = 0) and not OriginalClose.Visible and not OriginalClose.Enabled and
      not OriginalMin.Visible and not OriginalMin.Enabled, 'no source show or enable events during updates');
    ChildTitle.Detach;
    Check(ChildCmd.Close.Visible and not ChildCmd.Close.Enabled and
      not ChildTitle.SetCommandEnabled(ChildCmd.Close, True), 'child restores last state and ignores late events');
    Child.Free;
    Red.Perform(LM_LBUTTONDOWN, MK_LBUTTON, MakeLParam(Red.Width div 2, Red.Height div 2));
    Red.Perform(LM_LBUTTONUP, 0, MakeLParam(Red.Width div 2, Red.Height div 2));
    Check((Cmd.Closed = 2) and (Group(Bar) = Row), 'owner remains active after child destruction');
    Title.Detach;
    Check(OriginalClose.Visible and OriginalClose.Enabled and OriginalMin.Visible and
      not OriginalMin.Enabled and (OriginalClose.Reshown = 1) and (OriginalClose.Reenabled = 1) and
      (OriginalMin.Reshown = 1) and (OriginalMin.Reenabled = 0),
      'detach restores latest states and confirms event counters');
  finally
    Host.Free;
    Cmd.Free;
    ChildCmd.Free;
  end;
end;

// A DraggedControl target can survive a skin moving the original title
// to a partial panel. Simulate commands delivered before its next Attach.
procedure Lifecycle;
var
  Host, Child: TForm;
  Surface, Bar, Row: TPanel;
  Cmd: TCommands;
  Title: TDragTitle;
  Red: TSpeedButton;
  ClickPoint: LPARAM;
  OriginalStyle: LongInt;
  procedure Arm;
  begin
    Red.Perform(LM_LBUTTONDOWN, MK_LBUTTON, ClickPoint);
  end;
  procedure Release(const Reason: string);
  begin
    Red.Perform(LM_LBUTTONUP, 0, ClickPoint);
    WriteLn(Reason, ' stale=', Cmd.Closed);
    Check((Cmd.Closed = 0) and (Group(Bar) = Row) and
      not Cmd.Close.Enabled and not Cmd.Close.Visible, Reason);
  end;
begin
  Cmd := TCommands.Create;
  Host := TForm.CreateNew(nil);
  try
    Host.Show;
    Child := TForm.CreateNew(Host);
    Child.PopupParent := Host;
    Child.BorderStyle := bsNone;
    Bar := TPanel.Create(Child);
    Bar.Align := alTop;
    Surface := TPanel.Create(Child);
    Surface.Align := alClient;
    Surface.Parent := Child;
    Bar.Parent := Surface;
    Cmd.Close := Button(Child, Bar, Cmd);
    Cmd.Help := Button(Child, Bar, Cmd);
    Title := TDragTitle.Create(Child);
    Check(Title.Attach(Bar, Cmd.Close, nil, Cmd.Original), 'child title attached');
    Child.Show;
    Application.ProcessMessages;
    Row := Group(Bar);
    Red := Key(Row, $00575FFF);
    ClickPoint := MakeLParam(Red.Width div 2, Red.Height div 2);
    Arm;
    EnableWindow(Child.Handle, False);
    Red.Click;
    EnableWindow(Child.Handle, True);
    Release('disabled child');
    Arm;
    ShowWindow(Child.Handle, SW_HIDE);
    Red.Click;
    ShowWindow(Child.Handle, SW_SHOWNOACTIVATE);
    Release('hidden child');
    RecreateWnd(Child);
    Application.ProcessMessages;
    Arm;
    SendMessage(Child.Handle, WM_CANCELMODE, 0, 0);
    Release('cancel mode');
    Arm;
    SendMessage(Child.Handle, WM_ENTERMENULOOP, 1, 0);
    SendMessage(Child.Handle, WM_EXITMENULOOP, 1, 0);
    Release('popup menu round trip');
    Arm;
    SendMessage(Child.Handle, WM_ENTERSIZEMOVE, 0, 0);
    SendMessage(Child.Handle, WM_EXITSIZEMOVE, 0, 0);
    Release('move loop round trip');
    Arm;
    Child.Left := Child.Left + 20;
    Child.Left := Child.Left - 20;
    Release('programmatic window move');
    Arm;
    Child.Width := Child.Width + 20;
    Child.Width := Child.Width - 20;
    Release('programmatic window resize');
    Arm;
    Bar.Height := Bar.Height + 10;
    Bar.Height := Bar.Height - 10;
    Release('skin bar resize');
    Arm;
    SendMessage(Bar.Handle, WM_SYSCOLORCHANGE, 0, 0);
    Release('drag bar palette');
    Arm;
    SendMessage(Child.Handle, WM_SETTINGCHANGE, SPI_SETHIGHCONTRAST, 0);
    Release('form contrast');
    Arm;
    SendMessage(Surface.Handle, WM_THEMECHANGED, 0, 0);
    Release('skin panel theme');
    Arm;
    SendMessage(Child.Handle, WM_KEYDOWN, VK_ESCAPE, 1);
    SendMessage(Child.Handle, WM_KEYUP, VK_ESCAPE, 0);
    Release('escape during title press');
    Arm;
    SendMessage(Child.Handle, WM_DISPLAYCHANGE, 32, MakeLParam(Screen.Width, Screen.Height));
    Release('display refresh');
    Arm;
    SendMessage(Child.Handle, $031E, 0, 0);
    Release('composition refresh');
    Arm;
    SendMessage(Child.Handle, $0320, 0, 0);
    Release('accent refresh');
    OriginalStyle := GetWindowLong(Bar.Handle, GWL_EXSTYLE);
    Arm;
    SetWindowLong(Bar.Handle, GWL_EXSTYLE, OriginalStyle xor WS_EX_LAYOUTRTL);
    SetWindowLong(Bar.Handle, GWL_EXSTYLE, OriginalStyle);
    Release('drag bar mirror round trip');
    Arm;
    SendMessage(Child.Handle, WM_ACTIVATE, WA_INACTIVE, LPARAM(Host.Handle));
    SendMessage(Child.Handle, WM_ACTIVATE, WA_ACTIVE, LPARAM(Host.Handle));
    Release('owned form activation round trip');
    Arm;
    Surface.Enabled := False;
    Red.Click;
    Surface.Enabled := True;
    Release('disabled skin panel');
    Arm;
    ShowWindow(Surface.Handle, SW_HIDE);
    Red.Click;
    ShowWindow(Surface.Handle, SW_SHOWNOACTIVATE);
    Release('hidden skin panel');
    Arm;
    EnableWindow(Bar.Handle, False);
    EnableWindow(Bar.Handle, True);
    Release('re-enabled drag bar');
    Arm;
    RecreateWnd(Surface);
    Application.ProcessMessages;
    Release('rebuilt skin panel');
    EnableWindow(Surface.Handle, False);
    Arm;
    EnableWindow(Surface.Handle, True);
    Release('press started while disabled');
    Arm;
    Red.Perform(LM_LBUTTONUP, 0, ClickPoint);
    Cmd.Help.Click;
    Check((Cmd.Closed = 1) and (Cmd.Helped = 1), 'fresh close and separate help');
    Title.Detach;
    Check(Cmd.Close.Visible and Cmd.Close.Enabled and (Group(Bar) = nil), 'return original command');
    Child.Free;
    Check(Host.Visible, 'preserve owner');
  finally
    Host.Free;
    Cmd.Free;
  end;
end;

procedure TSkinCommand.Click;
begin
  Inc(Clicks);
  inherited;
end;

procedure TSkinEvents.CloseClick(Sender: TObject);
begin
  Check(Sender = Close, 'original close sender');
  Inc(Closed);
end;

procedure TSkinEvents.MinClick(Sender: TObject);
begin
  Check(Sender = Minimize, 'original minimize sender');
  Inc(Minimized);
end;

procedure TSkinEvents.MaxClick(Sender: TObject);
begin
  Check(Sender = Maximize, 'original zoom sender');
  if TForm(Maximize.Owner).WindowState = wsMaximized then
    TForm(Maximize.Owner).WindowState := wsNormal
  else TForm(Maximize.Owner).WindowState := wsMaximized;
end;

procedure ThreeRoles;
var
  OwnerForm, Child: TForm;
  Bar: TSkinBar;
  Row: TPanel;
  Title: TDragTitle;
  Cmd: TSkinEvents;
  Red, Yellow, Green: TSpeedButton;
  Image: TBitmap;
  function Source(Event: TNotifyEvent; Size: Integer): TSkinCommand;
  begin
    Result := TSkinCommand.Create(Child);
    Result.Width := Size;
    Result.Align := alRight;
    Result.OnClick := Event;
    Result.Parent := Bar;
  end;
  procedure CheckFace(Expected: TColor);
  var X, Y: Integer;
  begin
    Image.SetSize(Row.Width, Row.Height);
    Row.PaintTo(Image.Canvas, 0, 0);
    X := Green.Left + Green.Width div 2;
    Y := Green.Height div 2;
    Check((ColorToRGB(Image.Canvas.Pixels[X,Y]) = Expected) and
      (ColorToRGB(Image.Canvas.Pixels[X + MulDiv(7, SlotWidth, 20), Y]) <> Expected),
      'painted zoom center and clear margin');
  end;
begin
  OwnerForm := TForm.CreateNew(nil);
  Cmd := TSkinEvents.Create;
  Image := TBitmap.Create;
  try
    OwnerForm.Show;
    Child := TForm.CreateNew(OwnerForm);
    Child.BorderStyle := bsNone;
    Child.Width := 480;
    Bar := TSkinBar.Create(Child);
    Bar.Align := alTop;
    Bar.BevelOuter := bvNone;
    Bar.Height := 32;
    Bar.Parent := Child;
    Bar.DraggedControl := Child;
    Cmd.Maximize := Source(Cmd.MaxClick, 37);
    Cmd.Close := Source(Cmd.CloseClick, 32);
    Cmd.Minimize := Source(Cmd.MinClick, 25);
    Title := TDragTitle.Create(Child);
    Check(Title.AttachHandlers(Cmd.CloseClick, Cmd.MinClick, Cmd.MaxClick) and
      not Cmd.Maximize.Visible and not Cmd.Minimize.Visible and not Cmd.Close.Visible,
      'all three sources suppressed before show');
    Child.Show;
    Application.ProcessMessages;
    Row := Group(Bar);
    Red := Key(Row, $00575FFF);
    Yellow := Key(Row, $002EBDFF);
    Green := Key(Row, $0040C828);
    Check((Row.Width = InsetWidth + 3 * SlotWidth) and (Red.Left = InsetWidth) and (Yellow.Left = InsetWidth + SlotWidth) and
      (Green.Left = InsetWidth + 2 * SlotWidth) and (Green.Width = SlotWidth), 'equal slots despite mixed source widths');
    CheckFace($0040C828);
    Green.Perform(LM_LBUTTONDOWN, MK_LBUTTON, MakeLParam(Green.Width div 2, Green.Height div 2));
    CheckFace($00206414);
    SendMessage(Child.Handle, WM_KEYDOWN, VK_ESCAPE, 0);
    CheckFace($0040C828);
    Green.Perform(LM_LBUTTONUP, 0, MakeLParam(Green.Width div 2, Green.Height div 2));
    Check(Cmd.Maximize.Clicks = 0, 'escape cancels pending zoom and restores tint');
    Green.Click;
    Check(Child.WindowState = wsMaximized, 'maximize owned form');
    Green.Click;
    Check((Child.WindowState = wsNormal) and (Cmd.Maximize.Clicks = 2), 'restore exactly once');
    Check(Title.SetCommandEnabled(Cmd.Maximize, False), 'disable green');
    Green.Click;
    CheckFace($00969696);
    Check((Cmd.Maximize.Clicks = 2) and Title.SetCommandEnabled(Cmd.Maximize, True), 'disabled zoom ignored');
    Check(Title.SetCommandVisible(Cmd.Minimize, False) and (Row.Width = InsetWidth + 2 * SlotWidth) and
      (Green.Left = InsetWidth + SlotWidth) and (Red.Left = InsetWidth), 'red green layout');
    Check(Title.SetCommandVisible(Cmd.Close, False) and (Row.Width = InsetWidth + SlotWidth) and
      (Green.Left = InsetWidth), 'green only');
    Check(Title.SetCommandVisible(Cmd.Minimize, True) and (Yellow.Left = InsetWidth) and
      (Green.Left = InsetWidth + SlotWidth), 'yellow green layout');
    Check(Title.SetCommandVisible(Cmd.Close, True) and (Red.Left = InsetWidth) and
      (Green.Left = InsetWidth + 2 * SlotWidth) and (Group(Bar) = Row), 'restore roles without replacing lights');
    Red.Click;
    Check((Cmd.Closed = 1) and Child.Visible, 'original close veto');
    Title.Detach;
    Check(Cmd.Maximize.Visible and Cmd.Maximize.Enabled and (Cmd.Maximize.Width = 37) and
      (Group(Bar) = nil), 'restore original geometry');
    Cmd.Minimize.Visible := False;
    Check(Title.Attach(Bar, Cmd.Close, nil, nil, Cmd.Maximize) and
      (Group(Bar).ControlCount = 2), 'explicit close and zoom');
    Check(not Title.Attach(Bar, Cmd.Close, Cmd.Close, nil, Cmd.Maximize) and
      Cmd.Maximize.Visible and Cmd.Close.Visible, 'duplicate role rejected');
  finally
    OwnerForm.Free;
    Cmd.Free;
    Image.Free;
  end;
end;

procedure SkinHandlers;
var
  OwnerForm, Child: TForm;
  Surface, Body, Row: TPanel;
  Bar: TSkinBar;
  Title: TDragTitle;
  Cmd, Other: TSkinEvents;
  Help, Extra: TSkinCommand;
  Red: TSpeedButton;
  Press: LPARAM;
  function ButtonFor(Event: TNotifyEvent): TSkinCommand;
  begin
    Result := TSkinCommand.Create(Child);
    Result.Width := 20;
    Result.Align := alRight;
    Result.OnClick := Event;
    Result.Parent := Bar;
  end;
  procedure BuildRow;
  begin
    Bar := TSkinBar.Create(Child);
    Bar.BevelOuter := bvNone;
    Bar.Parent := Surface;
    Bar.Width := Body.Width;
    Bar.DraggedControl := Child;
    Cmd.Minimize := ButtonFor(Cmd.MinClick);
    Help := ButtonFor(Other.CloseClick);
    Other.Close := Help;
    Cmd.Close := ButtonFor(Cmd.CloseClick);
  end;
  function Bind: Boolean;
  begin
    Result := Title.AttachHandlers(Cmd.CloseClick, Cmd.MinClick);
  end;
begin
  OwnerForm := TForm.CreateNew(nil);
  Cmd := TSkinEvents.Create;
  Other := TSkinEvents.Create;
  try
    OwnerForm.Show;
    Child := TForm.CreateNew(OwnerForm);
    Child.PopupParent := OwnerForm;
    Child.BorderStyle := bsNone;
    Surface := TPanel.Create(Child);
    Surface.Align := alClient;
    Surface.BorderWidth := 2;
    Surface.Parent := Child;
    Body := TPanel.Create(Child);
    Body.Align := alBottom;
    // Streamed design widths from the inset template, before the first layout.
    Child.ClientWidth := 214;
    Surface.Width := 214;
    Body.Width := 208;
    Body.Parent := Surface;
    BuildRow;
    Title := TDragTitle.Create(Child);
    WriteLn('surface=', Surface.ClientWidth, ' body=', Body.Width, ' bar=', Bar.Width,
      ' height=', Bar.Height, ' button=', Cmd.Close.Width, ' child=', Child.HandleAllocated);
    Check(Bind, 'handler-only binding before show');
    Child.Show;
    Application.ProcessMessages;
    Row := Group(Bar);
    Red := Key(Row, $00575FFF);
    Check((Row.Left = 0) and (Red.Left = InsetWidth) and not Cmd.Close.Visible and
      not Cmd.Close.Enabled and not Cmd.Minimize.Visible and not Cmd.Minimize.Enabled and
      Help.Visible and Help.Enabled, 'left group, both original commands retired, other target retained');
    Help.Click;
    Key(Row, $002EBDFF).Click;
    Check((Other.Closed = 1) and (Cmd.Minimized = 1) and (Cmd.Minimize.Clicks = 1),
      'same code on another instance is independent, virtual Click preserved');
    Press := MakeLParam(Red.Width div 2, Red.Height div 2);
    Red.Perform(LM_LBUTTONDOWN, MK_LBUTTON, Press);
    Check(Bind and (Group(Bar) = Row), 'refresh keeps one group');
    Red.Perform(LM_LBUTTONUP, 0, Press);
    Check(Cmd.Closed = 0, 'refresh cancels press');
    Cmd.Close.OnClick := Other.CloseClick;
    Red.Click;
    Check((Other.Closed = 1) and not Title.SetCommandVisible(Cmd.Minimize, False) and
      Cmd.Close.Visible and Cmd.Minimize.Visible, 'rebound event rejected on click and visibility update');
    Cmd.Close.OnClick := Cmd.CloseClick;
    Extra := ButtonFor(Cmd.CloseClick);
    Check(not Bind and (Group(Bar) = nil), 'ambiguous handler rejected');
    Extra.Free;
    Cmd.Minimize.GroupIndex := 1;
    Check(not Bind and Cmd.Minimize.Enabled, 'grouped command left intact');
    Cmd.Minimize.GroupIndex := 0;
    Check(Bind, 'original handlers restored');
    Title.Detach;
    Bar.Free;
    BuildRow;
    Check(Bind and (Group(Bar).Left = 0), 'rebuilt bar discovered without stored control references');
    Key(Group(Bar), $00575FFF).Click;
    Check((Cmd.Closed = 1) and (Cmd.Close.Clicks = 1), 'fresh close dispatched once');
    Bar.DraggedControl := OwnerForm;
    Check(not Bind and Cmd.Close.Enabled and Cmd.Close.Visible and Cmd.Minimize.Visible and
      (Group(Bar) = nil), 'foreign target restores original row');
  finally
    OwnerForm.Free;
    Other.Free;
    Cmd.Free;
  end;
end;

procedure SkinSlot;
var
  OwnerForm, Child: TForm;
  Surface, Row, Body: TPanel;
  Bar: TSkinBar;
  Title: TDragTitle;
  Cmd, Replacement: TCommands;
  Red: TSpeedButton;
  Wrong, Partial: Boolean;
begin
  Cmd := TCommands.Create;
  Replacement := TCommands.Create;
  OwnerForm := TForm.CreateNew(nil);
  try
    OwnerForm.Show;
    Child := TForm.CreateNew(OwnerForm);
    Child.BorderStyle := bsNone;
    Child.PopupParent := OwnerForm;
    Surface := TPanel.Create(Child);
    Surface.BevelOuter := bvNone;
    Surface.Align := alClient;
    Surface.Parent := Child;
    Bar := TSkinBar.Create(Child);
    Bar.BevelOuter := bvNone;
    Bar.Parent := Surface;
    Bar.Width := Surface.ClientWidth;
    Bar.DraggedControl := Child;
    Cmd.Help := Button(Child, Bar, Cmd);
    Cmd.Close := Button(Child, Bar, Cmd);
    Replacement.Close := Cmd.Close;
    Title := TDragTitle.Create(Child);
    Check(Title.Attach(Bar, Cmd.Close), 'original skin row before show');
    Child.Show;
    Application.ProcessMessages;
    Row := Group(Bar);
    Red := Key(Row, $00575FFF);
    Check((Row.Left = 0) and not Cmd.Close.Visible and not Cmd.Close.Enabled,
      'skin first visible row');
    Cmd.Close.OnClick := Replacement.Original;
    Red.Click;
    Cmd.Close.OnClick := Cmd.Original;
    Bar.DraggedControl := OwnerForm;
    Red.Click;
    Bar.DraggedControl := Child;
    Cmd.Help.Align := alLeft;
    Red.Click;
    Cmd.Help.Click;
    Cmd.Help.Align := alRight;
    Bar.Width := Surface.ClientWidth div 2;
    Red.Click;
    Wrong := (Cmd.Closed <> 0) or (Replacement.Closed <> 0);
    Partial := Title.Attach(Bar, Cmd.Close);
    WriteLn('stale original=',Cmd.Closed,' new handler=',Replacement.Closed,
      ' business=',Cmd.Helped,' partial mounted=',Partial);
    Check(not Wrong and (Cmd.Helped = 1), 'reject obsolete target, handler, left conflict and partial title');
    Check(not Partial and (Group(Bar) = nil) and Cmd.Close.Visible and Cmd.Close.Enabled,
      'partial title restores original commands');
    Bar.Width := Surface.ClientWidth;
    Check(Title.Attach(Bar, Cmd.Close, nil, Cmd.Original), 'full row with host command restored');
    Red := Key(Group(Bar), $00575FFF);
    Bar.DraggedControl := OwnerForm;
    Red.Click;
    Bar.DraggedControl := Child;
    Red.Click;
    Check((Cmd.Closed = 1) and Cmd.Help.Enabled and Cmd.Help.Visible,
      'only current host command dispatched');
    Title.Detach;
    Check(Cmd.Close.Visible and Cmd.Close.Enabled and (Group(Bar) = nil), 'skin detach');

    // A full-width bar and an alBottom body share the inset panel, as in
    // the installed calculator template. Let the toolkit size both rows.
    Surface.BorderWidth := 2;
    Surface.BevelOuter := bvRaised;
    Body := TPanel.Create(Child);
    Body.Align := alBottom;
    Body.Parent := Surface;
    Bar.Width := Body.Width;
    WriteLn('panel=', Surface.ClientWidth, ' body=', Body.Width, ' drag=', Bar.Width);
    Cmd.Minimize := Button(Child, Bar, Cmd);
    Check((Bar.Width = Body.Width) and (Bar.Width < Surface.ClientWidth) and
      Title.Attach(Bar, Cmd.Close, Cmd.Minimize) and (Group(Bar).Left = 0) and
      not Cmd.Close.Visible and not Cmd.Close.Enabled and not Cmd.Minimize.Visible and
      not Cmd.Minimize.Enabled, 'inset full row mounts both lights at the leading edge');
    Red := Key(Group(Bar), $00575FFF);
    Surface.BorderWidth := 4;
    Red.Click;
    Check((Cmd.Closed = 1) and (Bar.Width <> Body.Width) and not Title.Attach(Bar, Cmd.Close, Cmd.Minimize)
      and Cmd.Close.Visible and Cmd.Close.Enabled and Cmd.Minimize.Visible and Cmd.Minimize.Enabled,
      'new skin inset cancels stale red and restores both originals');
    Bar.Width := Body.Width;
    Check(Title.Attach(Bar, Cmd.Close, Cmd.Minimize), 'host realignment reacquires inset row');
    Key(Group(Bar), $002EBDFF).Click;
    Cmd.Help.Click;
    Title.Detach;
    Check((Cmd.Minimized = 1) and (Cmd.Helped = 2) and (Body.Width = Bar.Width) and
      Cmd.Minimize.Visible and Cmd.Minimize.Enabled and Cmd.Close.Visible and Cmd.Close.Enabled,
      'inset row preserves help, minimize and original body');

  finally
    OwnerForm.Free;
    Cmd.Free;
    Replacement.Free;
  end;
end;

procedure Run;
var
  Parent, Child: TForm;
  Bar, Pair, Content: TPanel;
  Title: TDragTitle;
  Cmd: TCommands;
  Editor: TEdit;
  Red, Yellow, Foreign: TSpeedButton;
  function Attach: Boolean;
  begin
    Result := Title.Attach(Bar, Cmd.Close, Cmd.Minimize);
  end;
  function Ready: Boolean;
  begin
    Result := (Pair <> nil) and (Group(Bar) = Pair) and (Pair.Left = 0) and
      (Red <> nil) and (Yellow <> nil) and (Red.Left = InsetWidth) and
      (Yellow.Left = InsetWidth + Red.Width) and (Yellow.Width > 0) and
      (Pair.Width = Red.Width + Yellow.Width) and
      Red.Visible and Red.Enabled and Yellow.Visible and Yellow.Enabled and
      not Cmd.Close.Visible and not Cmd.Close.Enabled and
      not Cmd.Minimize.Visible and not Cmd.Minimize.Enabled and
      Cmd.Help.Visible and Cmd.Help.Enabled;
  end;
begin
  Cmd := TCommands.Create;
  Parent := TForm.CreateNew(nil);
  try
    Parent.Show;
    Child := TForm.CreateNew(Parent);
    Child.BorderStyle := bsNone;
    Child.Width := 620;
    Child.PopupParent := Parent;
    Bar := TObservedBar.Create(Child);
    Bar.BevelOuter := bvNone;
    Bar.Height := 36;
    Bar.Align := alTop;
    Bar.Parent := Child;
    Cmd.Minimize := Button(Child, Bar, Cmd);
    Cmd.Close := Button(Child, Bar, Cmd);
    Cmd.Help := Button(Child, Bar, Cmd);
    TObservedBar(Bar).SourceClose := Cmd.Close;
    TObservedBar(Bar).SourceMin := Cmd.Minimize;
    Editor := TEdit.Create(Child);
    Editor.Align := alClient;
    Editor.Parent := Bar;
    Editor.Text := 'preserve selection';
    Title := TDragTitle.Create(Child);
    Foreign := Button(Child, Child, Cmd);
    Check(not Title.Attach(Bar, Foreign) and (Group(Bar) = nil) and Foreign.Enabled and
      Foreign.Visible, 'unrelated body action remains available');
    Bar.Align := alClient;
    Check(not Attach and Cmd.Close.Visible and Cmd.Close.Enabled,
      'central panel cannot supply a title');
    Bar.Align := alTop;
    Check(Attach, 'attach before show');
    Pair := Group(Bar);
    Red := Key(Pair, $00575FFF);
    Yellow := Key(Pair, $002EBDFF);
    WriteLn('pre-show group left/width=', Pair.Left, '/', Pair.Width, ' old visible/enabled=', Cmd.Close.Visible,
      '/', Cmd.Close.Enabled, ' red=', Assigned(Red), ' yellow=', Assigned(Yellow));
    if Assigned(Red) and Assigned(Yellow) then
      WriteLn('red left/width=',Red.Left,'/',Red.Width,' yellow=',Yellow.Left,'/',Yellow.Width);
    Check((Pair.Align = alLeft) and (Red.Align = alLeft) and (Yellow.Align = alClient) and
      not Cmd.Close.Visible and not Cmd.Close.Enabled and not Cmd.Minimize.Visible and
      not Cmd.Minimize.Enabled, 'native alignment and original suppression before show');
    Child.Show;
    Application.ProcessMessages;
    Check(TObservedBar(Bar).Recorded and TObservedBar(Bar).Valid, 'first title paint');
    Check(Ready and (Editor.Left >= Pair.Width), 'first shown layout and input do not overlap');
    WriteLn('shown red left/width=',Red.Left,'/',Red.Width,' yellow=',Yellow.Left,'/',Yellow.Width);
    CheckColors(Pair);
    Red.Click;
    Yellow.Click;
    Cmd.Help.Click;
    Check((Cmd.Closed = 1) and (Cmd.Minimized = 1) and (Cmd.Helped = 1),
          'original close, minimize and help each receive their own sender once');
    Editor.SelStart := 2;
    Editor.SelLength := 4;
    Child.Width := 490;
    Bar.Color := clNavy;
    Pair.Visible := False;
    Cmd.Close.Visible := True;
    Cmd.Close.Enabled := True;
    Check(Attach and Ready and (Editor.SelLength = 4) and (Editor.Text = 'preserve selection'),
      'skin refresh reuses the row, restores suppression and keeps selection');
    Cmd.Help.Align := alLeft;
    Check(not Attach and (Group(Bar) = nil) and Cmd.Close.Enabled and Cmd.Close.Visible and
      Cmd.Minimize.Enabled and Cmd.Minimize.Visible, 'leading action restores originals');
    Cmd.Help.Align := alRight;
    Cmd.Minimize.Enabled := False;
    Check(Attach and not Key(Group(Bar), $002EBDFF).Enabled, 'disabled minimize stays unavailable');
    Key(Group(Bar), $002EBDFF).Click;
    Check(Cmd.Minimized = 1, 'disabled action cannot dispatch');
    Title.Detach;
    Check(not Cmd.Minimize.Enabled and Cmd.Minimize.Visible and Cmd.Close.Enabled and Cmd.Close.Visible,
      'detach restores per-command availability');
    Cmd.Minimize.Enabled := True;
    Check(Attach, 'reattach for command replacement');
    Cmd.Minimize.Free;
    Cmd.Minimize := nil;
    Check((Group(Bar) = nil) and Cmd.Close.Visible and Cmd.Close.Enabled,
          'command destruction restores the remaining button');
    Check(Attach and (Group(Bar).ControlCount = 1) and (Group(Bar).Left = 0),
          'close-only row uses one red light');
    Bar.Free;
    Check(Cmd.Close.Visible and Cmd.Close.Enabled, 'title destruction restores surviving commands');
    Content := TPanel.Create(Child);
    Content.Align := alClient;
    Content.BevelOuter := bvNone;
    Content.Parent := Child;
    Bar := TSkinBar.Create(Child);
    Bar.BevelOuter := bvNone;
    Bar.Parent := Content;
    Bar.Width := Content.ClientWidth;
    Cmd.Close.Parent := Bar;
    TSkinBar(Bar).DraggedControl := Child;
    Check(not Attach and Cmd.Close.Visible, 'partial content beside a docked sibling is rejected');
    Foreign.Free;
    Bar.Width := Content.ClientWidth;
    TSkinBar(Bar).DraggedControl := Parent;
    Check(not Attach and Cmd.Close.Visible, 'other form drag target is rejected');
    TSkinBar(Bar).DraggedControl := Child;
    Check(Title.Attach(Bar, Cmd.Close, nil, Cmd.Original) and (Group(Bar).Left = 0),
      'replacement title with a host command bridge');
    Key(Group(Bar), $00575FFF).Click;
    Check(Cmd.Closed = 2, 'host command bridge receives the original source');
    Child.Free;
    Check(Parent.Visible, 'destroying a mounted child preserves the owner');
  finally
    Parent.Free;
    Cmd.Free;
  end;
end;

begin
  Application.Initialize;
  try
    if ParamStr(1) = '--mirror' then Mirror
    else if ParamStr(1) = '--commands' then CommandsChanged
    else if ParamStr(1) = '--lifecycle' then Lifecycle
    else if ParamStr(1) = '--drag' then DragTarget
    else if ParamStr(1) = '--handlers' then SkinHandlers
    else if ParamStr(1) = '--slot' then SkinSlot
    else if ParamStr(1) = '--three' then ThreeRoles
    else Run;
  except
    on E: Exception do begin
      WriteLn(E.ClassName, ' ', E.Message);
      DumpExceptionBackTrace(Output);
      Halt(1);
    end;
  end;
end.
