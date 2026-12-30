// Test only. Exercise a reversed Close/Maximize pair and an independent
// close-only tool. All measurements are assertions after framework layout.
c::Button maxSource{nullptr}, toolClose{nullptr};
c::Border maxVisibility{nullptr};
c::StackPanel toolControls{nullptr}, toolStrip{nullptr};
c::Grid toolRoot{nullptr};
unsigned toolFrame{};
bool beforeToolLoad{};

void ToolState(char const* phase, c::Button const& help) {
 std::ofstream log("owned-frame.log",std::ios::app);
 log<<phase<<" visible="<<IsWindowVisible(childHwnd)<<" loaded="<<toolRoot.IsLoaded()
    <<" windowWidth="<<toolRoot.ActualWidth()<<" count="<<(toolStrip?toolStrip.Children().Size():0)
    <<" stripWidth="<<(toolStrip?toolStrip.ActualWidth():0)
    <<" originalCollapsed="<<(toolControls.Visibility()==x::Visibility::Collapsed)
    <<" originalEnabled="<<toolClose.IsEnabled()<<" help="<<help.IsEnabled()
    <<" helpWidth="<<help.ActualWidth()<<" helpColumn="<<c::Grid::GetColumn(help);
 if(toolStrip && toolStrip.IsLoaded() && toolStrip.Parent())
  log<<" left="<<toolStrip.TransformToVisual(toolRoot).TransformPoint({0,0}).X;
 log<<std::endl;
}

