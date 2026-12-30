// The host gives WinUI its own drag element. No custom input rectangles.
bool presenterPage=wcsstr(GetCommandLineW(),L"--presenter-title")!=nullptr;
c::ContentControl templateOwner{nullptr};
c::ContentPresenter titleSlot{nullptr};
c::StackPanel fullCommands{nullptr};
c::TextBox query{nullptr};
c::Button presenterHelp{nullptr};
c::Grid oldPanel{nullptr};
c::ContentPresenter oldSlot{nullptr};
c::ColumnDefinition savedStar{nullptr}, savedAuto{nullptr}, retiredStar{nullptr}, retiredAuto{nullptr};
unsigned exitFullClicks{};
styler::PresenterDragBinding presenterDrag;
double priorDragWidth{};
c::ColumnDefinition formerTrack{nullptr};
bool PresenterInputFrame() {
 auto h=reinterpret_cast<HWND>(window.AppWindow().Id().Value);
 auto hit=[&](x::FrameworkElement const& element) {
  auto p=Center(h,element);
  return SendMessageW(h,WM_NCHITTEST,0,MAKELPARAM(p.x,p.y));
 };
 auto command=suggest ? EditorPart<c::Button>(suggest,L"QueryButton") : action;
 auto input=suggest ? suggest.as<x::FrameworkElement>() : query.as<x::FrameworkElement>();
 auto a=command ? hit(command) : -1, b=hit(input), d=hit(dragSurface);
 evidence<<"presenter frame step="<<step<<" command="<<a<<" input="<<b<<" drag="<<d
         <<" updates="<<presenterDrag.Updates()<<" pending="<<presenterDrag.Pending()<<std::endl;
 return !presenterDrag.Pending() && a==HTCLIENT && b==HTCLIENT && d==HTCAPTION;
}
void LoadFullCommands() {
 fullCommands=c::StackPanel();
 fullCommands.Name(L"PartFullscreenSystemButtonsStackPanel");
 fullCommands.Visibility(x::Visibility::Collapsed);
 fullCommands.HorizontalAlignment(x::HorizontalAlignment::Right);
 fullCommands.Orientation(c::Orientation::Horizontal);
 c::Grid::SetColumn(fullCommands,1);
 for(auto name:{L"PartMinimizeWindowButton",L"PartExitFullScreenButton",L"PartCloseWindowButton"}) {
  c::Button key; key.Name(name); key.Content(winrt::box_value(winrt::hstring(name)));
  fullCommands.Children().Append(key);
 }
 fullCommands.Children().GetAt(1).as<c::Button>().Click([this](auto const&,auto const&){++exitFullClicks;});
 title.Children().Append(fullCommands);
}
bool ColumnsRestored(c::Grid const& grid,c::ColumnDefinition const& star,c::ColumnDefinition const& tail) {
 auto defs=grid.ColumnDefinitions();
 if(!star) return !defs.Size();
 return defs.Size()==2 && defs.GetAt(0)==star && defs.GetAt(1)==tail &&
     star.Width().GridUnitType==x::GridUnitType::Star && star.Width().Value==2 &&
     tail.Width().GridUnitType==x::GridUnitType::Auto;
}

