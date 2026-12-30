// Starts without a XAML caption. Use the ordinary discovery/controller path.
HMENU businessMenu{}, businessPopup{};
unsigned businessCommands{};
bool SystemRow(HWND h, bool zoom) {
 const auto bar=GetMenu(h);
 const auto style=GetWindowLongW(h,GWL_STYLE);
 evidence<<"frame style="<<std::hex<<style<<" ex="<<GetWindowLongW(h,GWL_EXSTYLE)
         <<" extended="<<winrt::Microsoft::UI::Windowing::AppWindow::GetFromWindowId({UINT_PTR(h)}).TitleBar().ExtendsContentIntoTitleBar()
         <<" owner="<<GetPropW(h,styler::OwnerProperty)<<" menu="<<bar
         <<" count="<<std::dec<<GetMenuItemCount(bar)<<std::endl;
 return bar && (style&WS_CAPTION)==WS_BORDER && GetMenuItemCount(bar)==(zoom ? 4 : 3)+(businessMenu ? 2 : 0) &&
        GetMenuItemID(bar,0)==0xefa0 && GetMenuItemID(bar,1)==0xefa1 &&
        (!zoom || GetMenuItemID(bar,2)==0xefa2) && GetMenuItemID(bar,zoom ? 3 : 2)==0xefa3;
}
x::Window systemParent{nullptr};
HWND systemParentHandle{};
x::Hosting::DesktopWindowXamlSource extraSource{nullptr};
c::Button extraButton{nullptr};
unsigned extraClicks{};
void CheckExtraSource(HWND h, const char* stage) {
 if(!extraSource) return;
 unsigned count{};
 for(auto const& source:styler::research::winui::Roots()) {
  auto bridge=source.SiteBridge();
  if(!bridge || bridge.IsClosed()) continue;
  auto content=source.Content();
  if(content && content.XamlRoot() &&
     content.XamlRoot().ContentIslandEnvironment().AppWindowId().Value==UINT_PTR(h)) ++count;
 }
 evidence<<"same-window roots="<<count<<" stage="<<stage<<std::endl;
 auto before=extraClicks;
 InvokeDialog(extraButton);
 Check(count==2 && extraSource.Content()==extraButton && extraButton.IsEnabled() && extraClicks==before+1,stage);
}
unsigned systemSwitches{};
bool resumedAfterDetach{};
HeightOption hostHeight{};
void ResumeOriginalTitle(HWND h,c::Button const& body) {
 try {
  auto bar=window.AppWindow().TitleBar();
  evidence<<"detached heightOption="<<int(bar.PreferredHeightOption())<<" expected="<<int(hostHeight)
          <<" extended="<<bar.ExtendsContentIntoTitleBar()<<std::endl;
  Check(!GetPropW(h,styler::OwnerProperty) && !GetPropW(h,styler::OwnerLeaseProperty) &&
        !GetPropW(h,styler::InlineProperty) && !GetMenu(h) && !bar.ExtendsContentIntoTitleBar() &&
        (GetWindowLongW(h,GWL_STYLE)&WS_CAPTION)==WS_CAPTION,"detached to original system frame");
  standard=nullptr;
  c::RowDefinition head;
  head.Height({1,x::GridUnitType::Auto});
  root.RowDefinitions().Append(head);
  root.RowDefinitions().Append(c::RowDefinition());
  c::Grid::SetRow(body,1);
  window.ExtendsContentIntoTitleBar(true);
  if(wcsstr(GetCommandLineW(),L"--override-height")) {
   hostHeight=HeightOption::Tall;
   bar.PreferredHeightOption(hostHeight);
   evidence<<"host selected height="<<int(hostHeight)<<std::endl;
  }
  StandardTitle();
  renderingToken=x::Media::CompositionTarget::Rendering([this,h,bar,body](auto const&,auto const&){
   x::Media::CompositionTarget::Rendering(renderingToken);
   try {
    evidence<<"resumed heightOption="<<int(bar.PreferredHeightOption())<<" height="<<bar.Height()
            <<" right="<<bar.RightInset()<<" child="<<CaptionHost(h)<<" state="<<CaptionState(h)
            <<" extended="<<bar.ExtendsContentIntoTitleBar()<<std::endl;
    Check(bar.ExtendsContentIntoTitleBar() && bar.PreferredHeightOption()==hostHeight &&
          bar.RightInset()>0 && bar.Height()>0 && (!CaptionHost(h) || CaptionState(h)==0) &&
          !GetMenu(h) && !GetPropW(h,styler::OwnerProperty) && !StandardStrip(),
          "first independent render restores caption controls and original height");
    CheckExtraSource(h,"independent sibling command");
    InvokeDialog(standard.RightHeader().as<c::Button>());
    Check(body.IsEnabled() && root.Children().GetAt(1)==body && originalClicks==systemSwitches+1,
          "independent help command and original document");
   } catch(...) { evidence<<"FAIL resumed title "<<std::hex<<winrt::to_hresult()<<std::dec<<std::endl; }
   PostMessageW(h,WM_CLOSE,0,0);
  });
 } catch(...) {
  evidence<<"FAIL independent extension "<<std::hex<<winrt::to_hresult()<<std::dec<<std::endl;
  PostMessageW(h,WM_CLOSE,0,0);
 }
}
void SwitchSystemTitle(HWND h,HANDLE owner,c::Button const& body) {
 const auto lease=GetPropW(h,styler::OwnerLeaseProperty);
 c::RowDefinition head,content;
 head.Height({1,x::GridUnitType::Auto});
 content.Height({1,x::GridUnitType::Star});
 root.RowDefinitions().Append(head);
 root.RowDefinitions().Append(content);
 c::Grid::SetRow(body,1);
 window.ExtendsContentIntoTitleBar(true);
 if(wcsstr(GetCommandLineW(),L"--after-detach") && !systemSwitches) {
  auto bar=window.AppWindow().TitleBar();
  if(wcsstr(GetCommandLineW(),L"--tall-before-detach")) bar.PreferredHeightOption(HeightOption::Tall);
  hostHeight=bar.PreferredHeightOption();
 }
 StandardTitle();
 auto describe=[this,h,lease](const char* stage){
  evidence<<stage<<" extended="<<window.AppWindow().TitleBar().ExtendsContentIntoTitleBar()
          <<" style="<<std::hex<<GetWindowLongW(h,GWL_STYLE)<<std::dec<<" items="<<GetMenuItemCount(GetMenu(h))
          <<" owner="<<GetPropW(h,styler::OwnerProperty)<<" kind="<<UINT_PTR(GetPropW(h,styler::InlineProperty))
          <<" caption="<<CaptionState(h)<<" strip="<<bool(StandardStrip())<<" loaded="<<standard.IsLoaded()
          <<" heightOption="<<int(window.AppWindow().TitleBar().PreferredHeightOption())
          <<" sameLease="<<bool(lease && lease==GetPropW(h,styler::OwnerLeaseProperty))<<std::endl;
 };
 describe("extended request");
 renderingToken=x::Media::CompositionTarget::Rendering([this,h,body,owner,describe](auto const&,auto const&){
  x::Media::CompositionTarget::Rendering(renderingToken);
  try {
   describe("extended render");
   CheckExtraSource(h,"extended sibling command");
   auto state=ObserveTitle();
   evidence<<"title state="<<state<<std::endl;
   Check(!GetMenu(h) && state==(LightsFirst|OriginalsHidden|OriginalsDisabled) &&
         owner==GetPropW(h,styler::OwnerProperty),"first extended render with one leading strip");

   root.DispatcherQueue().TryEnqueue([this,h,body,owner,describe] {
    try {
     describe("before return");
     try { InvokeDialog(standard.RightHeader().as<c::Button>()); }
     catch(...) { evidence<<"FAIL help "<<std::hex<<winrt::to_hresult()<<std::dec<<std::endl; }
     window.SetTitleBar(nullptr);
     window.ExtendsContentIntoTitleBar(false);
     root.Children().RemoveAt(0);
     c::Grid::SetRow(body,0);
     root.RowDefinitions().Clear();
     describe("system request");
     renderingToken=x::Media::CompositionTarget::Rendering([this,h,body,owner,describe](auto const&,auto const&){
      x::Media::CompositionTarget::Rendering(renderingToken);
      try {
       describe("system render");
       Check(SystemRow(h,true) && owner==GetPropW(h,styler::OwnerProperty) && !StandardStrip() &&
             CaptionState(h)==(OriginalsHidden|OriginalsDisabled),"first system render after extension");
       Check(originalClicks==systemSwitches+1 && body.IsEnabled() && root.Children().GetAt(0)==body &&
             !standard.LeftHeader(),"help command, body and released header");
       if(++systemSwitches==1 && wcsstr(GetCommandLineW(),L"--rebuild-title"))
        root.DispatcherQueue().TryEnqueue([this,h,body,owner]{
         try {
          standard=nullptr;
          SwitchSystemTitle(h,owner,body);
         } catch(...) { evidence<<"FAIL rebuilding fresh title"<<std::endl; }
        });
      } catch(...) {evidence<<"FAIL system render"<<std::endl;}
     });
    } catch(...) {evidence<<"FAIL restore system title"<<std::endl;}
   });
  } catch(...) {evidence<<"FAIL extended render"<<std::endl;}
 });
}
void StartSystemFrame() {
 evidence.open("system-frame.log");
 root=c::Grid();
 c::Button clientButton; clientButton.Content(winrt::box_value(L"Client action"));
 clientButton.Click([this](auto const&,auto const&){ ++insetClicks; });
 root.Children().Append(clientButton);
 window.Content(root);
 HWND h{};
 winrt::check_hresult(window.as<IWindowNative>()->get_WindowHandle(&h));
 if(wcsstr(GetCommandLineW(),L"--multi-island")) {
  extraSource=x::Hosting::DesktopWindowXamlSource();
  extraSource.Initialize(window.AppWindow().Id());
  extraButton=c::Button();
  extraButton.Content(winrt::box_value(L"Secondary action"));
  extraButton.Click([this](auto const&,auto const&){++extraClicks;});
  extraSource.Content(extraButton);
  extraSource.SiteBridge().Show();
 }
 if(wcsstr(GetCommandLineW(),L"--owned-system")) {
  systemParent=x::Window();
  systemParent.Content(c::Grid());
  winrt::check_hresult(systemParent.as<IWindowNative>()->get_WindowHandle(&systemParentHandle));
  SetWindowLongPtrW(h,GWLP_HWNDPARENT,reinterpret_cast<LONG_PTR>(systemParentHandle));
  window.AppWindow().Closing([this,h](auto const&,auto const& args) {
   if(!vetoed && GetPropW(h,styler::OwnerProperty)) { args.Cancel(true); ++vetoed; }
  });
 }
 if(wcsstr(GetCommandLineW(),L"--after-detach")) {
  window.AppWindow().Closing([this,h,clientButton](auto const&,auto const& args){
   if(resumedAfterDetach || GetPropW(h,styler::OwnerProperty)) return;
   resumedAfterDetach=true;
   args.Cancel(true);
   root.DispatcherQueue().TryEnqueue([this,h,clientButton]{ResumeOriginalTitle(h,clientButton);});
  });
 }
 window.Closed([this,h](auto const&,auto const&) {
  evidence<<"closed menu="<<bool(GetMenu(h))<<" caption="<<((GetWindowLongW(h,GWL_STYLE)&WS_CAPTION)==WS_CAPTION)
          <<" commands="<<insetClicks<<std::endl;
  if(extraSource) extraSource.Close();
  if(systemParent) systemParent.Close();
  x::Application::Current().Exit();
 });
 renderingToken=x::Media::CompositionTarget::Rendering([this,h,clientButton](auto const&,auto const&) {
  x::Media::CompositionTarget::Rendering(renderingToken);
  try {
   const bool ready=SystemRow(h,true);
   CheckExtraSource(h,"system sibling command");
   SetPropW(h,styler::SamplePaintStateProperty,reinterpret_cast<HANDLE>(UINT_PTR(ready?2:3)));
   if(!ready) return;
   root.DispatcherQueue().TryEnqueue([this,h,clientButton] {
    try {
     auto owner=GetPropW(h,styler::OwnerProperty);
     if(systemParent) {
      SendMessageW(h,WM_SYSCOMMAND,SC_CLOSE,0);
      Check(vetoed==1 && IsWindow(h) && GetWindow(h,GW_OWNER)==systemParentHandle &&
            !GetMenu(systemParentHandle) && !GetPropW(systemParentHandle,styler::OwnerProperty) &&
            GetPropW(h,styler::OwnerProperty)==owner,"owned close veto and independent parent");
     }
     InvokeDialog(clientButton);
     window.Title(L"WinUI system title refresh");
     root.RequestedTheme(x::ElementTheme::Dark);
     SendMessageW(h,WM_THEMECHANGED,0,0);
     auto presenter=window.AppWindow().Presenter().as<winrt::Microsoft::UI::Windowing::OverlappedPresenter>();
     presenter.IsMaximizable(false);
     Check(SystemRow(h,false),"withdraw zoom");
     presenter.IsMaximizable(true);
     Check(SystemRow(h,true) && owner && GetPropW(h,styler::OwnerProperty)==owner,"restore zoom on same owner");
     Check(window.Content()==root && root.Children().Size()==1 && root.Children().GetAt(0)==clientButton &&
           clientButton.IsEnabled() && insetClicks==1,"client content and command remain independent");
     if(wcsstr(GetCommandLineW(),L"--switch-title")) SwitchSystemTitle(h,owner,clientButton);
    } catch(...) { evidence<<"FAIL refresh"<<std::endl; }
   });
  } catch(...) { evidence<<"FAIL first render"<<std::endl; }
 });
 window.Activate();
}

