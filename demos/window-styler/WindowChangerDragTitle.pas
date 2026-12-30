unit WindowChangerDragTitle;

// A form owns one binding for its original full-width horizontal drag bar.
// The host supplies the exact window commands, never a search by caption.
// Call Attach before showing and from the host's layout/skin notifications.
// Route command events to SetCommandEnabled and SetCommandVisible. Detach
// before replacing a live template.
{$IFDEF FPC}
{$mode delphi}{$H+}{$codepage utf8}
{$ENDIF}

interface

uses
{$IFDEF FPC}
  Windows, Classes, TypInfo, Controls, Forms, Buttons, ExtCtrls, Graphics;
{$ELSE}
  Winapi.Windows, System.Classes, System.TypInfo, Vcl.Controls, Vcl.Forms, Vcl.Buttons,
  Vcl.ExtCtrls, Vcl.Graphics;
{$ENDIF}

type
  TDragTitle = class(TComponent)
  private
    FBar: TWinControl;
    FGroup: TPanel;
    FSource: array[0..2] of TGraphicControl;
    FLight: array[0..2] of TSpeedButton;
    FDispatch: TNotifyEvent;
    FClick: array[0..2] of TNotifyEvent;
    FEnabled, FVisible: array[0..2] of Boolean;
    FBusy, FMounted: Boolean;
    FWindow: HWND;
    FContainers: array of HWND;
    function SameContainers(CheckInput: Boolean): Boolean;
    function InputAllowed: Boolean;
    procedure CancelInput;
    procedure Unwatch;
    function WatchForm: Boolean;
    procedure Invoke(Sender: TObject);
    procedure ReleaseRow;
    function Eligible(Bar: TWinControl; CloseButton, MinButton, MaxButton: TGraphicControl): Boolean;
    function Place: Boolean;
    function Commit: Boolean;
  protected
    procedure Notification(AComponent: TComponent; Operation: TOperation); override;
  public
    destructor Destroy; override;
    function Attach(Bar: TWinControl; CloseButton: TGraphicControl;
      MinButton: TGraphicControl = nil; Dispatch: TNotifyEvent = nil;
      MaxButton: TGraphicControl = nil): Boolean;
    function AttachHandlers(CloseClick: TNotifyEvent; MinClick: TNotifyEvent = nil;
      MaxClick: TNotifyEvent = nil): Boolean;
    function SetCommandEnabled(Source: TGraphicControl; Value: Boolean): Boolean;
    function SetCommandVisible(Source: TGraphicControl; Value: Boolean): Boolean;
    procedure Detach;
  end;

implementation

{$IFDEF FPC}
uses LMessages;
{$ELSE}
uses Winapi.Messages;
{$ENDIF}

type
  TLayoutAccess = class(TWinControl);
  TGraphicAccess = class(TGraphicControl);
  TTitlePanel = class(TPanel)
  private
    GraphicsToken: NativeUInt;
    Inset: Integer;
  public
    destructor Destroy; override;
  protected
    procedure CreateWnd; override;
    procedure AdjustClientRect(var Rect: TRect); override;
  end;
  TLightMessage = {$IFDEF FPC}TLMessage{$ELSE}TMessage{$ENDIF};
  TTitleLight = class(TSpeedButton)
  private
    PressValid: Boolean;
  protected
    procedure Paint; override;
    procedure WndProc(var Message: TLightMessage); override;
  end;

threadvar
  ReleasingLight: TTitleLight;

type
  TFormCallback = function(Wnd: HWND; Msg: UINT; W: WPARAM; L: LPARAM;
    Id, Data: NativeUInt): LRESULT; stdcall;

function AddFormWatch(Wnd: HWND; Callback: TFormCallback; Id, Data: NativeUInt): BOOL;
  stdcall; external 'comctl32.dll' name 'SetWindowSubclass';
function DropFormWatch(Wnd: HWND; Callback: TFormCallback; Id: NativeUInt): BOOL;
  stdcall; external 'comctl32.dll' name 'RemoveWindowSubclass';
