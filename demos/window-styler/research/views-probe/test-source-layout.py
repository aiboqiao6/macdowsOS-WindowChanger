"""Compile exact patched Views ordering and state code against a tiny C++ contract.
Requires a matching source checkout and an MSVC developer command prompt.
This does not compile Chromium or drive an installed browser.
"""
import importlib
from pathlib import Path
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
mod = importlib.import_module('chromium_views_prepare')
src, out = map(Path, sys.argv[1:])
out = out.resolve()
out.mkdir(parents=True, exist_ok=True)
patch = mod.build_patch(src)
(out / 'layout.patch').write_bytes(patch.encode())
frame = mod.frame((src/mod.FRAME/'browser_frame_view_win.cc').read_text(encoding='utf8'))
row = mod.container((src/mod.FRAME/'browser_caption_button_container_win.cc').read_text(encoding='utf8'))
added = '\n'.join(l for l in patch.splitlines() if l.startswith('+'))
modern = 'const bool is_fullscreen_with_overlay =' in frame
removed = '\n'.join(l for l in patch.splitlines() if l.startswith('-'))
assert added.count('SetBounds(') == removed.count('SetBounds(') == int(modern)
for forbidden in ['SetBoundsRect(', 'GetWindowRect(', 'SetWindowPos(', 'PostDelayedTask(',
                  'SetTimer(', 'DrawCircle(', 'GetCursorPos(', 'SetPosition(']:
    assert forbidden not in added, forbidden
assert row.index('return std::make_unique<WindowChangerLight>')
assert 'make_unique<WindowsCaptionButton>' not in row
assert 'return HTSYSMENU;' in added
assert 'GetPreferredSize(views::SizeBounds(size()))' in frame
assert 'ClampToCenteredSize(gfx::Size(12, 12))' in row
assert 'GetWidget()->IsActive()' in row and 'STATE_HOVERED' in row
assert 'GetEnabled() || !hot' in row and 'line(3, -3)' in row
assert 'SetEnabled(!is_touch' not in row and '&& !is_touch' not in row
assert 'LayoutTitleBar();\n  caption_button_container_->UpdateButtons();\n  LayoutCaptionButtons();' in frame
if modern:
    assert 'const int origin = CaptionButtonsOnLeadingEdge()' in frame
    assert 'is_fullscreen_with_overlay && hit == HTCAPTION ? HTCLIENT : hit' in frame
    assert 'DwmGetWindowAttribute(' not in frame
else:
    assert 'caption_button_metrics_->OnDeviceScaleFactorChanged();\n  InvalidateLayout();' in frame
assert 'OnWindowControlsOverlayEnabledChanged();\n  InvalidateLayout();' in frame
assert 'UpdateButtonToolTipsForWindowControlsOverlay();' in row
assert 'is_win11_maximize ? HTMAXBUTTON : HTCLIENT' in row
assert 'GetIsWebAppType()' not in added
assert 'if (!browser_view->GetIsWebAppType() && supports_title_bar)' in frame
assert 'if (frame_view_->GetBrowserView()->AppUsesWindowControlsOverlay())' in row
assert 'size.set_width(20);' in row
assert 'row->AddChildView(RemoveChildViewT(window_title_))' in frame
for name in ('CloseWithReason', 'Minimize', 'Maximize', 'Restore'):
    assert row.count('&BrowserWidget::'+name+',') == 1
for proc in ('TabCloseButton', 'WebContents', 'TabStrip'):
    assert proc not in added


def block(text, anchor):
    start = text.index(anchor)
    pos = text.index('{', start)
    depth = 1
    for i in range(pos+1, len(text)):
        depth += (text[i] == '{') - (text[i] == '}')
        if depth == 0:
            return text[start:i+1]
    raise ValueError(anchor)


