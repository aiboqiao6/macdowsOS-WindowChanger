// Isolated TabView host. Only the framework arranges the header and drag
// surface. The coordinates below measure the result after presentation.
c::TabView tabs{nullptr};
c::Grid tabDrag{nullptr};
c::Button tabAction{nullptr};
c::TabViewItem firstTab{nullptr};
void TabMetrics(HWND hwnd,const char *name,x::FrameworkElement const& element) {
 auto map=element.TransformToVisual(root);
 auto p=map.TransformPoint({0,0}),q=map.TransformPoint({float(element.ActualWidth()),float(element.ActualHeight())});
 auto center=Center(hwnd,element);
 evidence<<name<<" "<<winrt::to_string(element.Name())<<" left="<<std::min(p.X,q.X)<<" right="<<std::max(p.X,q.X)
         <<" top="<<p.Y<<" height="<<element.ActualHeight()<<" row="<<c::Grid::GetRow(element)<<" col="<<c::Grid::GetColumn(element)
         <<" span="<<c::Grid::GetColumnSpan(element)<<" hit="<<SendMessageW(hwnd,WM_NCHITTEST,0,MAKELPARAM(center.x,center.y))
         <<" class="<<winrt::to_string(winrt::get_class_name(element))<<std::endl;
}
c::Grid TabPanel() const {
 return x::Media::VisualTreeHelper::GetChild(tabs,0).as<c::Grid>();
}
c::StackPanel TabLights() const {
 for(auto child:TabPanel().Children()) if(auto strip=child.try_as<c::StackPanel>()) return strip;
 return nullptr;
}
unsigned tabTools{},tabAdds{},tabCloses{};
bool tabFrame{};
c::Button TabButton(x::DependencyObject const& node, std::wstring_view name) {
 using Tree=x::Media::VisualTreeHelper;
 if(auto key=node.try_as<c::Button>();key && key.Name()==name) return key;
 for(int i=0;i<Tree::GetChildrenCount(node);++i)
  if(auto result=TabButton(Tree::GetChild(node,i),name)) return result;
 return nullptr;
}
bool TabHit(HWND h,x::FrameworkElement const& part,LRESULT expected) {
 if(!part) {evidence<<"missing input target"<<std::endl;return false;}
 if(!part.XamlRoot() || !part.IsHitTestVisible() || part.ActualWidth()<=0 || part.ActualHeight()<=0) {
  evidence<<"input target "<<winrt::to_string(winrt::get_class_name(part))<<" name="<<winrt::to_string(part.Name())
          <<" loaded="<<part.IsLoaded()<<" hit="<<part.IsHitTestVisible()
          <<" size="<<part.ActualWidth()<<","<<part.ActualHeight()<<std::endl;
  return false;
 }
 auto pt=Center(h,part);
 auto result=SendMessageW(h,WM_NCHITTEST,0,MAKELPARAM(pt.x,pt.y));
 if(result!=expected) TabMetrics(h,"wrong-hit",part);
 if(result!=expected) return false;
 if(expected==HTCAPTION) return part.IsLoaded();
 // Membership of the actual hit path can precede the Loaded notification.
 auto p=part.TransformToVisual(root).TransformPoint({float(part.ActualWidth()/2),float(part.ActualHeight()/2)});
 for(auto node:x::Media::VisualTreeHelper::FindElementsInHostCoordinates(p,root)) {
  if(node!=part) continue;
  if(!part.IsLoaded()) evidence<<"render before Loaded, XAML and HWND hit confirmed"<<std::endl;
  return true;
 }
 TabMetrics(h,"no-xaml-hit",part);
 return false;
}
bool TabLayout(HWND h) {
 auto panel=TabPanel();
 auto strip=TabLights();
 if(!strip || strip.Children().Size()!=3 || panel.ColumnDefinitions().Size()!=2 ||
    CaptionState(h)!=(OriginalsHidden|OriginalsDisabled) || !presenterDrag.Active()) return false;
 auto map=strip.TransformToVisual(root);
 auto left=std::min(map.TransformPoint({0,0}).X,map.TransformPoint({float(strip.ActualWidth()),0}).X);
 auto body=panel.Children().GetAt(1).as<c::ContentPresenter>();
 auto add=TabButton(tabs,L"AddButton");
 evidence<<"frame="<<step<<" left="<<left<<" updates="<<presenterDrag.Updates()
         <<" body="<<body.ActualWidth()<<" add="<<bool(add)<<" count="<<tabs.TabItems().Size()<<std::endl;
 if(std::abs(left)>0.5 || std::abs(body.ActualWidth()-root.ActualWidth())>0.5 ||
    c::Grid::GetColumnSpan(body)!=2 || tabs.TabStripHeader()!=tabAction || tabs.TabStripFooter()!=tabDrag) {
  evidence<<"wrong template span="<<c::Grid::GetColumnSpan(body)<<" header="<<(tabs.TabStripHeader()==tabAction)
          <<" footer="<<(tabs.TabStripFooter()==tabDrag)<<std::endl;
  return false;
 }
 for(auto child:strip.Children()) {
  auto key=child.as<c::Button>();
  if(!key.IsEnabled()) {evidence<<"disabled lamp"<<std::endl;return false;}
  if(!TabHit(h,key,HTCLIENT)) return false;
 }
 return TabHit(h,tabAction,HTCLIENT) && TabHit(h,firstTab,HTCLIENT) &&
        TabHit(h,add,HTCLIENT) && TabHit(h,tabDrag,HTCAPTION);
}
void ObserveTabs(HWND h,bool native=false) {
 tabFrame=false;
 renderingToken=x::Media::CompositionTarget::Rendering([this,h,native](auto const&,auto const&){
  x::Media::CompositionTarget::Rendering(renderingToken);
  try {
   tabFrame=native ? !TabLights() && !TabPanel().ColumnDefinitions().Size() &&
      !CaptionState(h) && styler::IsOriginalTitlePending(h) : TabLayout(h);
  }
  catch(winrt::hresult_error const& e){evidence<<"error in render="<<std::hex<<e.code().value<<std::endl;}
 });
}
void ReplaceTabFooter(HWND h) {
    presenterDrag.Stop();
    tabDrag=c::Grid();
    tabDrag.Name(L"DragRegion");
    tabDrag.Background(x::Media::SolidColorBrush({0,0,0,0}));
    tabDrag.Loaded([this](auto const&,auto const&){
     window.SetTitleBar(tabDrag);
     presenterDrag.Watch(window,tabs,tabDrag);
    });
    ObserveTabs(h);
    tabs.TabStripFooter(tabDrag);
}
const bool stockTabTemplate=wcsstr(GetCommandLineW(),L"--stock-tab-template")!=nullptr;
c::TextBox retainedTabEditor{nullptr};
c::Grid previousTabPanel{nullptr};
x::FrameworkElement previousTabRow{nullptr}, previousTabBody{nullptr};
void BindTabCommands() {
 tabs.AddTabButtonClick([this](auto const& sender,auto const&){
  if(sender!=tabs) return;
  ++tabAdds;
  c::TabViewItem added;added.Header(winrt::box_value(L"New"));added.IsClosable(true);
  tabs.TabItems().Append(added);tabs.SelectedItem(added);
 });
 tabs.TabCloseRequested([this](auto const& sender,c::TabViewTabCloseRequestedEventArgs const& args){
  if(sender!=tabs) return;
  uint32_t at{};
  if(tabs.TabItems().IndexOf(args.Tab(),at)){++tabCloses;tabs.TabItems().RemoveAt(at);}
 });
}
void RebuildTabTitle(HWND h) {
 ++pendingClicks;
 previousTabPanel=TabPanel();
 previousTabRow=previousTabPanel.Children().GetAt(0).as<x::FrameworkElement>();
 previousTabBody=previousTabPanel.Children().GetAt(1).as<x::FrameworkElement>();
 // The outgoing view still owns its item containers. Rebuild the
 // control and its template together, keeping the host's live editors.
 presenterDrag.Stop();
 if(!stockTabTemplate && !controllerTabs) ObserveTabs(h);
 auto outgoing=tabs;
 auto second=outgoing.TabItems().GetAt(1).as<c::TabViewItem>();
 retainedTabEditor=firstTab.Content().as<c::TextBox>();
 auto other=second.Content();
 firstTab.Content(nullptr);
 second.Content(nullptr);
 outgoing.TabItems().Clear();
 outgoing.UpdateLayout();
 tabs=c::TabView();
 tabAction=c::Button();
 tabAction.Content(winrt::box_value(L"Tools"));
 tabAction.Click([this](auto const&,auto const&){++tabTools;});
 tabs.TabStripHeader(tabAction);
 tabDrag=c::Grid();
 tabDrag.Name(L"DragRegion");
 tabDrag.Background(x::Media::SolidColorBrush({0,0,0,0}));
 if(!controllerTabs) tabDrag.Loaded([this](auto const&,auto const&){
  window.SetTitleBar(tabDrag);
  evidence<<"rebound="<<presenterDrag.Watch(window,tabs,tabDrag)<<std::endl;
 });
 tabs.TabStripFooter(tabDrag);
 auto restore=[this](c::TabViewItem const& old,winrt::Windows::Foundation::IInspectable const& editor) {
  c::TabViewItem next;
  next.Header(old.Header());
  next.IsClosable(old.IsClosable());
  next.Content(editor);
  tabs.TabItems().Append(next);
  return next;
 };
 firstTab=restore(firstTab,retainedTabEditor);
 restore(second,other);
 tabs.SelectedIndex(0);
 BindTabCommands();
 root.Children().SetAt(0,tabs);
 if(controllerTabs) {
  window.SetTitleBar(tabDrag);
  Check(presenterDrag.PrepareTabs(window,tabs,tabDrag),"replacement drag registered before load");
  TabControllerState(h,"replacement");
 }
 tabs.ApplyTemplate();
 evidence<<"rebuilt="<<(TabPanel()!=previousTabPanel)<<" loaded="<<tabDrag.IsLoaded()<<std::endl;
}
void ExerciseTabs(HWND h) {
 try {
  evidence<<"phase="<<step<<" native="<<CaptionState(h)<<" veto="<<vetoed<<std::endl;
  switch(step++) {
   case 0:
    if(stockTabTemplate) {
     Check(!testAdapter && !TabLights() && !CaptionState(h),"stock template without adapter");
     firstTab.Content().as<c::TextBox>().Select(1,3);
     step=40;
     RebuildTabTitle(h);
     break;
    }
    Check(tabFrame && NativeTitleState(h,true),"first render, left lights, full body, original input and hidden native commands");
    Check(WatchCaption(h),"watch native controls across template updates");
    pageLights=TabLights();
    firstTab.Content().as<c::TextBox>().Select(1,3);
    if(wcsstr(GetCommandLineW(),L"--tab-drag-state")) {
     step=50;
     retiredKey=pageLights.Children().GetAt(0).as<c::Button>();
     retiredKey.Click([this](auto const&,auto const&){
      if(pendingClicks++) return;
      tabDrag.IsHitTestVisible(false);
      tabDrag.IsHitTestVisible(true);
     });
     InvokeDialog(retiredKey);
     break;
    }
    if(wcsstr(GetCommandLineW(),L"--rebuild-tabs")) {
     step=30;
     retiredKey=pageLights.Children().GetAt(0).as<c::Button>();
     retiredKey.Click([this,h](auto const&,auto const&){
      if(pendingClicks) return;
      try { RebuildTabTitle(h); }
      catch(winrt::hresult_error const& e) {evidence<<"error in rebuild="<<std::hex<<e.code().value<<std::endl;}
     });
     InvokeDialog(retiredKey);
     break;
    }
    ObserveTabs(h);
    tabs.FlowDirection(x::FlowDirection::RightToLeft);
    break;
   case 50:
    Check(pendingClicks==1 && !vetoed && !captionRestores && TabLights()==pageLights && TabLayout(h),
          "temporary loss of footer input cancels queued close without native flash");
    ReplaceTabFooter(h);
    break;
   case 51:
    Check(tabFrame && TabLights()==pageLights && !captionRestores,"live footer replaced without exposing old controls");
    StopCaptionWatch(h);
    ObserveTabs(h,true);
    tabDrag.MaxHeight(0);
    break;
   case 52:
    Check(tabFrame && !TabLights() && NativeTitleState(h,false) && styler::IsOriginalTitlePending(h),
          "collapsed new drag surface returns native controls before render");
    ObserveTabs(h);
    tabDrag.ClearValue(x::FrameworkElement::MaxHeightProperty());
    break;
   case 53:
    Check(tabFrame && TabLayout(h) && NativeTitleState(h,true),"recovered footer restores left controls and drag input");
    InvokeDialog(tabAction);
    if(auto strip=TabLights()) InvokeDialog(strip.Children().GetAt(0).as<c::Button>());
    break;
   case 54:
    Check(tabTools==1 && vetoed==1 && !tabCloses && tabs.TabItems().Size()==2 &&
          firstTab.Content().as<c::TextBox>().SelectedText()==L"irs","fresh command, editor and document commands after drag recovery");
    Check(SendMessageW(h,styler::DetachMessage(),WPARAM(h),0)==styler::Acknowledged,"detach after drag recovery");
    step=15;
    break;
   case 40:
    Check(!testAdapter && !TabLights() && !CaptionState(h) && TabPanel()!=previousTabPanel &&
          tabs.TabItems().Size()==2 && firstTab.IsLoaded() && tabDrag.IsLoaded(),"stock template rebuilt");
    exitTest=true; PostMessageW(h,WM_CLOSE,0,0);return;
   case 30:
    Check(TabLayout(h) && TabLights().IsLoaded(),"reloaded panel ready for input");
    evidence<<"rebuilt render="<<tabFrame<<" count="<<tabs.TabItems().Size()<<" selected="<<tabs.SelectedIndex()
            <<" active="<<presenterDrag.Active()<<" restores="<<captionRestores<<" previous="<<previousTabPanel.ColumnDefinitions().Size()
            <<" sameStrip="<<(pageLights==TabLights())<<" current="<<bool(TabLights())<<std::endl;
    Check(pendingClicks==1 && !vetoed && previousTabPanel!=TabPanel(),"template replacement during click cancels window close");
    Check(tabFrame && !captionRestores && NativeTitleState(h,true),"replacement template first render with original commands");
    Check(!previousTabPanel.ColumnDefinitions().Size() && !c::Grid::GetColumn(previousTabRow) &&
          c::Grid::GetColumnSpan(previousTabBody)==1,"retired template restored");
    StopCaptionWatch(h);
    Check(tabs.SelectedIndex()==0 && tabs.TabItems().Size()==2 &&
          firstTab.Content()==retainedTabEditor && retainedTabEditor.SelectedText()==L"irs","original editor and selected text after rebuild");
    InvokeDialog(tabAction);
    InvokeDialog(TabLights().Children().GetAt(0).as<c::Button>());
    ObserveTabs(h);
    tabs.FlowDirection(x::FlowDirection::RightToLeft);
    break;
   case 31:
    Check(tabFrame && tabTools==1 && vetoed==1,"reloaded template routes mirror input, tools and window close once");
    InvokeDialog(TabButton(tabs,L"AddButton"));
    break;
   case 32:{
    Check(tabAdds==1 && tabs.TabItems().Size()==3 && tabs.SelectedIndex()==2,"rebuilt template adds and selects one tab");
    auto close=TabButton(tabs.TabItems().GetAt(2).as<c::TabViewItem>(),L"CloseButton");
    Check(TabHit(h,close,HTCLIENT),"rebuilt document close input");
    InvokeDialog(close);
    break;
   }
   case 33:
    Check(tabCloses==1 && tabs.TabItems().Size()==2 && vetoed==1,"rebuilt document close independent of window");
    tabs.SelectedIndex(0);
    tabs.FlowDirection(x::FlowDirection::LeftToRight);
    break;
   case 34:
    Check(TabLayout(h) && retainedTabEditor.SelectedText()==L"irs" && SendMessageW(h,styler::DetachMessage(),WPARAM(h),0)==styler::Acknowledged,
          "detach from rebuilt template");
    step=15;
    break;
   case 1:
    Check(tabFrame && TabLights()==pageLights && presenterDrag.Updates()==1,"mirrored first render preserves tools, tabs, add and drag");
    InvokeDialog(tabAction);
    InvokeDialog(TabButton(tabs,L"AddButton"));
    break;
   case 2:{
    Check(tabTools==1 && tabAdds==1 && tabs.TabItems().Size()==3 && !vetoed,"original tools and add actions once");
    auto added=tabs.TabItems().GetAt(2).as<c::TabViewItem>();
    auto close=TabButton(added,L"CloseButton");
    Check(tabs.SelectedIndex()==2 && TabHit(h,close,HTCLIENT),"selected new tab keeps its own close button");
    InvokeDialog(close);
    break;
   }
   case 3:
    Check(tabCloses==1 && tabs.TabItems().Size()==2 && !vetoed,"document close independent of window close");
    tabs.SelectedIndex(0);
    ObserveTabs(h);
    tabs.FlowDirection(x::FlowDirection::LeftToRight);
    root.RequestedTheme(x::ElementTheme::Dark);
    break;
   case 4:{
    auto editor=firstTab.Content().as<c::TextBox>();
    Check(tabFrame && TabLights()==pageLights && editor.SelectionStart()==1 && editor.SelectionLength()==3,
          "theme and direction restore first frame, selection and strip");
    InvokeDialog(pageLights.Children().GetAt(0).as<c::Button>());
    break;
   }
   case 5:
    Check(vetoed==1 && tabCloses==1,"window close still cancelable");
    Check(!captionRestores && watchedCaption==CaptionHost(h),"no native show or enable during mirror, add, close and theme");
    StopCaptionWatch(h);
    retiredKey=pageLights.Children().GetAt(0).as<c::Button>();
    ObserveTabs(h,true);
    TabPanel().RowDefinitions().GetAt(0).Height({0,x::GridUnitType::Pixel});
    break;
   case 6:
    Check(tabFrame && NativeTitleState(h,false),"collapsed tab row returns caption at first render");
    ObserveTabs(h);
    TabPanel().RowDefinitions().GetAt(0).Height({1,x::GridUnitType::Auto});
    break;
   case 7:
    Check(tabFrame && TabLights()!=pageLights && NativeTitleState(h,true),"restored row uses fresh lamps at first render");
    InvokeDialog(retiredKey);
    break;
   case 8:{
    Check(vetoed==1,"retained peer cannot close restored window");
    auto red=TabLights().Children().GetAt(0).as<c::Button>();
    red.Click([this](auto const&,auto const&){
     ++pendingClicks;
     tabs.Opacity(0);tabs.Opacity(1);
    });
    InvokeDialog(red);
    break;
   }
   case 9:
    Check(vetoed==1 && pendingClicks==1,"same-dispatch opacity change cancels pending close");
    presenterDrag.Stop();
    window.SetTitleBar(nullptr);
    ObserveTabs(h,true);
    tabs.TabStripFooter(nullptr);
    break;
   case 10:
    Check(tabFrame && NativeTitleState(h,false),"removed drag footer restores native caption at first render");
    ReplaceTabFooter(h);
    break;
   case 11:
    Check(tabFrame && NativeTitleState(h,true) && TabLights() && !styler::IsOriginalTitlePending(h),
          "replacement drag footer and original commands at first render");
    pageLights=TabLights();
    Check(WatchCaption(h),"watch native controls during direct footer replacement");
    ReplaceTabFooter(h);
    break;
   case 12:
    evidence<<"direct restores="<<captionRestores<<" reused="<<(pageLights==TabLights())<<std::endl;
    Check(tabFrame && pageLights==TabLights() && !captionRestores,"direct replacement keeps original strip and native suppression");
    StopCaptionWatch(h);
    InvokeDialog(pageLights.Children().GetAt(2).as<c::Button>());
    break;
   case 13:
    Check(IsZoomed(h) && TabLayout(h),"green maximizes without losing tab input");
    InvokeDialog(pageLights.Children().GetAt(2).as<c::Button>());
    break;
   case 14:
    Check(!IsZoomed(h) && TabLayout(h),"green restores original window");
    Check(SendMessageW(h,styler::DetachMessage(),WPARAM(h),0)==styler::Acknowledged,"detach");
    break;
   case 15:{
    auto panel=TabPanel();
    Check(!TabLights() && !panel.ColumnDefinitions().Size() && panel.Children().Size()==2 &&
          !c::Grid::GetColumn(panel.Children().GetAt(0).as<x::FrameworkElement>()) && c::Grid::GetColumnSpan(panel.Children().GetAt(1).as<x::FrameworkElement>())==1 &&
          !CaptionState(h) && NativeTitleState(h,false),"original template and caption restored");
    Check(TabHit(h,tabAction,HTCLIENT) && TabHit(h,tabDrag,HTCAPTION),"original input after detach");
    presenterDrag.Stop();
    window.SetTitleBar(nullptr);
    tabs.TabStripFooter(nullptr);
    Check(SendMessageW(h,WM_APP+40,17,0)==ERROR_NOT_SUPPORTED && !TabLights() && !CaptionState(h),
          "ordinary tabs without a drag footer left unchanged");
    evidence<<"PASS TabView lifecycle"<<std::endl;
    exitTest=true; PostMessageW(h,WM_CLOSE,0,0);return;
   }
  }
  SetTimer(h,0x5b50,220,nullptr);
 } catch(winrt::hresult_error const& e) {
  evidence<<"error="<<std::hex<<e.code().value<<" "<<winrt::to_string(e.message())<<std::endl;
  exitTest=true;PostMessageW(h,WM_CLOSE,0,0);
 }
}
const bool controllerTabs = wcsstr(GetCommandLineW(),L"--controller-tabs") != nullptr;
void TabControllerState(HWND h, char const* stage) {
 evidence<<stage<<" visible="<<IsWindowVisible(h)<<" title="<<tabs.IsLoaded()<<" drag="<<tabDrag.IsLoaded()
         <<" watch="<<presenterDrag.Active()<<" owner="<<!!GetPropW(h,styler::OwnerProperty)
         <<" pending="<<!!GetPropW(h,styler::PendingShowProperty)
         <<" request="<<!!GetPropW(h,styler::RequestProperty)
         <<" children="<<x::Media::VisualTreeHelper::GetChildrenCount(tabs)<<std::endl;
}
const bool unconfirmedTabs=wcsstr(GetCommandLineW(),L"--unconfirmed-tabs")!=nullptr;
const bool retireTabs=wcsstr(GetCommandLineW(),L"--retire-tabs")!=nullptr;
bool PlainTabs(HWND h) {
 return !GetPropW(h,styler::OwnerProperty) && !TabLights() && !TabPanel().ColumnDefinitions().Size() &&
        !CaptionState(h) && !styler::IsOriginalTitlePending(h) && tabs.TabStripHeader()==tabAction &&
        tabs.TabStripFooter()==tabDrag && !GetPropW(h,styler::tab_route::View) &&
        !GetPropW(h,styler::tab_route::Footer) && !GetPropW(h,styler::tab_route::Ready);
}
const bool fastMirror=wcsstr(GetCommandLineW(),L"--early-mirror")!=nullptr;
void MirrorControllerTabs(HWND h) {
 if(!unconfirmedTabs) {
  pageLights=TabLights();
  Check(WatchCaption(h),"watch native controls during controller transitions");
 }
 ControllerFrame(h,1);
 tabs.FlowDirection(x::FlowDirection::RightToLeft);
}
void ControllerTabCommands(HWND h) {
 try {
  Check(tabTools==1 && tabAdds==1 && tabs.TabItems().Size()==3 && TabLayout(h) &&
        !captionRestores,"controller tools and add");
  if(retireTabs) {
   StopCaptionWatch(h);
   auto red=TabLights().Children().GetAt(0).as<c::Button>();
   red.Click([this,h](auto const&,auto const&){
    ++pendingClicks;
    presenterDrag.Stop();
    ControllerFrame(h,3);
   });
   InvokeDialog(red);
  } else if(wcsstr(GetCommandLineW(),L"--rebuild-tabs")) {
   tabs.TabItems().RemoveAt(2);
   tabs.SelectedIndex(0);
   firstTab.Content().as<c::TextBox>().Select(1,3);
   ControllerFrame(h,4);
   RebuildTabTitle(h);
  } else StopCaptionWatch(h);
 } catch(...) {evidence<<"FAIL controller commands"<<std::endl;}
}
void ControllerFrame(HWND h,int phase) {
 renderingToken=x::Media::CompositionTarget::Rendering([this,h,phase](auto const&,auto const&){
  x::Media::CompositionTarget::Rendering(renderingToken);
  try {
   if(unconfirmedTabs) {
    Check(PlainTabs(h),"unconfirmed mirror unchanged");
    bool hit=TabHit(h,firstTab,HTCLIENT);
    evidence<<"stock early tab hit="<<hit<<std::endl;
   } else if(phase==4) {
    TabControllerState(h,"rebuilt-render");
    evidence<<"restores="<<captionRestores<<" prior-columns="<<previousTabPanel.ColumnDefinitions().Size()<<std::endl;
    Check(TabLayout(h) && previousTabPanel!=TabPanel() && !previousTabPanel.ColumnDefinitions().Size() &&
          c::Grid::GetColumnSpan(previousTabBody)==1 && !c::Grid::GetColumn(previousTabRow) &&
          retainedTabEditor.SelectedText()==L"irs" && !captionRestores,"controller rebuilt first render");
    StopCaptionWatch(h);
   } else if(phase==3) {
    TabControllerState(h,"retired");
    exitTest=true;
    Check(PlainTabs(h) && pendingClicks==1 && !vetoed && TabHit(h,tabAction,HTCLIENT) && TabHit(h,tabDrag,HTCAPTION),
          "retired title restores caption, tools and drag");
   } else if(phase==1) {
    Check(TabLayout(h) && TabLights()==pageLights && presenterDrag.Updates()==1,"controller mirror first render");
    tabs.DispatcherQueue().TryEnqueue([this,h](){
     ControllerFrame(h,2);
     root.RequestedTheme(x::ElementTheme::Dark);
     tabs.FlowDirection(x::FlowDirection::LeftToRight);
    });
   } else {
    Check(TabLayout(h) && TabLights()==pageLights && !captionRestores,"controller theme first render");
    tabs.DispatcherQueue().TryEnqueue([this,h](){
     InvokeDialog(tabAction);
     InvokeDialog(TabButton(tabs,L"AddButton"));
     SetTimer(h,0x5b59,300,nullptr);
    });
   }
  } catch(...) {evidence<<"FAIL controller phase "<<phase<<std::endl;}
 });
}
void ObserveTabController(HWND h) {
 if(!unconfirmedTabs) {
  Check(presenterDrag.PrepareTabs(window,tabs,tabDrag),"registered host drag before show");
  styler::PresenterDragBinding duplicate;
  Check(!duplicate.PrepareTabs(window,tabs,tabDrag),"duplicate binding rejected");
 }
 tabDrag.Loaded([this,h](auto const&,auto const&){
  if(unconfirmedTabs) Check(presenterDrag.Watch(window,tabs,tabDrag),"stock drag watch only");
  TabControllerState(h,"loaded");
 });
 if(retireTabs) window.AppWindow().Closing([this](auto const&,auto const& e){
  if(pendingClicks && !exitTest) {++vetoed;e.Cancel(true);evidence<<"FAIL stale close delivered"<<std::endl;}
 });
 window.Closed([this](auto const&,auto const&){
  presenterDrag.Stop();
  evidence<<"closed"<<std::endl;
  x::Application::Current().Exit();
 });
 renderingToken=x::Media::CompositionTarget::Rendering([this,h](auto const&,auto const&){
  x::Media::CompositionTarget::Rendering(renderingToken);
  bool valid=false;
  try {
   TabControllerState(h,"render");
   if(unconfirmedTabs) {
    Check(PlainTabs(h),"unconfirmed footer unchanged");
   } else {
    valid=GetPropW(h,styler::OwnerProperty) && TabLayout(h);
   }
   if(valid || unconfirmedTabs) {
    if(fastMirror || unconfirmedTabs) tabs.DispatcherQueue().TryEnqueue([this,h](){MirrorControllerTabs(h);});
    else SetTimer(h,0x5b58,350,nullptr); // One user action after the stock entrance animation.
   }
  } catch(...) {evidence<<"FAIL controller render "<<std::hex<<winrt::to_hresult()<<std::endl;}
  SetPropW(h,styler::SamplePaintStateProperty,reinterpret_cast<HANDLE>(UINT_PTR(valid?2:3)));
  if(!unconfirmedTabs) evidence<<(valid?"PASS ":"FAIL ")<<"controller first TabView render"<<std::endl;
 });
 TabControllerState(h,"activate");
 window.Activate();
}
void StartTabTitle() {
 evidence.open("tabs.log");
 wchar_t desktop[160]{};DWORD length{};
 Check(GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()),UOI_NAME,desktop,sizeof desktop,&length) &&
       std::wstring_view(desktop).find(L"WindowChanger-StartupTest-Capture-")==0,"isolated desktop");
 root=c::Grid();
 tabs=c::TabView();
 tabs.Name(L"TabView");
 tabDrag=c::Grid();
 tabDrag.Name(L"DragRegion");
 tabDrag.Background(x::Media::SolidColorBrush({0,0,0,0}));
 tabs.TabStripFooter(tabDrag);
 for(auto label:{L"First document",L"Second document"}) {
  c::TabViewItem tab;tab.Header(winrt::box_value(label));tab.IsClosable(true);
  c::TextBox content; content.Text(label);tab.Content(content);
  tabs.TabItems().Append(tab);
  if(!firstTab) firstTab=tab;
 }
 tabs.SelectedIndex(0);
 tabAction=c::Button();tabAction.Content(winrt::box_value(L"Tools"));
 tabAction.Click([this](auto const&,auto const&){++tabTools;});
 tabs.TabStripHeader(tabAction);
 BindTabCommands();
 root.Children().Append(tabs);
 window.Content(root);
 window.SetTitleBar(tabDrag);
 HWND h{};winrt::check_hresult(window.as<IWindowNative>()->get_WindowHandle(&h));
 if(wcsstr(GetCommandLineW(),L"--owned-tabs")) OpenEditorOwner(h);
 SetWindowSubclass(h,TestMessages,0x4d545354,reinterpret_cast<DWORD_PTR>(this));
 if(controllerTabs) { ObserveTabController(h);return; }
 tabDrag.Loaded([this,h](auto const&,auto const&){
  if(testAdapter || stockTabTemplate) {
   window.SetTitleBar(tabDrag);
   evidence<<"rebound="<<presenterDrag.Watch(window,tabs,tabDrag)<<std::endl;
   return;
  }
  evidence<<"watch="<<presenterDrag.Watch(window,tabs,tabDrag)<<std::endl;
  evidence<<"attach="<<SendMessageW(h,WM_APP+40,17,0)<<std::endl;
 });
 window.AppWindow().Closing([this](auto const&,auto const& e){if(!exitTest){++vetoed;e.Cancel(true);}});
 window.Closed([this,h](auto const&,auto const& args){
  presenterDrag.Stop();
  auto editor=firstTab.Content().as<c::TextBox>();
  if(editor.FocusState()!=x::FocusState::Unfocused) styler::ReleaseClosingEditorFocus(args,editor,tabAction);
  if(editorOwner && step==16) {
   closedWithSelection=editor.SelectedText()==L"irs";
   pageEditor=editor;
   retainedTabEditor=nullptr;previousTabPanel=nullptr;previousTabRow=nullptr;previousTabBody=nullptr;
   tabs=nullptr;firstTab=nullptr;tabDrag=nullptr;tabAction=nullptr;pageLights=nullptr;retiredKey=nullptr;
   AfterEditorClosed(h);
  } else x::Application::Current().Exit();
 });
 if(!stockTabTemplate) ObserveTabs(h);
 window.Activate();
 SetTimer(h,0x5b50,350,nullptr);
}