function NextFormMessage(Wnd: HWND; Msg: UINT; W: WPARAM; L: LPARAM): LRESULT;
  stdcall; external 'comctl32.dll' name 'DefSubclassProc';

type
  TGraphicsStartup = record
    Version: Cardinal;
    Callback: Pointer;
    NoThread, NoCodecs: BOOL;
  end;
  TDpiForWindow = function(W: HWND): UINT; stdcall;

function GdiplusStartup(out Token: NativeUInt; var Input: TGraphicsStartup; Output: Pointer): Integer;
  stdcall; external 'gdiplus.dll';
procedure GdiplusShutdown(Token: NativeUInt); stdcall; external 'gdiplus.dll';
function GdipCreateFromHDC(DC: HDC; out Context: Pointer): Integer; stdcall; external 'gdiplus.dll';
function GdipDeleteGraphics(Context: Pointer): Integer; stdcall; external 'gdiplus.dll';
function GdipSetSmoothingMode(Context: Pointer; Mode: Integer): Integer; stdcall; external 'gdiplus.dll';
function GdipCreateSolidFill(Argb: Cardinal; out Brush: Pointer): Integer; stdcall; external 'gdiplus.dll';
function GdipDeleteBrush(Brush: Pointer): Integer; stdcall; external 'gdiplus.dll';
function GdipFillEllipse(Context, Brush: Pointer; X, Y, W, H: Single): Integer; stdcall; external 'gdiplus.dll';

function LightSlot(Panel: TWinControl; Units: Integer = 20): Integer;
var
  WindowDpi: TDpiForWindow;
  Dpi: Integer;
begin
  WindowDpi := TDpiForWindow(GetProcAddress(GetModuleHandle('user32.dll'), 'GetDpiForWindow'));
  Dpi := 0;
  if Assigned(WindowDpi) then Dpi := WindowDpi(Panel.Handle);
  if Dpi <= 0 then Dpi := Screen.PixelsPerInch;
  Result := MulDiv(Units, Dpi, 96);
end;

destructor TTitlePanel.Destroy;
begin
  if GraphicsToken <> 0 then GdiplusShutdown(GraphicsToken);
  inherited;
end;

procedure TTitleLight.Paint;
var
  Startup: TGraphicsStartup;
  Panel: TTitlePanel;
  Context, Fill: Pointer;
  Tint, Argb: Cardinal;
  Face: TRect;
  Diameter: Integer;
begin
  if not (Parent is TTitlePanel) then Exit;
  Panel := TTitlePanel(Parent);
  // Only the local glyph is drawn here. VCL Align owns the entire row.
  Diameter := MulDiv(Width, 12, 20);
  if Diameter > Height then Diameter := Height;
  if Diameter <= 0 then Exit;
  Face := ClientRect;
  Face.Left := (Width - Diameter) div 2;
  Face.Top := (Height - Diameter) div 2;
  Face.Right := Face.Left + Diameter;
  Face.Bottom := Face.Top + Diameter;
  Tint := ColorToRGB(Font.Color);
  if not Enabled then Tint := $969696
  else if PressValid and MouseCapture then Tint := (Tint and $FEFEFE) shr 1;
  Argb := Cardinal($FF000000) or ((Tint and $FF) shl 16) or
    (Tint and $FF00) or ((Tint shr 16) and $FF);
  if Panel.GraphicsToken = 0 then begin
    FillChar(Startup, SizeOf(Startup), 0);
    Startup.Version := 1;
    if GdiplusStartup(Panel.GraphicsToken, Startup, nil) <> 0 then Panel.GraphicsToken := 0;
  end;
  if (Panel.GraphicsToken <> 0) and (GdipCreateFromHDC(Canvas.Handle, Context) = 0) then
    try
      GdipSetSmoothingMode(Context, 4);
      if GdipCreateSolidFill(Argb, Fill) = 0 then
        try
          if GdipFillEllipse(Context, Fill, Face.Left, Face.Top, Diameter, Diameter) = 0 then Exit;
        finally
          GdipDeleteBrush(Fill);
        end;
    finally
      GdipDeleteGraphics(Context);
    end;
  Canvas.Brush.Color := TColor(Tint);
  Canvas.Pen.Style := psClear;
  Canvas.Ellipse(Face.Left, Face.Top, Face.Right, Face.Bottom);