DWORD OpenCustomTool(HWND owner) {
 childWindow=x::Window();
 childWindow.ExtendsContentIntoTitleBar(true);
 childWindow.Title(L"Close only");
 toolRoot=c::Grid();
 c::RowDefinition first; first.Height({44,x::GridUnitType::Pixel});
 toolRoot.RowDefinitions().Append(first);
 toolRoot.RowDefinitions().Append(c::RowDefinition());
 c::Grid header; header.Name(L"PART_TitleBar");
 for(auto unit:{x::GridUnitType::Auto,x::GridUnitType::Star,x::GridUnitType::Auto}) {
  c::ColumnDefinition column; column.Width({1,unit}); header.ColumnDefinitions().Append(column);
 }
 c::Button help; help.Content(winrt::box_value(L"Help"));
 help.Click([this](auto const&,auto const&){++actionClicks;});
 header.Children().Append(help);
 c::Border drag; drag.Name(L"PART_CaptionDrag"); c::Grid::SetColumn(drag,1);
 drag.Background(x::Media::SolidColorBrush({0,0,0,0}));
 header.Children().Append(drag);
 toolControls=c::StackPanel(); toolControls.Name(L"PART_WindowControls");
 toolControls.Orientation(c::Orientation::Horizontal);
 toolClose=c::Button(); toolClose.Name(L"CloseButton"); toolClose.Content(winrt::box_value(L"Close"));
 toolClose.Click([this](auto const&,auto const&){childWindow.Close();});
 toolControls.Children().Append(toolClose);
 c::Grid::SetColumn(toolControls,2); header.Children().Append(toolControls);
 toolRoot.Children().Append(header);
 childWindow.Content(toolRoot);
 childWindow.SetTitleBar(drag);
 winrt::check_hresult(childWindow.as<IWindowNative>()->get_WindowHandle(&childHwnd));
 SetWindowLongPtr(childHwnd,GWLP_HWNDPARENT,LONG_PTR(owner));
 auto presenter=childWindow.AppWindow().Presenter().as<winrt::Microsoft::UI::Windowing::OverlappedPresenter>();
 presenter.IsMinimizable(false); presenter.IsMaximizable(false);
 presenter.SetBorderAndTitleBar(true,false);
 childWindow.AppWindow().Closing([this](auto const&,auto const& e){
  if(!exitTest) {++vetoed; e.Cancel(true);}
 });
 auto attach=reinterpret_cast<styler::AdapterAttachV1>(GetProcAddress(testAdapter,"MacdowsTitleLayoutAttachV1"));
 styler::AdapterContextV1 context;
 context.window=childHwnd; context.owner=owner; context.adapterId=266;
 if(!attach || GetWindow(childHwnd,GW_OWNER)!=owner) return ERROR_INVALID_WINDOW_HANDLE;
 if(auto result=attach(&context)) return result;
 for(auto item:header.Children()) {
  auto group=item.try_as<c::StackPanel>();
  if(group && group!=toolControls) toolStrip=group;
 }
 const auto before=SendMessageW(childHwnd,styler::QueryMessage(),0,0);
 std::ofstream("owned-frame.log",std::ios::app)<<"before activation loaded="<<header.IsLoaded()
   <<" parent="<<bool(header.Parent())<<" acknowledged="<<(before==styler::Acknowledged)<<std::endl;
 if(before!=styler::Acknowledged) return ERROR_INVALID_STATE;
 renderingToken=x::Media::CompositionTarget::Rendering([this,help](auto const&,auto const&){
  // Rendering is shared by all windows on this thread. A parent restore
  // can run the callback before the owned window even has a loaded root.
  if(!toolRoot.IsLoaded() || !IsWindowVisible(childHwnd)) {
   if(!beforeToolLoad) ToolState("before-owned-render",help);
   beforeToolLoad=true;
   return;
  }
  x::Media::CompositionTarget::Rendering(renderingToken);
  ToolState("first-owned-render",help);
  toolFrame=1;
  if(toolStrip && toolStrip.Children().Size()==1 && toolStrip.ActualWidth()>0 &&
     std::abs(toolStrip.TransformToVisual(toolRoot).TransformPoint({0,0}).X)<1 &&
     toolControls.Visibility()==x::Visibility::Collapsed && !toolClose.IsEnabled() &&
     help.IsEnabled() && help.ActualWidth()>0 && c::Grid::GetColumn(help)==1) {
   toolFrame=2;
   InvokeDialog(help);
  }
 });
 childWindow.Activate();
 return 0;
}
LRESULT CustomCheck(HWND h, WPARAM op) {
 auto strip=StripInTitle();
 if(op==26) return strip && strip.Children().Size()==2 && ObserveTitle()==7 && maxSource &&
       !maxSource.IsEnabled() && maxSource.GetBindingExpression(x::UIElement::VisibilityProperty());
 if(op==27 || op==28) {
  auto visibility=op==27 ? x::Visibility::Collapsed : x::Visibility::Visible;
  maxVisibility.Visibility(visibility);
  return strip==pageLights && !customRestores && strip.Children().GetAt(1).Visibility()==visibility &&
      strip.Children().GetAt(0).Visibility()==x::Visibility::Visible && ObserveTitle()==7;
 }
 if(op==29) {
  auto green=strip.Children().GetAt(1).as<c::Button>();
  if(!green.IsEnabled()) return 0;
  InvokeDialog(green);
  return 1;
 }
 if(op==30) return IsIconic(h) ? -1 : IsZoomed(h) ? 1 : 0;
 if(op==31) return OpenCustomTool(h);
 if(op==32) return toolFrame==2 && !actionClicks ? 0 : toolFrame;
 if(op==33) {
  if(!toolStrip || actionClicks!=1 || originalClicks!=0) return 0;
  InvokeDialog(toolStrip.Children().GetAt(0).as<c::Button>());
  return 1;
 }
 if(op==34) return vetoed && IsWindow(childHwnd) && !toolClose.IsEnabled() && ObserveTitle()==7 ? vetoed : 0;
 if(op==35) {
  auto result=SendMessage(childHwnd,styler::DetachMessage(),WPARAM(h),0);
  bool ok=result==styler::Acknowledged && toolClose.IsEnabled() &&
      toolControls.Visibility()==x::Visibility::Visible && !toolStrip.Parent() && ObserveTitle()==7;
  exitTest=true;
  childWindow.Close();
  return ok;
 }
 if(op==36) return !strip && maxSource.IsEnabled() && maxSource.GetBindingExpression(x::UIElement::VisibilityProperty());
 if(op==37 || op==38) maxSource.Name(op==37 ? L"CloseButton" : L"HelpButton");
 if(op==39) return !IsWindow(childHwnd) && ObserveTitle()==7 && actionClicks==1 && !customRestores;
 return 0;
}

