// Only the roles and layout relationships are reproduced here. No installed
// code, media, device operations or application-specific services are used.
struct MixedSample {
 bool commandMode{wcsstr(GetCommandLineW(),L"--mixed-commands")!=nullptr}, canClose{true};
 x::Input::XamlUICommand closeAction{nullptr}, minimizeAction{nullptr};
 c::Grid surface, page, caption, inner, commands, leading, middle;
 c::Button back, compactButton, expand, minimize, close;
 c::TextBox editor;
 c::TextBlock label, indicator;
 c::Border drag;
 c::UserControl host;
 c::StackPanel group{nullptr};
 std::shared_ptr<styler::mixed_title::Title> binding;
 unsigned clicks{}, minimized{}, backClicks{}, compactClicks{}, expandedClicks{}, reservations{};
 bool acquired{}, allow{}, editOnAcquire{}, rejectedEdit{}, ordered{true};
};
std::unique_ptr<MixedSample> mixed;
void MixedRequire(bool ok, char const* item) {
 evidence<<(ok?"PASS ":"FAIL ")<<item<<std::endl;
 if(!ok) winrt::throw_hresult(E_FAIL);
}
void MixedInvoke(c::Button const& command) {
 auto& m=*mixed;
 if(command==m.close) ++m.clicks;
 if(command==m.minimize) ++m.minimized;
}
bool MixedOriginal() {
 auto& m=*mixed;
 if(IsWindowVisible(reinterpret_cast<HWND>(window.AppWindow().Id().Value)) &&
    !NativeTitleState(reinterpret_cast<HWND>(window.AppWindow().Id().Value),false)) return false;
 return !m.acquired && m.caption.Children().Size()==1 && !m.caption.ColumnDefinitions().Size() &&
  c::Grid::GetColumn(m.inner)==0 && m.close.IsEnabled() && m.minimize.IsEnabled() &&
  m.close.Visibility()==x::Visibility::Visible && m.minimize.Visibility()==x::Visibility::Visible;
}
bool MixedLeft() {
 auto& m=*mixed;
 if(!NativeTitleState(reinterpret_cast<HWND>(window.AppWindow().Id().Value),true)) return false;
 m.surface.UpdateLayout();
 auto r=m.group.TransformToVisual(m.surface).TransformBounds({0,0,float(m.group.ActualWidth()),float(m.group.ActualHeight())});
 auto b=m.back.TransformToVisual(m.surface).TransformBounds({0,0,float(m.back.ActualWidth()),float(m.back.ActualHeight())});
 auto red=m.group.Children().GetAt(0).as<c::Button>();
 auto hit=red.TransformToVisual(m.surface).TransformBounds({0,0,float(red.ActualWidth()),float(red.ActualHeight())});
 evidence<<"left="<<r.X<<" hitLeft="<<hit.X<<" width="<<r.Width<<" back="<<b.X<<" drag width="<<m.drag.ActualWidth()<<std::endl;
 if(std::abs(hit.X-8)>=0.5 || !red.IsHitTestVisible() || std::abs(hit.Width-20)>=0.5) return false;
 evidence<<"reserved="<<m.acquired<<" close="<<m.close.ActualWidth()<<" min="<<m.minimize.ActualWidth()
         <<" original enabled="<<m.close.IsEnabled()<<" mode enabled="<<m.expand.IsEnabled()<<std::endl;
 return m.acquired && m.caption.Children().Size()==2 && m.caption.Children().GetAt(1)==m.group &&
  std::abs(r.X)<0.5 && r.Width>0 && r.Width<=b.X+0.5 && m.drag.ActualWidth()>0 &&
  m.close.Visibility()==x::Visibility::Collapsed && m.minimize.Visibility()==x::Visibility::Collapsed &&
  !m.close.IsEnabled() && !m.minimize.IsEnabled() && m.close.ActualWidth()==0 && m.minimize.ActualWidth()==0 &&
  m.back.IsEnabled() && m.compactButton.IsEnabled() && m.expand.IsEnabled() &&
  m.editor.Text()==L"kept input" && m.label.Text()==L"Title" && m.indicator.Text()==L"80%" &&
  c::Grid::GetColumn(m.compactButton)==0 && c::Grid::GetColumn(m.expand)==0 && c::Grid::GetColumn(m.drag)==1;
}
void CheckMixedHits(c::Button const& mode) {
 HWND h{}; winrt::check_hresult(window.as<IWindowNative>()->get_WindowHandle(&h));
 auto hit=[&](x::FrameworkElement const& element) {
  auto pt=Center(h,element);
  return SendMessageW(h,WM_NCHITTEST,0,MAKELPARAM(pt.x,pt.y));
 };
 auto& m=*mixed;
 auto dragHit=hit(m.drag), backHit=hit(m.back), modeHit=hit(mode);
 evidence<<"drag="<<dragHit<<" back="<<backHit<<" mode="<<modeHit<<std::endl;
 MixedRequire(dragHit==HTCAPTION && backHit==HTCLIENT && modeHit==HTCLIENT &&
   hit(m.group.Children().GetAt(0).as<c::Button>())==HTCLIENT &&
   hit(m.group.Children().GetAt(1).as<c::Button>())==HTCLIENT,
   "native drag and button hits are separate");
}
void MixedStep(unsigned stage) {
 using namespace winrt::Microsoft::UI::Dispatching;
 try {
  auto& m=*mixed;
  if(m.commandMode) {
   auto red=m.group.Children().GetAt(0).as<c::Button>();
   auto yellow=m.group.Children().GetAt(1).as<c::Button>();
   if(stage==0) {
    MixedRequire(!red.IsEnabled() && yellow.IsEnabled() && MixedLeft(),"independent command policy on first render");
    MixedRequire(LightColor(red,0x969696) && LightColor(yellow,0xffbd2e),"disabled command gray on first render");
    red.Command().Execute(red.CommandParameter());
    MixedRequire(!m.clicks,"unavailable close does not execute");
    InvokeDialog(m.back);
    InvokeDialog(m.compactButton);
    InvokeDialog(yellow);
   } else if(stage==1) {
    CheckMixedHits(m.compactButton);
    MixedRequire(m.minimized==1 && m.backClicks==1 && m.compactClicks==1 && !m.clicks,"independent original actions");
    m.canClose=true;
    m.closeAction.NotifyCanExecuteChanged();
    MixedRequire(red.IsEnabled() && !m.close.IsEnabled() && MixedLeft(),"original stays retired when close becomes available");
    MixedRequire(LightColor(red,0xff5f57),"command color restored");
    m.canClose=false;
    m.closeAction.NotifyCanExecuteChanged();
    MixedRequire(!red.IsEnabled() && yellow.IsEnabled() && MixedLeft(),"disabled close preserves minimize and layout");
    MixedRequire(LightColor(red,0x969696),"command changes back to gray");
    auto previous=red.Command();
    auto priorParameter=red.CommandParameter();
    m.caption.HorizontalAlignment(x::HorizontalAlignment::Center);
    MixedRequire(m.caption.Children().Size()==1 && !m.close.IsEnabled() && m.minimize.IsEnabled() &&
      m.close.Visibility()==x::Visibility::Visible && m.close.ReadLocalValue(c::Control::IsEnabledProperty())==
        x::DependencyProperty::UnsetValue(),"handoff returns unavailable close to the app");
    m.caption.HorizontalAlignment(x::HorizontalAlignment::Stretch);
    red=m.group.Children().GetAt(0).as<c::Button>();
    yellow=m.group.Children().GetAt(1).as<c::Button>();
    MixedRequire(!red.IsEnabled() && yellow.IsEnabled() && MixedLeft(),"reacquire during unavailable close");
    m.canClose=true;
    m.closeAction.NotifyCanExecuteChanged();
    previous.Execute(priorParameter);
    MixedRequire(red.IsEnabled() && !m.clicks && !m.close.IsEnabled(),"retired command stays inactive after remount");
    auto old=red.Command();
    auto parameter=red.CommandParameter();
    m.close.CommandParameter(winrt::box_value(22));
    old.Execute(parameter);
    m.caption.RequestedTheme(x::ElementTheme::Dark);
    m.caption.FlowDirection(x::FlowDirection::RightToLeft);
    MixedRequire(!red.Command() && !red.IsHitTestVisible() && !m.clicks && MixedLeft() &&
      m.group.Children().GetAt(1)==yellow,"parameter change retires only old red");
    InvokeDialog(m.group.Children().GetAt(0).as<c::Button>());
   } else if(stage==2) {
    MixedRequire(m.clicks==22 && m.minimized==1,"current command uses updated parameter once");
    auto old=red.Command();
    m.close.Command(m.minimizeAction);
    m.close.Command(m.closeAction);
    old.Execute(m.close.CommandParameter());
    MixedRequire(m.clicks==22 && m.minimized==1 && !red.Command() && MixedLeft(),"old command stays retired after swap back");
    m.binding.reset();
    m.acquired=false;
    MixedRequire(MixedOriginal() && m.close.Command()==m.closeAction && !yellow.Command(),"detach restores original command controls");
    InvokeDialog(m.close);
   } else {
    MixedRequire(m.clicks==44 && m.minimized==1,"mixed ICommand lifecycle");
    window.Close();
    return;
   }
  } else if(wcsstr(GetCommandLineW(),L"--mixed-interrupt")) {
   auto h=reinterpret_cast<HWND>(window.AppWindow().Id().Value);
   auto red=m.group.Children().GetAt(0).as<c::Button>();
   auto yellow=m.group.Children().GetAt(1).as<c::Button>();
   evidence<<"interrupt="<<stage<<" close="<<m.clicks<<" minimize="<<m.minimized
           <<" enabled="<<IsWindowEnabled(h)<<" reservations="<<m.reservations<<std::endl;
   if(stage==0) {
    MixedRequire(MixedLeft() && IsWindowEnabled(h),"mixed title ready");
    EnableWindow(h,FALSE);
    MixedRequire(!IsWindowEnabled(h),"native owner disabled");
    InvokeDialog(red);
   } else if(stage==1) {
    EnableWindow(h,TRUE);
    m.host.Translation({48,0,0});
    InvokeDialog(yellow);
   } else if(stage==2) {
    m.host.Translation({0,0,0});
    m.page.Scale({1.25f,1.25f,1});
    InvokeDialog(red);
   } else if(stage==3) {
    m.page.Scale({1,1,1});
    m.caption.Rotation(10);
    InvokeDialog(yellow);
   } else if(stage==4) {
    m.caption.Rotation(0);
    m.group.Translation({40,0,0});
    InvokeDialog(red);
   } else if(stage==5) {
    m.group.Translation({0,0,0});
    MixedRequire(!m.clicks && !m.minimized && m.reservations==1 && MixedLeft(),
                 "no disabled or transformed commands, same reservation");
    m.caption.FlowDirection(x::FlowDirection::RightToLeft);
    MixedRequire(MixedLeft(),"restored mirrored row at left");
    InvokeDialog(m.back);
    InvokeDialog(m.compactButton);
    InvokeDialog(red);
    InvokeDialog(yellow);
   } else {
    MixedRequire(m.clicks==1 && m.minimized==1 && m.backClicks==1 && m.compactClicks==1 &&
                 m.editor.Text()==L"kept input","only current inputs fire, other actions intact");
    m.page.Translation({36,0,0});
    MixedRequire(!m.binding->Refresh() && MixedOriginal(),"release transformed ancestor");
    m.page.Translation({0,0,0});
    MixedRequire(m.binding->Refresh() && MixedLeft(),"resume after ancestor returns");
    m.binding.reset();
    MixedRequire(m.ordered && m.reservations==4 && MixedOriginal(),"mixed interruptions");
    window.Close();
    return;
   }
  } else if(wcsstr(GetCommandLineW(),L"--pending-edit")) {
   auto red=m.group.Children().GetAt(0).as<c::Button>();
   if(stage==0) {
    MixedRequire(MixedLeft() && m.reservations==1,"first render after edited reservation");
    m.commands.Children().RemoveAtEnd();
    InvokeDialog(red);
    InvokeDialog(m.back);
   } else if(stage==1) {
    evidence<<"stale close="<<m.clicks<<" back="<<m.backClicks<<std::endl;
    MixedRequire(!m.clicks && m.backClicks==1 && m.rejectedEdit,"ignore old close and roll back edited reservation");
    MixedRequire(!m.binding->Refresh() && MixedOriginal(),"release detached command");
    m.commands.Children().Append(m.close);
    m.caption.FlowDirection(x::FlowDirection::RightToLeft);
    MixedRequire(m.binding->Refresh() && MixedLeft(),"reattach in mirrored row");
    InvokeDialog(red);
    InvokeDialog(m.compactButton);
   } else {
    m.binding.reset();
    MixedRequire(m.clicks==1 && m.compactClicks==1 && !m.minimized && m.ordered &&
     m.reservations==4 && MixedOriginal(),"mixed command handoff");
    window.Close();
    return;
   }
  } else if(stage==0) {
   MixedRequire(MixedLeft() && m.reservations==1 && m.group.Children().Size()==2,
     "first render at physical left, two commands only");
   if(wcsstr(GetCommandLineW(),L"--row-change")) {
    auto last=m.page.RowDefinitions().GetAt(2);
    auto second=m.page.RowDefinitions().GetAt(1);
    m.page.RowDefinitions().RemoveAtEnd();
    MixedRequire(m.binding->Refresh() && m.reservations==1,"body still below the title with two rows");
    m.page.RowDefinitions().RemoveAtEnd();
    MixedRequire(!m.binding->Refresh() && MixedOriginal() && m.reservations==2,
                 "body clamped to title releases input and both commands");
    m.caption.FlowDirection(x::FlowDirection::RightToLeft);
    m.page.RowDefinitions().Append(second);
    m.page.RowDefinitions().Append(last);
    MixedRequire(m.binding->Refresh() && MixedLeft() && m.reservations==3,"restore mirrored title and body");
    c::Grid::SetRow(m.editor,0);
    MixedRequire(MixedOriginal() && m.reservations==4,"body moved over title returns commands synchronously");
    c::Grid::SetRow(m.editor,2);
    MixedRequire(MixedLeft() && m.reservations==5 && m.editor.Text()==L"kept input","body moved back independently");
    m.binding.reset();
    MixedRequire(MixedOriginal() && m.ordered && m.reservations==6 && !m.clicks && !m.minimized,
                 "mixed rows lifecycle");
    PostMessageW(reinterpret_cast<HWND>(window.AppWindow().Id().Value),WM_CLOSE,0,0);
    return;
   }
   InvokeDialog(m.back);
   InvokeDialog(m.compactButton);
   InvokeDialog(m.group.Children().GetAt(1).as<c::Button>());
  } else if(stage==1) {
   CheckMixedHits(m.compactButton);
   MixedRequire(m.backClicks==1 && m.compactClicks==1 && m.minimized==1 && !m.clicks,
     "back, compact and minimize each reach their own handler");
   m.compactButton.Visibility(x::Visibility::Collapsed);
   m.expand.Visibility(x::Visibility::Visible);
   m.caption.FlowDirection(x::FlowDirection::RightToLeft);
   m.caption.RequestedTheme(x::ElementTheme::Dark);
   MixedRequire(MixedLeft() && m.reservations==1 && m.expand.ActualWidth()>0,
     "theme and mirror preserve modes, routing and same group");
   InvokeDialog(m.expand);
   InvokeDialog(m.group.Children().GetAt(0).as<c::Button>());
  } else if(stage==2) {
   CheckMixedHits(m.expand);
   MixedRequire(m.expandedClicks==1 && m.clicks==1 && m.minimized==1,"expand and close remain independent");
   m.close.Visibility(x::Visibility::Visible);
   m.minimize.IsEnabled(true);
   MixedRequire(MixedLeft() && m.reservations==1,"skin refresh keeps old commands suppressed");
   m.caption.HorizontalAlignment(x::HorizontalAlignment::Center);
   MixedRequire(MixedOriginal() && m.reservations==2,"centered title releases and restores both commands");
   m.caption.HorizontalAlignment(x::HorizontalAlignment::Stretch);
   m.caption.FlowDirection(x::FlowDirection::LeftToRight);
   MixedRequire(MixedLeft() && m.reservations==3,"return to full row and original direction");
   m.caption.Visibility(x::Visibility::Collapsed);
   MixedRequire(MixedOriginal() && m.reservations==4,"hidden title releases routing");
   m.caption.Visibility(x::Visibility::Visible);
   MixedRequire(MixedLeft() && m.reservations==5,"restored title reuses lights");
   m.binding.reset();
   MixedRequire(MixedOriginal() && m.ordered && m.reservations==6 &&
     m.expand.Visibility()==x::Visibility::Visible && m.compactButton.Visibility()==x::Visibility::Collapsed &&
     m.caption.Children().GetAt(0)==m.inner,"detach preserves latest mode, original structure and order");
   InvokeDialog(m.close);
  } else {
   MixedRequire(m.clicks==2 && m.minimized==1 && m.backClicks==1 && m.editor.Text()==L"kept input",
     "mixed actions lifecycle");
   window.Close();
   return;
  }
  winrt::check_bool(window.DispatcherQueue().TryEnqueue(DispatcherQueuePriority::Low,[this,stage]{ MixedStep(stage+1); }));
 } catch(winrt::hresult_error const& e) {
  evidence<<"FAIL stage="<<stage<<" hr="<<std::hex<<e.code().value<<" "<<winrt::to_string(e.message())<<std::endl;
  Exit();
 }
}
void StartMixedActions() {
 evidence.open("mixed-actions.log");
 evidence<<"initialize"<<std::endl;
 mixed=std::make_unique<MixedSample>();
 auto& m=*mixed;
 auto add=[](c::Grid const& grid,x::FrameworkElement const& item,int column) {
  c::Grid::SetColumn(item,column);
  grid.Children().Append(item);
 };
 evidence<<"host"<<std::endl;
 root=m.surface;
 m.host.Content(m.surface);
 m.surface.Children().Append(m.page);
 for(int i=0;i<3;++i) {
  c::RowDefinition def;
  def.Height({1,i==2 ? x::GridUnitType::Star : x::GridUnitType::Auto});
  m.page.RowDefinitions().Append(def);
  for(auto grid:{m.inner,m.commands}) {
   c::ColumnDefinition col;
   col.Width({1,grid==m.inner && i==1 ? x::GridUnitType::Star : x::GridUnitType::Auto});
   grid.ColumnDefinitions().Append(col);
  }
 }
 m.page.Children().Append(m.caption);
 m.caption.Children().Append(m.inner);
 add(m.inner,m.leading,0); add(m.inner,m.middle,1);
 add(m.inner,m.drag,1); add(m.inner,m.commands,2);
 m.commands.HorizontalAlignment(x::HorizontalAlignment::Right);
 m.drag.Background(x::Media::SolidColorBrush({0,0,0,0}));
 m.label.Text(L"Title"); m.indicator.Text(L"80%");
 m.indicator.HorizontalAlignment(x::HorizontalAlignment::Right);
 m.middle.Children().Append(m.label); m.middle.Children().Append(m.indicator);
 auto button=[&](c::Grid const& grid,c::Button const& key,int column,wchar_t const* text) {
  key.Content(winrt::box_value(winrt::hstring(text)));
  add(grid,key,column);
 };
 button(m.leading,m.back,0,L"Back");
 button(m.commands,m.compactButton,0,L"Compact");
 button(m.commands,m.expand,0,L"Expand");
 m.expand.Visibility(x::Visibility::Collapsed);
 button(m.commands,m.minimize,1,L"Minimize");
 button(m.commands,m.close,2,L"Close");
 if(m.commandMode) {
  m.canClose=false;
  m.closeAction=x::Input::XamlUICommand();
  m.minimizeAction=x::Input::XamlUICommand();
  m.closeAction.CanExecuteRequested([this](auto const&,auto const& args){args.CanExecute(mixed->canClose);});
  m.closeAction.ExecuteRequested([this](auto const&,auto const& args){mixed->clicks+=winrt::unbox_value<int>(args.Parameter());});
  m.minimizeAction.ExecuteRequested([this](auto const&,auto const&){++mixed->minimized;});
  m.close.CommandParameter(winrt::box_value(1));
  m.close.Command(m.closeAction);
  m.minimize.Command(m.minimizeAction);
 } else {
  m.close.Click([this](auto const&,auto const&){MixedInvoke(mixed->close);});
  m.minimize.Click([this](auto const&,auto const&){MixedInvoke(mixed->minimize);});
 }
 m.back.Click([this](auto const&,auto const&){++mixed->backClicks;});
 m.compactButton.Click([this](auto const&,auto const&){++mixed->compactClicks;});
 m.expand.Click([this](auto const&,auto const&){++mixed->expandedClicks;});
 c::Grid::SetRow(m.editor,2);
 m.editor.Text(L"kept input");
 m.page.Children().Append(m.editor);
 evidence<<"contents"<<std::endl;
 window.Content(m.host);
 window.SetTitleBar(m.drag);
 window.AppWindow().Presenter().as<winrt::Microsoft::UI::Windowing::OverlappedPresenter>().SetBorderAndTitleBar(true,false);
 evidence<<"presenter"<<std::endl;
 if(m.commandMode) {
  evidence<<"stock close enabled="<<m.close.IsEnabled()<<" unset="
          <<(m.close.ReadLocalValue(c::Control::IsEnabledProperty())==x::DependencyProperty::UnsetValue())
          <<" minimize="<<m.minimize.IsEnabled()<<std::endl;
  MixedRequire(!m.close.IsEnabled() && m.minimize.IsEnabled(),"initial close unavailable, minimize ready");
  m.close.IsEnabled(false);
  MixedRequire(!styler::mixed_title::Title::AttachCommands(window,m.caption,m.drag,m.commands,m.close,m.minimize) &&
    m.caption.Children().Size()==1 && !m.close.IsEnabled() && m.minimize.IsEnabled(),
    "explicit disabled control keeps the original row");
  m.close.ClearValue(c::Control::IsEnabledProperty());
  m.binding=styler::mixed_title::Title::AttachCommands(window,m.caption,m.drag,m.commands,m.close,m.minimize);
  m.acquired=bool(m.binding);
 } else {
  auto attach=[&] {
   return styler::mixed_title::Title::Attach(window,m.caption,m.drag,m.commands,m.close,m.minimize,
     {[this](c::Button const& source){MixedInvoke(source);},[this](bool take) {
       evidence<<"reserve "<<take<<std::endl;
       auto& sample=*mixed;
       sample.ordered &= sample.acquired!=take && sample.close.IsEnabled() && sample.minimize.IsEnabled() &&
         sample.caption.Children().Size()==(take ? 2u : 1u);
       if(take && !sample.allow) return false;
       ++sample.reservations;
       sample.acquired=take;
       if(take && sample.editOnAcquire) sample.commands.Children().RemoveAtEnd();
       return true;
     }});
  };
  MixedRequire(!attach() && MixedOriginal(),"routing refusal leaves original title intact");
  m.allow=true;
  m.page.Margin({100,0,0,0});
  MixedRequire(!attach() && MixedOriginal(),"reject inset ancestor");
  m.page.Margin({});
  m.close.IsHitTestVisible(false);
  MixedRequire(!attach() && MixedOriginal(),"do not expose an inactive close target");
  m.close.IsHitTestVisible(true);
  if(wcsstr(GetCommandLineW(),L"--pending-edit")) {
   m.editOnAcquire=true;
   auto invalid=attach();
   m.rejectedEdit=!invalid && MixedOriginal() && m.reservations==2 && m.ordered;
   evidence<<"rejected edit="<<m.rejectedEdit<<" reservations="<<m.reservations<<std::endl;
   invalid.reset();
   m.commands.Children().Append(m.close);
   m.editOnAcquire=false;
   m.reservations=0;
  }
  m.binding=attach();
 }
 MixedRequire(m.binding && m.acquired && m.ordered && !m.close.IsEnabled(),"acquire after insertion before activation");
 m.group=m.caption.Children().GetAt(1).as<c::StackPanel>();
 renderingToken=x::Media::CompositionTarget::Rendering([this](auto const&,auto const&){
   x::Media::CompositionTarget::Rendering(renderingToken);
   MixedStep(0);
 });
 window.Closed([](auto const&,auto const&){ x::Application::Current().Exit(); });
 window.Activate();
}