end;

procedure TDragTitle.CancelInput;
var
  I: Integer;
begin
  for I := 0 to High(FSource) do
    if (FLight[I] <> nil) and TTitleLight(FLight[I]).PressValid then begin
      TTitleLight(FLight[I]).PressValid := False;
      if TTitleLight(FLight[I]).MouseCapture then FLight[I].Invalidate;
    end;
end;

function FormMessage(Wnd: HWND; Msg: UINT; W: WPARAM; L: LPARAM;
  Id, Data: NativeUInt): LRESULT; stdcall;
var
  Title: TDragTitle;
begin
  Title := TDragTitle(Data);
  case Msg of
    // Menu, move and style transitions can finish before the skin sends its next layout event.
    WM_ACTIVATE: if LoWord(W) = WA_INACTIVE then Title.CancelInput;
    WM_ACTIVATEAPP: if W = 0 then Title.CancelInput;
    WM_KEYDOWN, WM_SYSKEYDOWN: if W = VK_ESCAPE then Title.CancelInput;
    WM_ENTERMENULOOP, WM_ENTERSIZEMOVE, WM_THEMECHANGED, WM_SYSCOLORCHANGE,
    WM_SETTINGCHANGE, WM_STYLECHANGED, WM_ENABLE, WM_SHOWWINDOW, WM_CANCELMODE,
    // Some Delphi/LCL headers predate DPI and DWM notifications.
    WM_DISPLAYCHANGE, $02E0 {DPI}, $031E {composition}, $0320 {accent},
    WM_CLOSE, WM_MOVE, WM_SIZE: Title.CancelInput;
    WM_WINDOWPOSCHANGED:
      // A programmatic move need not enter a move loop. Some skins also
      // consume this message before USER32 can send WM_MOVE or WM_SIZE.
      if (L <> 0) and (((PWindowPos(L)^.flags and (SWP_HIDEWINDOW or SWP_SHOWWINDOW)) <> 0) or
         ((PWindowPos(L)^.flags and (SWP_NOMOVE or SWP_NOSIZE)) <> (SWP_NOMOVE or SWP_NOSIZE))) then
        Title.CancelInput;
    WM_NCDESTROY: Title.Unwatch;
  end;
  // The original handler can synchronously free the entire form.
  Result := NextFormMessage(Wnd, Msg, W, L);
end;

procedure TDragTitle.Unwatch;
var
  H: HWND;
begin
  CancelInput;
  for H in FContainers do DropFormWatch(H, @FormMessage, NativeUInt(Self));
  SetLength(FContainers, 0);
  if FWindow <> 0 then DropFormWatch(FWindow, @FormMessage, NativeUInt(Self));
  FWindow := 0;
end;

function TDragTitle.SameContainers(CheckInput: Boolean): Boolean;
var
  Part: TWinControl;
  I: Integer;
begin
  Result := False;
  Part := FGroup;
  for I := 0 to High(FContainers) do begin
    if (Part = nil) or not Part.HandleAllocated or (Part.Handle <> FContainers[I]) then Exit;
    if CheckInput and (not Part.Enabled or not Part.Visible or
       not IsWindowEnabled(Part.Handle) or not IsWindowVisible(Part.Handle)) then Exit;
    Part := Part.Parent;
  end;
  Result := (Part <> nil) and (Part = Owner) and Part.HandleAllocated and
    (Part.Handle = FWindow) and (not CheckInput or (Part.Enabled and Part.Visible));
end;

function TDragTitle.InputAllowed: Boolean;
begin
  Result := (FWindow <> 0) and not IsIconic(FWindow) and IsWindowVisible(FWindow) and
    IsWindowEnabled(FWindow) and SameContainers(True);
end;

function TDragTitle.WatchForm: Boolean;
var
  Form: TCustomForm;
  Part: TWinControl;
  N: Integer;