# Feed the upstream hit-test code synthetic Views targets, without screen positions.
hit = block(row, 'int BrowserCaptionButtonContainer::NonClientHitTest(')
hit = hit[hit.index('  int hit_test_result ='):]
hit = hit.replace('base::win::GetVersion() >= base::win::Version::WIN11', 'win11')
code = r'''
#include <algorithm>
#include <cassert>
#include <iostream>
#include <vector>
using namespace std;
namespace base::i18n { bool rtl; bool IsRTL(){return rtl;} }
namespace views {
enum class LayoutAlignment { kStart, kEnd, kCenter };
enum class MinimumFlexSizeRule { kScaleToZero };
constexpr int kCrossAxisAlignmentKey=1,kFlexBehaviorKey=2;
struct FlexSpecification { explicit FlexSpecification(MinimumFlexSizeRule){} };
struct FlexLayout {
 LayoutAlignment alignment = LayoutAlignment::kEnd;
 void SetMainAxisAlignment(LayoutAlignment a){alignment=a;}
};
}
namespace ui { struct TouchUiController {
 bool enabled = false;
 static TouchUiController* Get(){static TouchUiController instance; return &instance;}
 bool touch_ui(){return enabled;}
}; }
struct Control {
 char id;
 int text=0;
 void SetText(int t){text=t;}
 int property=0;
 template<typename T> void SetProperty(int key,T) { property=key; }
 bool visible = true;
 bool enabled = true;
 void SetEnabled(bool v){enabled=v;}
 bool GetEnabled() const {return enabled;}
 void SetVisible(bool v){visible=v;}
 bool GetVisible() const {return visible;}
};
struct Frame {
 bool overlay=false,web=false,caption=true,custom=true,fullscreen=false,min=true,max=true,zoom=false;
 Frame* GetBrowserView(){return this;}
 int revision=0;
 int GetWindowTitle(){return revision;}
 bool IsWindowControlsOverlayEnabled(){return overlay;}
 Frame* browser_widget(){return this;}
 bool IsFullscreen(){return fullscreen;}
 bool IsMaximized(){return zoom;}
 bool CanMinimize(){return min;}
 bool CanMaximize(){return max;}
};
bool ShouldBrowserCustomDrawTitlebar(Frame* f){return f->custom;}
enum { HTCAPTION, HTMINBUTTON, HTMAXBUTTON, HTCLOSE, HTCLIENT };
bool HitTestCaptionButton(Control* c, char id){return c->visible && c->id==id;}
struct Row {
 Frame* frame_view_;
 Control icon{'I'},title{'T'};
 Control *window_icon_=&icon,*window_title_=&title;
 struct Ptr{Row* owner; Row* get(){return owner;}} caption_button_container_{this};
 Control* RemoveChildViewT(Control* c){assert(c==&icon||c==&title);return c;}
 void AddChildView(Control* c){children.push_back(c);}
 Control mini{'Y'}, maxi{'G'}, restore{'R'}, close{'C'};
 Control *minimize_button_=&mini,*maximize_button_=&maxi,*restore_button_=&restore,*close_button_=&close;
 vector<Control*> children{&mini,&maxi,&restore,&close};
 views::FlexLayout flex;
 Frame* GetBrowserView() const {return frame_view_;}
 enum class TitlebarType{kCustom};
 bool ShouldShowWindowIcon(TitlebarType){return frame_view_->custom&&!frame_view_->fullscreen;}
 bool ShouldShowWindowTitle(TitlebarType){return frame_view_->custom&&!frame_view_->fullscreen;}
 void ReorderChildView(Control* c,int index){
   auto it=find(children.begin(),children.end(),c);assert(it!=children.end());
   children.erase(it);children.insert(children.begin()+index,c);
 }
 explicit Row(Frame* f):frame_view_(f){
   auto layout=&flex;
''' + block(row,'{\n    // FlexLayout owns') + '''
   if (f->web || !f->caption) window_title_=nullptr;
   if (!f->caption) window_icon_=nullptr;
''' + block(frame,'{\n    // In a popup') + '''
 }
''' + block(frame,'void BrowserFrameViewWin::LayoutTitleBar()').replace('BrowserFrameViewWin::','',1).replace('  TRACE_EVENT0("views.frame", "BrowserFrameViewWin::LayoutTitleBar");','') + '\n' + block(row,'void BrowserCaptionButtonContainer::UpdateButtons()').replace('BrowserCaptionButtonContainer::','') + '\n' + block(frame,'bool BrowserFrameViewWin::CaptionButtonsOnLeadingEdge()').replace('BrowserFrameViewWin::','') + r'''
 int hit(char point, bool win11) const {
''' + hit + r'''
 string order() {
   string s;
   for(auto* c:children) {
     if(c->visible) s+=c->id;
     else if(c!=&title && c!=&icon) assert(!c->enabled);
   }
   if(base::i18n::IsRTL())reverse(s.begin(),s.end());
   return s;
 }
};
int main(){
 constexpr bool modern = MODERN_VIEWS;
 int n=0, disabledChecks=0;
 for(bool rtl : {false,true}){
   base::i18n::rtl=rtl;
   // Tabbed (no frame label), popup (icon + title), app (BrowserView title).
   for(int type=0;type<3;type++){
     Frame f;f.web=type==2;f.caption=type!=0;
     Row r(&f);
     assert(r.icon.property==(f.caption?1:0) && r.title.property==(type==1?2:0));
     assert(r.flex.alignment==(rtl?views::LayoutAlignment::kEnd:views::LayoutAlignment::kStart));
     const auto children=r.children;
     const string suffix=type==0?"":type==1?"IT":"I";
     for(int i=0;i<(f.web?128:64);++i){
       f.min=i&1;f.max=i&2;f.zoom=i&4;f.fullscreen=i&8;f.custom=modern||bool(i&16);
       f.overlay=i&64;f.revision=i+1;
       bool touch=i&32;ui::TouchUiController::Get()->enabled=touch;
       r.LayoutTitleBar();r.UpdateButtons();
       const bool active=f.custom&&(!f.fullscreen||(modern&&f.overlay));
       assert(r.CaptionButtonsOnLeadingEdge()==(f.custom?!rtl:rtl));
       string expected=active?"C":"";
       if(active&&f.min)expected+="Y";
       if(active&&f.max)expected+=f.zoom?"R":"G";
       if(active&&!f.overlay)expected+=suffix;
       if(active&&type==1)assert(r.title.text==f.revision);
       assert(r.children==children && r.order()==expected);
       assert(r.restore.enabled==(active&&f.max&&f.zoom));
       assert(r.maxi.enabled==(active&&f.max&&!f.zoom));
       assert(r.mini.enabled==(active&&f.min));
       assert(r.close.enabled==active);
       for(bool win11:{false,true}){
         const bool client=f.overlay;
         const int zoomHit=client&&!win11?HTCLIENT:HTMAXBUTTON;
         assert(r.hit('C',win11)==(active?(client?HTCLIENT:HTCLOSE):HTCAPTION));
         assert(r.hit('Y',win11)==(active&&f.min?(client?HTCLIENT:HTMINBUTTON):HTCAPTION));
         assert(r.hit('R',win11)==(active&&f.max&&f.zoom?zoomHit:HTCAPTION));
         assert(r.hit('G',win11)==(active&&f.max&&!f.zoom?zoomHit:HTCAPTION));
         assert(r.hit('T',win11)==HTCAPTION);
         for(auto* control:{&r.close,&r.mini,&r.maxi,&r.restore}){
           if(!control->GetVisible())continue;
           const bool saved=control->GetEnabled();
           control->SetEnabled(false);
           assert(r.hit(control->id,win11)==HTCLIENT);
           control->SetEnabled(saved);
           ++disabledChecks;
         }
       }
       ++n;
     }
     f.overlay=f.zoom=f.fullscreen=false;f.custom=f.min=f.max=true;
     r.LayoutTitleBar();r.UpdateButtons();assert(r.order()=="CYG"+suffix);
     Row rebuilt(&f);rebuilt.LayoutTitleBar();rebuilt.UpdateButtons();
     assert(rebuilt.order()==r.order());
   }
 }
 cout<<"states="<<n<<" hit_checks="<<n*10<<" disabled_checks="<<disabledChecks
     <<" overlay_states=128 restored=6 rebuilt=6 failures=0\n";
}
'''
(out/'policy.cpp').write_text(code.replace('MODERN_VIEWS', str(modern).lower()),encoding='utf8')
subprocess.run(['cl.exe','/nologo','/EHsc','/std:c++20','/W4','/WX','policy.cpp'],cwd=out,check=True)
subprocess.run([out/'policy.exe'],cwd=out,check=True)

