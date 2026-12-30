// Isolated self-test only. All pointer targets come from the rendered controls.
// The adapter has no access to the test measurements or click synthesis.
c::Button retiredKey{nullptr};
bool slotFrame{},slotFocused{},closingWithLamp{};
unsigned step{};
DWORD savedStyle{}, savedEx{};
int oldInset{}, oldHeight{};
unsigned vetoed{};
x::Window childWindow{nullptr};
c::TitleBar childTitle{nullptr};
HWND childHwnd{};
bool childFirstFrame{};
bool exitTest{};
const bool searchExit=wcsstr(GetCommandLineW(),L"--search-exit-")!=nullptr;
const bool redSearchExit=wcsstr(GetCommandLineW(),L"--search-exit-Red")!=nullptr;
HWND watchedCaption{};
unsigned captionRestores{};
static LRESULT CALLBACK TraceCaption(HWND h,UINT m,WPARAM w,LPARAM l,UINT_PTR id,DWORD_PTR ref) {
 if(m==WM_NCDESTROY) RemoveWindowSubclass(h,TraceCaption,id);
 if((m==WM_STYLECHANGED && w==WPARAM(GWL_STYLE) &&
    (reinterpret_cast<STYLESTRUCT*>(l)->styleNew&(WS_VISIBLE|WS_DISABLED))!=WS_DISABLED) ||
    (m==WM_WINDOWPOSCHANGED && (reinterpret_cast<WINDOWPOS*>(l)->flags&SWP_SHOWWINDOW)) ||
    (m==WM_ENABLE && w)) ++*reinterpret_cast<unsigned*>(ref);
 return DefSubclassProc(h,m,w,l);
}
// When the framework retires the renderer entirely, observe the owner
// instead. Even a transient replacement or a restored WS_CAPTION counts.
static LRESULT CALLBACK TraceOwner(HWND h,UINT m,WPARAM w,LPARAM l,UINT_PTR id,DWORD_PTR ref) {
 if(m==WM_NCDESTROY) RemoveWindowSubclass(h,TraceOwner,id);
 if((m==WM_STYLECHANGED && w==WPARAM(GWL_STYLE) &&
     (reinterpret_cast<STYLESTRUCT*>(l)->styleNew & WS_CAPTION)==WS_CAPTION) ||
    (m==WM_PARENTNOTIFY && LOWORD(w)==WM_CREATE && CaptionHost(h)))
  ++*reinterpret_cast<unsigned*>(ref);
 return DefSubclassProc(h,m,w,l);
}
bool WatchCaption(HWND h) {
 watchedCaption=CaptionHost(h);
 if(watchedCaption) return SetWindowSubclass(watchedCaption,TraceCaption,1,DWORD_PTR(&captionRestores))!=FALSE;
 return (GetWindowLongW(h,GWL_STYLE)&WS_CAPTION)!=WS_CAPTION &&
        SetWindowSubclass(h,TraceOwner,1,DWORD_PTR(&captionRestores))!=FALSE;
}
void StopCaptionWatch(HWND h) {
 if(watchedCaption) RemoveWindowSubclass(watchedCaption,TraceCaption,1);
 else RemoveWindowSubclass(h,TraceOwner,1);
}
std::ofstream evidence;
using HeightOption=winrt::Microsoft::UI::Windowing::TitleBarHeightOption;

void DescribePage() {
 evidence<<"customization="<<winrt::Microsoft::UI::Windowing::AppWindowTitleBar::IsCustomizationSupported()
         <<" auto="<<bool(standard.try_as<c::ITitleBar2>())<<" refresh="<<(standard.try_as<c::ITitleBar2>() && standard.AutoRefreshDragRegions())
         <<" root="<<root.RowDefinitions().Size()<<" columns="<<root.ColumnDefinitions().Size()
         <<" header-bound="<<bool(standard.GetBindingExpression(c::TitleBar::LeftHeaderProperty()))<<std::endl;
 for(auto part:{root.as<x::FrameworkElement>(),standard.as<x::FrameworkElement>()}){
  auto m=part.Margin();
  evidence<<winrt::to_string(winrt::get_class_name(part))
          <<" width="<<part.Width()<<" max="<<part.MaxWidth()<<" stretch="<<(part.HorizontalAlignment()==x::HorizontalAlignment::Stretch)
          <<" margins="<<m.Left<<","<<m.Right<<","<<m.Top<<" hit="<<part.IsHitTestVisible()
          <<" row="<<c::Grid::GetRow(part)<<" rowSpan="<<c::Grid::GetRowSpan(part)<<std::endl;
 }
 if(actions) {
  auto transform=actions.RenderTransform();
  evidence<<"has-bound-row="<<(standard.LeftHeader()==actions)<<" transform="
          <<(transform?winrt::to_string(winrt::get_class_name(transform)):"none")
          <<" default-transform="<<(actions.ReadLocalValue(x::UIElement::RenderTransformProperty())==x::DependencyProperty::UnsetValue())
          <<" clip="<<bool(actions.Clip())<<" stretch="<<(actions.HorizontalAlignment()==x::HorizontalAlignment::Stretch)
          <<" opacity="<<actions.Opacity()<<" width="<<actions.Width()<<" max="<<actions.MaxWidth()<<std::endl;
 }
 if(hostCheck) return;
 for(auto src:styler::research::winui::Roots()){
  auto node=src.Content();
  if(!node) continue;
  auto chrome=node.try_as<c::ContentControl>();
  evidence<<"root="<<winrt::to_string(winrt::get_class_name(node))<<" chrome="<<bool(chrome)
          <<" page="<<(chrome && chrome.Content()==root)<<" root-direct="<<(node==root)
          <<" xaml="<<bool(node.XamlRoot())<<std::endl;
 }
}
c::IconElement retainedIcon{nullptr};
c::IconSource retainedIconSource{nullptr};
x::Media::Geometry loadedPath{nullptr};
winrt::event_token pathFrame{};
bool pathRendered{}, pathReadyAtRender{};
c::PathIcon firstPathElement{nullptr};
winrt::event_token firstPathLoad{};
c::Image bitmapImage{nullptr}, startupImage{nullptr};
c::IconElement startupIcon{nullptr};
c::IconSource startupSource{nullptr};
unsigned startupWrites{},startupLoads{},startupWrong{};
x::Media::Imaging::BitmapSource bitmapPixels{nullptr};
c::Image BitmapChild(x::DependencyObject const& item, unsigned depth=0) {
 if(!item || depth>4) return nullptr;
 if(auto image=item.try_as<c::Image>()) return image;
 auto count=x::Media::VisualTreeHelper::GetChildrenCount(item);
 for(int i=0;i<count;++i)
  if(auto found=BitmapChild(x::Media::VisualTreeHelper::GetChild(item,i),depth+1)) return found;
 return nullptr;
}
c::TitleBarTemplateSettings iconSettings{nullptr};
unsigned iconUnloads{},settingsWrites{},wrongIcon{};
winrt::event_token iconFrames{};
unsigned deliveredIcons{},invalidIcons{};
bool IconFrame(HWND h) {
 namespace input=winrt::Microsoft::UI::Input;
 if(!retainedIcon || !standard || !iconSettings || !standard.TemplateSettings()) return false;
 auto part=Part(L"PART_Icon");
 bool same=standard.TemplateSettings()==iconSettings && iconSettings.IconElement()==retainedIcon &&
           standard.IconSource()==retainedIconSource && !wrongIcon;
 if(same && bitmapImage) {
  auto binding=retainedIconSource.as<c::BitmapIconSource>();
  auto bitmap=retainedIcon.as<c::BitmapIcon>();
  same=bitmapImage==BitmapChild(bitmap) && bitmapImage.IsLoaded() && bitmapImage.ActualWidth()>0 &&
       bitmapImage.ActualHeight()>0 && bitmapImage.Source()==bitmapPixels &&
       bitmapPixels.PixelWidth()>0 && bitmapPixels.PixelHeight()>0 &&
       binding.UriSource() && bitmap.UriSource() && binding.UriSource().Equals(bitmap.UriSource()) &&
       bitmap.ShowAsMonochrome()==binding.ShowAsMonochrome() &&
       bitmap.ShowAsMonochrome()==bool(wcsstr(GetCommandLineW(),L"--monochrome"));
 }
 if(same && loadedPath)
  same=retainedIcon.as<c::PathIcon>().Data()==loadedPath &&
       retainedIconSource.as<c::PathIconSource>().Data()==loadedPath;
 auto visible=[](x::FrameworkElement const& e) {
  return e && e.IsLoaded() && e.XamlRoot() && e.Visibility()==x::Visibility::Visible &&
         e.Opacity()>0 && e.ActualWidth()>0 && e.ActualHeight()>0;
 };
 bool shown=visible(retainedIcon) && visible(part);
 bool route=false;
 auto src=input::InputNonClientPointerSource::GetForWindowId(window.AppWindow().Id());
 auto point=Center(h,retainedIcon);
 ScreenToClient(h,&point);
 auto rects=src.GetRegionRects(input::NonClientRegionKind::Icon);
 for(auto r:rects)
  if(point.x>=r.X && point.x<r.X+r.Width && point.y>=r.Y && point.y<r.Y+r.Height) route=true;
 if(!route && invalidIcons<2 && part) {
  auto center=Center(h,part);
  ScreenToClient(h,&center);
  auto bounds=part.TransformToVisual(nullptr).TransformBounds(
      {0,0,float(part.ActualWidth()),float(part.ActualHeight())});
  const auto scale=part.XamlRoot().RasterizationScale();
  if(oldStandard && oldStandard.TemplateSettings()) {
   auto retiredIcon=oldStandard.TemplateSettings().IconElement();
   evidence<<"retired page loaded="<<oldStandard.IsLoaded()<<" root="<<bool(oldStandard.XamlRoot())
           <<" visible="<<(oldStandard.Visibility()==x::Visibility::Visible)
           <<" same root="<<(oldStandard.XamlRoot()==standard.XamlRoot());
   if(retiredIcon && retiredIcon.XamlRoot())
    evidence<<" retired icon left="<<retiredIcon.TransformToVisual(nullptr).TransformPoint({0,0}).X*scale;
   evidence<<std::endl;
  }
  evidence<<"icon route mismatch element="<<point.x<<","<<point.y<<" slot="<<center.x<<","<<center.y
          <<" rendered="<<bounds.X*scale<<","<<bounds.Y*scale<<","<<bounds.Width*scale<<","<<bounds.Height*scale;
  for(auto r:rects) evidence<<" registered="<<r.X<<","<<r.Y<<","<<r.Width<<","<<r.Height;
  evidence<<std::endl;
 }
 if(!deliveredIcons || ((!same || !shown || !route) && invalidIcons<2))
  evidence<<"icon sample same="<<same<<" part="<<visible(part)
          <<" element="<<visible(retainedIcon)<<" loaded="<<retainedIcon.IsLoaded()
          <<" dimensions="<<retainedIcon.ActualWidth()<<","<<retainedIcon.ActualHeight()
          <<" visible="<<(retainedIcon.Visibility()==x::Visibility::Visible)
          <<" root="<<bool(retainedIcon.XamlRoot())<<" opacity="<<retainedIcon.Opacity()
          <<" parent="<<bool(x::Media::VisualTreeHelper::GetParent(retainedIcon))
          <<" routes="<<rects.size()<<" hit="<<route<<std::endl;
 return same && shown && route;
}
bool KeptIcon(HWND h) {
 if(!wcsstr(GetCommandLineW(),L"--keep-icon")) return true;
 namespace input=winrt::Microsoft::UI::Input;
 auto settings=standard.TemplateSettings();
 auto icon=settings.IconElement();
 if(!icon || !icon.IsLoaded() || !icon.ActualWidth()) return false;
 if(wcsstr(GetCommandLineW(),L"--loaded-path")) {
  auto path=icon.try_as<c::PathIcon>();
  auto source=standard.IconSource().try_as<c::PathIconSource>();
  if(!path || !source || !loadedPath || source.Data()!=loadedPath || path.Data()!=loadedPath) return false;
  if(!retainedIcon) evidence<<"static icon=Path"<<std::endl;
 }
 if(wcsstr(GetCommandLineW(),L"--icon-Bitmap") && !retainedIcon) {
  auto source=standard.IconSource().try_as<c::BitmapIconSource>();
  auto bitmap=icon.try_as<c::BitmapIcon>();
  bitmapImage=BitmapChild(icon);
  if(bitmapImage) bitmapPixels=bitmapImage.Source().try_as<x::Media::Imaging::BitmapSource>();
  evidence<<"bitmap child="<<bool(bitmapImage)<<" bitmap="<<bool(bitmap)<<" source="<<bool(source)
          <<" imageSource="<<(bitmapImage && bitmapImage.Source() ? winrt::to_string(winrt::get_class_name(bitmapImage.Source())) : "-")
          <<" size="<<(bitmapPixels ? bitmapPixels.PixelWidth() : 0)<<","<<(bitmapPixels ? bitmapPixels.PixelHeight() : 0)
          <<" monochrome="<<(bitmap && bitmap.ShowAsMonochrome())
          <<" iconChildren="<<x::Media::VisualTreeHelper::GetChildrenCount(icon)<<std::endl;
  if(!bitmap || !source || !bitmapPixels || !bitmapPixels.PixelWidth() || !bitmapPixels.PixelHeight()) return false;
  bitmapImage.RegisterPropertyChangedCallback(c::Image::SourceProperty(),[this](auto const&,auto const&){
   if(bitmapImage.Source()!=bitmapPixels) ++wrongIcon;
  });
  evidence<<"static icon=Bitmap"<<std::endl;
 }
 if(wcsstr(GetCommandLineW(),L"--icon-Symbol")) {
  auto symbol=icon.try_as<c::SymbolIcon>();
  if(!symbol || symbol.Symbol()!=c::Symbol::Document) return false;
  if(!retainedIcon) evidence<<"static icon=Symbol"<<std::endl;
 }
 if(!wcsstr(GetCommandLineW(),L"--slot-layout")) {
  // The long lifecycle replaces the entire page, including its icon.
  // Check the actual generated icon on each fresh title.
  retainedIcon=icon;
  retainedIconSource=standard.IconSource();
  iconSettings=settings;
  return IconFrame(h);
 }
 if(!retainedIcon) {
  retainedIcon=icon;
  retainedIconSource=standard.IconSource();
  iconSettings=settings;
  // Observe every framework render while this test is active. Internal
  // Unloaded events may be deferred past the corresponding Loaded event.
  iconFrames=x::Media::CompositionTarget::Rendering([this,h](auto const&,auto const&){
   ++deliveredIcons;
   try { if(!IconFrame(h)) ++invalidIcons; } catch(...) {++invalidIcons;}
  });
  icon.Unloaded([this](auto const&,auto const&){++iconUnloads;});
  // Registering Loaded on an already-realized FontIcon changes IsLoaded
  // immediately, even before attach. Sample actual render state instead.
  standard.RegisterPropertyChangedCallback(c::TitleBar::TemplateSettingsProperty(),[this](auto const&,auto const&){
   ++settingsWrites;
   if(!standard.TemplateSettings() || standard.TemplateSettings().IconElement()!=retainedIcon) ++wrongIcon;
  });
 }
 const bool routed=IconFrame(h);
 evidence<<"icon route="<<routed<<" original="<<(icon==retainedIcon)<<" settings="<<(settings==iconSettings)
         <<" writes="<<settingsWrites<<" unloaded="<<iconUnloads<<" wrong="<<wrongIcon
         <<" renders="<<deliveredIcons<<" invalid="<<invalidIcons<<std::endl;
 return routed && !invalidIcons;
}
bool HasInput(x::FrameworkElement const& e, HWND h) {
 namespace input=winrt::Microsoft::UI::Input;
 auto src=input::InputNonClientPointerSource::GetForWindowId(window.AppWindow().Id());
 auto p=Center(h,e);
 ScreenToClient(h,&p);
 for(auto r:src.GetRegionRects(input::NonClientRegionKind::Passthrough))
  if(p.x>=r.X && p.x<r.X+r.Width && p.y>=r.Y && p.y<r.Y+r.Height) return true;
 return false;
}
// A real owner keeps the UI thread alive while its editor closes. The
// owner stays stock in both cases and must still receive its own command.
x::Window editorOwner{nullptr};
c::Button ownerHelp{nullptr};
HWND editorOwnerHwnd{}, editorController{};
bool closedWithSelection{};
unsigned ownerCommands{};
winrt::weak_ref<c::TextBox> retiredEditor;
void OpenEditorOwner(HWND editor) {
 editorOwner=x::Window();
 editorOwner.Title(L"Editor owner");
 editorOwner.ExtendsContentIntoTitleBar(true);
 c::Grid ownerPage;
 c::RowDefinition first;
 first.Height({1,x::GridUnitType::Auto});
 ownerPage.RowDefinitions().Append(first);
 ownerPage.RowDefinitions().Append(c::RowDefinition());
 c::TitleBar bar;
 bar.Title(L"Owner");
 ownerHelp=c::Button();
 ownerHelp.Content(winrt::box_value(L"Owner help"));
 ownerHelp.Click([this](auto const&,auto const&){
  ++ownerCommands;
  evidence<<"editor alive at owner command="<<bool(retiredEditor.get())<<std::endl;
  PostMessageW(editorOwnerHwnd,WM_CLOSE,0,0);
 });
 bar.RightHeader(ownerHelp);
 ownerPage.Children().Append(bar);
 editorOwner.Content(ownerPage);
 editorOwner.SetTitleBar(bar);
 winrt::check_hresult(editorOwner.as<IWindowNative>()->get_WindowHandle(&editorOwnerHwnd));
 editorOwner.Closed([this](auto const&,auto const&){
  evidence<<(ownerCommands==1 && closedWithSelection ? "PASS " : "FAIL ")
          <<"owner command after closing selected editor"<<std::endl;
 });
 editorOwner.Activate();
 SetWindowLongPtr(editor,GWLP_HWNDPARENT,LONG_PTR(editorOwnerHwnd));
 Check(GetWindow(editor,GW_OWNER)==editorOwnerHwnd,"editor has an independent owner");
}
void AfterEditorClosed(HWND editor) {
 auto queue=editorOwner.DispatcherQueue();
 if(!queue.TryEnqueue(winrt::Microsoft::UI::Dispatching::DispatcherQueuePriority::Low,[this,editor]{
  try {
   Check(closedWithSelection && !IsWindow(editor),"editor closed with its keyboard selection intact");
   // Drop the finished window on the UI thread while the owner still has
   // a working dispatcher. Leave a weak reference for the exit diagnostic.
   retiredEditor=winrt::make_weak(pageEditor);
   pageEditor=nullptr;
   standard=nullptr;
   root=nullptr;
   titleFrame=nullptr;
   window=nullptr;
   evidence<<"editor alive after release="<<bool(retiredEditor.get())<<std::endl;
   Check(IsWindowVisible(editorOwnerHwnd) && !GetPropW(editorOwnerHwnd,styler::OwnerProperty) &&
         CaptionHost(editorOwnerHwnd) && !CaptionState(editorOwnerHwnd) &&
         editorOwner.AppWindow().TitleBar().RightInset()>0 && ownerHelp.IsLoaded() && ownerHelp.IsEnabled(),
         "owner still has its stock caption and help button");
   auto peer=x::Automation::Peers::FrameworkElementAutomationPeer::CreatePeerForElement(ownerHelp);
   peer.GetPattern(x::Automation::Peers::PatternInterface::Invoke).as<x::Automation::Provider::IInvokeProvider>().Invoke();
  } catch(...) {
   evidence<<"FAIL owner callback"<<std::endl;
   PostMessageW(editorOwnerHwnd,WM_CLOSE,0,0);
  }
 })) evidence<<"FAIL queue owner callback"<<std::endl;
}
c::PathIconSource NewTitlePath() {
 return x::Markup::XamlReader::Load(
      LR"(<PathIconSource xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation" Data="M0,0 L12,0 L12,12 L0,12 Z"/>)"
      ).as<c::PathIconSource>();
 }
