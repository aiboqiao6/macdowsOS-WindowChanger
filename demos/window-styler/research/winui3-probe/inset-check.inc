// WinUI 3 title with two system insets and a two-column background.
// All point probes live in this isolated fixture.
struct InsetHeader {
 c::UserControl control;
 c::Grid row, drag;
 c::ColumnDefinition leading, commands, center, trailing;
 c::StackPanel left, group, right;
 c::TextBlock label;
 c::Button back, collection, account;
 struct Viewer {
  c::Grid background, panel, start, middle, end;
  c::TextBox name;
  struct Outer {
   c::Grid inner, padding;
   c::UserControl icon, content;
   c::ColumnDefinition iconColumn, mainColumn;
   c::RelativePanel search;
   x::Shapes::Rectangle overlay;
   c::TeachingTip tip{nullptr};
   bool searching{};
  };
  std::unique_ptr<Outer> outer;
 };
 std::unique_ptr<Viewer> viewer;
 std::unique_ptr<styler::InsetTitleLayout> split;
 bool edit;
 explicit InsetHeader(bool expanded) : edit(expanded) {
  control.Content(row);
  control.Height(48);
  row.Name(L"RootGrid");
  leading.Width({0,x::GridUnitType::Pixel}); trailing.Width({0,x::GridUnitType::Pixel});
  const bool outerMode=wcsstr(GetCommandLineW(),L"--outer-title")!=nullptr;
  if(outerMode || (expanded && wcsstr(GetCommandLineW(),L"--viewer-panel"))) {
   viewer=std::make_unique<Viewer>();
   auto& v=*viewer;
   if(outerMode) {
    v.outer=std::make_unique<Viewer::Outer>();
    auto& a=*v.outer;
    a.iconColumn.Width({1,x::GridUnitType::Auto});
    if(expanded) {
     a.icon.Padding({12,0,0,0});
     label.Text(L"Photos"); a.icon.Content(label);
     a.content.Content(a.inner);
     row.ColumnDefinitions().Append(a.iconColumn); row.ColumnDefinitions().Append(a.mainColumn);
     row.Children().Append(a.icon); row.Children().Append(a.content);
     c::Grid::SetColumn(a.icon,0); c::Grid::SetColumn(a.content,1);
    } else {
     a.searching=true;
     commands.Width({1,x::GridUnitType::Auto});
     for(auto col:{leading,a.iconColumn,center,commands,trailing}) row.ColumnDefinitions().Append(col);
     c::Grid::SetColumn(v.background,1); c::Grid::SetColumnSpan(v.background,3);
     c::Grid::SetColumn(a.icon,1); c::Grid::SetColumn(a.content,3);
     c::Grid::SetColumnSpan(a.overlay,5); c::Grid::SetColumnSpan(a.search,5);
     row.Children().Append(v.background); row.Children().Append(a.padding);
     row.Children().Append(a.icon); row.Children().Append(a.overlay);
     row.Children().Append(a.search); row.Children().Append(a.content);
     a.overlay.IsHitTestVisible(false); a.overlay.Visibility(x::Visibility::Collapsed);
     a.overlay.Fill(x::Media::SolidColorBrush({30,60,80,110}));
     a.search.Children().Append(v.name); v.name.Text(L"Local title"); v.name.Width(164);
     v.name.VerticalAlignment(x::VerticalAlignment::Center);
     c::RelativePanel::SetAlignHorizontalCenterWithPanel(v.name,true);
     left.Orientation(c::Orientation::Horizontal); right.Orientation(c::Orientation::Horizontal);
     back.Content(winrt::box_value(L"App")); collection.Content(winrt::box_value(L"Import"));
     account.Content(winrt::box_value(L"Settings"));
     drag.MinWidth(64); drag.Background(x::Media::SolidColorBrush({0,0,0,0}));
     left.Children().Append(back); left.Children().Append(drag); a.icon.Content(left);
     right.Children().Append(collection); right.Children().Append(account); a.content.Content(right);
     return;
    }
   }
   auto host=v.outer ? v.outer->inner : row;
   for(auto col:{leading,center,trailing}) host.ColumnDefinitions().Append(col);
   c::Grid::SetColumn(v.background,1);
   c::Grid::SetColumnSpan(v.panel,3);
   host.Children().Append(v.background); host.Children().Append(v.panel);
   // Stand-in for a private Panel. Its middle stays centered while the
   // host assigns drag only to the unused part of the start group.
   for(auto cell:{v.start,v.middle,v.end}) v.panel.Children().Append(cell);
   v.middle.HorizontalAlignment(x::HorizontalAlignment::Center);
   v.end.HorizontalAlignment(x::HorizontalAlignment::Right);
   v.start.HorizontalAlignment(x::HorizontalAlignment::Left);
   v.name.Text(L"Local title"); v.middle.Children().Append(v.name);
   v.name.VerticalAlignment(x::VerticalAlignment::Center);
   for(int i=0;i<3;++i) {
    c::ColumnDefinition col; col.Width({1,x::GridUnitType::Auto});
    v.start.ColumnDefinitions().Append(col);
   }
   back.Content(winrt::box_value(L"Back")); collection.Content(winrt::box_value(L"Edit"));
   account.Content(winrt::box_value(L"Open"));
   v.start.Children().Append(back); v.start.Children().Append(collection);
   c::Grid::SetColumn(collection,1);
   drag.MinWidth(64); drag.Background(x::Media::SolidColorBrush({0,0,0,0}));
   c::Grid::SetColumn(drag,2); v.start.Children().Append(drag);
   v.end.Children().Append(account);
   return;
  }
  commands.Width({1,x::GridUnitType::Auto});
  for(auto col:{leading,commands,center,trailing}) row.ColumnDefinitions().Append(col);
  drag.Name(L"ContentElementGrid");
  drag.Background(x::Media::SolidColorBrush({0,0,0,0}));
  c::Grid::SetColumn(drag,1); c::Grid::SetColumnSpan(drag,2);
  row.Children().Append(drag);
  left.Orientation(c::Orientation::Horizontal);
  left.HorizontalAlignment(x::HorizontalAlignment::Left);
  c::Grid::SetColumn(left,1);
  row.Children().Append(left);
  back.Name(L"BackButton"); back.Content(winrt::box_value(L"Back"));
  back.HorizontalAlignment(x::HorizontalAlignment::Left);
  if(!edit) {
   left.Name(L"LeftInteractiveStackPanel");
   left.Children().Append(back);
   return;
  }
  left.Name(L"LeftStackPanel");
  group.Name(L"LeftInteractiveStackPanel");
  group.HorizontalAlignment(x::HorizontalAlignment::Left);
  group.Orientation(c::Orientation::Horizontal);
  collection.Name(L"OpenCollectionButton");
  collection.Margin({4,2,4,2});
  collection.Content(winrt::box_value(L"Open"));
  group.Children().Append(back); group.Children().Append(collection);
  label.Name(L"TitleBarTitle"); label.Text(L"Local picture");
  label.HorizontalAlignment(x::HorizontalAlignment::Center);
  label.VerticalAlignment(x::VerticalAlignment::Center);
  left.Children().Append(group); left.Children().Append(label);
  right.Name(L"RightInteractiveStackPanel");
  right.HorizontalAlignment(x::HorizontalAlignment::Right);
  right.Orientation(c::Orientation::Horizontal);
  c::Grid::SetColumn(right,2);
  row.Children().Append(right);
  account.Content(winrt::box_value(L"Account"));
  right.Children().Append(account);
 }
};
std::unique_ptr<InsetHeader> inset, outgoingInset;
int insetClicks{};
bool insetFrame{};
c::StackPanel InsetStrip() {
 for(auto item:inset->row.Children()) {
  auto group=item.try_as<c::StackPanel>();
  if(group && group!=inset->right && group!=inset->left) return group;
 }
 return nullptr;
}
bool InsetOriginal(InsetHeader const& hdr) {
 auto cols=hdr.row.ColumnDefinitions();
 return hdr.control.Content()==hdr.row && cols.Size()==4 && cols.GetAt(0)==hdr.leading &&
  cols.GetAt(1)==hdr.commands && cols.GetAt(2)==hdr.center && cols.GetAt(3)==hdr.trailing &&
  hdr.row.Children().Size()==(hdr.edit ? 3u : 2u) && c::Grid::GetColumn(hdr.drag)==1 &&
  c::Grid::GetColumnSpan(hdr.drag)==2 && c::Grid::GetColumn(hdr.left)==1 &&
  (!hdr.edit || c::Grid::GetColumn(hdr.right)==2);
}
bool InsetSeparate(InsetHeader const& hdr) {
 auto cols=hdr.row.ColumnDefinitions();
 return hdr.split && hdr.control.Content()==hdr.row && cols.Size()==(hdr.edit ? 5u : 4u) &&
  cols.GetAt(0)==hdr.leading && cols.GetAt(1)==hdr.commands && cols.GetAt(2)==hdr.center &&
  cols.GetAt(cols.Size()-1)==hdr.trailing && hdr.row.Children().Size()==(hdr.edit ? 3u : 2u) &&
  c::Grid::GetColumn(hdr.drag)==2 && c::Grid::GetColumnSpan(hdr.drag)==1 &&
  c::Grid::GetColumn(hdr.left)==1 && (!hdr.edit || c::Grid::GetColumn(hdr.right)==3);
}
void InsetPage(bool edit) {
 root=c::Grid();
 c::RowDefinition top; top.Height({1,x::GridUnitType::Auto});
 root.RowDefinitions().Append(top); root.RowDefinitions().Append(c::RowDefinition());
 c::Grid body; c::Grid::SetRow(body,1);
 pageEditor=c::TextBox(); pageEditor.Text(L"Local edit");
 pageEditor.VerticalAlignment(x::VerticalAlignment::Top);
 body.Children().Append(pageEditor);
 root.Children().Append(body);
 outgoingInset=std::move(inset);
 inset=std::make_unique<InsetHeader>(edit);
 auto& ui=*inset;
 if(!edit && !insetStock && !ui.viewer) {
  ui.back.Name(L"NavigationViewBackButton");
  ui.label.Text(L"Navigation title");
  ui.label.VerticalAlignment(x::VerticalAlignment::Center);
  ui.left.Children().Append(ui.label);
 }
 ui.back.Click([this](auto const&,auto const&){++insetClicks;});
 ui.collection.Click([this](auto const&,auto const&){insetClicks+=10;});
 ui.account.Click([this](auto const&,auto const&){insetClicks+=100;});
 root.Children().Append(ui.control);
 if(!insetStock && !ui.viewer) {
  if(edit) {
   ui.drag.Children().Append(c::Button());
   Check(!styler::InsetTitleLayout::Prepare(ui.row,ui.drag,ui.right) && InsetOriginal(ui),
         "host leaves non-empty background and buttons untouched");
   ui.drag.Children().Clear();
  }
  ui.split=styler::InsetTitleLayout::Prepare(ui.row,ui.drag,edit ? ui.right : nullptr);
  Check(InsetSeparate(ui),"host reserves the free column before assigning drag");
 }
 c::Page page; page.Content(root);
 shell.Content(page);
 window.SetTitleBar(ui.drag);
}
bool InsetReady(HWND h,bool input) {
 auto strip=InsetStrip();
 if(!strip || strip.Children().Size()!=3 || !strip.IsLoaded()) return false;
 auto& ui=*inset;
 auto key=strip.Children().GetAt(0).as<c::Button>();
 auto left=key.TransformToVisual(shell).TransformPoint({0,0}).X;
 auto cols=ui.row.ColumnDefinitions();
 bool rtl=ui.row.FlowDirection()==x::FlowDirection::RightToLeft;
 int offset=!rtl;
 auto hit=[&](x::FrameworkElement const& item) {
  auto point=Center(h,item);
  return SendMessageW(h,WM_NCHITTEST,0,MAKELPARAM(point.x,point.y));
 };
 auto bar=window.AppWindow().TitleBar();
 bool routes=!input || (hit(key)==HTCLIENT && hit(ui.drag)==HTCAPTION && hit(ui.back)==HTCLIENT &&
    (!ui.viewer || (hit(ui.viewer->name)==HTCLIENT && hit(ui.account)==HTCLIENT)) &&
    ((!ui.edit && !ui.viewer) || (hit(ui.collection)==HTCLIENT && (!ui.right.Children().Size() || hit(ui.account)==HTCLIENT))));
 evidence<<"mounted step="<<step<<" left="<<left<<" rtl="<<rtl<<" columns="<<cols.Size()
         <<" captions="<<CaptionState(h)<<" restores="<<captionRestores<<" routes="<<routes
         <<" drag="<<ui.drag.ActualWidth()<<" edit="<<ui.edit<<std::endl;
 if(ui.viewer) {
  auto& v=*ui.viewer;
  if(v.outer) {
   auto& a=*v.outer;
   if(!routes || std::abs(left)>=.5 || key.ActualWidth()<=0 || bar.Height() ||
      CaptionState(h)!=(OriginalsHidden|OriginalsDisabled) ||
      c::Grid::GetColumn(strip)!=(rtl ? (a.searching ? 5 : 2) : 0) ||
      a.icon.Parent()!=ui.row || a.content.Parent()!=ui.row || v.name.Text()!=L"Local title") return false;
   if(a.searching)
    return cols.Size()==6 && cols.GetAt(offset+1)==a.iconColumn && cols.GetAt(offset+3)==ui.commands &&
      c::Grid::GetColumn(a.overlay)==offset && c::Grid::GetColumn(a.search)==offset &&
      c::Grid::GetColumnSpan(a.overlay)==5 && c::Grid::GetColumnSpan(a.search)==5 &&
      c::Grid::GetColumn(a.content)==offset+3 && c::Grid::GetColumn(a.icon)==offset+1 &&
      c::Grid::GetColumn(v.background)==offset+1 && c::Grid::GetColumnSpan(v.background)==3;
   return cols.Size()==3 && cols.GetAt(offset)==a.iconColumn && cols.GetAt(offset+1)==a.mainColumn &&
      c::Grid::GetColumn(a.icon)==offset && c::Grid::GetColumn(a.content)==offset+1 &&
      a.inner.ColumnDefinitions().Size()==3 && c::Grid::GetColumn(v.background)==1 &&
      c::Grid::GetColumn(v.panel)==0 && c::Grid::GetColumnSpan(v.panel)==3 && v.name.Parent()==v.middle;
  }
  return routes && std::abs(left)<.5 && key.ActualWidth()>0 && !bar.Height() &&
    CaptionState(h)==(OriginalsHidden|OriginalsDisabled) && cols.Size()==4 &&
    cols.GetAt(offset)==ui.leading && cols.GetAt(offset+1)==ui.center && cols.GetAt(offset+2)==ui.trailing &&
    c::Grid::GetColumn(strip)==(rtl ? 3 : 0) && c::Grid::GetColumn(v.background)==offset+1 &&
    c::Grid::GetColumn(v.panel)==offset && c::Grid::GetColumnSpan(v.panel)==3 &&
    v.name.Parent()==v.middle && v.name.Text()==L"Local title" && !root.ColumnDefinitions().Size();
 }
 return routes && std::abs(left)<.5 && key.ActualWidth()>0 && ui.drag.ActualWidth()>0 &&
  !bar.LeftInset() && !bar.RightInset() && !bar.Height() && CaptionState(h)==(OriginalsHidden|OriginalsDisabled) &&
  cols.Size()==(ui.edit ? 6u : 5u) && cols.GetAt(offset)==ui.leading && cols.GetAt(offset+1)==ui.commands &&
  cols.GetAt(offset+2)==ui.center && cols.GetAt(offset+3+int(ui.edit))==ui.trailing &&
  c::Grid::GetColumn(strip)==(rtl ? (ui.edit ? 5 : 4) : 0) && c::Grid::GetColumnSpan(ui.drag)==1 &&
  c::Grid::GetColumn(ui.drag)==offset+2 && c::Grid::GetColumn(ui.left)==offset+1 &&
  (!ui.edit || c::Grid::GetColumn(ui.right)==offset+3) && pageEditor.Text()==L"Local edit" &&
  std::abs(pageEditor.ActualWidth()-root.ActualWidth())<1 && root.ColumnDefinitions().Size()==0;
}
void InsetRender(HWND h) {
 insetFrame=false;
 renderingToken=x::Media::CompositionTarget::Rendering([this,h](auto const&,auto const&) {
  x::Media::CompositionTarget::Rendering(renderingToken);
  try {insetFrame=InsetReady(h,false);}
  catch(...) {evidence<<"failed rendering check"<<std::endl;}
 });
}
bool insetStock=wcsstr(GetCommandLineW(),L"--inset-stock")!=nullptr;
void InsetReport(HWND h) {
 auto hit=[&](x::FrameworkElement const& e) {
  auto p=Center(h,e);
  return SendMessageW(h,WM_NCHITTEST,0,MAKELPARAM(p.x,p.y));
 };
 auto& ui=*inset;
 evidence<<"step="<<step<<" width="<<ui.row.ActualWidth()<<" drag="<<hit(ui.drag)
         <<" back="<<hit(ui.back)<<" open="<<hit(ui.collection)<<" account="<<hit(ui.account)
         <<" dragWidth="<<ui.drag.ActualWidth()<<" leftWidth="<<ui.left.ActualWidth()
         <<" rightWidth="<<ui.right.ActualWidth()<<std::endl;
}
void StartInsetActions() {
 evidence.open("inset.log");
 wchar_t desktop[160]{}; DWORD length{};
 Check(GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()),UOI_NAME,desktop,sizeof desktop,&length) &&
       std::wstring_view(desktop).find(L"WindowChanger-StartupTest-Capture-")==0,"isolated desktop");
 shell=c::Frame(); window.Content(shell);
 InsetPage(true);
 HWND h{}; winrt::check_hresult(window.as<IWindowNative>()->get_WindowHandle(&h));
 winrt::check_bool(SetWindowSubclass(h,TestMessages,0x4d545354,reinterpret_cast<DWORD_PTR>(this)));
 auto bar=window.AppWindow().TitleBar();
 inset->trailing.Width({double(bar.RightInset())/GetDpiForWindow(h)*96,x::GridUnitType::Pixel});
 auto result=SendMessageW(h,WM_APP+40,17,0);
 evidence<<"attach="<<result<<" beforeShow="<<!IsWindowVisible(h)<<" rightInset="<<bar.RightInset()<<std::endl;
 if(insetStock) Check(result==ERROR_NOT_SUPPORTED,"previous version preserves the original four columns");
 else {
  Check(!result && !IsWindowVisible(h) && InsetStrip(),"title handoff before show");
  window.AppWindow().Closing([this](auto const&,auto const& args){if(!exitTest){++vetoed;args.Cancel(true);}});
  InsetRender(h);
 }
 window.Closed([this](auto const&,auto const&){
  evidence<<"window closed"<<std::endl;
  if(auto app=x::Application::Current()) app.Exit();
 });
 window.Activate();
 SetTimer(h,0x5b54,350,nullptr);
}
void ExerciseInset(HWND h) {
 try {
  if(!insetStock) {
   if(inset->viewer && inset->viewer->outer) {
    if(OuterStep(h)) {SetTimer(h,0x5b54,290,nullptr); return;}
   } else if(inset->viewer) {
    if(ViewerStep(h)) {SetTimer(h,0x5b54,260,nullptr); return;}
   } else if(wcsstr(GetCommandLineW(),L"--inset-return")) {
    if(InsetReturn(h)) {SetTimer(h,0x5b54,260,nullptr); return;}
   } else if(InsetStep(h)) { SetTimer(h,0x5b54,300,nullptr); return; }
  } else if(!step++) {
   InsetReport(h);
   // Compare a layout-only partition of the same empty drag surface.
   auto& ui=*inset;
   c::ColumnDefinition tail; tail.Width({1,x::GridUnitType::Auto});
   ui.row.ColumnDefinitions().InsertAt(3,tail);
   c::Grid::SetColumn(ui.right,3);
   c::Grid::SetColumn(ui.drag,2);
   c::Grid::SetColumnSpan(ui.drag,1);
   window.SetTitleBar(ui.drag);
   SetTimer(h,0x5b54,300,nullptr);
   return;
  } else InsetReport(h);
 } catch(winrt::hresult_error const& e) {
  evidence<<"stopped="<<std::hex<<e.code().value<<std::endl;
 }
 exitTest=true;
 PostMessageW(h,WM_CLOSE,0,0);
}
bool InsetStep(HWND h) {
 auto& ui=*inset;
 auto bar=window.AppWindow().TitleBar();
 switch(step) {
 case 0:
  InsetReport(h);
  Check(insetFrame && InsetReady(h,true),"first layout, native routes and three business actions");
  Check(WatchCaption(h),"observe the native controls during restyle and page switch");
  Check(presenterDrag.Watch(window,ui.control,ui.drag),"watch the original drag route");
  pageLights=InsetStrip();
  pageEditor.Select(1,4);
  InvokeDialog(ui.back); InvokeDialog(ui.collection); InvokeDialog(ui.account);
  InvokeDialog(pageLights.Children().GetAt(0).as<c::Button>());
  break;
 case 1:
  Check(insetClicks==111 && vetoed==1,"independent back, open, account and close veto");
  InsetRender(h);
  ui.leading.Width({18,x::GridUnitType::Pixel});
  ui.trailing.Width({31,x::GridUnitType::Pixel});
  ui.control.RequestedTheme(x::ElementTheme::Dark);
  ui.control.FlowDirection(x::FlowDirection::RightToLeft);
  break;
 case 2:
  InsetReport(h);
  Check(insetFrame && InsetReady(h,true) && InsetStrip()==pageLights &&
        pageEditor.SelectionLength()==4 && !captionRestores,"mirror and restyle preserve routes and input");
  ui.right.Children().Clear();
  InsetRender(h);
  break;
 case 3:
  Check(insetFrame && InsetReady(h,true) && InsetStrip()==pageLights && !captionRestores,
        "empty deferred action stack keeps the same strip");
  ui.right.Children().Append(ui.account);
  ui.control.FlowDirection(x::FlowDirection::LeftToRight);
  break;
 case 4:
  Check(InsetReady(h,true) && !captionRestores,"deferred business action restored");
  presenterDrag.Stop();
  InsetRender(h);
  InsetPage(false);
  Check(InsetSeparate(*outgoingInset),"outgoing title first returns to its independent drag layout");
  outgoingInset->split.reset();
  Check(InsetOriginal(*outgoingInset) && outgoingInset->leading.Width().Value==18 &&
        outgoingInset->trailing.Width().Value==31 && InsetStrip()==pageLights,
        "synchronous frame replacement restores all four previous columns and drag span");
  break;
 case 5:
  Check(insetFrame && InsetReady(h,true) && !captionRestores && watchedCaption==CaptionHost(h),
        "single-action page retains native suppression and drag");
  Check(ui.label.ActualWidth()>0 && ui.left.Children().GetAt(1)==ui.label &&
        ui.label.TransformToVisual(ui.left).TransformPoint({0,0}).X>=ui.back.ActualWidth()-.5 &&
        ui.left.TransformToVisual(shell).TransformPoint({0,0}).X>=InsetStrip().ActualWidth()-.5,
        "back and title share their original slot after the lights");
  InvokeDialog(ui.back);
  break;
 case 6:
  Check(insetClicks==112 && vetoed==1,"new page keeps its back command");
  StopCaptionWatch(h);
  Check(SendMessageW(h,styler::DetachMessage(),WPARAM(h),0)==styler::Acknowledged,"release four-column row");
  break;
 case 7: {
  auto p=Center(h,ui.back);
  auto d=Center(h,ui.drag);
  Check(InsetSeparate(ui) && !InsetStrip() && !CaptionState(h) && bar.RightInset()>0 &&
        SendMessageW(h,WM_NCHITTEST,0,MAKELPARAM(p.x,p.y))==HTCLIENT &&
        SendMessageW(h,WM_NCHITTEST,0,MAKELPARAM(d.x,d.y))==HTCAPTION,
        "native caption restored while back and drag stay independent");
  ui.drag.Children().Append(c::Button());
  Check(SendMessageW(h,WM_APP+40,17,0)==ERROR_NOT_SUPPORTED && !InsetStrip() && InsetSeparate(ui) &&
        !CaptionState(h),"populated drag area is left untouched");
  ui.drag.Children().Clear();
  ui.control.HorizontalAlignment(x::HorizontalAlignment::Center);
  Check(SendMessageW(h,WM_APP+40,17,0)==ERROR_NOT_SUPPORTED && InsetSeparate(ui) && !CaptionState(h),
        "centered panel is not a full-width title");
  ui.control.HorizontalAlignment(x::HorizontalAlignment::Stretch);
  window.SetTitleBar(nullptr);
  ui.split.reset();
  Check(InsetOriginal(ui) && SendMessageW(h,WM_APP+40,17,0)==ERROR_NOT_SUPPORTED && !InsetStrip(),
        "retired header restores original span and unsplit input cannot be claimed");
  evidence<<"PASS inset lifecycle"<<std::endl;
  return false;
 }
 }
 ++step;
 return true;
}
// Exercise the host drag policy when the adapter returns the two-column
// surface. The original drag handler must not consume the business buttons.
bool InsetReturn(HWND h) {
 auto& ui=*inset;
 auto hit=[&](x::FrameworkElement const& item) {
  auto p=Center(h,item);
  return SendMessageW(h,WM_NCHITTEST,0,MAKELPARAM(p.x,p.y));
 };
 InsetReport(h);
 switch(step++) {
 case 0: {
  Check(insetFrame && InsetReady(h,true),"input before return");
  Check(presenterDrag.Watch(window,ui.control,ui.drag),"track the mounted surface");
  auto key=InsetStrip().Children().GetAt(0).as<c::Button>();
  key.Click([this](auto const&,auto const&){inset->control.IsEnabled(false);inset->control.IsEnabled(true);});
  InvokeDialog(key);
  break;
 }
 case 1:
  Check(!vetoed && InsetReady(h,true),"temporary title disable cancels the pending command");
  Check(SendMessageW(h,styler::DetachMessage(),WPARAM(h),0)==styler::Acknowledged,"return original layout");
  break;
 case 2:
  Check(InsetSeparate(ui) && !CaptionState(h),"restored original controls");
  evidence<<"restored business input="<<(hit(ui.back)==HTCLIENT && hit(ui.collection)==HTCLIENT &&
      hit(ui.account)==HTCLIENT)<<" updates="<<presenterDrag.Updates()<<std::endl;
  Check(hit(ui.back)==HTCLIENT && hit(ui.collection)==HTCLIENT && hit(ui.account)==HTCLIENT &&
        hit(ui.drag)==HTCAPTION,"restoring native controls preserves three actions and drag");
  InvokeDialog(ui.back); InvokeDialog(ui.collection); InvokeDialog(ui.account);
  break;
 case 3:
  Check(insetClicks==111 && !vetoed,"each business action still dispatches after release");
  presenterDrag.Stop();
  window.SetTitleBar(ui.label);
  ui.split.reset();
  break;
 case 4:
  Check(InsetOriginal(ui) && hit(ui.back)==HTCLIENT && hit(ui.collection)==HTCLIENT &&
        hit(ui.account)==HTCLIENT && hit(ui.label)==HTCAPTION,
        "alternate host drag and original spanning layout return together");
  evidence<<"PASS inset return"<<std::endl;
  return false;
 }
 return true;
}

