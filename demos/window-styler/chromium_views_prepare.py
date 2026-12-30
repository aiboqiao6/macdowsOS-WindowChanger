"""Emit a reviewable git patch for a Chromium Windows Views source build.

No binary or source tree is modified. Run with a Chromium src/ checkout and
redirect stdout to a file, then use git apply --check before applying it.
"""
import argparse
import difflib
from hashlib import sha256
from pathlib import Path
import sys

FRAME = Path('chrome/browser/ui/views/frame')
VERSION = '150.0.7871.125'
SOURCES = {
    'browser_frame_view_win.h': 'bcddcc67cc23ec16c37ede0840e4408e40955c2a75f011b993e1269b550c11e9',
    'browser_frame_view_win.cc': 'a4f5b45477c066aae9a72d7810fdb06141eb4e35a23b5259b6ed1424bd5c5f1a',
    'browser_caption_button_container_win.cc': '6ea3f2b0887cbf065ba5f2f323d1d5d7b0c35f205ce287c754558f1d7e624238',
    'windows_caption_button.h': 'fb6bd570adf55db86d8fee7126c54300190667a85507bf9ea24b0d977d4268e2',
}


REVISIONS = {
    VERSION: SOURCES,
    '160.0.8195.45': {
        'browser_frame_view_win.h': '2fd58972abab7606a5dd83e9b1678e6504ba9432d9d8fe6d8df6efc419f89e14',
        'browser_frame_view_win.cc': 'd34d66baff5994594083f3ec57c9506e785dafd2847bd441fa7051dfabcb36bc',
        'browser_caption_button_container_win.cc': '5b4ed6654258484eacfa012ff2183df3fd067b444fb3a18bc557a1a817b8b5fe',
        'windows_caption_button.h': SOURCES['windows_caption_button.h'],
    },
}


def replace(source, old, new):
    if source.count(old) != 1:
        raise ValueError('Unexpected Views source: ' + old[:55])
    return source.replace(old, new)


# The factory constructs exactly one accessible command per role. The original
# glyph and rectangular hover background never acquire a paint or input path.
LAMP = '''class WindowChangerLight final : public WindowsCaptionButton {
 public:
  WindowChangerLight(PressedCallback callback, BrowserFrameViewWin* frame,
                     ViewID role, const std::u16string& name)
      : WindowsCaptionButton(std::move(callback), frame, role, name),
        role_(role),
        color_(role == VIEW_ID_CLOSE_BUTTON ? SkColorSetRGB(255, 95, 87)
               : role == VIEW_ID_MINIMIZE_BUTTON ? SkColorSetRGB(255, 189, 46)
                                                 : SkColorSetRGB(40, 200, 64)) {
    SetAnimateOnStateChange(false);
  }

  gfx::Size CalculatePreferredSize(const views::SizeBounds& space) const override {
    auto size = WindowsCaptionButton::CalculatePreferredSize(space);
    size.set_width(20);
    return size;
  }
  void OnPaintBackground(gfx::Canvas*) override {}
  void PaintButtonContents(gfx::Canvas* canvas) override {
    // A maximized window and its restore control have the same green face.
    const bool active = GetWidget() && GetWidget()->IsActive();
    const bool pressed = GetState() == STATE_PRESSED;
    const bool hot = GetState() == STATE_HOVERED || pressed;
    SkColor fill = active ? color_ : SkColorSetRGB(181, 181, 181);
    if (!GetEnabled()) {
      fill = SkColorSetRGB(150, 150, 150);
    } else if (pressed) {
      fill = SkColorSetRGB(SkColorGetR(fill) * 197 / 255,
                           SkColorGetG(fill) * 197 / 255,
                           SkColorGetB(fill) * 197 / 255);
    }
    gfx::Rect dot = GetLocalBounds();
    dot.ClampToCenteredSize(gfx::Size(12, 12));
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(fill);
    canvas->DrawRoundRect(dot, 6, flags);
    if (!GetEnabled() || !hot)
      return;
    const gfx::Point center = dot.CenterPoint();
    flags.setColor(SkColorSetRGB(76, 63, 49));
    flags.setStrokeWidth(1.35f);
    const auto line = [&](int x, int y) {
      canvas->DrawLine(gfx::Point(center.x() - x, center.y() - y),
                       gfx::Point(center.x() + x, center.y() + y), flags);
    };
    if (role_ == VIEW_ID_CLOSE_BUTTON) {
      line(3, 3);
      line(3, -3);
    } else {
      line(3, 0);
      if (role_ != VIEW_ID_MINIMIZE_BUTTON)
        line(0, 3);
    }
  }

 private:
  const ViewID role_;
  const SkColor color_;
};

'''


