// Cooperative WinUI host. Only the isolated test reads the rendered bounds.
inline static bool navigationPassed{};
const bool testCaptionRecreate=wcsstr(GetCommandLineW(),L"--caption-recreate")!=nullptr;
inline static int replacementShows{};
static LRESULT CALLBACK ReplacementProc(HWND h,UINT m,WPARAM w,LPARAM l) {
 if(m==WM_WINDOWPOSCHANGED && (reinterpret_cast<WINDOWPOS *>(l)->flags & SWP_SHOWWINDOW))
  ++replacementShows;
 return DefWindowProcW(h,m,w,l);
}
void CheckReplacement(HWND h,bool attached) {
 // Use an instance-local fixture class, never instantiate the framework's
 // private window procedure. Its original renderer stays in the tree.
 WNDCLASSW wc{};
 wc.hInstance=GetModuleHandleW(nullptr);
 wc.lpfnWndProc=ReplacementProc;
 wc.lpszClassName=L"ReunionWindowingCaptionControls";
 auto atom=RegisterClassW(&wc);
 if(!atom) evidence<<"fixture class error="<<GetLastError()<<std::endl;
 Check(atom!=0,"registered isolated replacement class");
 auto old=CaptionHost(h);
 auto lights=Strip();
 replacementShows=0;
 auto child=CreateWindowExW(WS_EX_NOPARENTNOTIFY,MAKEINTATOM(atom),L"",WS_CHILD|WS_VISIBLE,
                           0,0,80,24,h,nullptr,wc.hInstance,nullptr);
 const bool correct=child && GetClassLongPtrW(child,GCLP_WNDPROC)==ULONG_PTR(&ReplacementProc);
 const bool initial=child && bool(IsWindowVisible(child))!=attached && bool(IsWindowEnabled(child))!=attached;
 if(attached && child) {
  EnableWindow(child,TRUE);
  ShowWindow(child,SW_SHOWNA);
 }
 const bool stable=child && bool(IsWindowVisible(child))!=attached && bool(IsWindowEnabled(child))!=attached;
 evidence<<"replacement attached="<<attached<<" created="<<bool(child)<<" class="<<correct
         <<" initial="<<initial<<" stable="<<stable<<" shows="<<replacementShows<<std::endl;
 if(child) DestroyWindow(child);
 auto removed=UnregisterClassW(MAKEINTATOM(atom),wc.hInstance);
 Check(correct && initial && stable && replacementShows==(attached?0:1) && removed &&
       old==CaptionHost(h) && lights==Strip(),attached?"silent replacement suppressed in live template":
       "unmanaged replacement works after detach");
}
c::Frame shell{nullptr};
c::Button toggle{nullptr};
x::FrameworkElement navigationBody{nullptr};
bool adaptivePage=wcsstr(GetCommandLineW(),L"--adaptive-navigation")!=nullptr;
bool footerPage=wcsstr(GetCommandLineW(),L"--footer-title")!=nullptr;
bool directFooter=footerPage && wcsstr(GetCommandLineW(),L"--navigation-title") &&
    !wcsstr(GetCommandLineW(),L"--swap-navigation");
