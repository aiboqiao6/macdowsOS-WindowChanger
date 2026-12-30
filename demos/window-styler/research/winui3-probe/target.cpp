#include <windows.h>
#include <appmodel.h>
#include <unknwn.h>
#include <commctrl.h>
#include <oleacc.h>
#include <dwmapi.h>
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "oleacc.lib")
#undef GetCurrentTime
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Controls.Primitives.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Microsoft.UI.Xaml.Media.Imaging.h>
#include <winrt/Microsoft.UI.Xaml.Shapes.h>
#include <winrt/Microsoft.UI.Xaml.Data.h>
#include <winrt/Microsoft.UI.Xaml.Markup.h>
#include <winrt/Microsoft.UI.Xaml.XamlTypeInfo.h>
#include <winrt/Windows.UI.Xaml.Interop.h>
#include <winrt/Microsoft.UI.Windowing.h>
#include <winrt/Microsoft.UI.Dispatching.h>
#include <fstream>
#include <cmath>
#include <string_view>
#include "../../adapter-api.h"
#include "title-roots.h"
#include <winrt/Microsoft.UI.Content.h>
#include <winrt/Microsoft.UI.Input.h>
#include <winrt/Microsoft.UI.Xaml.Automation.Peers.h>
#include <winrt/Microsoft.UI.Xaml.Automation.Provider.h>
#include "../../winui3-mixed-title.h"
#include "../../winui3-editor-close.h"
#include "../../winui3-initial-path.h"
#include "../../winui3-presenter-drag.h"
namespace x=winrt::Microsoft::UI::Xaml;
namespace c=x::Controls;
bool LightColor(c::Button const& key, unsigned rgb) {
 auto dot=styler::winui_light::XamlLight::Dot(key);
 auto color=dot.Fill().as<x::Media::SolidColorBrush>().Color();
 if(unsigned((color.R<<16)|(color.G<<8)|color.B)!=rgb)
  std::fprintf(stderr,"light enabled=%d expected=%06x actual=%02x%02x%02x\n",key.IsEnabled(),rgb,color.R,color.G,color.B);
 return key.Width()==20 && dot.Width()==12 && dot.Height()==12 && color.A==255 &&
        unsigned((color.R<<16)|(color.G<<8)|color.B)==rgb;
}
struct ToolbarSelector : c::DataTemplateSelectorT<ToolbarSelector> {
 explicit ToolbarSelector(x::DataTemplate const& row) : itemTemplate(row) {}
 x::DataTemplate SelectTemplateCore(winrt::Windows::Foundation::IInspectable const&,
                                   x::DependencyObject const&) {return itemTemplate;}
 x::DataTemplate SelectTemplateCore(winrt::Windows::Foundation::IInspectable const&) {return itemTemplate;}
 x::DataTemplate itemTemplate;
};
struct __declspec(uuid("eecdbf0e-bae9-4cb6-a68e-9598e1cb57bb")) IWindowNative: IUnknown {virtual HRESULT __stdcall get_WindowHandle(HWND*)=0;};
struct App:x::ApplicationT<App,x::Markup::IXamlMetadataProvider>{
 x::XamlTypeInfo::XamlControlsXamlMetaDataProvider metadata{nullptr};
 auto& Metadata() {
  if(!metadata) metadata=x::XamlTypeInfo::XamlControlsXamlMetaDataProvider();
  return metadata;
 }
 auto GetXamlType(winrt::Windows::UI::Xaml::Interop::TypeName const& t) {return Metadata().GetXamlType(t);}
 auto GetXamlType(winrt::hstring const& t) {return Metadata().GetXamlType(t);}
 auto GetXmlnsDefinitions() {return Metadata().GetXmlnsDefinitions();}
 x::Window window{nullptr};
 c::Grid root{nullptr},title{nullptr};
 c::TitleBar standard{nullptr};
 x::FrameworkElement Part(winrt::hstring const& name) {
  if(!standard || !x::Media::VisualTreeHelper::GetChildrenCount(standard)) return nullptr;
  auto grid=x::Media::VisualTreeHelper::GetChild(standard,0).try_as<c::Grid>();
  if(grid) for(auto child:grid.Children()){
   auto element=child.try_as<x::FrameworkElement>();
   if(element && element.Name()==name) return element;
  }
  return nullptr;
 }
 bool hostCheck=wcsstr(GetCommandLineW(),L"--host-standard")!=nullptr;
 bool centerAction=wcsstr(GetCommandLineW(),L"--center-action")!=nullptr;
 bool linkAction=wcsstr(GetCommandLineW(),L"--link-action")!=nullptr;
 bool toggleHeader=wcsstr(GetCommandLineW(),L"--toggle-header")!=nullptr;
 bool buttonHeader=wcsstr(GetCommandLineW(),L"--button-header")!=nullptr;
 bool occupiedContent=wcsstr(GetCommandLineW(),L"--occupied-content")!=nullptr;
 bool sharedHeader=wcsstr(GetCommandLineW(),L"--shared-header")!=nullptr;
 bool frameStandard=wcsstr(GetCommandLineW(),L"--frame-standard")!=nullptr;
 c::Frame titleFrame{nullptr};
 c::TitleBar oldStandard{nullptr};
 c::StackPanel pageLights{nullptr};
 unsigned customRestores{};
 c::TextBox pageEditor{nullptr}, headerEditor{nullptr};
 x::FrameworkElement retiredHeaderEditor{nullptr};
 bool suggestEditor=wcsstr(GetCommandLineW(),L"--suggest-editor")!=nullptr;
 c::AutoSuggestBox suggest{nullptr};
 bool searchSlot=wcsstr(GetCommandLineW(),L"--search-slot")!=nullptr;
 bool wrappedSearch=wcsstr(GetCommandLineW(),L"--wrapped-search")!=nullptr;
 x::FrameworkElement searchControl{nullptr};
 c::Grid searchGrid{nullptr};
 x::Data::BindingExpression centerBinding{nullptr};
 unsigned queryCalls{};
 winrt::hstring lastQuery;
 void CreateSearch(bool wrap) {
  suggest=c::AutoSuggestBox();
  suggest.Width(180);
  suggest.QueryIcon(c::SymbolIcon(c::Symbol::Find));
  suggest.Text(L"More input");
  suggest.QuerySubmitted([this](auto const&,auto const& args) {
   ++queryCalls;
   lastQuery=args.QueryText();
  });
  searchControl=suggest;
  if(wrap) {
   c::UserControl wrapper;
   searchGrid=c::Grid();
   c::ColumnDefinition leading;
   leading.Width({1,x::GridUnitType::Auto});
   searchGrid.ColumnDefinitions().Append(leading);
   searchGrid.ColumnDefinitions().Append(c::ColumnDefinition());
   c::Grid::SetColumnSpan(suggest,2);
   searchGrid.Children().Append(suggest);
   c::Border decoration;
   decoration.IsHitTestVisible(false);
   decoration.VerticalAlignment(x::VerticalAlignment::Bottom);
   c::Grid::SetColumnSpan(decoration,2);
   searchGrid.Children().Append(decoration);
   c::FontIcon mark;
   mark.Glyph(L"·");
   mark.IsHitTestVisible(false);
   searchGrid.Children().Append(mark);
   wrapper.Content(searchGrid);
   searchControl=wrapper;
  }
 }
 x::FrameworkElement EditorRoot() const {
  if(suggest) return suggest;
  return headerEditor;
 }
 bool removedEditor{};
 bool editHeader=wcsstr(GetCommandLineW(),L"--header-editor")!=nullptr;
 c::Border headerSource{nullptr};
 c::Panel actions{nullptr}, retiredActions{nullptr};
 bool presenterHeader=wcsstr(GetCommandLineW(),L"--presenter-header")!=nullptr;
 bool gridShell=wcsstr(GetCommandLineW(),L"--grid-shell")!=nullptr;
 bool borderHeader=wcsstr(GetCommandLineW(),L"--border-header")!=nullptr;
 bool directGrid=wcsstr(GetCommandLineW(),L"--direct-grid")!=nullptr;
 bool nestedEditor=wcsstr(GetCommandLineW(),L"--nested-editor")!=nullptr;
 bool deepEditor=wcsstr(GetCommandLineW(),L"--deep-editor")!=nullptr;
 c::StackPanel toolbar{nullptr}, retiredToolbar{nullptr};
 c::Panel subgroup{nullptr}, retiredSubgroup{nullptr};
 bool framedTools=wcsstr(GetCommandLineW(),L"--framed-tools")!=nullptr;
 bool stackedTools=wcsstr(GetCommandLineW(),L"--stacked-tools")!=nullptr;
 bool statusLayers=wcsstr(GetCommandLineW(),L"--status-layers")!=nullptr;
 c::Image statusImage{nullptr};
 c::ProgressRing statusRing{nullptr};
 bool statusGrid=wcsstr(GetCommandLineW(),L"--status-grid")!=nullptr;
 bool actionGrid=wcsstr(GetCommandLineW(),L"--action-grid")!=nullptr;
 bool switchMode=wcsstr(GetCommandLineW(),L"--switch-mode")!=nullptr;
 bool toggleMode=switchMode || wcsstr(GetCommandLineW(),L"--toggle-mode")!=nullptr;
 bool calendarMode=wcsstr(GetCommandLineW(),L"--calendar-mode")!=nullptr;
 bool dateMode=wcsstr(GetCommandLineW(),L"--date-mode")!=nullptr;
 bool timeMode=wcsstr(GetCommandLineW(),L"--time-mode")!=nullptr;
 winrt::Windows::Foundation::DateTime chosenDay=winrt::clock::now()+std::chrono::hours(48);
 bool numberMode=wcsstr(GetCommandLineW(),L"--number-mode")!=nullptr;
 bool sliderMode=wcsstr(GetCommandLineW(),L"--slider-mode")!=nullptr;
 bool menuRow=wcsstr(GetCommandLineW(),L"--menu-row")!=nullptr;
 bool pathRow=wcsstr(GetCommandLineW(),L"--path-row")!=nullptr;
 bool tabsRow=wcsstr(GetCommandLineW(),L"--tabs-row")!=nullptr;
 bool navigationRow=menuRow || pathRow || tabsRow;
 bool commandMode=wcsstr(GetCommandLineW(),L"--command-mode")!=nullptr;
 c::AppBarButton primaryTool{nullptr}, extraTool{nullptr};
 bool splitMode=wcsstr(GetCommandLineW(),L"--split-mode")!=nullptr;
 bool splitToggle=wcsstr(GetCommandLineW(),L"--split-toggle")!=nullptr;
 c::Flyout splitMenu{nullptr};
 c::Button splitItem{nullptr};
 unsigned splitChoices{};
 bool comboMode=wcsstr(GetCommandLineW(),L"--combo-mode")!=nullptr;
 bool editableMode=wcsstr(GetCommandLineW(),L"--editable-mode")!=nullptr;
 c::TextBox pickerEditor{nullptr};
 int draftChoice{-1};
 unsigned draftChanges{};
 x::FrameworkElement modeAction{nullptr}, retiredModeAction{nullptr};
 unsigned modeOpens{}, modeCloses{}, modeUnloads{};
 unsigned modeClicks{};
 static winrt::Windows::Foundation::Uri CaptionUri() {
   wchar_t path[4096]{};
   auto length=GetFullPathNameW(L"caption.png",ARRAYSIZE(path),path,nullptr);
   if(!length || length>=ARRAYSIZE(path)) winrt::throw_hresult(E_INVALIDARG);
   for(auto& ch:path) if(ch==L'\\') ch=L'/';
   return winrt::Windows::Foundation::Uri(std::wstring(L"file:///")+path);
 }
 bool EditorParents(bool retired=false) {
  if(!nestedEditor) return true;
  auto const& outer=retired ? retiredActions : actions;
  auto const& middle=retired ? retiredSubgroup : subgroup;
  auto const& inner=retired ? retiredToolbar : toolbar;
  auto const& mode=retired ? retiredModeAction : modeAction;
  if(!outer || !inner) return false;
  uint32_t at{};
  if(!deepEditor) return outer.Children().IndexOf(inner,at);
  x::FrameworkElement toolCell=inner, modeCell=mode;
  if(framedTools) {
   if(!middle || middle.Children().Size()<2) return false;
   auto frame=middle.Children().GetAt(1).try_as<c::Border>();
   if(!frame || frame.Child()!=inner) return false;
   toolCell=frame;
   auto option=middle.Children().GetAt(0).try_as<c::Border>();
   if(!option || option.Child()!=mode) return false;
   modeCell=option;
  }
  if(stackedTools) {
   if(!middle || middle.Children().Size()<2) return false;
   auto options=middle.Children().GetAt(0).try_as<c::StackPanel>();
   if(!options || options.Children().Size()!=1 || options.Children().GetAt(0)!=mode) return false;
   modeCell=options;
   auto stack=middle.Children().GetAt(1).try_as<c::StackPanel>();
   if(!stack || stack.Children().Size()!=2 || stack.Children().GetAt(0)!=inner ||
      !stack.Children().GetAt(1).try_as<c::ProgressBar>()) return false;
   toolCell=stack;
  }
  if(actionGrid) {
   auto grid=middle.try_as<c::Grid>();
   if(!grid || grid.ColumnDefinitions().Size()!=(statusGrid ? 5u : statusLayers ? 4u : 2u) || c::Grid::GetColumn(modeCell)!=0 ||
      c::Grid::GetColumn(toolCell)!=1) return false;
   if(statusLayers) {
    if(middle.Children().Size()!=5 || c::Grid::GetColumn(middle.Children().GetAt(2).as<c::ProgressRing>())!=2 ||
       c::Grid::GetColumn(middle.Children().GetAt(3).as<c::Image>())!=2 ||
       c::Grid::GetColumn(middle.Children().GetAt(4).as<c::TextBlock>())!=3) return false;
   } else if(statusGrid) {
    if(middle.Children().Size()!=4 || grid.ColumnDefinitions().GetAt(2).Width().GridUnitType!=x::GridUnitType::Pixel ||
       c::Grid::GetColumn(middle.Children().GetAt(2).as<x::FrameworkElement>())!=3 || c::Grid::GetColumn(middle.Children().GetAt(3).as<x::FrameworkElement>())!=4) return false;
   } else for(auto column:grid.ColumnDefinitions()) if(column.Width().GridUnitType!=x::GridUnitType::Auto) return false;
  }
  return middle && mode && outer.Children().IndexOf(middle,at) && middle.Children().Size()==(statusGrid ? 4u : statusLayers ? 5u : 2u) &&
         middle.Children().GetAt(0)==modeCell && middle.Children().GetAt(1)==toolCell;
 }
 unsigned OriginalCount() const { return directGrid ? 2u : editHeader && !searchSlot && !removedEditor && !nestedEditor ? 2u : 1u; }
 c::Primitives::ButtonBase action{nullptr}, retiredAction{nullptr};
 c::Border centerSource{nullptr};
 c::Button HelpButton() {
  return (centerAction ? standard.Content() : standard.RightHeader()).as<c::Button>();
 }
 bool CenterBound() {
  return !centerAction || (standard.GetBindingExpression(c::TitleBar::ContentProperty()) &&
         standard.Content()==centerSource.Tag() && HelpButton().Name()==L"HelpAction");
 }
 x::UIElement AlternateSlot(c::TitleBar const& bar) {
  return centerAction ? bar.RightHeader() : bar.Content();
 }
 unsigned actionClicks{},searchClicks{};
 bool AllActions() const { return occupiedContent && (buttonHeader || !standard.try_as<c::ITitleBar2>()); }
 bool HasSearch(c::TitleBar const& bar) {
  auto search=AlternateSlot(bar).try_as<x::FrameworkElement>();
  if(searchSlot && (!centerBinding || bar.GetBindingExpression(c::TitleBar::ContentProperty())!=centerBinding ||
     !search || search!=centerSource.Tag() || (!removedEditor && search!=searchControl))) return false;
  if(!searchSlot && !search.try_as<c::Button>()) return false;
  auto other=(centerAction ? bar.Content() : bar.RightHeader()).try_as<c::Button>();
  return search && search.Name()==L"Search" && other && other.Name()==L"HelpAction";
 }
 bool OriginalAction(c::TitleBar const& bar, bool retired=false) {
  auto const& key=retired ? retiredAction : action;
  auto const& group=retired ? retiredActions : actions;
  if(!bar || !key || !bar.GetBindingExpression(c::TitleBar::LeftHeaderProperty())) return false;
  if(buttonHeader) return bar.LeftHeader()==key;
  if(!group) return false;
  auto content=bar.LeftHeader();
  if(borderHeader) {
   auto frame=content.try_as<c::Border>();
   if(!frame || !frame.Child() || x::Media::VisualTreeHelper::GetParent(frame.Child())!=frame ||
      frame.Tag()!=group || frame.Padding()!=x::Thickness{}) return false;
   content=frame.Child();
  }
  if(presenterHeader) {
   auto frame=content.try_as<c::ContentPresenter>();
   if(!frame || frame.Content()!=group || x::Media::VisualTreeHelper::GetParent(group)!=frame ||
      frame.Tag()!=group) return false;
  } else if(gridShell) {
   auto frame=content.try_as<c::Grid>();
   if(!frame || frame.Children().Size()!=1 || frame.Children().GetAt(0)!=group ||
      x::Media::VisualTreeHelper::GetParent(group)!=frame || frame.Tag()!=group ||
      frame.ColumnDefinitions().Size()) return false;
  } else if(content!=group) return false;
  auto children=group.Children();
  uint32_t at{};
  auto const& inner=retired ? retiredToolbar : toolbar;
  auto editor=retired ? retiredHeaderEditor : EditorRoot();
  if(nestedEditor) {
   c::Panel outerChild=deepEditor ? (retired ? retiredSubgroup : subgroup) : inner.as<c::Panel>();
   if(!EditorParents(retired) || !children.IndexOf(outerChild,at) || inner.Children().Size()!=(removedEditor ? 1u : 2u) ||
      inner.Children().GetAt(0)!=key || (!removedEditor && inner.Children().GetAt(1)!=editor)) return false;
  } else if(!children.IndexOf(key,at)) return false;
  if(directGrid) {
   auto grid=group.as<c::Grid>();
   auto columns=grid.ColumnDefinitions();
   bool mounted=children.Size()==3;
   if(at || children.Size()!=(mounted ? 3u : 2u) || columns.Size()!=(mounted ? 4u : 3u)) return false;
   bool rtl=group.FlowDirection()==x::FlowDirection::RightToLeft;
   int offset=mounted && !rtl;
   auto status=children.GetAt(1).try_as<c::TextBlock>();
   if(!status || status.Text()!=L"Ready" || c::Grid::GetColumn(inner)!=offset ||
      c::Grid::GetColumn(status)!=offset+2 || columns.GetAt(offset+1).Width()!=x::GridLength{6,x::GridUnitType::Pixel}) return false;
   if(!mounted) return inner.ReadLocalValue(c::Grid::ColumnProperty())==x::DependencyProperty::UnsetValue();
   auto lights=children.GetAt(2).try_as<c::StackPanel>();
   return !retired && lights && lights.Children().Size()==3 && c::Grid::GetColumn(lights)==(rtl ? 3 : 0);
  }
  const auto expected=OriginalCount();
  if(children.Size()==expected+1) {
   const bool rtl=group.FlowDirection()==x::FlowDirection::RightToLeft;
   auto strip=children.GetAt(rtl ? expected : 0).try_as<c::StackPanel>();
   if(retired || at!=(rtl ? 0u : 1u) || !strip || strip.Children().Size()!=3) return false;
  } else if(children.Size()!=expected || at) return false;
  return expected==1 || children.GetAt(at+1)==editor;
 }
 void SetActions() {
  retiredActions=actions;
  retiredToolbar=toolbar;
  retiredSubgroup=subgroup;
  retiredModeAction=modeAction;
  retiredAction=action;
  retiredHeaderEditor=EditorRoot();
  if(toggleHeader) {
   c::Primitives::ToggleButton headerToggle;
   headerToggle.Checked([this](auto const&,auto const&){++actionClicks;});
   action=headerToggle;
  } else {
   if(linkAction) action=c::HyperlinkButton();
   else action=c::Button();
   action.Click([this](auto const&,auto const&){++actionClicks;});
  }
  action.Content(winrt::box_value(L"Tools"));
  if(buttonHeader) headerSource.Tag(action);
  else {
   if(directGrid) {
    c::Grid grid;
    for(int i=0;i<3;++i) {
     c::ColumnDefinition col;
     col.Width(i==1 ? x::GridLength{6,x::GridUnitType::Pixel} : x::GridLength{1,x::GridUnitType::Auto});
     grid.ColumnDefinitions().Append(col);
    }
    actions=grid;
   } else {
    toolbar=c::StackPanel();
    toolbar.Orientation(c::Orientation::Horizontal);
    actions=toolbar;
   }
   if(nestedEditor) {
    toolbar=c::StackPanel();
    toolbar.Orientation(c::Orientation::Horizontal);
    if(deepEditor) {
     if(actionGrid) {
      c::Grid grid;
      for(int i=0;i<(statusGrid ? 5 : statusLayers ? 4 : 2);++i) {
       c::ColumnDefinition column;
       if(statusGrid && i==2) column.Width({6,x::GridUnitType::Pixel});
       else column.Width({1,x::GridUnitType::Auto});
       grid.ColumnDefinitions().Append(column);
      }
      if(!framedTools && !stackedTools) c::Grid::SetColumn(toolbar,1);
      subgroup=grid;
     } else {
      c::StackPanel stack;
      stack.Orientation(c::Orientation::Horizontal);
      subgroup=stack;
     }
     if(switchMode) {
      c::ToggleSwitch control;
      control.Toggled([this](auto const&,auto const&){++modeClicks;});
      control.Unloaded([this](auto const&,auto const&){++modeUnloads;});
      modeAction=control;
     } else if(navigationRow) {
      if(menuRow) {
       c::MenuBar bar;
       c::MenuBarItem file;
       file.Title(L"File");
       c::MenuFlyoutItem run;
       run.Text(L"Save");
       run.Click([this](auto const&,auto const&){++modeClicks;});
       file.Items().Append(run);
       bar.Items().Append(file);
       modeAction=bar;
      } else if(pathRow) {
       c::BreadcrumbBar path;
       auto parts=winrt::single_threaded_observable_vector<winrt::Windows::Foundation::IInspectable>();
       parts.Append(winrt::box_value(L"Home"));
       parts.Append(winrt::box_value(L"Edit"));
       path.ItemsSource(parts);
       path.ItemClicked([this](auto const&,auto const& e){if(e.Index()==0) ++modeClicks;});
       modeAction=path;
      } else {
       c::TabView documents;
       documents.IsAddTabButtonVisible(false);
       documents.TabWidthMode(c::TabViewWidthMode::SizeToContent);
       documents.Width(180);
       for(auto text : {L"One",L"Two"}) {
        c::TabViewItem tab;
        tab.Header(winrt::box_value(winrt::hstring(text)));
        tab.IsClosable(false);
        documents.TabItems().Append(tab);
       }
       documents.SelectedIndex(0);
       documents.SelectionChanged([this](winrt::Windows::Foundation::IInspectable const& sender,auto const&){
        if(sender.as<c::TabView>().SelectedIndex()==1) ++modeClicks;
       });
       modeAction=documents;
      }
      modeAction.Unloaded([this](auto const&,auto const&){++modeUnloads;});
     } else if(commandMode) {
      c::CommandBar bar;
      bar.ClosedDisplayMode(c::AppBarClosedDisplayMode::Compact);
      bar.DefaultLabelPosition(c::CommandBarDefaultLabelPosition::Collapsed);
      primaryTool=c::AppBarButton();
      primaryTool.Icon(c::SymbolIcon(c::Symbol::Edit));
      primaryTool.Label(L"Edit");
      primaryTool.Click([this](auto const&,auto const&){++modeClicks;});
      extraTool=c::AppBarButton();
      extraTool.Label(L"Alternate");
      extraTool.Click([this](auto const&,auto const&){++splitChoices;});
      bar.PrimaryCommands().Append(primaryTool);
      bar.SecondaryCommands().Append(extraTool);
      bar.Opened([this](auto const&,auto const&){++modeOpens;});
      bar.Closed([this](auto const&,auto const&){++modeCloses;});
      bar.Unloaded([this](auto const&,auto const&){++modeUnloads;});
      modeAction=bar;
     } else if(splitMode) {
      c::SplitButton command=splitToggle ? c::ToggleSplitButton().as<c::SplitButton>() : c::SplitButton();
      command.Content(winrt::box_value(L"Mode"));
      command.Click([this](auto const&,auto const&){++modeClicks;});
      command.Unloaded([this](auto const&,auto const&){++modeUnloads;});
      splitMenu=c::Flyout();
      splitItem=c::Button();
      splitItem.Content(winrt::box_value(L"Alternate"));
      splitItem.Click([this](auto const&,auto const&){++splitChoices; splitMenu.Hide();});
      splitMenu.Content(splitItem);
      splitMenu.Opened([this](auto const&,auto const&){++modeOpens;});
      splitMenu.Closed([this](auto const&,auto const&){++modeCloses;});
      command.Flyout(splitMenu);
      modeAction=command;
     } else if(calendarMode || dateMode || timeMode) {
      auto changed=[this](auto const&,auto const&){++modeClicks;};
      if(calendarMode) {
       c::CalendarDatePicker picker;
       picker.DateChanged(changed);
       picker.Opened([this](auto const&,auto const&){++modeOpens;});
       picker.Closed([this](auto const&,auto const&){++modeCloses;});
       modeAction=picker;
      } else if(dateMode) {
       c::DatePicker picker;
       picker.YearVisible(false);
       picker.DateChanged(changed);
       modeAction=picker;
      } else {
       c::TimePicker picker;
       picker.Time(std::chrono::hours(8));
       picker.TimeChanged(changed);
       modeAction=picker;
      }
      modeAction.Unloaded([this](auto const&,auto const&){++modeUnloads;});
     } else if(numberMode || sliderMode) {
      auto setup=[this](auto input) {
       input.Minimum(0);
       input.Maximum(100);
       input.Value(25);
       input.Width(100);
       input.ValueChanged([this](auto const&,auto const&){++modeClicks;});
       input.Unloaded([this](auto const&,auto const&){++modeUnloads;});
       modeAction=input;
      };
      if(numberMode) setup(c::NumberBox());
      else setup(c::Slider());
     } else if(comboMode) {
      c::ComboBox picker;
      if(editableMode) picker.IsEditable(true);
      picker.Items().Append(winrt::box_value(L"View"));
      picker.Items().Append(winrt::box_value(L"Edit"));
      picker.SelectedIndex(0);
      picker.SelectionChanged([this](auto const&,auto const&){++modeClicks;});
      picker.DropDownOpened([this](auto const&,auto const&){++modeOpens;});
      picker.DropDownClosed([this](auto const&,auto const&){++modeCloses;});
      picker.Unloaded([this](auto const&,auto const&){++modeUnloads;});
      modeAction=picker;
     } else {
      c::Primitives::ButtonBase command{nullptr};
      if(toggleMode) command=c::Primitives::ToggleButton();
      else command=c::Button();
      command.Content(winrt::box_value(L"Mode"));
      command.Click([this](auto const&,auto const&){++modeClicks;});
      modeAction=command;
     }
     if(stackedTools) {
      c::StackPanel options;
      options.Children().Append(modeAction);
      subgroup.Children().Append(options);
     } else if(framedTools) {
      c::Border option;
      option.Padding({2,0,2,0});
      option.Child(modeAction);
      subgroup.Children().Append(option);
     } else subgroup.Children().Append(modeAction);
     if(framedTools) {
      c::Border frame;
      frame.Child(toolbar);
      frame.Padding({2,0,2,0});
      c::Grid::SetColumn(frame,1);
      subgroup.Children().Append(frame);
     } else if(stackedTools) {
      c::StackPanel stack;
      c::ProgressBar progress;
      progress.Width(48);
      progress.Value(20);
      stack.Children().Append(toolbar);
      stack.Children().Append(progress);
      c::Grid::SetColumn(stack,1);
      subgroup.Children().Append(stack);
     } else subgroup.Children().Append(toolbar);
     if(statusLayers) {
      statusRing=c::ProgressRing();
      statusImage=c::Image();
      statusImage.Source(x::Media::Imaging::BitmapImage(CaptionUri()));
      statusRing.IsActive(false);
      statusRing.Visibility(x::Visibility::Collapsed);
      for(x::FrameworkElement art : {statusRing.as<x::FrameworkElement>(),statusImage.as<x::FrameworkElement>()}) {
       art.Width(16); art.Height(16);
       c::Grid::SetColumn(art,2);
       subgroup.Children().Append(art);
      }
      c::TextBlock label;
      label.Text(L"Ready");
      c::Grid::SetColumn(label,3);
      subgroup.Children().Append(label);
     } else if(statusGrid) {
      c::TextBlock label;
      label.Text(L"Sync");
      c::ProgressBar progress;
      progress.Width(48);
      progress.Value(20);
      c::Grid::SetColumn(label,3);
      c::Grid::SetColumn(progress,4);
      subgroup.Children().Append(label);
      subgroup.Children().Append(progress);
     }
     actions.Children().Append(subgroup);
    } else actions.Children().Append(toolbar);
   }
   toolbar.Children().Append(action);
   if(suggestEditor) {
    CreateSearch(searchSlot && wrappedSearch);
    if(searchSlot) {
     searchControl.Name(L"Search");
     BindCenter(searchControl);
     centerBinding=standard.GetBindingExpression(c::TitleBar::ContentProperty());
    } else toolbar.Children().Append(suggest);
   } else if(editHeader) {
    headerEditor=c::TextBox();
    headerEditor.Text(L"More input");
    toolbar.Children().Append(headerEditor);
   }
   if(directGrid) {
    c::TextBlock status;
    status.Text(L"Ready");
    c::Grid::SetColumn(status,2);
    actions.Children().Append(status);
   }
   if(presenterHeader) {
    c::ContentPresenter headerFrame;
    headerFrame.HorizontalContentAlignment(x::HorizontalAlignment::Stretch);
    headerFrame.Content(actions);
    headerFrame.Tag(actions);
    headerSource.Tag(headerFrame);
   } else if(gridShell) {
    c::Grid headerFrame;
    headerFrame.Children().Append(actions);
    headerFrame.Tag(actions);
    headerSource.Tag(headerFrame);
   } else headerSource.Tag(actions);
   if(borderHeader) {
    c::Border headerFrame;
    headerFrame.Child(headerSource.Tag().as<x::UIElement>());
    headerFrame.Tag(actions);
    headerSource.Tag(headerFrame);
   }
  }
 }
 c::StackPanel StandardStrip() {
  if(!sharedHeader) return standard.LeftHeader().try_as<c::StackPanel>();
  if((buttonHeader || !standard.try_as<c::ITitleBar2>()) && HasSearch(standard)){
   auto header=Part(L"PART_LeftHeaderPresenter").try_as<c::ContentPresenter>();
   if(!header || x::Media::VisualTreeHelper::GetChildrenCount(header)!=1) return nullptr;
   auto content=x::Media::VisualTreeHelper::GetChild(header,0);
   if(auto headerFrame=content.try_as<c::Border>()) content=headerFrame.Child();
   if(presenterHeader || gridShell) {
    if(!content || x::Media::VisualTreeHelper::GetChildrenCount(content)!=1) return nullptr;
    content=x::Media::VisualTreeHelper::GetChild(content,0);
   }
   auto row=content.try_as<c::Panel>();
   if(row) for(auto child:row.Children())
    if(auto strip=child.try_as<c::StackPanel>(); strip && strip.Children().Size()==3) return strip;
   return nullptr;
  }
  if(buttonHeader || !standard.try_as<c::ITitleBar2>()) return AlternateSlot(standard).try_as<c::StackPanel>();
  for(auto child:actions.Children())
   if(auto group=child.try_as<c::StackPanel>(); group && group.Children().Size()==3) return group;
  return nullptr;
 }
 void StandardTitle() {
  if(standard){
   window.SetTitleBar(nullptr);
   uint32_t index{};
   if(root.Children().IndexOf(standard,index)) root.Children().RemoveAt(index);
  }
  if(wcsstr(GetCommandLineW(),L"--initial-path")) {
   auto source=NewTitlePath();
   startupSource=source;
   loadedPath=source.Data();
   standard=styler::CreateTitleBarWithInitialPath18(source);
   startupIcon=standard.TemplateSettings().IconElement();
  } else standard=c::TitleBar();
  standard.Title(L"Framework title");
  if(wcsstr(GetCommandLineW(),L"--icon-Bitmap")){
   c::BitmapIconSource icon;
   icon.ShowAsMonochrome(wcsstr(GetCommandLineW(),L"--monochrome")!=nullptr);
   icon.UriSource(CaptionUri());
   standard.IconSource(icon);
  } else if(wcsstr(GetCommandLineW(),L"--icon-Symbol")){
   c::SymbolIconSource icon;
   icon.Symbol(c::Symbol::Document);
   standard.IconSource(icon);
  } else if(wcsstr(GetCommandLineW(),L"--keep-icon") && !wcsstr(GetCommandLineW(),L"--loaded-path")){
   c::FontIconSource icon;
   icon.Glyph(L"X");
   standard.IconSource(icon);
  }
  if(sharedHeader){
   if(occupiedContent && !searchSlot) {
    c::Button search;
    search.Name(L"Search");
    search.Content(winrt::box_value(L"Search"));
    search.Click([this](auto const&,auto const&){++searchClicks;});
    standard.Content(search);
   }
   headerSource=c::Border(); SetActions();
   x::Data::Binding binding;
   binding.Source(headerSource);
   binding.Path(x::PropertyPath(L"Tag"));
   binding.Mode(x::Data::BindingMode::OneWay);
   x::Data::BindingOperations::SetBinding(standard,c::TitleBar::LeftHeaderProperty(),binding);
  }
  standard.IsBackButtonVisible(true);
  standard.IsBackButtonEnabled(true);
  standard.BackRequested([this](auto const&, auto const&){ ++originalClicks; });
  standard.PaneToggleRequested([this](auto const&, auto const&){ ++paneClicks; });
  c::Button help; help.Name(L"HelpAction"); help.Content(winrt::box_value(L"Help"));
  help.Click([this](auto const&,auto const&){++originalClicks;});
  if(centerAction) BindCenter(help);
  else standard.RightHeader(help);
  root.Children().InsertAt(0,standard);
  if(window.Content() && !frameStandard) window.SetTitleBar(standard);
 }
 void BindCenter(x::UIElement const& help) {
  centerSource=c::Border();
  centerSource.Tag(help);
  x::Data::Binding binding;
  binding.Source(centerSource);
  binding.Path(x::PropertyPath(L"Tag"));
  binding.Mode(x::Data::BindingMode::OneWay);
  x::Data::BindingOperations::SetBinding(standard,c::TitleBar::ContentProperty(),binding);
 }
 void SetStandardPage() {
  c::Page page;
  pageEditor=c::TextBox();
  pageEditor.Text(L"Page input");
  c::Grid::SetRow(pageEditor,1);
  root.Children().Append(pageEditor);
  page.Content(root);
  titleFrame.Content(page);
  window.SetTitleBar(standard);
 }
 void ReplaceStandardPage() {
  oldStandard=standard;
  pageLights=StandardStrip();
  window.SetTitleBar(nullptr);
  standard=nullptr;
  root=c::Grid();
  c::RowDefinition first; first.Height({1,x::GridUnitType::Auto});
  root.RowDefinitions().Append(first); root.RowDefinitions().Append(c::RowDefinition());
  StandardTitle();
  SetStandardPage();
 }
 void DescribeTemplate(x::DependencyObject const& node,int depth=0){
  if(!node || depth>5) return;
  std::ofstream log("title-height.log",std::ios::app);
  if(auto part=node.try_as<x::FrameworkElement>()){
   log<<std::string(depth,' ')<<winrt::to_string(winrt::get_class_name(node))
      <<" name="<<winrt::to_string(part.Name())<<" column="<<c::Grid::GetColumn(part)
      <<" width="<<part.ActualWidth()<<" visible="<<int(part.Visibility()==x::Visibility::Visible);
   if(auto panel=part.try_as<c::Grid>()) log<<" columns="<<panel.ColumnDefinitions().Size();
   log<<std::endl;
  }
  for(int i=0;i<x::Media::VisualTreeHelper::GetChildrenCount(node);++i)
   DescribeTemplate(x::Media::VisualTreeHelper::GetChild(node,i),depth+1);
 }
 c::Border paddingSource{nullptr}, dragSurface{nullptr};
 HMODULE testAdapter{};
 unsigned originalClicks{},paneClicks{};
 unsigned firstRebuiltFrame{};
 winrt::event_token renderingToken{};
 bool watchingRender{};