def container(s):
    # HTMAXBUTTON exposes native Snap and a double-click on HTCAPTION can
    # restore a window. Keep a disabled command in the client input path.
    s = replace(s, '''  } else if (HitTestCaptionButton(maximize_button_, point) ||
             HitTestCaptionButton(restore_button_, point)) {
    hit_test_result = HTMAXBUTTON;''', '''  } else if (HitTestCaptionButton(maximize_button_, point)) {
    hit_test_result = maximize_button_->GetEnabled() ? HTMAXBUTTON : HTCLIENT;
  } else if (HitTestCaptionButton(restore_button_, point)) {
    hit_test_result = restore_button_->GetEnabled() ? HTMAXBUTTON : HTCLIENT;''')
    for name, component in [('minimize', 'HTMINBUTTON'), ('close', 'HTCLOSE')]:
        s = replace(s, f'    hit_test_result = {component};',
                    f'    hit_test_result = {name}_button_->GetEnabled() ? {component} : HTCLIENT;')
    s = replace(s, '#include <memory>', '''#include <memory>

#include "base/i18n/rtl.h"
#include "cc/paint/paint_flags.h"
#include "ui/views/widget/widget.h"''')
    s = replace(s, 'namespace {\n', 'namespace {\n\n' + LAMP)
    s = replace(s, 'return std::make_unique<WindowsCaptionButton>(',
                'return std::make_unique<WindowChangerLight>(')
    s = replace(s, '  if (frame_view_->GetBrowserView()->AppUsesWindowControlsOverlay()) {',
                '''  {
    // FlexLayout owns all placement. Views mirrors the logical order in RTL.
    const bool rtl = base::i18n::IsRTL();
    layout->SetMainAxisAlignment(rtl ? views::LayoutAlignment::kEnd
                                    : views::LayoutAlignment::kStart);
    ReorderChildView(close_button_, 0);
    if (rtl) {
      ReorderChildView(minimize_button_, 0);
      ReorderChildView(maximize_button_, 0);
      ReorderChildView(restore_button_, 0);
    }
  }
  if (frame_view_->GetBrowserView()->AppUsesWindowControlsOverlay()) {''')
    s = replace(s, '  views::View::OnThemeChanged();', '''  views::View::OnThemeChanged();
  if (GetWidget()) {
    UpdateButtons();
  }''')
    s = replace(s, '  close_button_->SetState(views::Button::STATE_NORMAL);',
                '''  close_button_->SetState(views::Button::STATE_NORMAL);
  UpdateButtons();''')
    guard = '  if (!ShouldBrowserCustomDrawTitlebar(frame_view_->GetBrowserView())) {'
    if guard not in s:
        # Newer Views keeps the overlay interactive even in fullscreen.
        guard = '''  if (frame_view_->browser_widget()->IsFullscreen() &&
      !frame_view_->GetBrowserView()->IsWindowControlsOverlayEnabled()) {'''
        start = 'void BrowserCaptionButtonContainer::UpdateButtons() {'
        s = replace(s, start, start + '\n' + guard + '''
    minimize_button_->SetVisible(false);
    maximize_button_->SetVisible(false);
    restore_button_->SetVisible(false);
    close_button_->SetVisible(false);
    return;
  }''')
    else:
        s = replace(s, guard, '''  if (!ShouldBrowserCustomDrawTitlebar(frame_view_->GetBrowserView()) ||
      frame_view_->browser_widget()->IsFullscreen()) {''')
        guard = '      frame_view_->browser_widget()->IsFullscreen()) {'
    s = replace(s, guard, guard + '''
    minimize_button_->SetEnabled(false);
    maximize_button_->SetEnabled(false);
    restore_button_->SetEnabled(false);
    close_button_->SetEnabled(false);''')
    touch = '  const bool is_touch = ui::TouchUiController::Get()->touch_ui();'
    if touch in s:
        start = s.find('  // In touch mode,', s.index('void BrowserCaptionButtonContainer::UpdateButtons()'))
        i = s.index(touch)
        s = s[:start if 0 < start < i else i] + s[i + len(touch) + 1:]
    return replace(s, '''  restore_button_->SetEnabled(!is_touch);
  maximize_button_->SetEnabled(!is_touch || !is_maximized);''',
                   '''  close_button_->SetEnabled(true);
  minimize_button_->SetEnabled(minimize_button_->GetVisible());
  restore_button_->SetEnabled(restore_button_->GetVisible());
  maximize_button_->SetEnabled(maximize_button_->GetVisible());''')