bool dialogGrid=footerPage || wcsstr(GetCommandLineW(),L"--dialog-grid")!=nullptr;
c::Grid footerGrid{nullptr};
c::StackPanel loadingPanel{nullptr};
c::Button footerAction{nullptr};
unsigned footerInvoked{};
c::Button bodyClose{nullptr};
c::TextBox bodyEdit{nullptr};
uint32_t PageItems() const { return footerPage ? 4u : dialogGrid ? 2u : 3u; }
void CreateDialogGrid(bool rebuild=false) {
 if(!rebuild) {
  root=c::Grid(); root.Name(L"BaseGrid");
  c::RowDefinition first;
  if(footerPage) first.Height({1,x::GridUnitType::Auto});
  else first.Height({32,x::GridUnitType::Pixel});
  root.RowDefinitions().Append(first); root.RowDefinitions().Append(c::RowDefinition());
 } else root.Children().Clear();
 title=c::Grid(); title.Name(footerPage ? L"CustomTitleBar" : L"TitleBarGrid");
 if(footerPage) title.Height(36);
 c::TextBlock label; label.Name(footerPage ? L"HeaderText" : L"CaptionTextBlock"); label.Text(L"Dialog caption");
 label.HorizontalAlignment(x::HorizontalAlignment::Left); label.Margin({16,8,16,0});
 title.Children().Append(label);
 c::Grid body; c::Grid::SetRow(body,1);
 c::RowDefinition actionRow; actionRow.Height({1,x::GridUnitType::Auto});
 body.RowDefinitions().Append(c::RowDefinition()); body.RowDefinitions().Append(actionRow);
 bodyEdit=c::TextBox(); bodyEdit.Text(L"Preserve body text"); body.Children().Append(bodyEdit);
 c::Grid bodyActions; c::Grid::SetRow(bodyActions,1);
 for(int i=0;i<4;++i) bodyActions.ColumnDefinitions().Append(c::ColumnDefinition());
 bodyClose=c::Button(); bodyClose.Name(L"CloseButton"); bodyClose.Content(winrt::box_value(L"Close page"));
 c::Grid::SetColumn(bodyClose,1);
 bodyClose.Click([this](auto const&,auto const&){++actionClicks;});
 c::Button otherAction; otherAction.Name(L"ActionButton"); otherAction.Content(winrt::box_value(L"Other"));
 c::Grid::SetColumn(otherAction,3);
 bodyActions.Children().Append(bodyClose); bodyActions.Children().Append(otherAction);
 body.Children().Append(bodyActions); navigationBody=body;
 root.Children().Append(title); root.Children().Append(body);
 if(footerPage) {
  if(!rebuild) {
   c::RowDefinition last; last.Height({1,x::GridUnitType::Auto}); root.RowDefinitions().Append(last);
  }
  footerGrid=c::Grid(); c::Grid::SetRow(footerGrid,2);
  footerAction=c::Button(); footerAction.Content(winrt::box_value(L"About"));
  footerAction.Click([this](auto const&,auto const&){++footerInvoked;});
  footerGrid.Children().Append(footerAction);
  c::Grid::SetColumnSpan(footerGrid,1);
  if(!rebuild) {
   loadingPanel=c::StackPanel(); c::Grid::SetRow(loadingPanel,1);
   loadingPanel.HorizontalAlignment(x::HorizontalAlignment::Center);
   c::TextBlock loading; loading.Text(L"Loading"); loadingPanel.Children().Append(loading);
   root.Children().Append(loadingPanel);
  } else loadingPanel=nullptr;
  root.Children().Append(footerGrid);
 }
 if(!rebuild) {
  if(directFooter) window.Content(root);
  else { c::UserControl view; view.Content(root); shell.Content(view); }
 }
 window.SetTitleBar(title);
}
void InvokeDialog(c::Button const& button) {
 auto peer=x::Automation::Peers::FrameworkElementAutomationPeer::CreatePeerForElement(button);
 peer.GetPattern(x::Automation::Peers::PatternInterface::Invoke).as<x::Automation::Provider::IInvokeProvider>().Invoke();
}
#include "presenter-check.inc"
c::StackPanel Strip() {
 auto container=presenterPage ? title : root;
 for(auto item:container.Children())
  if(auto lights=item.try_as<c::StackPanel>(); lights && lights!=fullCommands && lights!=loadingPanel) return lights;
 return nullptr;
}
void CreateNavigationPage() {
 if(presenterPage) {CreatePresenterPage(); return;}
 if(dialogGrid) { CreateDialogGrid(); return; }
 c::Page page; root=c::Grid();
 c::RowDefinition first; first.Height({1,x::GridUnitType::Auto});
 root.RowDefinitions().Append(first); root.RowDefinitions().Append(c::RowDefinition());
 toggle=c::Button(); toggle.Name(L"PaneToggleBtn"); toggle.Content(winrt::box_value(L"Menu"));
 toggle.HorizontalAlignment(x::HorizontalAlignment::Left);
 toggle.Click([this](auto const&,auto const&){++paneClicks;auto view=navigationBody.as<c::NavigationView>();view.IsPaneOpen(!view.IsPaneOpen());});
 title=c::Grid(); title.Name(L"AppTitleBar"); title.Margin({72,0,72,0}); title.Height(48);
 c::ColumnDefinition icon; icon.Width({1,x::GridUnitType::Auto});
 title.ColumnDefinitions().Append(icon); title.ColumnDefinitions().Append(c::ColumnDefinition());
 title.Children().Append(c::Image());
 c::TextBlock text; text.Name(L"AppTitleBarText"); text.Text(L"Original navigation title");
 c::Grid::SetColumn(text,1); title.Children().Append(text);
 c::NavigationView nav; nav.IsPaneToggleButtonVisible(false); navigationBody=nav;
 if(adaptivePage) {
  nav.PaneDisplayMode(c::NavigationViewPaneDisplayMode::Left);
  nav.IsPaneOpen(true);
  toggle.Visibility(x::Visibility::Collapsed);
 }
 navigationBody.Name(L"NavigationViewControl"); c::Grid::SetRow(navigationBody,1);
 root.Children().Append(toggle); root.Children().Append(title); root.Children().Append(navigationBody);
 page.Content(root); shell.Content(page);
 window.SetTitleBar(title);
}
bool ObservedNavigation(){
 auto lights=Strip(); auto bar=window.AppWindow().TitleBar();
 if(!lights || lights.Children().Size()!=3 || !lights.IsLoaded()) return false;
 auto hwnd=reinterpret_cast<HWND>(window.AppWindow().Id().Value);
 DescribeCaption(hwnd,"mounted");
 auto left=lights.TransformToVisual(directFooter ? root.as<x::UIElement>() : shell.as<x::UIElement>()).TransformPoint({0,0}).X;
 auto red=lights.Children().GetAt(0).as<c::Button>();
 auto hitLeft=red.TransformToVisual(directFooter ? root.as<x::UIElement>() : shell.as<x::UIElement>()).TransformPoint({0,0}).X;
 if(std::abs(hitLeft-8)>=1 || !red.IsHitTestVisible() || std::abs(red.ActualWidth()-20)>=1) return false;
 evidence<<"left="<<left<<" hitLeft="<<hitLeft<<" width="<<lights.ActualWidth()<<" body="<<navigationBody.ActualWidth()
         <<" page="<<root.ActualWidth()<<" height="<<bar.Height()<<" inset="<<bar.RightInset()<<std::endl;
 if(footerPage && ((loadingPanel && c::Grid::GetColumnSpan(loadingPanel)!=2) || c::Grid::GetColumnSpan(footerGrid)!=2 ||
     std::abs(root.ActualWidth()-footerGrid.ActualWidth())>=1 || !footerAction.IsEnabled() ||
     !footerAction.ActualWidth())) return false;
 return CaptionState(hwnd)==(OriginalsHidden|OriginalsDisabled) && std::abs(left)<1 && lights.ActualWidth()>0 && lights.ActualHeight()>0 &&
        std::abs(root.ActualWidth()-navigationBody.ActualWidth())<1 && root.ActualWidth()>0 &&
        (presenterPage ? PresenterReady(lights) :
            (dialogGrid ? bodyClose.IsEnabled() && bodyClose.IsHitTestVisible() &&
            bodyClose.Visibility()==x::Visibility::Visible && c::Grid::GetColumn(bodyClose)==1 &&
            bodyEdit.Text()==L"Preserve body text" && title.Children().Size()==1 :
            c::Grid::GetColumn(title)==c::Grid::GetColumn(toggle)) &&
        c::Grid::GetColumn(title)!=c::Grid::GetColumn(lights)) &&
        !bar.Height() && !bar.LeftInset() && !bar.RightInset() &&
        bar.PreferredHeightOption()==HeightOption::Collapsed;
}
void ObserveNavigationFrame() {
 firstRebuiltFrame=0;
 renderingToken=x::Media::CompositionTarget::Rendering([this](auto const&,auto const&){
  x::Media::CompositionTarget::Rendering(renderingToken);
  firstRebuiltFrame=ObservedNavigation();
  if(presenterPage && presenterDrag.Active() && !PresenterInputFrame()) firstRebuiltFrame=0;
  evidence<<"render step="<<step<<" valid="<<firstRebuiltFrame<<std::endl;
 });
}
// The controller-only fixture never loads an adapter or passes its Window
// to it. Both observations are one-shot, taken before the respective paint.
bool observingNavigation{};
c::Grid retiredDrag{nullptr}, retiredFooter{nullptr};
x::FrameworkElement retiredBody{nullptr};
c::StackPanel retiredLoading{nullptr};
c::ColumnDefinition originalEdge{nullptr}, originalContent{nullptr};
// Exercise the controller's transition state without using the host API.
// Queue each change outside Rendering so the very next frame is observed.
void ChangeControllerRow(HWND h,HANDLE owner,bool collapse) {
 if(!window.DispatcherQueue().TryEnqueue([this,h,owner,collapse]{
  try {
   auto row=root.RowDefinitions().GetAt(0);
   renderingToken=x::Media::CompositionTarget::Rendering([this,h,owner,collapse,row](auto const&,auto const&){
    x::Media::CompositionTarget::Rendering(renderingToken);
    try {
     Check(owner && owner==GetPropW(h,styler::OwnerProperty),"controller retained the same owner");
     if(collapse) {
      Check(!row.ActualHeight() && !Strip() && !root.ColumnDefinitions().Size() &&
            c::Grid::GetColumnSpan(navigationBody)==1 && !CaptionState(h) && NativeTitleState(h,false) &&
            styler::IsOriginalTitlePending(h) && !GetPropW(h,styler::InlineProperty) &&
            SendMessageW(h,styler::QueryMessage(),0,0)==styler::TransitionBusy,
            "controller returned native commands at first hidden-row render");
      ChangeControllerRow(h,owner,false);
     } else {
      Check(row.ActualHeight()>0 && ObservedNavigation() && Strip()!=pageLights &&
            !styler::IsOriginalTitlePending(h) && GetPropW(h,styler::InlineProperty) &&
            SendMessageW(h,styler::QueryMessage(),0,0)==styler::Acknowledged && NativeTitleState(h,true),
            "controller restored fresh buttons at first expanded-row render");
      pageLights=nullptr;
     }
    } catch(...) {evidence<<"FAIL controller row render "<<std::hex<<winrt::to_hresult()<<std::endl;}
   });
   if(dialogGrid) {
    if(collapse) row.MaxHeight(0);
    else row.ClearValue(c::RowDefinition::MaxHeightProperty());
   } else row.Height(collapse ? x::GridLength{0,x::GridUnitType::Pixel} : x::GridLength{1,x::GridUnitType::Auto});
  } catch(...) {evidence<<"FAIL controller row change "<<std::hex<<winrt::to_hresult()<<std::endl;}
 })) evidence<<"FAIL controller row dispatch"<<std::endl;
}
void ObserveControllerFrame(HWND h, bool initial) {
 renderingToken=x::Media::CompositionTarget::Rendering([this,h,initial](auto const&,auto const&){
  x::Media::CompositionTarget::Rendering(renderingToken);
  bool valid=false;
  try {
   valid=GetPropW(h,styler::OwnerProperty) && ObservedNavigation();
   if(directFooter && !initial) {
    StopCaptionWatch(h);
    auto defs=root.ColumnDefinitions();
    Check(!captionRestores && watchedCaption==CaptionHost(h) && pageLights==Strip() &&
      defs.Size()==2 && defs.GetAt(0)==originalEdge && defs.GetAt(1)==originalContent &&
      !c::Grid::GetColumn(retiredDrag) && c::Grid::GetColumnSpan(retiredBody)==1 &&
      c::Grid::GetColumnSpan(retiredFooter)==1 &&
      retiredLoading.ReadLocalValue(c::Grid::ColumnSpanProperty())==x::DependencyProperty::UnsetValue(),
      "controller preserved strip, native suppression and columns across direct root refresh");
   }
   evidence<<(valid?"PASS ":"FAIL ")<<(initial?"controller first render":"controller replacement render")<<std::endl;
  } catch(...) { evidence<<"FAIL rendering "<<std::hex<<winrt::to_hresult()<<std::endl; }
  if(initial) {
   SetPropW(h,styler::SamplePaintStateProperty,reinterpret_cast<HANDLE>(UINT_PTR(valid?2:3)));
   if(valid) PostMessageW(h,WM_APP+41,0,0);
  } else if(valid && wcsstr(GetCommandLineW(),L"--observe-row-return")) {
   pageLights=Strip();
   ChangeControllerRow(h,GetPropW(h,styler::OwnerProperty),true);
  }
 });
}
void ReplaceObservedPage(HWND h) {
 observingNavigation=false;
 try {
  auto retired=root; auto strip=Strip(); auto previousCount=PageItems();
  ObserveControllerFrame(h,false);
  if(directFooter) {
   pageLights=strip; originalEdge=root.ColumnDefinitions().GetAt(0);
   originalContent=root.ColumnDefinitions().GetAt(1);
   retiredDrag=title; retiredBody=navigationBody; retiredFooter=footerGrid; retiredLoading=loadingPanel;
   Check(WatchCaption(h),
       "watch native controls across direct root refresh");
   CreateDialogGrid(true);
   return;
  }
  if(dialogGrid && wcsstr(GetCommandLineW(),L"--swap-navigation")) {
   dialogGrid=false;
   footerPage=false;
   evidence<<"switch dialog to navigation"<<std::endl;
  }
  CreateNavigationPage();
  Check(strip && Strip()==strip && !retired.ColumnDefinitions().Size() && retired.Children().Size()==previousCount,
        "controller moved lights and restored prior page synchronously");
 } catch(...) {evidence<<"FAIL page switch "<<std::hex<<winrt::to_hresult()<<std::endl;}
}
void StartNavigation(){
 evidence.open("navigation.log");
 wchar_t desktop[160]{}; DWORD length{};
 Check(GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()),UOI_NAME,desktop,sizeof desktop,&length) &&
       std::wstring_view(desktop).find(L"WindowChanger-StartupTest-Capture-")==0,"isolated desktop");
 if(!directFooter) {shell=c::Frame(); window.Content(shell);}
 CreateNavigationPage();
 HWND h{}; winrt::check_hresult(window.as<IWindowNative>()->get_WindowHandle(&h));
 SetWindowSubclass(h,TestMessages,0x4d545354,reinterpret_cast<DWORD_PTR>(this));
 auto bar=window.AppWindow().TitleBar();
 oldHeight=bar.Height(); oldInset=bar.RightInset();
 DescribeCaption(h,"before");
 if(wcsstr(GetCommandLineW(),L"--navigation-title")){
  Check(!Strip() && !IsWindowVisible(h) && !GetPropW(h,L"Macdows.WindowStyler.Sample") &&
        !GetPropW(h,styler::OwnerProperty) && oldInset>0,"unmodified before activation");
  observingNavigation=true;
  window.Closed([](auto const&,auto const&){x::Application::Current().Exit();});
  ObserveControllerFrame(h,true);
  window.Activate();return;
 }
 if(wcsstr(GetCommandLineW(),L"--host-only")){
  window.Closed([this](auto const&,auto const&){
   evidence<<"baseline window closed"<<std::endl;
   if(auto app=x::Application::Current()) app.Exit();
  });
  window.Activate();SetTimer(h,0x5b42,400,nullptr);step=10;return;
 }
 auto attach=SendMessageW(h,WM_APP+40,17,0);
 evidence<<"runtime="<<(wcsstr(GetCommandLineW(),L"--runtime18")?"1.8":"2")<<" attach="<<attach
         <<" idMatches="<<(window.AppWindow().Id().Value==UINT_PTR(h))<<" height="<<oldHeight<<" inset="<<oldInset<<std::endl;
 Check(!attach && !IsWindowVisible(h) && Strip(),"public host binding before show");
 window.AppWindow().Closing([this](auto const&,auto const& e){if(!exitTest){++vetoed;e.Cancel(true);}});
 window.Closed([this](auto const&,auto const& args){
  if(presenterHelp && headerEditor && headerEditor.FocusState()!=x::FocusState::Unfocused)
   evidence<<"presenter closed focus released="<<styler::ReleaseClosingEditorFocus(args,headerEditor,presenterHelp)<<std::endl;
  evidence<<"window closed"<<std::endl;
  if(auto app=x::Application::Current()) app.Exit();
 });
 ObserveNavigationFrame(); window.Activate();
 SetTimer(h,0x5b42,400,nullptr);
}
// The host changes only the original system menu. No layout or style
// refresh is requested by the fixture between the permission changes.
const bool menuPermissions=wcsstr(GetCommandLineW(),L"--menu-permissions")!=nullptr;
int menuUpdates{}, menuExits{}, menuClicks{};
bool inSystemMenu{};
winrt::event_token changeOnClose{};
bool MenuPermissionStep(HWND h) {
 auto menu=GetSystemMenu(h,FALSE);
 const auto enabled=[menu](){return !(GetMenuState(menu,SC_CLOSE,MF_BYCOMMAND)&(MF_DISABLED|MF_GRAYED));};
 auto light=[this](unsigned index){return pageLights.Children().GetAt(index).as<c::Button>();};
 switch(step++) {
 case 0:
  pageLights=Strip();
  Check(dialogGrid && firstRebuiltFrame && ObservedNavigation() && menu && enabled(),
        "original menu and left title ready on first render");
  Check(WatchCaption(h),"monitor old controls throughout menu changes");
  inSystemMenu=true;
  SetTimer(h,0x5b56,1200,nullptr);
  SendMessageW(h,WM_SYSCOMMAND,SC_KEYMENU,VK_SPACE);
  KillTimer(h,0x5b56);
  inSystemMenu=false;
  evidence<<"system menu updates="<<menuUpdates<<" exits="<<menuExits<<" enabled="<<enabled()<<std::endl;
  Check(menuUpdates==1 && menuExits==1 && !enabled(),"original system menu changed close and dismissed");
  break;
 case 1:
  Check(!light(0).IsEnabled() && light(1).IsEnabled() && light(2).IsEnabled() && !vetoed && ObservedNavigation(),
        "only red unavailable after native menu");
  Check(LightColor(light(0),0x969696) && LightColor(light(1),0xffbd2e) && LightColor(light(2),0x28c840),"disabled close keeps three equal slots");
  InvokeDialog(bodyClose);
  break;
 case 2:
  Check(actionClicks==1 && !vetoed,"independent body action while red disabled");
  Check(EnableMenuItem(menu,SC_CLOSE,MF_BYCOMMAND|MF_ENABLED)!=-1 && enabled(),
        "host silently enabled system close");
  Check(light(2).Focus(x::FocusState::Keyboard),"focus existing green light");
  break;
 case 3:
  Check(pageLights==Strip() && light(0).IsEnabled() && enabled(),"focus recovered same red without a style change");
  Check(LightColor(light(0),0xff5f57),"close color restored on focus");
  changeOnClose=light(0).Click([this,h,menu](auto const&,auto const&){
   ++menuClicks;
   EnableMenuItem(menu,SC_CLOSE,MF_BYCOMMAND|MF_GRAYED);
   SendMessageW(h,WM_INITMENUPOPUP,WPARAM(menu),MAKELPARAM(0,TRUE));
   EnableMenuItem(menu,SC_CLOSE,MF_BYCOMMAND|MF_ENABLED);
   SendMessageW(h,WM_UNINITMENUPOPUP,WPARAM(menu),MAKELPARAM(0,MF_SYSMENU));
  });
  InvokeDialog(light(0));
  break;
 case 4:
  light(0).Click(changeOnClose);
  Check(menuClicks==1 && !vetoed && enabled() && light(0).IsEnabled(),
        "permission round trip cancelled the pending close");
  InvokeDialog(light(0));
  break;
 case 5:
  StopCaptionWatch(h);
  Check(vetoed==1 && !captionRestores && pageLights==Strip() && ObservedNavigation(),
        "new close delivered once without restoring native controls");
  Check(SendMessageW(h,styler::DetachMessage(),WPARAM(h),0)==styler::Acknowledged,
        "detach after system menu changes");
  break;
 case 6:
  Check(!Strip() && enabled() && CaptionHost(h) && !CaptionState(h) && bodyClose.IsEnabled(),
        "host menu and native controls returned");
  navigationPassed=true;
  return false;
 }
 return true;
}
const bool innerLights=wcsstr(GetCommandLineW(),L"--inner-lights")!=nullptr;
c::Button removedClose{nullptr}, keptYellow{nullptr};
bool InnerLightsStep(HWND h) {
 auto light=[this](unsigned i){return pageLights.Children().GetAt(i).as<c::Button>();};
 switch(step++) {
 case 0:
  pageLights=Strip();
  Check(firstRebuiltFrame && ObservedNavigation() && WatchCaption(h),"dialog title ready before inner reset");
  removedClose=light(0);
  changeOnClose=removedClose.Click([this](auto const&,auto const&){
   ++menuClicks;
   pageLights.Children().Clear();
   ObserveNavigationFrame();
  });
  InvokeDialog(removedClose);
  break;
 case 1:
  removedClose.Click(changeOnClose);
  evidence<<"after clear: children="<<pageLights.Children().Size()<<" close="<<vetoed<<std::endl;
  Check(menuClicks==1 && !vetoed && pageLights==Strip() && firstRebuiltFrame &&
        ObservedNavigation() && light(0)!=removedClose,"first render repairs empty strip and cancels pending close");
  keptYellow=light(1);
  pageLights.Children().RemoveAt(0);
  ObserveNavigationFrame();
  break;
 case 2:
  Check(firstRebuiltFrame && ObservedNavigation() && light(1)==keptYellow &&
        x::Automation::AutomationProperties::GetName(light(0))==L"Close window",
        "missing red repaired without replacing yellow");
  InvokeDialog(removedClose);
  InvokeDialog(bodyClose);
  break;
 case 3:
  Check(!vetoed && actionClicks==1 && !captionRestores,"retired red ignored and body command preserved");
  InvokeDialog(light(0));
  break;
 case 4:
  StopCaptionWatch(h);
  Check(vetoed==1 && !captionRestores && ObservedNavigation(),"fresh red reaches host once without caption flash");
  Check(SendMessageW(h,styler::DetachMessage(),WPARAM(h),0)==styler::Acknowledged,"detach repaired strip");
  break;
 case 5:
  Check(!Strip() && CaptionHost(h) && !CaptionState(h) && bodyClose.IsEnabled(),"native controls returned after repair");
  navigationPassed=true;
  return false;
 }
 return true;
}
void ExerciseNavigation(HWND h) {
 bool more=true;
 try {
  auto bar=window.AppWindow().TitleBar();
  if(innerLights) more=InnerLightsStep(h);
  else if(menuPermissions) more=MenuPermissionStep(h);
  else if(presenterPage) more=ExercisePresenter(h);
  else switch(step++){
   case 10:
    CreateNavigationPage(); break;
   case 11:
    more=false; break;
   case 0:
    Check(firstRebuiltFrame && ObservedNavigation(),"first render with left lights and full-width body");
    {
     auto pt=Center(h,title);
     auto under=(dialogGrid || adaptivePage)?h:WindowFromPoint(pt);
     Check(under && GetAncestor(under,GA_ROOT)==h,"drag surface belongs to host");
     auto hit=SendMessageW(under,WM_NCHITTEST,0,MAKELPARAM(pt.x,pt.y));
     Check(hit==HTCAPTION,"original drag surface retains caption hit");
     RECT bounds{};GetClientRect(h,&bounds);
     POINT old{bounds.right-oldInset/6,oldHeight/2}; ClientToScreen(h,&old);
     auto former=SendMessageW(h,WM_NCHITTEST,0,MAKELPARAM(old.x,old.y));
     Check(former!=HTCLOSE && former!=HTMAXBUTTON && former!=HTMINBUTTON,"retired caption no longer hits controls");
    }
    if(testCaptionRecreate) CheckReplacement(h,true);
    if(auto old=CaptionHost(h)) {
     ShowWindow(old,SW_SHOWNA);
     EnableWindow(old,TRUE);
     Check(CaptionState(h)==(OriginalsHidden|OriginalsDisabled),"native show and enable refresh suppressed");
    }
    if(footerPage) {
     Check(WatchCaption(h),
         "watch native controls during loading and footer changes");
     pageLights=Strip(); loadingPanel.Visibility(x::Visibility::Collapsed);
     InvokeDialog(footerAction);
    }
    if(adaptivePage) {
     Check(WatchCaption(h),"observe native controls during navigation mode changes");
     pageLights=Strip();
     ObserveNavigationFrame();
     auto nav=navigationBody.as<c::NavigationView>();
     nav.PaneDisplayMode(c::NavigationViewPaneDisplayMode::LeftMinimal);
     nav.IsPaneOpen(false);
     toggle.Visibility(x::Visibility::Visible);
     step=20;
     break;
    }
    if(dialogGrid) InvokeDialog(bodyClose);
    else ClickPoint(h,Center(h,toggle));
    break;
   case 20:{
    auto pt=Center(h,toggle);
    Check(firstRebuiltFrame && ObservedNavigation() && Strip()==pageLights && !captionRestores &&
          toggle.IsLoaded() && toggle.ActualWidth()>0 && toggle.IsEnabled() &&
          SendMessageW(h,WM_NCHITTEST,0,MAKELPARAM(pt.x,pt.y))==HTCLIENT,
          "compact pane command receives input on the original row");
    InvokeDialog(toggle);
    break;
   }
   case 21:{
    auto nav=navigationBody.as<c::NavigationView>();
    Check(paneClicks==1 && nav.IsPaneOpen() && Strip()==pageLights && !vetoed,
          "compact toggle opens the original pane once");
    ObserveNavigationFrame();
    nav.PaneDisplayMode(c::NavigationViewPaneDisplayMode::Left);
    toggle.Visibility(x::Visibility::Collapsed);
    step=1;
    break;
   }
   case 1:{
    auto red=Strip().Children().GetAt(0).as<c::Button>();
    if(dialogGrid) {
     if(footerPage) Check(footerInvoked==1 && Strip()==pageLights && ObservedNavigation(),
         "loading dismissed and footer action remains independent");
     Check(actionClicks==1 && vetoed==0,"body CloseButton remains a page action");
     auto pt=Center(h,red);
     Check(SendMessageW(h,WM_NCHITTEST,0,MAKELPARAM(pt.x,pt.y))==HTCLIENT,"red light outside drag and system buttons");
     InvokeDialog(red);
    } else {
     Check(paneClicks==1,"original navigation toggle");
     if(adaptivePage) {
      Check(firstRebuiltFrame && Strip()==pageLights && ObservedNavigation() && !captionRestores &&
            toggle.Visibility()==x::Visibility::Collapsed,"wide layout retains the same lamps and native suppression");
      StopCaptionWatch(h);
      InvokeDialog(red);
     } else ClickPoint(h,Center(h,red));
    }
    break;
   }
   case 2:
    Check(vetoed==1,"original cancelable close");
    ObserveNavigationFrame(); root.FlowDirection(x::FlowDirection::RightToLeft);break;
   case 3:
    Check(firstRebuiltFrame && ObservedNavigation(),"mirrored first render");
    root.FlowDirection(x::FlowDirection::LeftToRight); root.RequestedTheme(x::ElementTheme::Dark);
    bar.PreferredHeightOption(HeightOption::Tall);break;
   case 4:{
    auto retired=root;
    auto previousFooter=footerGrid;
    auto previousLoading=loadingPanel;
    auto strip=Strip();
    Check(ObservedNavigation(),"theme and height update");
    ObserveNavigationFrame(); CreateNavigationPage();
    if(footerPage) Check(c::Grid::GetColumnSpan(previousFooter)==1 &&
        previousFooter.ReadLocalValue(c::Grid::ColumnSpanProperty())!=x::DependencyProperty::UnsetValue() &&
        previousLoading.ReadLocalValue(c::Grid::ColumnSpanProperty())==x::DependencyProperty::UnsetValue(),
        "former footer explicit span and loading default restored");
    Check(!retired.ColumnDefinitions().Size() && retired.Children().Size()==PageItems() && Strip()==strip &&
          bar.PreferredHeightOption()==HeightOption::Collapsed,"same strip moves synchronously and retired page is restored");
    break;
   }
   case 5:
    Check(firstRebuiltFrame && ObservedNavigation(),"first render after page replacement");
    if(testCaptionRecreate) CheckReplacement(h,true);
    if(footerPage) {
     Check(pageLights==Strip() && !captionRestores && watchedCaption==CaptionHost(h),
         "no native show or enable while loading, mirroring or replacing footer page");
     StopCaptionWatch(h);
    }
    if(adaptivePage || (dialogGrid && !footerPage)) {
     step=30;
     retiredKey=Strip().Children().GetAt(0).as<c::Button>();
     firstRebuiltFrame=0;
     renderingToken=x::Media::CompositionTarget::Rendering([this,h](auto const&,auto const&){
      x::Media::CompositionTarget::Rendering(renderingToken);
      auto active=root.RowDefinitions().GetAt(0);
      firstRebuiltFrame=!Strip() && !root.ColumnDefinitions().Size() && !CaptionState(h) &&
          styler::IsOriginalTitlePending(h) && !GetPropW(h,styler::InlineProperty) &&
          NativeTitleState(h,false) && c::Grid::GetColumnSpan(navigationBody)==1;
      evidence<<"hidden row actual="<<active.ActualHeight()<<" max="<<active.MaxHeight()
              <<" native="<<CaptionState(h)<<" pending="<<styler::IsOriginalTitlePending(h)
              <<" lamps="<<bool(Strip())<<" valid="<<firstRebuiltFrame<<std::endl;
     });
     auto row=root.RowDefinitions().GetAt(0);
     if(adaptivePage) row.Height({0,x::GridUnitType::Pixel});
     else row.MaxHeight(0);
     break;
    }
    Check(SendMessageW(h,styler::DetachMessage(),WPARAM(h),0)==styler::Acknowledged,"detach");break;
   case 30:{
    Check(firstRebuiltFrame && !root.RowDefinitions().GetAt(0).ActualHeight() &&
          SendMessageW(h,styler::QueryMessage(),0,0)==styler::TransitionBusy,"hidden navigation row restores controls at first render");
    ObserveNavigationFrame();
    auto row=root.RowDefinitions().GetAt(0);
    if(adaptivePage) {
     auto nav=navigationBody.as<c::NavigationView>();
     nav.PaneDisplayMode(c::NavigationViewPaneDisplayMode::LeftMinimal);
     nav.IsPaneOpen(false);
     toggle.Visibility(x::Visibility::Visible);
     row.Height({1,x::GridUnitType::Auto});
    } else row.ClearValue(c::RowDefinition::MaxHeightProperty());
    break;
   }
   case 31:
    Check(firstRebuiltFrame && ObservedNavigation() && NativeTitleState(h,true) &&
          Strip().Children().GetAt(0)!=retiredKey,"navigation recovers with fresh buttons at first render");
    InvokeDialog(retiredKey);
    if(adaptivePage) {
     auto pt=Center(h,toggle);
     Check(toggle.IsLoaded() && toggle.ActualWidth()>0 &&
           SendMessageW(h,WM_NCHITTEST,0,MAKELPARAM(pt.x,pt.y))==HTCLIENT,"reopened pane button receives input");
     InvokeDialog(toggle);
    } else InvokeDialog(bodyClose);
    break;
   case 32:
    Check(vetoed==1 && (adaptivePage ? paneClicks==2 : actionClicks==2),
          "retired close ignored and original navigation action preserved");
    step=6;
    Check(SendMessageW(h,styler::DetachMessage(),WPARAM(h),0)==styler::Acknowledged,"detach");break;
   case 6:
    DescribeCaption(h,"detached");
    Check(CaptionHost(h) && CaptionState(h)==0,"native controls visible and enabled after detach");
    if(testCaptionRecreate) CheckReplacement(h,false);
    Check(!Strip() && !root.ColumnDefinitions().Size() && c::Grid::GetColumnSpan(navigationBody)==1 &&
          !c::Grid::GetColumn(title) && (dialogGrid || !c::Grid::GetColumn(toggle)) && bar.Height()>0 && bar.RightInset()>0 &&
          bar.PreferredHeightOption()==HeightOption::Tall,"original columns and latest caption height");
    if(footerPage) {
     Check(c::Grid::GetColumnSpan(footerGrid)==1 && c::Grid::GetColumnSpan(loadingPanel)==1 &&
         footerAction.IsEnabled(),"loading and footer restored on detach");
     c::Grid::SetRow(loadingPanel,0);
     Check(SendMessageW(h,WM_APP+40,17,0)==ERROR_NOT_SUPPORTED && !Strip() && CaptionState(h)==0,
         "overlapping loading panel preserves original controls");
     c::Grid::SetRow(loadingPanel,1);
    }
    if(dialogGrid) {
     auto bodyAction=bodyClose;
     title.Children().Append(c::Button());
     Check(SendMessageW(h,WM_APP+40,17,0)==ERROR_NOT_SUPPORTED && !Strip() && bar.RightInset()>0 &&
        bodyAction.IsEnabled() && title.Children().Size()==2,"ambiguous title actions preserve both rows");
     title.Children().RemoveAtEnd();
    }
    root.ColumnDefinitions().Append(c::ColumnDefinition());
    Check(SendMessageW(h,WM_APP+40,17,0)==ERROR_NOT_SUPPORTED && !Strip() && root.ColumnDefinitions().Size()==1 &&
          bar.RightInset()>0,"ambiguous columns rejected without mutation");
    root.ColumnDefinitions().Clear();
    Check(SendMessageW(h,WM_APP+40,17,0)==0 && Strip(),"reattach before native destruction");
    break;
   case 7:
    Check(ObservedNavigation(),"close while bound");
    navigationPassed=true; more=false;break;
  }
 } catch(winrt::hresult_error const& e){
  evidence<<"stopped="<<std::hex<<e.code().value<<" "<<winrt::to_string(e.message())<<std::endl;more=false;
 }
 if(more) SetTimer(h,0x5b42,300,nullptr);
 else {
  exitTest=true;
  PostMessageW(h,WM_CLOSE,0,0);
 }
}