begin
  Result := False;
  if not (Owner is TCustomForm) or (csDestroying in ComponentState) then Exit;
  Form := TCustomForm(Owner);
  if not Form.HandleAllocated or (csDestroying in Form.ComponentState) then Exit;
  if SameContainers(False) then begin Result := True; Exit; end;
  // A skin can reparent a live bar without recreating the form. Track
  // its actual container chain on attachment and handle recreation.
  Unwatch;
  if not AddFormWatch(Form.Handle, @FormMessage, NativeUInt(Self), NativeUInt(Self)) then Exit;
  FWindow := Form.Handle;
  try
    Part := FGroup;
    while Part <> Form do begin
      if (Part = nil) or not Part.HandleAllocated then Exit;
      N := Length(FContainers);
      SetLength(FContainers, N + 1);
      FContainers[N] := Part.Handle;
      if not AddFormWatch(Part.Handle, @FormMessage, NativeUInt(Self), NativeUInt(Self)) then Exit;
      Part := Part.Parent;
    end;
    Result := True;
  finally
    if not Result then Unwatch;
  end;
end;

procedure TTitlePanel.CreateWnd;
begin
  inherited;
  // A form can recreate all its HWNDs without changing any VCL objects.
  if Owner is TDragTitle then TDragTitle(Owner).WatchForm;
end;

procedure TTitleLight.WndProc(var Message: TLightMessage);
var
  Previous: TTitleLight;
begin
  case Message.Msg of
    WM_LBUTTONDOWN, WM_LBUTTONDBLCLK:
      PressValid := (Owner is TDragTitle) and TDragTitle(Owner).InputAllowed;
    WM_LBUTTONUP:
      begin
        // Let the native button finish capture and reset its appearance.
        // A synchronous close may free the form, so only restore thread state.
        Previous := ReleasingLight;
        ReleasingLight := Self;
        try
          inherited WndProc(Message);
        finally
          ReleasingLight := Previous;
        end;
        Exit;
      end;
  end;
  inherited WndProc(Message);
end;

function SpansParentLayout(Bar: TWinControl): Boolean;
var
  Space: TRect;
begin
  // Ask the parent for its alignment area, including any skin insets.
  // This is a width check only. The group is always placed by Align.
  Space := Bar.Parent.ClientRect;
  TLayoutAccess(Bar.Parent).AdjustClientRect(Space);
  Result := (Bar.Width > 0) and (Bar.Width = Space.Width);
end;

function PhysicalLeft(Container: TWinControl): TAlign;
begin
  Result := alLeft;
  if Container.HandleAllocated and
     ((GetWindowLong(Container.Handle, GWL_EXSTYLE) and WS_EX_LAYOUTRTL) <> 0) then
    Result := alRight;
end;

procedure TTitlePanel.AdjustClientRect(var Rect: TRect);
begin
  inherited AdjustClientRect(Rect);
  if PhysicalLeft(Self) = alRight then
    Dec(Rect.Right, Inset)
  else
    Inc(Rect.Left, Inset);
end;

function SameClick(A, B: TNotifyEvent): Boolean;
begin
  Result := Assigned(A) and (TMethod(A).Code = TMethod(B).Code) and
    (TMethod(A).Data = TMethod(B).Data);
end;

function IndependentClick(Button: TGraphicControl): Boolean;
var
  Group: PPropInfo;
begin
  Result := False;
  if (TGraphicAccess(Button).Action <> nil) or not Assigned(TGraphicAccess(Button).OnClick) then Exit;
  if Button is TSpeedButton then begin
    Result := TSpeedButton(Button).GroupIndex = 0;
    Exit;
  end;
  // Skinned graphic buttons need not descend from the standard speed button.
  Group := GetPropInfo(Button.ClassInfo, 'GroupIndex');
  if Group <> nil then begin
    if GetPropInfo(Button.ClassInfo, 'GroupIndex', [tkInteger]) = nil then Exit;
    if GetOrdProp(Button, Group) <> 0 then Exit;
  end;
  Result := GetPropInfo(Button.ClassInfo, 'OnClick', [tkMethod]) <> nil;