// Observe the first XAML render after each edit. The body deliberately
// retains its declared Grid.Row when the host removes that definition.
DWORD customFrameBefore{};
void CustomRows(HWND h, unsigned stage) {
 renderingToken=x::Media::CompositionTarget::Rendering([this,h,stage](auto const&,auto const&){
  x::Media::CompositionTarget::Rendering(renderingToken);
  try {
   auto body=root.Children().GetAt(1).as<c::TextBlock>();
   c::StackPanel controls{nullptr};
   for(auto child:title.Children())
    if(auto panel=child.try_as<c::StackPanel>();panel && panel.Name()==L"PART_WindowControls") controls=panel;
   auto check=[&](bool ok,char const* text){
    evidence<<(ok?"PASS ":"FAIL ")<<text<<std::endl;
    if(!ok) winrt::throw_hresult(E_FAIL);
   };
   check(!!controls,"original group present");
   if(stage==0) {
    customFrameBefore=GetWindowLongW(h,GWL_STYLE);
    evidence<<"system title before="<<std::hex<<customFrameBefore<<std::dec<<std::endl;
    check(!SendMessageW(h,WM_APP+40,10,0),"attach to separate title and body");
    pageLights=StripInTitle();
    check(pageLights && ObserveTitle()==7,"title acquired");
   } else {
    const bool busy=stage==2 || stage==4;
    auto red=pageLights.Children().GetAt(0).as<c::Button>();
    bool restored=controls.Visibility()==x::Visibility::Visible;
    for(auto child:controls.Children()) restored &= child.as<c::Button>().IsEnabled();
    auto bounds=red.TransformToVisual(root).TransformBounds({0,0,float(red.ActualWidth()),float(red.ActualHeight())});
    evidence<<"stage="<<stage<<" rows="<<root.RowDefinitions().Size()<<" declared="<<c::Grid::GetRow(body)
            <<" original="<<restored<<" collapsed="<<(pageLights.Visibility()==x::Visibility::Collapsed)
            <<" left="<<bounds.X<<" width="<<bounds.Width<<std::endl;
    check(StripInTitle()==pageLights && body.Text()==L"WinUI 3 original layout fixture","same lights and body");
    if(busy) check(restored && pageLights.Visibility()==x::Visibility::Collapsed && !red.IsEnabled(),
                   "restore original controls before overlapped render");
    else check(ObserveTitle()==7 && pageLights.Visibility()==x::Visibility::Visible && red.IsEnabled() &&
               std::abs(bounds.Width-20)<.5 && std::abs(bounds.X-8)<.5,"red at physical left on first render");
   }
   if((customFrameBefore&WS_CAPTION)==WS_CAPTION) {
    const bool active=stage!=2 && stage!=4;
    check(NativeTitleState(h,active),"system title follows row availability");
    check((DWORD(GetWindowLongW(h,GWL_STYLE))^customFrameBefore)==(active?DWORD(WS_DLGFRAME):0u),
          "system title preserves unrelated styles");
   }
   if(stage==5) {
    check(SendMessageW(h,styler::DetachMessage(),WPARAM(h),0)==styler::Acknowledged &&
          !StripInTitle() && !ObserveTitle(),"original controls after detach");
    if((customFrameBefore&WS_CAPTION)==WS_CAPTION)
     check(NativeTitleState(h,false) && DWORD(GetWindowLongW(h,GWL_STYLE))==customFrameBefore,
           "original system title restored");
    // A skin may bind the exact value already forced by the adapter.
    // No property-changed callback is guaranteed for such a handoff.
    auto close=controls.Children().GetAt(0).as<c::Button>();
    c::Button model;
    auto enabled=c::Control::IsEnabledProperty();
    auto visible=x::UIElement::VisibilityProperty();
    auto bind=[&](bool unchanged){
     model.IsEnabled(!unchanged);
     model.Visibility(unchanged ? x::Visibility::Collapsed : x::Visibility::Visible);
     x::Data::Binding available,shown;
     available.Source(model); available.Path(x::PropertyPath(L"IsEnabled"));
     shown.Source(model); shown.Path(x::PropertyPath(L"Visibility"));
     x::Data::BindingOperations::SetBinding(close,enabled,available);
     x::Data::BindingOperations::SetBinding(controls,visible,shown);
    };
    check(!SendMessageW(h,WM_APP+40,10,0),"reattach before same-value bindings");
    bind(true);
    check(close.GetBindingExpression(enabled) && controls.GetBindingExpression(visible),
          "same-value bindings installed");
    SendMessageW(h,styler::DetachMessage(),WPARAM(h),0);
    check(!StripInTitle() && close.GetBindingExpression(enabled) && controls.GetBindingExpression(visible) &&
          !close.IsEnabled() && controls.Visibility()==x::Visibility::Collapsed,
          "same-value bindings survive release");
    model.IsEnabled(true); model.Visibility(x::Visibility::Visible);
    check(close.IsEnabled() && controls.Visibility()==x::Visibility::Visible,"originals follow latest bound values");
    close.ClearValue(enabled); controls.ClearValue(visible);
    check(!SendMessageW(h,WM_APP+40,10,0),"reattach before live command binding");
    bind(false);
    check(!StripInTitle() && close.GetBindingExpression(enabled) && controls.GetBindingExpression(visible) &&
          close.IsEnabled() && controls.Visibility()==x::Visibility::Visible,
          "live binding returns title to host synchronously");
    close.ClearValue(enabled); controls.ClearValue(visible);
    title.FlowDirection(x::FlowDirection::LeftToRight);
    check(!SendMessageW(h,WM_APP+40,10,0),"reattach before visible group binding");
    c::Button action{nullptr};
    for(auto child:title.Children())
     if(auto button=child.try_as<c::Button>(); button && button.Name()==L"OriginalTitleAction") action=button;
    check(action && c::Grid::GetColumn(action)==1,"action occupies shifted column");
    model.Tag(winrt::box_value(1));
    x::Data::Binding column,shown;
    column.Source(model); column.Path(x::PropertyPath(L"Tag"));
    shown.Source(model); shown.Path(x::PropertyPath(L"Visibility"));
    x::Data::BindingOperations::SetBinding(action,c::Grid::ColumnProperty(),column);
    auto expression=action.GetBindingExpression(c::Grid::ColumnProperty());
    x::Data::BindingOperations::SetBinding(controls,visible,shown);
    check(!StripInTitle() && controls.GetBindingExpression(visible) && controls.Visibility()==x::Visibility::Visible &&
          close.IsEnabled() && expression && expression==action.GetBindingExpression(c::Grid::ColumnProperty()),
          "visible group returns title without replacing the business binding");
    model.Tag(winrt::box_value(0));
    check(c::Grid::GetColumn(action)==0 && action.IsEnabled(),"business button follows latest column");
    action.ClearValue(c::Grid::ColumnProperty()); controls.ClearValue(visible);
    root.RowDefinitions().Clear();
    check(SendMessageW(h,WM_APP+40,9,0)==ERROR_NOT_SUPPORTED && !ObserveTitle(),"reject implicit shared row");
    evidence<<"PASS custom rows lifecycle"<<std::endl;
    PostMessageW(h,WM_CLOSE,0,0);
    return;
   }
   using namespace winrt::Microsoft::UI::Dispatching;
   winrt::check_bool(window.DispatcherQueue().TryEnqueue(DispatcherQueuePriority::Low,[this,h,stage,body]{
    CustomRows(h,stage+1);
    if(stage==1) root.RowDefinitions().RemoveAtEnd();
    if(stage==2) {
     title.FlowDirection(x::FlowDirection::RightToLeft);
     root.RowDefinitions().Append(c::RowDefinition());
    }
    if(stage==3) c::Grid::SetRow(body,0);
    if(stage==4) c::Grid::SetRow(body,1);
    root.InvalidateMeasure();
   }));
  } catch(winrt::hresult_error const& e) {
   evidence<<"FAIL stage="<<stage<<" hr="<<std::hex<<e.code().value<<" "<<winrt::to_string(e.message())<<std::endl;
   PostMessageW(h,WM_CLOSE,0,0);
  }
 });
}