void PresenterContent() {
 c::Grid content; content.Height(48);
 for(auto unit:{x::GridUnitType::Auto,x::GridUnitType::Star,x::GridUnitType::Auto}) {
  c::ColumnDefinition def; def.Width({1,unit}); content.ColumnDefinitions().Append(def);
 }
 action=c::Button(); action.Content(winrt::box_value(L"Back"));
 action.Click([this](auto const&,auto const&){++actionClicks;});
 dragSurface=c::Border(); dragSurface.Background(x::Media::SolidColorBrush({0,0,0,0}));
 query=c::TextBox(); query.Text(L"Search text");
 c::Grid::SetColumn(dragSurface,1); c::Grid::SetColumn(query,2);
 content.Children().Append(action); content.Children().Append(dragSurface); content.Children().Append(query);
 templateOwner.Content(content);
}
void SetPresenterTemplate(bool deferred=false) {
 auto markup=deferred ? LR"(
  <ControlTemplate xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation"
   xmlns:x="http://schemas.microsoft.com/winfx/2006/xaml" TargetType="ContentControl">
   <Grid>
    <Grid.ColumnDefinitions><ColumnDefinition Width="2*"/><ColumnDefinition Width="Auto"/></Grid.ColumnDefinitions>
    <ContentPresenter x:Name="PartTitleBarPresenter" Grid.Column="0" Content="{TemplateBinding Content}"
        HorizontalContentAlignment="Stretch" VerticalContentAlignment="Stretch"/>
   </Grid>
  </ControlTemplate>)" : LR"(
  <ControlTemplate xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation"
   xmlns:x="http://schemas.microsoft.com/winfx/2006/xaml" TargetType="ContentControl">
   <Grid>
    <ContentPresenter x:Name="PartTitleBarPresenter" Content="{TemplateBinding Content}"
        HorizontalContentAlignment="Stretch" VerticalContentAlignment="Stretch"/>
    <StackPanel x:Name="PartFullscreenSystemButtonsStackPanel" Orientation="Horizontal" Visibility="Collapsed">
     <Button x:Name="PartMinimizeWindowButton"/><Button x:Name="PartExitFullScreenButton"/>
     <Button x:Name="PartCloseWindowButton"/>
    </StackPanel>
   </Grid>
  </ControlTemplate>)";
 templateOwner.Template(x::Markup::XamlReader::Load(markup).as<c::ControlTemplate>());
 templateOwner.ApplyTemplate();
 title=x::Media::VisualTreeHelper::GetChild(templateOwner,0).as<c::Grid>();
 titleSlot=title.Children().GetAt(0).as<c::ContentPresenter>();
 fullCommands=deferred ? nullptr : title.Children().GetAt(1).as<c::StackPanel>();
 savedStar=deferred ? title.ColumnDefinitions().GetAt(0) : nullptr;
 savedAuto=deferred ? title.ColumnDefinitions().GetAt(1) : nullptr;
}
void CreatePresenterPage() {
 c::Page page; root=c::Grid();
 c::RowDefinition first; first.Height({1,x::GridUnitType::Auto});
 root.RowDefinitions().Append(first); root.RowDefinitions().Append(c::RowDefinition());
 templateOwner=c::ContentControl();
 templateOwner.VerticalAlignment(x::VerticalAlignment::Top);
 PresenterContent();
 navigationBody=c::Frame(); c::Grid::SetRow(navigationBody,1);
 root.Children().Append(navigationBody); root.Children().Append(templateOwner);
 page.Content(root);
 SetPresenterTemplate(true);
 if(step) LoadFullCommands();
 shell.Content(page);
 window.SetTitleBar(dragSurface);
}
bool PresenterReady(c::StackPanel const& lights) {
 auto defs=title.ColumnDefinitions();
 bool rtl=title.FlowDirection()==x::FlowDirection::RightToLeft;
 if(savedStar && (defs.Size()!=3 || defs.GetAt(rtl ? 0 : 1)!=savedStar || defs.GetAt(rtl ? 1 : 2)!=savedAuto ||
    savedStar.Width().Value!=2 || c::Grid::GetColumn(lights)!=(rtl ? 2 : 0))) return false;
 if(!savedStar && defs.Size()!=2) return false;
 return lights.Parent()==title && !root.ColumnDefinitions().Size() && root.Children().Size()==2 &&
   c::Grid::GetColumnSpan(navigationBody)==1 &&
   (!fullCommands || (fullCommands.Visibility()==x::Visibility::Collapsed &&
    c::Grid::GetColumn(fullCommands)==int(bool(savedStar)) && fullCommands.Children().Size()==3 &&
    fullCommands.Children().GetAt(1).as<c::Button>().IsEnabled())) &&
   titleSlot.Content()==templateOwner.Content() && c::Grid::GetColumn(titleSlot)!=c::Grid::GetColumn(lights) &&
   dragSurface.ActualWidth()>0 && (suggest ?
     searchControl.IsLoaded() && suggest.IsLoaded() && suggest.ActualWidth()>0 && suggest.Text()==L"More input" :
     action.IsEnabled() && query.Text()==L"Search text" && action.ActualWidth()>0);
}
bool ExercisePresenter(HWND h) {
 auto hit=[&](x::FrameworkElement const& element) {
  auto p=Center(h,element);
  return SendMessageW(h,WM_NCHITTEST,0,MAKELPARAM(p.x,p.y));
 };
 switch(step++) {
 case 0:
  Check(firstRebuiltFrame && ObservedNavigation(),"first presenter frame and unchanged body");
  Check(!fullCommands && title.Children().Size()==2,"two original columns, no forced full-screen controls");
  pageLights=Strip();
  Check(WatchCaption(h),
        "watch native controls during template changes");
  Check(hit(dragSurface)==HTCAPTION && hit(action)==HTCLIENT && hit(query)==HTCLIENT,"drag and commands separated");
  for(auto child:pageLights.Children()) Check(hit(child.as<c::Button>())==HTCLIENT,"light outside native drag");
  Check(!presenterDrag.Watch(window,navigationBody,dragSurface) &&
        presenterDrag.Watch(window,title,dragSurface) && !presenterDrag.Pending(),
        "watch only the original drag inside this presenter");
  InvokeDialog(action.as<c::Button>()); query.Select(1,3);
  LoadFullCommands();
  ObserveNavigationFrame(); title.FlowDirection(x::FlowDirection::RightToLeft);
  Check(presenterDrag.Pending() && !presenterDrag.Updates(),"queue one command drag refresh after layout");
  break;
 case 1:
  Check(!presenterDrag.Pending() && presenterDrag.Updates()==1,"one automatic command drag refresh");
  Check(firstRebuiltFrame && ObservedNavigation() && pageLights==Strip() && actionClicks==1 &&
    query.SelectionStart()==1 && query.SelectionLength()==3,"mirrored first frame, selection and original action");
  evidence<<"mirrored back="<<hit(action)<<" query="<<hit(query)<<" drag="<<hit(dragSurface)<<std::endl;
  Check(hit(dragSurface)==HTCAPTION && hit(action)==HTCLIENT && hit(query)==HTCLIENT,
        "mirrored drag and commands separated");
  uint32_t index;
  Check(title.Children().IndexOf(fullCommands,index) && c::Grid::GetColumn(fullCommands)==1,
    "late full-screen group keeps its own attached column");
  title.Children().RemoveAt(index);
  fullCommands=nullptr;
  title.ClearValue(x::FrameworkElement::FlowDirectionProperty());
  Check(presenterDrag.Pending(),"old route has queued update at content change");
  presenterDrag.Stop();
  ObserveNavigationFrame(); PresenterContent(); window.SetTitleBar(dragSurface);
  break;
 case 2:
  Check(firstRebuiltFrame && ObservedNavigation() && pageLights==Strip(),"presenter content changed in place");
  Check(!presenterDrag.Active() && !presenterDrag.Pending() && hit(dragSurface)==HTCAPTION &&
    hit(action)==HTCLIENT && hit(query)==HTCLIENT,"cancel queued update without touching replacement drag");
  retiredStar=savedStar; retiredAuto=savedAuto;
  oldPanel=title; oldSlot=titleSlot; ObserveNavigationFrame(); SetPresenterTemplate();
  window.SetTitleBar(dragSurface);
  break;
 case 3:
  Check(firstRebuiltFrame && ObservedNavigation() && pageLights==Strip() &&
    ColumnsRestored(oldPanel,retiredStar,retiredAuto) && oldPanel.Children().Size()==1 && !c::Grid::GetColumn(oldSlot),"new template reuses strip and restores retired panel");
  InvokeDialog(Strip().Children().GetAt(0).as<c::Button>());
  break;
 case 4:
  Check(vetoed==1,"cancelable window command");
  oldPanel=title; oldSlot=titleSlot; ObserveNavigationFrame(); CreatePresenterPage();
  Check(pageLights==Strip() && !oldPanel.ColumnDefinitions().Size() && !c::Grid::GetColumn(oldSlot),
      "page replacement restores old presenter synchronously");
  break;
 case 5:
  Check(firstRebuiltFrame && ObservedNavigation() && pageLights==Strip(),"first render of replacement page");
  Check(!captionRestores && watchedCaption==CaptionHost(h),"no native show or enable while switching");
  StopCaptionWatch(h);
  Check(SendMessageW(h,styler::DetachMessage(),WPARAM(h),0)==styler::Acknowledged,"presenter detach");
  break;
 case 6:
  Check(!Strip() && ColumnsRestored(title,savedStar,savedAuto) && !c::Grid::GetColumn(titleSlot) &&
    !root.ColumnDefinitions().Size() && CaptionState(h)==0,"restored system buttons and template columns");
  Check(SendMessageW(h,WM_APP+40,9,0)==ERROR_NOT_SUPPORTED && !Strip() && CaptionState(h)==0,
        "no automatic presenter claim without host drag contract");
  fullCommands.Visibility(x::Visibility::Visible);
  Check(SendMessageW(h,WM_APP+40,17,0)==ERROR_NOT_SUPPORTED && !Strip() &&
    fullCommands.Children().GetAt(1).as<c::Button>().IsEnabled() && CaptionState(h)==0,
    "full-screen commands left intact");
  InvokeDialog(fullCommands.Children().GetAt(1).as<c::Button>());
  break;
 case 7:
  Check(exitFullClicks==1 && ColumnsRestored(title,savedStar,savedAuto),"full-screen exit uses original handler");
  fullCommands.Visibility(x::Visibility::Collapsed);
  Check(!SendMessageW(h,WM_APP+40,17,0) && Strip(),"return from separate command group");
  ObserveNavigationFrame();
  break;
 case 8: {
  Check(firstRebuiltFrame && ObservedNavigation(),"restored title on first render after command switch");
  Check(SendMessageW(h,styler::DetachMessage(),WPARAM(h),0)==styler::Acknowledged &&
    ColumnsRestored(title,savedStar,savedAuto),"second detach preserves both original columns");
  savedStar.MaxWidth(320);
  Check(SendMessageW(h,WM_APP+40,17,0)==ERROR_NOT_SUPPORTED && !Strip() && CaptionState(h)==0,
    "bounded presenter preserves native caption");
  savedStar.ClearValue(c::ColumnDefinition::MaxWidthProperty());
  savedStar.Width({0,x::GridUnitType::Star});
  Check(SendMessageW(h,WM_APP+40,17,0)==ERROR_NOT_SUPPORTED && !Strip() && CaptionState(h)==0,
    "zero-width presenter keeps system controls");
  savedStar.Width({2,x::GridUnitType::Star});
  auto content=templateOwner.Content().as<c::Grid>();
  content.Visibility(x::Visibility::Collapsed);
  Check(SendMessageW(h,WM_APP+40,17,0)==ERROR_NOT_SUPPORTED && !Strip() && CaptionState(h)==0,
    "collapsed presenter content keeps system controls");
  content.Visibility(x::Visibility::Visible);
  templateOwner.Content(c::Grid()); templateOwner.UpdateLayout();
  Check(titleSlot.Content()==templateOwner.Content() && SendMessageW(h,WM_APP+40,17,0)==ERROR_NOT_SUPPORTED &&
    !Strip() && CaptionState(h)==0,"empty template cannot create a title");
  templateOwner.Content(content); templateOwner.UpdateLayout();
  title.Children().Append(c::Button());
  Check(SendMessageW(h,WM_APP+40,17,0)==ERROR_NOT_SUPPORTED && !Strip() && CaptionState(h)==0,
    "unknown template sibling preserved");
  title.Children().RemoveAtEnd();
  // Only the search component supplies visible content. An empty Border
  // serves as the host's drag region and must not qualify by itself.
  c::Grid row; row.Height(48);
  // Native controls own the right end when detached. Keep the two
  // interchangeable content columns inside the host's outer star tracks.
  for(auto unit:{x::GridUnitType::Star,x::GridUnitType::Star,x::GridUnitType::Auto,x::GridUnitType::Star}) {
   c::ColumnDefinition def; def.Width({1,unit}); row.ColumnDefinitions().Append(def);
  }
  dragSurface=c::Border(); c::Grid::SetColumn(dragSurface,1); row.Children().Append(dragSurface);
  presenterHelp=c::Button(); presenterHelp.Content(winrt::box_value(L"Help"));
  navigationBody.as<c::Frame>().Content(presenterHelp);
  CreateSearch(true); c::Grid::SetColumn(searchControl,2);
  row.Children().Append(searchControl);
  Check(!styler::RefreshPresenterDrag(window,dragSurface) && !presenterDrag.Watch(window,title,dragSurface),
        "unloaded drag rejected without changing current route");
  templateOwner.Content(row); window.SetTitleBar(dragSurface); templateOwner.UpdateLayout();
  break;
 }
 case 9: {
  auto submit=EditorPart<c::Button>(suggest,L"QueryButton");
  Check(hit(suggest)==HTCLIENT && submit && hit(submit)==HTCLIENT && hit(dragSurface)==HTCAPTION,
    "stock search and submit separate from drag and native controls");
  auto extra=searchGrid.Children().GetAt(1);
  extra.IsHitTestVisible(true);
  Check(SendMessageW(h,WM_APP+40,17,0)==ERROR_NOT_SUPPORTED && !Strip() && CaptionState(h)==0,
    "interactive search decoration leaves native presenter untouched");
  extra.IsHitTestVisible(false);
  headerEditor=EditorPart<c::TextBox>(suggest);
  Check(headerEditor && headerEditor.Focus(x::FocusState::Keyboard),"focus original presenter search");
  headerEditor.Select(5,5);
  auto options=winrt::single_threaded_observable_vector<winrt::Windows::Foundation::IInspectable>();
  options.Append(winrt::box_value(L"More input A")); options.Append(winrt::box_value(L"More input B"));
  suggest.ItemsSource(options); suggest.IsSuggestionListOpen(true);
  break;
 }
 case 10:
  Check(SuggestionsVisible(),"suggestions available in stock presenter");
  Check(!SendMessageW(h,WM_APP+40,17,0) && Strip(),"search-only presenter attached");
  pageLights=Strip(); ObserveNavigationFrame();
  break;
 case 11:
  Check(firstRebuiltFrame && ObservedNavigation() && SuggestionsVisible() &&
    hit(dragSurface)==HTCAPTION && hit(headerEditor)==HTCLIENT,"presenter search input separate from drag");
  Check(presenterDrag.Watch(window,title,dragSurface),"watch search drag after template and page replacement");
  ObserveNavigationFrame(); title.FlowDirection(x::FlowDirection::RightToLeft);
  Check(presenterDrag.Pending() && !presenterDrag.Updates(),"queue one search drag refresh after layout");
  break;
 case 12: {
  Check(!presenterDrag.Pending() && presenterDrag.Updates()==1,"one automatic search drag refresh");
  auto submit=EditorPart<c::Button>(suggest,L"QueryButton");
  // The popup can change Keyboard to Pointer while retaining the same editor.
  auto focused=x::Input::FocusManager::GetFocusedElement(suggest.XamlRoot())==headerEditor;
  evidence<<"presenter focus owner="<<focused<<" selection="<<winrt::to_string(headerEditor.SelectedText())
          <<" submit="<<(submit ? hit(submit) : -1)<<" drag="<<hit(dragSurface)<<std::endl;
  Check(firstRebuiltFrame && ObservedNavigation() && pageLights==Strip() && SuggestionsVisible() &&
    focused && headerEditor.FocusState()!=x::FocusState::Unfocused && headerEditor.SelectedText()==L"input" &&
    submit && submit.IsEnabled() && hit(submit)==HTCLIENT && hit(dragSurface)==HTCAPTION,
    "mirrored presenter keeps search focus, selection, popup and query action");
  for(auto child:pageLights.Children()) Check(hit(child.as<c::Button>())==HTCLIENT,"mirrored light outside native drag");
  InvokeDialog(submit);
  break;
 }
 case 13: {
  Check(queryCalls==1 && lastQuery==L"More input","presenter query submitted once");
  suggest.IsSuggestionListOpen(false);
  auto old=suggest;
  auto row=templateOwner.Content().as<c::Grid>();
  CreateSearch(false); c::Grid::SetColumn(searchControl,2);
  ObserveNavigationFrame(); row.Children().SetAt(1,searchControl);
  Check(old!=suggest,"new search identity");
  break;
 }
 case 14: {
  Check(firstRebuiltFrame && ObservedNavigation() && pageLights==Strip() && !searchGrid.IsLoaded() &&
    hit(suggest)==HTCLIENT,"direct search replaces wrapper without replacing lights");
  Check(presenterDrag.Updates()==1 && !presenterDrag.Pending(),"no refresh for unrelated search layout");
  auto row=templateOwner.Content().as<c::Grid>();
  priorDragWidth=dragSurface.ActualWidth();
  ObserveNavigationFrame();
  row.ColumnDefinitions().GetAt(1).Width({1,x::GridUnitType::Auto});
  row.ColumnDefinitions().GetAt(2).Width({1,x::GridUnitType::Star});
  c::Grid::SetColumn(dragSurface,2); c::Grid::SetColumn(suggest,1);
  Check(presenterDrag.Pending(),"queue drag refresh for column change");
  break;
 }
 case 15: {
  evidence<<"drag width before="<<priorDragWidth<<" after="<<dragSurface.ActualWidth()<<std::endl;
  Check(firstRebuiltFrame && ObservedNavigation() && pageLights==Strip() && presenterDrag.Updates()==2 &&
    !presenterDrag.Pending() && std::abs(priorDragWidth-dragSurface.ActualWidth())<1 &&
    hit(suggest)==HTCLIENT && hit(dragSurface)==HTCAPTION,"equal width column swap keeps search separate from drag");
  // Redistribute only the outer tracks. The drag element and its own
  // column retain their width and no property on the element changes.
  auto defs=templateOwner.Content().as<c::Grid>().ColumnDefinitions();
  ObserveNavigationFrame();
  defs.GetAt(0).Width({1.75,x::GridUnitType::Star});
  defs.GetAt(3).Width({0.25,x::GridUnitType::Star});
  break;
 }
 case 16: {
  auto submit=EditorPart<c::Button>(suggest,L"QueryButton");
  evidence<<"outer tracks drag="<<hit(dragSurface)<<" search="<<hit(suggest)
          <<" submit="<<(submit?hit(submit):-1)<<" updates="<<presenterDrag.Updates()<<std::endl;
  Check(firstRebuiltFrame && ObservedNavigation() && pageLights==Strip() &&
    std::abs(priorDragWidth-dragSurface.ActualWidth())<1 && hit(dragSurface)==HTCAPTION &&
    hit(suggest)==HTCLIENT && submit && hit(submit)==HTCLIENT && presenterDrag.Updates()==3 &&
    !presenterDrag.Pending(),"outer track changes refresh the original drag once before rendering");
  auto defs=templateOwner.Content().as<c::Grid>().ColumnDefinitions();
  ObserveNavigationFrame();
  defs.GetAt(0).Width({1,x::GridUnitType::Star});
  defs.GetAt(3).Width({1,x::GridUnitType::Star});
  break;
 }
 case 17: {
  Check(firstRebuiltFrame && ObservedNavigation() && pageLights==Strip() && presenterDrag.Updates()==4 &&
    !presenterDrag.Pending(),"restoring the outer tracks preserves the search and lamp row");
  auto defs=templateOwner.Content().as<c::Grid>().ColumnDefinitions();
  formerTrack=defs.GetAt(0);
  ObserveNavigationFrame();
  c::ColumnDefinition left,right;
  left.Width({1.75,x::GridUnitType::Star}); right.Width({0.25,x::GridUnitType::Star});
  defs.SetAt(0,left); defs.SetAt(3,right);
  break;
 }
 case 18: {
  auto submit=EditorPart<c::Button>(suggest,L"QueryButton");
  evidence<<"replaced tracks drag="<<hit(dragSurface)<<" search="<<hit(suggest)
          <<" submit="<<(submit?hit(submit):-1)<<" updates="<<presenterDrag.Updates()<<std::endl;
  Check(firstRebuiltFrame && ObservedNavigation() && pageLights==Strip() &&
    hit(dragSurface)==HTCAPTION && hit(suggest)==HTCLIENT && submit && hit(submit)==HTCLIENT,
    "new track objects keep drag off search and submit");
  formerTrack.Width({2,x::GridUnitType::Star});
  Check(presenterDrag.Updates()==5 && !presenterDrag.Pending(),"retired track no longer updates drag");
  auto defs=templateOwner.Content().as<c::Grid>().ColumnDefinitions();
  ObserveNavigationFrame();
  defs.GetAt(0).Width({1,x::GridUnitType::Star});
  defs.GetAt(3).Width({1,x::GridUnitType::Star});
  Check(presenterDrag.Pending(),"replacement tracks now drive drag updates");
  break;
 }
 case 19: {
  Check(firstRebuiltFrame && ObservedNavigation() && pageLights==Strip() &&
    presenterDrag.Updates()==6 && !presenterDrag.Pending(),"replacement track changes preserve search and lamps");
  Check(SendMessageW(h,styler::DetachMessage(),WPARAM(h),0)==styler::Acknowledged &&
    ColumnsRestored(title,savedStar,savedAuto) && !Strip() && suggest.IsLoaded() &&
    templateOwner.Content().as<c::Grid>().Children().GetAt(1)==suggest && CaptionState(h)==0,
    "presenter detach preserves replacement search and restores native controls");
  break;
 }
 case 20: {
  auto submit=EditorPart<c::Button>(suggest,L"QueryButton");
  Check(hit(suggest)==HTCLIENT && submit && hit(submit)==HTCLIENT && hit(dragSurface)==HTCAPTION,
    "restored search and submit separate from drag and native controls");
  Check(presenterDrag.Updates()==6 && !presenterDrag.Pending(),"no refresh for unrelated caption layout");
  auto row=templateOwner.Content().as<c::Grid>();
  row.ColumnDefinitions().GetAt(1).Width({1,x::GridUnitType::Star});
  row.ColumnDefinitions().GetAt(2).Width({1,x::GridUnitType::Auto});
  c::Grid::SetColumn(dragSurface,1); c::Grid::SetColumn(suggest,2);
  break;
 }
 case 21: {
  Check(hit(suggest)==HTCLIENT && hit(dragSurface)==HTCAPTION && presenterDrag.Updates()==7,
    "detached mirrored search and drag remain separate");
  c::Grid::SetColumn(dragSurface,2);
  Check(presenterDrag.Pending(),"pending change before unload");
  templateOwner.Content(nullptr);
  break;
 }
 case 22: {
  Check(!presenterDrag.Active() && !presenterDrag.Pending() && presenterDrag.Updates()==7 &&
      !dragSurface.IsLoaded(),"unloading the presenter cancels pending drag refresh");
  navigationPassed=true; return false;
 }
 }
 return true;
}