// Exercise the stock framework without loading the title adapter. Every
// control is private to this fixture and has never entered the visual tree.
void CheckPathOwnership() {
 std::ofstream log("ownership.log");
 for(int mode=0;mode!=3;++mode) {
  auto source=NewTitlePath();
  auto shape=source.Data();
  c::TitleBar first,other;
  first.IconSource(source);
  auto slot=first.TemplateSettings();
  auto placeholder=slot.IconElement().try_as<c::PathIcon>();
  log<<"mode="<<mode<<" loaded="<<first.IsLoaded()<<" initial="<<bool(placeholder)
     <<" same="<<(placeholder && placeholder.Data()==shape)
     <<" parent="<<(placeholder && x::Media::VisualTreeHelper::GetParent(placeholder))<<std::endl;
  if(!placeholder || placeholder.Data()!=shape) continue;
  if(mode==1) { placeholder=nullptr; slot.IconElement(nullptr); }
  if(mode==2) placeholder.Data(nullptr);
  try {
   other.IconSource(source);
   auto next=other.TemplateSettings().IconElement().try_as<c::PathIcon>();
   log<<"second="<<bool(next)<<" same="<<(next && next.Data()==shape)
      <<" source="<<(source.Data()==shape)<<std::endl;
  } catch(winrt::hresult_error const& e) {
   log<<"second error="<<std::hex<<e.code().value<<std::dec<<std::endl;
  }
 }
}
void StartExercise(HWND h) {
 evidence.open("standard.log");
 wchar_t desktop[160]{}; DWORD length{};
 if(!GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()),UOI_NAME,desktop,sizeof desktop,&length) ||
    std::wstring_view(desktop).find(L"WindowChanger-StartupTest-Capture-")!=0){
  evidence<<"Not an isolated test desktop"<<std::endl;
  PostMessageW(h,WM_CLOSE,0,0);
  return;
 }
 if(wcsstr(GetCommandLineW(),L"--pending-bitmap")) {
  auto sample=[this](const char* phase){
   auto icon=standard.TemplateSettings().IconElement().try_as<c::BitmapIcon>();
   auto child=BitmapChild(icon);
   auto pixels=child && child.Source() ? child.Source().try_as<x::Media::Imaging::BitmapSource>() : nullptr;
   evidence<<"bitmap phase="<<phase<<" iconReady="<<bool(icon)
           <<" source="<<(child && child.Source() ? winrt::to_string(winrt::get_class_name(child.Source())) : "-")
           <<" bar="<<standard.IsLoaded()<<" icon="<<(icon && icon.IsLoaded())
           <<" image="<<(child && child.IsLoaded())<<" width="<<(pixels ? pixels.PixelWidth() : 0)
           <<" title="<<ObserveTitle()<<std::endl;
  };
  sample("request");
  startupSource=standard.IconSource();
  standard.Loaded([this,sample](auto const&,auto const&){
   sample("Loaded");
   if(startupIcon) return;
   startupIcon=standard.TemplateSettings().IconElement();
   startupImage=BitmapChild(startupIcon);
   if(startupImage) {
    startupImage.RegisterPropertyChangedCallback(c::Image::SourceProperty(),[this,sample](auto const&,auto const&){
     ++startupWrites;
     if(!startupImage.Source()) ++startupWrong;
     sample("Source");
    });
    startupImage.ImageOpened([this](auto const&,auto const&){++startupLoads;});
   }
   standard.RegisterPropertyChangedCallback(c::TitleBar::TemplateSettingsProperty(),[this](auto const&,auto const&){
    if(!standard.TemplateSettings() || standard.TemplateSettings().IconElement()!=startupIcon ||
       standard.IconSource()!=startupSource) ++startupWrong;
   });
  });
  pathFrame=x::Media::CompositionTarget::Rendering([this,sample,h](auto const&,auto const&){
   x::Media::CompositionTarget::Rendering(pathFrame);
   sample("Rendering");
   if(styler::IsOriginalTitlePending(h) || !GetPropW(h,styler::InlineProperty) ||
      standard.IconSource()!=startupSource || standard.TemplateSettings().IconElement()!=startupIcon ||
      BitmapChild(startupIcon)!=startupImage) ++startupWrong;
  });
  WatchFirstRebuiltFrame();
  auto status=SendMessageW(h,WM_APP+40,17,0);
  evidence<<"bitmap before activation="<<status<<" visible="<<IsWindowVisible(h)
          <<" pending="<<styler::IsOriginalTitlePending(h)<<" caption="<<CaptionState(h)<<std::endl;
  auto pending=[this,h]{
   return !IsWindowVisible(h) && !standard.IsLoaded() && !StandardStrip() && !CaptionState(h) &&
          styler::IsOriginalTitlePending(h) && !GetPropW(h,styler::InlineProperty) &&
          SendMessageW(h,styler::QueryMessage(),0,0)==styler::TransitionBusy;
  };
  if(status || !pending()) evidence<<"FAIL bitmap pre-activation reservation"<<std::endl;
  if(wcsstr(GetCommandLineW(),L"--cancel-before-load")) {
   bool reset=SendMessageW(h,styler::DetachMessage(),WPARAM(h),0)==styler::Acknowledged &&
              !styler::IsOriginalTitlePending(h) && !GetPropW(h,styler::OwnerProperty) &&
              !GetPropW(h,styler::InlineProperty) && !CaptionState(h) && !StandardStrip() &&
              standard.IconSource()==startupSource && !standard.IsLoaded();
   auto renewed=reset && !SendMessageW(h,WM_APP+40,17,0) && pending();
   evidence<<(renewed?"PASS ":"FAIL ")<<"bitmap request cancelled and renewed before Loaded"<<std::endl;
  }
 }
 if(wcsstr(GetCommandLineW(),L"--template-path")) {
  // The fixture owns this source. The adapter still cannot create,
  // assign, defer or force a template for an application's icon.
  auto install=[this,h](const char* phase){
   if(loadedPath) return;
   auto part=Part(L"PART_LeftHeaderPresenter");
   evidence<<"path phase="<<phase<<" template="<<bool(part)<<" loaded="<<standard.IsLoaded()
           <<" rendered="<<pathRendered<<" adapter="<<bool(testAdapter)<<std::endl;
   if(!part || (testAdapter && !wcsstr(GetCommandLineW(),L"--pending-path")) || standard.IconSource()) return;
   try {
    auto source=NewTitlePath();
    loadedPath=source.Data();
    standard.IconSource(source);
    auto icon=standard.TemplateSettings().IconElement().try_as<c::PathIcon>();
    if(icon && loadedPath && icon.Data()==loadedPath && !pathRendered)
     evidence<<"PASS template path before first rendering callback"<<std::endl;
    if(icon && wcsstr(GetCommandLineW(),L"--early-path-attach")) {
     firstPathElement=icon;
     if(!wcsstr(GetCommandLineW(),L"--pending-path")) firstPathLoad=icon.Loaded([this,h](auto const&,auto const&){
      firstPathElement.Loaded(firstPathLoad);
      if(pathRendered || testAdapter || !firstPathElement.IsLoaded()) return;
      WatchFirstRebuiltFrame();
      auto status=SendMessageW(h,WM_APP+40,17,0);
      evidence<<"path early attach="<<status<<" rendered="<<pathRendered<<std::endl;
     });
    }
   } catch(winrt::hresult_error const& e) {
    evidence<<"FAIL template path "<<std::hex<<e.code().value<<std::dec<<std::endl;
   }
  };
  const bool initial=wcsstr(GetCommandLineW(),L"--initial-path")!=nullptr;
  if(initial) {
   auto settings=standard.TemplateSettings();
   auto icon=settings.IconElement().try_as<c::PathIcon>();
   evidence<<"initial path same="<<(icon==startupIcon)<<" root="<<(icon && bool(icon.XamlRoot()))
           <<" sharedRoot="<<(icon && icon.XamlRoot()==standard.XamlRoot())
           <<" parent="<<(icon && bool(x::Media::VisualTreeHelper::GetParent(icon)))
           <<" hasData="<<(icon && bool(icon.Data()))
           <<" direct="<<(settings.ReadLocalValue(c::TitleBarTemplateSettings::IconElementProperty())==icon)
           <<" bound="<<bool(standard.GetBindingExpression(c::TitleBar::IconSourceProperty()))
           <<" settings="<<(standard.ReadLocalValue(c::TitleBar::TemplateSettingsProperty())==settings)
           <<std::endl;
   Check(!standard.IsLoaded() && !Part(L"PART_LeftHeaderPresenter") && startupIcon &&
         !startupIcon.as<c::PathIcon>().Data() && !startupIcon.IsLoaded() &&
         standard.IconSource()==startupSource && startupSource.as<c::PathIconSource>().Data()==loadedPath,
         "initial path source owns its geometry before the template");
   standard.Loaded([this](auto const&,auto const&){
    firstPathElement=standard.TemplateSettings().IconElement().try_as<c::PathIcon>();
    Check(firstPathElement && firstPathElement!=startupIcon && firstPathElement.Data()==loadedPath &&
          standard.IconSource()==startupSource,"template owns a distinct icon with the initial geometry");
   });
  } else {
   standard.Loading([install](auto const&,auto const&){ install("Loading"); });
   standard.Loaded([install](auto const&,auto const&){ install("Loaded"); });
  }
  if(wcsstr(GetCommandLineW(),L"--pending-path")) {
   WatchFirstRebuiltFrame();
   auto status=SendMessageW(h,WM_APP+40,17,0);
   evidence<<"requested before activation="<<status<<" visible="<<IsWindowVisible(h)<<std::endl;
   const auto pending=[&]{
    return !IsWindowVisible(h) && !standard.IsLoaded() && styler::IsOriginalTitlePending(h) &&
        !GetPropW(h,styler::InlineProperty) && !StandardStrip() && !CaptionState(h) &&
        (initial ? standard.IconSource()==startupSource : !standard.IconSource());
   };
   // On a declined request still exercise the stock template and close
   // through the fixture's normal path. Do not unwind from OnLaunched.
   evidence<<(!status && pending() ? "PASS " : "FAIL ")<<"pending request retains original caption"<<std::endl;
   if(initial && !status && pending() && wcsstr(GetCommandLineW(),L"--renew-path")) {
    const bool detached=SendMessageW(h,styler::DetachMessage(),WPARAM(h),0)==styler::Acknowledged &&
        !styler::IsOriginalTitlePending(h) && !GetPropW(h,styler::OwnerProperty) &&
        !CaptionState(h) && !StandardStrip() && standard.IconSource()==startupSource &&
        startupSource.as<c::PathIconSource>().Data()==loadedPath;
    const bool renewed=detached && !SendMessageW(h,WM_APP+40,17,0) && pending();
    evidence<<(renewed?"PASS ":"FAIL ")<<"initial path cancellation and renewal keep the source"<<std::endl;
   }
  }
  pathFrame=x::Media::CompositionTarget::Rendering([this](auto const&,auto const&){
   x::Media::CompositionTarget::Rendering(pathFrame);
   pathRendered=true;
   auto icon=standard.TemplateSettings().IconElement().try_as<c::PathIcon>();
   if(firstPathElement)
    pathReadyAtRender=icon==firstPathElement && icon.IsLoaded() && icon.Data()==loadedPath && ObserveTitle()==7;
   evidence<<"path first rendering="<<bool(icon)<<" loaded="<<(icon && icon.IsLoaded())
           <<" geometry="<<(icon && icon.Data()==loadedPath)<<" adapter="<<bool(testAdapter)<<std::endl;
  });
 }
 if(wcsstr(GetCommandLineW(),L"--owned-editor")) OpenEditorOwner(h);
 auto bar=window.AppWindow().TitleBar();
 oldInset=bar.RightInset(); oldHeight=bar.Height();
 savedStyle=GetWindowLongW(h,GWL_STYLE); savedEx=GetWindowLongW(h,GWL_EXSTYLE);
 DescribePage();
 DescribeCaption(h,"before");
 if(hostCheck && frameStandard && wcsstr(GetCommandLineW(),L"--slot-layout")) {
  if(redSearchExit) window.AppWindow().Closing([this](auto const&,auto const& args){
   if(!vetoed && !exitTest) {
    ++vetoed;
    args.Cancel(true);
   }
  });
  SetTimer(h,0x5b41,500,nullptr);
  return;
 }
 if(wcsstr(GetCommandLineW(),L"--stock-row")) {
  SetTimer(h,0x5b41,280,nullptr);
  return;
 }
 const bool discoverRow=wcsstr(GetCommandLineW(),L"--discover-row")!=nullptr;
 const bool useHost=hostCheck && !discoverRow;
 auto probe=useHost ? 0 : SendMessageW(h,WM_APP+40,9,0);
 auto attach=probe ? probe : SendMessageW(h,WM_APP+40,useHost?17:10,0);
 if(discoverRow) evidence<<(!probe && !attach && !IsWindowVisible(h) ? "PASS " : "FAIL ")
                         <<"adapter discovered the correct root before show"<<std::endl;
 evidence<<"before show probe="<<probe<<" attach="<<attach<<" visible="<<IsWindowVisible(h)
         <<" inset="<<oldInset<<" height="<<oldHeight<<std::endl;
 if(!mixedFrame && !standard.IsLoaded() && !attach) {
  Check(styler::IsOriginalTitlePending(h) && !GetPropW(h,styler::InlineProperty) &&
        SendMessageW(h,styler::QueryMessage(),0,0)==styler::TransitionBusy &&
        CaptionState(h)==0 && bar.RightInset()>0,"unloaded template keeps original controls and waits");
  Check(SendMessageW(h,styler::DetachMessage(),WPARAM(h),0)==styler::Acknowledged &&
        !styler::IsOriginalTitlePending(h) && !GetPropW(h,styler::OwnerProperty) && CaptionState(h)==0,
        "cancel before Loaded clears title subscription");
  Check(SendMessageW(h,WM_APP+40,useHost?17:10,0)==0,"reattach unloaded title");
 }
 window.AppWindow().Closing([this](auto const&,auto const& e){
  if(!exitTest){++vetoed; e.Cancel(true);}
 });
 renderingToken=x::Media::CompositionTarget::Rendering([this,h](auto const&,auto const&){
  x::Media::CompositionTarget::Rendering(renderingToken);
  DescribeCaption(h,"mounted");
  firstRebuiltFrame=!styler::IsOriginalTitlePending(h) && GetPropW(h,styler::InlineProperty) &&
      SendMessageW(h,styler::QueryMessage(),0,0)==styler::Acknowledged ? ObserveTitle() : 0;
  if(AllActions()) {
   bool routed=firstRebuiltFrame==7 && KeptIcon(h) && HasSearch(standard) && HasInput(action,h) &&
      HasInput(HelpButton(),h) && HasInput(standard.Content().as<c::Button>(),h) && HasInput(Part(L"PART_BackButton"),h);
   if(routed) for(auto child:StandardStrip().Children()) routed=routed && HasInput(child.as<c::Button>(),h);
   evidence<<(routed?"PASS ":"FAIL ")<<"all original commands and lamps routed on first presentation"<<std::endl;
  }
  if(wcsstr(GetCommandLineW(),L"--row-handoff")) ObserveRowFrame(h,firstRebuiltFrame);
  evidence<<"first frame="<<firstRebuiltFrame<<std::endl;
  SetTimer(h,0x5b41,280,nullptr);
 });
}