end;

function TDragTitle.AttachHandlers(CloseClick, MinClick, MaxClick: TNotifyEvent): Boolean;
var
  Found: array[0..2] of TGraphicControl;
  Ambiguous: Boolean;
  procedure Search(Container: TWinControl);
  var
    I, J, Role: Integer;
    Bar: TWinControl;
    Drag: PPropInfo;
    Button: TGraphicAccess;
  begin
    for I := 0 to Container.ControlCount - 1 do begin
      if not (Container.Controls[I] is TWinControl) then Continue;
      Bar := TWinControl(Container.Controls[I]);
      if (csDestroying in Bar.ComponentState) or not Bar.Visible then Continue;
      if Bar.Align = alClient then begin
        Search(Bar);
        Continue;
      end;
      if not (Bar.Align in [alTop, alNone]) then Continue;
      Drag := GetPropInfo(Bar.ClassInfo, 'DraggedControl', [tkClass]);
      if (Drag = nil) or (GetObjectProp(Bar, Drag) <> Owner) then Continue;
      for J := 0 to Bar.ControlCount - 1 do begin
        if not (Bar.Controls[J] is TGraphicControl) then Continue;
        Button := TGraphicAccess(Bar.Controls[J]);
        if SameClick(Button.OnClick, CloseClick) then Role := 0
        else if SameClick(Button.OnClick, MinClick) then Role := 1
        else if SameClick(Button.OnClick, MaxClick) then Role := 2
        else Continue;
        if Found[Role] <> nil then Ambiguous := True;
        Found[Role] := Button;
      end;
    end;
  end;
begin
  Result := False;
  if FBusy then Exit;
  Found[0] := nil;
  Found[1] := nil;
  Found[2] := nil;
  Ambiguous := False;
  if (Owner is TCustomForm) and not (csDestroying in Owner.ComponentState) and
     Assigned(CloseClick) and not SameClick(CloseClick, MinClick) and
     not SameClick(CloseClick, MaxClick) and not SameClick(MinClick, MaxClick) then
    Search(TCustomForm(Owner));
  if Ambiguous or (Found[0] = nil) or (Assigned(MinClick) and (Found[1] = nil)) or
     (Assigned(MaxClick) and (Found[2] = nil)) then begin
    Detach;
    Exit;
  end;
  Result := Attach(Found[0].Parent, Found[0], Found[1], nil, Found[2]);
end;

function TDragTitle.Eligible(Bar: TWinControl; CloseButton, MinButton, MaxButton: TGraphicControl): Boolean;
var
  Form: TCustomForm;
  I, Fills: Integer;
  Child, Part: TControl;
  Drag: PPropInfo;
  Edge: TAlign;
  function Command(Button: TGraphicControl): Boolean;
  begin
    Result := (Button <> nil) and (Button.Parent = Bar) and
      (Button.Align in [alLeft, alRight]) and (Button.Align <> Edge) and
      (Button.Width > 0) and not (csDestroying in Button.ComponentState) and
      (Assigned(FDispatch) or IndependentClick(Button));
  end;