 enum TitleState : unsigned { LightsFirst = 1, OriginalsHidden = 2, OriginalsDisabled = 4 };

 // Examine the native host separately from the XAML insets. A collapsed
 // AppWindowTitleBar can leave the original child enabled and WS_VISIBLE.
 static HWND CaptionHost(HWND h) {
  return FindWindowExW(h,nullptr,L"ReunionWindowingCaptionControls",nullptr);
 }
 static unsigned CaptionState(HWND h) {
  auto group=CaptionHost(h);
  if(!group) return OriginalsHidden|OriginalsDisabled;
  return ((GetWindowLongPtrW(group,GWL_STYLE)&WS_VISIBLE)?0u:OriginalsHidden) |
         (IsWindowEnabled(group)?0u:OriginalsDisabled);
 }
 bool NativeTitleState(HWND h,bool hidden) {
  winrt::com_ptr<IAccessible> systemBar;
  HRESULT hr=AccessibleObjectFromWindow(h, DWORD(OBJID_TITLEBAR), IID_IAccessible, systemBar.put_void());
  TITLEBARINFO frame{};
  frame.cbSize=sizeof(frame);
  if(!GetTitleBarInfo(h,&frame) || bool(frame.rgstate[0]&STATE_SYSTEM_INVISIBLE)!=hidden) return false;
  long count=-1;
  if(FAILED(hr) || !systemBar || FAILED(systemBar->get_accChildCount(&count))) return false;
  VARIANT child{}, state{};
  child.vt=VT_I4; child.lVal=CHILDID_SELF;
  hr=systemBar->get_accState(child,&state);
  bool valid=SUCCEEDED(hr) && state.vt==VT_I4 && count==(hidden?0:5);
  const LONG flags=STATE_SYSTEM_INVISIBLE|STATE_SYSTEM_UNAVAILABLE;
  if(hidden) valid=valid && (state.lVal&flags)==flags;
  evidence<<"native-title hidden="<<hidden<<" children="<<count<<" state="<<std::hex<<state.lVal<<std::dec;
  VariantClear(&state);
  for(long id:{2,3,5}) {
   child.lVal=id;
   BSTR verb{};
   systemBar->get_accDefaultAction(child,&verb);
   bool available=SysStringLen(verb)!=0;
   evidence<<" id="<<id<<" action="<<available;
   if(hidden && available) valid=false;
   if(!hidden && id==5 && !available) valid=false;
   SysFreeString(verb);
  }
  evidence<<std::endl;
  return valid;
 }
 void DescribeCaption(HWND h,const char* phase) {
  auto group=CaptionHost(h);
  evidence<<phase<<" caption="<<group<<" threadMatch="<<(GetWindowThreadProcessId(group,nullptr)==GetCurrentThreadId())
          <<" style="<<std::hex<<GetWindowLongPtrW(group,GWL_STYLE)<<std::dec
          <<" hidden="<<bool(CaptionState(h)&OriginalsHidden)
          <<" disabled="<<bool(CaptionState(h)&OriginalsDisabled)<<std::endl;
 }