// The native host has no XAML Window. Both sites belong to a single AppWindow.
x::Hosting::DesktopWindowXamlSource mainSite{nullptr};
static LRESULT CALLBACK NativeSiteProc(HWND h,UINT msg,WPARAM w,LPARAM l) {
 if(msg==WM_NCCREATE) {
  auto create=reinterpret_cast<CREATESTRUCTW*>(l);
  SetWindowLongPtrW(h,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(create->lpCreateParams));
 }
 auto self=reinterpret_cast<App*>(GetWindowLongPtrW(h,GWLP_USERDATA));
 if(self && msg==WM_PAINT && IsWindowVisible(h) && !GetPropW(h,styler::SamplePaintStateProperty)) {
  const bool ready=GetMenuItemCount(GetMenu(h))==(self->businessMenu ? 6 : 4) && GetMenuItemID(GetMenu(h),0)==0xefa0 &&
      (GetWindowLongW(h,GWL_STYLE)&WS_CAPTION)==WS_BORDER;
  SetPropW(h,styler::SamplePaintStateProperty,reinterpret_cast<HANDLE>(UINT_PTR(ready?2:3)));
 }
 if(self && msg==WM_MENUCOMMAND && self->businessMenu && HMENU(l)==self->businessMenu && w==1) {
  ++self->businessCommands;
  return 0;
 }
 if(self && msg==WM_CLOSE) {
  if(GetPropW(h,styler::OwnerProperty)) { ++self->vetoed; return 0; }
  if(self->businessMenu) {
   const bool restored=GetMenu(h)==self->businessMenu && GetSubMenu(GetMenu(h),0)==self->businessPopup &&
       GetMenuItemID(GetMenu(h),1)==422 && self->businessCommands==1;
   self->evidence<<(restored ? "PASS " : "FAIL ")<<"original menu restored"<<std::endl;
  }
  self->evidence<<"closed menu="<<bool(GetMenu(h))<<" caption="<<((GetWindowLongW(h,GWL_STYLE)&WS_CAPTION)==WS_CAPTION)
                <<" commands="<<self->insetClicks<<" sibling="<<self->extraClicks<<std::endl;
  if(self->extraSource) self->extraSource.Close();
  if(self->mainSite) self->mainSite.Close();
  DestroyWindow(h);
  x::Application::Current().Exit();
  return 0;
 }
 return DefWindowProcW(h,msg,w,l);
}
void StartNativeSites() {
 evidence.open("system-frame.log");
 WNDCLASSW cls{};
 cls.hInstance=GetModuleHandleW(nullptr);
 cls.lpfnWndProc=NativeSiteProc;
 cls.lpszClassName=L"NativeSiteFixture";
 winrt::check_bool(RegisterClassW(&cls));
 if(wcsstr(GetCommandLineW(),L"--site-menu")) {
  businessMenu=CreateMenu();
  businessPopup=CreatePopupMenu();
  MENUINFO info{sizeof(info),MIM_STYLE,MNS_NOTIFYBYPOS};
  winrt::check_bool(SetMenuInfo(businessMenu,&info));
  winrt::check_bool(AppendMenuW(businessPopup,MF_STRING,421,L"Open"));
  winrt::check_bool(AppendMenuW(businessMenu,MF_POPUP,UINT_PTR(businessPopup),L"&File"));
  winrt::check_bool(AppendMenuW(businessMenu,MF_STRING,422,L"&Action"));
 }
 auto h=CreateWindowW(cls.lpszClassName,L"Shared sites",WS_OVERLAPPEDWINDOW,CW_USEDEFAULT,CW_USEDEFAULT,
     CW_USEDEFAULT,CW_USEDEFAULT,nullptr,businessMenu,cls.hInstance,this);
 winrt::check_bool(h!=nullptr);
 auto app=winrt::Microsoft::UI::Windowing::AppWindow::GetFromWindowId({UINT_PTR(h)});
 mainSite=x::Hosting::DesktopWindowXamlSource();
 mainSite.Initialize(app.Id());
 c::Button body;
 body.Content(winrt::box_value(L"Primary"));
 body.Click([this](auto const&,auto const&){++insetClicks;});
 mainSite.Content(body);
 mainSite.SiteBridge().Show();
 extraSource=x::Hosting::DesktopWindowXamlSource();
 extraSource.Initialize(app.Id());
 extraButton=c::Button();
 extraButton.Content(winrt::box_value(L"Secondary"));
 extraButton.Click([this](auto const&,auto const&){++extraClicks;});
 extraSource.Content(extraButton);
 extraSource.SiteBridge().Show();
 ShowWindow(h,SW_SHOWNORMAL);
 UpdateWindow(h);
 body.DispatcherQueue().TryEnqueue([this,h,body] {
  try {
   auto owner=GetPropW(h,styler::OwnerProperty);
   Check(owner && SystemRow(h,true),"shared system frame");
   CheckExtraSource(h,"secondary action");
   InvokeDialog(body);
   SetWindowTextW(h,L"Updated title");
   body.RequestedTheme(x::ElementTheme::Dark);
   SendMessageW(h,WM_THEMECHANGED,0,0);
   SendMessageW(h,WM_SYSCOMMAND,SC_CLOSE,0);
   Check(vetoed==1 && insetClicks==1 && mainSite.Content()==body && body.IsEnabled() &&
       GetPropW(h,styler::OwnerProperty)==owner && SystemRow(h,true),"primary action, theme and veto");
   if(businessMenu) {
    auto menu=GetMenu(h);
    Check(menu!=businessMenu && GetSubMenu(menu,4)==businessPopup && GetMenuItemID(menu,5)==422 &&
        GetMenuItemID(businessPopup,0)==421,"popup and action order");
    SendMessageW(h,WM_MENUCOMMAND,5,LPARAM(menu));
    Check(businessCommands==1,"original menu handle and ordinal");
   }
   extraSource.Close();
   extraSource=nullptr;
   InvokeDialog(body);
   Check(insetClicks==2 && GetPropW(h,styler::OwnerProperty)==owner && SystemRow(h,true),"secondary site removal");
  } catch(...) {evidence<<"FAIL native site refresh"<<std::endl;}
 });
}