def frame(s):
    s = replace(s, '#include "ui/gfx/canvas.h"', '''#include "base/i18n/rtl.h"
#include "ui/gfx/canvas.h"
#include "ui/views/layout/flex_layout.h"
#include "ui/views/view_class_properties.h"''')
    s = replace(s, '      AddChildView(std::make_unique<BrowserCaptionButtonContainer>(this));',
                '''      AddChildView(std::make_unique<BrowserCaptionButtonContainer>(this));
  {
    // In a popup the same icon and label follow the lights. Only the
    // label may shrink. Neither control is reconstructed on a theme switch.
    auto* row = caption_button_container_.get();
    if (window_icon_) {
      row->AddChildView(RemoveChildViewT(window_icon_));
      window_icon_->SetProperty(views::kCrossAxisAlignmentKey,
                                views::LayoutAlignment::kCenter);
      if (base::i18n::IsRTL()) {
        row->ReorderChildView(window_icon_, 0);
      }
    }
    if (window_title_) {
      row->AddChildView(RemoveChildViewT(window_title_));
      window_title_->SetProperty(views::kFlexBehaviorKey,
          views::FlexSpecification(views::MinimumFlexSizeRule::kScaleToZero));
      if (base::i18n::IsRTL()) {
        row->ReorderChildView(window_title_, 0);
      }
    }
  }''')
    modern = 'const bool is_fullscreen_with_overlay =' in s
    leading = 'bool BrowserFrameViewWin::CaptionButtonsOnLeadingEdge() const {'
    if modern:
        s = replace(s, leading + '\n  return false;', leading + '\n  return !base::i18n::IsRTL();')
        # Keep the upstream layout pass and mirror its logical origin.
        s = replace(s, '  caption_button_container_->SetBounds(width() - preferred_size.width(),',
                    '''  const int origin = CaptionButtonsOnLeadingEdge()
                         ? 0 : width() - preferred_size.width();
  caption_button_container_->SetBounds(origin,''')
    else:
        s = replace(s, 'bool BrowserFrameViewWin::CaptionButtonsOnLeadingEdge() const {',
                '''bool BrowserFrameViewWin::CaptionButtonsOnLeadingEdge() const {
  if (ShouldBrowserCustomDrawTitlebar(GetBrowserView())) {
    return !base::i18n::IsRTL();
  }''')
    # Both icon and label are now part of the single caption exclusion.
    start = s.index('      // In overlay mode, the icon is present but hidden.')
    s = s[:start] + s[s.index('    }\n  }\n  return params;', start):]
    if modern:
        start = s.index('  // See if we')
        end = s.index('  if (frame_component != HTNOWHERE)', start)
        tail = s.index('  // Then see if the point is within any', end)
        fallback = s.index('  // Fall back to the caption', tail)
        s = s[:start] + '''  if (caption_button_container_->GetVisible()) {
    const auto local = ConvertPointToTarget(parent(), caption_button_container_, point);
    if (caption_button_container_->HitTestPoint(local)) {
      if (window_icon_ && window_icon_->GetVisible() &&
          window_icon_->GetMirroredBounds().Contains(local)) {
        return HTSYSMENU;
      }
      const int hit = caption_button_container_->NonClientHitTest(local);
      return is_fullscreen_with_overlay && hit == HTCAPTION ? HTCLIENT : hit;
    }
  }
''' + s[end:tail] + '''  if (is_fullscreen_with_overlay) {
    return HTCLIENT;
  }

''' + s[fallback:]
    else:
        s = replace(s, '  if (frame_component != HTCLIENT && ShouldShowWindowIcon(TitlebarType::kAny)) {',
                '''  const bool custom_row = ShouldBrowserCustomDrawTitlebar(GetBrowserView());
  if (custom_row && caption_button_container_->GetVisible()) {
    const auto local = ConvertPointToTarget(parent(), caption_button_container_, point);
    if (caption_button_container_->HitTestPoint(local)) {
      if (window_icon_ && window_icon_->GetVisible() &&
          window_icon_->GetMirroredBounds().Contains(local)) {
        return HTSYSMENU;
      }
      return caption_button_container_->NonClientHitTest(local);
    }
  }
  if (!custom_row && frame_component != HTCLIENT &&
      ShouldShowWindowIcon(TitlebarType::kAny)) {''')
        s = replace(s, '  if (SUCCEEDED(DwmGetWindowAttribute(views::HWNDForWidget(browser_widget()),',
                '  if (!custom_row && SUCCEEDED(DwmGetWindowAttribute(views::HWNDForWidget(browser_widget()),')
    s = replace(s, '''  LayoutCaptionButtons();
  if (!GetBrowserView()->IsWindowControlsOverlayEnabled()) {
    LayoutTitleBar();
  }''', '''  LayoutTitleBar();
  caption_button_container_->UpdateButtons();
  LayoutCaptionButtons();''')
    if not modern:
        s = replace(s, '  caption_button_metrics_->OnDeviceScaleFactorChanged();',
                '''  caption_button_metrics_->OnDeviceScaleFactorChanged();
  InvalidateLayout();''')
    s = replace(s, '  caption_button_container_->OnWindowControlsOverlayEnabledChanged();',
                '''  caption_button_container_->OnWindowControlsOverlayEnabledChanged();
  InvalidateLayout();''')
    start = s.index('// Additional left margin in the title bar')
    s = s[:start] + s[s.index('constexpr int kIconTitleSpacing', start):]
    start = s.index('  const bool show_icon =', s.index('void BrowserFrameViewWin::LayoutTitleBar()'))
    end = s.index('void BrowserFrameViewWin::LayoutCaptionButtons()', start)
    s = s[:start] + '''  // Keep the same children across overlay, fullscreen and theme changes.
  const bool overlay = GetBrowserView()->IsWindowControlsOverlayEnabled();
  if (window_icon_) {
    window_icon_->SetVisible(!overlay && ShouldShowWindowIcon(TitlebarType::kCustom));
  }
  if (window_title_) {
    const bool visible = !overlay && ShouldShowWindowTitle(TitlebarType::kCustom);
    window_title_->SetVisible(visible);
    if (visible) {
      window_title_->SetText(GetBrowserView()->GetWindowTitle());
    }
  }
}

''' + s[end:]
    if modern:
        start = s.index('  if (ShouldShowWindowIcon(TitlebarType::kAny)) {')
        s = s[:start] + s[s.index('  min_size.SetToMax', start):]
        s = replace(s, '  return caption_button_container_->size().width();',
                    '  return caption_button_container_->GetMinimumSize().width();')
        s = replace(s, 'constexpr int kIconTitleSpacing = 5;\n', '')
    else:
        s = replace(s, '  if (ShouldShowWindowIcon(TitlebarType::kAny)) {',
                '''  if (!ShouldBrowserCustomDrawTitlebar(GetBrowserView()) &&
      ShouldShowWindowIcon(TitlebarType::kAny)) {''')
        s = replace(s, '  std::optional<int> system_caption_buttons_width;',
                '''  if (ShouldBrowserCustomDrawTitlebar(GetBrowserView())) {
    return caption_button_container_->GetMinimumSize().width();
  }
  std::optional<int> system_caption_buttons_width;''')
    return replace(s, '      caption_button_container_->GetPreferredSize();',
                   '      caption_button_container_->GetPreferredSize(views::SizeBounds(size()));')


def build_patch(src):
    changes = []
    originals = {name: (src / FRAME / name).read_text(encoding='utf8') for name in SOURCES}
    hashes = {name: sha256(body.encode()).hexdigest() for name, body in originals.items()}
    if hashes not in REVISIONS.values():
        raise ValueError('Unsupported or mixed Chromium sources. Expected ' + ' or '.join(REVISIONS))
    for name, original in originals.items():
        rel = (FRAME / name).as_posix()
        if name.endswith('.h'):
            continue
        transform = {'browser_frame_view_win.cc': frame,
                     'browser_caption_button_container_win.cc': container}
        output = transform[name](original)
        changes.extend(difflib.unified_diff(
            original.splitlines(keepends=True), output.splitlines(keepends=True),
            fromfile='a/' + rel, tofile='b/' + rel))
    return ''.join(changes)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('src', type=Path)
    parser.add_argument('--output', type=Path)
    args = parser.parse_args()
    patch = build_patch(args.src)
    if args.output:
        with args.output.open('x', encoding='utf8', newline='\n') as stream:
            stream.write(patch)
    else:
        sys.stdout.buffer.write(patch.encode('utf8'))