begin
  Result := False;
  if (Bar = nil) or (Bar.Parent = nil) or (csDestroying in Bar.ComponentState) or
     not Bar.Visible or (CloseButton = MinButton) or (CloseButton = MaxButton) or
     ((MinButton <> nil) and (MinButton = MaxButton)) then Exit;
  Form := GetParentForm(Bar);
  if (Form = nil) or (Form <> Owner) or (TForm(Form).BorderStyle <> bsNone) or
     (csDestroying in Form.ComponentState) then Exit;
  // Alignment establishes placement, not which form a skin will move.
  // Recheck the published target at dispatch even before a skin refresh.
  Drag := GetPropInfo(Bar.ClassInfo, 'DraggedControl', [tkClass]);
  if (Drag <> nil) and (GetObjectProp(Bar, Drag) <> Form) then Exit;
  if Bar.Align <> alTop then begin
    // DraggedControl establishes ownership, not full-width layout. A skin
    // can retain the target when moving the bar into a partial panel.
    if (Bar.Align <> alNone) or (Drag = nil) or
       not SpansParentLayout(Bar) then Exit;
  end;
  Part := Bar;
  while Part <> Form do begin
    if not Part.Visible or (Part.Parent = nil) or
       ((Part <> Bar) and (Part.Align <> alClient)) then Exit;
    for I := 0 to Part.Parent.ControlCount - 1 do begin
      Child := Part.Parent.Controls[I];
      if (Child = Part) or not Child.Visible then Continue;
      if (Child.Align = alTop) or ((Part.Align <> alTop) and
         (Child.Align in [alLeft, alRight, alClient])) then Exit;
    end;
    Part := Part.Parent;
  end;
  Bar.HandleNeeded;
  Edge := PhysicalLeft(Bar);
  if not Command(CloseButton) or ((MinButton <> nil) and not Command(MinButton)) or
     ((MaxButton <> nil) and not Command(MaxButton)) then Exit;
  Fills := 0;
  for I := 0 to Bar.ControlCount - 1 do begin
    Child := Bar.Controls[I];
    if (Child = FGroup) or (Child = CloseButton) or (Child = MinButton) or (Child = MaxButton) then Continue;
    if Child.Align = alClient then Inc(Fills)
    else if not (Child.Align in [alLeft, alRight]) or (Child.Align = Edge) then Exit;
  end;
  Result := Fills <= 1;
end;

function TDragTitle.SetCommandEnabled(Source: TGraphicControl; Value: Boolean): Boolean;
var
  I: Integer;
begin
  Result := False;
  if FBusy or not FMounted or (Source = nil) or (FBar = nil) or
     (FGroup = nil) or (FGroup.Parent <> FBar) then Exit;
  for I := 0 to High(FSource) do begin
    if FSource[I] <> Source then Continue;
    if (Source.Parent <> FBar) or (FLight[I] = nil) or
       (FLight[I].Parent <> FGroup) then Exit;
    // Enabled on the suppressed source cannot tell us the command state.
    // Remember the host's value for invocation, skin refresh and detach.
    FBusy := True;
    try
      if FEnabled[I] <> Value then TTitleLight(FLight[I]).PressValid := False;
      FEnabled[I] := Value;
      FLight[I].Enabled := Value and FVisible[I];
      if Source.Visible then Source.Visible := False;
      if Source.Enabled then Source.Enabled := False;
      Result := True;
    finally
      FBusy := False;
    end;
    Exit;
  end;
end;

function TDragTitle.SetCommandVisible(Source: TGraphicControl; Value: Boolean): Boolean;
var
  I: Integer;
begin
  Result := False;
  if FBusy or not FMounted or (Source = nil) then Exit;
  for I := 0 to High(FSource) do
    if FSource[I] = Source then begin
      if FVisible[I] = Value then begin Result := True; Exit; end;
      // Changing one slot can move the other light under a held pointer.
      // Reuse both controls and publish the new layout in one alignment pass.
      if not Assigned(FDispatch) and
         (not SameClick(TGraphicAccess(FSource[0]).OnClick, FClick[0]) or
          ((FSource[1] <> nil) and not SameClick(TGraphicAccess(FSource[1]).OnClick, FClick[1])) or
          ((FSource[2] <> nil) and not SameClick(TGraphicAccess(FSource[2]).OnClick, FClick[2]))) then begin
        Detach;
        Exit;
      end;
      FVisible[I] := Value;
      Result := Attach(FBar, FSource[0], FSource[1], FDispatch, FSource[2]);
      Exit;
    end;
end;

procedure TDragTitle.Invoke(Sender: TObject);
var
  I: Integer;
  Handler: TNotifyEvent;