bool ViewerStep(HWND h) {
 auto& ui=*inset;
 auto& v=*ui.viewer;
 switch(step++) {
 case 0:
  Check(insetFrame && InsetReady(h,true),"spanning commands and editor retain client input");
  Check(WatchCaption(h) && presenterDrag.Watch(window,ui.control,ui.drag),"watch viewer drag and caption");
  pageLights=InsetStrip(); v.name.Select(1,4);
  InvokeDialog(ui.back); InvokeDialog(ui.collection); InvokeDialog(ui.account);
  InvokeDialog(pageLights.Children().GetAt(0).as<c::Button>());
  break;
 case 1:
  Check(insetClicks==111 && vetoed==1,"viewer commands and close veto");
  InsetRender(h);
  ui.control.RequestedTheme(x::ElementTheme::Dark);
  ui.control.FlowDirection(x::FlowDirection::RightToLeft);
  break;
 case 2:
  Check(insetFrame && InsetReady(h,true) && InsetStrip()==pageLights && !captionRestores &&
        v.name.SelectionLength()==4,"mirrored viewer keeps selection and commands");
  ui.control.FlowDirection(x::FlowDirection::LeftToRight);
  break;
 case 3:
  Check(InsetReady(h,true) && !captionRestores,"viewer returns without native flash");
  StopCaptionWatch(h);
  Check(SendMessageW(h,styler::DetachMessage(),WPARAM(h),0)==styler::Acknowledged,"release viewer");
  break;
 case 4: {
  auto p=Center(h,v.name);
  Check(!InsetStrip() && !CaptionState(h) && ui.row.ColumnDefinitions().Size()==3 &&
        v.panel.ReadLocalValue(c::Grid::ColumnProperty())==x::DependencyProperty::UnsetValue() &&
        c::Grid::GetColumnSpan(v.panel)==3 && c::Grid::GetColumn(v.background)==1 &&
        SendMessageW(h,WM_NCHITTEST,0,MAKELPARAM(p.x,p.y))==HTCLIENT &&
        v.name.SelectionLength()==4,"viewer original columns and editing restored");
  presenterDrag.Stop();
  c::Grid::SetColumnSpan(v.panel,2);
  Check(SendMessageW(h,WM_APP+40,17,0)==ERROR_NOT_SUPPORTED && !InsetStrip() && !CaptionState(h),
        "partial viewer span stays native");
  return false;
 }
 }
 return true;
}