void Check(bool value,const char* what){
 evidence<<(value?"PASS ":"FAIL ")<<what<<std::endl;
 if(!value) winrt::throw_hresult(E_FAIL);
}
POINT Center(HWND h,x::FrameworkElement const& element){
 const auto scale=element.XamlRoot().RasterizationScale();
 const auto pt=element.TransformToVisual(root).TransformPoint(
  {float(element.ActualWidth()/2),float(element.ActualHeight()/2)});
 POINT result{LONG(std::lround(pt.X*scale)),LONG(std::lround(pt.Y*scale))};
 ClientToScreen(h,&result);
 return result;
}
void ClickPoint(HWND h,POINT target){
 auto under=WindowFromPoint(target);
 if(!under || GetAncestor(under,GA_ROOT)!=h || !SetCursorPos(target.x,target.y))
  winrt::throw_hresult(E_ACCESSDENIED);
 INPUT clicks[2]{};
 clicks[0].type=clicks[1].type=INPUT_MOUSE;
 clicks[0].mi.dwFlags=MOUSEEVENTF_LEFTDOWN; clicks[1].mi.dwFlags=MOUSEEVENTF_LEFTUP;
 if(SendInput(2,clicks,sizeof(INPUT))!=2) winrt::throw_hresult(E_FAIL);
}
void CheckRoute(HWND h,x::FrameworkElement const& button) {
 if(!hostCheck) return;
 namespace input=winrt::Microsoft::UI::Input;
 auto source=input::InputNonClientPointerSource::GetForWindowId(window.AppWindow().Id());
 auto point=Center(h,button);
 ScreenToClient(h,&point);
 const bool routed=HasInput(button,h);
 if(!routed) {
  evidence<<"unrouted="<<winrt::to_string(button.Name())<<" center="<<point.x<<","<<point.y<<" regions=";
  for(auto rect:source.GetRegionRects(input::NonClientRegionKind::Passthrough))
   evidence<<rect.X<<","<<rect.Y<<"+"<<rect.Width<<"x"<<rect.Height<<" ";
  evidence<<std::endl;
 }
 Check(routed,"button belongs to framework passthrough region");
}
void RunButton(HWND h,x::FrameworkElement const& button) {
 if(!hostCheck) return ClickPoint(h,Center(h,button));
 CheckRoute(h,button);
 auto peer=x::Automation::Peers::FrameworkElementAutomationPeer::CreatePeerForElement(button);
 if(linkAction && button==action)
  Check(button.try_as<c::HyperlinkButton>() && !button.as<c::HyperlinkButton>().NavigateUri() &&
        OriginalAction(standard),"original link remains in the bound header");
 if(toggleHeader && button==action) {
  peer.GetPattern(x::Automation::Peers::PatternInterface::Toggle).as<x::Automation::Provider::IToggleProvider>().Toggle();
  return;
 }
 peer.GetPattern(x::Automation::Peers::PatternInterface::Invoke).as<x::Automation::Provider::IInvokeProvider>().Invoke();
}
void OpenOwned(HWND h) {
 childWindow=x::Window();
 childWindow.Title(L"Owned WinUI tool");
 childWindow.ExtendsContentIntoTitleBar(true);
 childTitle=c::TitleBar(); childTitle.Title(L"Owned");
 c::Grid page;
 c::RowDefinition first; first.Height({1,x::GridUnitType::Auto});
 page.RowDefinitions().Append(first);
 page.RowDefinitions().Append(c::RowDefinition());
 page.Children().Append(childTitle);
 childWindow.Content(page);
 childWindow.SetTitleBar(childTitle);
 winrt::check_hresult(childWindow.as<IWindowNative>()->get_WindowHandle(&childHwnd));
 SetWindowLongPtr(childHwnd,GWLP_HWNDPARENT,LONG_PTR(h));
 auto presenter=childWindow.AppWindow().Presenter().as<winrt::Microsoft::UI::Windowing::OverlappedPresenter>();
 presenter.IsMinimizable(false); presenter.IsMaximizable(false);
 auto attach=reinterpret_cast<styler::AdapterAttachV1>(GetProcAddress(testAdapter,"MacdowsTitleLayoutAttachV1"));
 styler::AdapterContextV1 context;
 context.window=childHwnd; context.owner=h; context.adapterId=266;
 auto bind=reinterpret_cast<DWORD(WINAPI*)(void*)>(GetProcAddress(testAdapter,"MacdowsWinUI3HostAttachV1"));
 Check(GetWindow(childHwnd,GW_OWNER)==h && (hostCheck ? bind && !bind(winrt::get_abi(childWindow)) :
       attach && !attach(&context)),"independent owned attach");
 renderingToken=x::Media::CompositionTarget::Rendering([this](auto const&,auto const&){
  x::Media::CompositionTarget::Rendering(renderingToken);
  auto strip=childTitle.LeftHeader().try_as<c::StackPanel>();
  childFirstFrame=CaptionState(childHwnd)==(OriginalsHidden|OriginalsDisabled) && strip && strip.Children().Size()==3 && childWindow.AppWindow().TitleBar().Height()==0 &&
      strip.Children().GetAt(0).as<c::Button>().IsEnabled() &&
      !strip.Children().GetAt(1).as<c::Button>().IsEnabled() && !strip.Children().GetAt(2).as<c::Button>().IsEnabled();
 });
 childWindow.Activate();
}
bool mixedFrame=wcsstr(GetCommandLineW(),L"--mixed-frame")!=nullptr;
bool ExerciseMixed(HWND h) {
 auto bar=window.AppWindow().TitleBar();
 switch(step++) {
 case 0:
  Check(firstRebuiltFrame==7,"standard title ready before navigation");
  Check(WatchCaption(h),
        "watch original container through both transitions");
  pageLights=StandardStrip();
  shell=titleFrame;
  window.SetTitleBar(nullptr);
  ObserveNavigationFrame();
  CreateNavigationPage();
  Check(pageLights && Strip()==pageLights && standard.LeftHeader()==actions && actions.Children().Size()==1 &&
        standard.GetBindingExpression(c::TitleBar::LeftHeaderProperty()) && !bar.Height(),
        "standard to navigation moves strip and restores bound row synchronously");
  break;
 case 1:
  Check(firstRebuiltFrame && ObservedNavigation(),"navigation first render and full width body");
  Check(NativeTitleState(h,true),"navigation keeps native accessibility actions unavailable");
  InvokeDialog(toggle);
  break;
 case 2:{
  Check(paneClicks==1,"original navigation toggle command");
  auto previous=root;
  auto strip=pageLights;
  WatchFirstRebuiltFrame();
  ReplaceStandardPage();
  Check(strip==StandardStrip() && !previous.ColumnDefinitions().Size() &&
        previous.Children().Size()==3 && c::Grid::GetColumnSpan(navigationBody)==1 &&
        !c::Grid::GetColumn(title) && !c::Grid::GetColumn(toggle) && !bar.Height(),
        "navigation to standard reuses strip and restores columns synchronously");
  break;
 }
 case 3:
  Check(firstRebuiltFrame==15 && ObserveTitle()==7 && !captionRestores && watchedCaption==CaptionHost(h) &&
        SendMessageW(h,styler::QueryMessage(),0,0)==styler::Acknowledged,
        "first standard render at left without native show or enable");
  StopCaptionWatch(h);
  CheckRoute(h,action);
  RunButton(h,Part(L"PART_BackButton"));
  break;
 case 4:
  Check(originalClicks==1,"back after returning to standard");
  RunButton(h,StandardStrip().Children().GetAt(0).as<x::FrameworkElement>());
  break;
 case 5:
  Check(vetoed==1,"close still reaches host cancellation");
  Check(SendMessageW(h,styler::DetachMessage(),WPARAM(h),0)==styler::Acknowledged,"mixed detach");
  break;
 case 6:
  Check(CaptionHost(h) && !CaptionState(h) && bar.Height()>0 && bar.RightInset()>0 &&
        standard.LeftHeader()==actions && actions.Children().Size()==1 &&
        standard.GetBindingExpression(c::TitleBar::LeftHeaderProperty()),"native controls and binding restored");
  evidence<<"PASS standard lifecycle"<<std::endl;
  return false;
 }
 return true;
}
// On 1.8 a shared LeftHeader can keep the binding while the lamps occupy
// a different slot. Keep the displacement across dispatcher turns this time.
bool ChangedOuterPath(HWND h, c::StackPanel const& strip) {
 auto page=titleFrame.Content().as<c::Page>();
 auto original=[&] {
  return standard.LeftHeader()==actions && standard.GetBindingExpression(c::TitleBar::LeftHeaderProperty()) &&
         actions.Children().Size()==1 && actions.Children().GetAt(0)==action && page.Content()==root &&
         pageEditor.Text()==L"Page input" && pageEditor.SelectedText()==L"Page";
 };
 switch(step++) {
 case 0: {
  Check(firstRebuiltFrame==7 && ObserveTitle()==7,"initial legacy frame title at left");
  pageEditor.Select(0,4);
  auto peer=x::Automation::Peers::FrameworkElementAutomationPeer::CreatePeerForElement(
      strip.Children().GetAt(0).as<c::Button>());
  auto invoke=peer.GetPattern(x::Automation::Peers::PatternInterface::Invoke).as<x::Automation::Provider::IInvokeProvider>();
  page.Translation({72,0,0});
  invoke.Invoke();
  break;
 }
 case 1:
  Check(!vetoed && !strip && !CaptionState(h) && NativeTitleState(h,false) && original(),
        "shifted page returns system controls without a stale close");
  Check(SendMessageW(h,WM_APP+40,17,0)==ERROR_NOT_SUPPORTED && !StandardStrip() && !CaptionState(h),
        "refuse a shifted page before attachment");
  page.Translation({0,0,0});
  titleFrame.Scale({1.5f,1.5f,1});
  Check(SendMessageW(h,WM_APP+40,17,0)==ERROR_NOT_SUPPORTED && !StandardStrip() && !CaptionState(h),
        "refuse an independently scaled frame");
  titleFrame.Scale({1,1,1});
  Check(SendMessageW(h,WM_APP+40,17,0)==ERROR_SUCCESS,"host reattaches after both transforms clear");
  break;
 case 2:
  Check(!vetoed && ObserveTitle()==7 && original() && NativeTitleState(h,true),
        "left edge, editor and binding preserved after restore");
  RunButton(h,action);
  break;
 case 3:
  Check(actionClicks==1 && !vetoed,"original action still independent");
  RunButton(h,strip.Children().GetAt(0).as<c::Button>());
  break;
 case 4:
  Check(vetoed==1 && actionClicks==1 && SendMessageW(h,styler::DetachMessage(),WPARAM(h),0)==styler::Acknowledged &&
        !CaptionState(h) && original(),"restored path accepts new clicks only");
  evidence<<"PASS standard lifecycle"<<std::endl;
  return false;
 }
 return true;
}
// Reproduce the final page, focus and selection changes using stock XAML.
bool StockRow(HWND h) {
 auto row=root.RowDefinitions().GetAt(0);
 Check(!testAdapter && !StandardStrip() && !CaptionState(h),"stock title without adapter");
 switch(step++) {
 case 0: pageEditor.Select(0,4); standard.MaxHeight(0); break;
 case 1: ReplaceStandardPage(); pageEditor.Select(0,4); break;
 case 2: oldStandard.ClearValue(x::FrameworkElement::MaxHeightProperty()); break;
 case 3: RunButton(h,HelpButton()); break;
 case 4: standard.Visibility(x::Visibility::Collapsed); break;
 case 5: standard.Visibility(x::Visibility::Visible); break;
 case 6: row.Height({0,x::GridUnitType::Pixel}); break;
 case 7: row.Height({1,x::GridUnitType::Auto}); break;
 default:
  Check(pageEditor.SelectedText()==L"Page" && originalClicks==1 && !testAdapter,
        "stock page selection and help without adapter");
  evidence<<"PASS standard lifecycle"<<std::endl;
  return false;
 }
 return true;
}
// Observe input on the rendering callback, before any later test command.
void ObserveRowFrame(HWND h,unsigned frame) {
 auto strip=StandardStrip();
 if(frame==8) {
  bool native=!strip && !CaptionState(h) && styler::IsOriginalTitlePending(h) &&
      !GetPropW(h,styler::InlineProperty) && NativeTitleState(h,false);
  evidence<<(native?"PASS ":"FAIL ")<<"first presentation has working native controls"<<std::endl;
  return;
 }
 bool routed=(frame&7)==7 && strip && strip.Children().Size()==3 && standard.ActualHeight()>0 &&
     root.RowDefinitions().GetAt(0).ActualHeight()>0 && !styler::IsOriginalTitlePending(h) &&
     GetPropW(h,styler::InlineProperty) && HasInput(action,h) && HasInput(HelpButton(),h) &&
     HasInput(Part(L"PART_BackButton"),h);
 if(routed) for(auto key:strip.Children()) routed=routed && HasInput(key.as<c::Button>(),h);
 evidence<<(routed?"PASS ":"FAIL ")<<"first presentation has working title routes"<<std::endl;
}
// Change only the original row or title. A hidden button can still be
// invoked through a previously obtained automation provider.
x::Automation::Provider::IInvokeProvider retiredPeer{nullptr};
bool RowHandoff(HWND h,c::StackPanel const& strip) {
 auto row=root.RowDefinitions().GetAt(0);
 auto ready=[&]{return strip && ObserveTitle()==7 && NativeTitleState(h,true);};
 auto released=[&]{return !strip && !CaptionState(h) && NativeTitleState(h,false);};
 auto waiting=[&]{return released() && styler::IsOriginalTitlePending(h) && !GetPropW(h,styler::InlineProperty) &&
     SendMessageW(h,styler::QueryMessage(),0,0)==styler::TransitionBusy;};
 auto mounted=[&]{return ready() && !styler::IsOriginalTitlePending(h) && GetPropW(h,styler::InlineProperty) &&
     SendMessageW(h,styler::QueryMessage(),0,0)==styler::Acknowledged;};
 auto intact=[&]{return standard.LeftHeader()==actions && standard.GetBindingExpression(c::TitleBar::LeftHeaderProperty()) &&
   pageEditor.Text()==L"Page input" && pageEditor.SelectedText()==L"Page";};
 evidence<<"row: step="<<step<<" first="<<firstRebuiltFrame<<" height="<<row.ActualHeight()
         <<" max="<<row.MaxHeight()<<" titleHeight="<<standard.ActualHeight()<<" type="<<int(row.Height().GridUnitType)<<" value="<<row.Height().Value<<" strip="<<bool(strip)<<" native="<<CaptionState(h)<<" closes="<<vetoed<<std::endl;
 switch(step++) {
 case 0: {
  Check(firstRebuiltFrame==7 && ready(),"initial shared row");
  pageEditor.Select(0,4);
  retiredKey=strip.Children().GetAt(0).as<c::Button>();
  WatchFirstRebuiltFrame();
  row.Height({0,x::GridUnitType::Pixel});
  break;
 }
 case 1: {
  Check(firstRebuiltFrame==8 && waiting() && row.ActualHeight()==0 && intact(),
        "zero row releases native controls at first render");
  WatchFirstRebuiltFrame();
  row.Height({1,x::GridUnitType::Auto});
  break;
 }
 case 2: {
  Check(!vetoed && firstRebuiltFrame==15 && mounted() && intact() &&
        strip.Children().GetAt(0)!=retiredKey,"row expands with a fresh command at first render");
  auto red=strip.Children().GetAt(0).as<c::Button>();
  red.Click([this](auto const&,auto const&){
   if(++pendingClicks!=1) return;
   auto active=root.RowDefinitions().GetAt(0);
   auto previous=active.Height();
   active.Height({0,x::GridUnitType::Pixel});
   active.Height(previous);
  });
  RunButton(h,red);
  break;
 }
 case 3:
  Check(pendingClicks==1 && !vetoed && ready() && intact(),"brief row collapse invalidates the queued close");
  WatchFirstRebuiltFrame();
  standard.Height(0);
  break;
 case 4: {
  Check(firstRebuiltFrame==8 && waiting() && intact(),"zero title releases the row at first render");
  auto fresh=c::RowDefinition();
  fresh.Height({0,x::GridUnitType::Pixel});
  root.RowDefinitions().SetAt(0,fresh);
  standard.ClearValue(x::FrameworkElement::HeightProperty());
  break;
 }
 case 5:
  Check(waiting() && intact(),"replacement fixed row remains unavailable");
  WatchFirstRebuiltFrame();
  row.Height({1,x::GridUnitType::Auto});
  break;
 case 6:
  Check(firstRebuiltFrame==15 && mounted() && intact(),"replacement row recovered before input");
  RunButton(h,action);
  break;
 case 7:
  Check(actionClicks==1 && !vetoed && ready(),"original action remains independent");
  RunButton(h,strip.Children().GetAt(0).as<c::Button>());
  break;
 case 8:
  Check(vetoed==1 && actionClicks==1 && intact(),"current red reaches the host exactly once");
  WatchFirstRebuiltFrame();
  standard.Opacity(0);
  break;
 case 9:
  Check(firstRebuiltFrame==8 && waiting() && intact(),"transparent title restores system controls without input");
  standard.IsHitTestVisible(false);
  standard.Opacity(1);
  break;
 case 10:
  Check(waiting() && intact(),"non-interactive title stays native");
  standard.IsEnabled(false);
  standard.IsHitTestVisible(true);
  break;
 case 11:
  Check(waiting() && intact(),"disabled title stays native");
  WatchFirstRebuiltFrame();
  standard.IsEnabled(true);
  break;
 case 12:
  Check(firstRebuiltFrame==15 && mounted() && intact(),"enabled title recovers on first render");
  retiredKey=strip.Children().GetAt(0).as<c::Button>();
  retiredPeer=x::Automation::Peers::FrameworkElementAutomationPeer::CreatePeerForElement(retiredKey)
      .GetPattern(x::Automation::Peers::PatternInterface::Invoke).as<x::Automation::Provider::IInvokeProvider>();
  standard.MaxHeight(0);
  break;
 case 13:
  Check(waiting() && intact(),"title height limit returns native controls");
  WatchFirstRebuiltFrame();
  ReplaceStandardPage();
  pageEditor.Select(0,4);
  break;
 case 14:
  Check(firstRebuiltFrame==15 && mounted() && intact() && strip.Children().GetAt(0)!=retiredKey &&
        retiredActions.Children().Size()==1 && oldStandard.LeftHeader()==retiredActions,
        "page exchange during suspension uses fresh buttons and restores the old toolbar");
  oldStandard.ClearValue(x::FrameworkElement::MaxHeightProperty());
  retiredPeer.Invoke();
  break;
 case 15:
  Check(mounted() && intact() && vetoed==1 && actionClicks==1,"retired page cannot close its replacement");
  RunButton(h,HelpButton());
  break;
 case 16:
  Check(originalClicks==1 && mounted() && intact(),"replacement help command retains its original route");
  WatchFirstRebuiltFrame();
  standard.Visibility(x::Visibility::Collapsed);
  break;
 case 17:
  Check(firstRebuiltFrame==8 && waiting() && intact(),"collapsed title restores native controls");
  WatchFirstRebuiltFrame();
  standard.Visibility(x::Visibility::Visible);
  break;
 case 18:
  Check(firstRebuiltFrame==15 && mounted() && intact(),"visible title recovers on replacement page");
  WatchFirstRebuiltFrame();
  row.Height({48,x::GridUnitType::Pixel});
  row.MaxHeight(0);
  break;
 case 19:
  Check(firstRebuiltFrame==8 && waiting() && row.ActualHeight()==0 && intact(),
        "row height limit releases controls on first render");
  WatchFirstRebuiltFrame();
  row.ClearValue(c::RowDefinition::MaxHeightProperty());
  break;
 case 20:{
  Check(firstRebuiltFrame==15 && mounted() && intact(),"clearing the row limit restores input on first render");
  auto red=strip.Children().GetAt(0).as<c::Button>();
  red.Click([this](auto const&,auto const&){
   ++pendingClicks;
   auto active=root.RowDefinitions().GetAt(0);
   active.MaxHeight(0);
   active.ClearValue(c::RowDefinition::MaxHeightProperty());
  });
  RunButton(h,red);
  break;
 }
 case 21:
  Check(pendingClicks==2 && vetoed==1 && mounted() && intact(),"brief row height limit cancels the queued close");
  WatchFirstRebuiltFrame();
  titleFrame.Content().as<c::Page>().Opacity(0);
  break;
 case 22:
  Check(firstRebuiltFrame==8 && waiting() && intact(),"transparent page restores native controls before input");
  titleFrame.IsHitTestVisible(false);
  titleFrame.Content().as<c::Page>().Opacity(1);
  break;
 case 23:
  Check(waiting() && intact(),"frame hit testing gates page recovery");
  root.Opacity(0);
  titleFrame.IsHitTestVisible(true);
  break;
 case 24:
  Check(waiting() && intact(),"transparent grid still owns the suspended title");
  WatchFirstRebuiltFrame();
  root.Opacity(0.8);
  break;
 case 25: {
  Check(firstRebuiltFrame==15 && mounted() && intact(),"partial opacity restores the original title and editor");
  root.Opacity(1);
  auto red=strip.Children().GetAt(0).as<c::Button>();
  red.Click([this](auto const&,auto const&){
   ++pendingClicks;
   titleFrame.Opacity(0);
   titleFrame.Opacity(1);
  });
  RunButton(h,red);
  break;
 }
 case 26:
  Check(pendingClicks==3 && vetoed==1 && mounted() && intact(),"brief frame fade cancels the queued close");
  WatchFirstRebuiltFrame();
  root.Clip(x::Media::RectangleGeometry{});
  break;
 case 27: {
  Check(firstRebuiltFrame==8 && waiting() && intact(),"root clipping releases caption on first render");
  x::Media::TranslateTransform shift;
  shift.X(25);
  titleFrame.Content().as<c::Page>().RenderTransform(shift);
  root.ClearValue(x::UIElement::ClipProperty());
  break;
 }
 case 28:
  Check(waiting() && intact(),"page transform prevents a premature remount");
  WatchFirstRebuiltFrame();
  titleFrame.Content().as<c::Page>().ClearValue(x::UIElement::RenderTransformProperty());
  break;
 case 29: {
  Check(firstRebuiltFrame==15 && mounted() && intact(),"clearing the page transform restores the title");
  auto red=strip.Children().GetAt(0).as<c::Button>();
  red.Click([this](auto const&,auto const&){
   ++pendingClicks;
   titleFrame.Clip(x::Media::RectangleGeometry{});
   titleFrame.ClearValue(x::UIElement::ClipProperty());
  });
  RunButton(h,red);
  break;
 }
 case 30:
  Check(pendingClicks==4 && vetoed==1 && mounted() && intact(),"transient frame clip cancels a queued close");
  standard.Clip(x::Media::RectangleGeometry{});
  break;
 case 31:
  Check(waiting() && intact(),"clipped title releases native controls");
  standard.ClearValue(x::UIElement::ClipProperty());
  break;
 case 32:
  Check(mounted() && intact(),"clearing title clip preserves editor and commands");
  row.MaxHeight(0);
  break;
 case 33:
  Check(waiting() && SendMessageW(h,styler::DetachMessage(),WPARAM(h),0)==styler::Acknowledged,
        "detach with a collapsed row");
  Check(SendMessageW(h,WM_APP+40,wcsstr(GetCommandLineW(),L"--discover-row")?10:17,0)==ERROR_NOT_SUPPORTED,
        "initial attach refuses an unavailable row");
  row.ClearValue(c::RowDefinition::MaxHeightProperty());
  break;
 default:
  Check(released() && intact() && !styler::IsOriginalTitlePending(h) && !GetPropW(h,styler::OwnerProperty) && vetoed==1 &&
        actions.Children().Size()==1 && actions.Children().GetAt(0)==action,
        "row handoff preserves commands, binding and editor");
  evidence<<"PASS standard lifecycle"<<std::endl;
  return false;
 }
 return true;
}
unsigned pendingClicks{};
unsigned commandResults[15]{};
bool PendingCommand(HWND h, c::StackPanel const& strip) {
 evidence<<"after click step="<<step<<" observed="<<pendingClicks<<" close="<<vetoed<<std::endl;
 if(step==0) {
  Check(strip && strip.Children().Size()==3 && ObserveTitle()==7,"shared title ready for command handoff");
  auto red=strip.Children().GetAt(0).as<c::Button>();
  // A host handler can interrupt an already accepted Click in the same
  // event route, before the queued system command reaches the window.
  red.Click([this,h](auto const&,auto const&){
   ++pendingClicks;
   if(step==1) {
    EnableWindow(h,FALSE);
    EnableWindow(h,TRUE);
   } else if(step==2) {
    auto presenter=window.AppWindow().Presenter().as<winrt::Microsoft::UI::Windowing::OverlappedPresenter>();
    presenter.Maximize();
    presenter.Restore();
   } else if(step==3) {
    SendMessageW(h,WM_THEMECHANGED,0,0);
   } else if(step==4) {
    SendMessageW(h,WM_SYSCOLORCHANGE,0,0);
   } else if(step==5 || step==6) {
    SendMessageW(h,WM_SETTINGCHANGE,step==5 ? SPI_SETHIGHCONTRAST : SPI_SETNONCLIENTMETRICS,0);
   } else if(step==7) {
    SendMessageW(h,WM_CANCELMODE,0,0);
   } else if(step==8) {
    SendMessageW(h,WM_ENTERMENULOOP,0,0);
    SendMessageW(h,WM_EXITMENULOOP,0,0);
   } else if(step==9) {
    SendMessageW(h,WM_ENTERSIZEMOVE,0,0);
    SendMessageW(h,WM_EXITSIZEMOVE,0,0);
   } else if(step>=10 && step<=12) {
    constexpr UINT updates[]{WM_DISPLAYCHANGE,WM_DWMCOLORIZATIONCOLORCHANGED,WM_DWMCOMPOSITIONCHANGED};
    SendMessageW(h,updates[step-10],0,0);
   } else if(step==14) {
    SendMessageW(h,styler::DetachMessage(),WPARAM(h),0);
   }
  });
 }
 if(step) commandResults[step-1]=vetoed;
 if(step<14) {
  Check(strip && strip.Children().Size()==3 && IsWindowEnabled(h) && !IsIconic(h),
        "current title remains enabled");
  ++step;
  RunButton(h,strip.Children().GetAt(0).as<c::Button>());
  return true;
 }
 if(step==14) {
  Check(!CaptionState(h) && !strip && pendingClicks==14 && NativeTitleState(h,false),
        "host detached during the final lamp click");
  ++step;
  RunButton(h,action);
  PostMessageW(h,WM_SYSCOMMAND,SC_CLOSE,0);
  return true;
 }
 Check(actionClicks==1 && actions.Children().Size()==1 && actions.Children().GetAt(0)==action,
       "original toolbar action preserved");
 bool stale=false;
 for(unsigned i=0;i<12;++i) stale |= commandResults[i]!=0;
 Check(!stale && commandResults[12]==1 && commandResults[13]==1 && commandResults[14]==2,
       "stale close suppressed, normal and native close preserved");
 evidence<<"PASS standard lifecycle"<<std::endl;
 return false;
}
bool PendingTitle(HWND h, c::StackPanel const& strip) {
 Check(strip && strip.Children().Size()==3 && firstRebuiltFrame==7 && ObserveTitle()==7,
       "shared title ready before activation");
 auto red=strip.Children().GetAt(0).as<c::Button>();
 if(step==0) {
  red.Click([this](auto const&,auto const&){
   ++pendingClicks;
   // Undo each change after the adapter's Click handler but before presentation.
   switch(step) {
   case 1: root.ClearValue(c::Grid::PaddingProperty()); break;
   case 2: actions.Scale({1,1,1}); break;
   case 3: standard.Translation({0,0,0}); break;
   case 4: actions.Children().RemoveAt(0); break;
   case 5: if(frameStandard) titleFrame.Translation({0,0,0}); break;
   case 6: if(frameStandard) titleFrame.Content().as<c::Page>().Scale({1,1,1}); break;
   }
  });
 }
 evidence<<"mutable title events="<<pendingClicks<<" close="<<vetoed<<std::endl;
 const unsigned changes=frameStandard ? 6 : 4;
 if(step==changes) {
  Check(pendingClicks==changes && !vetoed,frameStandard ? "obsolete frame and page clicks blocked" :
        "obsolete title never forwards close");
  ++step;
  RunButton(h,red);
  return true;
 }
 if(step==changes+1) {
  Check(vetoed==1 && pendingClicks==changes+1,"restored title forwards exactly one close");
  RunButton(h,action);
  ++step;
  return true;
 }
 if(step==changes+2) {
  Check(actionClicks==1,"original shared action fires exactly once");
  Check(SendMessageW(h,styler::DetachMessage(),WPARAM(h),0)==styler::Acknowledged &&
        CaptionState(h)==0 && actions.Children().Size()==1 && actions.Children().GetAt(0)==action &&
        standard.GetBindingExpression(c::TitleBar::LeftHeaderProperty()),"restore original controls and binding");
  evidence<<"PASS standard lifecycle"<<std::endl;
  return false;
 }
 auto peer=x::Automation::Peers::FrameworkElementAutomationPeer::CreatePeerForElement(red);
 auto invoke=peer.GetPattern(x::Automation::Peers::PatternInterface::Invoke).as<x::Automation::Provider::IInvokeProvider>();
 switch(++step) {
 case 1: root.Padding({60,0,0,0}); break;
 case 2: actions.Scale({1.5f,1.5f,1}); break;
 case 3: standard.Translation({48,0,0}); break;
 case 4: actions.Children().InsertAt(0,c::Button()); break;
 case 5: titleFrame.Translation({72,0,0}); break;
 case 6: titleFrame.Content().as<c::Page>().Scale({1.5f,1.5f,1}); break;
 }
 invoke.Invoke();
 return true;
}
unsigned updates{}, beforeEdit{}, invalidSlots{}, stockEditorRoutes{};
bool TrackSlot(HWND h) {
 auto bar=window.AppWindow().TitleBar();
 auto help=HelpButton();
 auto hit=[&](x::FrameworkElement const& e){
  auto p=Center(h,e);
  return SendMessageW(h,WM_NCHITTEST,0,MAKELPARAM(p.x,p.y));
 };
 // WindowChrome can report HTCAPTION on the parent even for a stock
 // routed XAML control. Check its actual visual and the separate passthrough
 // list, and reject any surviving native button at the same position.
 auto usable=[&](x::FrameworkElement const& e){
  if(!e || !HasInput(e,h)) return false;
  auto kind=hit(e);
  if(kind!=HTCLIENT && kind!=HTCAPTION) return false;
  auto p=e.TransformToVisual(root).TransformPoint({float(e.ActualWidth()/2),float(e.ActualHeight()/2)});
  for(auto node:x::Media::VisualTreeHelper::FindElementsInHostCoordinates(p,root)){
   if(node==e) return true;
  }
  return false;
 };
 auto stockRoutes=[&] {
  auto back=Part(L"PART_BackButton"),pane=Part(L"PART_PaneToggleButton");
  unsigned routes=(back && HasInput(back,h) ? 1u : 0u) | (pane && HasInput(pane,h) ? 2u : 0u) |
                  (HasInput(help,h) ? 4u : 0u);
  evidence<<"stock RTL routes back="<<(routes&1)<<" pane="<<((routes>>1)&1)<<" help="<<(routes>>2)<<std::endl;
  return routes;
 };
 auto buttons=[&](bool mounted){
  auto back=Part(L"PART_BackButton"),pane=Part(L"PART_PaneToggleButton");
  const bool route=back && HasInput(back,h) && HasInput(help,h) &&
      (!standard.IsPaneToggleButtonVisible() || (pane && HasInput(pane,h)));
  auto cols=x::Media::VisualTreeHelper::GetChild(standard,0).as<c::Grid>().ColumnDefinitions();
  const auto end=mounted && sharedHeader && standard.FlowDirection()==x::FlowDirection::LeftToRight ? 12 : 11;
  evidence<<"stock columns="<<cols.GetAt(0).Width().Value<<","<<cols.GetAt(end).Width().Value<<std::endl;
  evidence<<"header writes="<<updates<<" empty="<<invalidSlots<<" first="<<slotFrame
          <<" back="<<hit(back)<<" help="<<hit(help)<<" pane="<<(pane?hit(pane):0)
          <<" route="<<route<<" inset="<<bar.RightInset()<<" editor="<<int(pageEditor.FocusState())
          <<" selected="<<pageEditor.SelectionLength()<<std::endl;
  if(!KeptIcon(h) || !route || !usable(back) || !usable(help) ||
     (standard.IsPaneToggleButtonVisible() && !usable(pane))) return false;
  if(sharedHeader && (!OriginalAction(standard) || !usable(action) || !CenterBound())) return false;
  if(!mounted) return !StandardStrip() && !CaptionState(h) && bar.RightInset()>0;
  auto strip=StandardStrip();
  if(!strip || firstRebuiltFrame!=15 || ObserveTitle()!=7 || !slotFrame || invalidSlots || captionRestores) return false;
  for(auto k:strip.Children()) if(!usable(k.as<c::Button>())) return false;
  return true;
 };
 auto retained=[&] {return pageEditor.FocusState()!=x::FocusState::Unfocused && pageEditor.SelectedText()==L"input";};
 switch(step++) {
 case 0:
  Check(standard.IsLoaded() && buttons(false),"loaded stock caption with original hit targets");
  if(editorOwner || wcsstr(GetCommandLineW(),L"--stock-exit")) {
   const bool adapted=wcsstr(GetCommandLineW(),L"--editor-exit")!=nullptr;
   if(adapted) {
    WatchFirstRebuiltFrame();
    if(wcsstr(GetCommandLineW(),L"--controller-in-command")) {
     editorController=CreateWindowExW(0,L"STATIC",L"Fixture controller",WS_POPUP,0,0,0,0,
                                      nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
     Check(editorController && !SendMessageW(h,WM_APP+40,10,0) &&
           GetPropW(h,styler::OwnerProperty)==editorController,"attach via adapter with independent controller");
    } else Check(!SendMessageW(h,WM_APP+40,17,0),"attach only the owned editor");
   }
   pageEditor.Focus(x::FocusState::Keyboard);
   pageEditor.Text(L"More input");
   pageEditor.Select(5,5);
   standard.IsPaneToggleButtonVisible(true);
   standard.FlowDirection(x::FlowDirection::RightToLeft);
   step=adapted ? 14 : 7;
   break;
  }
  standard.RegisterPropertyChangedCallback(centerAction ? c::TitleBar::RightHeaderProperty() :
      sharedHeader ? c::TitleBar::ContentProperty() : c::TitleBar::LeftHeaderProperty(),[this](auto const&,auto const&){
   ++updates;
   if(!StandardStrip() || StandardStrip().Children().Size()!=3) {
    // The host writes Search and later clears it as two independent edits.
    if(step!=7 && step!=17) ++invalidSlots;
   }
  });
  pageEditor.Focus(x::FocusState::Keyboard);
  pageEditor.Select(5,5);
  WatchFirstRebuiltFrame();
  Check(!SendMessageW(h,WM_APP+40,17,0),"attach after first presentation");
  break;
 case 1:
  Check(buttons(true) && retained(),"attached title and keyboard selection at first frame");
  Check(WatchCaption(h),
       "observe caption through input refresh");
  WatchFirstRebuiltFrame();
  help.Content(winrt::box_value(L"More help and keyboard shortcuts"));
  break;
 case 2:
  Check(buttons(true) && retained(),"expanded command and editor selection");
  beforeEdit=updates;
  pageEditor.Text(L"More input");
  pageEditor.Select(5,5);
  break;
 case 3:
  Check(updates==beforeEdit && retained(),"body edit and idle leave lamp slot untouched");
  WatchFirstRebuiltFrame();
  standard.IsPaneToggleButtonVisible(true);
  standard.FlowDirection(x::FlowDirection::RightToLeft);
  break;
 case 4:
  if(standard.try_as<c::ITitleBar2>())
   Check(buttons(true) && retained() && updates==beforeEdit && updates==1,
         "modern pane, mirror and expansion reuse the initial slot");
  else Check(buttons(true) && retained() && updates==beforeEdit+1,"one slot publication for pane plus mirror");
  StopCaptionWatch(h);
  WatchFirstRebuiltFrame();
  Check(SendMessageW(h,styler::DetachMessage(),WPARAM(h),0)==styler::Acknowledged,"detach while mirrored");
  break;
 case 5:
  Check(buttons(false) && retained() && invalidSlots==1,"original back, pane, help and input restored in RTL");
  invalidSlots=0;
  WatchFirstRebuiltFrame();
  Check(!SendMessageW(h,WM_APP+40,17,0),"reattach mirrored stock title before closing");
  break;
 case 14:
  Check(editorOwner && testAdapter && retained() && buttons(true) && !GetPropW(editorOwnerHwnd,styler::OwnerProperty),
        "only the owned editor has lights and its selected text still has focus");
  if(editorController) {
   // Record the stock template's actual insets at header removal and the
   // first subsequent arrange, separately from the settled input check.
   auto probe=[this,h](const char* phase) {
    auto bar=window.AppWindow().TitleBar();
    auto cols=x::Media::VisualTreeHelper::GetChild(standard,0).as<c::Grid>().ColumnDefinitions();
    evidence<<phase<<" inset="<<bar.RightInset()<<" cols="<<cols.Size()
            <<" padding="<<cols.GetAt(0).Width().Value<<","<<cols.GetAt(11).Width().Value
            <<" frame="<<bool(GetWindowLongW(h,GWL_STYLE)&WS_DLGFRAME)<<std::endl;
   };
   standard.RegisterPropertyChangedCallback(c::TitleBar::LeftHeaderProperty(),[this,probe](auto const&,auto const&) {
    if(!standard.LeftHeader()) probe("header removed");
   });
   standard.LayoutUpdated([this,probe,recorded=false](auto const&,auto const&) mutable {
    if(!recorded && !standard.LeftHeader()) { recorded=true; probe("first restored layout"); }
   });
   Check(SendMessageW(h,WM_SYSCOMMAND,SC_KEYMENU,0x5b49) && retained() && buttons(true),
         "controller exit waits for native system command to return");
   step=19;
   break;
  }
  if(wcsstr(GetCommandLineW(),L"--nested-command")) {
   const UINT validate=RegisterWindowMessageW(L"Macdows.WindowStyler.WinUI3.Validate.v1");
   MSG next{};
   Check(validate && !PeekMessageW(&next,h,validate,validate,PM_NOREMOVE),
         "title validation queue empty before system command");
   const bool quiet=SendMessageW(h,WM_SYSCOMMAND,SC_KEYMENU,0x5b48)==1;
   unsigned posted{};
   while(posted<3 && PeekMessageW(&next,h,validate,validate,PM_REMOVE)) {
    ++posted;
    DispatchMessageW(&next);
   }
   evidence<<"validations after command="<<posted<<std::endl;
   Check(quiet && posted==1 && retained() && buttons(true),
         "single validation after nested system command with no busy loop");
  }
  RunButton(h,StandardStrip().Children().GetAt(0).as<c::Button>());
  if(wcsstr(GetCommandLineW(),L"--release-editor-focus")) {
   step=18;
   break;
  }
  closingWithLamp=true;
  return false;
 case 19:
  Check(!editorController && !GetPropW(h,styler::OwnerProperty) && !GetPropW(h,styler::InlineProperty) &&
        !GetPropW(h,styler::AdapterProperty) && buttons(false) && retained() && !originalClicks,
        "automatic release restores original title, input and selection");
  return false;
 case 7:
  Check(retained() && !testAdapter && !CaptionState(h) && !standard.LeftHeader(),
        "stock editor with selection and no adapter loaded");
  if(wcsstr(GetCommandLineW(),L"--release-editor-focus")) {
   stockEditorRoutes=stockRoutes();
   PostMessageW(h,WM_CLOSE,0,0);
   step=18;
   break;
  }
  return false;
 case 18:
  // The stock 1.8 title can already have stale passthrough after RTL.
  // Compare the untouched control to its own pre-close routing. Require
  // every route on the adapted title, including back, pane and help.
  if(testAdapter) Check(buttons(true),"adapted title retains all input routes after veto");
  else Check(stockRoutes()==stockEditorRoutes && !StandardStrip() && !CaptionState(h) && bar.RightInset()>0,
             "stock caption and pre-close routes unchanged after veto");
  Check(vetoed==1 && !closedWithSelection && !originalClicks && IsWindowVisible(h) &&
        pageEditor.FocusState()==x::FocusState::Keyboard && pageEditor.SelectedText()==L"input",
        "cancelled close preserves title, keyboard focus and selection");
  if(testAdapter) {
   RunButton(h,StandardStrip().Children().GetAt(0).as<c::Button>());
   closingWithLamp=true;
  }
  return false;
 case 6:
  Check(buttons(true) && retained(),"reattached title keeps focus and selection in editor");
  if(wcsstr(GetCommandLineW(),L"--editor-exit")) {
   evidence<<"PASS direct editor close requested"<<std::endl;
   return false;
  }
  if(wcsstr(GetCommandLineW(),L"--shift-action")) {
   Check(WatchCaption(h),
         "observe native caption while moving help into the center");
   retiredKey=StandardStrip().Children().GetAt(0).as<c::Button>();
   WatchFirstRebuiltFrame();
   standard.RightHeader(nullptr);
   centerAction=true;
   BindCenter(help);
   step=11;
   break;
  }
  if(sharedHeader) {
   retiredKey=StandardStrip().Children().GetAt(0).as<c::Button>();
   c::Button command;
   command.Name(L"Search");
   command.Content(winrt::box_value(L"Search"));
   if(wcsstr(GetCommandLineW(),L"--bound-settings")) {
    auto settings=standard.TemplateSettings();
    c::Border model;
    model.Tag(settings);
    x::Data::Binding binding;
    binding.Source(model);
    binding.Path(x::PropertyPath(L"Tag"));
    x::Data::BindingOperations::SetBinding(standard,c::TitleBar::TemplateSettingsProperty(),binding);
    Check(standard.TemplateSettings()==settings && standard.GetBindingExpression(c::TitleBar::TemplateSettingsProperty()),
          "host binds current settings before slot handoff");
    WatchFirstRebuiltFrame();
    if(centerAction) standard.RightHeader(command); else standard.Content(command);
    step=9;
    break;
   }
   Check(WatchCaption(h),
         "observe caption while host takes the final free slot");
   command.Click([this](auto const&,auto const&){++searchClicks;});
   WatchFirstRebuiltFrame();
   if(centerAction) standard.RightHeader(command); else standard.Content(command);
   step=15;
   break;
  }
  Check(help.Focus(x::FocusState::Keyboard),"keyboard transfer to expanded original action");
  RunButton(h,help);
  step=8;
  break;
 case 15:{
  auto command=AlternateSlot(standard).as<c::Button>();
  Check(buttons(true) && retained() && HasSearch(standard) && usable(command) && !captionRestores &&
        watchedCaption==CaptionHost(h) && StandardStrip().Children().GetAt(0)==retiredKey,
        "first frame shares the original presenter with all three actions, same lights and selection");
  RunButton(h,command);
  break;
 }
 case 16:
  Check(searchClicks==1 && !originalClicks && !actionClicks && retained(),"search invokes only its own command");
  WatchFirstRebuiltFrame();
  if(centerAction) standard.RightHeader(nullptr); else standard.Content(nullptr);
  break;
 case 17:
  StopCaptionWatch(h);
  Check(!captionRestores && buttons(true) && retained() && AlternateSlot(standard)==StandardStrip() &&
        !Part(L"PART_LeftHeaderPresenter").as<c::ContentPresenter>().ContentTemplate() &&
        (standard.try_as<c::ITitleBar2>() ? StandardStrip().Children().GetAt(0)==retiredKey : !retiredKey.IsLoaded()) && CenterBound(),"empty slot restores presenter without exposing caption");
  Check(help.Focus(x::FocusState::Keyboard),"keyboard reaches original help after search removal");
  RunButton(h,help);
  step=12;
  break;
 case 9:{
  auto command=AlternateSlot(standard).as<c::Button>();
  Check(standard.GetBindingExpression(c::TitleBar::TemplateSettingsProperty()) &&
        command.Name()==L"Search" && !retiredKey.IsLoaded() && !GetPropW(h,styler::OwnerProperty) &&
        CaptionState(h)==0 && retained() && CenterBound(),"host takes lamp slot without losing selection or native caption");
  CheckRoute(h,Part(L"PART_BackButton"));
  CheckRoute(h,action);
  CheckRoute(h,help);
  CheckRoute(h,command);
  auto center=Part(L"PART_ContentPresenterGrid").as<c::Grid>();
  Check(center.ReadLocalValue(c::Grid::PaddingProperty())==x::DependencyProperty::UnsetValue() &&
        center.Padding()==x::Thickness{} && CenterBound(),"center presenter has original padding and binding");
  Check(firstRebuiltFrame==8 && slotFrame && buttons(false) && standard.HorizontalAlignment()==x::HorizontalAlignment::Stretch &&
        Part(L"PART_TitleText").Visibility()==x::Visibility::Visible,
        "stock title and interactive commands restored on handoff");
  Check(help.Focus(x::FocusState::Keyboard),"keyboard reaches original help after handoff");
  RunButton(h,help);
  step=10;
  break;
 }
 case 11:
  StopCaptionWatch(h);
  Check(!captionRestores && watchedCaption==CaptionHost(h) &&
        CaptionState(h)==(OriginalsHidden|OriginalsDisabled) && !bar.Height(),
        "slot transfer never shows or enables native controls");
  Check(firstRebuiltFrame==15 && slotFrame && ObserveTitle()==7 && retained() && CenterBound() &&
        OriginalAction(standard) && !retiredKey.IsLoaded(),
        "first transfer frame retains selection, both bindings and current lamp routes");
  CheckRoute(h,help);
  CheckRoute(h,action);
  CheckRoute(h,StandardStrip().Children().GetAt(0).as<c::Button>());
  Check(help.Focus(x::FocusState::Keyboard),"keyboard reaches centered help after slot transfer");
  RunButton(h,help);
  step=12;
  break;
 case 12:
  Check(originalClicks==1 && help.FocusState()==x::FocusState::Keyboard,
        "transferred help invokes its original handler exactly once");
  Check(SendMessageW(h,styler::DetachMessage(),WPARAM(h),0)==styler::Acknowledged,"release transferred lamps");
  break;
 case 13:
  Check(buttons(false) && CenterBound() && OriginalAction(standard) && !AlternateSlot(standard) &&
        help.FocusState()==x::FocusState::Keyboard, "release keeps latest layout, focus and bindings");
  evidence<<"PASS standard lifecycle"<<std::endl;
  return false;
 case 10:
  Check(originalClicks==1 && KeptIcon(h),"help works after content handoff");
  evidence<<"PASS standard lifecycle"<<std::endl;
  return false;
 case 8:{
  Check(originalClicks==1 && pageEditor.Text()==L"More input","help executes once without changing input");
  auto red=StandardStrip().Children().GetAt(0).as<c::Button>();
  Check(red.Focus(x::FocusState::Keyboard),"keyboard transfer to mounted red lamp");
  RunButton(h,red);
  closingWithLamp=true;
  evidence<<"PASS standard lifecycle"<<std::endl;
  return false;
 }
 }
 return true;
}
x::DataTemplate appTemplate{nullptr};
c::DataTemplateSelector toolbarSelector{nullptr};
x::Data::BindingExpression selectorBinding{nullptr};
c::Border selectorModel{nullptr};
c::Panel appRow{nullptr};
c::Button auxiliary{nullptr};
c::ContentPresenter appPresenter{nullptr};
unsigned auxiliaryClicks{};
c::Border columnModel{nullptr};
x::Data::BindingExpression columnBinding{nullptr};
bool gridTemplate=wcsstr(GetCommandLineW(),L"--grid-template")!=nullptr;
bool gridGap=wcsstr(GetCommandLineW(),L"--grid-gap")!=nullptr;
c::ColumnDefinition appSpacer{nullptr};
x::DataTemplate ToolbarTemplate(bool replacement) {
 std::wstring markup=LR"(<DataTemplate xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation">)";
 if(gridTemplate) {
  markup+=LR"(<Grid ColumnSpacing="4"><Grid.ColumnDefinitions><ColumnDefinition Width="Auto"/>)";
  if(gridGap) markup+=LR"(<ColumnDefinition Width="12"/>)";
  markup+=LR"(<ColumnDefinition Width="Auto"/></Grid.ColumnDefinitions>)";
 }
 else markup+=replacement ? LR"(<StackPanel Orientation="Horizontal" Spacing="8">)" : LR"(<StackPanel Orientation="Horizontal" Spacing="4">)";
 markup+=replacement ? LR"(<Button Content="More"/>)" : LR"(<Button Content="Tools"/>)";
 markup+=gridGap ? LR"(<ContentPresenter Grid.Column="2" )" :
         gridTemplate ? LR"(<ContentPresenter Grid.Column="1" )" : LR"(<ContentPresenter )";
 markup+=LR"(Content="{Binding Content, RelativeSource={RelativeSource TemplatedParent}}"/>)";
 markup+=gridTemplate ? L"</Grid></DataTemplate>" : L"</StackPanel></DataTemplate>";
 return x::Markup::XamlReader::Load(markup).as<x::DataTemplate>();
}
bool CheckAppTemplate(HWND h) {
 auto owner=Part(L"PART_LeftHeaderPresenter").as<c::ContentPresenter>();
 auto retained=[&]{
  const bool original=toolbarSelector ?
      !owner.ContentTemplate() && owner.ContentTemplateSelector()==toolbarSelector && selectorBinding &&
      owner.GetBindingExpression(c::ContentPresenter::ContentTemplateSelectorProperty())==selectorBinding :
      owner.ContentTemplate()==appTemplate && !owner.ContentTemplateSelector();
  return original && OriginalAction(standard) &&
      x::Media::VisualTreeHelper::GetParent(appRow)==owner &&
      x::Media::VisualTreeHelper::GetParent(action)==appPresenter &&
      appPresenter.Content()==action && appPresenter.GetBindingExpression(c::ContentPresenter::ContentProperty()) &&
      auxiliary.IsEnabled() && auxiliary.IsLoaded() && x::Media::VisualTreeHelper::GetParent(auxiliary)==appRow;
 };
 const int lastColumn=gridGap ? 2 : 1;
 auto placed=[&](bool rtl){
  if(!gridTemplate) return appRow.Children().GetAt(rtl ? 2 : 0)==StandardStrip();
  auto columns=appRow.as<c::Grid>().ColumnDefinitions();
  return columns.Size()==uint32_t(lastColumn+2) &&
      (!gridGap || columns.GetAt(rtl ? 1 : 2)==appSpacer) &&
      c::Grid::GetColumn(StandardStrip())==(rtl ? lastColumn+1 : 0) &&
      c::Grid::GetColumn(auxiliary)==(rtl ? 0 : 1) && c::Grid::GetColumn(appPresenter)==lastColumn+!rtl &&
      appRow.Children().GetAt(0)==auxiliary && appRow.Children().GetAt(1)==appPresenter;
 };
 auto restored=[&]{
  return !gridTemplate || (appRow.as<c::Grid>().ColumnDefinitions().Size()==uint32_t(lastColumn+1) &&
      (!gridGap || appRow.as<c::Grid>().ColumnDefinitions().GetAt(1)==appSpacer) &&
      c::Grid::GetColumn(auxiliary)==0 && c::Grid::GetColumn(appPresenter)==lastColumn &&
      auxiliary.ReadLocalValue(c::Grid::ColumnProperty())==x::DependencyProperty::UnsetValue());
 };
 auto current=[&]{
  return firstRebuiltFrame==15 && slotFrame && retained() && HasInput(auxiliary,h) &&
         appRow.Children().Size()==3 && ObserveTitle()==7;
 };
 switch(step++) {
 case 0:
  if(!appTemplate) {
   appTemplate=ToolbarTemplate(false);
   if(wcsstr(GetCommandLineW(),L"--header-selector")) {
    toolbarSelector=winrt::make<ToolbarSelector>(appTemplate).as<c::DataTemplateSelector>();
    selectorModel=c::Border();
    selectorModel.Tag(toolbarSelector);
    x::Data::Binding binding;
    binding.Source(selectorModel);
    binding.Path(x::PropertyPath(L"Tag"));
    binding.Mode(x::Data::BindingMode::OneWay);
    auto prop=c::ContentPresenter::ContentTemplateSelectorProperty();
    x::Data::BindingOperations::SetBinding(owner,prop,binding);
    selectorBinding=owner.GetBindingExpression(prop);
   } else owner.ContentTemplate(appTemplate);
   owner.UpdateLayout();
   appRow=x::Media::VisualTreeHelper::GetChild(owner,0).as<c::Panel>();
   auxiliary=appRow.Children().GetAt(0).as<c::Button>();
   appPresenter=appRow.Children().GetAt(1).as<c::ContentPresenter>();
   auxiliary.Click([this](auto const&,auto const&){++auxiliaryClicks;});
   if(gridGap) appSpacer=appRow.as<c::Grid>().ColumnDefinitions().GetAt(1);
   // Allow the newly realized application row to receive its own Loaded event.
   step=0;
   break;
  }
  evidence<<"stock loaded="<<auxiliary.IsLoaded()<<" action="<<OriginalAction(standard)
          <<" parent="<<(x::Media::VisualTreeHelper::GetParent(action)==appPresenter)
          <<" content="<<(appPresenter.Content()==action)
          <<" binding="<<bool(appPresenter.GetBindingExpression(c::ContentPresenter::ContentProperty()))
          <<" retained="<<retained()<<std::endl;
  Check(retained() && auxiliary.Focus(x::FocusState::Keyboard),"host toolbar and bound presenter are live");
  if(toolbarSelector) Check(bool(selectorBinding),"host selector binding is active");
  WatchFirstRebuiltFrame();
  Check(!SendMessageW(h,WM_APP+40,17,0),"attach without replacing application template");
  break;
 case 1:
  Check(current() && placed(false) &&
        auxiliary.FocusState()==x::FocusState::Keyboard,"first frame keeps host button focus, template and input");
  Check(WatchCaption(h),
        "observe native controls while the application toolbar changes");
  pageLights=StandardStrip();
  RunButton(h,auxiliary);
  break;
 case 2:
  Check(auxiliaryClicks==1 && !actionClicks && !originalClicks,"sibling action invokes only its original command");
  WatchFirstRebuiltFrame();
  auxiliary.Content(winrt::box_value(L"Expanded application toolbar"));
  break;
 case 3:
  Check(current(),"sibling resize refreshes the whole row before render");
  if(gridGap) {
   WatchFirstRebuiltFrame();
   appSpacer.Width({24,x::GridUnitType::Pixel});
   step=14;
   break;
  }
  [[fallthrough]];
 case 14:
  if(gridGap) Check(current() && placed(false) && appSpacer.Width().Value==24 && StandardStrip()==pageLights,
                    "host spacer resize preserves input and original column");
  step=4;
  WatchFirstRebuiltFrame();
  standard.FlowDirection(x::FlowDirection::RightToLeft);
  break;
 case 4:
  Check(current() && placed(true),"mirrored custom row retains all routes");
  RunButton(h,action);
  break;
 case 5:
  Check(actionClicks==1 && auxiliaryClicks==1,"bound command still independent");
  WatchFirstRebuiltFrame();
  SetActions();
  break;
 case 6:
  Check(current() && !retiredAction.IsLoaded(),"binding replacement preserves original presenter");
  Check(!captionRestores && watchedCaption==CaptionHost(h) && StandardStrip()==pageLights,
        "same strip and no native control reactivation during toolbar changes");
  // A theme change replaces the DataTemplate or the bound selector,
  // leaving the title and all three application slots untouched.
  WatchFirstRebuiltFrame();
  appTemplate=ToolbarTemplate(true);
  if(toolbarSelector) {
   toolbarSelector=winrt::make<ToolbarSelector>(appTemplate).as<c::DataTemplateSelector>();
   selectorModel.Tag(toolbarSelector);
  } else owner.ContentTemplate(appTemplate);
  break;
 case 7:{
  auto fresh=x::Media::VisualTreeHelper::GetChild(owner,0).as<c::Panel>();
  evidence<<"toolbar replaced="<<(fresh!=appRow)<<" old="<<appRow.Children().Size()
          <<" new="<<fresh.Children().Size()<<" restores="<<captionRestores<<std::endl;
  Check(fresh!=appRow && restored() && !appRow.IsLoaded() && appRow.Children().Size()==2 &&
        appRow.Children().GetAt(0)==auxiliary && appRow.Children().GetAt(1)==appPresenter,
        "previous toolbar retired with its original children in order");
  appRow=fresh;
  if(gridGap) appSpacer=appRow.as<c::Grid>().ColumnDefinitions().GetAt(1);
  auxiliary=appRow.Children().GetAt(0).as<c::Button>();
  appPresenter=appRow.Children().GetAt(1).as<c::ContentPresenter>();
  Check(current() && placed(true) && StandardStrip()==pageLights && !captionRestores && watchedCaption==CaptionHost(h),
        "first frame of replacement toolbar retains the strip, routes and native suppression");
  auxiliary.Click([this](auto const&,auto const&){++auxiliaryClicks;});
  RunButton(h,auxiliary);
  break;
 }
 case 8:
  Check(auxiliaryClicks==2 && actionClicks==1 && !originalClicks,"new toolbar routes its own action once");
  if(gridTemplate) {
   WatchFirstRebuiltFrame();
   standard.FlowDirection(x::FlowDirection::LeftToRight);
   step=10;
   break;
  }
  [[fallthrough]];
 case 10:
  if(gridTemplate) Check(current() && placed(false) && StandardStrip()==pageLights && !captionRestores,
                         "return to leading column preserves application controls");
  step=9;
  StopCaptionWatch(h);
  WatchFirstRebuiltFrame();
  Check(SendMessageW(h,styler::DetachMessage(),WPARAM(h),0)==styler::Acknowledged,"release custom row");
  break;
 case 9:
  Check(retained() && restored() && firstRebuiltFrame==8 && !CaptionState(h) && slotFrame && HasInput(auxiliary,h) &&
        appRow.Children().Size()==2 && appRow.Children().GetAt(0)==auxiliary &&
        appRow.Children().GetAt(1)==appPresenter,"untouched original order, binding, template and stock input");
  if(gridTemplate) {
   Check(!SendMessageW(h,WM_APP+40,17,0),"remount for live column binding");
   step=11;
   break;
  } else {
   appRow.as<c::StackPanel>().Orientation(c::Orientation::Vertical);
   Check(SendMessageW(h,WM_APP+40,17,0)==ERROR_NOT_SUPPORTED && !CaptionState(h) && retained() &&
         appRow.Children().Size()==2 && !GetPropW(h,styler::OwnerProperty),"non-horizontal template rejected intact");
  }
  evidence<<"PASS standard lifecycle"<<std::endl;
  return false;
 case 11:{
  Check(placed(false) && retained() && ObserveTitle()==7,"active grid before app installs column binding");
  Check(NativeTitleState(h,true),"grid owns native accessibility suppression");
  auto red=StandardStrip().Children().GetAt(0).as<c::Button>();
  auto peer=x::Automation::Peers::FrameworkElementAutomationPeer::CreatePeerForElement(red);
  auto invoke=peer.GetPattern(x::Automation::Peers::PatternInterface::Invoke).as<x::Automation::Provider::IInvokeProvider>();
  columnModel=c::Border();
  columnModel.Tag(winrt::box_value(int32_t(0)));
  x::Data::Binding binding;
  binding.Source(columnModel);
  binding.Path(x::PropertyPath(L"Tag"));
  binding.Mode(x::Data::BindingMode::OneWay);
  auto prop=c::Grid::ColumnProperty();
  WatchFirstRebuiltFrame();
  x::Data::BindingOperations::SetBinding(auxiliary,prop,binding);
  columnBinding=auxiliary.GetBindingExpression(prop);
  // Cover both event orderings. An invocation must not be needed for
  // the adapter to notice the binding and restore the native controls.
  if(toolbarSelector) invoke.Invoke();
  break;
 }
 case 12:{
  auto bound=[&]{
   return columnBinding && auxiliary.GetBindingExpression(c::Grid::ColumnProperty())==columnBinding &&
          c::Grid::GetColumn(auxiliary)==0 && c::Grid::GetColumn(appPresenter)==lastColumn &&
          appRow.Children().Size()==2 && appRow.as<c::Grid>().ColumnDefinitions().Size()==uint32_t(lastColumn+1) &&
          (!gridGap || appRow.as<c::Grid>().ColumnDefinitions().GetAt(1)==appSpacer) &&
          !GetPropW(h,styler::OwnerProperty) && !CaptionState(h) && retained();
  };
  evidence<<"changed grid binding="<<bound()<<" vetoes="<<vetoed<<" routes="<<slotFrame<<std::endl;
  Check(!vetoed && bound() && firstRebuiltFrame==8 && slotFrame && HasInput(auxiliary,h),
        toolbarSelector ? "new binding keeps stock input on first frame and cancels old close" :
                          "binding change alone restores stock input on first frame");
  Check(NativeTitleState(h,false),"new application binding restores native accessibility");
  Check(SendMessageW(h,WM_APP+40,17,0)==ERROR_NOT_SUPPORTED && bound(),
        "bound grid column rejected intact");
  RunButton(h,auxiliary);
  break;
 }
 case 13:
  Check(auxiliaryClicks==3 && !vetoed && actionClicks==1,"application action works after binding handoff");
  evidence<<"PASS standard lifecycle"<<std::endl;
  return false;
 }
 return true;
}
c::Border toolModel{nullptr};
c::TitleBarTemplateSettings originalSettings{nullptr};
unsigned editorUnloads{}, hostRemovals{};
x::Data::BindingExpression headerBinding{nullptr};
// The fixture inspects the live template and popup. The title adapter must
// leave both to AutoSuggestBox and only handle the surrounding StackPanel.
template<typename T>
T EditorPart(x::DependencyObject const& parent, winrt::hstring const& name=L"") {
 if(!parent) return nullptr;
 if(auto match=parent.try_as<T>(); match && (name.empty() || match.Name()==name)) return match;
 using Tree=x::Media::VisualTreeHelper;
 for(int i=0;i<Tree::GetChildrenCount(parent);++i)
  if(auto match=EditorPart<T>(Tree::GetChild(parent,i),name)) return match;
 return nullptr;
}
c::ListView openList{nullptr};
bool SuggestionsVisible() {
 auto popups=x::Media::VisualTreeHelper::GetOpenPopupsForXamlRoot(suggest.XamlRoot());
 evidence<<"search open="<<suggest.IsSuggestionListOpen()<<" popups="<<popups.Size()
         <<" items="<<suggest.Items().Size()<<" focus="<<int(headerEditor.FocusState())
         <<" text="<<winrt::to_string(headerEditor.Text())<<" selected="<<headerEditor.SelectionLength()<<std::endl;
 if(!suggest.IsSuggestionListOpen()) return false;
 for(auto popup:popups) {
  if(!popup.Child()) continue;
  auto list=EditorPart<c::ListView>(popup.Child());
  evidence<<"popup content="<<winrt::to_string(winrt::get_class_name(popup.Child()))<<" list="<<bool(list);
  if(list) evidence<<" loaded="<<list.IsLoaded()<<" items="<<list.Items().Size()
                   <<" width="<<list.ActualWidth()<<" height="<<list.ActualHeight();
  evidence<<std::endl;
  if(list && list.IsLoaded() && list.ActualWidth()>0 && list.ActualHeight()>0 && list.Items().Size()==2 &&
     winrt::unbox_value_or<winrt::hstring>(list.Items().GetAt(1),L"")==L"More input B") {
   // Measurements only in the test host. Report the relative visual
   // bounds so an open popup left at its old position is detectable.
   auto bounds=[&](x::FrameworkElement const& item) {
    return item.TransformToVisual(root).TransformBounds({0,0,float(item.ActualWidth()),float(item.ActualHeight())});
   };
   auto field=bounds(suggest);
   auto popupBox=bounds(list);
   evidence<<"suggestion placement field="<<field.X<<","<<field.Y<<"+"<<field.Width<<"x"<<field.Height
           <<" list="<<popupBox.X<<","<<popupBox.Y<<"+"<<popupBox.Width<<"x"<<popupBox.Height<<std::endl;
   if(!openList) openList=list;
   return openList==list;
  }
 }
 return false;
}
bool EditorInPlace() {
 if(!searchSlot) return x::Media::VisualTreeHelper::GetParent(EditorRoot())==toolbar;
 if(!HasSearch(standard) || standard.Content()!=searchControl || !searchControl.IsLoaded()) return false;
 if(!wrappedSearch) return searchControl==suggest;
 return searchControl.as<c::UserControl>().Content()==searchGrid && searchGrid.Children().Size()==3 &&
        searchGrid.Children().GetAt(0)==suggest && c::Grid::GetColumnSpan(suggest)==2 &&
        x::Media::VisualTreeHelper::GetParent(suggest)==searchGrid;
}
bool FocusedEditorRow(HWND h) {
 x::UIElement modeGroup=modeAction;
 if(stackedTools || framedTools) modeGroup=subgroup.Children().GetAt(0);
 auto presenter=Part(L"PART_LeftHeaderPresenter").as<c::ContentPresenter>();
 auto retained=[&] {
  evidence<<"editor focus="<<int(headerEditor.FocusState())<<" selected="<<headerEditor.SelectionLength()
          <<" unloaded="<<editorUnloads<<" routed="<<HasInput(headerEditor,h)
          <<" children="<<actions.Children().Size()<<std::endl;
  // Opening the native suggestion popup can change FocusState from
  // Keyboard to Pointer without changing the actual focused TextBox.
  bool focused=headerEditor.FocusState()==x::FocusState::Keyboard;
  if(pickerEditor)
   focused=x::Input::FocusManager::GetFocusedElement(modeAction.XamlRoot())==pickerEditor &&
           pickerEditor.FocusState()!=x::FocusState::Unfocused;
  if(suggest) {
   auto owner=x::Input::FocusManager::GetFocusedElement(suggest.XamlRoot());
   focused=owner==headerEditor && headerEditor.FocusState()!=x::FocusState::Unfocused;
   evidence<<"focus owner="<<(owner ? winrt::to_string(winrt::get_class_name(owner)) : "none")
           <<" sameEditor="<<focused<<" original="<<OriginalAction(standard)
           <<" sameRoot="<<EditorInPlace()
           <<" rootInput="<<HasInput(suggest,h)<<std::endl;
  }
  return editorUnloads==hostRemovals && focused && headerEditor.SelectedText()==L"input" &&
      headerEditor.IsLoaded() && OriginalAction(standard) && HasSearch(standard) && HasInput(headerEditor,h) &&
      standard.TemplateSettings()==originalSettings && standard.GetBindingExpression(c::TitleBar::LeftHeaderProperty())==headerBinding &&
      !presenter.ContentTemplate() && x::Media::VisualTreeHelper::GetParent(standard.LeftHeader())==presenter &&
      EditorInPlace() && x::Media::VisualTreeHelper::GetParent(action)==toolbar &&
      (!suggest || (suggest.Text()==L"More input" && EditorPart<c::TextBox>(suggest)==headerEditor && HasInput(suggest,h))) &&
      EditorParents() && (!deepEditor || ((modeGroup.Visibility()==x::Visibility::Collapsed || HasInput(modeAction,h)) &&
       x::Media::VisualTreeHelper::GetParent(subgroup)==actions &&
       x::Media::VisualTreeHelper::GetParent(toolbar)==
           ((framedTools || stackedTools) ? subgroup.Children().GetAt(1) : subgroup.as<x::UIElement>())));
 };
 auto checkedMode=[&] {
  return switchMode ? modeAction.as<c::ToggleSwitch>().IsOn() :
                      modeAction.as<c::Primitives::ToggleButton>().IsChecked().Value();
 };
 auto mounted=[&] {
  return retained() && slotFrame && firstRebuiltFrame==15 && ObserveTitle()==7 &&
         StandardStrip() && actions.Children().Size()==OriginalCount()+1 && !captionRestores;
 };
 switch(step++) {
 case 0:
  originalSettings=standard.TemplateSettings();
  headerBinding=standard.GetBindingExpression(c::TitleBar::LeftHeaderProperty());
  if(suggest) {
   headerEditor=EditorPart<c::TextBox>(suggest);
   Check(bool(headerEditor),"original search template contains its text editor");
  }
  EditorRoot().Unloaded([this](auto const&,auto const&){++editorUnloads;});
  Check(headerEditor.Focus(x::FocusState::Keyboard),"keyboard focus in original header editor");
  headerEditor.Select(5,5);
  if(suggest) {
   auto candidates=winrt::single_threaded_observable_vector<winrt::Windows::Foundation::IInspectable>();
   candidates.Append(winrt::box_value(L"More input A"));
   candidates.Append(winrt::box_value(L"More input B"));
   suggest.ItemsSource(candidates);
   suggest.IsSuggestionListOpen(true);
   step=21;
   break;
  }
  [[fallthrough]];
 case 21:
  step=1;
  if(suggest) Check(SuggestionsVisible(),"suggestions available before attach");
  Check(retained() && actions.Children().Size()==OriginalCount(),"original selection and input route");
  if(searchExit && !redSearchExit) {
   // Reproduce an early end between registration and the first rendering
   // delivery, both without a module and with a rejected title.
   WatchFirstRebuiltFrame();
   if(wrappedSearch) {
    auto extra=searchGrid.Children().GetAt(1);
    extra.IsHitTestVisible(true);
    auto result=SendMessageW(h,WM_APP+40,17,0);
    Check(result==ERROR_NOT_SUPPORTED && testAdapter && !GetPropW(h,styler::OwnerProperty) &&
          !CaptionState(h) && !StandardStrip() && retained() && SuggestionsVisible(),
          "declined search remains usable before immediate exit");
   } else Check(!testAdapter && !StandardStrip() && !CaptionState(h),
                "stock search exits without loading an adapter");
   Check(watchingRender,"search exit starts with a pending first frame");
   // A separate probe records the next delivery using only the test HWND.
   // Never inspect WinUI objects once the window has closed.
   auto probe=std::make_shared<winrt::event_token>();
   *probe=x::Media::CompositionTarget::Rendering([probe,h](auto const&,auto const&){
    x::Media::CompositionTarget::Rendering(*probe);
    std::ofstream("delivery.log")<<"next rendering hwnd="<<bool(IsWindow(h))<<std::endl;
   });
   suggest.IsSuggestionListOpen(false);
   openList=nullptr;
   action.Focus(x::FocusState::Keyboard);
   return false;
  }
  if(wrappedSearch) {
   auto extra=searchGrid.Children().GetAt(1);
   extra.IsHitTestVisible(true);
   auto refused=SendMessageW(h,WM_APP+40,17,0);
   Check(refused==ERROR_NOT_SUPPORTED && !StandardStrip() && !CaptionState(h) &&
         !GetPropW(h,styler::OwnerProperty) && extra.IsHitTestVisible() && retained() && SuggestionsVisible(),
         "interactive search sibling keeps original title and focus");
   extra.IsHitTestVisible(false);
  }
  WatchFirstRebuiltFrame();
  Check(!SendMessageW(h,WM_APP+40,17,0),"attach without reparenting an editor");
  break;
 case 1:
  Check(mounted(),"first arranged frame keeps the editor, binding and all actions");
  if(suggest) Check(SuggestionsVisible(),"open suggestions retained through attach");
  if(redSearchExit) {
   pageLights=StandardStrip();
   RunButton(h,pageLights.Children().GetAt(0).as<c::Button>());
   step=24;
   break;
  }
  Check(WatchCaption(h),
        "observe native button visibility and enabled state while updating the row");
  pageLights=StandardStrip();
  WatchFirstRebuiltFrame();
  action.Content(winrt::box_value(L"Document tools"));
  break;
 case 2:
  Check(mounted() && StandardStrip()==pageLights,"wider action retains selection and original strip");
  if(deepEditor) {
   WatchFirstRebuiltFrame();
   if(stackedTools) {
    auto stack=subgroup.Children().GetAt(1).as<c::StackPanel>();
    Check(stack.Orientation()==c::Orientation::Vertical,"initial vertical editor and progress");
    stack.Children().GetAt(1).as<c::ProgressBar>().Value(80);
    stack.Orientation(c::Orientation::Horizontal);
   }
   if(actionGrid) subgroup.as<c::Grid>().ColumnSpacing(4);
   if(framedTools) {
    modeGroup.as<c::Border>().Padding({4,0,6,0});
    subgroup.Children().GetAt(1).as<c::Border>().Padding({6,0,4,0});
   }
   if(statusLayers) {
    statusImage.Visibility(x::Visibility::Collapsed);
    statusRing.Visibility(x::Visibility::Visible);
    statusRing.IsActive(true);
    subgroup.Children().GetAt(4).as<c::TextBlock>().Text(L"Saving");
   }
   if(statusGrid) {
    subgroup.Children().GetAt(2).as<c::TextBlock>().Text(L"Saving");
    subgroup.Children().GetAt(3).as<c::ProgressBar>().Value(80);
   }
   if(switchMode) {
    action.Opacity(0);
    action.IsHitTestVisible(false);
   }
   modeGroup.Visibility(x::Visibility::Collapsed);
   break;
  }
  [[fallthrough]];
 case 3:
  if(deepEditor) {
   Check(modeGroup.Visibility()==x::Visibility::Collapsed && mounted() && StandardStrip()==pageLights,
         "collapsed intermediate command keeps the same lamps, selection and native suppression");
   WatchFirstRebuiltFrame();
   if(switchMode) {
    Check(!action.Opacity() && !action.IsHitTestVisible() && !modeUnloads,
          "faded tools action and collapsed switch keep their original state");
    if(statusLayers) {
     Check(statusRing.IsActive() && statusRing.ActualWidth()>0 && statusRing.Parent()==subgroup &&
           statusImage.Visibility()==x::Visibility::Collapsed && statusImage.Parent()==subgroup &&
           subgroup.Children().GetAt(4).as<c::TextBlock>().Text()==L"Saving",
           "status ring replaces the icon in its original cell");
     statusRing.IsActive(false);
     statusRing.Visibility(x::Visibility::Collapsed);
     statusImage.Visibility(x::Visibility::Visible);
    }
    if(statusGrid) Check(subgroup.Children().GetAt(2).as<c::TextBlock>().Text()==L"Saving" &&
                         subgroup.Children().GetAt(3).as<c::ProgressBar>().Value()==80,
                         "status label and progress update in the original cells");
    if(stackedTools) {
     auto stack=subgroup.Children().GetAt(1).as<c::StackPanel>();
     Check(modeAction.Visibility()==x::Visibility::Visible && modeGroup.Visibility()==x::Visibility::Collapsed,
           "collapsed options group keeps the original switch visible locally");
     Check(stack.Orientation()==c::Orientation::Horizontal && stack.Children().GetAt(1).as<c::ProgressBar>().Value()==80,
           "stacked editor changes direction and retains progress");
     stack.Orientation(c::Orientation::Vertical);
    }
    if(framedTools) Check(modeAction.Visibility()==x::Visibility::Visible &&
                          modeGroup.as<c::Border>().Padding()==x::Thickness{4,0,6,0} && EditorParents(),
                          "framed switch keeps its own visibility and padding");
    if(framedTools) Check(EditorParents() && subgroup.Children().GetAt(1).as<c::Border>().Padding()==x::Thickness{6,0,4,0},
                          "framed toolbar retains its child and updated padding");
    if(actionGrid) Check(EditorParents() && subgroup.as<c::Grid>().ColumnSpacing()==4,
                         "nested grid retains its own columns and spacing");
    action.IsHitTestVisible(true);
    action.Opacity(1);
   }
   modeGroup.Visibility(x::Visibility::Visible);
   break;
  }
  [[fallthrough]];
 case 4:
  if(deepEditor) Check(modeGroup.Visibility()==x::Visibility::Visible && mounted() && StandardStrip()==pageLights,
       "showing the intermediate command restores its route without replacing lights or editor");
  step=5;
  WatchFirstRebuiltFrame();
  standard.FlowDirection(x::FlowDirection::RightToLeft);
  standard.IsPaneToggleButtonVisible(true);
  break;
 case 5:
  Check(mounted() && StandardStrip()==pageLights,"physical left edge, new pane and selected editor in RTL");
  if(statusLayers) Check(statusImage.Parent()==subgroup && statusImage.ActualWidth()>0 &&
       statusImage.Source().as<x::Media::Imaging::BitmapImage>().PixelWidth()>0 && !statusRing.IsActive() &&
       statusRing.Visibility()==x::Visibility::Collapsed && EditorParents(),
       "same status image returns in the mirrored row");
  if(suggest) {
   Check(SuggestionsVisible(),"original suggestion list and text on direction change");
   auto submit=EditorPart<c::Button>(suggest,L"QueryButton");
   Check(submit && submit.IsEnabled() && submit.IsLoaded() && submit.ActualWidth()>0,"original query button remains available");
   RunButton(h,submit);
   step=22;
   break;
  }
  [[fallthrough]];
 case 22:
  step=6;
  if(suggest) {
   Check(queryCalls==1 && lastQuery==L"More input" && !originalClicks && !actionClicks,"original search query submitted once");
   // Submitting a query can select the whole query. Start a new selection.
   suggest.IsSuggestionListOpen(false);
   headerEditor.Focus(x::FocusState::Keyboard);
   headerEditor.Select(5,5);
  }
  if(navigationRow) {
   CheckRoute(h,modeAction);
   Check(!modeClicks && !modeUnloads && !captionRestores && StandardStrip()==pageLights,
         "navigation remains in the original toolbar");
   if(menuRow) {
    auto file=modeAction.as<c::MenuBar>().Items().GetAt(0);
    CheckRoute(h,file);
    auto peer=x::Automation::Peers::FrameworkElementAutomationPeer::CreatePeerForElement(file);
    peer.GetPattern(x::Automation::Peers::PatternInterface::ExpandCollapse).as<x::Automation::Provider::IExpandCollapseProvider>().Expand();
    step=38;
   } else if(pathRow) {
    auto items=EditorPart<c::ItemsRepeater>(modeAction);
    auto home=items.TryGetElement(1).as<c::BreadcrumbBarItem>();
    RunButton(h,home);
    step=39;
   } else {
    auto tab=modeAction.as<c::TabView>().TabItems().GetAt(1).as<c::TabViewItem>();
    CheckRoute(h,tab);
    auto peer=x::Automation::Peers::FrameworkElementAutomationPeer::CreatePeerForElement(tab);
    peer.GetPattern(x::Automation::Peers::PatternInterface::SelectionItem).as<x::Automation::Provider::ISelectionItemProvider>().Select();
    step=39;
   }
   break;
  }
  if(commandMode) {
   auto more=EditorPart<c::Button>(modeAction,L"MoreButton");
   Check(more && HasInput(primaryTool,h) && HasInput(more,h) && !modeClicks && !modeOpens,
         "command bar primary and overflow retain title input");
   RunButton(h,primaryTool);
   step=35;
   break;
  }
  if(splitMode) {
   auto primary=EditorPart<c::Button>(modeAction,L"PrimaryButton");
   auto secondary=EditorPart<c::Button>(modeAction,L"SecondaryButton");
   Check(primary && secondary && HasInput(primary,h) && HasInput(secondary,h) && !modeClicks && !modeOpens,
         "both split command surfaces retain title input");
   RunButton(h,primary);
   step=30;
   break;
  }
  if(comboMode) {
   CheckRoute(h,modeAction);
   auto peer=x::Automation::Peers::FrameworkElementAutomationPeer::CreatePeerForElement(modeAction);
   Check(bool(peer),"selector exposes an automation peer");
   auto pattern=peer.GetPattern(x::Automation::Peers::PatternInterface::ExpandCollapse);
   Check(bool(pattern),"selector supports expansion");
   pattern.as<x::Automation::Provider::IExpandCollapseProvider>().Expand();
   step=25;
   break;
  }
  if(calendarMode || dateMode || timeMode) {
   CheckRoute(h,modeAction);
   Check(!modeClicks && !modeUnloads,"original date or time editor retained");
   if(calendarMode) {
    modeAction.as<c::CalendarDatePicker>().IsCalendarOpen(true);
    step=33;
    break;
   }
   if(dateMode) modeAction.as<c::DatePicker>().Date(chosenDay);
   else modeAction.as<c::TimePicker>().Time(std::chrono::hours(10));
  } else if(numberMode || sliderMode) {
   CheckRoute(h,modeAction);
   auto peer=x::Automation::Peers::FrameworkElementAutomationPeer::CreatePeerForElement(modeAction);
   Check(bool(peer),"range control exposes an automation peer");
   auto range=peer.GetPattern(x::Automation::Peers::PatternInterface::RangeValue)
                  .as<x::Automation::Provider::IRangeValueProvider>();
   Check(!range.IsReadOnly() && range.Value()==25 && !modeClicks,"original range and value retained");
   range.SetValue(50);
  } else if(toggleMode) {
   CheckRoute(h,modeAction);
   auto peer=x::Automation::Peers::FrameworkElementAutomationPeer::CreatePeerForElement(modeAction);
   peer.GetPattern(x::Automation::Peers::PatternInterface::Toggle).as<x::Automation::Provider::IToggleProvider>().Toggle();
  } else if(deepEditor) RunButton(h,modeAction);
  RunButton(h,action);
  break;
 case 33: {
  auto picker=modeAction.as<c::CalendarDatePicker>();
  Check(picker.IsCalendarOpen() && modeOpens==1 && !captionRestores && StandardStrip()==pageLights,
        "calendar opens in its original title row");
  picker.Date(winrt::box_value(chosenDay).as<winrt::Windows::Foundation::IReference<winrt::Windows::Foundation::DateTime>>());
  picker.IsCalendarOpen(false);
  step=34;
  break;
 }
 case 34:
  Check(!modeUnloads && modeCloses==1 && modeClicks==1 && !captionRestores && StandardStrip()==pageLights,
        "calendar closes after one value change");
  Check(headerEditor.Focus(x::FocusState::Keyboard),"editor receives focus after calendar closes");
  headerEditor.Select(5,5);
  RunButton(h,action);
  step=6;
  break;
 case 38: {
  auto entry=modeAction.as<c::MenuBar>().Items().GetAt(0).Items().GetAt(0);
  Check(entry.IsLoaded() && !modeClicks,"original menu popup opens");
  auto peer=x::Automation::Peers::FrameworkElementAutomationPeer::CreatePeerForElement(entry);
  peer.GetPattern(x::Automation::Peers::PatternInterface::Invoke).as<x::Automation::Provider::IInvokeProvider>().Invoke();
  step=39;
  break;
 }
 case 39:
  Check(modeClicks==1 && !modeUnloads && !captionRestores && StandardStrip()==pageLights,
        "navigation fires once without replacing the title");
  Check(headerEditor.Focus(x::FocusState::Keyboard),"return focus from navigation");
  headerEditor.Select(5,5);
  RunButton(h,action);
  step=6;
  break;
 case 35:
  Check(modeClicks==1 && !modeOpens && !splitChoices,"command bar primary runs alone");
  RunButton(h,EditorPart<c::Button>(modeAction,L"MoreButton"));
  break;
 case 36: {
  evidence<<"overflow opened="<<modeOpens<<" closed="<<modeCloses<<" loaded="<<extraTool.IsLoaded()
          <<" open="<<modeAction.as<c::CommandBar>().IsOpen()<<" restores="<<captionRestores<<std::endl;
  Check(modeOpens==1 && !modeCloses && extraTool.IsLoaded() && modeAction.as<c::CommandBar>().IsOpen() &&
        !captionRestores && StandardStrip()==pageLights,"original command overflow opens");
  auto peer=x::Automation::Peers::FrameworkElementAutomationPeer::CreatePeerForElement(extraTool);
  peer.GetPattern(x::Automation::Peers::PatternInterface::Invoke).as<x::Automation::Provider::IInvokeProvider>().Invoke();
  break;
 }
 case 37:
  evidence<<"overflow choices="<<splitChoices<<" closed="<<modeCloses<<" unloads="<<modeUnloads<<std::endl;
  Check(modeCloses==1 && splitChoices==1 && modeClicks==1 && !modeUnloads &&
        !captionRestores && StandardStrip()==pageLights,"overflow fires once without replacing the title");
  Check(headerEditor.Focus(x::FocusState::Keyboard),"editor focus after command overflow");
  headerEditor.Select(5,5);
  RunButton(h,action);
  step=6;
  break;
 case 30:
  Check(modeClicks==1 && !modeOpens && !splitChoices &&
        (!splitToggle || modeAction.as<c::ToggleSplitButton>().IsChecked()),
        "primary split command fires alone");
  RunButton(h,EditorPart<c::Button>(modeAction,L"SecondaryButton"));
  break;
 case 31: {
  Check(modeOpens==1 && !modeCloses && modeClicks==1 && splitItem.IsLoaded() &&
        modeAction.as<c::SplitButton>().Flyout()==splitMenu && !captionRestores && StandardStrip()==pageLights,
        "secondary split command opens its original flyout");
  auto peer=x::Automation::Peers::FrameworkElementAutomationPeer::CreatePeerForElement(splitItem);
  peer.GetPattern(x::Automation::Peers::PatternInterface::Invoke).as<x::Automation::Provider::IInvokeProvider>().Invoke();
  break;
 }
 case 32:
  Check(modeOpens==1 && modeCloses==1 && splitChoices==1 && modeClicks==1 && !modeUnloads &&
        !captionRestores && StandardStrip()==pageLights,"flyout command runs once without retriggering primary");
  Check(headerEditor.Focus(x::FocusState::Keyboard),"editor receives focus after split flyout closes");
  headerEditor.Select(5,5);
  RunButton(h,action);
  step=6;
  break;
 case 25: {
  auto picker=modeAction.as<c::ComboBox>();
  auto item=picker.ContainerFromIndex(1).try_as<c::ComboBoxItem>();
  Check(picker.IsDropDownOpen() && modeOpens==1 && !modeClicks && item && item.IsLoaded() &&
        picker.SelectedIndex()==0 && StandardStrip()==pageLights && !captionRestores,
        "original drop-down opened with both options and unchanged caption");
  auto peer=x::Automation::Peers::FrameworkElementAutomationPeer::CreatePeerForElement(item);
  x::Automation::Provider::ISelectionItemProvider selection{nullptr};
  if(peer) {
   auto pattern=peer.GetPattern(x::Automation::Peers::PatternInterface::SelectionItem);
   if(pattern) selection=pattern.try_as<x::Automation::Provider::ISelectionItemProvider>();
  }
  evidence<<"combo item peer="<<bool(peer)<<" selection provider="<<bool(selection)<<std::endl;
  if(selection) selection.Select();
  else item.IsSelected(true);
  if(picker.IsDropDownOpen()) picker.IsDropDownOpen(false);
  break;
 }
 case 26: {
  auto picker=modeAction.as<c::ComboBox>();
  evidence<<"combo opened="<<modeOpens<<" closed="<<modeCloses<<" changed="<<modeClicks
          <<" selected="<<picker.SelectedIndex()<<" unloaded="<<modeUnloads<<std::endl;
  Check(!picker.IsDropDownOpen() && modeCloses==1 && modeClicks==1 && picker.SelectedIndex()==1 &&
        !modeUnloads && !captionRestores && StandardStrip()==pageLights && HasInput(picker,h),
        "original selector receives one choice without unloading");
  Check(headerEditor.Focus(x::FocusState::Keyboard),"editor receives focus after picker closes");
  headerEditor.Select(5,5);
  RunButton(h,action);
  step=6;
  break;
 }
 case 6:
  if(toggleMode) Check(checkedMode(),
        "toggle state changed through its own provider");
  if(deepEditor) Check(modeClicks==1 && actionClicks==1 && !originalClicks,
       "outer and inner toolbar commands routed independently");
  Check(actionClicks==1 && retained(),"original action invokes once without dropping selection");
  Check(action.Focus(x::FocusState::Keyboard),"host transfers focus before removing its editor");
  WatchFirstRebuiltFrame();
  removedEditor=true;
  ++hostRemovals;
  if(searchSlot) {
   c::Button alternate;
   alternate.Name(L"Search");
   alternate.Content(winrt::box_value(L"Find"));
   centerSource.Tag(alternate);
  } else {
   uint32_t at{};
   Check(toolbar.Children().IndexOf(EditorRoot(),at),"locate original editor");
   toolbar.Children().RemoveAt(at);
  }
  break;
 case 7:
  Check(editorUnloads==1 && slotFrame && firstRebuiltFrame==15 && !captionRestores &&
        action.FocusState()==x::FocusState::Keyboard && StandardStrip()==pageLights && OriginalAction(standard),
        "host removal keeps the same strip, focused action and native suppression");
  WatchFirstRebuiltFrame();
  removedEditor=false;
  if(searchSlot) centerSource.Tag(searchControl);
  else {
   uint32_t at{};
   Check(toolbar.Children().IndexOf(action,at),"locate original action");
   toolbar.Children().InsertAt(at+1,EditorRoot());
  }
  break;
 case 8:
  Check(headerEditor.Focus(x::FocusState::Keyboard),"host can return focus to reinserted editor");
  headerEditor.Select(5,5);
  Check(mounted() && StandardStrip()==pageLights && watchedCaption==CaptionHost(h),
        "reinserted editor receives input without native flash or strip replacement");
  if(editableMode) {
   auto picker=modeAction.as<c::ComboBox>();
   pickerEditor=EditorPart<c::TextBox>(picker);
   Check(picker.IsEditable() && picker.SelectedIndex()==1 && pickerEditor && pickerEditor.IsLoaded() &&
         pickerEditor.Focus(x::FocusState::Keyboard) && HasInput(pickerEditor,h),
         "original picker editor accepts keyboard focus");
   step=27;
   break;
  }
  if(suggest) {
   openList=nullptr;
   suggest.IsSuggestionListOpen(true);
   step=23;
   break;
  }
  [[fallthrough]];
 case 27:
  if(editableMode) {
   // Keyboard focus first selects the full item. Enter the draft only
   // after that native transition, as a user editing the field would.
   Check(pickerEditor.Text()==L"Edit" &&
         x::Input::FocusManager::GetFocusedElement(modeAction.XamlRoot())==pickerEditor,
         "picker has the selected item after keyboard focus settles");
   pickerEditor.Text(L"New draft");
   pickerEditor.Select(4,5);
   break;
  }
  [[fallthrough]];
 case 28:
  if(editableMode) {
   auto picker=modeAction.as<c::ComboBox>();
   draftChoice=picker.SelectedIndex();
   draftChanges=modeClicks;
   evidence<<"editable picker text="<<winrt::to_string(pickerEditor.Text())<<" choice="<<draftChoice
           <<" changes="<<draftChanges<<" selection="<<pickerEditor.SelectionLength()<<std::endl;
   Check(pickerEditor.Text()==L"New draft" && pickerEditor.SelectedText()==L"draft" &&
         HasInput(pickerEditor,h) && EditorPart<c::TextBox>(picker)==pickerEditor && mounted() &&
         StandardStrip()==pageLights && !modeUnloads && !picker.IsDropDownOpen(),
         "original picker accepts an uncommitted selection");
   WatchFirstRebuiltFrame();
   action.Content(winrt::box_value(L"Options"));
   break;
  }
  [[fallthrough]];
 case 29:
  if(editableMode)
   Check(mounted() && StandardStrip()==pageLights && pickerEditor.SelectedText()==L"draft" &&
         HasInput(pickerEditor,h) && !modeUnloads && modeClicks==draftChanges,
         "picker keeps its selection when a sibling changes width");
  [[fallthrough]];
 case 23:
  step=9;
  if(suggest) Check(SuggestionsVisible(),"original suggestions reopened after reinsertion");
  StopCaptionWatch(h);
  WatchFirstRebuiltFrame();
  Check(SendMessageW(h,styler::DetachMessage(),WPARAM(h),0)==styler::Acknowledged,"detach while editing");
  break;
 case 9:
  if(editableMode) {
   auto picker=modeAction.as<c::ComboBox>();
   Check(picker.IsEditable() && EditorPart<c::TextBox>(picker)==pickerEditor && pickerEditor.IsLoaded() &&
         pickerEditor.Text()==L"New draft" && pickerEditor.SelectedText()==L"draft" && HasInput(pickerEditor,h) &&
         x::Input::FocusManager::GetFocusedElement(picker.XamlRoot())==pickerEditor,
         "picker keeps its live draft, focus and selection on release");
  }
  if(calendarMode || dateMode || timeMode) {
   const bool valueRetained=timeMode ? modeAction.as<c::TimePicker>().Time()==std::chrono::hours(10) :
                 dateMode ? modeAction.as<c::DatePicker>().Date()==chosenDay :
                 modeAction.as<c::CalendarDatePicker>().Date().Value()==chosenDay;
   Check(!modeUnloads && modeClicks==1 && valueRetained && HasInput(modeAction,h),
         "picker keeps its value and route after release");
  }
  if(numberMode || sliderMode) {
   auto current=numberMode ? modeAction.as<c::NumberBox>().Value() : modeAction.as<c::Slider>().Value();
   Check(!modeUnloads && modeClicks==1 && current==50 && HasInput(modeAction,h),
         "range control keeps its value and route after release");
  }
  if(navigationRow) {
   bool retainedValue=menuRow ? !modeAction.as<c::MenuBar>().Items().GetAt(0).Items().GetAt(0).IsLoaded() :
      pathRow ? bool(modeAction.as<c::BreadcrumbBar>().ItemsSource()) :
      modeAction.as<c::TabView>().SelectedIndex()==1;
   Check(retainedValue && !modeUnloads && modeClicks==1 && HasInput(modeAction,h),
         "navigation and selection survive release");
  }
  if(commandMode) {
   auto bar=modeAction.as<c::CommandBar>();
   Check(!modeUnloads && modeClicks==1 && splitChoices==1 && !bar.IsOpen() &&
         bar.PrimaryCommands().GetAt(0)==primaryTool && bar.SecondaryCommands().GetAt(0)==extraTool &&
         HasInput(primaryTool,h) && HasInput(EditorPart<c::Button>(bar,L"MoreButton"),h),
         "command vectors and both input routes survive release");
  }
  if(splitMode) Check(!modeUnloads && modeClicks==1 && splitChoices==1 &&
        modeAction.as<c::SplitButton>().Flyout()==splitMenu &&
        (!splitToggle || modeAction.as<c::ToggleSplitButton>().IsChecked()) &&
        HasInput(EditorPart<c::Button>(modeAction,L"PrimaryButton"),h) &&
        HasInput(EditorPart<c::Button>(modeAction,L"SecondaryButton"),h),
        "split command retains both routes and state after release");
  if(comboMode) Check(!modeUnloads && modeClicks==(editableMode ? draftChanges : 1) &&
        modeAction.as<c::ComboBox>().SelectedIndex()==(editableMode ? draftChoice : 1) &&
        HasInput(modeAction,h),"selector retains its choice and input on release");
  if(toggleMode) Check(modeClicks==1 && !modeUnloads && checkedMode() &&
        HasInput(modeAction,h),"checked toggle retains its own route on release");
  Check(retained() && slotFrame && firstRebuiltFrame==8 && !CaptionState(h) && !StandardStrip() &&
        actions.Children().Size()==OriginalCount(),"restored original order, editor, stock caption and input areas");
  if(suggest) {
   Check(SuggestionsVisible() && queryCalls==1,"open suggestions retained through release");
   suggest.IsSuggestionListOpen(false);
   openList=nullptr;
  }
  if(searchSlot) Check(EditorInPlace(),"center search binding and hierarchy preserved through release");
  CheckRoute(h,action);
  CheckRoute(h,standard.Content().as<x::FrameworkElement>());
  CheckRoute(h,HelpButton());
  RunButton(h,HelpButton());
  break;
 case 24:
  Check(vetoed==1 && !queryCalls && !actionClicks && !originalClicks && !editorUnloads &&
        IsWindowVisible(h) && StandardStrip()==pageLights && mounted() && SuggestionsVisible(),
        "vetoed red close retains search popup, selection and native suppression");
  RunButton(h,pageLights.Children().GetAt(0).as<c::Button>());
  closingWithLamp=true;
  return false;
 case 10:
  Check(originalClicks==1 && editorUnloads==1,"original help works after release");
  // Move focus out of the selected 1.8 editor before host shutdown.
  action.Focus(x::FocusState::Keyboard);
  evidence<<"PASS standard lifecycle"<<std::endl;
  return false;
 }
 return true;
}
bool FocusedHeader(HWND h) {
 auto presenter=Part(L"PART_LeftHeaderPresenter").as<c::ContentPresenter>();
 auto bound=[&]{
  evidence<<"focus="<<int(action.FocusState())<<" inherited="<<(action.DataContext()==toolModel)
          <<" loaded="<<action.IsLoaded()<<" binding="<<bool(action.GetBindingExpression(c::ContentControl::ContentProperty()))
          <<std::endl;
  return KeptIcon(h) && standard.TemplateSettings()==originalSettings && OriginalAction(standard) && HasSearch(standard) && action.IsLoaded() &&
      action.DataContext()==toolModel && action.GetBindingExpression(c::ContentControl::ContentProperty()) &&
      action.Content()==toolModel.Tag();
 };
 switch(step++) {
 case 0:{
  originalSettings=standard.TemplateSettings();
  toolModel=c::Border();
  toolModel.Tag(winrt::box_value(L"Document tools"));
  standard.DataContext(toolModel);
  x::Data::Binding binding;
  binding.Path(x::PropertyPath(L"Tag"));
  binding.Mode(x::Data::BindingMode::OneWay);
  x::Data::BindingOperations::SetBinding(action,c::ContentControl::ContentProperty(),binding);
  Check(!presenter.ContentTemplate() && bound() && action.Focus(x::FocusState::Keyboard),
        "original action has inherited data, label binding and keyboard focus");
  evidence<<"stock presenter stretch="<<(presenter.HorizontalAlignment()==x::HorizontalAlignment::Stretch)
          <<" margin="<<(presenter.Margin()==x::Thickness{})<<" padding="<<(presenter.Padding()==x::Thickness{})
          <<" templateUnset="<<(presenter.ReadLocalValue(c::ContentPresenter::ContentTemplateProperty())==x::DependencyProperty::UnsetValue())
          <<" selectorUnset="<<(presenter.ReadLocalValue(c::ContentPresenter::ContentTemplateSelectorProperty())==x::DependencyProperty::UnsetValue())
          <<" transformUnset="<<(presenter.ReadLocalValue(x::UIElement::RenderTransformProperty())==x::DependencyProperty::UnsetValue())
          <<" width="<<presenter.Width()<<" max="<<presenter.MaxWidth()<<" clip="<<bool(presenter.Clip())
          <<" hit="<<presenter.IsHitTestVisible()<<std::endl;
  WatchFirstRebuiltFrame();
  auto result=SendMessageW(h,WM_APP+40,17,0);
  if(result) {
   evidence<<"attach failed="<<result<<std::endl;
   CancelRebuiltFrame();
  }
  Check(!result,"attach already visible title with all slots occupied");
  break;
 }
 case 1:
  Check(bound() && (buttonHeader ? bool(presenter.ContentTemplate()) :
          !presenter.ContentTemplate() && x::Media::VisualTreeHelper::GetParent(actions)==presenter &&
          x::Media::VisualTreeHelper::GetParent(action)==actions) && slotFrame && firstRebuiltFrame==15,
        "presentation preserves inherited data and routes the first frame");
  Check(action.FocusState()==x::FocusState::Keyboard,"focused command remains focused through attach");
  WatchFirstRebuiltFrame();
  toolModel.Tag(winrt::box_value(L"Expanded document tools"));
  break;
 case 2:
  Check(bound() && slotFrame && firstRebuiltFrame==15 && action.FocusState()==x::FocusState::Keyboard,
        "bound label update keeps keyboard and input routing");
  RunButton(h,action);
  break;
 case 3:
  Check(actionClicks==1 && action.FocusState()==x::FocusState::Keyboard,"focused command invokes exactly once");
  WatchFirstRebuiltFrame();
  Check(SendMessageW(h,styler::DetachMessage(),WPARAM(h),0)==styler::Acknowledged,"detach focused title");
  break;
 case 4:
  Check(bound() && slotFrame && firstRebuiltFrame==8 && action.FocusState()==x::FocusState::Keyboard && !presenter.ContentTemplate() &&
        !StandardStrip() && !CaptionState(h) && x::Media::VisualTreeHelper::GetParent(standard.LeftHeader())==presenter,
        "restored presenter retains data and keyboard focus");
  if(toggleHeader) Check(action.as<c::Primitives::ToggleButton>().IsChecked().Value() && actionClicks==1,
        "direct toggle keeps its binding, checked state and focus on detach");
  CheckRoute(h,action);
  CheckRoute(h,HelpButton());
  CheckRoute(h,standard.Content().as<c::Button>());
  if(!standard.try_as<c::ITitleBar2>()) {
   // The settings object is supplied by the control. Replacing a bound
   // object, even transiently, could lose the application's local binding.
   auto property=c::TitleBar::TemplateSettingsProperty();
   c::Border model;
   model.Tag(originalSettings);
   x::Data::Binding binding;
   binding.Source(model);
   binding.Path(x::PropertyPath(L"Tag"));
   x::Data::BindingOperations::SetBinding(standard,property,binding);
   auto saved=standard.GetBindingExpression(property);
   Check(saved && SendMessageW(h,WM_APP+40,17,0)==ERROR_NOT_SUPPORTED &&
         standard.GetBindingExpression(property)==saved && !presenter.ContentTemplate() &&
         !CaptionState(h) && bound(),"legacy settings binding preserved");
   standard.SetValue(property,originalSettings);
  }
  {
   auto property=c::ContentPresenter::ContentTemplateSelectorProperty();
   c::Border model;
   x::Data::Binding binding;
   binding.Source(model);
   binding.Path(x::PropertyPath(L"Tag"));
   x::Data::BindingOperations::SetBinding(presenter,property,binding);
   auto saved=presenter.GetBindingExpression(property);
   Check(saved && !presenter.ContentTemplateSelector() && SendMessageW(h,WM_APP+40,17,0)==ERROR_NOT_SUPPORTED &&
         presenter.GetBindingExpression(property)==saved && !presenter.ContentTemplate() && !CaptionState(h) &&
         !GetPropW(h,styler::OwnerProperty) && bound(),"host selector binding is protected even when its value is null");
  }
  evidence<<"PASS standard lifecycle"<<std::endl;
  return false;
 }
 return true;
}
void CheckExtendedEdge(HWND h){
 RECT outer{};
 POINT top{};
 Check(GetWindowRect(h,&outer) && ClientToScreen(h,&top),"read normal window and client origins");
 evidence<<"normal top inset="<<top.y-outer.top<<" side="<<top.x-outer.left<<std::endl;
 Check(top.y==outer.top,"extended title reaches original top edge");
 if(GetWindowLongW(h,GWL_STYLE)&WS_THICKFRAME){
  auto x=outer.left+(outer.right-outer.left)/2;
  auto hit=SendMessageW(h,WM_NCHITTEST,0,MAKELPARAM(x,outer.top));
  evidence<<"resize hit="<<hit<<std::endl;
  Check(hit==HTTOP,"top edge resizes after caption retirement");
 }
}
void Exercise(HWND h){
 bool more=true;
 try{
  auto bar=window.AppWindow().TitleBar();
  auto lights=StandardStrip();
  auto light=[&](unsigned i){
   if(!lights || lights.Children().Size()!=3) winrt::throw_hresult(E_FAIL);
   RunButton(h,lights.Children().GetAt(i).as<x::FrameworkElement>());
  };
  auto frame=[this](){ Check(firstRebuiltFrame==15 && ObserveTitle()==7,"first rebuilt frame at left"); };
  evidence<<"step="<<step<<" title="<<ObserveTitle()<<" rightInset="<<bar.RightInset()
          <<" option="<<int(bar.PreferredHeightOption())<<std::endl;
  if(wcsstr(GetCommandLineW(),L"--pending-bitmap")) {
   switch(step++) {
   case 0:{
    auto ready=KeptIcon(h);
    evidence<<"first bitmap route="<<slotFrame<<" imageWrites="<<startupWrites
            <<" opened="<<startupLoads<<" discarded="<<startupWrong<<std::endl;
    Check(firstRebuiltFrame==15 && slotFrame && ready && !styler::IsOriginalTitlePending(h) &&
          startupSource==retainedIconSource && startupIcon==retainedIcon && startupImage==bitmapImage &&
          !startupWrong && startupWrites<=1 && startupLoads<=1,
          "bitmap title ready at first rendering callback");
    RunButton(h,HelpButton());
    break;
   }
   case 1:
    Check(originalClicks==1 && KeptIcon(h),"help and image remain active after early attach");
    WatchFirstRebuiltFrame();
    Check(SendMessageW(h,styler::DetachMessage(),WPARAM(h),0)==styler::Acknowledged,"detach early bitmap title");
    break;
   default:
    evidence<<"bitmap release imageWrites="<<startupWrites<<" opened="<<startupLoads
            <<" discarded="<<startupWrong<<std::endl;
    Check(slotFrame && firstRebuiltFrame==8 && !StandardStrip() && !CaptionState(h) && KeptIcon(h) &&
          !startupWrong && startupWrites<=1 && startupLoads<=1,"bitmap release restored commands and icon");
    evidence<<"PASS standard lifecycle"<<std::endl;
    more=false;
   }
  } else if(wcsstr(GetCommandLineW(),L"--early-path-attach")) {
   switch(step++) {
   case 0:
    Check(pathReadyAtRender && firstRebuiltFrame==15 && slotFrame && KeptIcon(h) && firstPathElement==retainedIcon,
          "path and inline title ready at first rendering callback");
    RunButton(h,HelpButton());
    break;
   case 1:
    Check(originalClicks==1 && KeptIcon(h),"original help remains active after early attach");
    WatchFirstRebuiltFrame();
    Check(SendMessageW(h,styler::DetachMessage(),WPARAM(h),0)==styler::Acknowledged,"detach early path title");
    break;
   default:
    Check(slotFrame && firstRebuiltFrame==8 && !StandardStrip() && !CaptionState(h) && KeptIcon(h),
          "early path release restored commands and icon");
    evidence<<"PASS standard lifecycle"<<std::endl;
    more=false;
   }
  } else if(!step && !loadedPath && wcsstr(GetCommandLineW(),L"--loaded-path")) {
   Check(!wcsstr(GetCommandLineW(),L"--template-path") && standard.IsLoaded() && !testAdapter && !standard.IconSource() && !CaptionState(h),
         "loaded stock title before a late path source");
   auto source=NewTitlePath();
   loadedPath=source.Data();
   Check(bool(loadedPath),"standalone geometry created");
   standard.IconSource(source);
   Check(standard.IconSource()==source && !testAdapter,"framework accepted the loaded path before attach");
  } else if(wcsstr(GetCommandLineW(),L"--stock-row"))
   more=StockRow(h);
  else if(hostCheck && sharedHeader && wcsstr(GetCommandLineW(),L"--row-handoff"))
   more=RowHandoff(h,lights);
  else if(hostCheck && sharedHeader && wcsstr(GetCommandLineW(),L"--pending-command"))
   more=PendingCommand(h,lights);
  else if(hostCheck && sharedHeader && wcsstr(GetCommandLineW(),L"--pending-title"))
   more=frameStandard && !standard.try_as<c::ITitleBar2>() ? ChangedOuterPath(h,lights) : PendingTitle(h,lights);
  else if(hostCheck && frameStandard && wcsstr(GetCommandLineW(),L"--slot-layout"))
   more=editHeader ? FocusedEditorRow(h) : wcsstr(GetCommandLineW(),L"--host-template") ? CheckAppTemplate(h) :
        AllActions() ? FocusedHeader(h) : TrackSlot(h);
  else if(mixedFrame) more=ExerciseMixed(h);
  else switch(step++){
  case 0:{
   if(firstRebuiltFrame!=7) {
    DescribePage();
    DescribeTemplate(standard);
    if(!hostCheck) evidence<<"post-load probe="<<SendMessageW(h,WM_APP+40,9,0)
            <<" attach="<<SendMessageW(h,WM_APP+40,10,0)<<std::endl;
   }
   Check(firstRebuiltFrame==7 && ObserveTitle()==7,"left header before first render and native area removed");
   CheckExtendedEdge(h);
   // Check actual visual centers after the button templates have been arranged.
   // Loading the strip and loading its template children are separate events.
   auto reference=titleFrame ? titleFrame.as<x::UIElement>() : root.as<x::UIElement>();
   for(unsigned index=0;index<3;++index){
    auto key=lights.Children().GetAt(index).as<c::Button>();
    auto dot=key.Content().as<x::Shapes::Ellipse>();
    auto center=dot.TransformToVisual(reference).TransformPoint({6,6});
    evidence<<"lamp "<<index<<" center="<<center.X<<","<<center.Y<<" diameter="<<dot.ActualWidth()<<std::endl;
    Check(dot.IsLoaded() && dot.ActualWidth()==12 && dot.ActualHeight()==12 &&
          std::abs(center.X-(18.0f+20.0f*index))<=1,"lamp diameter and physical leading inset");
   }
   Check(NativeTitleState(h,true),"old native accessibility actions unavailable");
   if(suggest) Check(suggest.IsLoaded() && HasInput(suggest,h) && OriginalAction(standard) &&
       x::Media::VisualTreeHelper::GetParent(suggest)==toolbar,"search routed at startup");
   Check((DWORD(GetWindowLongW(h,GWL_STYLE))&~WS_VISIBLE)==(savedStyle&~(WS_VISIBLE|WS_DLGFRAME)) &&
         DWORD(GetWindowLongW(h,GWL_EXSTYLE))==savedEx && GetSystemMenu(h,FALSE),
         "only the proxy caption flag retired, menu and extended styles retained");
   SetWindowLongW(h,GWL_STYLE,GetWindowLongW(h,GWL_STYLE)|WS_DLGFRAME);
   Check(!(GetWindowLongW(h,GWL_STYLE)&WS_DLGFRAME) && NativeTitleState(h,true),
         "host style refresh cannot republish old caption");
   auto back=Part(L"PART_BackButton");
   auto left=lights.TransformToVisual(standard).TransformPoint({0,0}).X;
   auto backLeft=back.TransformToVisual(standard).TransformPoint({0,0}).X;
   evidence<<"strip-left="<<left<<" back-left="<<backLeft<<std::endl;
   Check(left+lights.ActualWidth()<=backLeft+1,"back follows lights without overlap");
   RunButton(h,back);
   break;
  }
  case 1:
   Check(originalClicks==1,"back action");
   RunButton(h,HelpButton());
   break;
  case 2:
   Check(originalClicks==2,"help action");
   if(AllActions()) RunButton(h,standard.Content().as<c::Button>());
   light(0); break;
  case 3:
   Check(vetoed==1,"close command once, owner veto");
   if(AllActions()) Check(searchClicks==1 && originalClicks==2,"search action only");
   light(2); break;
  case 4:{
   Check(IsZoomed(h) && ObserveTitle()==7,"maximize");
   MONITORINFO screen{sizeof(screen)};
   RECT visible{};
   Check(GetMonitorInfoW(MonitorFromWindow(h,MONITOR_DEFAULTTONULL),&screen) &&
         SUCCEEDED(DwmGetWindowAttribute(h,DWMWA_EXTENDED_FRAME_BOUNDS,&visible,sizeof(visible))),
         "read maximized work area");
   evidence<<"visible="<<visible.left<<","<<visible.top<<","<<visible.right<<","<<visible.bottom
           <<" work="<<screen.rcWork.left<<","<<screen.rcWork.top<<","<<screen.rcWork.right<<","<<screen.rcWork.bottom<<std::endl;
   Check(EqualRect(&visible,&screen.rcWork),"maximized visible frame matches work area");
   light(2); break;
  }
  case 5:
   Check(!IsZoomed(h) && ObserveTitle()==7,"restore");
   CheckExtendedEdge(h);
   light(1); break;
  case 6:
   Check(IsIconic(h),"minimize");
   ShowWindow(h,SW_RESTORE); break;
  case 7:{
   Check(!IsIconic(h) && ObserveTitle()==7,"restore after minimize");
   CheckExtendedEdge(h);
   // Probe the old system-close region in this test only.
   RECT client{}; GetClientRect(h,&client);
   POINT pt{client.right-oldInset/6,oldHeight/2}; ClientToScreen(h,&pt);
   auto hit=SendMessageW(h,WM_NCHITTEST,0,MAKELPARAM(pt.x,pt.y));
   evidence<<"old close hit="<<hit<<std::endl;
   Check(hit!=HTCLOSE && hit!=HTMAXBUTTON && hit!=HTMINBUTTON,"old native hit target gone");
   if(!hostCheck) ClickPoint(h,pt);
   break;
  }
  case 8:
   if(!hostCheck) Check(vetoed==1,"former close area cannot close");
   if(!standard.try_as<c::ITitleBar2>() && !AllActions()){
    retiredKey=lights.Children().GetAt(0).as<c::Button>();
    Check(retiredKey.Focus(x::FocusState::Keyboard),"lamp keyboard focus before mirror");
    Check(WatchCaption(h),
          "observe native caption through mirror");
   }
   WatchFirstRebuiltFrame();
   standard.FlowDirection(x::FlowDirection::RightToLeft);
   break;
  case 9:
   frame();
   CheckRoute(h,lights.Children().GetAt(0).as<c::Button>());
   CheckRoute(h,Part(L"PART_BackButton"));
   if(retiredKey) {
    auto red=lights.Children().GetAt(0).as<c::Button>();
    evidence<<"first routes="<<slotFrame<<" focus="<<slotFocused<<" now="<<int(red.FocusState())<<std::endl;
    Check(slotFrame && slotFocused && red!=retiredKey && red.FocusState()==x::FocusState::Keyboard,
          "first mirror frame has current input and keyboard focus");
    auto peer=x::Automation::Peers::FrameworkElementAutomationPeer::CreatePeerForElement(retiredKey);
    if(peer) peer.GetPattern(x::Automation::Peers::PatternInterface::Invoke).as<x::Automation::Provider::IInvokeProvider>().Invoke();
   }
   if(AllActions()) Check(slotFrame && HasSearch(standard),"all three application actions routed in RTL");
   if(sharedHeader) CheckRoute(h,action);
   if(sharedHeader && retiredKey) {
    standard.Subtitle(L"Details");
    window.AppWindow().Resize({720,480});
   }
   WatchFirstRebuiltFrame();
   standard.FlowDirection(x::FlowDirection::LeftToRight);
   break;
  case 10:
   frame();
   if(retiredKey) {
    StopCaptionWatch(h);
    Check(slotFrame && slotFocused && !captionRestores && vetoed==1 && watchedCaption==CaptionHost(h),
          "round trip retains input and focus without native restore or stale close");
    if(sharedHeader){
     Check(Part(L"PART_SubtitleText").Visibility()==x::Visibility::Visible &&
           OriginalAction(standard), "narrow title keeps lazy subtitle and bound actions");
     window.AppWindow().Resize({1120,720});
    }
    retiredKey=nullptr;
   }
   WatchFirstRebuiltFrame();
   if(frameStandard) {
    Check(WatchCaption(h),
        "observe original caption through page change");
    ReplaceStandardPage();
    Check(CaptionState(h)==(OriginalsHidden|OriginalsDisabled) && !bar.Height() &&
       (sharedHeader ? OriginalAction(oldStandard,true) : !oldStandard.LeftHeader()),
       "old page restored synchronously without expanding native title");
   } else StandardTitle();
   break;
  case 11:
   frame();
   if(frameStandard) {
    StopCaptionWatch(h);
    Check(!captionRestores && watchedCaption==CaptionHost(h),
       "same native container, no show or enable during navigation");
    if(standard.try_as<c::ITitleBar2>() || AllActions()) {
     Check(pageLights==StandardStrip(),"shared title reuses the same lights");
     if(suggest) Check(suggest.IsLoaded() && HasInput(suggest,h) && !retiredHeaderEditor.IsLoaded() &&
           retiredHeaderEditor!=suggest && OriginalAction(standard) && OriginalAction(oldStandard,true),
           "search handed off on page replacement");
     if(buttonHeader || AllActions()) Check(slotFrame && (AllActions()?HasSearch(oldStandard):!AlternateSlot(oldStandard)) && OriginalAction(oldStandard,true),
         "shared page restores original bindings and routes every command at first render");
    } else {
     Check(slotFrame && pageLights!=StandardStrip() && !pageLights.IsLoaded() &&
           (sharedHeader ? !AlternateSlot(oldStandard) && OriginalAction(oldStandard,true) : !oldStandard.LeftHeader()) && !StandardStrip().Children().GetAt(0).as<c::Button>().IsPressed(),
           "legacy page retires previous lights and routes every button at first render");
     auto retired=pageLights.Children().GetAt(0).as<c::Button>();
     auto peer=x::Automation::Peers::FrameworkElementAutomationPeer::CreatePeerForElement(retired);
     if(peer) peer.GetPattern(x::Automation::Peers::PatternInterface::Invoke).as<x::Automation::Provider::IInvokeProvider>().Invoke();
    }
    CheckRoute(h,Part(L"PART_BackButton"));
    if(sharedHeader) CheckRoute(h,action);
    pageEditor.Text(L"Kept");
   }
   root.RequestedTheme(x::ElementTheme::Light);
   bar.PreferredHeightOption(HeightOption::Tall); break;
  case 12:
   if(frameStandard && !standard.try_as<c::ITitleBar2>())
    Check(vetoed==1 && pageEditor.Text()==L"Kept","retired page cannot close or change editor");
   Check(ObserveTitle()==7,"framework theme and height refresh");
   WatchFirstRebuiltFrame();
   standard.IsPaneToggleButtonVisible(true);
   break;
  case 13:{
   frame();
   auto pane=Part(L"PART_PaneToggleButton");
   auto back=Part(L"PART_BackButton");
   Check(pane && back && c::Grid::GetColumn(pane)==3 && c::Grid::GetColumn(back)==2,
         "new pane button retains its own slot");
   if(buttonHeader || !standard.try_as<c::ITitleBar2>()){
    Check(slotFrame && HasInput(pane,h),"lazy pane, back, help and lamps routed on first frame");
    CheckRoute(h,back);
    CheckRoute(h,HelpButton());
   }
   RunButton(h,pane);
   break;
  }
  case 14:
   Check(paneClicks==1,"pane button action");
   if(sharedHeader) RunButton(h,action);
   OpenOwned(h);
   break;
  case 15:
   if(sharedHeader) Check(actionClicks==1,"original bound action");
   if(toggleHeader) Check(action.as<c::Primitives::ToggleButton>().IsChecked().Value(),
                         "direct toggle stays checked while the owned window is open");
   Check(childFirstFrame && ObserveTitle()==7,"owned first render and independent capabilities");
   Check(NativeTitleState(childHwnd,true),"owned system controls no longer actionable");
   Check(SendMessageW(childHwnd,styler::DetachMessage(),WPARAM(hostCheck?childHwnd:h),0)==styler::Acknowledged &&
         !childTitle.LeftHeader() && ObserveTitle()==7,"owned release leaves parent intact");
   Check(NativeTitleState(childHwnd,false) && NativeTitleState(h,true),"owned accessibility restored independently");
   childWindow.Close(); childWindow=nullptr; childTitle=nullptr;
   window.Activate();
   break;
  case 16:
   if(sharedHeader){
    if(centerAction) Check(HelpButton().Focus(x::FocusState::Keyboard),"keyboard reaches the centered action");
    WatchFirstRebuiltFrame(); SetActions();
    break;
   }
   step=19;
   break;
  case 17:
   frame();
   if(buttonHeader)
    Check(!retiredAction.IsLoaded() && OriginalAction(standard) && slotFrame,
          "direct header binding retains only the new button and its first input route");
   else Check(retiredActions.Children().Size()==OriginalCount() &&
              EditorParents(true) &&
              retiredToolbar.Children().Size()==(editHeader ? 2u : 1u) &&
              retiredToolbar.Children().GetAt(0)==retiredAction &&
              (!editHeader || (retiredToolbar.Children().GetAt(1)==retiredHeaderEditor && slotFrame)),
              "old bound row restored with its original controls in order");
   CheckRoute(h,lights.Children().GetAt(0).as<c::Button>());
   CheckRoute(h,action);
   WatchFirstRebuiltFrame();
   action.Content(winrt::box_value(L"Expanded tools and commands"));
   break;
  case 18:
   frame();
   CheckRoute(h,action);
   CheckRoute(h,Part(L"PART_BackButton"));
   CheckRoute(h,Part(L"PART_PaneToggleButton"));
   if(centerAction) {
    Check(CenterBound() && slotFrame && HelpButton().FocusState()==x::FocusState::Keyboard,
          "centered action keeps binding, input and keyboard focus after left action grows");
    CheckRoute(h,HelpButton());
   }
   if(buttonHeader) {
    Check(slotFrame && OriginalAction(standard),"expanded direct header keeps all first-frame routes");
    RunButton(h,action);
   }
   if(suggest) Check(slotFrame && suggest.IsLoaded() && HasInput(suggest,h) && !retiredHeaderEditor.IsLoaded() &&
         retiredHeaderEditor!=suggest && OriginalAction(standard) && suggest.Text()==L"More input",
         "new search control routed after original toolbar replacement");
   evidence<<"PASS expanded bound row updates input"<<std::endl;
   break;
  case 19:
   if(buttonHeader) Check(actionClicks==2,"replacement direct button invokes the host once");
   if(linkAction) Check(action.Focus(x::FocusState::Keyboard),"replacement link takes keyboard focus");
   if(toggleHeader) Check(action.Focus(x::FocusState::Keyboard) &&
       action.as<c::Primitives::ToggleButton>().IsChecked().Value(),"replacement toggle checked and focused");
   Check(SendMessageW(h,styler::DetachMessage(),WPARAM(h),0)==styler::Acknowledged,"detach");
   break;
  case 20:{
   const bool released=sharedHeader ? OriginalAction(standard) &&
       (buttonHeader || actions.Children().Size()==OriginalCount()) : !standard.LeftHeader();
   DescribeCaption(h,"detached");
   if(linkAction) Check(OriginalAction(standard) && action.FocusState()==x::FocusState::Keyboard &&
       actionClicks==2,"replacement link keeps focus and binding on detach");
   if(toggleHeader) Check(OriginalAction(standard) && action.FocusState()==x::FocusState::Keyboard &&
       action.as<c::Primitives::ToggleButton>().IsChecked().Value() && actionClicks==2,
       "direct toggle keeps its binding, checked state and focus on detach");
   Check(CaptionHost(h) && CaptionState(h)==0,"original caption host restored");
   Check(NativeTitleState(h,false),"original accessible caption restored");
   Check((DWORD(GetWindowLongW(h,GWL_STYLE))&~WS_VISIBLE)==(savedStyle&~WS_VISIBLE) &&
         DWORD(GetWindowLongW(h,GWL_EXSTYLE))==savedEx,"original window styles restored");
   if(frameStandard) Check(pageEditor.Text()==L"Kept" && pageEditor.IsEnabled() && titleFrame.Content().as<c::Page>().Content()==root,
      "frame page and input preserved after detach");
   if(sharedHeader && (buttonHeader || !standard.try_as<c::ITitleBar2>()))
    Check((AllActions()?HasSearch(standard):!AlternateSlot(standard)) && CenterBound() &&
          (!centerAction || c::Grid::GetColumn(Part(L"PART_RightHeaderPresenter"))==9) &&
          c::Grid::GetColumn(Part(L"PART_ContentPresenterGrid"))==8 &&
          c::Grid::GetColumn(Part(L"PART_LeftHeaderPresenter"))==3 &&
          Part(L"PART_TitleText").Visibility()==x::Visibility::Visible,"content slot, bound row and title restored");
   if(AllActions()){
    auto header=Part(L"PART_LeftHeaderPresenter").as<c::ContentPresenter>();
    Check(!header.ContentTemplate() && header.Content()==standard.LeftHeader() && action.IsLoaded() &&
       x::Media::VisualTreeHelper::GetParent(standard.LeftHeader())==header,"stock presenter and original button restored");
    CheckRoute(h,standard.Content().as<c::Button>());
   }
   Check(released && bar.PreferredHeightOption()==HeightOption::Tall &&
         bar.Height()>0 && bar.RightInset()>0 && c::Grid::GetColumn(Part(L"PART_BackButton"))==1,
         "latest native height and original slots restored");
   if(buttonHeader || !standard.try_as<c::ITitleBar2>()){
    CheckRoute(h,Part(L"PART_BackButton"));
    CheckRoute(h,Part(L"PART_PaneToggleButton"));
    CheckRoute(h,HelpButton());
   }
   if(sharedHeader) {
    CheckRoute(h,action);
    CheckRoute(h,Part(L"PART_BackButton"));
   }
   RECT client{}; GetClientRect(h,&client);
   POINT pt{client.right-bar.RightInset()/6,bar.Height()/2}; ClientToScreen(h,&pt);
   auto hit=SendMessageW(h,WM_NCHITTEST,0,MAKELPARAM(pt.x,pt.y));
   evidence<<"restored hit="<<hit<<" foreground="<<(GetForegroundWindow()==h)
           <<" veto count="<<vetoed<<std::endl;
   if(hostCheck) {
    Check(hit==HTCLOSE,"native close hit restored");
    PostMessageW(h,WM_SYSCOMMAND,SC_CLOSE,0);
   } else ClickPoint(h,pt);
   break;
  }
  case 21:
   evidence<<"after restored click veto count="<<vetoed<<std::endl;
   Check(vetoed==2,"native close works after release");
   if(centerAction) {
    Check(CenterBound() && OriginalAction(standard) && !standard.RightHeader(),
          "both application bindings and empty right header restored");
   }
   if(sharedHeader) headerSource.Tag(c::Button());
   else standard.LeftHeader(c::Button());
   Check(SendMessageW(h,WM_APP+40,hostCheck?17:9,0)==ERROR_NOT_SUPPORTED && standard.LeftHeader(),
         "occupied header left intact");
   evidence<<"PASS standard lifecycle"<<std::endl;
   more=false; break;
  }
 } catch(winrt::hresult_error const& e){
  evidence<<"stopped="<<std::hex<<e.code().value<<" "<<winrt::to_string(e.message())<<std::endl;
  // A declined row can still have focus inside its original text editor.
  if(splitMode && splitMenu) splitMenu.Hide();
  if((calendarMode || dateMode || timeMode || numberMode || sliderMode || switchMode || splitMode || commandMode || navigationRow) && action) action.Focus(x::FocusState::Keyboard);
  if(comboMode && modeAction && action) {
   auto picker=modeAction.as<c::ComboBox>();
   if(picker.IsDropDownOpen()) picker.IsDropDownOpen(false);
   action.Focus(x::FocusState::Keyboard);
  }
  if(suggest && action) {
   suggest.IsSuggestionListOpen(false);
   openList=nullptr;
   action.Focus(x::FocusState::Keyboard);
  }
  more=false;
 }
 if(more) SetTimer(h,0x5b41,(step==15 || step==21 || (commandMode && (step==36 || step==37))) ? 520 : 260,nullptr);
 else {
  if(iconFrames.value) {
   x::Media::CompositionTarget::Rendering(iconFrames);
   iconFrames={};
   if(!deliveredIcons || invalidIcons || wrongIcon) evidence<<"FAIL icon lifecycle"<<std::endl;
  }
  exitTest=true;
  if(watchingRender) {
   CancelRebuiltFrame();
   evidence<<"cancelled unconsumed first frame before exit"<<std::endl;
  }
  if(childWindow) childWindow.Close();
  if(!closingWithLamp) PostMessageW(h,WM_CLOSE,0,0);
 }
}