 unsigned ObserveTitle() {
  unsigned state{};
  if(standard){
   auto bar=window.AppWindow().TitleBar();
   auto strip=StandardStrip();
   if(strip && strip.Children().Size()==3 && strip.IsLoaded()){
    // The title can be mirrored. Its own coordinates would invert the
    // assertion; use the fixed LTR window root for physical comparisons.
    auto reference=titleFrame ? titleFrame.as<x::UIElement>() : root.as<x::UIElement>();
    auto left=strip.TransformToVisual(reference).TransformPoint({0,0}).X;
    auto back=Part(L"PART_BackButton");
    if(sharedHeader && (buttonHeader || !standard.try_as<c::ITitleBar2>())){
     auto label=Part(L"PART_TitleText");
     if(!label || label.Visibility()!=x::Visibility::Visible || label.ActualWidth()<=0 || !CenterBound()) return 0;
     if(centerAction){
      auto cell=Part(L"PART_ContentPresenterGrid").as<c::Grid>();
      if(cell.Padding()!=x::Thickness{} || c::Grid::GetColumn(cell)!=
         (standard.FlowDirection()==x::FlowDirection::RightToLeft ? 8 : 9) ||
         cell.Children().GetAt(0).as<c::ContentPresenter>().HorizontalAlignment()!=x::HorizontalAlignment::Center)
       return 0;
     }
    }
    if(back && left>=-1 && left<=1 && left<back.TransformToVisual(reference).TransformPoint({0,0}).X &&
       strip.ActualWidth()>0 && strip.ActualHeight()>0 &&
       (!sharedHeader || ((buttonHeader ? OriginalAction(standard) :
           ((borderHeader || presenterHeader || gridShell) ? OriginalAction(standard) : standard.LeftHeader()==actions) &&
           standard.GetBindingExpression(c::TitleBar::LeftHeaderProperty())) &&
          left+strip.ActualWidth()<=action.TransformToVisual(root).TransformPoint({0,0}).X+1))) state |= LightsFirst;
   }
   auto caption=CaptionState(reinterpret_cast<HWND>(window.AppWindow().Id().Value));
   if((caption&OriginalsHidden) && bar.PreferredHeightOption()==winrt::Microsoft::UI::Windowing::TitleBarHeightOption::Collapsed)
    state |= OriginalsHidden;
   if((caption&OriginalsDisabled) && !bar.Height() && !bar.LeftInset() && !bar.RightInset()) state |= OriginalsDisabled;
   return state;
  }
  for (auto child : title.Children()) {
   auto group = child.try_as<c::StackPanel>();
   if (!group || !group.Children().Size()) continue;
   if (group.Name() == L"PART_WindowControls") {
    if (group.Visibility() == x::Visibility::Collapsed) state |= OriginalsHidden;
    bool disabled = true;
    for (auto item : group.Children()) {
     auto button = item.try_as<c::Button>();
     disabled = disabled && button && !button.IsEnabled();
    }
    if (disabled) state |= OriginalsDisabled;
    continue;
   }
   auto button = group.Children().GetAt(0).try_as<c::Button>();
   auto edge = title.FlowDirection() == x::FlowDirection::RightToLeft ?
       static_cast<int32_t>(title.ColumnDefinitions().Size()) - 1 : 0;
   if (button && button.Content().try_as<x::Shapes::Ellipse>() && c::Grid::GetColumn(group) == edge)
    state |= LightsFirst;
  }
  return state;
 }