begin
  // A click can arrive before the host publishes its new skin. Do not
  // modify the layout or create a new handle while routing that click.
  if FBusy or not FMounted or (Sender = nil) or (FBar = nil) or (FGroup = nil) or
     not InputAllowed or (FGroup.Parent <> FBar) or (FGroup.Align <> PhysicalLeft(FBar)) or
     not Eligible(FBar, FSource[0], FSource[1], FSource[2]) then Exit;
  for I := 0 to High(FSource) do
    if (Sender = FLight[I]) and (FSource[I] <> nil) and FVisible[I] and FEnabled[I] and
       not FSource[I].Visible and not FSource[I].Enabled and
       (FLight[I].Parent = FGroup) and FLight[I].Enabled and FLight[I].Visible then begin
      if (ReleasingLight = Sender) and not TTitleLight(Sender).PressValid then Exit;
      // The original handler is allowed to destroy the form synchronously.
      if Assigned(FDispatch) then FDispatch(FSource[I])
      else begin
        Handler := TGraphicAccess(FSource[I]).OnClick;
        if not SameClick(Handler, FClick[I]) then Exit;
        TGraphicAccess(FSource[I]).Click;
      end;
      Exit;
    end;
end;

function TDragTitle.Place: Boolean;
const
  Colors: array[0..2] of TColor = ($00575FFF, $002EBDFF, $0040C828);
var
  I, Total, Slot: Integer;
  Leading: TAlign;
begin
  Result := False;
  if FGroup = nil then begin
    FGroup := TTitlePanel.Create(Self);
    FGroup.Caption := '';
    FGroup.BevelOuter := bvNone;
    FGroup.TabStop := False;
    FGroup.ParentColor := True;
    FGroup.ParentBackground := True;
    FGroup.Parent := FBar;
  end;
  if FGroup.Parent <> FBar then Exit;
  FGroup.HandleNeeded;
  FGroup.Align := PhysicalLeft(FBar);
  Total := 0;
  Slot := LightSlot(FGroup);
  TTitlePanel(FGroup).Inset := LightSlot(FGroup, 8);
  Leading := PhysicalLeft(FGroup);
  for I := 0 to High(FSource) do begin
    if FSource[I] = nil then Continue;
    if FVisible[I] then Inc(Total, Slot);
    if FLight[I] = nil then begin
      // A skin may delete a light independently. The binding owns all
      // controls so retiring the group cannot destroy that light twice.
      FLight[I] := TTitleLight.Create(Self);
      FLight[I].Flat := True;
      FLight[I].OnClick := Invoke;
      FLight[I].Parent := FGroup;
    end;
    if FLight[I].Parent <> FGroup then Exit;
    // Align the two outside roles at opposite edges. The remaining
    // role fills exactly one slot, independent of insertion order.
    if (I = 0) and (FVisible[1] or FVisible[2]) then
      FLight[I].Align := Leading
    else if (I = 2) and FVisible[1] then begin
      if Leading = alLeft then FLight[I].Align := alRight
      else FLight[I].Align := alLeft;
    end else
      FLight[I].Align := alClient;
    FLight[I].Width := Slot;
    FLight[I].Hint := FSource[I].Hint;
    FLight[I].ShowHint := FSource[I].ShowHint;
    FLight[I].Font.Color := Colors[I];
    FLight[I].Enabled := FEnabled[I] and FVisible[I];
    FLight[I].Visible := FVisible[I];
  end;
  if Total > 0 then FGroup.Width := Total + TTitlePanel(FGroup).Inset;
  FGroup.Visible := Total > 0;
  Result := True;
end;

function TDragTitle.Commit: Boolean;
var I: Integer;
begin
  Result := False;
  if (FBar = nil) or (FGroup = nil) or (FSource[0] = nil) or
     (FGroup.Align <> PhysicalLeft(FBar)) or (FGroup.Parent <> FBar) or
     (FGroup.Visible <> (FVisible[0] or FVisible[1] or FVisible[2])) or
     (FGroup.Visible and ((FGroup.Width <= 0) or (FGroup.Height <= 0))) then Exit;
  for I := 0 to High(FSource) do
    if (FSource[I] <> nil) and ((FLight[I] = nil) or (FLight[I].Visible <> FVisible[I]) or
       (FVisible[I] and ((FLight[I].Width <> LightSlot(FGroup)) or (FLight[I].Height <= 0))) or
       (FLight[I].Parent <> FGroup) or (FSource[I].Parent <> FBar)) then Exit;
  if not WatchForm then Exit;
  FMounted := True;
  for I := 0 to High(FSource) do
    if FSource[I] <> nil then begin
      FSource[I].Visible := False;
      FSource[I].Enabled := False;
      if FSource[I].Visible or FSource[I].Enabled then Exit;
    end;
  Result := True;