bool OuterStep(HWND h) {
 auto& ui=*inset;
 auto& v=*ui.viewer;
 auto& a=*v.outer;
 switch(step++) {
 case 0:
  Check(insetFrame && InsetReady(h,true),"lights precede the icon and nested viewer");
  Check(WatchCaption(h) && presenterDrag.Watch(window,ui.control,ui.drag),"outer drag route");
  pageLights=InsetStrip(); v.name.Select(1,4);
  InvokeDialog(ui.back); InvokeDialog(ui.collection); InvokeDialog(ui.account);
  InvokeDialog(pageLights.Children().GetAt(0).as<c::Button>());
  break;
 case 1:
  Check(insetClicks==111 && vetoed==1,"nested actions and close veto");
  InsetRender(h);
  ui.control.RequestedTheme(x::ElementTheme::Dark);
  ui.control.FlowDirection(x::FlowDirection::RightToLeft);
  break;
 case 2:
  Check(insetFrame && InsetReady(h,true) && InsetStrip()==pageLights && !captionRestores &&
        v.name.SelectionLength()==4,"nested editor retains selection in mirror");
  presenterDrag.Stop();
  InsetRender(h);
  InsetPage(false);
  Check(ui.row.ColumnDefinitions().Size()==2 && c::Grid::GetColumn(a.icon)==0 &&
        c::Grid::GetColumn(a.content)==1 && ui.row.Children().Size()==2 && InsetStrip()==pageLights,
        "switch to search restores both viewer columns");
  break;
 case 3:
  Check(insetFrame && InsetReady(h,true) && !captionRestores,"search and commands share the original title");
  Check(presenterDrag.Watch(window,ui.control,ui.drag),"search drag route");
  v.name.Select(2,5);
  a.tip=c::TeachingTip(); ui.row.Children().Append(a.tip);
  a.overlay.Visibility(x::Visibility::Visible);
  InsetRender(h);
  ui.control.FlowDirection(x::FlowDirection::RightToLeft);
  break;
 case 4:
  Check(insetFrame && InsetReady(h,true) && InsetStrip()==pageLights && !captionRestores &&
        v.name.SelectionLength()==5,"overlay and deferred tip preserve lamp input");
  InvokeDialog(ui.back); InvokeDialog(ui.collection); InvokeDialog(ui.account);
  ui.control.FlowDirection(x::FlowDirection::LeftToRight);
  a.overlay.Visibility(x::Visibility::Collapsed);
  break;
 case 5:
  Check(insetClicks==222 && InsetReady(h,true) && !captionRestores,"search actions survive restyle");
  StopCaptionWatch(h);
  Check(SendMessageW(h,styler::DetachMessage(),WPARAM(h),0)==styler::Acknowledged,"release search");
  break;
 case 6: {
  auto p=Center(h,v.name);
  Check(!InsetStrip() && !CaptionState(h) && ui.row.ColumnDefinitions().Size()==5 &&
        a.overlay.ReadLocalValue(c::Grid::ColumnProperty())==x::DependencyProperty::UnsetValue() &&
        a.search.ReadLocalValue(c::Grid::ColumnProperty())==x::DependencyProperty::UnsetValue() &&
        c::Grid::GetColumnSpan(a.search)==5 && c::Grid::GetColumn(a.content)==3 && a.tip.Parent()==ui.row &&
        SendMessageW(h,WM_NCHITTEST,0,MAKELPARAM(p.x,p.y))==HTCLIENT &&
        v.name.SelectionLength()==5,"release leaves original search layers intact");
  presenterDrag.Stop();
  c::Grid::SetColumnSpan(a.search,4);
  Check(SendMessageW(h,WM_APP+40,17,0)==ERROR_NOT_SUPPORTED && !InsetStrip() && !CaptionState(h),
        "partial search span stays native");
  return false;
 }
 }
 return true;
}