 c::StackPanel StripInTitle() {
  for(auto child:title.Children())
   if(auto group=child.try_as<c::StackPanel>(); group && group.Name()!=L"PART_WindowControls") return group;
  return nullptr;
 }
 void CancelRebuiltFrame() {
  if(!watchingRender) return;
  watchingRender=false;
  x::Media::CompositionTarget::Rendering(renderingToken);
  renderingToken={};
 }
 void WatchFirstRebuiltFrame() {
  if (watchingRender) return;
  firstRebuiltFrame = 0;
  renderingToken = x::Media::CompositionTarget::Rendering([this](auto const&, auto const&) {
   CancelRebuiltFrame();
   if(exitTest) return; // A delivery already in progress must not inspect a closing XAML tree.
   firstRebuiltFrame = 8 | ObserveTitle();
   if(!standard && (firstRebuiltFrame & LightsFirst)) {
    auto group = StripInTitle();
    if(!group || group.ActualWidth()<=0 ||
       std::abs(group.TransformToVisual(root).TransformPoint({0,0}).X)>1) firstRebuiltFrame &= ~LightsFirst;
   }
   if(standard && evidence) {
    if(wcsstr(GetCommandLineW(),L"--row-handoff"))
     ObserveRowFrame(reinterpret_cast<HWND>(window.AppWindow().Id().Value),firstRebuiltFrame);
    auto left=StandardStrip();
    auto back=Part(L"PART_BackButton");
    if(hostCheck && (editorOwner || buttonHeader || !standard.try_as<c::ITitleBar2>())) {
     auto h=reinterpret_cast<HWND>(window.AppWindow().Id().Value);
     auto pane=Part(L"PART_PaneToggleButton");
     slotFrame=left && back && HasInput(back,h) && HasInput(HelpButton(),h)
           && (!standard.IsPaneToggleButtonVisible() || (pane && HasInput(pane,h)));
     if(sharedHeader) slotFrame=slotFrame && HasInput(action,h) && OriginalAction(standard) &&
           (!deepEditor || modeAction.Visibility()==x::Visibility::Collapsed || HasInput(modeAction,h));
     if(left && (occupiedContent || HasSearch(standard)))
      slotFrame=slotFrame && HasSearch(standard) && HasInput(AlternateSlot(standard).as<x::FrameworkElement>(),h);
     if(sharedHeader && !left && AlternateSlot(standard) && AlternateSlot(standard).as<x::FrameworkElement>().Name()==L"Search"){
      slotFrame=back && HasInput(back,h) && (!standard.IsPaneToggleButtonVisible() || (pane && HasInput(pane,h))) &&
                HasInput(action,h) &&
                HasInput(HelpButton(),h) &&
                HasInput(AlternateSlot(standard).as<x::FrameworkElement>(),h) && CenterBound() && CaptionState(h)==0 &&
                Part(L"PART_TitleText").Visibility()==x::Visibility::Visible;
      evidence<<"first handoff routes="<<slotFrame<<std::endl;
     }
     if(editHeader && !removedEditor) slotFrame=slotFrame && HasInput(EditorRoot(),h);
     if(appTemplate) {
      auto owner=Part(L"PART_LeftHeaderPresenter").as<c::ContentPresenter>();
      auto toolbar=x::Media::VisualTreeHelper::GetChild(owner,0).as<c::Panel>();
      for(auto child:toolbar.Children())
       if(auto command=child.try_as<c::Button>()) slotFrame=slotFrame && HasInput(command,h);
     }
     if(left) for(auto button:left.Children()) slotFrame=slotFrame && HasInput(button.as<c::Button>(),h);
     // A local BitmapIcon may not have pixels on its first frame. Check
     // the title routes now and the actual decoded image separately.
     if(!wcsstr(GetCommandLineW(),L"--pending-bitmap") || retainedIcon)
      slotFrame=slotFrame && KeptIcon(h);
     slotFocused=left && left.Children().Size() && left.Children().GetAt(0).as<c::Button>().FocusState()==x::FocusState::Keyboard;
     evidence<<"first routes="<<slotFrame<<" focus="<<slotFocused<<std::endl;
    }
    evidence<<"rebuilt="<<firstRebuiltFrame;
    if(left && back) evidence<<" left="<<left.TransformToVisual(root).TransformPoint({0,0}).X
        <<" back="<<back.TransformToVisual(root).TransformPoint({0,0}).X;
    evidence<<std::endl;
   }
  });
  watchingRender = true;
 }