end;

procedure TDragTitle.ReleaseRow;
var
  I: Integer;
  Group: TPanel;
  Button: TSpeedButton;
begin
  Unwatch;
  for I := 0 to High(FSource) do begin
    if FSource[I] <> nil then begin
      FSource[I].RemoveFreeNotification(Self);
      if FMounted and not (csDestroying in FSource[I].ComponentState) then begin
        FSource[I].Enabled := FEnabled[I];
        FSource[I].Visible := FVisible[I];
      end;
      FSource[I] := nil;
    end;
    FVisible[I] := False;
    FClick[I] := nil;
    Button := FLight[I];
    FLight[I] := nil;
    Button.Free;
  end;
  FMounted := False;
  FDispatch := nil;
  if FBar <> nil then FBar.RemoveFreeNotification(Self);
  FBar := nil;
  Group := FGroup;
  FGroup := nil;
  Group.Free;
end;

function TDragTitle.Attach(Bar: TWinControl; CloseButton, MinButton: TGraphicControl;
  Dispatch: TNotifyEvent; MaxButton: TGraphicControl): Boolean;
var
  I: Integer;
begin
  Result := False;
  if FBusy then Exit;
  FBusy := True;
  try
    CancelInput;
    if (FBar <> Bar) or (FSource[0] <> CloseButton) or (FSource[1] <> MinButton) or
       (FSource[2] <> MaxButton) then
      ReleaseRow;
    FDispatch := Dispatch;
    if not Eligible(Bar, CloseButton, MinButton, MaxButton) then begin
      ReleaseRow;
      Exit;
    end;
    try
      if not FMounted then begin
        FBar := Bar;
        Bar.FreeNotification(Self);
        FSource[0] := CloseButton;
        FSource[1] := MinButton;
        FSource[2] := MaxButton;
        for I := 0 to High(FSource) do
          if FSource[I] <> nil then begin
            FSource[I].FreeNotification(Self);
            FEnabled[I] := FSource[I].Enabled;
            FVisible[I] := FSource[I].Visible;
          end;
      end;
      for I := 0 to High(FSource) do
        if not Assigned(FDispatch) and (FSource[I] <> nil) then
          FClick[I] := TGraphicAccess(FSource[I]).OnClick
        else FClick[I] := nil;
      Bar.DisableAlign;
      try
        if not Place then Exit;
      finally
        if FBar <> nil then Bar.EnableAlign;
      end;
      // Original commands remain live through the native layout pass.
      if FGroup <> nil then FGroup.Realign;
      Result := Commit;
    finally
      if not Result then ReleaseRow;
    end;
  finally
    FBusy := False;
  end;
end;

procedure TDragTitle.Detach;
begin
  if FBusy then Exit;
  FBusy := True;
  try
    ReleaseRow;
  finally
    FBusy := False;
  end;
end;

procedure TDragTitle.Notification(AComponent: TComponent; Operation: TOperation);
var
  I: Integer;
  Lost: Boolean;
begin
  inherited;
  if Operation <> opRemove then Exit;
  Lost := False;
  if AComponent = FBar then begin FBar := nil; Lost := True; end;
  if AComponent = FGroup then begin FGroup := nil; Lost := True; end;
  for I := 0 to High(FSource) do begin
    if AComponent = FSource[I] then begin FSource[I] := nil; Lost := True; end;
    if AComponent = FLight[I] then begin FLight[I] := nil; Lost := True; end;
  end;
  if Lost then Detach;
end;

destructor TDragTitle.Destroy;
begin
  Detach;
  inherited;
end;

end.