 void Title(bool alternate){
  if(title){window.SetTitleBar(nullptr);uint32_t index{};if(root.Children().IndexOf(title,index))root.Children().RemoveAt(index);}
  title=c::Grid();title.Background(x::Media::SolidColorBrush(alternate?winrt::Windows::UI::Color{255,55,45,65}:winrt::Windows::UI::Color{255,48,50,56}));title.Margin({0,0,144,0});
  if(wcsstr(GetCommandLineW(),L"--binding")){paddingSource=c::Border();x::Data::Binding binding;binding.Source(paddingSource);binding.Path(x::PropertyPath(L"Padding"));x::Data::BindingOperations::SetBinding(title,c::Grid::PaddingProperty(),binding);}
  if(alternate){c::ColumnDefinition first;first.Width({1,x::GridUnitType::Star});title.ColumnDefinitions().Append(first);c::ColumnDefinition second;second.Width({200,x::GridUnitType::Pixel});title.ColumnDefinitions().Append(second);}
  c::TextBlock search;search.Text(alternate?L"Rebuilt original title content":L"Original title content");search.Margin({12,4,12,4});
  if(wcsstr(GetCommandLineW(),L"--bound-column")){c::Border source;source.Tag(winrt::box_value(0));x::Data::Binding binding;binding.Source(source);binding.Path(x::PropertyPath(L"Tag"));x::Data::BindingOperations::SetBinding(search,c::Grid::ColumnProperty(),binding);}
  title.Children().Append(search);
  if(wcsstr(GetCommandLineW(), L"--custom-controls")) {
   title.Name(L"PART_TitleBar");
   title.Margin({});
   if(!title.ColumnDefinitions().Size()) {
    c::ColumnDefinition content;content.Width({1,x::GridUnitType::Star});
    title.ColumnDefinitions().Append(content);
   }
   c::ColumnDefinition dragColumn;dragColumn.Width({1,x::GridUnitType::Star});
   title.ColumnDefinitions().InsertAt(1,dragColumn);
   title.ColumnDefinitions().GetAt(0).Width({1,x::GridUnitType::Auto});
   dragSurface=c::Border();dragSurface.Name(L"PART_CaptionDrag");
   dragSurface.Background(x::Media::SolidColorBrush({0,0,0,0}));
   c::Grid::SetColumn(dragSurface,1);title.Children().Append(dragSurface);
   c::Button originalAction;originalAction.Name(L"OriginalTitleAction");
   originalAction.Content(winrt::box_value(L"Search"));
   originalAction.Click([this](auto const&,auto const&){++originalClicks;});
   c::Grid::SetColumn(originalAction,0);
   title.Children().RemoveAt(0);
   title.Children().Append(originalAction);
   c::ColumnDefinition commandColumn;commandColumn.Width({1,x::GridUnitType::Auto});
   title.ColumnDefinitions().Append(commandColumn);
   c::StackPanel controls;controls.Name(L"PART_WindowControls");controls.Orientation(c::Orientation::Horizontal);
   const wchar_t *names[]{L"CloseButton",L"MinimizeButton",L"MaximizeButton"};
   const wchar_t *labels[]{L"Close",L"Minimize",L"Maximize"};
   const bool sparse=wcsstr(GetCommandLineW(),L"--sparse-custom")!=nullptr;
   for(int index=0;index<3;++index) {
    if(sparse && index==1) continue;
    c::Button button;button.Name(names[index]);button.Content(winrt::box_value(labels[index]));
    button.Click([this,index](auto const&,auto const&){
     HWND h{};winrt::check_hresult(window.as<IWindowNative>()->get_WindowHandle(&h));
     PostMessageW(h,WM_SYSCOMMAND,index==0?SC_CLOSE:index==1?SC_MINIMIZE:IsZoomed(h)?SC_RESTORE:SC_MAXIMIZE,0);
    });
    if(sparse && index==2) {
     maxSource=button;
     maxVisibility=c::Border();
     x::Data::Binding visible;
     visible.Source(maxVisibility);
     visible.Path(x::PropertyPath(L"Visibility"));
     visible.Mode(x::Data::BindingMode::OneWay);
     x::Data::BindingOperations::SetBinding(button,x::UIElement::VisibilityProperty(),visible);
     controls.Children().InsertAt(0,button);
    } else controls.Children().Append(button);
   }
   c::Grid::SetColumn(controls,title.ColumnDefinitions().Size()-1);
   title.Children().Append(controls);
  }
  root.Children().InsertAt(0,title);if(window.Content())window.SetTitleBar(dragSurface?dragSurface.as<x::UIElement>():title.as<x::UIElement>());
 }
 void ObserveStartup(HWND h, const char *phase) {
  if (!wcsstr(GetCommandLineW(), L"--observe-first-title")) return;
  wchar_t file[32768]{};
  GetModuleFileNameW(nullptr,file,32768);
  std::wstring path(file);
  std::ofstream log(path.substr(0,path.find_last_of(L'\\')+1)+L"fixture-title-lifecycle.log",std::ios::app);
  log << GetCurrentProcessId() << ' ' << phase << " visible=" << IsWindowVisible(h)
      << " pending=" << !!GetPropW(h,styler::PendingShowProperty)
      << " request=" << !!GetPropW(h,styler::RequestProperty)
      << " owner=" << !!GetPropW(h,styler::OwnerProperty)
      << " loaded=" << (standard ? standard.IsLoaded() : title.IsLoaded());
  try {
   for(auto source:styler::research::winui::Roots()){
    auto content=source.Content();
    if(!content) {log << " no-content";continue;}
    log << " direct=" << (content==root) << " type=" << winrt::to_string(winrt::get_class_name(content));
    std::vector<c::Grid> candidates;
    styler::research::winui::Candidates(content,candidates,0,!IsWindowVisible(h));
    log << " matches=" << candidates.size() << " content-control=" << bool(content.try_as<c::ContentControl>())
        << " children=" << x::Media::VisualTreeHelper::GetChildrenCount(content)
        << " extended=" << window.AppWindow().TitleBar().ExtendsContentIntoTitleBar()
        << " native-title=" << window.AppWindow().Presenter().as<winrt::Microsoft::UI::Windowing::OverlappedPresenter>().HasTitleBar();
    auto xr=content.XamlRoot();
    if(xr) log << " same-window=" << (xr.ContentIslandEnvironment().AppWindowId().Value==reinterpret_cast<uint64_t>(h));
    else log << " no-xaml-root";
   }
  }catch(winrt::hresult_error const& e){log << " hr=" << std::hex << e.code().value;}
  log << std::endl;
 }
 static LRESULT CALLBACK TestMessages(HWND h,UINT m,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR data){
  auto self=reinterpret_cast<App*>(data);
  if(m==WM_WINDOWPOSCHANGING && lp && (reinterpret_cast<WINDOWPOS*>(lp)->flags & SWP_SHOWWINDOW))
   { if(self->controllerTabs) self->TabControllerState(h,"show"); else self->ObserveStartup(h,"show"); }
  if(m==WM_SYSCOMMAND && wp==SC_KEYMENU && lp==0x5b49 && self->editorController) {
   const auto controller=self->editorController;
   const UINT lost=RegisterWindowMessageW(L"Macdows.WindowStyler.AdapterOwnerExited.v1");
   if(!lost || GetPropW(h,styler::OwnerProperty)!=controller ||
      !SetTimer(h,0x5b49,1200,nullptr)) return 0;
   // Dispatch the real WinEvent notification while still inside the host
   // command. A fixture-only timeout bounds a missing notification.
   bool delivered=false;
   if(DestroyWindow(controller)) {
    self->editorController=nullptr;
    MSG next{};
    for(;;) {
     const auto got=GetMessageW(&next,nullptr,0,0);
     if(got<=0) { if(!got) PostQuitMessage(int(next.wParam)); break; }
     if(next.hwnd==h && next.message==WM_TIMER && next.wParam==0x5b49) break;
     DispatchMessageW(&next);
     if(next.hwnd==h && next.message==lost) { delivered=true; break; }
    }
   }
   KillTimer(h,0x5b49);
   const bool retained=GetPropW(h,styler::OwnerProperty)==controller && GetPropW(h,styler::InlineProperty);
   self->evidence<<"controller exit in system command="<<delivered<<" retained="<<retained<<std::endl;
   return delivered && retained;
  }
  if(m==WM_SYSCOMMAND && wp==SC_KEYMENU && lp==0x5b48 &&
     wcsstr(GetCommandLineW(),L"--nested-command")) {
   // Nested host loops can deliver posted validations before a system
   // command returns. Read only this fixture's registered message.
   const UINT validate=RegisterWindowMessageW(L"Macdows.WindowStyler.WinUI3.Validate.v1");
   MSG next{};
   if(!validate) return 0;
   SendMessageW(h,validate,0,0);
   unsigned count{};
   while(count<6 && PeekMessageW(&next,h,validate,validate,PM_REMOVE)) {
    ++count;
    DispatchMessageW(&next);
   }
   self->evidence<<"validations reposted during command="<<count<<std::endl;
   return count ? 0 : 1;
  }
  if(m==WM_APP+41 && self->observingNavigation) {
   self->ReplaceObservedPage(h);
   return 0;
  }
  if(m==WM_TIMER && wp==0x5b54){
   KillTimer(h,wp);
   self->ExerciseInset(h);
   return 0;
  }
  if(self->controllerTabs && m==WM_TIMER && (wp==0x5b58 || wp==0x5b59)){
   KillTimer(h,wp);
   if(wp==0x5b58) self->MirrorControllerTabs(h);
   else self->ControllerTabCommands(h);
   return 0;
  }
  if(m==WM_TIMER && wp==0x5b50){
   KillTimer(h,wp);
   self->ExerciseTabs(h);
   return 0;
  }
  if(self->inSystemMenu) {
   if(m==WM_INITMENUPOPUP && HIWORD(lp) && HMENU(wp)==GetSystemMenu(h,FALSE)) {
    auto result=DefSubclassProc(h,m,wp,lp);
    if(EnableMenuItem(HMENU(wp),SC_CLOSE,MF_BYCOMMAND|MF_GRAYED)!=-1) ++self->menuUpdates;
    PostMessageW(h,WM_APP+77,0,0);
    return result;
   }
   if(m==WM_EXITMENULOOP) ++self->menuExits;
   if(m==WM_APP+77 || (m==WM_TIMER && wp==0x5b56)) {
    EndMenu();
    return 0;
   }
  }
  if(m==WM_TIMER && wp==0x5b42){
   KillTimer(h,wp);
   self->ExerciseNavigation(h);
   return 0;
  }
  if(m==WM_TIMER && wp==0x5b41){
   KillTimer(h,wp);
   self->Exercise(h);
   return 0;
  }
  if(m==WM_APP+40){
   try{
    if(wp==1){self->WatchFirstRebuiltFrame();self->Title(true);}
    if(wp==2){if(self->paddingSource)self->paddingSource.Padding({20,2,6,2});else self->title.Padding({20,2,6,2});}
    if(wp==3)self->root.RequestedTheme(x::ElementTheme::Light);
    if(wp==4)self->root.RequestedTheme(x::ElementTheme::Dark);
    if(wp==5){auto p=self->window.AppWindow().Presenter().as<winrt::Microsoft::UI::Windowing::OverlappedPresenter>();p.SetBorderAndTitleBar(true,true);}
    if(wp==6){self->root.RowDefinitions().GetAt(0).Height({32,x::GridUnitType::Pixel});}
    if(wp==7){if(self->paddingSource)self->paddingSource.Padding({40,2,6,2});else self->title.Padding({40,2,6,2});}
    if(wp==14 || wp==15) {
     self->WatchFirstRebuiltFrame();
     self->title.FlowDirection(wp==14?x::FlowDirection::RightToLeft:x::FlowDirection::LeftToRight);
    }
    if(wp==16) {
     for(auto child:self->title.Children()) {
      auto group=child.try_as<c::StackPanel>();
      if(!group || group.Name()!=L"PART_WindowControls") continue;
      group.Visibility(x::Visibility::Visible);
      for(auto button:group.Children()) button.as<c::Button>().IsEnabled(true);
     }
     return self->ObserveTitle();
    }
    if(wp==18) {
     self->pageLights=self->StripInTitle();
     for(auto child:self->title.Children()) {
      auto panel=child.try_as<c::StackPanel>();
      if(!panel || panel.Name()!=L"PART_WindowControls") continue;
      panel.RegisterPropertyChangedCallback(x::UIElement::VisibilityProperty(),[self](auto const& object,auto const&){
       if(object.template as<c::StackPanel>().Visibility()==x::Visibility::Visible) ++self->customRestores;
      });
      for(auto button:panel.Children())
       button.RegisterPropertyChangedCallback(c::Control::IsEnabledProperty(),[self](auto const& object,auto const&){
        if(object.template as<c::Button>().IsEnabled()) ++self->customRestores;
       });
      return self->pageLights ? 1 : 0;
     }
     return 0;
    }
    if(wp==19) return self->pageLights==self->StripInTitle() && !self->customRestores;
    if(wp==20) {
     c::ColumnDefinition sidebar; sidebar.Width({200,x::GridUnitType::Pixel});
     self->root.ColumnDefinitions().Append(sidebar);
    }
    if(wp==21) self->root.ColumnDefinitions().Append(c::ColumnDefinition());
    if(wp==22) c::Grid::SetColumnSpan(self->title,2);
    if(wp==23) self->title.Clip(x::Media::RectangleGeometry());
    if(wp==24) {
     self->title.Clip(nullptr);
     x::Media::TranslateTransform offset; offset.X(30);
     self->root.RenderTransform(offset);
    }
    if(wp==25) {
     self->root.ClearValue(x::UIElement::RenderTransformProperty());
     c::Grid::SetRow(self->title,1);
    }
    if(wp>=26 && wp<=39) return self->CustomCheck(h,wp);
    if(wp==11)return self->originalClicks;
    if(wp==12)return self->firstRebuiltFrame;
    if(wp==13)return self->ObserveTitle();
    if(wp==9 || wp==10 || wp==17) {
     if(!self->testAdapter) {
      wchar_t path[32768]{};
      auto length=GetEnvironmentVariableW(L"MACDOWS_WINUI3_FIXTURE_DLL",path,ARRAYSIZE(path));
      if(!length || length>=ARRAYSIZE(path)) return ERROR_MOD_NOT_FOUND;
      self->testAdapter=LoadLibraryExW(path,nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
      if(!self->testAdapter) return GetLastError();
     }
     if(wp==17){
      auto bind=reinterpret_cast<DWORD(WINAPI*)(void*)>(GetProcAddress(self->testAdapter,"MacdowsWinUI3HostAttachV1"));
      return bind?bind(winrt::get_abi(self->window)):ERROR_PROC_NOT_FOUND;
     }
     auto run=reinterpret_cast<styler::AdapterProbeV1>(GetProcAddress(self->testAdapter,
       wp==9?"MacdowsTitleLayoutProbeV1":"MacdowsTitleLayoutAttachV1"));
     if(!run) return ERROR_PROC_NOT_FOUND;
     styler::AdapterContextV1 context;
     context.window=h;
     context.owner=self->editorController ? self->editorController : h;
     context.adapterId=266;
     return run(&context);
    }
    if(wp==8)for(auto child:self->title.Children())if(auto text=child.try_as<c::TextBlock>())c::Grid::SetColumn(text,0);
    self->root.UpdateLayout();
   }catch(...){return winrt::to_hresult();}return 0;
  }
  return DefSubclassProc(h,m,wp,lp);
 }
 App(){UnhandledException([](auto const&,x::UnhandledExceptionEventArgs const& e){wchar_t file[32768]{};GetModuleFileNameW(nullptr,file,32768);std::wstring path(file);path.resize(path.find_last_of(L'\\')+1);std::ofstream log(path+L"fixture-unhandled.txt");log<<std::hex<<e.Exception().value<<" "<<winrt::to_string(e.Message());});
 }
 // Check the system-provided caption option in an isolated fixture only.
 // No style writes, replacement buttons or input regions in this experiment.
 void CheckCaptionOption(HWND h) {
  namespace w=winrt::Microsoft::UI::Windowing;
  auto bar=window.AppWindow().TitleBar();
  const auto original=bar.PreferredHeightOption();
  const auto snapshot=[this,h,bar](const char* phase) {
   auto presenter=window.AppWindow().Presenter().as<w::OverlappedPresenter>();
   std::ofstream out("title-height.log",std::ios::app);
   TITLEBARINFOEX info{};
   info.cbSize=sizeof(info);
   SendMessageW(h,WM_GETTITLEBARINFOEX,0,reinterpret_cast<LPARAM>(&info));
   out<<phase<<" option="<<int(bar.PreferredHeightOption())<<" extended="<<bar.ExtendsContentIntoTitleBar()
      <<" height="<<bar.Height()<<" leftInset="<<bar.LeftInset()<<" rightInset="<<bar.RightInset()
      <<" hasTitle="<<presenter.HasTitleBar()<<" style="<<std::hex<<GetWindowLongW(h,GWL_STYLE)
      <<" ex="<<GetWindowLongW(h,GWL_EXSTYLE)<<" minState="<<info.rgstate[2]
      <<" maxState="<<info.rgstate[3]<<" closeState="<<info.rgstate[5]<<'\n';
  };
  std::ofstream("title-height.log")<<"WinUI 3 extended title, system caption controls\n";
  snapshot("before");
  try {
   bar.PreferredHeightOption(w::TitleBarHeightOption::Collapsed);
   snapshot("requested");
  } catch(winrt::hresult_error const& e) {
   std::ofstream("title-height.log",std::ios::app)<<"request failed="<<std::hex<<e.code().value
      <<" "<<winrt::to_string(e.message())<<'\n';
  }
  renderingToken=x::Media::CompositionTarget::Rendering([this,h,bar,original,snapshot](auto const&,auto const&){
   x::Media::CompositionTarget::Rendering(renderingToken);
   snapshot("first-render");
   if(standard) DescribeTemplate(standard);
   try {
    if(bar.PreferredHeightOption()!=original) bar.PreferredHeightOption(original);
    snapshot("restored");
   } catch(winrt::hresult_error const& e) {
    std::ofstream("title-height.log",std::ios::app)<<"restore failed="<<std::hex<<e.code().value<<'\n';
   }
   renderingToken=x::Media::CompositionTarget::Rendering([this,h,snapshot](auto const&,auto const&){
    x::Media::CompositionTarget::Rendering(renderingToken);
    snapshot("restored-render");
    PostMessageW(h,WM_CLOSE,0,0);
   });
  });
 }
 #include "standard-check.inc"
 #include "tab-check.inc"
 #include "navigation-check.inc"
 #include "inset-check.inc"
 #include "custom-check.inc"
 #include "mixed-actions-check.inc"
 #include "system-frame.inc"
 void OnLaunched(x::LaunchActivatedEventArgs const&){
  try {
   const bool navigation=wcsstr(GetCommandLineW(),L"--exercise-navigation") ||
                         wcsstr(GetCommandLineW(),L"--navigation-title");
   const bool mixedActions=wcsstr(GetCommandLineW(),L"--mixed-actions")!=nullptr;
   const bool tabTitle=wcsstr(GetCommandLineW(),L"--tab-title")!=nullptr;
  const bool insetActions=wcsstr(GetCommandLineW(),L"--inset-actions")!=nullptr;
  const bool systemFrame=wcsstr(GetCommandLineW(),L"--system-frame")!=nullptr;
  if(systemFrame || insetActions || navigation || mixedActions || tabTitle || wcsstr(GetCommandLineW(),L"--standard-title")){
    auto resources=c::XamlControlsResources();
    Resources(resources);
   } else Resources().Insert(winrt::box_value(L"AcrylicBackgroundFillColorDefaultBrush"),x::Media::SolidColorBrush({255,32,34,38}));
  if(systemFrame && wcsstr(GetCommandLineW(),L"--native-sites")) { StartNativeSites(); return; }
  window=x::Window();window.Title(L"Ordinary WinUI 3 fixture");
  if(systemFrame) { StartSystemFrame(); return; }
  window.ExtendsContentIntoTitleBar(true);
  if(wcsstr(GetCommandLineW(),L"--path-ownership")) {
   CheckPathOwnership();
   Exit();
   return;
  }
  if(insetActions) { StartInsetActions(); return; }
  if(tabTitle) { StartTabTitle(); return; }
  if(mixedActions) { StartMixedActions(); return; }
  if(navigation) { StartNavigation(); return; }
  root=c::Grid();root.Background(x::Media::SolidColorBrush({255,32,34,38}));
  c::RowDefinition top;top.Height({48,x::GridUnitType::Pixel});root.RowDefinitions().Append(top);root.RowDefinitions().Append(c::RowDefinition());
  if(wcsstr(GetCommandLineW(),L"--no-title-row"))top.Height({120,x::GridUnitType::Pixel});
  if(wcsstr(GetCommandLineW(),L"--standard-title")){
   StandardTitle();
  } else Title(wcsstr(GetCommandLineW(),L"--columns")!=nullptr);
  c::TextBlock body;body.Text(L"WinUI 3 original layout fixture");body.FontSize(26);body.Foreground(x::Media::SolidColorBrush({255,230,230,235}));body.HorizontalAlignment(x::HorizontalAlignment::Center);body.VerticalAlignment(x::VerticalAlignment::Center);c::Grid::SetRow(body,1);root.Children().Append(body);
  if(standard && frameStandard) {
   root.Children().RemoveAtEnd();
   top.Height({1,x::GridUnitType::Auto});
   titleFrame=c::Frame();
   window.Content(titleFrame);
   SetStandardPage();
  } else {
   window.Content(root);
   if(standard) window.SetTitleBar(standard);
   else window.SetTitleBar(dragSurface?dragSurface.as<x::UIElement>():title.as<x::UIElement>());
  }
  if(wcsstr(GetCommandLineW(), L"--custom-controls"))
   window.AppWindow().Presenter().as<winrt::Microsoft::UI::Windowing::OverlappedPresenter>().SetBorderAndTitleBar(true,false);
  HWND h{};winrt::check_hresult(window.as<IWindowNative>()->get_WindowHandle(&h));if(!wcsstr(GetCommandLineW(),L"--unmarked"))SetPropW(h,L"Macdows.WindowStyler.Sample",reinterpret_cast<HANDLE>(1));
  SetWindowSubclass(h,TestMessages,0x4d545354,reinterpret_cast<DWORD_PTR>(this));
  if(wcsstr(GetCommandLineW(),L"--custom-controls") && wcsstr(GetCommandLineW(),L"--row-change")) {
   evidence.open("custom-rows.log");
   window.Closed([](auto const&,auto const&){x::Application::Current().Exit();});
   CustomRows(h,0);
   window.Activate();
   return;
  }
  if(standard && wcsstr(GetCommandLineW(),L"--exercise-standard")) {
   StartExercise(h);
  } else if(wcsstr(GetCommandLineW(),L"--caption-height-evidence")) CheckCaptionOption(h);
  else if(wcsstr(GetCommandLineW(),L"--observe-first-title")){
   ObserveStartup(h,"before-activate");
   renderingToken=x::Media::CompositionTarget::Rendering([this,h](auto const&,auto const&){
    x::Media::CompositionTarget::Rendering(renderingToken);
    ObserveStartup(h,"render");
    const auto ready=ObserveTitle()==(LightsFirst|OriginalsHidden|OriginalsDisabled);
    SetPropW(h,styler::SamplePaintStateProperty,reinterpret_cast<HANDLE>(UINT_PTR(ready?2:3)));
   });
  }
  if(wcsstr(GetCommandLineW(),L"--stock-exit") || wcsstr(GetCommandLineW(),L"--editor-exit")) {
   window.AppWindow().Closing([this](auto const&,auto const& args){
    if(editorOwner && wcsstr(GetCommandLineW(),L"--release-editor-focus") && !vetoed) {
     args.Cancel(true);
     ++vetoed;
     return;
    }
    evidence<<"closing editor="<<int(pageEditor.FocusState())<<" selected="<<pageEditor.SelectionLength()<<std::endl;
    if(editorOwner) closedWithSelection=pageEditor.FocusState()==x::FocusState::Keyboard &&
        pageEditor.SelectedText()==L"input";
   });
   window.Closed([this,h](auto const&,auto const& args){
    evidence<<"window closed"<<std::endl;
    if(editorOwner && wcsstr(GetCommandLineW(),L"--release-editor-focus")) {
     // Only the fixture owns this final close decision and its focus target.
     // Never redirect focus in an adapter or on cancellable close requests.
     try {
      const bool refused=!styler::ReleaseClosingEditorFocus(args,pageEditor,ownerHelp) &&
                         pageEditor.FocusState()==x::FocusState::Keyboard;
      evidence<<(refused ? "PASS " : "FAIL ")<<"cross-window focus target rejected"<<std::endl;
      bool moved=styler::ReleaseClosingEditorFocus(args,pageEditor,HelpButton());
      evidence<<(moved && pageEditor.FocusState()==x::FocusState::Unfocused && pageEditor.SelectedText()==L"input"
                 ? "PASS " : "FAIL ")<<"editor focus released after close decision with selection retained"<<std::endl;
     } catch(winrt::hresult_error const& e) {
      evidence<<"FAIL releasing editor focus "<<std::hex<<e.code().value<<std::dec<<std::endl;
     }
    }
    if(editorOwner) AfterEditorClosed(h);
   });
  } else if(wcsstr(GetCommandLineW(),L"--row-handoff") || wcsstr(GetCommandLineW(),L"--stock-row")) {
   window.Closed([this](auto const&,auto const& args){
    evidence<<"row closed adapter="<<bool(testAdapter)<<" focus="<<int(pageEditor.FocusState())
            <<" selected="<<pageEditor.SelectionLength()<<std::endl;
    if(wcsstr(GetCommandLineW(),L"--release-editor-focus")) {
     bool moved=styler::ReleaseClosingEditorFocus(args,pageEditor,HelpButton());
     evidence<<(moved && pageEditor.SelectedText()==L"Page" ? "PASS " : "FAIL ")
             <<"accepted page close preserves selection and releases focus"<<std::endl;
    }
    x::Application::Current().Exit();
   });
  } else if(searchExit) {
   window.Closed([this,h](auto const&,auto const& args){
    evidence<<"search closed pending="<<watchingRender<<" vetoes="<<vetoed<<" query="<<queryCalls<<std::endl;
    if(redSearchExit) {
     const bool kept=headerEditor.SelectedText()==L"input" && headerEditor.FocusState()!=x::FocusState::Unfocused;
     const bool moved=styler::ReleaseClosingEditorFocus(args,headerEditor,action.as<c::Button>());
     evidence<<(kept && moved && headerEditor.SelectedText()==L"input" ? "PASS " : "FAIL ")
             <<"accepted search close hands focus to its own toolbar"<<std::endl;
    }
    x::Application::Current().Exit();
   });
  } else window.Closed([](auto const&,auto const&){x::Application::Current().Exit();});
  window.Activate();
  } catch (winrt::hresult_error const& e) {
   std::ofstream("fixture-resources.log",std::ios::app)<<"launch "<<std::hex<<e.code().value<<" "<<winrt::to_string(e.message())<<std::endl;
   Exit();
  }
 }
};
int WINAPI wWinMain(HINSTANCE,HINSTANCE,PWSTR,int){
 try{
  SetProcessDpiAwarenessContext(wcsstr(GetCommandLineW(),L"--dpi-unaware")?DPI_AWARENESS_CONTEXT_UNAWARE:DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  bool legacy=wcsstr(GetCommandLineW(),L"--runtime18")!=nullptr;
  PACKAGE_VERSION version{};version.Major=legacy?8000:2;PWSTR id{};PACKAGEDEPENDENCY_CONTEXT context{};
  auto kernel=GetModuleHandleW(L"kernelbase.dll");auto create=reinterpret_cast<decltype(&TryCreatePackageDependency)>(GetProcAddress(kernel,"TryCreatePackageDependency"));auto add=reinterpret_cast<decltype(&AddPackageDependency)>(GetProcAddress(kernel,"AddPackageDependency"));if(!create||!add)winrt::throw_hresult(E_NOTIMPL);
  winrt::check_hresult(create(nullptr,legacy?L"Microsoft.WindowsAppRuntime.1.8_8wekyb3d8bbwe":L"Microsoft.WindowsAppRuntime.2_8wekyb3d8bbwe",version,PackageDependencyProcessorArchitectures_X64,PackageDependencyLifetimeKind_Process,nullptr,CreatePackageDependencyOptions_None,&id));
  winrt::check_hresult(add(id,0,AddPackageDependencyOptions_None,&context,nullptr));HeapFree(GetProcessHeap(),0,id);
  winrt::init_apartment(winrt::apartment_type::single_threaded);x::Application::Start([](auto const&){
   try {winrt::make<App>();}
   catch(winrt::hresult_error const& e){
    std::ofstream("fixture-resources.log",std::ios::app)<<"create "<<std::hex<<e.code().value<<" "<<winrt::to_string(e.message())<<std::endl;
    if(auto current=x::Application::Current()) current.Exit();
   }
  });
  if(wcsstr(GetCommandLineW(),L"--stock-exit") || wcsstr(GetCommandLineW(),L"--editor-exit") ||
     wcsstr(GetCommandLineW(),L"--search-exit-") || wcsstr(GetCommandLineW(),L"--row-handoff") ||
     wcsstr(GetCommandLineW(),L"--stock-row"))
   std::ofstream("standard.log",std::ios::app)<<"application returned"<<std::endl;
  if(wcsstr(GetCommandLineW(),L"--tab-title"))
   std::ofstream("tabs.log",std::ios::app)<<"returned"<<std::endl;
  if(App::navigationPassed)
   std::ofstream("navigation.log",std::ios::app)<<"PASS navigation lifecycle"<<std::endl;
  return 0;
 }catch(winrt::hresult_error const& e){wchar_t file[32768]{};GetModuleFileNameW(nullptr,file,32768);std::wstring path(file);path.resize(path.find_last_of(L'\\')+1);std::ofstream log(path+L"fixture-error.txt");log<<std::hex<<e.code().value<<" "<<winrt::to_string(e.message());return int(e.code());}
}
