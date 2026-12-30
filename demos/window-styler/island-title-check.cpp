#include <windows.h>
#include <CoreWindow.h>
#include <windows.ui.xaml.hosting.desktopwindowxamlsource.h>
#undef GetCurrentTime
#include "island-desktop-caption.h"
#include "island-drag-caption.h"
#include "adapter-api.h"
#include "core-presenter-session.h"
#include <winrt/Windows.UI.Xaml.Automation.Peers.h>
#include <winrt/Windows.UI.Xaml.Automation.Provider.h>
#include <winrt/Windows.UI.Xaml.Markup.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

using namespace styler::island;
using Change = winrt::Windows::Foundation::EventHandler<Value>;
struct Command : winrt::implements<Command, x::Input::ICommand> {
    winrt::event<Change> changed;
    bool available{true};
    int last{}, count{};
    winrt::event_token CanExecuteChanged(Change const &h) {
        return changed.add(h);
    }
    void CanExecuteChanged(winrt::event_token t) {
        changed.remove(t);
    }
    std::function<void()> onQuery;
    bool CanExecute(Value const &) {
        if (auto change = std::exchange(onQuery, {}))
            change();
        return available;
    }
    void Execute(Value const &value) {
        last = winrt::unbox_value<int>(value);
        ++count;
    }
};
void Require(bool condition, char const *phase) {
    if (!condition)
        throw std::runtime_error(phase);
    std::cout << "PASS " << phase << std::endl;
}
void Invoke(c::Button const &button) {
    x::Automation::Peers::ButtonAutomationPeer peer(button);
    peer.as<x::Automation::Provider::IInvokeProvider>().Invoke();
}
void InvokeRetired(c::Button const &button) {
    try {
        Invoke(button);
    } catch (winrt::hresult_error const &error) {
        // UIA_E_ELEMENTNOTENABLED is the documented refusal for a
        // retained peer whose button was disabled by Refresh.
        if (error.code() != HRESULT(0x80040200) || button.IsEnabled())
            throw;
        Require(!button.IsHitTestVisible(), "retired button disabled and excluded from hit testing");
    }
}
struct Sample {
    c::Grid root, row;
    c::StackPanel start, end;
    c::Button back, close, minimize, maximize;
    c::TextBox search;
    winrt::com_ptr<Command> action = winrt::make_self<Command>();
    std::shared_ptr<Title> binding;
    Sample(bool dialog) {
        c::RowDefinition top;
        top.Height({1, x::GridUnitType::Auto});
        root.RowDefinitions().Append(top);
        root.RowDefinitions().Append(c::RowDefinition());
        root.Children().Append(row);
        for (int i = 0; i < 3; ++i) {
            c::ColumnDefinition col;
            col.Width({1, i == 1 ? x::GridUnitType::Star : x::GridUnitType::Auto});
            row.ColumnDefinitions().Append(col);
        }
        start.Orientation(c::Orientation::Horizontal);
        end.Orientation(c::Orientation::Horizontal);
        back.Content(winrt::box_value(L"Back"));
        back.CommandParameter(winrt::box_value(4));
        back.Command(*action);
        start.Children().Append(back);
        row.Children().Append(start);
        search.Text(L"unchanged");
        c::Grid::SetColumn(search, 1);
        row.Children().Append(search);
        c::Grid::SetColumn(end, 2);
        row.Children().Append(end);
        auto add = [&](c::Button const &b, wchar_t const *name, int role) {
            b.Content(winrt::box_value(name));
            x::Automation::AutomationProperties::SetName(b, name);
            b.CommandParameter(winrt::box_value(role));
            b.Command(*action);
            end.Children().Append(b);
        };
        if (!dialog) {
            add(minimize, L"Minimize", 2);
            add(maximize, L"Maximize", 3);
        }
        add(close, L"Close", 1);
    }
    c::StackPanel Verify(bool rtl, int count) {
        root.UpdateLayout();
        auto slot = rtl ? end : start;
        auto children = slot.Children();
        auto group = children.GetAt(rtl ? children.Size() - 1 : 0).try_as<c::StackPanel>();
        Require(group && group.Children().Size() == static_cast<unsigned>(count) && !close.IsEnabled() &&
                    close.Visibility() == x::Visibility::Collapsed,
                "mounted and suppressed");
        auto bounds = [&](x::FrameworkElement const &control) {
            return control.TransformToVisual(root).TransformBounds(
                {0, 0, static_cast<float>(control.ActualWidth()), static_cast<float>(control.ActualHeight())});
        };
        auto lights = bounds(group);
        std::cout << "rtl=" << rtl << " left=" << lights.X << " width=" << lights.Width << " back=" << bounds(back).X
                  << " input=" << bounds(search).X << std::endl;
        Require(lights.Width > 0 && std::abs(lights.X) < .001f && lights.X + lights.Width <= bounds(back).X + 0.5 &&
                    lights.X + lights.Width <= bounds(search).X + 0.5 && back.IsEnabled() &&
                    search.Text() == L"unchanged",
                "physical left, navigation and input");
        return group;
    }
};
// Read the test host's prepared XAML. Preserve framework content and event
// identity while substituting local handlers for the source project's code.
struct DragHost {
    LRESULT hit{HTCLOSE};
    unsigned oldClicks{}, gestures{}, closes{}, zooms{};
    bool countZoom{}, frameDrag{};
    static LRESULT CALLBACK Proc(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR data) {
        auto &host = *reinterpret_cast<DragHost *>(data);
        if (id == 1) {
            if (msg == WM_NCHITTEST)
                return host.hit;
            if (msg == WM_NCPOINTERDOWN || msg == WM_NCPOINTERUPDATE || msg == WM_NCPOINTERUP) {
                auto hit = HIWORD(w);
                if (hit == HTCLOSE || hit == HTMAXBUTTON || hit == HTMINBUTTON)
                    ++host.oldClicks;
                else
                    ++host.gestures;
                return 0;
            }
            if (msg == WM_NCLBUTTONUP || msg == WM_NCLBUTTONDOWN || msg == WM_NCLBUTTONDBLCLK ||
                msg == WM_NCMOUSEMOVE || msg == WM_NCMOUSEHOVER ||
                (msg >= WM_NCRBUTTONDOWN && msg <= WM_NCMBUTTONDBLCLK) ||
                (msg >= WM_NCXBUTTONDOWN && msg <= WM_NCXBUTTONDBLCLK)) {
                if (msg >= WM_NCXBUTTONDOWN && msg <= WM_NCXBUTTONDBLCLK)
                    w = LOWORD(w);
                if (w == HTCLOSE || w == HTMAXBUTTON || w == HTMINBUTTON)
                    ++host.oldClicks;
                else
                    ++host.gestures;
                return 0;
            }
        } else if (host.frameDrag && msg == WM_NCHITTEST) {
            return HTCAPTION;
        } else if (msg == WM_SYSCOMMAND && (w & 0xfff0) == SC_MAXIMIZE && host.countZoom) {
            ++host.zooms;
            return 0;
        } else if (msg == WM_CLOSE) {
            ++host.closes;
            return 0; // cancel close in the original window
        }
        return DefSubclassProc(h, msg, w, l);
    }
};

void CheckPresenter(x::Hosting::DesktopWindowXamlSource const &source, HWND window, wchar_t const *path,
                    bool rowsOnly = false, bool nativeDrag = false) {
    std::ifstream in(std::filesystem::path(path), std::ios::binary);
    std::string xml((std::istreambuf_iterator<char>(in)), {});
    Require(!xml.empty(), "prepared XAML source");
    auto row = x::Markup::XamlReader::Load(winrt::to_hstring(xml)).as<c::Grid>();
    c::Grid root;
    c::RowDefinition top;
    top.Height({1, x::GridUnitType::Auto});
    root.RowDefinitions().Append(top);
    root.RowDefinitions().Append(c::RowDefinition());
    root.Children().Append(row);
    source.Content(root);
    Require(row.Children().Size() == 4, "loaded original grid");
    auto presenter = row.Children().GetAt(0).as<c::ContentPresenter>();
    auto drag = row.Children().GetAt(1).as<c::Border>();
    auto panel = row.Children().GetAt(2).as<c::StackPanel>();
    auto rule = row.Children().GetAt(3).as<c::Border>();
    auto minimize = panel.Children().GetAt(0).as<c::Button>();
    auto maximize = panel.Children().GetAt(1).as<c::Button>();
    auto close = panel.Children().GetAt(2).as<c::Button>();
    c::StackPanel tabs;
    tabs.Orientation(c::Orientation::Horizontal);
    c::TextBox input;
    c::Button add;
    add.Content(winrt::box_value(L"Add"));
    input.Text(L"untouched");
    tabs.Children().Append(add);
    tabs.Children().Append(input);
    presenter.Content(tabs);
    auto action = winrt::make_self<Command>();
    add.Command(*action);
    add.CommandParameter(winrt::box_value(4));
    auto native = source.as<IDesktopWindowXamlSourceNative2>();
    auto until = [&](auto done) {
        MSG message{};
        while (!done() && GetMessageW(&message, nullptr, 0, 0) > 0) {
            BOOL handled{};
            winrt::check_hresult(native->PreTranslateMessage(&message, &handled));
            if (!handled) {
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }
        }
    };
    bool acquired{}, accept{}, ordered{true};
    int transitions{}, clicks{}, navigation{};
    auto command = [&](c::Button const &original) {
        ++clicks;
        navigation = original == close ? 1 : original == minimize ? 2 : original == maximize ? 3 : 0;
    };
    for (auto const &b : {close, minimize, maximize})
        b.Click([&](auto const &sender, auto const &) { command(sender.template as<c::Button>()); });
    auto reserve = [&](bool acquire) {
        if (acquire) {
            ordered &= row.Children().Size() == 5 && close.IsEnabled() && close.Visibility() == x::Visibility::Visible;
            if (!accept)
                return false;
        } else
            ordered &= row.Children().Size() == 4 && close.IsEnabled();
        ordered &= acquire != acquired;
        ++transitions;
        acquired = acquire;
        return true;
    };
    auto attach = [&] { return Title::Attach(source, row, close, minimize, maximize, {command, reserve}); };
    auto unchanged = [&] {
        return !acquired && row.ColumnDefinitions().Size() == 3 && row.Children().Size() == 4 &&
               c::Grid::GetColumn(presenter) == 0 && c::Grid::GetColumn(drag) == 1 && c::Grid::GetColumn(panel) == 2 &&
               c::Grid::GetColumn(rule) == 1 && c::Grid::GetColumnSpan(rule) == 2 && close.IsEnabled() &&
               close.Visibility() == x::Visibility::Visible && input.Text() == L"untouched";
    };
    Require(row.ColumnDefinitions().Size() == 3, "original columns");
    if (nativeDrag) {
        DragHost host;
        for (auto const &b : {close, minimize, maximize}) {
            c::TextBlock label;
            label.Text(x::Automation::AutomationProperties::GetName(b));
            c::ToolTip tip;
            tip.Content(label);
            c::ToolTipService::SetToolTip(b, tip);
            x::Automation::AutomationProperties::SetName(b, L"");
        }
        HWND sibling = CreateWindowExW(WS_EX_LAYERED | WS_EX_NOREDIRECTIONBITMAP, L"STATIC", L"", WS_CHILD | WS_VISIBLE,
                                       0, 0, 0, 0, window, nullptr, GetModuleHandle(nullptr), nullptr);
        HWND bridge{};
        winrt::check_hresult(native->get_WindowHandle(&bridge));
        Require(sibling && SetWindowSubclass(sibling, DragHost::Proc, 1, DWORD_PTR(&host)) &&
                    SetWindowSubclass(window, DragHost::Proc, 2, DWORD_PTR(&host)),
                "native sibling and owner");
        auto dispatch = [&](c::Button const &original) {
            command(original);
            auto op = original == close      ? SC_CLOSE
                      : original == minimize ? SC_MINIMIZE
                      : IsZoomed(window)     ? SC_RESTORE
                                             : SC_MAXIMIZE;
            PostMessageW(window, WM_SYSCOMMAND, op, 0);
        };
        auto connect = [&](HWND sink) {
            return DragCaption::Attach(source, sink, row, close, minimize, maximize, dispatch);
        };
        auto hit = [&](LRESULT role) {
            host.hit = role;
            return SendMessageW(sibling, WM_NCHITTEST, 0, 0);
        };
        Require(!connect(bridge) && !connect(window) && unchanged(), "reject content bridge and frame");
        auto lease = connect(sibling);
        Require(lease && !IsWindowVisible(window) && !connect(sibling) && hit(HTCLOSE) == HTCAPTION,
                "one native route before show");
        auto titleObject = [&] {
            winrt::com_ptr<IAccessible> title;
            winrt::check_hresult(AccessibleObjectFromWindow(window, DWORD(OBJID_TITLEBAR), IID_IAccessible, title.put_void()));
            return title;
        };
        auto childCount = [](IAccessible *a) {
            long count = -1;
            winrt::check_hresult(a->get_accChildCount(&count));
            return count;
        };
        auto held = titleObject();
        Require(childCount(held.get()) == 0, "drag frame suppresses legacy title commands");
        const auto hasBorder = [&] { return GetPropW(window, styler::DwmCaption::borderKey) != nullptr; };
        const bool routed = hasBorder();
        if (routed) {
            COLORREF requested = RGB(31, 49, 72), actual{};
            Require(SUCCEEDED(
                        styler::DwmCaption::SetAttribute(window, DWMWA_BORDER_COLOR, &requested, sizeof(requested))) &&
                        styler::DwmCaption::Requested(window, actual) && actual == requested &&
                        !GetPropW(sibling, styler::DwmCaption::borderKey),
                    "drag title routes DWM writes on the frame only");
            std::cout << "DWM drag frame acquired before show" << std::endl;
        }
        auto group = row.Children().GetAt(4).as<c::StackPanel>();
        auto light = [&](unsigned i) { return group.Children().GetAt(i).as<c::Button>(); };
        Require(x::Automation::AutomationProperties::GetName(light(0)) == close.Name() &&
                    x::Automation::AutomationProperties::GetName(light(1)) == minimize.Name() &&
                    x::Automation::AutomationProperties::GetName(light(2)) == maximize.Name(),
                "native tooltip labels");
        bool drawn{}, ready{};
        auto token = x::Media::CompositionTarget::Rendering([&](auto const &, auto const &) {
            if (drawn)
                return;
            drawn = true;
            ready = group.TransformToVisual(root).TransformPoint({}).X == 0 && group.ActualWidth() > 0 &&
                    panel.ActualWidth() == 0 && !close.IsEnabled() && !maximize.IsEnabled() && !minimize.IsEnabled() &&
                    close.Visibility() == x::Visibility::Collapsed &&
                    maximize.Visibility() == x::Visibility::Collapsed &&
                    minimize.Visibility() == x::Visibility::Collapsed && presenter.Content() == tabs;
        });
        ShowWindow(window, SW_SHOWNOACTIVATE);
        until([&] { return drawn; });
        x::Media::CompositionTarget::Rendering(token);
        Require(ready, "first XAML render starts at left with all originals retired");
        for (auto role : {HTCLOSE, HTMAXBUTTON, HTMINBUTTON}) {
            Require(hit(role) == HTCAPTION, "old button now a drag hit");
            for (auto msg : {WM_NCLBUTTONUP, WM_NCLBUTTONDOWN, WM_NCMOUSEMOVE, WM_NCLBUTTONDBLCLK, WM_NCMOUSEHOVER,
                             WM_NCRBUTTONDOWN, WM_NCRBUTTONUP, WM_NCRBUTTONDBLCLK, WM_NCMBUTTONDOWN, WM_NCMBUTTONUP,
                             WM_NCMBUTTONDBLCLK})
                SendMessageW(sibling, msg, role, 0);
            for (auto msg : {WM_NCXBUTTONDOWN, WM_NCXBUTTONUP, WM_NCXBUTTONDBLCLK})
                SendMessageW(sibling, msg, MAKEWPARAM(role, XBUTTON1), 0);
        }
        SendMessageW(sibling, WM_NCLBUTTONDOWN, HTCAPTION, 0);
        SendMessageW(sibling, WM_NCLBUTTONDBLCLK, HTCAPTION, 0);
        SendMessageW(sibling, WM_NCRBUTTONUP, HTCAPTION, 0);
        SendMessageW(sibling, WM_NCLBUTTONDOWN, HTTOP, 0);
        SendMessageW(sibling, WM_NCXBUTTONUP, MAKEWPARAM(HTCLIENT, XBUTTON2), 0);
        Require(host.oldClicks == 0 && host.gestures == 5 && hit(HTTOP) == HTTOP && hit(HTCLIENT) == HTCLIENT,
                "stale actions blocked, drag, double click, menu and resize preserved");
        Invoke(add);
        until([&] { return action->count > 0; });
        Require(action->last == 4 && !clicks && input.Text() == L"untouched", "original tab command and input");
        Invoke(light(2));
        until([&] { return IsZoomed(window); });
        Require(navigation == 3 && clicks == 1, "original maximize");
        Invoke(light(2));
        until([&] { return !IsZoomed(window); });
        Require(navigation == 3 && clicks == 2, "original restore");
        Invoke(light(1));
        until([&] { return IsIconic(window); });
        Require(navigation == 2 && clicks == 3, "original minimize");
        ShowWindow(window, SW_RESTORE);
        Invoke(light(0));
        until([&] { return host.closes != 0; });
        Require(navigation == 1 && clicks == 4 && host.closes == 1 && IsWindow(window), "host cancels close");
        row.Visibility(x::Visibility::Collapsed);
        Require(unchanged() && !hasBorder() && hit(HTCLOSE) == HTCLOSE, "fullscreen yields native routing");
        Require(childCount(titleObject().get()) == 5 && childCount(held.get()) == 0, "fullscreen returns original title");
        row.Visibility(x::Visibility::Visible);
        Require(!close.IsEnabled() && hasBorder() == routed && hit(HTCLOSE) == HTCAPTION,
                "return reacquires native routing");
        Require(childCount(titleObject().get()) == 0, "reacquire retires native title");
        lease.reset();
        Require(childCount(titleObject().get()) == 5 && childCount(held.get()) == 0, "detach keeps old title inert");
        SendMessageW(sibling, WM_NCLBUTTONUP, HTCLOSE, 0);
        SendMessageW(sibling, WM_NCRBUTTONUP, HTMAXBUTTON, 0);
        Require(unchanged() && hit(HTMAXBUTTON) == HTMAXBUTTON && host.oldClicks == 2,
                "detach restores original clicks and layout");
        lease = connect(sibling);
        Require(lease && DestroyWindow(sibling) && !hasBorder() && unchanged(),
                "destroying the drag window restores the XAML buttons");
        RemoveWindowSubclass(window, DragHost::Proc, 2);
        return;
    }
    if (!rowsOnly)
        Require(!attach() && unchanged(), "routing refusal restores columns and original controls");
    accept = true;
    c::Button help;
    bool handoffRejected = true;
    if (!rowsOnly) {
        int releases{};
        auto broken = Title::Attach(source, row, close, minimize, maximize, {command, [&](bool take) {
                                                                                 if (take)
                                                                                     panel.Children().Append(help);
                                                                                 else
                                                                                     ++releases;
                                                                                 return true;
                                                                             }});
        handoffRejected = !broken && releases == 1 && unchanged() && help.IsEnabled();
        std::cout << "interrupted handoff acquired=" << bool(broken) << " released=" << releases << std::endl;
        broken.reset();
        Require(!attach() && unchanged() && help.IsEnabled(), "unrelated command remains intact");
        panel.Children().RemoveAtEnd();
    }
    auto binding = attach();
    Require(binding && acquired && ordered && !IsWindowVisible(window), "reserve after insert before show");
    auto group = row.Children().GetAt(4).as<c::StackPanel>();
    auto check = [&] {
        auto bounds = [&](x::FrameworkElement const &e) {
            return e.TransformToVisual(root).TransformBounds(
                {0, 0, static_cast<float>(e.ActualWidth()), static_cast<float>(e.ActualHeight())});
        };
        auto lights = bounds(group);
        std::cout << "left=" << lights.X << " lights=" << lights.Width << " height=" << lights.Height
                  << " tabs=" << bounds(presenter).X << " drag=" << bounds(drag).Width << std::endl;
        return acquired && std::abs(lights.X) < .001f && lights.Width > 0 &&
               bounds(presenter).X >= lights.Width - .5f && bounds(drag).X >= lights.Width - .5f &&
               bounds(drag).Width >= drag.MinWidth() && lights.Height == close.Height() && !close.IsEnabled() &&
               !maximize.IsEnabled() && !minimize.IsEnabled() && close.Visibility() == x::Visibility::Collapsed &&
               panel.ActualWidth() == 0 && input.Text() == L"untouched" && presenter.Content() == tabs;
    };
    bool rendered{}, ready{};
    auto token = x::Media::CompositionTarget::Rendering([&](auto const &, auto const &) {
        if (!rendered)
            ready = check();
        rendered = true;
    });
    ShowWindow(window, SW_SHOWNOACTIVATE);
    until([&] { return rendered; });
    x::Media::CompositionTarget::Rendering(token);
    Require(ready, "first render and zero original width");
    if (rowsOnly) {
        c::Button body;
        c::Grid::SetRow(body, 1);
        root.Children().Append(body);
        binding->Refresh();
        Require(acquired && transitions == 1, "adding a separate body retains native input");
        auto last = root.RowDefinitions().GetAt(1);
        root.RowDefinitions().RemoveAt(1);
        binding->Refresh();
        root.UpdateLayout();
        Require(unchanged() && transitions == 2 && ordered && body.IsEnabled(),
                "removed body row restores original columns and native input");
        row.FlowDirection(x::FlowDirection::RightToLeft);
        root.RowDefinitions().Append(last);
        binding->Refresh();
        root.UpdateLayout();
        Require(check() && transitions == 3 && ordered && row.Children().GetAt(4) == group &&
                    c::Grid::GetRow(body) == 1,
                "mirrored title recovers with the same group and separate body");
        binding.reset();
        Require(unchanged() && transitions == 4 && ordered && !clicks, "release restored title exactly once");
        return;
    }
    auto viewWidth = root.XamlRoot().Size().Width;
    Require(viewWidth > 0, "island viewport initialized");
    root.Width(viewWidth);
    root.UpdateLayout();
    Require(check() && transitions == 1, "host-sized root");
    {
        auto child = CreateWindowExW(0, L"STATIC", L"Owned title check", WS_POPUP, 0, 0, 580, 230, window, nullptr,
                                     GetModuleHandle(nullptr), nullptr);
        winrt::check_bool(child != nullptr);
        x::Hosting::DesktopWindowXamlSource childSource;
        auto childNative = childSource.as<IDesktopWindowXamlSourceNative>();
        winrt::check_hresult(childNative->AttachToWindow(child));
        HWND bridge{};
        winrt::check_hresult(childNative->get_WindowHandle(&bridge));
        SetWindowPos(bridge, nullptr, 0, 0, 580, 230, SWP_NOZORDER | SWP_SHOWWINDOW);
        Sample dialog(true);
        childSource.Content(dialog.root);
        dialog.binding = Title::Attach(childSource, dialog.row, dialog.close);
        Require(GetWindow(child, GW_OWNER) == window && !IsWindowVisible(child) && dialog.binding &&
                    !dialog.close.IsEnabled() && acquired,
                "owned island close-only before show");
        bool childDrawn{}, childReady{};
        auto first = x::Media::CompositionTarget::Rendering([&](auto const &, auto const &) {
            if (!childDrawn)
                childReady = dialog.start.Children().Size() == 2 &&
                             dialog.start.Children().GetAt(0).as<x::FrameworkElement>().ActualWidth() > 0 &&
                             dialog.close.Visibility() == x::Visibility::Collapsed && acquired;
            childDrawn = true;
        });
        ShowWindow(child, SW_SHOWNOACTIVATE);
        until([&] { return childDrawn; });
        x::Media::CompositionTarget::Rendering(first);
        Require(childReady, "owned island first render");
        auto red = dialog.Verify(false, 1).Children().GetAt(0).as<c::Button>();
        EnableWindow(window, FALSE);
        Invoke(group.Children().GetAt(0).as<c::Button>());
        Invoke(red);
        until([&] { return dialog.action->count != 0; });
        EnableWindow(window, TRUE);
        Require(!clicks && transitions == 1 && check(), "disabled presenter rejects close while child stays active");
        Require(dialog.action->last == 1 && dialog.action->count == 1 && clicks == 0,
                "owned close invokes only the child command");
        dialog.binding.reset();
        childSource.Close();
        DestroyWindow(child);
        Require(!IsWindow(child) && IsWindowVisible(window) && check() && transitions == 1,
                "parent survives independent island teardown");
    }
    for (int i = 0; i < 3; ++i) {
        Invoke(group.Children().GetAt(i).as<c::Button>());
        until([&] { return clicks > i; });
        Require(clicks == i + 1 && navigation == i + 1, "exact original click routing");
    }
    Invoke(add);
    until([&] { return action->count > 0; });
    Require(action->count == 1 && action->last == 4, "title content action preserved");
    row.FlowDirection(x::FlowDirection::RightToLeft);
    root.UpdateLayout();
    Require(check() && transitions == 1, "mirrored grid without releasing native routing");
    row.FlowDirection(x::FlowDirection::LeftToRight);
    root.UpdateLayout();
    Require(check() && transitions == 1, "restore direction without rebuilding tabs");
    auto replaceAt = [&](uint32_t column) {
        c::ColumnDefinition middle;
        middle.Width({1, x::GridUnitType::Star});
        row.ColumnDefinitions().SetAt(column, middle);
        binding->Refresh();
        return middle;
    };
    auto replaced = replaceAt(2);
    root.UpdateLayout();
    Require(check() && transitions == 1, "column replacement keeps live routing and original tabs");
    replaced.MaxWidth(120);
    Require(unchanged() && transitions == 2, "replacement constraint releases routing once");
    replaced.ClearValue(c::ColumnDefinition::MaxWidthProperty());
    root.UpdateLayout();
    Require(check() && transitions == 3, "replacement column recovers physical edge and routing");
    panel.Visibility(x::Visibility::Collapsed);
    Require(unchanged() && transitions == 4, "fullscreen restores routing");
    panel.Visibility(x::Visibility::Visible);
    root.UpdateLayout();
    Require(check() && transitions == 5, "leave fullscreen");
    row.HorizontalAlignment(x::HorizontalAlignment::Center);
    Require(unchanged(), "centered layout withdraws");
    row.HorizontalAlignment(x::HorizontalAlignment::Stretch);
    root.UpdateLayout();
    Require(check(), "recover full width");
    row.Padding({90, 0, 0, 0});
    Require(unchanged(), "inset title restores original controls");
    row.Padding({});
    root.UpdateLayout();
    Require(check(), "unpad restores left edge");
    auto previous = close;
    auto stale = group.Children().GetAt(0).as<c::Button>();
    close = c::Button();
    close.Height(40);
    x::Automation::AutomationProperties::SetName(close, L"New close");
    close.Click([&](auto const &sender, auto const &) { command(sender.template as<c::Button>()); });
    panel.Children().SetAt(2, close);
    // Delayed refresh: the replacement is already in the stack when
    // automation invokes a light from the previous group.
    int pending{};
    auto ticket = stale.Click([&](auto const &, auto const &) { ++pending; });
    const int delivered = clicks;
    Invoke(stale);
    until([&] { return pending == 1; });
    stale.Click(ticket);
    std::cout << "pending events=" << pending << " forwarded=" << clicks - delivered << std::endl;
    Require(clicks == delivered && acquired && close.IsEnabled() && input.Text() == L"untouched",
            "pending activation ignored until new caption is bound");
    Require(handoffRejected, "interrupted handoff preserves original actions and releases once");
    Require(binding->Rebind(row, close, minimize, maximize) && previous.IsEnabled() &&
                previous.Visibility() == x::Visibility::Visible && acquired && transitions == 9,
            "button swap restores detached close and retains native routing");
    group = row.Children().GetAt(4).as<c::StackPanel>();
    previous.Height(55);
    root.UpdateLayout();
    Require(check(), "old button no longer changes title");
    Invoke(stale);
    Invoke(group.Children().GetAt(0).as<c::Button>());
    until([&] { return navigation == 1; });
    Require(clicks == 4, "retired light inert and new close invoked once");
    auto oldRow = row;
    auto oldPanel = panel;
    auto oldClose = close;
    row = x::Markup::XamlReader::Load(winrt::to_hstring(xml)).as<c::Grid>();
    presenter = row.Children().GetAt(0).as<c::ContentPresenter>();
    drag = row.Children().GetAt(1).as<c::Border>();
    panel = row.Children().GetAt(2).as<c::StackPanel>();
    rule = row.Children().GetAt(3).as<c::Border>();
    close = panel.Children().GetAt(2).as<c::Button>();
    close.Click([&](auto const &sender, auto const &) { command(sender.template as<c::Button>()); });
    panel.Children().RemoveAt(0);
    panel.Children().RemoveAt(0);
    row.FlowDirection(x::FlowDirection::RightToLeft);
    root.Children().SetAt(0, row);
    Require(binding->Rebind(row, close) && oldRow.ColumnDefinitions().Size() == 3 && oldRow.Children().Size() == 4 &&
                c::Grid::GetColumn(oldPanel) == 2 && oldClose.IsEnabled() && minimize.IsEnabled() &&
                maximize.IsEnabled() && transitions == 9,
            "new mirrored close-only template keeps native routing and restores old tree");
    group = row.Children().GetAt(4).as<c::StackPanel>();
    rendered = ready = false;
    token = x::Media::CompositionTarget::Rendering([&](auto const &, auto const &) {
        if (rendered)
            return;
        rendered = true;
        ready = group.Children().Size() == 1 && group.ActualWidth() > 0 &&
                group.TransformToVisual(root).TransformPoint({}).X == 0 && panel.ActualWidth() == 0 &&
                !close.IsEnabled() && close.Visibility() == x::Visibility::Collapsed && acquired;
    });
    until([&] { return rendered; });
    x::Media::CompositionTarget::Rendering(token);
    Require(ready, "replacement first render at physical left");
    panel.Children().Append(help);
    Require(!binding->Rebind(row, close) && help.IsEnabled() && transitions == 10,
            "mixed replacement restores native routing exactly once");
    binding.reset();
    Require(unchanged() && ordered && transitions == 10, "release and exact column restoration");
    Invoke(close);
    until([&] { return clicks > 4; });
    Require(clicks == 5 && navigation == 1, "original close handler after release");
    source.Content(nullptr);
}

void RenderFrame(x::Hosting::DesktopWindowXamlSource const &source, HWND window, c::Grid const &root,
                 bool reveal = true) {
    auto native = source.as<IDesktopWindowXamlSourceNative2>();
    bool rendered{};
    auto token = x::Media::CompositionTarget::Rendering([&](auto const &, auto const &) { rendered = true; });
    if (reveal && !IsWindowVisible(window))
        ShowWindow(window, SW_SHOWNOACTIVATE);
    root.InvalidateMeasure();
    MSG message{};
    while (!rendered && GetMessageW(&message, nullptr, 0, 0) > 0) {
        BOOL handled{};
        winrt::check_hresult(native->PreTranslateMessage(&message, &handled));
        if (!handled) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
    }
    x::Media::CompositionTarget::Rendering(token);
    Require(rendered, "first XAML rendering following title edit");
}

// Exercise the ApplicationFrame contract with a real XAML root and a
// cooperative frame owner. No access to a running packaged application.
void CheckFramePresenter(x::Hosting::DesktopWindowXamlSource const &source, HWND window, bool owned, bool permission,
                         bool coreTest = false, bool sessionTest = false, bool initialFrame = false,
                         bool commandMode = false, bool compactMode = false, bool layers = false) {
    struct Template {
        c::Grid root, title;
        c::ContentPresenter presenter;
        c::Border drag;
        c::StackPanel commands;
        c::Button back, close, minimize, maximize;
        Template(bool compact, bool mirror) {
            c::RowDefinition top;
            top.Height({1, x::GridUnitType::Auto});
            root.RowDefinitions().Append(top);
            root.RowDefinitions().Append(c::RowDefinition());
            root.Children().Append(title);
            title.Height(38);
            if (mirror)
                title.FlowDirection(x::FlowDirection::RightToLeft);
            for (int i = 0; i < 3; ++i) {
                c::ColumnDefinition col;
                col.Width({1, i == 1 ? x::GridUnitType::Star : x::GridUnitType::Auto});
                title.ColumnDefinitions().Append(col);
            }
            presenter.Content(back);
            back.Content(winrt::box_value(L"Back"));
            c::Grid::SetColumn(drag, 1);
            c::Grid::SetColumn(commands, 2);
            commands.Orientation(c::Orientation::Horizontal);
            title.Children().Append(presenter);
            title.Children().Append(drag);
            title.Children().Append(commands);
            if (!compact) {
                commands.Children().Append(minimize);
                commands.Children().Append(maximize);
            }
            commands.Children().Append(close);
            x::Automation::AutomationProperties::SetName(close, L"Close");
            x::Automation::AutomationProperties::SetName(minimize, L"Minimize");
            x::Automation::AutomationProperties::SetName(maximize, L"Maximize");
        }
    };
    Template first(owned, false), next(true, true);
    auto current = &first;
    c::Page page;
    if (coreTest) {
        auto host = x::Window::Current();
        auto core = host.CoreWindow();
        HWND child{};
        winrt::check_hresult(core.as<ICoreWindowInterop>()->get_WindowHandle(&child));
        Require(child && GetWindowThreadProcessId(child, nullptr) == GetCurrentThreadId() && !core.Visible(),
                "real hidden CoreWindow belongs to test thread");
        // Size only the isolated test surface. The binding uses the XAML row.
        Require(!!SetWindowPos(child, nullptr, 0, 0, 850, 360, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE),
                "test viewport");
        auto pump = [] {
            auto stop = GetTickCount64() + 130;
            while (GetTickCount64() < stop) {
                MSG m{};
                while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE))
                    DispatchMessageW(&m);
                MsgWaitForMultipleObjects(0, nullptr, FALSE, 10, QS_ALLINPUT);
            }
        };
        bool held = false;
        int changes{}, close{}, size{};
        CaptionEvents events{[&](c::Button const &original) {
                                 if (original == current->close)
                                     ++close;
                                 else if (original == current->maximize || original == current->minimize)
                                     ++size;
                             },
                             [&](bool reserve) {
                                 ++changes;
                                 held = reserve;
                                 return true;
                             },
                             [](size_t) { return true; }};
        auto verify = [&] { return held; };
        x::UIElement content = first.root;
        if (owned) {
            page.Content(first.root);
            content = page;
        }
        c::Frame startup{nullptr};
        if (initialFrame) {
            startup = c::Frame();
            startup.Content(page);
            content = startup;
        }
        if (sessionTest) {
            using Session = CorePresenterSession;
            using Result = Session::Result;
            auto names = [](Template &t) {
                t.close.Name(L"CloseButton");
                t.minimize.Name(L"MinimizeButton");
                t.maximize.Name(L"MaximizeButton");
            };
            names(first);
            names(next);
            if (compactMode) {
                auto action = winrt::make_self<Command>();
                auto back = winrt::make_self<Command>();
                auto prepare = [&](Template &t, bool surface) {
                    t.title.ColumnDefinitions().RemoveAt(0);
                    t.title.Children().RemoveAt(1);
                    c::Grid::SetColumn(t.commands, 1);
                    if (surface) {
                        t.drag.ClearValue(c::Grid::ColumnProperty());
                        t.title.Children().InsertAt(0, t.drag);
                    }
                    t.back.CommandParameter(winrt::box_value(10));
                    t.back.Command(*back);
                    if (commandMode) {
                        int id = 0;
                        for (auto const &b : {t.close, t.minimize, t.maximize}) {
                            b.CommandParameter(winrt::box_value(++id));
                            b.Command(*action);
                        }
                    }
                };
                prepare(first, !owned);
                prepare(next, owned);
                if (layers) {
                    c::Border rule;
                    rule.Height(1);
                    rule.VerticalAlignment(x::VerticalAlignment::Bottom);
                    rule.IsHitTestVisible(false);
                    c::Grid::SetColumnSpan(rule, 2);
                    first.title.Children().Append(rule);
                    Session view(events, verify);
                    Require(view.SetContent(content) == Result::Lights,
                            "noninteractive rule and drag behind presenter");
                    host.Activate();
                    pump();
                    auto safe = [&] {
                        return !held && !view.ActiveLight(first.close) &&
                               first.close.Visibility() == x::Visibility::Visible &&
                               first.title.ColumnDefinitions().Size() == 2;
                    };
                    c::Canvas::SetZIndex(first.drag, 1);
                    view.Refresh();
                    Require(safe(), "raised drag surface releases original controls");
                    c::Canvas::SetZIndex(first.drag, 0);
                    view.Refresh();
                    pump();
                    Require(held && view.ActiveLight(first.close), "drag order recovers");
                    rule.IsHitTestVisible(true);
                    view.Refresh();
                    Require(safe(), "interactive separator releases original controls");
                    Require(view.Commit([&] {
                        rule.IsHitTestVisible(false);
                        first.drag.Child(c::Button());
                    }) == Result::Native &&
                                safe(),
                            "business control inside drag surface stays native");
                    Require(view.Commit([&] {
                        first.drag.Child(nullptr);
                        first.title.Children().RemoveAt(0);
                        first.title.Children().Append(first.drag);
                    }) == Result::Native &&
                                safe(),
                            "equal z-order respects child order");
                    Require(view.Commit([&] { c::Canvas::SetZIndex(first.drag, -1); }) == Result::Lights,
                            "explicit background z-order supported");
                    view.Close();
                    Require(safe(), "layered title handback");
                    host.Content(nullptr);
                    pump();
                    return;
                }
                auto star = first.title.ColumnDefinitions().GetAt(0);
                auto automatic = first.title.ColumnDefinitions().GetAt(1);
                c::TextBox edit;
                edit.Text(L"Kept");
                c::Grid::SetRow(edit, 1);
                first.root.Children().Append(edit);
                auto routing = commandMode ? CaptionEvents{{}, events.reserve, {}} : events;
                Session view(routing, verify);
                Require(view.SetContent(content) == Result::Lights && held && changes == 1 &&
                            first.close.Visibility() == x::Visibility::Collapsed && !view.ActiveLight(first.close),
                        "two-column header installed before activation");
                int writes{};
                Require(view.Commit([&] {
                    ++writes;
                    first.title.FlowDirection(x::FlowDirection::RightToLeft);
                    first.title.RequestedTheme(x::ElementTheme::Dark);
                }) == Result::Lights &&
                            writes == 1 && changes == 1 && held && !view.ActiveLight(first.close) &&
                            first.close.Visibility() == x::Visibility::Collapsed,
                        "hidden template commit keeps reservation with no active commands");
                Require(view.SetContent(next.root) == Result::Rejected && !next.root.XamlRoot(),
                        "hidden refresh cannot exchange the root");
                int renders{}, leaked{};
                auto token = x::Media::CompositionTarget::Rendering([&](auto const &, auto const &) {
                    ++renders;
                    if (first.close.Visibility() != x::Visibility::Collapsed ||
                        first.title.ColumnDefinitions().Size() != 3)
                        ++leaked;
                });
                host.Activate();
                pump();
                x::Media::CompositionTarget::Rendering(token);
                Require(renders && !leaked, "first rendering never exposed original buttons");
                auto red = view.ActiveLight(first.close);
                Require(red && red.ActualWidth() == 20 && styler::island::XamlLight::Dot(red).ActualWidth() == 12 &&
                            c::Grid::GetColumn(first.commands) == 1 && first.presenter.Content() == first.back &&
                            first.title.ColumnDefinitions().GetAt(0) == star &&
                            first.title.ColumnDefinitions().GetAt(1) == automatic,
                        "mirrored edge with original star and auto columns");
                auto left = [](c::Button const &b, c::Grid const &g) {
                    if (!b)
                        return false;
                    auto bounds =
                        b.TransformToVisual(g).TransformBounds({0, 0, float(b.ActualWidth()), float(b.ActualHeight())});
                    std::cout << "red left=" << bounds.X << " width=" << bounds.Width << std::endl;
                    return std::abs(bounds.X - 8) < 1 && std::abs(bounds.Width - 20) < 1;
                };
                Require(left(red, first.root), "compact red hit target at physical left");
                Invoke(first.back);
                Invoke(red);
                pump();
                Require(back->count == 1 && back->last == 10 &&
                            (commandMode ? action->count == 1 && action->last == 1 : close == 1),
                        "business and vetoed close commands stay separate");
                if (!owned) {
                    auto yellow = view.ActiveLight(first.minimize), green = view.ActiveLight(first.maximize);
                    Require(yellow && green, "three compact commands");
                    Invoke(yellow);
                    Invoke(green);
                    pump();
                    Require(commandMode ? action->count == 3 && action->last == 3 : size == 2,
                            "minimize and restore dispatch");
                }
                first.title.FlowDirection(x::FlowDirection::LeftToRight);
                first.title.RequestedTheme(x::ElementTheme::Light);
                view.Refresh();
                pump();
                Require(left(view.ActiveLight(first.close), first.root) && c::Grid::GetColumn(first.commands) == 2 &&
                            edit.Text() == L"Kept" && changes == 1,
                        "live orientation and theme preserve input");
                Require(view.Commit([&] {
                    first.commands.Children().Clear();
                    first.commands.Children().Append(first.close);
                    first.commands.Children().Append(first.maximize);
                }) == Result::Lights &&
                            changes == 1,
                        "compact two-key rebuild");
                pump();
                Require(!view.ActiveLight(first.minimize) && view.ActiveLight(first.maximize) &&
                            first.close.Visibility() == x::Visibility::Collapsed,
                        "close and maximize only");
                int before = action->count + close;
                Invoke(red);
                pump();
                Require(action->count + close == before, "retired peer cannot dispatch");
                core.IsInputEnabled(false);
                Require(!view.ActiveLight(first.close), "input revoked synchronously");
                core.IsInputEnabled(true);
                c::Page nested;
                c::UserControl wrapper;
                wrapper.Content(next.root);
                nested.Content(wrapper);
                current = &next;
                Require(view.SetContent(nested) == Result::Lights && held && changes == 1 &&
                            first.title.ColumnDefinitions().Size() == 2 &&
                            first.title.ColumnDefinitions().GetAt(0) == star &&
                            first.title.ColumnDefinitions().GetAt(1) == automatic &&
                            c::Grid::GetColumn(first.commands) == 1 && first.close.IsEnabled() &&
                            first.close.Visibility() == x::Visibility::Visible &&
                            first.presenter.ReadLocalValue(c::Grid::ColumnProperty()) ==
                                x::DependencyProperty::UnsetValue(),
                        "page swap restores original cells and keeps the reservation");
                pump();
                auto only = view.ActiveLight(next.close);
                Require(only && left(only, next.root) && !view.ActiveLight(next.maximize), "single-key nested tool");
                Invoke(only);
                pump();
                Require(action->count + close == before + 1, "new route dispatches exactly once");
                c::Button business;
                Require(view.Commit([&] { next.commands.Children().Append(business); }) == Result::Native && !held &&
                            changes == 2 && next.close.IsEnabled() && business.IsEnabled(),
                        "unknown action retains native layout");
                Require(view.Commit([&] { next.commands.Children().RemoveAtEnd(); }) == Result::Lights && held &&
                            changes == 3,
                        "known command row recovers");
                view.Close();
                view.Close();
                Require(!held && changes == 4 && next.close.IsEnabled() && next.title.ColumnDefinitions().Size() == 2 &&
                            next.close.Visibility() == x::Visibility::Visible,
                        "compact handback is idempotent");
                host.Content(nullptr);
                pump();
                return;
            }
            if (commandMode) {
                auto action = winrt::make_self<Command>();
                auto zoom = winrt::make_self<Command>();
                auto assign = [](c::Button const &button, auto const &command, int id) {
                    button.CommandParameter(winrt::box_value(id));
                    button.Command(*command);
                };
                if (permission)
                    zoom->available = false;
                assign(first.close, action, 1);
                assign(first.minimize, action, 2);
                assign(first.maximize, zoom, 3);
                assign(next.close, action, 4);
                Session view({{}, events.reserve, {}}, verify);
                if (permission) {
                    Require(view.SetContent(content) == Result::Lights && held, "initially unavailable command binds");
                    host.Activate();
                    pump();
                    Require(!view.ActiveLight(first.maximize) && view.ActiveLight(first.close),
                            "disabled zoom leaves close available");
                    zoom->available = true;
                    zoom->changed(*zoom, nullptr);
                    pump();
                    auto green = view.ActiveLight(first.maximize);
                    Require(green && !first.maximize.IsEnabled(), "enable only replacement");
                    Invoke(green);
                    pump();
                    Require(zoom->count == 1 && zoom->last == 3, "single zoom after first enable");
                    auto retiring = winrt::make_self<Command>();
                    retiring->onQuery = [&] { view.Close(); };
                    first.maximize.Command(*retiring);
                    pump();
                    Require(!held && !green.Command() && changes == 2 && first.maximize.IsEnabled() &&
                                first.maximize.Visibility() == x::Visibility::Visible &&
                                first.maximize.ReadLocalValue(c::Control::IsEnabledProperty()) ==
                                    x::DependencyProperty::UnsetValue(),
                            "reentrant close restores initial unset permission");
                    host.Content(nullptr);
                    pump();
                    return;
                }
                Require(view.SetContent(content) == Result::Lights && held && changes == 1 && !core.Visible() &&
                            !view.ActiveLight(first.close),
                        "command mode before first frame");
                host.Activate();
                pump();
                auto red = view.ActiveLight(first.close);
                Require(red && red.ActualWidth() == 20 && styler::island::XamlLight::Dot(red).ActualWidth() == 12 &&
                            first.presenter.Content() == first.back,
                        "original presenter and command geometry");
                Invoke(red);
                pump();
                Require(action->count == 1 && action->last == 1, "one dispatch with original parameter");
                if (!owned) {
                    auto yellow = view.ActiveLight(first.minimize);
                    auto green = view.ActiveLight(first.maximize);
                    Require(yellow && green, "independent minimize and zoom");
                    Invoke(yellow);
                    pump();
                    Require(action->count == 2 && action->last == 2, "shared target distinct parameter");
                    zoom->available = false;
                    zoom->changed(*zoom, nullptr);
                    pump();
                    Require(!view.ActiveLight(first.maximize) && view.ActiveLight(first.close),
                            "CanExecute disables only zoom");
                    zoom->available = true;
                    zoom->changed(*zoom, nullptr);
                    pump();
                    Invoke(view.ActiveLight(first.maximize));
                    pump();
                    Require(zoom->count == 1 && zoom->last == 3, "CanExecute restored");
                }
                int prior = action->count;
                auto stale = red.Command();
                first.close.CommandParameter(winrt::box_value(9));
                stale.Execute(winrt::box_value(1));
                Require(!red.Command() && action->count == prior, "retired parameter cannot execute");
                auto replacement = view.ActiveLight(first.close);
                Require(replacement && replacement != red, "parameter renews only its light");
                auto original = replacement.Command();
                core.IsInputEnabled(false);
                original.Execute(replacement.CommandParameter());
                Require(action->count == prior, "input disabled");
                core.IsInputEnabled(true);
                c::UserControl inner, outer;
                inner.Content(next.root);
                outer.Content(inner);
                c::Page nested;
                nested.Content(outer);
                c::Frame frame;
                frame.Content(nested);
                Require(view.SetContent(frame) == Result::Lights && changes == 1 && first.close.IsEnabled() &&
                            !replacement.Command(),
                        "Frame Page nested controls retain reservation");
                pump();
                auto childRed = view.ActiveLight(next.close);
                Require(childRed && !view.ActiveLight(first.close) && next.presenter.Content() == next.back,
                        "mirrored close-only command");
                Invoke(childRed);
                pump();
                Require(action->count == prior + 1 && action->last == 4, "nested command identity");
                auto newAction = winrt::make_self<Command>();
                next.close.Command(*newAction);
                pump();
                auto latest = view.ActiveLight(next.close);
                Require(latest && latest != childRed && !childRed.Command(), "new target retires previous peer");
                newAction->onQuery = [&] { next.close.CommandParameter(winrt::box_value(5)); };
                auto pending = latest.Command();
                pending.Execute(latest.CommandParameter());
                Require(!newAction->count && !latest.Command(), "reentrant permission change cancels old dispatch");
                next.title.RequestedTheme(x::ElementTheme::Dark);
                view.Refresh();
                pump();
                Invoke(view.ActiveLight(next.close));
                pump();
                Require(newAction->count == 1 && newAction->last == 5, "refreshed target and parameter");
                Template mixed(false, false);
                names(mixed);
                assign(mixed.close, action, 6);
                Require(view.Commit([&] { inner.Content(mixed.root); }) == Result::Native && !held && changes == 2 &&
                            mixed.close.IsEnabled() && next.close.IsEnabled(),
                        "mixed handler page stays native");
                view.Close();
                host.Content(nullptr);
                pump();
                return;
            }
            Session view(events, verify);
            Require(view.SetContent(content) == Result::Lights && held && !core.Visible() && changes == 1,
                    "automatic role discovery before activation");
            Require(view.SetContent(next.root) == Result::Rejected && !next.root.XamlRoot(),
                    "no second hidden assignment");
            host.Activate();
            pump();
            auto red = view.ActiveLight(first.close);
            Require(red && red.ActualWidth() == 20 && first.presenter.Content() == first.back,
                    "first page commands and back");
            Invoke(red);
            pump();
            Require(close == 1, "initial page command");
            c::UserControl wrapper;
            wrapper.Content(next.root);
            current = &next;
            auto result = view.SetContent(wrapper);
            Require(result == Result::Lights && held && changes == 1 && first.close.IsEnabled() &&
                        first.close.Visibility() == x::Visibility::Visible,
                    "UserControl swap retains reservation");
            next.title.RequestedTheme(x::ElementTheme::Dark);
            view.Refresh();
            pump();
            auto second = view.ActiveLight(next.close);
            Require(second && second != red && second.ActualWidth() == 20 && !view.ActiveLight(first.close),
                    "mirrored second page");
            Invoke(red);
            Invoke(second);
            pump();
            Require(close == 2, "stale peer after whole page swap");
            Template pair(false, false);
            names(pair);
            pair.commands.Children().RemoveAt(0);
            current = &pair;
            int commits{};
            Require(view.Commit([&] {
                ++commits;
                wrapper.Content(pair.root);
                Require(view.Commit([&] { ++commits; }) == Result::Rejected, "nested assignment rejected");
            }) == Result::Lights &&
                        held && changes == 1 && commits == 1,
                    "two-action template commit");
            pump();
            auto green = view.ActiveLight(pair.maximize);
            Require(green && !view.ActiveLight(pair.minimize) && pair.presenter.Content() == pair.back,
                    "original role identity, no minimize");
            Invoke(green);
            Invoke(second);
            pump();
            Require(size == 1 && close == 2, "old page cannot target new commands");
            core.IsInputEnabled(false);
            Invoke(green);
            pump();
            Require(size == 1 && !view.ActiveLight(pair.close), "input revoked");
            core.IsInputEnabled(true);
            Template unknown(false, false);
            names(unknown);
            unknown.minimize.Name(L"OtherButton");
            Require(view.SetContent(unknown.root) == Result::Native && !held && changes == 2 &&
                        unknown.close.IsEnabled() && unknown.close.Visibility() == x::Visibility::Visible,
                    "unknown role keeps native and business controls");
            pump();
            Template finalPage(false, true);
            names(finalPage);
            current = &finalPage;
            c::Page replacement;
            replacement.Content(finalPage.root);
            Require(view.SetContent(replacement) == Result::Lights && held && changes == 3,
                    "reacquire on compatible Page");
            pump();
            auto last = view.ActiveLight(finalPage.close);
            Require(last && view.ActiveLight(finalPage.minimize) && view.ActiveLight(finalPage.maximize),
                    "all actions restored");
            c::Frame frame;
            c::Page framed;
            Template tool(true, false);
            names(tool);
            framed.Content(tool.root);
            frame.Content(framed);
            current = &tool;
            auto frameResult = view.SetContent(frame);
            Require(frameResult == Result::Lights && held && changes == 3, "frame page reserved before first layout");
            pump();
            last = view.ActiveLight(tool.close);
            Require(last && !view.ActiveLight(finalPage.close), "frame isolated from previous page");
            Template editor(false, true);
            names(editor);
            current = &editor;
            c::Page edit;
            edit.Content(editor.root);
            Require(view.Commit([&] { frame.Content(edit); }) == Result::Lights && held && changes == 3,
                    "frame content changed once");
            pump();
            auto editRed = view.ActiveLight(editor.close);
            Require(editRed && !view.ActiveLight(tool.close), "frame navigation invalidates previous page");
            Invoke(last);
            Invoke(editRed);
            pump();
            Require(close == 3, "only active frame route invoked");
            last = editRed;
            host.Content(c::Grid());
            pump();
            Require(view.SetContent(c::Grid()) == Result::Rejected && !view.ActiveLight(editor.close),
                    "external replacement cannot be overwritten");
            view.Refresh();
            view.Close();
            view.Close();
            InvokeRetired(last);
            pump();
            Require(!held && changes == 4 && close == 3 && editor.close.IsEnabled() && finalPage.close.IsEnabled(),
                    "idempotent handback after external replacement");
            if (initialFrame) {
                Session empty(events, verify);
                Require(empty.AttachCurrent() == Result::Native && changes == 4 && !held,
                        "no reservation on unrelated live content");
                empty.Close();
                host.Content(frame);
                pump();
                Session live(events, verify);
                Require(live.AttachCurrent() == Result::Lights && changes == 5 && held && !editor.close.IsEnabled() &&
                            editor.close.Visibility() == x::Visibility::Collapsed,
                        "active frame retires its original commands on late attachment");
                pump();
                auto active = live.ActiveLight(editor.close);
                Require(active && active != last, "late attachment creates a fresh command");
                Invoke(active);
                pump();
                live.Close();
                Require(!held && changes == 6 && close == 4 && editor.close.IsEnabled() &&
                            editor.close.Visibility() == x::Visibility::Visible && frame.Content() == edit,
                        "active frame restores the same page and button");
            }
            host.Content(nullptr);
            pump();
            return;
        }
        auto binding = Title::AttachCorePresenter(first.title, first.close, owned ? nullptr : first.minimize,
                                                  owned ? nullptr : first.maximize, events, verify, content);
        Require(binding && held && !core.Visible() && !first.close.IsEnabled() && !binding->ActiveLight(first.close),
                "core commit before reveal, no hidden input");
        Template duplicate(true, false);
        Require(!Title::AttachCorePresenter(duplicate.title, duplicate.close, nullptr, nullptr, events, verify,
                                            duplicate.root) &&
                    !duplicate.root.XamlRoot() && changes == 1 && held,
                "reject detached second tree before activation");
        host.Activate();
        pump();
        Require(core.Visible() && core.IsInputEnabled() && first.root.IsLoaded(), "live core input and loaded root");
        auto red = binding->ActiveLight(first.close);
        Require(red && red.ActualWidth() == 20 && styler::island::XamlLight::Dot(red).ActualWidth() == 12,
                "core first layout uses standard slots");
        Invoke(red);
        if (!owned) {
            Invoke(binding->ActiveLight(first.minimize));
            Invoke(binding->ActiveLight(first.maximize));
        }
        pump();
        Require(close == 1 && size == (owned ? 0 : 2), "core commands isolated by role");
        core.IsInputEnabled(false);
        Require(!binding->ActiveLight(first.close), "CoreWindow input revoked");
        Invoke(red);
        pump();
        Require(close == 1, "blocked old automation action");
        core.IsInputEnabled(true);
        next.root.Children().Clear();
        first.root.Children().SetAt(0, next.title);
        current = &next;
        Require(binding->Rebind(next.title, next.close) && changes == 1, "same core mirrored rebind");
        next.title.RequestedTheme(x::ElementTheme::Dark);
        binding->Refresh();
        pump();
        Require(!Title::AttachCorePresenter(first.title, first.close, nullptr, nullptr, events, verify, first.root) &&
                    changes == 1,
                "reject second initial assignment");
        Invoke(red);
        auto fresh = binding->ActiveLight(next.close);
        Require(fresh && fresh != red && next.presenter.Content() == next.back, "new close and original back retained");
        Invoke(fresh);
        pump();
        Require(close == 2 && changes == 1, "retired core peer inert");
        // A detached element can retain the old XamlRoot object. Verify the
        // root's actual content as well before allowing a pending command.
        host.Content(c::Grid());
        pump();
        Require(!binding->ActiveLight(next.close), "new CoreWindow content revokes old input");
        Invoke(fresh);
        pump();
        Require(close == 2, "replaced content ignores retained automation peer");
        binding->Refresh();
        Require(!held && changes == 2 && next.close.IsEnabled(), "refresh returns retired core controls");
        binding->Close();
        Require(!held && changes == 2 && next.close.IsEnabled(), "core frame released once");
        host.Content(nullptr);
        pump();
        return;
    }
    if (owned) {
        page.Content(first.root);
        source.Content(page);
    } else
        source.Content(first.root);
    const auto native = GetWindowLongW(window, GWL_STYLE);
    int changes{}, closes{}, backs{}, sizes{};
    bool confirm{}, input = true;
    auto reserve = [&](bool take) {
        ++changes;
        auto style = GetWindowLongW(window, GWL_STYLE);
        SetWindowLongW(window, GWL_STYLE, (style & ~WS_CAPTION) | (take ? WS_BORDER : WS_CAPTION));
        return !!SetWindowPos(window, nullptr, 0, 0, 0, 0,
                              SWP_FRAMECHANGED | SWP_NOSIZE | SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    };
    auto verify = [&] { return confirm && !(GetWindowLongW(window, GWL_STYLE) & WS_DLGFRAME); };
    auto invoke = [&](c::Button const &original) {
        if (original == current->close)
            ++closes;
        if (original == current->minimize || original == current->maximize)
            ++sizes;
    };
    if (permission) {
        if (!owned)
            first.commands.Children().RemoveAt(0); // close + maximize
        first.close.IsEnabled(false);
        bool allowed = true;
        confirm = true;
        auto connect = [&] {
            return Title::AttachFramePresenter(
                first.title.XamlRoot(), first.title, first.close, nullptr, owned ? nullptr : first.maximize,
                {{invoke, reserve, [&](size_t role) { return role != 0 || allowed; }}, verify, [&] { return input; }});
        };
        Require(!connect() && !changes && !first.close.IsEnabled(), "conflicting permission keeps original frame");
        allowed = false;
        auto binding = connect();
        Require(binding && changes == 1 && verify() && !IsWindowVisible(window),
                "disabled close keeps leading slot before show");
        auto color = [](c::Button const &key) {
            auto ellipse = styler::island::XamlLight::Dot(key);
            Require(key.ActualWidth() == 20 && ellipse.ActualWidth() == 12 && ellipse.ActualHeight() == 12,
                    "unchanged 20 DIP slot and 12 DIP circle");
            auto value = ellipse.Fill().as<x::Media::SolidColorBrush>().Color();
            std::cout << "lamp rgb " << int(value.R) << "," << int(value.G) << "," << int(value.B)
                      << " enabled=" << key.IsEnabled() << "\n";
            return (value.R << 16) | (value.G << 8) | value.B;
        };
        // Inactive desktop fixtures must keep enabled commands clickable.
        auto enabledColor = [&](c::Button const &key, int rgb) {
            return key && key.IsEnabled() &&
                   color(key) == (GetForegroundWindow() == window ? rgb : 0xb5b5b5);
        };
        auto redOf = [](c::Grid const &row) {
            auto parts = row.Children();
            return parts.GetAt(parts.Size() - 1).as<c::StackPanel>().Children().GetAt(0).as<c::Button>();
        };
        RenderFrame(source, window, first.root);
        auto disabled = redOf(first.title);
        Require(!disabled.IsEnabled() && color(disabled) == 0x969696 && !binding->ActiveLight(first.close),
                "explicitly disabled red is gray and cannot run");
        if (!owned) {
            auto green = binding->ActiveLight(first.maximize);
            Require(enabledColor(green, 0x28c840), "compact green unaffected by disabled red");
            Invoke(green);
            RenderFrame(source, window, first.root);
            Require(sizes == 1, "independent maximize command");
        }
        allowed = true;
        binding->RefreshCommands();
        RenderFrame(source, window, first.root);
        auto red = binding->ActiveLight(first.close);
        Require(red != disabled && enabledColor(red, 0xff5f57), "new enabled red replaces disabled peer");
        Invoke(red);
        RenderFrame(source, window, first.root);
        Require(closes == 1, "authorized close");
        allowed = false;
        binding->RefreshCommands();
        RenderFrame(source, window, first.root);
        Require(!red.IsEnabled() && color(red) == 0x969696 && changes == 1, "same slot turns gray without handback");
        current = &next;
        next.close.IsEnabled(false);
        if (owned)
            page.Content(next.root);
        else {
            next.commands.Children().InsertAt(0, next.minimize);
            source.Content(next.root);
        }
        Require(binding->Rebind(next.title, next.close, owned ? nullptr : next.minimize) && changes == 1 &&
                    !first.close.IsEnabled() && first.close.Visibility() == x::Visibility::Visible,
                "mirrored rebind preserves local disabled state and frame lease");
        next.title.RequestedTheme(x::ElementTheme::Dark);
        binding->Refresh();
        RenderFrame(source, window, next.root);
        Require(color(redOf(next.title)) == 0x969696 && next.presenter.Content() == next.back,
                "disabled gray and back presenter survive theme");
        if (!owned)
            Require(enabledColor(binding->ActiveLight(next.minimize), 0xffbd2e), "independent yellow in compact row");
        binding->Close();
        Require(!next.close.IsEnabled() && next.close.Visibility() == x::Visibility::Visible && changes == 2 &&
                    (GetWindowLongW(window, GWL_STYLE) & WS_CAPTION) == WS_CAPTION,
                "handback restores disabled original");
        return;
    }
    first.back.Click([&](auto const &, auto const &) { ++backs; });
    auto attach = [&] {
        return Title::AttachFramePresenter(
            first.title.XamlRoot(), first.title, first.close, owned ? nullptr : first.minimize,
            owned ? nullptr : first.maximize,
            {{invoke, reserve, [&](size_t role) { return !owned || role == 0; }}, verify, [&] { return input; }});
    };
    Require(first.title.XamlRoot() && !IsWindowVisible(window), "hidden frame has materialized title");
    Require(!attach() && changes == 2 && first.close.IsEnabled() && GetWindowLongW(window, GWL_STYLE) == native,
            "frame refusal restores title, input and native style");
    confirm = true;
    auto binding = attach();
    Require(binding && verify() && !first.close.IsEnabled() && !IsWindowVisible(window),
            "confirmed frame takeover before first show");
    RenderFrame(source, window, first.root);
    auto red = binding->ActiveLight(first.close);
    Require(bool(red), "frame exposes enabled close");
    auto dot = styler::island::XamlLight::Dot(red);
    Require(red.ActualWidth() == 20 && dot.ActualWidth() == 12 && dot.ActualHeight() == 12,
            "standard 20 DIP slot with 12 DIP circle");
    Invoke(first.back);
    Invoke(red);
    if (!owned) {
        Require(binding->ActiveLight(first.minimize) && binding->ActiveLight(first.maximize),
                "size action permissions");
        Invoke(binding->ActiveLight(first.minimize));
        Invoke(binding->ActiveLight(first.maximize));
    }
    RenderFrame(source, window, first.root);
    Require(backs == 1 && closes == 1 && sizes == (owned ? 0 : 2), "back and separate window commands");
    input = false;
    Invoke(red);
    RenderFrame(source, window, first.root);
    Require(closes == 1, "disabled CoreWindow input rejects invocation");
    input = true;
    current = &next;
    if (owned)
        page.Content(next.root);
    else
        source.Content(next.root);
    Require(binding->Rebind(next.title, next.close) && changes == 3 && first.close.IsEnabled(),
            "same-root mirrored template without releasing frame");
    RenderFrame(source, window, next.root);
    auto replacement = binding->ActiveLight(next.close);
    Require(bool(replacement), "replacement remains enabled after first layout");
    Require(next.presenter.Content() == next.back, "original presenter retained");
    Invoke(red);
    RenderFrame(source, window, next.root);
    Require(closes == 1, "retired peer cannot invoke new template");
    next.title.RequestedTheme(x::ElementTheme::Dark);
    binding->Refresh();
    Require(bool(binding->ActiveLight(next.close)), "close still available after theme change");
    Invoke(binding->ActiveLight(next.close));
    RenderFrame(source, window, next.root);
    Require(closes == 2 && verify(), "new template command after theme refresh");
    binding->Close();
    Require(next.close.IsEnabled() && changes == 4 && (GetWindowLongW(window, GWL_STYLE) & WS_CAPTION) == WS_CAPTION,
            "release frame without touching owner");
}

// Exercise the shipping adapter without launching an installed application.
// A theme can rebuild the caption buttons while keeping the island and row.
static LRESULT CALLBACK CancelCaptionPopup(HWND hwnd, UINT msg, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR data) {
    if (msg == WM_INITMENUPOPUP) {
        *reinterpret_cast<bool *>(data) = reinterpret_cast<HMENU>(w) == GetSystemMenu(hwnd, FALSE);
        PostMessageW(hwnd, WM_CANCELMODE, 0, 0);
    }
    return DefSubclassProc(hwnd, msg, w, l);
}

static void ExerciseCaptionPopup(HWND window) {
    bool opened = false;
    winrt::check_bool(SetWindowSubclass(window, CancelCaptionPopup, 1, DWORD_PTR(&opened)));
    SetActiveWindow(window);
    SetFocus(window);
    SendMessageW(window, WM_SYSCOMMAND, SC_KEYMENU, VK_SPACE);
    RemoveWindowSubclass(window, CancelCaptionPopup, 1);
    Require(opened, "entered and cancelled native system menu");
}

void CheckNativeRefresh(x::Hosting::DesktopWindowXamlSource &source, HWND window, wchar_t const *path,
                        wchar_t const *library, bool replaceBridge, bool inner) {
    std::ifstream in(std::filesystem::path(path), std::ios::binary);
    std::string xml((std::istreambuf_iterator<char>(in)), {});
    c::Grid row{nullptr}, root{nullptr};
    c::StackPanel panel{nullptr};
    c::ContentPresenter tabs{nullptr};
    c::TextBox edit{nullptr};
    auto mount = [&] {
        row = x::Markup::XamlReader::Load(winrt::to_hstring(xml)).as<c::Grid>();
        panel = row.Children().GetAt(2).as<c::StackPanel>();
        tabs = row.Children().GetAt(0).as<c::ContentPresenter>();
        edit = c::TextBox();
        edit.Text(L"tab text");
        tabs.Content(edit);
        root = c::Grid();
        c::RowDefinition head;
        head.Height({1, x::GridUnitType::Auto});
        root.RowDefinitions().Append(head);
        root.RowDefinitions().Append(c::RowDefinition());
        root.Children().Append(row);
        c::Border body;
        c::Grid::SetRow(body, 1);
        root.Children().Append(body);
        source.Content(root);
    };
    mount();

    DragHost host;
    auto instance = GetModuleHandleW(nullptr);
    auto sibling = CreateWindowExW(WS_EX_LAYERED | WS_EX_NOREDIRECTIONBITMAP, L"STATIC", L"", WS_CHILD | WS_VISIBLE, 0,
                                   0, 0, 0, window, nullptr, instance, nullptr);
    auto controller = CreateWindowExW(0, L"STATIC", L"Local island fixture", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr,
                                      instance, nullptr);
    Require(sibling && controller && SetWindowSubclass(sibling, DragHost::Proc, 1, DWORD_PTR(&host)) &&
                SetWindowSubclass(window, DragHost::Proc, 2, DWORD_PTR(&host)),
            "local frame and drag surface");
    auto plugin = LoadLibraryExW(library, nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    Require(plugin != nullptr, "loaded current island adapter");
    auto attach = reinterpret_cast<styler::AdapterAttachV1>(GetProcAddress(plugin, "MacdowsTitleLayoutAttachV1"));
    styler::AdapterContextV1 context;
    context.window = window;
    context.owner = controller;
    context.adapterId = 296;
    Require(attach && SetPropW(window, styler::RequestProperty, controller) && attach(&context) == ERROR_SUCCESS,
            "adapter accepts original presenter");
    RemovePropW(window, styler::RequestProperty);
    auto render = [&] { RenderFrame(source, window, root); };
    auto group = [&] { return row.Children().GetAt(4).as<c::StackPanel>(); };
    auto correct = [&] {
        if (GetPropW(window, styler::OwnerProperty) != controller || row.Children().Size() != 5 ||
            row.ColumnDefinitions().Size() != 4 || tabs.Content() != edit || edit.Text() != L"tab text" ||
            group().Children().Size() != 3 || group().TransformToVisual(root).TransformPoint({}).X != 0 ||
            group().ActualWidth() <= 0 || panel.ActualWidth() != 0 ||
            SendMessageW(sibling, WM_NCHITTEST, 0, 0) != HTCAPTION)
            return false;
        for (auto const &item : panel.Children())
            if (item.Visibility() != x::Visibility::Collapsed || item.as<c::Button>().IsEnabled())
                return false;
        return true;
    };
    render();
    Require(correct(), "initial title routed and arranged at left");
    auto light = [&](uint32_t i) { return group().Children().GetAt(i).as<c::Button>(); };
    auto initial = group();
    auto red = light(0), yellow = light(1), green = light(2);
    if (!inner && !replaceBridge) {
        // Some hosts report HTCAPTION even over the buttons. Use independent
        // XAML layout transforms to generate native pointer locations.
        HWND bridge{};
        winrt::check_hresult(source.as<IDesktopWindowXamlSourceNative>()->get_WindowHandle(&bridge));
        host.frameDrag = true;
        auto center = [&](c::Button const &button) {
            auto point = button.TransformToVisual(nullptr).TransformPoint(
                {float(button.ActualWidth() / 2), float(button.ActualHeight() / 2)});
            auto scale = button.XamlRoot().RasterizationScale();
            POINT pt{LONG(point.X * scale), LONG(point.Y * scale)};
            ClientToScreen(bridge, &pt);
            Require(SendMessageW(window, WM_NCHITTEST, 0, MAKELPARAM(pt.x, pt.y)) == HTCLIENT,
                    "frame drag yields to measured light");
            ScreenToClient(window, &pt);
            return MAKELPARAM(pt.x, pt.y);
        };
        auto a = center(red), b = center(yellow), c = center(green);
        RECT rc{};
        GetClientRect(window, &rc);
        POINT body{rc.right / 2, rc.bottom / 2};
        ClientToScreen(window, &body);
        Require(SendMessageW(window, WM_NCHITTEST, 0, MAKELPARAM(body.x, body.y)) == HTCAPTION,
                "outside light keeps host hit");
        SendMessageW(window, WM_LBUTTONDOWN, MK_LBUTTON, a);
        Require(GetCapture() == window, "frame captures live red");
        SendMessageW(window, WM_LBUTTONUP, 0, b);
        SendMessageW(window, WM_LBUTTONDOWN, MK_LBUTTON, a);
        SendMessageW(window, WM_CANCELMODE, 0, 0);
        SendMessageW(window, WM_LBUTTONUP, 0, a);
        render();
        Require(!host.closes && !GetCapture(), "cross-button release and cancellation have no effect");
        host.countZoom = true;
        SendMessageW(window, WM_LBUTTONDOWN, MK_LBUTTON, c);
        SendMessageW(window, WM_LBUTTONUP, 0, c);
        render();
        Require(host.zooms == 1 && !GetCapture() && !host.oldClicks, "frame activates green exactly once");
        host.zooms = 0;
        host.countZoom = host.frameDrag = false;
    }
    if (inner) {
        // The adapter queues the window command before this second handler
        // edits the strip. A queued request must not target the new red.
        bool cleared{};
        auto change = red.Click([&](auto const &, auto const &) {
            cleared = true;
            initial.Children().Clear();
        });
        Invoke(red);
        render();
        red.Click(change);
        Require(cleared && correct() && !host.closes && group() == initial && light(0) != red,
                "shipping adapter repairs before render and drops pending close");
        auto current = light(0);
        auto retained = light(1);
        Invoke(red);
        initial.Children().RemoveAt(2);
        render();
        Require(correct() && light(0) == current && light(1) == retained && !host.closes,
                "missing zoom returns without reviving retired close");
        SendMessageW(sibling, WM_NCLBUTTONUP, HTCLOSE, 0);
        SendMessageW(sibling, WM_NCLBUTTONDOWN, HTCAPTION, 0);
        Invoke(current);
        render();
        Require(correct() && host.closes == 1 && !host.oldClicks && host.gestures == 1,
                "only new red closes, original drag route remains");
        Require(SendMessageW(window, styler::DetachMessage(), WPARAM(controller), 0) == styler::Acknowledged,
                "detach after strip repair");
        render();
        Require(row.Children().Size() == 4 && panel.ActualWidth() > 0 && tabs.Content() == edit &&
                    SendMessageW(sibling, WM_NCHITTEST, 0, 0) == HTCLOSE,
                "original caption input and content returned");
        RemoveWindowSubclass(sibling, DragHost::Proc, 1);
        RemoveWindowSubclass(window, DragHost::Proc, 2);
        DestroyWindow(controller);
        DestroyWindow(sibling);
        return;
    }
    if (replaceBridge) {
        auto drain = [] {
            MSG event{};
            while (PeekMessageW(&event, nullptr, 0, 0, PM_REMOVE)) {
                TranslateMessage(&event);
                DispatchMessageW(&event);
            }
        };
        auto newSource = [&] {
            source = x::Hosting::DesktopWindowXamlSource();
            auto native = source.as<IDesktopWindowXamlSourceNative>();
            winrt::check_hresult(native->AttachToWindow(window));
            HWND child{};
            winrt::check_hresult(native->get_WindowHandle(&child));
            SetWindowPos(child, nullptr, 0, 0, 850, 360, SWP_NOZORDER | SWP_SHOWWINDOW);
            mount();
        };
        auto newDrag = [&] {
            sibling = CreateWindowExW(WS_EX_LAYERED | WS_EX_NOREDIRECTIONBITMAP | WS_EX_NOPARENTNOTIFY, L"STATIC", L"",
                                      WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, window, nullptr, instance, nullptr);
            Require(sibling && SetWindowSubclass(sibling, DragHost::Proc, 1, DWORD_PTR(&host)),
                    "replacement input without parent notifications");
        };
        auto oldRow = row;
        auto oldPanel = panel;
        Invoke(red);
        DestroyWindow(sibling);
        source.Close();
        drain();
        Require(!host.closes && oldRow.Children().Size() == 4 &&
                    oldPanel.Children().GetAt(0).as<c::Button>().IsEnabled(),
                "disconnected island releases the previous row and queued command");
        Require(GetPropW(window, styler::OwnerProperty) == controller, "owner retained across empty frame");
        newDrag();
        drain();
        newSource();
        render();
        Require(correct(), "new bridge after input ready on its first rendering");
        Invoke(red);
        Invoke(light(0));
        SendMessageW(sibling, WM_NCLBUTTONUP, HTCLOSE, 0);
        SendMessageW(sibling, WM_NCLBUTTONDOWN, HTCAPTION, 0);
        render();
        Require(correct() && host.closes == 1 && !host.oldClicks && host.gestures == 1,
                "only current close executes and dragging survives a bridge change");
        source.Close();
        drain();
        Require(SendMessageW(sibling, WM_NCHITTEST, 0, 0) == HTCLOSE, "old drag surface released with bridge");
        DestroyWindow(sibling);
        newSource();
        render();
        Require(row.Children().Size() == 5 && panel.ActualWidth() == 0 && tabs.Content() == edit &&
                    group().TransformToVisual(root).TransformPoint({}).X == 0 && group().ActualWidth() > 0 &&
                    !panel.Children().GetAt(0).as<c::Button>().IsEnabled(),
                "bridge first rendering keeps lights at left before input exists");
        auto gapClose = light(0);
        Invoke(gapClose);
        render();
        Require(host.closes == 2, "new title works while waiting for an input window");
        newDrag();
        render();
        Require(correct(), "input after new bridge ready on first rendering");
        source.Close();
        DestroyWindow(sibling);
        drain();
        Require(SendMessageW(window, styler::DetachMessage(), WPARAM(controller), 0) == styler::Acknowledged,
                "detach while both children are missing");
        newSource();
        newDrag();
        render();
        Require(!GetPropW(window, styler::OwnerProperty) && row.Children().Size() == 4 && panel.ActualWidth() > 0 &&
                    SendMessageW(sibling, WM_NCHITTEST, 0, 0) == HTCLOSE,
                "replacement after detach stays native");
        Require(SetPropW(window, styler::RequestProperty, controller) && attach(&context) == ERROR_SUCCESS,
                "fresh connection for a different replacement template");
        RemovePropW(window, styler::RequestProperty);
        source.Close();
        DestroyWindow(sibling);
        drain();
        newSource();
        c::Button help;
        help.Name(L"Help");
        panel.Children().Append(help);
        newDrag();
        render();
        Require(!GetPropW(window, styler::OwnerProperty) && row.Children().Size() == 4 && panel.ActualWidth() > 0 &&
                    help.IsEnabled() && help.Visibility() == x::Visibility::Visible &&
                    panel.Children().GetAt(0).as<c::Button>().IsEnabled() &&
                    SendMessageW(sibling, WM_NCHITTEST, 0, 0) == HTCLOSE,
                "changed role with a business button keeps the original layout and input");
        RemoveWindowSubclass(window, DragHost::Proc, 2);
        DestroyWindow(controller);
        DestroyWindow(sibling);
        return;
    }
    // A command can outlive a temporary switch to another window, even
    // when the presenter, panel and button identities stay unchanged.
    Invoke(red);
    SendMessageW(window, WM_ACTIVATE, WA_INACTIVE, 0);
    SendMessageW(window, WM_ACTIVATE, WA_ACTIVE, 0);
    render();
    Require(!host.closes && correct() && light(0) == red,
            "activation round trip discards queued close without rebuilding lights");
    Invoke(red);
    ShowWindow(window, SW_HIDE);
    Invoke(red);
    ShowWindow(window, SW_SHOWNOACTIVATE);
    render();
    Require(!host.closes && correct() && light(0) == red, "hide and show discard earlier and hidden close requests");
    // Composition can deliver a frame requested by the popup before the
    // posted light action. Observe the result only after that queue turn.
    auto renderAction = [&] {
        constexpr UINT fence = WM_APP + 47;
        winrt::check_bool(PostMessageW(window, fence, 0, 0));
        auto native = source.as<IDesktopWindowXamlSourceNative2>();
        MSG event{};
        while (GetMessageW(&event, nullptr, 0, 0) > 0) {
            if (event.hwnd == window && event.message == fence)
                break;
            BOOL handled{};
            winrt::check_hresult(native->PreTranslateMessage(&event, &handled));
            if (!handled) {
                TranslateMessage(&event);
                DispatchMessageW(&event);
            }
        }
        render();
    };
    // The host may keep the entire title alive while replacing the tab
    // surface, or changing the selected page twice in the same UI turn.
    c::ListView pages;
    pages.Items().Append(winrt::box_value(L"first"));
    pages.Items().Append(winrt::box_value(L"second"));
    pages.SelectedIndex(0);
    Invoke(red);
    tabs.Content(pages);
    tabs.Content(edit);
    renderAction();
    auto replacedCloses = host.closes;
    tabs.Content(pages);
    render();
    Invoke(red);
    pages.SelectedIndex(1);
    pages.SelectedIndex(0);
    renderAction();
    auto selectionCloses = host.closes - replacedCloses;
    std::cout << "presenter changes stale=" << replacedCloses << " selection changes stale=" << selectionCloses
              << std::endl;
    Invoke(red);
    pages.SelectedIndex(0);
    renderAction();
    tabs.Content(edit);
    render();
    Require(!replacedCloses && !selectionCloses && host.closes == 1 && correct() && group() == initial &&
                light(0) == red,
            "presenter and page swaps cancel old close only and keep the tab editor");
    host.closes = 0;
    Invoke(red);
    ExerciseCaptionPopup(window);
    renderAction();
    std::cout << "menu stale closes=" << host.closes << std::endl;
    Invoke(green);
    renderAction();
    Require(IsZoomed(window) && correct(), "green maximizes after cancelling system menu");
    Invoke(green);
    renderAction();
    Require(!IsZoomed(window) && correct(), "green restores after cancelling system menu");
    Invoke(green);
    renderAction();
    Require(IsZoomed(window), "maximize before opening system menu");
    ExerciseCaptionPopup(window);
    Invoke(green);
    renderAction();
    Require(!IsZoomed(window) && correct(), "restore after maximized system menu");
    Invoke(green);
    renderAction();
    Require(IsZoomed(window) && correct(), "maximize again after maximized system menu");
    Invoke(green);
    renderAction();
    Require(!host.closes && !IsZoomed(window) && correct() && light(0) == red && light(2) == green,
            "system menu retires queued close and preserves current controls");
    // Programmatic moves do not enter the interactive sizing loop.
    // Only move the fixture frame, never the XAML title or its children.
    RECT original{};
    winrt::check_bool(GetWindowRect(window, &original));
    auto reposition = [&](int dx, int dw, UINT flags) {
        winrt::check_bool(SetWindowPos(window, nullptr, original.left + dx, original.top,
                                       original.right - original.left + dw, original.bottom - original.top,
                                       SWP_NOACTIVATE | SWP_NOZORDER | flags));
    };
    Invoke(red);
    reposition(25, 0, SWP_NOSIZE);
    reposition(0, 0, SWP_NOSIZE);
    renderAction();
    const auto moveCloses = host.closes;
    Invoke(red);
    reposition(0, 40, SWP_NOMOVE);
    reposition(0, 0, SWP_NOMOVE);
    renderAction();
    const auto resizeCloses = host.closes - moveCloses;
    Invoke(red);
    reposition(0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_FRAMECHANGED);
    renderAction();
    const auto freshCloses = host.closes - moveCloses - resizeCloses;
    std::cout << "geometry stale move=" << moveCloses << " resize=" << resizeCloses << " unchanged=" << freshCloses
              << std::endl;
    Require(!moveCloses && !resizeCloses && freshCloses == 1 && correct() && group() == initial && light(0) == red,
            "geometry changes discard only stale requests");
    host.closes = 0;
    // The same title may survive a native modal loop or a palette refresh.
    auto interruptClose = [&](UINT message, WPARAM setting = 0) {
        const auto previous = host.closes;
        Invoke(red);
        SendMessageW(window, message, setting, 0);
        if (message == WM_ENTERSIZEMOVE)
            SendMessageW(window, WM_EXITSIZEMOVE, 0, 0);
        renderAction();
        std::cout << "interrupt=" << message << " setting=" << setting << " stale closes=" << (host.closes - previous)
                  << std::endl;
    };
    interruptClose(WM_ENTERSIZEMOVE);
    interruptClose(WM_CANCELMODE);
    interruptClose(WM_SYSCOLORCHANGE);
    interruptClose(WM_DISPLAYCHANGE);
    interruptClose(WM_DWMCOLORIZATIONCOLORCHANGED);
    interruptClose(WM_DWMCOMPOSITIONCHANGED);
    interruptClose(WM_SETTINGCHANGE, SPI_SETHIGHCONTRAST);
    interruptClose(WM_SETTINGCHANGE, SPI_SETNONCLIENTMETRICS);
    Require(!host.closes && correct() && group() == initial && light(0) == red,
            "native interruptions retire stale closes without replacing the title");
    const auto normal = GetWindowLongW(window, GWL_STYLE);
    host.countZoom = true;
    Invoke(red);
    SendMessageW(window, WM_THEMECHANGED, 0, 0);
    render();
    const auto themeCloses = host.closes;
    Invoke(green);
    ShowWindow(window, SW_MAXIMIZE);
    const bool maximized = IsZoomed(window);
    ShowWindow(window, SW_RESTORE);
    render();
    std::cout << "delayed theme closes=" << themeCloses << " zooms=" << host.zooms << " maximized=" << maximized
              << std::endl;
    Require(!themeCloses && !host.closes && maximized && !IsZoomed(window) && !host.zooms && correct() &&
                group() == initial && light(0) == red && light(2) == green,
            "theme and zoom round trips retire stale commands in the original group");

    Invoke(green);
    MSG pending{};
    std::cout << "zoom already posted=" << !!PeekMessageW(&pending, window, WM_SYSCOMMAND, WM_SYSCOMMAND, PM_NOREMOVE)
              << " count=" << host.zooms << std::endl;
    SetWindowLongW(window, GWL_STYLE, normal & ~WS_MAXIMIZEBOX);
    Require(correct() && group() == initial && !green.IsEnabled() && red.IsEnabled() && yellow.IsEnabled(),
            "removing maximize permission changes only the green light");
    SetWindowLongW(window, GWL_STYLE, normal);
    render();
    std::cout << "style cycle zooms=" << host.zooms << " valid=" << correct() << " sameRed=" << (light(0) == red)
              << " sameYellow=" << (light(1) == yellow) << " sameGreen=" << (light(2) == green)
              << " enabled=" << light(2).IsEnabled() << std::endl;
    Require(!host.zooms && correct() && light(2) != green && light(2).IsEnabled() && light(0) == red &&
                light(1) == yellow,
            "old zoom canceled without replacing close or minimize");
    SetWindowLongW(window, GWL_STYLE, normal & ~WS_MINIMIZEBOX);
    Invoke(light(2));
    render();
    Require(!light(1).IsEnabled() && host.zooms == 1 && correct(), "unavailable minimize does not block a new zoom");
    SetWindowLongW(window, GWL_STYLE, normal);
    host.countZoom = false;
    Invoke(red);
    EnableWindow(window, FALSE);
    Require(!light(0).IsEnabled() && !light(1).IsEnabled() && !light(2).IsEnabled(),
            "modal owner exposes no available lights");
    EnableWindow(window, TRUE);
    render();
    Require(!host.closes && correct() && group() == initial && light(0) != red && light(0).IsEnabled() &&
                light(1).IsEnabled() && light(2).IsEnabled(),
            "modal round trip discards a pending close and restores permissions");
    auto retained = group().Children().GetAt(0).as<c::Button>();
    auto old = panel.Children().GetAt(2).as<c::Button>();
    auto replace = [&](uint32_t slot) {
        c::Button button;
        auto name = panel.Children().GetAt(slot).as<c::Button>().Name();
        button.Name(name);
        button.Height(40);
        x::Automation::AutomationProperties::SetName(button, name);
        panel.Children().SetAt(slot, button);
        return button;
    };
    // A background frame can receive a new caption template without
    // rendering a single intermediate frame. Do not activate it to refresh.
    Invoke(retained);
    ShowWindow(window, SW_SHOWMINNOACTIVE);
    Require(IsIconic(window), "frame minimized before template change");
    SendMessageW(window, WM_THEMECHANGED, 0, 0);
    auto next = replace(2);
    SendMessageW(sibling, WM_NCLBUTTONUP, HTCLOSE, 0);
    Require(IsIconic(window) && !host.oldClicks && !host.closes,
            "minimized theme change does not dispatch the previous close");
    ShowWindow(window, SW_RESTORE);
    render();
    Require(correct() && !IsIconic(window) && !host.closes && retained != light(0) &&
                next.Visibility() == x::Visibility::Collapsed && !next.IsEnabled(),
            "first restored frame has the new lights and no original buttons");
    std::cout << "row=" << row.Children().Size() << " panel=" << panel.ActualWidth()
              << " newCloseEnabled=" << next.IsEnabled() << " oldCloseEnabled=" << old.IsEnabled() << std::endl;
    Require(correct() && old.IsEnabled() && old.Visibility() == x::Visibility::Visible,
            "single replaced button retired before next rendering");
    Invoke(retained);
    render();
    Require(!host.closes, "stale close cannot trigger the new command");
    auto current = group().Children().GetAt(0).as<c::Button>();
    for (uint32_t slot = 0; slot < 3; ++slot)
        replace(slot);
    render();
    Require(correct() && next.IsEnabled() && current != group().Children().GetAt(0),
            "three replacements in one layout keep the same frame and original content");
    Invoke(group().Children().GetAt(0).as<c::Button>());
    render();
    Require(host.closes == 1, "replacement close reaches original window once");
    auto action = winrt::make_self<Command>();
    c::Button extra;
    extra.Content(winrt::box_value(L"Tools"));
    extra.Command(*action);
    extra.CommandParameter(winrt::box_value(7));
    panel.Children().Append(extra);
    render();
    Require(row.Children().Size() == 4 && extra.IsEnabled() && SendMessageW(sibling, WM_NCHITTEST, 0, 0) == HTCLOSE,
            "unrecognized command group yielded to host");
    Invoke(extra);
    render();
    Require(action->count == 1 && action->last == 7 && host.closes == 1, "additional business command kept");
    panel.Children().RemoveAtEnd();
    render();
    Require(correct(), "three recognized controls regain routing after business command removed");

    auto previous = panel;
    panel = c::StackPanel();
    panel.Orientation(c::Orientation::Horizontal);
    panel.HorizontalAlignment(x::HorizontalAlignment::Right);
    c::Grid::SetColumn(panel, 2);
    for (auto const &item : previous.Children()) {
        c::Button fresh;
        auto name = item.as<c::Button>().Name();
        fresh.Name(name);
        fresh.Height(40);
        x::Automation::AutomationProperties::SetName(fresh, name);
        panel.Children().Append(fresh);
    }
    row.Children().SetAt(2, panel);
    render();
    std::cout << "newPanel=" << panel.ActualWidth()
              << " previousEnabled=" << previous.Children().GetAt(0).as<c::Button>().IsEnabled() << std::endl;
    Require(correct() && previous.Children().GetAt(0).as<c::Button>().IsEnabled(),
            "entire replacement panel handed off by first rendering");
    auto kept = group();
    auto stale = kept.Children().GetAt(0).as<c::Button>();
    Require(DestroyWindow(sibling), "host drops the drag child");
    render();
    Require(row.Children().Size() == 5 && group() == kept && panel.ActualWidth() == 0 &&
                kept.TransformToVisual(root).TransformPoint({}).X == 0 && tabs.Content() == edit &&
                !panel.Children().GetAt(2).as<c::Button>().IsEnabled(),
            "same lights stay on the left without exposing the original buttons during the gap");
    Invoke(stale);
    render();
    Require(host.closes == 2, "the existing title still operates without the input child");
    sibling = CreateWindowExW(WS_EX_LAYERED | WS_EX_NOREDIRECTIONBITMAP, L"STATIC", L"", WS_CHILD | WS_VISIBLE, 0, 0, 0,
                              0, window, nullptr, instance, nullptr);
    Require(sibling && SetWindowSubclass(sibling, DragHost::Proc, 1, DWORD_PTR(&host)),
            "host recreates the drag child after a rendering gap");
    render();
    Require(correct(), "new drag child and existing tab title reconnected on first rendering");
    Invoke(stale);
    SendMessageW(sibling, WM_NCLBUTTONUP, HTCLOSE, 0);
    SendMessageW(sibling, WM_NCLBUTTONDOWN, HTCAPTION, 0);
    render();
    Require(host.closes == 2 && !host.oldClicks && host.gestures == 1 && correct(),
            "old close discarded and new drag input preserved");

    auto priorGroup = group();
    auto priorClose = priorGroup.Children().GetAt(0).as<c::Button>();
    Require(DestroyWindow(sibling), "drop the connected input child again");
    auto other =
        CreateWindowExW(WS_EX_NOPARENTNOTIFY, L"STATIC", L"", WS_CHILD, 0, 0, 0, 0, window, nullptr, instance, nullptr);
    render();
    Require(other && group() == priorGroup && panel.ActualWidth() == 0 && DestroyWindow(other),
            "unrelated child creation leaves the original lights in place");
    sibling = CreateWindowExW(WS_EX_LAYERED | WS_EX_NOREDIRECTIONBITMAP | WS_EX_NOPARENTNOTIFY, L"STATIC", L"",
                              WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, window, nullptr, instance, nullptr);
    Require(sibling && SetWindowSubclass(sibling, DragHost::Proc, 1, DWORD_PTR(&host)),
            "host creates a drag child without notifying the parent");
    render();
    Require(correct(), "silent child reconnected on first rendering");
    Invoke(priorClose);
    SendMessageW(sibling, WM_NCLBUTTONUP, HTCLOSE, 0);
    SendMessageW(sibling, WM_NCRBUTTONUP, HTMINBUTTON, 0);
    SendMessageW(sibling, WM_NCLBUTTONDOWN, HTCAPTION, 0);
    render();
    Require(host.closes == 2 && !host.oldClicks && host.gestures == 2 && correct(),
            "silent replacement retires previous clicks and retains dragging");
    // Exercise the installed subclass chain directly. With XAML active, synthetic
    // SendMessage pointer IDs may be discarded before reaching the window.
    auto pointer = [&](UINT msg, int id, int role) {
        auto proc = reinterpret_cast<WNDPROC>(GetWindowLongPtrW(sibling, GWLP_WNDPROC));
        CallWindowProcW(proc, sibling, msg, MAKEWPARAM(id, role), 0);
    };
    for (auto msg : {WM_NCPOINTERDOWN, WM_NCPOINTERUPDATE, WM_NCPOINTERUP}) {
        for (auto role : {HTCLOSE, HTMINBUTTON, HTMAXBUTTON})
            pointer(msg, 1, role);
        for (auto role : {HTCAPTION, HTTOP, HTCLIENT})
            pointer(msg, HTCLOSE, role);
    }
    printf("pointer old=%u gestures=%u\n", host.oldClicks, host.gestures);
    Require(!host.oldClicks && host.gestures == 11, "replacement filters pointer hits, not pointer IDs");
    Require(SendMessageW(window, styler::DetachMessage(), WPARAM(controller), 0) == styler::Acknowledged,
            "normal release");
    render();
    Require(row.Children().Size() == 4 && row.ColumnDefinitions().Size() == 3 && panel.ActualWidth() > 0 &&
                tabs.Content() == edit && SendMessageW(sibling, WM_NCHITTEST, 0, 0) == HTCLOSE &&
                !GetPropW(window, styler::OwnerProperty),
            "current command group and drag hits restored");
    pointer(WM_NCPOINTERUP, 1, HTCLOSE);
    Require(host.oldClicks == 1, "original pointer routing restored");
    for (auto const &item : panel.Children())
        Require(item.Visibility() == x::Visibility::Visible && item.as<c::Button>().IsEnabled(),
                "live original restored");
    Require(SetPropW(window, styler::RequestProperty, controller) && attach(&context) == ERROR_SUCCESS,
            "reacquire to test release during child recreation");
    RemovePropW(window, styler::RequestProperty);
    render();
    Require(correct() && DestroyWindow(sibling), "remove input before releasing");
    auto retired = group().Children().GetAt(0).as<c::Button>();
    sibling = CreateWindowExW(WS_EX_LAYERED | WS_EX_NOREDIRECTIONBITMAP | WS_EX_NOPARENTNOTIFY, L"STATIC", L"",
                              WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, window, nullptr, instance, nullptr);
    Require(sibling && SetWindowSubclass(sibling, DragHost::Proc, 1, DWORD_PTR(&host)) &&
                SendMessageW(window, styler::DetachMessage(), WPARAM(controller), 0) == styler::Acknowledged,
            "release before the queued creation callback");
    Invoke(retired);
    render();
    Require(host.closes == 2 && row.Children().Size() == 4 && panel.ActualWidth() > 0 &&
                !GetPropW(window, styler::OwnerProperty) && SendMessageW(sibling, WM_NCHITTEST, 0, 0) == HTCLOSE,
            "queued recreation cannot recapture a released title");
    RemoveWindowSubclass(sibling, DragHost::Proc, 1);
    RemoveWindowSubclass(window, DragHost::Proc, 2);
    DestroyWindow(controller);
    DestroyWindow(sibling);
}

// A temporary withdrawal can end within the same Click notification.
// A provider kept from before the withdrawal must not target a new session.
void CheckModeReturn(x::Hosting::DesktopWindowXamlSource const &source, HWND window, bool inner = false) {
    int leaked{};
    for (bool presenter : {false, true}) {
        Sample s(false);
        c::ContentPresenter tabs;
        c::Border drag;
        auto back = winrt::make_self<Command>();
        s.back.Command(*back);
        int routed{}, changes{};
        bool reserved{};
        CaptionEvents events;
        if (presenter) {
            s.row.Children().SetAt(0, tabs);
            tabs.Content(s.start);
            c::Grid::SetColumn(drag, 1);
            s.row.Children().SetAt(1, drag);
            for (auto b : {s.close, s.minimize, s.maximize})
                b.Command(nullptr);
            events.invoke = [&](c::Button const &b) { routed += b == s.close ? 1 : 100; };
            events.reserve = [&](bool take) {
                ++changes;
                reserved = take;
                return true;
            };
        }
        source.Content(s.root);
        s.binding = Title::Attach(source, s.row, s.close, s.minimize, s.maximize, events);
        Require(s.binding && reserved == presenter, "mode test has the original caption owner");
        RenderFrame(source, window, s.root);
        auto strip = [&] {
            return (presenter ? s.row.Children().GetAt(3) : s.start.Children().GetAt(0)).as<c::StackPanel>();
        };
        auto group = strip();
        auto red = [&] { return strip().Children().GetAt(0).as<c::Button>(); };
        auto old = red();
        auto peer = x::Automation::Peers::ButtonAutomationPeer(old).as<x::Automation::Provider::IInvokeProvider>();
        if (inner) {
            auto intact = [&] {
                return group == strip() && group.Children().Size() == 3 && group.ActualWidth() > 0 &&
                       !s.close.IsEnabled() && s.close.Visibility() == x::Visibility::Collapsed &&
                       reserved == presenter && changes == (presenter ? 1 : 0);
            };
            int originalShows{};
            auto visibility = x::UIElement::VisibilityProperty();
            auto token = s.close.RegisterPropertyChangedCallback(visibility, [&](auto const &, auto const &) {
                if (s.close.Visibility() == x::Visibility::Visible)
                    ++originalShows;
            });
            auto command = old.Command();
            group.Children().Clear();
            RenderFrame(source, window, s.root);
            std::cout << "presenter=" << presenter << " after clear=" << group.Children().Size()
                      << " width=" << group.ActualWidth() << " shows=" << originalShows << std::endl;
            Require(intact() && red() != old && !old.Command(), "empty strip repaired at next render");
            auto yellow = group.Children().GetAt(1);
            auto removed = red();
            group.Children().RemoveAt(0);
            s.binding->Refresh();
            Require(intact() && red() != removed && group.Children().GetAt(1) == yellow &&
                        x::Automation::AutomationProperties::GetName(red()) == L"Close",
                    "host refresh restores just the missing command");
            s.row.FlowDirection(x::FlowDirection::RightToLeft);
            old.IsEnabled(true);
            peer.Invoke();
            if (command)
                command.Execute(s.close.CommandParameter());
            Invoke(s.back);
            RenderFrame(source, window, s.root);
            auto left = group.TransformToVisual(s.root).TransformPoint({0, 0}).X;
            Require(!routed && !s.action->count && back->count == 1 && back->last == 4 &&
                        s.search.Text() == L"unchanged" && std::abs(left) < 1 && !originalShows,
                    "mirrored strip stays left, ignores retired commands and keeps navigation");
            Invoke(group.Children().GetAt(0).as<c::Button>());
            RenderFrame(source, window, s.root);
            Require(routed + s.action->count == 1 && !originalShows, "new red invokes original action once");
            s.close.UnregisterPropertyChangedCallback(visibility, token);
            s.binding.reset();
            Require(!reserved && s.close.IsEnabled() && s.close.Visibility() == x::Visibility::Visible &&
                        changes == (presenter ? 2 : 0),
                    "release after inner changes restores only once");
            source.Content(nullptr);
            continue;
        }
        bool handedBack{};
        auto fullscreen = [&] {
            s.row.Visibility(x::Visibility::Collapsed);
            handedBack = s.close.IsEnabled() && s.close.Visibility() == x::Visibility::Visible && !reserved;
            s.row.Visibility(x::Visibility::Visible);
        };
        if (presenter)
            fullscreen();
        else {
            auto token = old.Click([&](auto const &, auto const &) { fullscreen(); });
            Invoke(old);
            RenderFrame(source, window, s.root);
            old.Click(token);
        }
        Require(handedBack && !s.close.IsEnabled() && strip() == group && reserved == presenter &&
                    changes == (presenter ? 3 : 0),
                "one withdrawal and recovery with original layout");
        const int interrupted = routed + s.action->count;
        Require(red() != old && !old.IsHitTestVisible() && !old.IsEnabled() && !old.Command() &&
                    !old.CommandParameter(),
                "old lamp is no longer an input or command target");
        // Invoke the same provider after resuming, even if the host released
        // and immediately reacquired its native input lease.
        try {
            peer.Invoke();
        } catch (winrt::hresult_error const &) {
            if (old.IsEnabled())
                throw;
        }
        Invoke(s.back);
        RenderFrame(source, window, s.root);
        std::cout << "presenter=" << presenter << " during=" << interrupted
                  << " stale=" << routed + s.action->count - interrupted << " same=" << (old == red()) << std::endl;
        leaked += routed + s.action->count;
        Require(back->count == 1 && back->last == 4 && s.back.IsEnabled(), "original navigation remains independent");
        old.IsEnabled(true);
        peer.Invoke();
        RenderFrame(source, window, s.root);
        Require(!routed && !s.action->count && !old.Command(),
                "retained peer still cannot dispatch if the detached button is re-enabled");
        auto current = red();
        s.binding->Refresh();
        Require(red() == current && group == strip() && !s.close.IsEnabled(),
                "unchanged refresh retains active button");
        Invoke(current);
        RenderFrame(source, window, s.root);
        Require(routed + s.action->count == 1, "current close executes exactly once");
        s.binding.reset();
        Require(!reserved && s.close.IsEnabled() && s.close.Visibility() == x::Visibility::Visible &&
                    changes == (presenter ? 4 : 0),
                "detach returns original control and routing");
        source.Content(nullptr);
    }
    if (!inner)
        Require(!leaked, "recovered titles ignore interrupted and retained activations");
}

// Separate native caption, with the four original XAML cells in one Grid.
// Measurements are fixture assertions only. The adapter relies on Grid order.
LRESULT CALLBACK CancelDesktopClose(HWND window, UINT message, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR context) {
    if (message == WM_CLOSE) {
        ++*reinterpret_cast<int *>(context);
        return 0;
    }
    return DefSubclassProc(window, message, w, l);
}
void CheckTabStrip(x::Hosting::DesktopWindowXamlSource const &source, HWND window) {
    c::Grid root, layout, strip;
    root.Children().Append(layout);
    c::RowDefinition top;
    top.Height({1, x::GridUnitType::Auto});
    layout.RowDefinitions().Append(top);
    layout.RowDefinitions().Append(c::RowDefinition());
    strip.Width(340);
    strip.HorizontalAlignment(x::HorizontalAlignment::Center);
    strip.Margin({16, 0, 12, 0});
    for (int i = 0; i < 4; ++i)
        strip.ColumnDefinitions().Append(c::ColumnDefinition());
    c::Button add;
    int clicks{};
    add.Content(winrt::box_value(L"+"));
    add.Click([&](auto const &, auto const &) { ++clicks; });
    c::Grid::SetColumn(add, 2);
    strip.Children().Append(add);
    c::ContentPresenter body;
    c::Grid::SetRow(body, 1);
    layout.Children().Append(strip);
    layout.Children().Append(body);
    source.Content(root);
    c::TextBlock caption;
    caption.Text(L"Tabs");
    auto binding =
        Title::AttachTabStrip(strip, {root, layout}, caption,
                              DesktopCaption::Commands(source, L"Close", L"Minimize", L"Maximize or restore"));
    Require(binding && !(GetWindowLongW(window, GWL_STYLE) & WS_DLGFRAME), "tab caption retired before show");
    auto leading = [&] {
        RenderFrame(source, window, root);
        auto group = layout.Children().GetAt(2).as<c::StackPanel>();
        auto red = group.Children().GetAt(0).as<c::Button>();
        auto bounds =
            red.TransformToVisual(root).TransformBounds({0, 0, float(red.ActualWidth()), float(red.ActualHeight())});
        return std::abs(bounds.X - 8) < .01f && bounds.Width > 0 && group.Children().GetAt(3) == caption &&
               body.ActualWidth() == root.ActualWidth() && body.ActualWidth() > 0 &&
               strip.ColumnDefinitions().Size() == 4 && c::Grid::GetColumn(add) == 2;
    };
    auto released = [&] {
        return layout.Children().Size() == 2 && !layout.ColumnDefinitions().Size() &&
               strip.ReadLocalValue(c::Grid::ColumnProperty()) == x::DependencyProperty::UnsetValue() &&
               body.ReadLocalValue(c::Grid::ColumnSpanProperty()) == x::DependencyProperty::UnsetValue() &&
               (GetWindowLongW(window, GWL_STYLE) & WS_CAPTION) == WS_CAPTION;
    };
    Require(leading() && strip.ActualWidth() == 340, "centered inset strip keeps red at window edge and full body");
    Invoke(add);
    layout.FlowDirection(x::FlowDirection::RightToLeft);
    Require(leading() && clicks == 1, "mirrored row preserves add command and physical left");
    strip.ClearValue(x::FrameworkElement::WidthProperty());
    strip.HorizontalAlignment(x::HorizontalAlignment::Stretch);
    strip.Margin({32, 0, 0, 0});
    layout.FlowDirection(x::FlowDirection::LeftToRight);
    Require(leading(), "restyled strip keeps private columns");
    strip.Visibility(x::Visibility::Collapsed);
    Require(released(), "collapsed tabs restore native title and local values");
    strip.Visibility(x::Visibility::Visible);
    Require(leading(), "visible tabs resume");
    auto normal = GetWindowLongW(window, GWL_STYLE) | WS_CAPTION;
    strip.Visibility(x::Visibility::Collapsed);
    SetWindowLongW(window, GWL_STYLE, normal & ~(WS_CAPTION | WS_SYSMENU));
    strip.Visibility(x::Visibility::Visible);
    SetWindowLongW(window, GWL_STYLE, normal & ~WS_DLGFRAME);
    Require(layout.Children().Size() == 2, "partial frame leaves strip untouched");
    SetWindowLongW(window, GWL_STYLE, normal);
    Require(leading() && !(GetWindowLongW(window, GWL_STYLE) & WS_DLGFRAME),
            "caption restored after XAML resumes without a second layout event");
    Invoke(add);
    Require(clicks == 2, "original add command after frame recovery");
    binding->Close();
    Require(released() && strip.Margin().Left == 32, "detach retains latest host style and original body span");
    source.Close();
}

void CheckNavigation(x::Hosting::DesktopWindowXamlSource const &source, HWND window, bool desktop = false,
                     wchar_t const *library = nullptr, bool startup = false) {
    c::Grid root;
    c::RowDefinition top;
    top.Height({1, x::GridUnitType::Auto});
    root.RowDefinitions().Append(top);
    root.RowDefinitions().Append(c::RowDefinition());
    struct Header {
        c::Grid row;
        x::Shapes::Rectangle drag;
        c::StackPanel leading;
        c::Button back, profile;
        c::AutoSuggestBox search;
        Header() {
            for (auto value : {x::GridLength{1, x::GridUnitType::Auto}, x::GridLength{1, x::GridUnitType::Star},
                               x::GridLength{40, x::GridUnitType::Pixel}, x::GridLength{220, x::GridUnitType::Pixel}}) {
                c::ColumnDefinition column;
                column.Width(value);
                row.ColumnDefinitions().Append(column);
            }
            c::Grid::SetColumnSpan(drag, 4);
            drag.Fill(x::Media::SolidColorBrush({0, 0, 0, 0}));
            row.Children().Append(drag);
            leading.Orientation(c::Orientation::Horizontal);
            back.Content(winrt::box_value(L"Back"));
            leading.Children().Append(back);
            leading.Children().Append(c::Image());
            c::TextBlock label;
            label.Text(L"Workspace");
            leading.Children().Append(label);
            row.Children().Append(leading);
            search.Text(L"original input");
            search.MaxWidth(200);
            search.HorizontalAlignment(x::HorizontalAlignment::Center);
            c::Grid::SetColumnSpan(search, 2);
            row.Children().Append(search);
            profile.Content(winrt::box_value(L"Profile"));
            profile.HorizontalAlignment(x::HorizontalAlignment::Left);
            c::Grid::SetColumn(profile, 3);
            row.Children().Append(profile);
        }
        c::UserControl fieldHost{nullptr}, accountHost{nullptr};
        void WrapActions() {
            row.Children().RemoveAtEnd();
            row.Children().RemoveAtEnd();
            fieldHost = c::UserControl();
            accountHost = c::UserControl();
            search.ClearValue(c::Grid::ColumnSpanProperty());
            profile.ClearValue(c::Grid::ColumnProperty());
            c::Grid::SetColumnSpan(fieldHost, 2);
            c::Grid::SetColumn(accountHost, 3);
            fieldHost.Content(search);
            accountHost.Content(profile);
            row.Children().Append(fieldHost);
            row.Children().Append(accountHost);
        }
        bool restored() const {
            return row.ColumnDefinitions().Size() == 4 && row.Children().Size() == 4 &&
                   c::Grid::GetColumn(row.Children().GetAt(3).as<x::FrameworkElement>()) == 3 &&
                   c::Grid::GetColumnSpan(row.Children().GetAt(2).as<x::FrameworkElement>()) == 2 &&
                   (!fieldHost || (fieldHost.Content() == search && accountHost.Content() == profile &&
                                   c::Grid::GetColumn(profile) == 0 && c::Grid::GetColumnSpan(search) == 1)) &&
                   c::Grid::GetColumnSpan(drag) == 4 &&
                   search.ReadLocalValue(c::Grid::ColumnProperty()) == x::DependencyProperty::UnsetValue() &&
                   leading.ReadLocalValue(c::Grid::ColumnProperty()) == x::DependencyProperty::UnsetValue();
        }
    } first, replacement;
    if (startup || (library && GetWindow(window, GW_OWNER)))
        first.WrapActions();
    else if (library)
        replacement.WrapActions();
    root.Children().Append(first.row);
    c::Border overlay;
    c::Grid::SetRowSpan(overlay, 2);
    overlay.Visibility(x::Visibility::Collapsed);
    root.Children().Append(overlay);
    c::Frame modal;
    c::Grid::SetRowSpan(modal, 2);
    root.Children().Append(modal);
    c::Page layer;
    c::Button dismiss;
    dismiss.Content(winrt::box_value(L"Dismiss"));
    layer.Content(dismiss);
    if (desktop)
        modal.Content(layer);
    c::UserControl page;
    page.Content(root);
    source.Content(page);
    if (desktop) {
        auto owner = GetWindow(window, GW_OWNER);
        if (owner)
            EnableWindow(owner, FALSE);
        auto style = DWORD(GetWindowLongW(window, GWL_STYLE));
        int closes{}, backwards{}, profiles{};
        Require(!!SetWindowSubclass(window, CancelDesktopClose, 1, DWORD_PTR(&closes)), "observe cancellable close");
        first.back.Click([&](auto const &, auto const &) { ++backwards; });
        first.profile.Click([&](auto const &, auto const &) { ++profiles; });
        TITLEBARINFOEX before{sizeof(before)};
        SendMessageW(window, WM_GETTITLEBARINFOEX, 0, reinterpret_cast<LPARAM>(&before));
        auto hidden = [&] {
            TITLEBARINFOEX info{sizeof(info)};
            SendMessageW(window, WM_GETTITLEBARINFOEX, 0, reinterpret_cast<LPARAM>(&info));
            TITLEBARINFO caption{sizeof(caption)};
            if (!GetTitleBarInfo(window, &caption) || !(caption.rgstate[0] & STATE_SYSTEM_INVISIBLE))
                return false;
            for (int i : {2, 3, 5})
                if (!(info.rgstate[i] & (STATE_SYSTEM_INVISIBLE | STATE_SYSTEM_UNAVAILABLE)) &&
                    !IsRectEmpty(&info.rgrect[i]))
                    return false;
            return !(GetWindowLongW(window, GWL_STYLE) & WS_DLGFRAME);
        };
        auto sys = GetSystemMenu(window, FALSE);
        HWND titleBridge{}, siblingBridge{};
        winrt::check_hresult(source.as<IDesktopWindowXamlSourceNative>()->get_WindowHandle(&titleBridge));
        if (startup) {
            // Only the external controller is allowed to discover this window.
            RenderFrame(source, window, root);
            const bool ready =
                GetPropW(window, styler::OwnerProperty) && hidden() && first.row.Children().Size() == 5 &&
                first.row.ColumnDefinitions().Size() == 5 &&
                first.row.Children().GetAt(4).as<c::StackPanel>().TransformToVisual(root).TransformPoint({}).X == 0;
            SetPropW(window, L"Macdows.WindowStyler.Sample.FirstVisiblePaint", HANDLE(UINT_PTR(ready ? 2 : 3)));
            std::cout << "navigation first=" << ready
                      << " adapter=" << UINT_PTR(GetPropW(window, styler::AdapterProperty))
                      << " children=" << first.row.Children().Size() << std::endl;
            MSG event{};
            while (!closes && GetMessageW(&event, nullptr, 0, 0) > 0) {
                TranslateMessage(&event);
                DispatchMessageW(&event);
            }
            Require(ready && first.restored() && !GetPropW(window, styler::OwnerProperty) &&
                        (GetWindowLongW(window, GWL_STYLE) & WS_CAPTION) == WS_CAPTION,
                    "controller returned navigation and system frame");
            RemoveWindowSubclass(window, CancelDesktopClose, 1);
            source.Close();
            return;
        }
        if (owner)
            ShowWindow(titleBridge, SW_HIDE);
        HWND controller{};
        std::shared_ptr<Title> binding;
        if (library) {
            const auto plugin =
                LoadLibraryExW(library, nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
            auto probe = reinterpret_cast<styler::AdapterProbeV1>(GetProcAddress(plugin, "MacdowsTitleLayoutProbeV1"));
            auto attach =
                reinterpret_cast<styler::AdapterAttachV1>(GetProcAddress(plugin, "MacdowsTitleLayoutAttachV1"));
            controller = CreateWindowExW(0, L"STATIC", L"Test controller", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr,
                                         GetModuleHandleW(nullptr), nullptr);
            Require(plugin && probe && attach && controller, "load navigation adapter");
            styler::AdapterContextV1 ctx;
            ctx.window = window;
            ctx.owner = controller;
            ctx.adapterId = 296;
            c::Grid::SetColumnSpan(first.drag, 3);
            Require(probe(&ctx) == ERROR_NOT_SUPPORTED && !hidden(),
                    "ordinary toolbar without spanning drag is not a title");
            c::Grid::SetColumnSpan(first.drag, 4);
            if (first.fieldHost) {
                first.fieldHost.Content(c::Button());
                Require(probe(&ctx) == ERROR_NOT_SUPPORTED && !hidden(),
                        "unrelated wrapped button is not a search field");
                first.fieldHost.Content(first.search);
            }
            Require(probe(&ctx) == ERROR_SUCCESS && first.restored() && !hidden(),
                    "discover navigation before show without modifying it");
            Require(SetPropW(window, styler::RequestProperty, controller) && attach(&ctx) == ERROR_SUCCESS &&
                        GetPropW(window, styler::OwnerProperty) == controller,
                    "production navigation attach");
            RemovePropW(window, styler::RequestProperty);
        } else {
            binding = Title::AttachNavigation(
                first.row, first.search, first.profile,
                DesktopCaption::Commands(source, L"Close", L"Minimize", L"Maximize or restore"), modal);
        }
        if (owner) {
            Require((binding || controller) && first.restored() &&
                        (GetWindowLongW(window, GWL_STYLE) & WS_CAPTION) == WS_CAPTION,
                    "initial hidden island leaves original caption available until show");
            ShowWindow(titleBridge, SW_SHOWNOACTIVATE);
        }
        std::cout << "style=" << std::hex << style << " after=" << GetWindowLongW(window, GWL_STYLE)
                  << " binding=" << bool(binding) << " visible=" << IsWindowVisible(window) << std::dec << std::endl;
        Require((binding || controller) && !IsWindowVisible(window) && hidden(), "native caption retired before show");
        RenderFrame(source, window, root);
        auto group = first.row.Children().GetAt(4).as<c::StackPanel>();
        auto key = [&](int index) { return group.Children().GetAt(index).as<c::Button>(); };
        auto left = [&] {
            auto area = key(0).TransformToVisual(root).TransformBounds(
                {0, 0, float(key(0).ActualWidth()), float(key(0).ActualHeight())});
            std::cout << "style=" << std::hex << GetWindowLongW(window, GWL_STYLE) << std::dec << " left=" << area.X
                      << " width=" << area.Width << " hidden=" << hidden() << " yellow=" << int(key(1).Visibility())
                      << " columns=" << first.row.ColumnDefinitions().Size() << " green=" << key(2).IsEnabled()
                      << std::endl;
            return std::abs(area.X - 8) < .01f && area.Width > 0 && hidden();
        };
        Require(left() && GetSystemMenu(window, FALSE) == sys,
                "first rendering has leading red and original system menu");
        for (int i : {2, 3, 5}) {
            auto r = before.rgrect[i];
            if (IsRectEmpty(&r))
                continue;
            auto hit =
                SendMessageW(window, WM_NCHITTEST, 0, MAKELPARAM((r.left + r.right) / 2, (r.top + r.bottom) / 2));
            Require(hit != HTCLOSE && hit != HTMAXBUTTON && hit != HTMINBUTTON, "old native button no longer hits");
        }
        auto optional = owner ? x::Visibility::Collapsed : x::Visibility::Visible;
        Require(key(1).Visibility() == optional && key(2).Visibility() == optional,
                "only original capabilities exposed");
        auto invoke = [&](c::Button button) {
            Invoke(button);
            RenderFrame(source, window, root);
        };
        auto blocked = key(0);
        Require(!blocked.IsEnabled() && !key(1).IsEnabled() && !key(2).IsEnabled() && hidden(),
                "visible modal frame pauses caption before first show");
        int dismissed{};
        dismiss.Click([&](auto const &, auto const &) {
            ++dismissed;
            modal.Content(nullptr);
        });
        invoke(dismiss);
        Require(dismissed == 1 && key(0) != blocked && key(0).IsEnabled() && left() &&
                    first.row.Children().GetAt(4) == group && (!owner || !IsWindowEnabled(owner)),
                "overlay action clears content and resumes the same row with a fresh close");
        invoke(first.back);
        invoke(first.profile);
        Require(backwards == 1 && profiles == 1 && first.search.Text() == L"original input",
                "business actions remain live");
        if (first.accountHost) {
            auto originalRed = key(0);
            first.profile = c::Button();
            first.profile.Content(winrt::box_value(L"Profile"));
            first.profile.Click([&](auto const &, auto const &) { ++profiles; });
            first.accountHost.Content(first.profile);
            SendMessageW(window, WM_THEMECHANGED, 0, 0);
            invoke(first.profile);
            Require(profiles == 2 && key(0) == originalRed && left() && first.fieldHost.Content() == first.search &&
                        c::Grid::GetColumn(first.accountHost) == 4 && c::Grid::GetColumn(first.profile) == 0,
                    "theme replacement keeps wrapped actions and original red in the same row");
        }
        x::Hosting::DesktopWindowXamlSource sibling;
        auto other = sibling.as<IDesktopWindowXamlSourceNative>();
        winrt::check_hresult(other->AttachToWindow(window));
        winrt::check_hresult(other->get_WindowHandle(&siblingBridge));
        sibling.Content(c::Grid());
        auto original = key(0);
        ShowWindow(siblingBridge, SW_SHOWNOACTIVATE);
        ShowWindow(siblingBridge, SW_HIDE);
        sibling.Close();
        Require(hidden() && original == key(0), "sibling island hidden and closed without title churn");
        for (auto target : {window, titleBridge}) {
            auto stale = key(0);
            EnableWindow(target, FALSE);
            Require(hidden() && !key(0).IsEnabled(), "disabled host or title island suspends commands");
            EnableWindow(target, TRUE);
            stale.IsEnabled(true);
            invoke(stale);
            Require(!closes && key(0) != stale && key(0).IsEnabled(), "re-enabled title rejects retained button");
        }
        auto stale = key(0);
        ShowWindow(titleBridge, SW_HIDE);
        Require(first.restored() && (GetWindowLongW(window, GWL_STYLE) & WS_CAPTION) == WS_CAPTION,
                "hidden title island returns native caption");
        ShowWindow(titleBridge, SW_SHOWNOACTIVATE);
        stale.IsEnabled(true);
        invoke(stale);
        Require(!closes && left() && key(0) != stale && first.search.Text() == L"original input" &&
                    (!owner || !IsWindowEnabled(owner)),
                "shown title island resumes on the same window with fresh commands");
        auto current = [&] { return DWORD(GetWindowLongW(window, GWL_STYLE)); };
        SetWindowLongW(window, GWL_STYLE, LONG((current() | WS_CAPTION) & ~WS_MINIMIZEBOX));
        SendMessageW(window, WM_THEMECHANGED, 0, 0);
        first.row.FlowDirection(x::FlowDirection::RightToLeft);
        RenderFrame(source, window, root);
        Require(left() && key(1).Visibility() == x::Visibility::Collapsed,
                "mirror, theme and capability refresh stay native-free");
        auto retired = key(0);
        // A direct provider call can execute synchronously while the
        // command is still valid. Explicitly defer delivery past the edit.
        auto queued =
            retired.Dispatcher().RunAsync(winrt::Windows::UI::Core::CoreDispatcherPriority::Normal, [retired] {
                if (retired.IsEnabled())
                    Invoke(retired);
            });
        EnableMenuItem(sys, SC_CLOSE, MF_BYCOMMAND | MF_GRAYED);
        if (controller)
            SendMessageW(window, WM_THEMECHANGED, 0, 0);
        else
            binding->Refresh();
        Require(!key(0).IsEnabled(), "disabled system close disables red");
        if (!owner) {
            invoke(key(2));
            Require(IsZoomed(window) && hidden(), "green maximizes with close disabled");
            invoke(key(2));
            Require(!IsZoomed(window) && left(), "green restores");
            SetWindowLongW(window, GWL_STYLE, LONG(current() | WS_MINIMIZEBOX));
            Require(key(1).Visibility() == x::Visibility::Visible, "yellow returns after style change");
            Invoke(key(1));
            MSG message{};
            while (!IsIconic(window) && GetMessageW(&message, nullptr, 0, 0) > 0)
                DispatchMessageW(&message);
            Require(IsIconic(window), "yellow minimizes");
            ShowWindow(window, SW_RESTORE);
        }
        EnableMenuItem(sys, SC_CLOSE, MF_BYCOMMAND | MF_ENABLED);
        if (controller)
            SendMessageW(window, WM_THEMECHANGED, 0, 0);
        else
            binding->Refresh();
        auto red = key(0);
        retired.IsEnabled(true);
        invoke(retired);
        Require(retired != red, "permission return creates a fresh red button");
        Require(queued.Status() == winrt::Windows::Foundation::AsyncStatus::Completed && closes == 0,
                "queued and retained close expire on permission loss");
        invoke(red);
        Require(closes == 1 && left() && (!owner || !IsWindowEnabled(owner)),
                "cancelled close stays on the correct window");
        if (controller) {
            root.Children().SetAt(0, replacement.row);
            RenderFrame(source, window, root);
            Require(first.restored() && hidden() && replacement.row.Children().Size() == 5 &&
                        GetPropW(window, styler::OwnerProperty) == controller,
                    "automatic row replacement before render");
            Require(SendMessageW(window, styler::DetachMessage(), WPARAM(controller), 0) == styler::Acknowledged &&
                        replacement.restored(),
                    "release replacement title");
            DestroyWindow(controller);
        } else
            binding->Close();
        Require(first.restored() && (current() & WS_OVERLAPPEDWINDOW) == (style & WS_OVERLAPPEDWINDOW) &&
                    GetSystemMenu(window, FALSE) == sys,
                "release restores native caption and menu");
        red.IsEnabled(true);
        invoke(red);
        Require(closes == 1, "stale provider cannot close after release");
        RemoveWindowSubclass(window, CancelDesktopClose, 1);
        if (library) {
            if (owner)
                EnableWindow(owner, TRUE);
            source.Close();
        } else if (owner) {
            EnableWindow(owner, TRUE);
            source.Content(nullptr);
        } else {
            binding = Title::AttachNavigation(
                first.row, first.search, first.profile,
                DesktopCaption::Commands(source, L"Close", L"Minimize", L"Maximize or restore"), modal);
            Require(binding && hidden(), "reacquire before title island shutdown");
            source.Close();
            Require(first.restored() && (current() & WS_OVERLAPPEDWINDOW) == (style & WS_OVERLAPPEDWINDOW) &&
                        GetSystemMenu(window, FALSE) == sys,
                    "title source destruction restores the live host");
        }
        return;
    }
    const DWORD original = WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX;
    auto caption = [&](bool visible) {
        auto style = DWORD(GetWindowLongW(window, GWL_STYLE));
        SetWindowLongW(window, GWL_STYLE, LONG(visible ? style | original : style & ~original));
        return !!SetWindowPos(window, nullptr, 0, 0, 0, 0,
                              SWP_NOACTIVATE | SWP_NOZORDER | SWP_NOSIZE | SWP_NOMOVE | SWP_FRAMECHANGED);
    };
    auto off = [&] { return !(DWORD(GetWindowLongW(window, GWL_STYLE)) & original); };
    Require(caption(true) && !off(), "host starts with native caption");
    int red{}, yellow{}, green{}, back{}, profile{}, changes{};
    bool allow{}, confirm = true, ordered = true;
    auto active = &first;
    NavigationCaption actions{{L"Close", [&] { ++red; }},
                              {L"Minimize", [&] { ++yellow; }},
                              {L"Maximize", [&] { ++green; }},
                              [&](bool take) {
                                  ordered &= !take || (active->row.Children().Size() == 5 &&
                                                       active->row.ColumnDefinitions().Size() == 5);
                                  if (take && !allow)
                                      return false;
                                  ++changes;
                                  return caption(!take);
                              },
                              [&] { return confirm && off(); },
                              source};
    auto attach = [&] { return Title::AttachNavigation(first.row, first.search, first.profile, actions, modal); };
    Require(first.row.XamlRoot() && first.row.XamlRoot().Content() == page, "navigation page owns the XAML viewport");
    Require(!attach() && !changes && first.restored() && !off(), "refused handoff leaves original title intact");
    allow = true;
    confirm = false;
    Require(!attach() && changes == 2 && first.restored() && !off(), "unconfirmed suppression rolls back");
    confirm = true;
    auto binding = attach();
    Require(binding && changes == 3 && ordered && off(), "native caption retired after placement");
    auto check = [&](Header const &h, bool rtl) {
        RenderFrame(source, window, root);
        auto group = h.row.Children().GetAt(4).as<c::StackPanel>();
        auto bounds = [&](x::FrameworkElement const &e) {
            return e.TransformToVisual(root).TransformBounds({0, 0, float(e.ActualWidth()), float(e.ActualHeight())});
        };
        auto area = bounds(group);
        auto close = group.Children().GetAt(0).as<c::Button>();
        std::cout << "rtl=" << rtl << " left=" << area.X << " red=" << bounds(close).X
                  << " search=" << bounds(h.search).X << " width=" << area.Width << std::endl;
        Require(off() && std::abs(area.X) < .001f && area.Width > 0 && std::abs(bounds(close).X - 8) < .001f &&
                    bounds(h.back).X >= area.Width - .5f && bounds(h.profile).X >= area.Width - .5f &&
                    bounds(h.search).X >= area.Width - .5f && bounds(h.drag).X >= area.Width - .5f &&
                    c::Grid::GetColumnSpan(h.drag) == 4 && c::Grid::GetColumnSpan(h.search) == 2 &&
                    c::Grid::GetColumn(h.profile) == (rtl ? 3 : 4),
                "physical left outside drag, search, profile and back");
        return group;
    };
    auto group = check(first, false);
    std::function<c::TextBox(x::DependencyObject const &)> editor = [&](auto const &node) -> c::TextBox {
        if (auto box = node.template try_as<c::TextBox>())
            return box;
        for (int i = 0; i < x::Media::VisualTreeHelper::GetChildrenCount(node); ++i)
            if (auto box = editor(x::Media::VisualTreeHelper::GetChild(node, i)))
                return box;
        return nullptr;
    };
    auto input = editor(first.search);
    Require(input && input.Text() == L"original input", "original suggestion editor is live");
    input.Select(2, 5);
    first.row.FlowDirection(x::FlowDirection::RightToLeft);
    Require(check(first, true) == group && changes == 3 && editor(first.search) == input &&
                input.SelectedText() == L"igina",
            "mirror retains search selection and original group");
    first.back.Click([&](auto const &, auto const &) { ++back; });
    first.profile.Click([&](auto const &, auto const &) { ++profile; });
    auto invoke = [&](c::Button const &key) {
        Invoke(key);
        RenderFrame(source, window, root);
    };
    EnableWindow(window, FALSE);
    invoke(group.Children().GetAt(0).as<c::Button>());
    EnableWindow(window, TRUE);
    Require(!red && changes == 3 && off(), "disabled navigation owner ignores red without releasing input");
    for (auto const &light : group.Children())
        invoke(light.as<c::Button>());
    invoke(first.back);
    invoke(first.profile);
    Require(red == 1 && yellow == 1 && green == 1 && back == 1 && profile == 1,
            "three lights and original business buttons each dispatch once");
    auto previous = group.Children().GetAt(0).as<c::Button>();
    auto pending = previous.Dispatcher().RunAsync(winrt::Windows::UI::Core::CoreDispatcherPriority::Normal, [previous] {
        previous.IsEnabled(true);
        Invoke(previous);
    });
    modal.Content(layer);
    Require(!previous.IsEnabled() && !group.Children().GetAt(1).as<c::Button>().IsEnabled() &&
                !group.Children().GetAt(2).as<c::Button>().IsEnabled() && off() && changes == 3,
            "populating a visible frame suspends all commands without a native transition");
    modal.Visibility(x::Visibility::Collapsed);
    auto liveRed = group.Children().GetAt(0).as<c::Button>();
    Require(check(first, true) == group && liveRed != previous && liveRed.IsEnabled() && red == 1 &&
                pending.Status() == winrt::Windows::Foundation::AsyncStatus::Completed && changes == 3,
            "same-turn dismissal invalidates a queued close without replacing the row");
    modal.Visibility(x::Visibility::Visible);
    binding->Refresh();
    Require(!liveRed.IsEnabled() && off() && changes == 3 && check(first, true) == group &&
                editor(first.search) == input && input.SelectedText() == L"igina",
            "modal refresh keeps native controls retired and search selection intact");
    modal.Content(nullptr);
    liveRed = group.Children().GetAt(0).as<c::Button>();
    Require(liveRed.IsEnabled() && off() && changes == 3, "empty visible frame resumes commands");
    overlay.Visibility(x::Visibility::Visible);
    Require(first.restored() && !off() && changes == 4, "overlapping body releases caption");
    overlay.Visibility(x::Visibility::Collapsed);
    Require(off() && changes == 5 && check(first, true) == group, "overlay dismissal restores the title");
    auto nextRed = group.Children().GetAt(0).as<c::Button>();
    Require(nextRed != liveRed && !liveRed.IsEnabled() && !liveRed.IsHitTestVisible() && changes == 5 && off(),
            "same-turn modal return retires the navigation button");
    // A cached provider cannot bypass identity checks by re-enabling its detached button.
    liveRed.IsEnabled(true);
    invoke(liveRed);
    Require(red == 1 && editor(first.search) == input && input.SelectedText() == L"igina",
            "retained navigation button cannot close a recovered title");
    auto stale = group.Children().GetAt(0).as<c::Button>();
    root.Children().SetAt(0, replacement.row);
    active = &replacement;
    c::Frame nextModal;
    c::Grid::SetRowSpan(nextModal, 2);
    nextModal.Content(c::Page());
    root.Children().SetAt(2, nextModal);
    Require(binding->RebindNavigation(replacement.row, replacement.search, replacement.profile, nextModal) &&
                changes == 5 && first.restored(),
            "replacement keeps native handoff");
    auto fresh = check(replacement, false);
    Require(!fresh.Children().GetAt(0).as<c::Button>().IsEnabled(), "new active overlay owns replacement input");
    nextModal.Content(nullptr);
    modal.Content(layer);
    Require(fresh.Children().GetAt(0).as<c::Button>().IsEnabled() && off() && changes == 5,
            "retired overlay no longer affects the replacement title");
    Invoke(stale);
    invoke(fresh.Children().GetAt(0).as<c::Button>());
    Require(red == 2, "previous template cannot close the current window");
    confirm = false;
    invoke(fresh.Children().GetAt(0).as<c::Button>());
    Require(red == 2, "lost native ownership blocks an action before refresh");
    binding->Refresh();
    Require(!off() && changes == 6 && replacement.restored(), "lost native ownership releases the layout");
    confirm = true;
    binding->Refresh();
    Require(off() && changes == 7, "a new host notification reclaims the title");
    page.Padding({8, 0, 0, 0});
    Require(!off() && changes == 8 && replacement.restored(), "inset navigation page releases the title");
    page.Padding({});
    Require(off() && changes == 9, "removing the page inset restores layout ownership");
    binding->Close();
    Require(!off() && changes == 10 && ordered && replacement.restored(), "reversible native and XAML handoff");
    auto take = actions.reserve;
    actions.reserve = [&](bool value) {
        bool result = take(value);
        if (value && binding)
            binding->Close();
        return result;
    };
    actions.minimize = actions.maximizeRestore = {};
    binding.reset();
    nextModal.Visibility(x::Visibility::Collapsed);
    binding = Title::AttachNavigation(replacement.row, replacement.search, replacement.profile, actions);
    Require(binding && off() && replacement.row.Children().GetAt(4).as<c::StackPanel>().Children().Size() == 1,
            "single-close window exposes only its supported action");
    overlay.Visibility(x::Visibility::Visible);
    overlay.Visibility(x::Visibility::Collapsed);
    Require(!off() && changes == 14 && replacement.restored(), "closing inside handoff returns native control once");
    source.Content(nullptr);
}

// Keep the original UserControl between an auto title row and a separate
// address field / body. Only this fixture measures the resulting positions.
struct InsetHeader {
    c::UserControl control;
    c::Grid row;
    c::ColumnDefinition left, middle, right;
    c::TextBlock text;
    bool direct;
    explicit InsetHeader(bool bare = false) : direct(bare) {
        left.Width({0, x::GridUnitType::Pixel});
        right.Width({0, x::GridUnitType::Pixel});
        for (auto const &col : {left, middle, right})
            row.ColumnDefinitions().Append(col);
        text.Text(L"Original title");
        text.Margin({8, 8, 8, 8});
        c::Grid::SetColumn(text, 1);
        row.Children().Append(text);
        if (!direct)
            control.Content(row);
    }
    x::FrameworkElement Element() const {
        return direct ? row.as<x::FrameworkElement>() : control.as<x::FrameworkElement>();
    }
    bool original() const {
        auto cols = row.ColumnDefinitions();
        return (direct ? !control.Content() : control.Content() == row) && cols.Size() == 3 && cols.GetAt(0) == left &&
               cols.GetAt(1) == middle && cols.GetAt(2) == right && c::Grid::GetColumn(text) == 1 &&
               row.Children().Size() == 1 && row.Children().GetAt(0) == text;
    }
};

void CheckDiscoveredBack(x::Hosting::DesktopWindowXamlSource const &source, HWND window, wchar_t const *library,
                         bool wrapped, bool parallel, bool direct) {
    using namespace styler;
    InsetHeader title(direct);
    c::Grid root;
    c::RowDefinition top;
    top.Height({1, x::GridUnitType::Auto});
    root.RowDefinitions().Append(top);
    root.RowDefinitions().Append(c::RowDefinition());
    title.left.Width({1, x::GridUnitType::Auto});
    title.right.Width({24, x::GridUnitType::Pixel});
    c::Button back;
    back.Content(winrt::box_value(L"Original back"));
    back.IsEnabled(false);
    c::Grid slot;
    if (wrapped)
        slot.Children().Append(back);
    x::FrameworkElement leading = wrapped ? slot.as<x::FrameworkElement>() : back.as<x::FrameworkElement>();
    if (parallel) {
        title.left.Width({48, x::GridUnitType::Pixel});
        back.HorizontalAlignment(x::HorizontalAlignment::Left);
        back.Width(44);
    } else
        title.row.Children().InsertAt(0, leading);
    root.Children().Append(title.Element());
    c::TextBox body;
    body.Text(L"Original body");
    c::Grid::SetRow(body, 1);
    if (parallel) {
        c::Grid pane;
        c::RowDefinition header;
        header.Height({1, x::GridUnitType::Auto});
        pane.RowDefinitions().Append(header);
        pane.RowDefinitions().Append(c::RowDefinition());
        c::Grid::SetRowSpan(pane, 2);
        pane.Children().Append(slot);
        pane.Children().Append(body);
        root.Children().Append(pane);
    } else
        root.Children().Append(body);
    c::Frame modal;
    c::Grid::SetRowSpan(modal, 2);
    root.Children().Append(modal);
    source.Content(root);
    int closes{}, backs{};
    back.Click([&](auto const &, auto const &) { ++backs; });
    Require(!!SetWindowSubclass(window, CancelDesktopClose, 1, DWORD_PTR(&closes)), "observe window close");
    AdapterContextV1 ctx;
    auto original = [&] {
        return (GetWindowLongW(window, GWL_STYLE) & WS_CAPTION) == WS_CAPTION &&
               !GetPropW(window, DwmCaption::retiredKey) && title.row.ColumnDefinitions().Size() == 3 &&
               title.row.Children().Size() == (parallel ? 1u : 2u) && c::Grid::GetColumn(title.text) == 1 &&
               (!parallel || slot.ReadLocalValue(c::Grid::PaddingProperty()) == x::DependencyProperty::UnsetValue()) &&
               leading.ReadLocalValue(c::Grid::ColumnProperty()) == x::DependencyProperty::UnsetValue() &&
               back.ReadLocalValue(c::Grid::ColumnProperty()) == x::DependencyProperty::UnsetValue();
    };
    auto identify = [&](wchar_t const *id) { x::Automation::AutomationProperties::SetAutomationId(back, id); };
    auto render = [&] { RenderFrame(source, window, root); };
    if (library) {
        const auto plugin =
            LoadLibraryExW(library, nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
        const auto probe = reinterpret_cast<AdapterProbeV1>(GetProcAddress(plugin, "MacdowsTitleLayoutProbeV1"));
        const auto attach = reinterpret_cast<AdapterAttachV1>(GetProcAddress(plugin, "MacdowsTitleLayoutAttachV1"));
        ctx.window = window;
        ctx.owner = CreateWindowExW(0, L"STATIC", L"Test controller", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr,
                                    GetModuleHandleW(nullptr), nullptr);
        ctx.adapterId = 296;
        Require(plugin && probe && attach && ctx.owner, "load desktop XAML adapter");
        Require(probe(&ctx) == ERROR_NOT_SUPPORTED && original(), "unidentified toolbar leaves the native caption");
        identify(L"NavigationViewBackButton");
        if (wrapped) {
            slot.Children().Append(c::Button());
            Require(probe(&ctx) == ERROR_NOT_SUPPORTED && original(), "mixed navigation tools stay native");
            slot.Children().RemoveAtEnd();
        }
        title.Element().Margin({8, 0, 0, 0});
        Require(probe(&ctx) == ERROR_NOT_SUPPORTED && original(), "inset host cannot shift physical left");
        title.Element().Margin({});
        if (!direct) {
            title.control.Padding({8, 0, 0, 0});
            Require(probe(&ctx) == ERROR_NOT_SUPPORTED && original(), "inset wrapper cannot shift physical left");
            title.control.Padding({});
        }
        Require(probe(&ctx) == ERROR_SUCCESS && original(), "read-only recognition of the dedicated back row");
        Require(SetPropW(window, RequestProperty, ctx.owner) && attach(&ctx) == ERROR_SUCCESS &&
                    GetPropW(window, OwnerProperty) == ctx.owner,
                "production back title attach");
        RemovePropW(window, RequestProperty);
        Require(!IsWindowVisible(window) && GetPropW(window, DwmCaption::retiredKey) &&
                    !(GetWindowLongW(window, GWL_STYLE) & WS_DLGFRAME),
                "native input retired before show");
    } else {
        identify(L"NavigationViewBackButton");
    }
    render();
    if (!library) {
        std::cout << "desktop adapter=" << UINT_PTR(GetPropW(window, AdapterProperty)) << std::endl;
        Require(GetPropW(window, OwnerLeaseProperty) && UINT_PTR(GetPropW(window, AdapterProperty)) == 296 &&
                    GetPropW(window, DwmCaption::retiredKey),
                "desktop discovery by first rendering");
    }
    SetWindowTextW(window, L"Changed outer window title");
    Require(title.text.Text() == L"Original title", "host text is never overwritten by the system title");
    auto strip = [&] { return title.row.Children().GetAt(parallel ? 1 : 2).as<c::StackPanel>(); };
    auto red = [&] { return strip().Children().GetAt(0).as<c::Button>(); };
    auto left = [&](x::FrameworkElement const &e) { return e.TransformToVisual(root).TransformPoint({}).X; };
    RECT visibleFrame{};
    winrt::check_hresult(DwmGetWindowAttribute(window, DWMWA_EXTENDED_FRAME_BOUNDS, &visibleFrame, sizeof(visibleFrame)));
    HWND titleBridge{};
    winrt::check_hresult(source.as<IDesktopWindowXamlSourceNative>()->get_WindowHandle(&titleBridge));
    POINT titleOrigin{};
    winrt::check_bool(ClientToScreen(titleBridge, &titleOrigin));
    const auto titleScale = root.XamlRoot().RasterizationScale();
    const double insetPixels = titleOrigin.x - visibleFrame.left;
    Require(strip().Children().Size() == 3 && strip().ActualWidth() == 68 &&
                std::abs((left(red()) - 8) * titleScale + insetPixels) <= .5 &&
                left(back) >= strip().ActualWidth() - .5 && left(title.text) >= left(back) + back.ActualWidth() - .5 &&
                !back.IsEnabled(),
            "three left lights preserve the back and title slots");
    if (parallel)
        Require(slot.Children().GetAt(0) == back && std::abs(left(body)) < 1 &&
                    std::abs(slot.Padding().Left - strip().ActualWidth()) < 1,
                "separate navigation grid reserves only the actual lamp width");
    else if (wrapped)
        Require(slot.Children().GetAt(0) == back && c::Grid::GetColumn(slot) == 1 &&
                    back.ReadLocalValue(c::Grid::ColumnProperty()) == x::DependencyProperty::UnsetValue(),
                "only the original navigation container moves");
    back.IsEnabled(true);
    Invoke(back);
    render();
    Require(backs == 1 && !closes, "back stays independent");
    if (!library) {
        RemoveWindowSubclass(window, CancelDesktopClose, 1);
        source.Close();
        return;
    }
    modal.Content(c::Page());
    render();
    Require(!red().IsEnabled(), "modal page suspends window commands");
    modal.Content(nullptr);
    render();
    Require(red().IsEnabled(), "dismissal restores window commands");
    auto stale = red();
    identify(L"DocumentAction");
    render();
    Require(original(), "reassigned back command releases native input and columns");
    identify(L"NavigationViewBackButton");
    render();
    Require(GetPropW(window, DwmCaption::retiredKey) && red() != stale, "back identity restores fresh lights");
    stale.IsEnabled(true);
    Invoke(stale);
    render();
    Require(!closes && body.Text() == L"Original body", "retained old button cannot close");
    Invoke(red());
    render();
    Require(closes == 1 && backs == 1 && IsWindowVisible(window), "native close veto retained");
    Require(SendMessageW(window, DetachMessage(), WPARAM(ctx.owner), 0) == Acknowledged && original(),
            "restore original frame, columns and navigation");
    RemoveWindowSubclass(window, CancelDesktopClose, 1);
    DestroyWindow(ctx.owner);
    source.Close();
}

void CheckCoreInset(bool secondary, bool conflict, bool parallel, bool direct) {
    using Result = CorePresenterSession::Result;
    using State = NavigationCaption::State;
    auto host = x::Window::Current();
    auto core = host.CoreWindow();
    HWND window{};
    winrt::check_hresult(core.as<ICoreWindowInterop>()->get_WindowHandle(&window));
    Require(window && !core.Visible() &&
                SetWindowPos(window, nullptr, 0, 0, 820, 360, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE),
            "hidden CoreWindow test viewport");
    auto pump = [] {
        auto end = GetTickCount64() + 160;
        while (GetTickCount64() < end) {
            MSG msg{};
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE))
                DispatchMessageW(&msg);
            MsgWaitForMultipleObjects(0, nullptr, FALSE, 10, QS_ALLINPUT);
        }
    };
    struct Surface {
        InsetHeader header;
        c::TextBox body;
        c::Grid root;
        c::Page page;
        c::Frame frame;
        Surface(int count, bool bare = false) : header(bare) {
            c::RowDefinition first;
            first.Height({1, x::GridUnitType::Auto});
            root.RowDefinitions().Append(first);
            for (int i = 1; i < count; ++i)
                root.RowDefinitions().Append(c::RowDefinition());
            c::Grid::SetRow(body, 1);
            body.Text(L"Body content");
            root.Children().Append(header.Element());
            root.Children().Append(body);
            page.Content(root);
        }
        x::UIElement Tree(bool framed) {
            if (!framed)
                return page;
            frame.Content(page);
            return frame;
        }
        c::StackPanel Lights() {
            return header.row.Children().GetAt(1).as<c::StackPanel>();
        }
    } first(2, direct), live(secondary ? 4 : 3), next(2);
    bool held{}, revokeOnQuery{}, revoked{};
    int changes{}, red{}, yellow{}, green{}, writes{};
    auto minimize = secondary ? State::Absent : State::Enabled;
    auto maximize = secondary ? State::Absent : State::Enabled;
    NavigationCaption commands{{L"Close", [&] { ++red; }},
                               {L"Minimize", [&] { ++yellow; },
                                [&] {
                                    if (revokeOnQuery)
                                        revoked = true;
                                    return minimize;
                                }},
                               {L"Maximize", [&] { ++green; }, [&] { return maximize; }},
                               [&](bool take) {
                                   held = take;
                                   ++changes;
                                   return true;
                               },
                               [&] { return held && !revoked; }};
    CorePresenterSession view(commands);
    if (parallel) {
        c::Grid pane, slot;
        c::RowDefinition top;
        top.Height({1, x::GridUnitType::Auto});
        pane.RowDefinitions().Append(top);
        pane.RowDefinitions().Append(c::RowDefinition());
        c::Grid::SetRowSpan(pane, 2);
        c::Button back;
        back.Name(L"NavigationViewBackButton");
        back.HorizontalAlignment(x::HorizontalAlignment::Left);
        back.Width(44);
        back.Height(36);
        back.IsEnabled(false);
        int backs{};
        back.Click([&](auto const &, auto const &) { ++backs; });
        slot.Children().Append(back);
        pane.Children().Append(slot);
        first.root.Children().RemoveAtEnd();
        pane.Children().Append(first.body);
        first.root.Children().Append(pane);
        first.header.left.Width({48, x::GridUnitType::Pixel});
        first.body.Select(1, 3);
        Require(view.SetContent(first.Tree(true)) == Result::Lights && held && changes == 1,
                "separate navigation branch reserves the hidden caption");
        host.Activate();
        pump();
        auto strip = first.Lights();
        auto edge = [&](x::FrameworkElement const &e) {
            return e.TransformToVisual(first.root).TransformPoint({0, 0}).X;
        };
        auto aligned = [&] {
            return std::abs(edge(strip)) < 1 && strip.ActualWidth() > 0 &&
                   std::abs(edge(back) - strip.ActualWidth()) < 1 &&
                   edge(first.header.text) >= edge(back) + back.ActualWidth() - .5 && std::abs(edge(first.body)) < 1;
        };
        Require(aligned() && !back.IsEnabled(), "back and title align without shifting body");
        back.IsEnabled(true);
        Invoke(back);
        Invoke(strip.Children().GetAt(0).as<c::Button>());
        pump();
        Require(backs == 1 && red == 1 && !yellow && !green, "navigation and caption dispatch independently");
        revokeOnQuery = true;
        Invoke(strip.Children().GetAt(1).as<c::Button>());
        pump();
        Require(revoked && !yellow, "frame handback during permission query cancels pending activation");
        revokeOnQuery = revoked = false;
        auto width = strip.ActualWidth();
        maximize = State::Absent;
        view.Refresh();
        pump();
        Require(aligned() && strip.ActualWidth() < width && changes == 1, "reserved space follows measured lights");
        auto old = strip.Children().GetAt(0).as<c::Button>();
        slot.Background(x::Media::SolidColorBrush({0, 0, 0, 0}));
        Require(!held && first.header.original() &&
                    slot.ReadLocalValue(c::Grid::PaddingProperty()) == x::DependencyProperty::UnsetValue(),
                "hit-test surface restores original layout");
        slot.Background(nullptr);
        pump();
        Require(held && changes == 3 && aligned(), "navigation layer recovery");
        Require(!old.IsEnabled() && !old.IsHitTestVisible(), "retired navigation light rejects input");
        InvokeRetired(old);
        pump();
        Require(red == 1, "retired caption does not dispatch");
        slot.Padding({13, 0, 0, 0});
        Require(!held && slot.Padding().Left == 13 && first.header.original(), "host padding takes precedence");
        slot.ClearValue(c::Grid::PaddingProperty());
        pump();
        Require(held && aligned(), "host returns slot");
        view.Close();
        Require(!held && first.header.original() && slot.Children().GetAt(0) == back &&
                    slot.ReadLocalValue(c::Grid::PaddingProperty()) == x::DependencyProperty::UnsetValue() &&
                    first.body.SelectedText() == L"ody",
                "restore parent, selection and unset padding");
        return;
    }
    if (conflict) {
        auto extra = c::Button();
        first.root.Children().Append(extra);
        Require(view.SetContent(first.Tree(true)) == Result::Native && first.header.original() && !changes,
                "ambiguous first row preserves native controls");
        Require(view.Commit([&] { first.root.Children().RemoveAtEnd(); }) == Result::Lights && held && changes == 1,
                "unambiguous refreshed row takes ownership");
        first.header.control.Content(nullptr);
        Require(!held && changes == 2 && first.header.row.ColumnDefinitions().Size() == 3,
                "direct template disconnect immediately restores native routing");
        first.header.control.Content(first.header.row);
        Require(held && changes == 3 && first.header.row.ColumnDefinitions().Size() == 4,
                "direct template reconnect recovers lights");
        Require(view.Commit([&] { first.page.Padding({10, 0, 0, 0}); }) == Result::Native && first.header.original() &&
                    !held && changes == 4,
                "inset parent cannot shift physical left");
        Require(view.Commit([&] { first.page.Padding({}); }) == Result::Lights && held && changes == 5,
                "restored parent layout recovers title");
        c::Border shell;
        c::Button back;
        back.Content(winrt::box_value(L"Back"));
        back.IsEnabled(false);
        int backs{};
        back.Click([&](auto const &, auto const &) { ++backs; });
        auto &header = live.header;
        header.left.Width({1, x::GridUnitType::Auto});
        header.row.Children().InsertAt(0, back);
        shell.Child(live.page);
        Require(view.SetContent(shell) == Result::Native && !held && changes == 6 && first.header.original(),
                "unidentified leading action leaves the native title intact");
        Require(view.Commit([&] {
            x::Automation::AutomationProperties::SetAutomationId(back, L"NavigationViewBackButton");
        }) == Result::Lights &&
                    held && changes == 7 && !back.IsEnabled(),
                "navigation owns the back command");
        host.Activate();
        pump();
        auto strip = header.row.Children().GetAt(2).as<c::StackPanel>();
        auto edge = [&](x::FrameworkElement const &e) { return e.TransformToVisual(shell).TransformPoint({0, 0}).X; };
        Require(std::abs(edge(strip)) < 1 && strip.ActualWidth() > 0 && edge(back) >= strip.ActualWidth() - .5 &&
                    edge(header.text) >= edge(back) + back.ActualWidth() - .5,
                "back, title and lights have separate layout slots");
        back.IsEnabled(true);
        Invoke(back);
        pump();
        Require(backs == 1 && !red && !yellow && !green, "navigation dispatch remains independent");
        Require(view.Commit([&] { shell.Padding({8, 0, 0, 0}); }) == Result::Native && !held && changes == 8 &&
                    header.row.ColumnDefinitions().Size() == 3 && c::Grid::GetColumn(header.text) == 1 &&
                    back.ReadLocalValue(c::Grid::ColumnProperty()) == x::DependencyProperty::UnsetValue(),
                "a shifted shell restores the original back and title columns");
        view.Close();
        Require(!held && changes == 8, "release after recovery");
        return;
    }
    Require(view.SetContent(first.Tree(!secondary)) == Result::Lights && held && changes == 1,
            "hidden title ready before activation");
    CorePresenterSession other(commands);
    Require(other.AttachCurrent() == Result::Rejected && changes == 1, "hidden tree cannot be adopted");
    Require(other.SetContent(c::Grid()) == Result::Rejected, "duplicate hidden assignment rejected");
    Require(view.SetContent(live.Tree(true)) == Result::Lights && first.header.original() && changes == 1,
            "pre-show whole root replacement retains reservation");
    Require(view.Commit([&] {
        ++writes;
        live.header.control.FlowDirection(x::FlowDirection::RightToLeft);
        live.header.left.Width({15, x::GridUnitType::Pixel});
    }) == Result::Lights &&
                changes == 1 && writes == 1,
            "hidden refresh committed once");
    int renders{}, leaked{};
    auto token = x::Media::CompositionTarget::Rendering([&](auto const &, auto const &) {
        ++renders;
        if (!held || live.header.row.ColumnDefinitions().Size() != 4 || live.header.row.Children().Size() != 2)
            ++leaked;
    });
    host.Activate();
    pump();
    x::Media::CompositionTarget::Rendering(token);
    Require(renders && !leaked, "no missing lights on first rendering");
    auto strip = live.Lights();
    auto light = [&](unsigned i) { return strip.Children().GetAt(i).as<c::Button>(); };
    auto old = light(0);
    auto bounds =
        old.TransformToVisual(live.root).TransformBounds({0, 0, float(old.ActualWidth()), float(old.ActualHeight())});
    std::cout << "edge=" << bounds.X << " slot=" << bounds.Width << " group=" << strip.ActualWidth() << std::endl;
    Require(std::abs(bounds.X - 8) < 1 && bounds.Width == 20 &&
                styler::island::XamlLight::Dot(old).ActualWidth() == 12 &&
                strip.ActualWidth() == (secondary ? 28 : 68),
            "red at physical left and standard command slots");
    live.body.Select(1, 4);
    live.header.control.RequestedTheme(x::ElementTheme::Dark);
    live.header.control.FlowDirection(x::FlowDirection::LeftToRight);
    minimize = State::Enabled;
    maximize = State::Absent;
    view.Refresh();
    pump();
    Require(strip.ActualWidth() == 48 && live.body.SelectionLength() == 4 && live.Lights() == strip,
            "two-key refresh keeps body selection");
    maximize = State::Disabled;
    view.Refresh();
    pump();
    Require(strip.ActualWidth() == 68 && !light(2).IsEnabled(), "disabled command retains grey slot");
    maximize = State::Enabled;
    view.Refresh();
    pump();
    for (unsigned i = 0; i < 3; ++i) {
        Invoke(light(i));
        pump();
    }
    Require(red == 1 && yellow == 1 && green == 1 && changes == 1, "real light peers dispatch once");
    Require(view.Commit([&] {
        ++writes;
        live.frame.Content(next.page);
    }) == Result::Lights &&
                live.header.original() && held && changes == 1 && writes == 2,
            "navigation releases old page only");
    pump();
    Invoke(old);
    pump();
    Require(red == 1, "stale peer cannot dispatch");
    Require(view.Commit([&] { next.header.control.Content(nullptr); }) == Result::Native && !held && changes == 2 &&
                next.header.row.ColumnDefinitions().Size() == 3,
            "empty template returns routing");
    Require(view.Commit([&] { next.header.control.Content(next.header.row); }) == Result::Lights && held &&
                changes == 3,
            "rebuilt title reacquired");
    view.Close();
    view.Close();
    Require(!held && changes == 4 && next.header.original(), "exact restoration and one release");
    auto existing = next.page.XamlRoot().Content();
    Require(existing && existing == live.frame, "current visible frame identity");
    next.body.Select(2, 3);
    Require(other.AttachCurrent() == Result::Lights && held && changes == 5 &&
                other.AttachCurrent() == Result::Rejected,
            "adopt visible content exactly once");
    pump();
    Require(next.page.XamlRoot().Content() == existing && next.body.SelectionLength() == 3 &&
                next.Lights().ActualWidth() == 68,
            "live attachment preserves the original page and selection");
    auto adopted = next.Lights().Children().GetAt(1).as<c::Button>();
    Invoke(adopted);
    pump();
    Require(yellow == 2, "adopted command routed once");
    other.Close();
    Invoke(adopted);
    pump();
    Require(!held && changes == 6 && next.header.original() && yellow == 2 &&
                next.page.XamlRoot().Content() == existing,
            "live detach retires peers without replacing the page");
    std::cout << "CoreWindow inset OK" << std::endl;
}

void CheckInsetTitle(x::Hosting::DesktopWindowXamlSource const &source, HWND window) {
    using Header = InsetHeader;
    Header first, next;
    c::Page page;
    c::Grid root;
    c::RowDefinition top;
    top.Height({1, x::GridUnitType::Auto});
    root.RowDefinitions().Append(top);
    c::RowDefinition second;
    second.Height({1, x::GridUnitType::Auto});
    root.RowDefinitions().Append(second);
    root.RowDefinitions().Append(c::RowDefinition());
    c::TextBox address;
    address.Text(L"Original input");
    c::Grid::SetRow(address, 1);
    c::Button action;
    action.Content(winrt::box_value(L"Body command"));
    c::Grid::SetRow(action, 2);
    root.Children().Append(first.control);
    root.Children().Append(address);
    root.Children().Append(action);
    page.Content(root);
    source.Content(page);
    constexpr DWORD caption = WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX;
    auto native = [&](bool on) {
        auto flags = DWORD(GetWindowLongW(window, GWL_STYLE));
        SetWindowLongW(window, GWL_STYLE, LONG(on ? flags | caption : flags & ~caption));
        return !!SetWindowPos(window, nullptr, 0, 0, 0, 0,
                              SWP_NOACTIVATE | SWP_NOZORDER | SWP_NOSIZE | SWP_NOMOVE | SWP_FRAMECHANGED);
    };
    auto off = [&] { return !(DWORD(GetWindowLongW(window, GWL_STYLE)) & caption); };
    Require(native(true) && !off(), "native caption available before host handoff");
    int red{}, yellow{}, green{}, body{}, changes{};
    bool allow{}, ordered = true;
    action.Click([&](auto const &, auto const &) { ++body; });
    auto active = &first;
    NavigationCaption commands{{L"Close", [&] { ++red; }},
                               {L"Minimize", [&] { ++yellow; }},
                               {L"Maximize", [&] { ++green; }},
                               [&](bool take) {
                                   ordered &= !take || (active->row.Children().Size() == 2 &&
                                                        active->row.ColumnDefinitions().Size() == 4);
                                   if (take && !allow)
                                       return false;
                                   ++changes;
                                   return native(!take);
                               },
                               off,
                               source};
    auto attach = [&] { return Title::AttachInsetTitle(first.control, commands); };
    Require(!attach() && first.original() && !off() && !changes, "handoff refusal keeps original inset title");
    allow = true;
    first.control.HorizontalAlignment(x::HorizontalAlignment::Center);
    Require(!attach() && first.original() && !changes, "centered title rejected");
    first.control.HorizontalAlignment(x::HorizontalAlignment::Stretch);
    auto binding = attach();
    Require(binding && off() && changes == 1 && ordered, "inset title mounted before native retirement");
    auto frame = [&] { RenderFrame(source, window, root); };
    auto check = [&](Header const &title, bool rtl, unsigned count = 3) {
        frame();
        auto group = title.row.Children().GetAt(1).as<c::StackPanel>();
        auto bounds = [&](x::FrameworkElement const &e) {
            return e.TransformToVisual(root).TransformBounds({0, 0, float(e.ActualWidth()), float(e.ActualHeight())});
        };
        auto area = bounds(group);
        auto close = group.Children().GetAt(0).as<c::Button>();
        std::cout << "rtl=" << rtl << " left=" << area.X << " red=" << bounds(close).X
                  << " text=" << bounds(title.text).X << " width=" << area.Width << std::endl;
        auto cols = title.row.ColumnDefinitions();
        unsigned start = rtl ? 0 : 1;
        Require(off() && std::abs(area.X) < .001f && area.Width > 0 && std::abs(bounds(close).X - 8) < .001f &&
                    bounds(title.text).X >= area.Width - .5f && bounds(address).X == 0 &&
                    group.Children().Size() == count && cols.Size() == 4 && cols.GetAt(start) == title.left &&
                    cols.GetAt(start + 1) == title.middle && cols.GetAt(start + 2) == title.right &&
                    c::Grid::GetColumn(title.text) == int(start + 1) && title.row.Children().GetAt(0) == title.text,
                "physical left edge, untouched body and original inset definitions");
        return group;
    };
    auto lights = check(first, false);
    address.Select(1, 4);
    first.text.Text(L"Updated title");
    first.left.Width({19, x::GridUnitType::Pixel});
    first.right.Width({41, x::GridUnitType::Pixel});
    first.control.RequestedTheme(x::ElementTheme::Dark);
    first.control.FlowDirection(x::FlowDirection::RightToLeft);
    Require(check(first, true) == lights && changes == 1 && address.SelectionLength() == 4 &&
                first.text.Text() == L"Updated title",
            "mirroring and refreshed insets retain title and input");
    for (auto const &child : lights.Children()) {
        Invoke(child.as<c::Button>());
        frame();
    }
    Invoke(action);
    frame();
    Require(red == 1 && yellow == 1 && green == 1 && body == 1, "window and body commands remain separate");
    auto old = lights.Children().GetAt(0).as<c::Button>();
    root.Children().SetAt(0, next.control);
    active = &next;
    Require(binding->RebindInsetTitle(next.control) && off() && changes == 1 && first.original() &&
                first.left.Width().Value == 19 && first.right.Width().Value == 41,
            "replacement preserves native suppression and restores updated insets");
    auto current = check(next, false);
    Invoke(old);
    frame();
    Require(red == 1 && current != lights, "retired title cannot close the current window");
    next.control.Padding({10, 0, 0, 0});
    Require(!off() && next.original() && changes == 2, "padded title returns native controls");
    next.control.Padding({});
    Require(check(next, false) == current && changes == 3, "restored full width reuses the lights");
    c::Button extra;
    extra.Click([&](auto const &, auto const &) { ++body; });
    next.row.Children().Append(extra);
    Invoke(current.Children().GetAt(0).as<c::Button>());
    frame();
    binding->Refresh();
    Require(red == 1 && !off() && changes == 4 && extra.IsEnabled() && next.row.Children().Size() == 2,
            "unknown title action blocks stale close and receives original routing");
    Invoke(extra);
    frame();
    Require(body == 2, "additional business action is usable");
    next.row.Children().RemoveAtEnd();
    binding->Refresh();
    Require(check(next, false) == current && changes == 5, "collection repair restores the title");
    binding->Close();
    Require(next.original() && !off() && changes == 6 && ordered, "detach restores title and native caption");
    commands.minimize = commands.maximizeRestore = {};
    auto single = Title::AttachInsetTitle(next.control, commands);
    Require(single && check(next, false, 1).Children().Size() == 1, "single-close title has only red");
    single->Close();
    Require(next.original() && !off() && changes == 8, "single-close title restores original controls");
    source.Content(nullptr);
}

void CheckPageIconTitle(x::Hosting::DesktopWindowXamlSource const &source, HWND window) {
    struct Header {
        c::Grid row;
        c::Image icon;
        c::TextBlock label;
        explicit Header(bool declared) {
            icon.HorizontalAlignment(x::HorizontalAlignment::Left);
            icon.Width(16);
            icon.Height(16);
            icon.Margin({16, 0, 0, 0});
            label.VerticalAlignment(x::VerticalAlignment::Center);
            label.Margin({48, 0, 0, 0});
            label.Text(L"Title");
            if (declared) {
                c::Grid::SetColumn(icon, 1);
                c::Grid::SetColumn(label, 1);
            }
            row.Children().Append(icon);
            row.Children().Append(label);
        }
        bool restored(bool declared) const {
            auto original = [&](x::FrameworkElement const &e) {
                return declared ? c::Grid::GetColumn(e) == 1
                                : e.ReadLocalValue(c::Grid::ColumnProperty()) == x::DependencyProperty::UnsetValue();
            };
            return row.ColumnDefinitions().Size() == 0 && row.Children().Size() == 2 &&
                   row.Children().GetAt(0) == icon && row.Children().GetAt(1) == label && original(icon) &&
                   original(label);
        }
    } first(true), next(false);
    c::Page page;
    c::Grid root, body;
    c::RowDefinition top;
    top.Height({32, x::GridUnitType::Pixel});
    root.RowDefinitions().Append(top);
    root.RowDefinitions().Append(c::RowDefinition());
    c::ContentDialog dialog;
    dialog.Title(winrt::box_value(L"About"));
    dialog.CloseButtonText(L"OK");
    c::HyperlinkButton link;
    link.Content(winrt::box_value(L"Details"));
    dialog.Content(link);
    root.Children().Append(dialog);
    root.Children().Append(first.row);
    c::Grid::SetRow(body, 1);
    int clicked{};
    c::Button action;
    action.Content(winrt::box_value(L"Options"));
    action.Click([&](auto const &, auto const &) { ++clicked; });
    body.Children().Append(action);
    root.Children().Append(body);
    page.Content(root);
    c::Frame frame;
    frame.Content(page);
    source.Content(frame);
    frame.ApplyTemplate();
    root.UpdateLayout();
    auto commands = DesktopCaption::Commands(source, L"Close", L"Minimize", L"Maximize or restore");
    auto hidden = [&] {
        TITLEBARINFOEX info{sizeof(info)};
        SendMessageW(window, WM_GETTITLEBARINFOEX, 0, reinterpret_cast<LPARAM>(&info));
        for (int i : {2, 3, 5}) {
            const auto mask = STATE_SYSTEM_INVISIBLE | STATE_SYSTEM_UNAVAILABLE;
            if ((info.rgstate[i] & mask) != mask || !IsRectEmpty(&info.rgrect[i]))
                return false;
        }
        return !(GetWindowLongW(window, GWL_STYLE) & WS_DLGFRAME);
    };
    auto binding = Title::AttachPageIconTitle(page, first.row, commands);
    Require(binding && !IsWindowVisible(window) && hidden(), "page title and original controls before first show");
    auto check = [&](Header const &h, int col) {
        RenderFrame(source, window, root);
        auto group = h.row.Children().GetAt(2).as<c::StackPanel>();
        auto bounds = [&](x::FrameworkElement const &e) {
            return e.TransformToVisual(root).TransformBounds({0, 0, float(e.ActualWidth()), float(e.ActualHeight())});
        };
        auto red = bounds(group.Children().GetAt(0).as<c::Button>());
        auto strip = bounds(group);
        Require(hidden() && group.Children().Size() == 3 && red.Width > 0 && std::abs(red.X - 8) < .5f &&
                    std::abs(strip.X) < .5f && bounds(h.icon).X >= strip.Width - .5f &&
                    bounds(h.label).X >= strip.Width - .5f && c::Grid::GetColumn(h.icon) == col &&
                    c::Grid::GetColumn(h.label) == col && h.row.Children().GetAt(0) == h.icon &&
                    h.row.Children().GetAt(1) == h.label,
                "red leads, existing image and label share remaining column");
        return group.Children().GetAt(2).as<c::Button>();
    };
    auto green = check(first, 1);
    first.label.Text(L"Updated title");
    first.row.FlowDirection(x::FlowDirection::RightToLeft);
    Require(green == check(first, 0), "mirror and rename keep live commands");
    ExerciseCaptionPopup(window);
    Invoke(green);
    RenderFrame(source, window, root);
    Require(IsZoomed(window) && hidden(), "maximize via native system command");
    Invoke(green);
    Invoke(action);
    RenderFrame(source, window, root);
    Require(!IsZoomed(window) && clicked == 1 && hidden(), "restore and original body command");
    Invoke(green);
    Require(IsZoomed(window), "second maximize");
    ExerciseCaptionPopup(window);
    Invoke(green);
    RenderFrame(source, window, root);
    Require(!IsZoomed(window) && green.IsEnabled() && hidden(), "maximize available after maximized menu");
    root.Children().SetAt(1, next.row);
    Require(binding->RebindPageIconTitle(page, next.row) && first.restored(true) && hidden(),
            "replace mirrored template and restore both declared columns");
    Invoke(green);
    check(next, 1);
    Require(!IsZoomed(window), "detached green cannot operate rebuilt title");
    auto strip = next.row.Children().GetAt(2).as<c::StackPanel>();
    auto key = [&](unsigned i) { return strip.Children().GetAt(i).as<c::Button>(); };
    auto prior = key(2);
    bool opened{}, closed{};
    auto openToken = dialog.Opened([&](auto const &, auto const &) { opened = true; });
    auto closeToken = dialog.Closed([&](auto const &, auto const &) { closed = true; });
    auto waitFor = [&](bool const &done) {
        auto native = source.as<IDesktopWindowXamlSourceNative2>();
        MSG msg{};
        while (!done && GetMessageW(&msg, nullptr, 0, 0) > 0) {
            BOOL handled{};
            winrt::check_hresult(native->PreTranslateMessage(&msg, &handled));
            if (!handled) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
        }
    };
    auto showing = dialog.ShowAsync(c::ContentDialogPlacement::InPlace);
    waitFor(opened);
    Require(opened && hidden() && next.row.Children().GetAt(2) == strip && !key(0).IsEnabled() && !key(1).IsEnabled() &&
                !key(2).IsEnabled() && link.IsEnabled() && dialog.Content() == link,
            "real modal dialog keeps its link, original frame stays retired and all lights pause");
    dialog.Hide();
    waitFor(closed);
    dialog.Opened(openToken);
    dialog.Closed(closeToken);
    Require(closed && hidden() && next.row.Children().GetAt(2) == strip && key(2) != prior && !prior.IsEnabled() &&
                key(0).IsEnabled() && key(1).IsEnabled() && key(2).IsEnabled(),
            "dialog dismissal renews commands in place without a frame change");
    c::Button extra;
    next.row.Children().Append(extra);
    binding->Refresh();
    Require(!hidden() && next.row.Children().Size() == 3 && extra.IsEnabled() && next.row.Children().GetAt(2) == extra,
            "extra title command left intact");
    next.row.Children().RemoveAtEnd();
    binding->Refresh();
    Require(hidden(), "host edit restores title");
    binding->Close();
    Require(next.restored(false) && !hidden() && action.IsEnabled(), "withdraw restores implicit page layout");
    source.Content(nullptr);
    frame.Content(nullptr);
    source.Content(page);
    binding = Title::AttachPageIconTitle(page, next.row, commands);
    Require(binding && hidden(), "page also supported directly at root");
    binding->Close();
    Require(!hidden() && next.restored(false), "direct page withdrawal");
}

void CheckIconTitle(x::Hosting::DesktopWindowXamlSource const &source, HWND window) {
    struct Header {
        c::Grid row;
        x::Shapes::Rectangle drag;
        c::StackPanel label;
        c::Image image;
        c::TextBlock text;
        Header() {
            row.VerticalAlignment(x::VerticalAlignment::Top);
            c::Grid::SetColumnSpan(row, 3);
            drag.Fill(x::Media::SolidColorBrush({0, 0, 0, 0}));
            row.Children().Append(drag);
            label.Orientation(c::Orientation::Horizontal);
            label.Margin({16, 0, 0, 0});
            image.Width(24);
            image.Height(24);
            text.Text(L"Original title");
            label.Children().Append(image);
            label.Children().Append(text);
            row.Children().Append(label);
        }
        bool restored() const {
            return row.ColumnDefinitions().Size() == 0 && row.Children().Size() == 2 &&
                   row.Children().GetAt(0) == drag && row.Children().GetAt(1) == label &&
                   drag.ReadLocalValue(c::Grid::ColumnProperty()) == x::DependencyProperty::UnsetValue() &&
                   label.ReadLocalValue(c::Grid::ColumnProperty()) == x::DependencyProperty::UnsetValue();
        }
    } first, next;
    c::Grid root;
    root.Children().Append(first.row);
    c::ContentDialog dialog;
    dialog.Visibility(x::Visibility::Collapsed);
    root.Children().Append(dialog);
    c::Page page;
    page.Content(root);
    source.Content(page);
    constexpr DWORD native = WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX;
    auto caption = [&](bool show) {
        auto flags = DWORD(GetWindowLongW(window, GWL_STYLE));
        SetWindowLongW(window, GWL_STYLE, LONG(show ? flags | native : flags & ~native));
        return !!SetWindowPos(window, nullptr, 0, 0, 0, 0,
                              SWP_NOACTIVATE | SWP_NOZORDER | SWP_NOSIZE | SWP_NOMOVE | SWP_FRAMECHANGED);
    };
    auto off = [&] { return !(DWORD(GetWindowLongW(window, GWL_STYLE)) & native); };
    Require(caption(true) && !off(), "host caption starts enabled");
    int red{}, yellow{}, green{}, body{}, changes{};
    bool allow{}, confirm = true, ordered = true;
    auto active = &first;
    NavigationCaption actions{{L"Close", [&] { ++red; }},
                              {L"Minimize", [&] { ++yellow; }},
                              {L"Restore", [&] { ++green; }},
                              [&](bool take) {
                                  ordered &= !take || (active->row.Children().Size() == 3 &&
                                                       active->row.ColumnDefinitions().Size() == 2);
                                  if (take && !allow)
                                      return false;
                                  ++changes;
                                  return caption(!take);
                              },
                              [&] { return confirm && off(); },
                              source};
    auto attach = [&] { return Title::AttachIconTitle(first.row, first.drag, actions); };
    Require(!Title::AttachIconTitle(first.row, next.drag, actions) && first.restored() && !changes,
            "unrelated drag surface rejected");
    Require(!attach() && first.restored() && !changes && !off(), "handoff refusal restores implicit column");
    allow = true;
    confirm = false;
    Require(!attach() && first.restored() && changes == 2 && !off(), "unverified suppression rolled back");
    confirm = true;
    auto binding = attach();
    Require(binding && off() && changes == 3 && ordered, "mounted before first show and native retirement");
    auto check = [&](Header const &title, bool rtl) {
        RenderFrame(source, window, root);
        auto group = title.row.Children().GetAt(2).as<c::StackPanel>();
        auto bounds = [&](x::FrameworkElement const &e) {
            return e.TransformToVisual(root).TransformBounds({0, 0, float(e.ActualWidth()), float(e.ActualHeight())});
        };
        auto area = bounds(group);
        auto close = group.Children().GetAt(0).as<c::Button>();
        std::cout << "rtl=" << rtl << " left=" << area.X << " red=" << bounds(close).X
                  << " drag=" << bounds(title.drag).X << " width=" << area.Width << std::endl;
        Require(off() && std::abs(area.X) < .001f && area.Width > 0 && std::abs(bounds(close).X - 8) < .001f &&
                    bounds(title.drag).X >= area.Width - .5f && bounds(title.image).X >= area.Width - .5f &&
                    bounds(title.text).X >= area.Width - .5f && c::Grid::GetColumn(title.drag) == (rtl ? 0 : 1) &&
                    c::Grid::GetColumn(title.label) == c::Grid::GetColumn(title.drag) &&
                    title.label.Children().GetAt(0) == title.image && title.label.Children().GetAt(1) == title.text,
                "left edge, original drag and original image and text");
        return group;
    };
    auto group = check(first, false);
    first.text.Text(L"Renamed in place");
    first.label.Margin({21, 0, 0, 0});
    first.row.FlowDirection(x::FlowDirection::RightToLeft);
    Require(check(first, true) == group && changes == 3 && first.label.Margin().Left == 21,
            "mirror retains same controls and updated margin");
    for (auto const &light : group.Children()) {
        Invoke(light.as<c::Button>());
        RenderFrame(source, window, root);
    }
    Require(red == 1 && yellow == 1 && green == 1, "three distinct host actions");
    dialog.Visibility(x::Visibility::Visible);
    Require(first.restored() && !off(), "shared dialog layer returns caption");
    dialog.Visibility(x::Visibility::Collapsed);
    Require(check(first, true) == group && changes == 5, "dialog dismissal reuses lights");
    auto stale = group.Children().GetAt(0).as<c::Button>();
    root.Children().SetAt(0, next.row);
    active = &next;
    Require(binding->RebindIconTitle(next.row, next.drag) && first.restored() && first.label.Margin().Left == 21 &&
                changes == 5 && off(),
            "title replacement preserves lease and previous layout");
    auto current = check(next, false);
    Invoke(stale);
    RenderFrame(source, window, root);
    Require(red == 1 && group != current, "old title cannot invoke the new host");
    c::Button operation;
    operation.Content(winrt::box_value(L"Independent action"));
    operation.Click([&](auto const &, auto const &) { ++body; });
    next.label.Children().Append(operation);
    Invoke(current.Children().GetAt(0).as<c::Button>());
    RenderFrame(source, window, root);
    Require(red == 1, "changed label rejects pending close before collection notification");
    binding->Refresh();
    Require(next.restored() && !off() && operation.IsEnabled(), "extra business action remains with the host");
    next.label.Children().RemoveAtEnd();
    for (int i = 0; i < 3; ++i)
        root.ColumnDefinitions().Append(c::ColumnDefinition());
    c::Viewbox view;
    view.Child(operation);
    view.Margin({0, 0, 0, 24});
    c::Grid::SetColumn(view, 1);
    root.Children().Append(view);
    binding->Refresh();
    Require(!off() && next.restored(), "shared body without a reserved title height is not taken");
    std::cout << "before layout after action removal=" << next.row.ActualHeight() << std::endl;
    view.Margin({0, 24, 0, 24});
    RenderFrame(source, window, root);
    const auto originalHeight = next.row.ActualHeight();
    std::cout << "natural=" << originalHeight << " requested=" << next.row.Height()
              << " image=" << next.image.ActualHeight() << " text=" << next.text.ActualHeight()
              << " lights=" << current.DesiredSize().Height << std::endl;
    if (originalHeight > 24) {
        Require(!off() && next.restored(), "original title already exceeds resource margin");
        view.Margin({0, 32, 0, 24});
    }
    const auto space = view.Margin().Top;
    Require(off() && check(next, false) == current && std::isnan(next.row.Height()),
            "natural title height fits the original body margin");
    const auto font = next.text.FontSize();
    const auto beforeZoom = changes;
    next.text.FontSize(40);
    RenderFrame(source, window, root);
    std::cout << "enlarged=" << next.row.ActualHeight() << " margin=" << view.Margin().Top << std::endl;
    Require(!off() && next.restored() && changes == beforeZoom + 1 && next.row.ActualHeight() > view.Margin().Top,
            "enlarged title releases native controls without changing body space");
    next.text.FontSize(font);
    RenderFrame(source, window, root);
    Require(off() && check(next, false) == current && changes == beforeZoom + 2 && view.Margin().Top == space,
            "natural title height recovers exactly once");
    const auto beforeStyle = changes;
    current.MinHeight(40);
    RenderFrame(source, window, root);
    Require(!off() && next.restored() && changes == beforeStyle + 1,
            "larger lights cannot keep reattaching after removal");
    view.Margin({0, 48, 0, 24});
    Require(off() && check(next, false) == current && changes == beforeStyle + 2,
            "host-provided extra space reclaims the original group once");
    current.ClearValue(x::FrameworkElement::MinHeightProperty());
    RenderFrame(source, window, root);
    next.row.Height(24);
    view.Margin({0, 24, 0, 24});
    Require(off() && check(next, false) == current, "body with a reserved title band");
    Invoke(operation);
    RenderFrame(source, window, root);
    Require(body == 1 && red == 1, "body action remains independent");
    view.Margin({0, 0, 0, 0});
    Require(!off() && next.restored(), "body overlap withdraws without waiting for layout");
    view.Margin({0, 24, 0, 24});
    Require(off() && check(next, false) == current, "body separation restores title");
    binding->Close();
    Require(!off() && next.restored() && ordered && view.Child() == operation,
            "original implicit grid and input restored");
    actions.minimize = actions.maximizeRestore = {};
    auto single = Title::AttachIconTitle(next.row, next.drag, actions);
    Require(single && check(next, false).Children().Size() == 1, "close-only title");
    single.reset();
    Require(next.restored() && !off(), "close-only title released");
    source.Content(nullptr);
}

void CheckFormTitle(x::Hosting::DesktopWindowXamlSource const &source, HWND window) {
    struct Section {
        c::Grid content, title;
        c::StackPanel label;
        c::Image image;
        c::TextBlock text;
        c::ScrollViewer body;
        c::TextBox editor;
        Section() {
            c::RowDefinition top;
            top.Height({1, x::GridUnitType::Auto});
            content.RowDefinitions().Append(top);
            content.RowDefinitions().Append(c::RowDefinition());
            title.VerticalAlignment(x::VerticalAlignment::Top);
            label.Orientation(c::Orientation::Horizontal);
            label.Padding({12, 4, 0, 0});
            image.Width(24);
            image.Height(24);
            text.Text(L"Form caption");
            label.Children().Append(image);
            label.Children().Append(text);
            title.Children().Append(label);
            content.Children().Append(title);
            editor.Text(L"preserve original input");
            editor.Select(9, 8);
            body.Content(editor);
            c::Grid::SetRow(body, 1);
            content.Children().Append(body);
        }
        bool restored() const {
            return !title.ColumnDefinitions().Size() && title.Children().Size() == 1 &&
                   title.Children().GetAt(0) == label && label.Children().GetAt(0) == image &&
                   label.Children().GetAt(1) == text &&
                   label.ReadLocalValue(c::Grid::ColumnProperty()) == x::DependencyProperty::UnsetValue();
        }
    } first, next;
    c::UserControl view;
    c::Grid root, commands;
    c::RowDefinition last;
    last.Height({1, x::GridUnitType::Auto});
    root.RowDefinitions().Append(c::RowDefinition());
    root.RowDefinitions().Append(last);
    root.Children().Append(first.content);
    c::Border footer;
    c::Grid::SetRow(footer, 1);
    c::Button submit, cancel;
    int submits{}, cancels{}, closes{}, minimizes{}, maximizes{}, exchanges{};
    submit.Content(winrt::box_value(L"Submit"));
    cancel.Content(winrt::box_value(L"Cancel"));
    submit.Click([&](auto const &, auto const &) { ++submits; });
    cancel.Click([&](auto const &, auto const &) { ++cancels; });
    c::Grid::SetColumn(cancel, 1);
    for (auto button : {submit, cancel}) {
        commands.ColumnDefinitions().Append(c::ColumnDefinition());
        commands.Children().Append(button);
    }
    footer.Child(commands);
    root.Children().Append(footer);
    view.Content(root);
    source.Content(view);
    constexpr DWORD native = WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX;
    auto caption = [&](bool show) {
        auto flags = DWORD(GetWindowLongW(window, GWL_STYLE));
        SetWindowLongW(window, GWL_STYLE, LONG(show ? flags | native : flags & ~native));
        return !!SetWindowPos(window, nullptr, 0, 0, 0, 0,
                              SWP_NOACTIVATE | SWP_NOZORDER | SWP_NOSIZE | SWP_NOMOVE | SWP_FRAMECHANGED);
    };
    auto off = [&] { return !(DWORD(GetWindowLongW(window, GWL_STYLE)) & native); };
    Require(caption(true) && !off(), "form starts with original caption");
    auto active = &first;
    bool allow{}, verified{}, ordered = true;
    NavigationCaption actions{{L"Close", [&] { ++closes; }},
                              {L"Minimize", [&] { ++minimizes; }},
                              {L"Maximize", [&] { ++maximizes; }},
                              [&](bool take) {
                                  if (take) {
                                      ordered &= active->title.Children().Size() == 2 &&
                                                 active->title.ColumnDefinitions().Size() == 2;
                                      if (!allow)
                                          return false;
                                  }
                                  ++exchanges;
                                  return caption(!take);
                              },
                              [&] { return verified && off(); },
                              source};
    auto attach = [&] { return Title::AttachFormTitle(active->content, active->title, actions); };
    first.content.Margin({20, 0, 0, 0});
    Require(!attach() && first.restored() && !exchanges, "offset inner section is not a window title");
    first.content.Margin({});
    Require(!attach() && first.restored() && !off() && !exchanges, "refused handoff leaves original controls");
    allow = true;
    Require(!attach() && first.restored() && !off() && exchanges == 2, "unconfirmed handoff restored");
    verified = true;
    auto binding = attach();
    Require(binding && ordered && off() && exchanges == 3, "caption released only after insertion before first show");
    auto check = [&](bool rtl, unsigned count = 3) {
        RenderFrame(source, window, root);
        auto group = active->title.Children().GetAt(1).as<c::StackPanel>();
        auto light = group.Children().GetAt(0).as<c::Button>();
        auto bounds = [&](x::FrameworkElement const &e) {
            return e.TransformToVisual(view).TransformBounds({0, 0, float(e.ActualWidth()), float(e.ActualHeight())});
        };
        auto strip = bounds(group);
        std::cout << "form rtl=" << rtl << " left=" << strip.X << " red=" << bounds(light).X
                  << " label=" << bounds(active->label).X << " width=" << strip.Width << std::endl;
        Require(off() && std::abs(strip.X) < .001f && std::abs(bounds(light).X - 8) < .001f && strip.Width > 0 &&
                    group.Children().Size() == count && c::Grid::GetColumn(active->label) == (rtl ? 0 : 1) &&
                    bounds(active->label).X >= strip.Width - .5f && active->label.Padding().Left == 12 &&
                    active->label.Children().GetAt(0) == active->image &&
                    active->label.Children().GetAt(1) == active->text,
                "physical left light and intact original image and text");
        Require(active->body.Content() == active->editor && active->editor.SelectedText() == L"original" &&
                    bounds(active->body).Y >= bounds(active->title).Height - .5f && footer.Child() == commands &&
                    commands.Children().GetAt(0) == submit && commands.Children().GetAt(1) == cancel,
                "editor selection, scrolling body and footer retained");
        return group;
    };
    auto group = check(false);
    first.text.Text(L"Updated caption");
    first.title.FlowDirection(x::FlowDirection::RightToLeft);
    view.RequestedTheme(x::ElementTheme::Dark);
    Require(check(true) == group && exchanges == 3, "mirror and theme retain the original group and lease");
    for (auto const &b : group.Children()) {
        Invoke(b.as<c::Button>());
        RenderFrame(source, window, root);
    }
    Invoke(submit);
    Invoke(cancel);
    RenderFrame(source, window, root);
    Require(closes == 1 && minimizes == 1 && maximizes == 1 && submits == 1 && cancels == 1,
            "window actions and footer commands independent");
    auto stale = group.Children().GetAt(0).as<c::Button>();
    c::Grid::SetRow(footer, 0);
    Require(!off() && first.restored() && !stale.IsEnabled(), "overlapping footer returns caption immediately");
    c::Grid::SetRow(footer, 1);
    auto fresh = check(true).Children().GetAt(0).as<c::Button>();
    Require(fresh != stale && !stale.IsHitTestVisible() && closes == 1, "old input invalid after footer recovery");
    first.content.RowDefinitions().GetAt(0).Height({1, x::GridUnitType::Star});
    Require(!off() && first.restored(), "unreserved inner title row rejected");
    first.content.RowDefinitions().GetAt(0).Height({1, x::GridUnitType::Auto});
    root.VerticalAlignment(x::VerticalAlignment::Center);
    Require(!off() && first.restored(), "centered form cannot retain window commands");
    root.ClearValue(x::FrameworkElement::VerticalAlignmentProperty());
    auto old = check(true).Children().GetAt(0).as<c::Button>();
    auto lease = exchanges;
    root.Children().SetAt(0, next.content);
    active = &next;
    Require(binding->RebindFormTitle(next.content, next.title) && first.restored() &&
                first.text.Text() == L"Updated caption" && exchanges == lease && off(),
            "form replacement retains native routing");
    auto replacement = check(false);
    Invoke(old);
    RenderFrame(source, window, root);
    Require(closes == 1 && replacement != group, "retired peer has no replacement action");
    c::Button extra;
    next.title.Children().Append(extra);
    binding->Refresh();
    Require(!off() && next.title.Children().Size() == 2 && next.title.Children().GetAt(1) == extra &&
                extra.IsEnabled() && !next.title.ColumnDefinitions().Size(),
            "unrecognized title action left in place");
    next.title.Children().RemoveAt(1);
    binding->Refresh();
    check(false);
    binding.reset();
    Require(next.restored() && !off() && ordered, "detach restores current form and native route");
    actions.minimize = {};
    actions.maximizeRestore = {};
    auto single = attach();
    Require(single && check(false, 1).Children().Size() == 1, "close-only form");
    single.reset();
    Invoke(cancel);
    RenderFrame(source, window, root);
    Require(!off() && next.restored() && cancels == 2 && submits == 1 && closes == 1,
            "footer independent after detach");
}

void CheckRowEdit(x::Hosting::DesktopWindowXamlSource const &source, HWND window) {
    Sample s(false);
    c::Button editor;
    editor.Content(winrt::box_value(L"Body command"));
    editor.HorizontalAlignment(x::HorizontalAlignment::Left);
    editor.VerticalAlignment(x::VerticalAlignment::Stretch);
    c::Grid::SetRow(editor, 1);
    s.root.Children().Append(editor);
    source.Content(s.root);
    s.binding = Title::Attach(source, s.row, s.close, s.minimize, s.maximize);
    Require(!!s.binding, "title and body initially occupy separate rows");
    auto frame = [&] { RenderFrame(source, window, s.root); };
    frame();
    auto group = s.Verify(false, 3);
    auto light = group.Children().GetAt(0).as<c::Button>();
    // Probe only in the fixture. The adapter uses the Grid's definitions.
    auto point = light.TransformToVisual(s.root).TransformPoint(
        {float(light.ActualWidth() / 2), float(light.ActualHeight() / 2)});
    auto hit = [&](c::Button const &button) {
        for (auto const &node : x::Media::VisualTreeHelper::FindElementsInHostCoordinates(point, s.root)) {
            if (node == button)
                return true;
            if (node.try_as<c::Button>())
                return false;
        }
        return false;
    };
    Require(hit(light), "red owns original input before row removal");
    auto body = s.root.RowDefinitions().GetAt(1);
    s.root.RowDefinitions().RemoveAt(1);
    s.binding->Refresh();
    frame();
    std::cout << "rootRows=" << s.root.RowDefinitions().Size() << " declaredRow=" << c::Grid::GetRow(editor)
              << " bodyHit=" << hit(editor) << " nativeEnabled=" << s.close.IsEnabled()
              << " lightCommand=" << !!light.Command() << std::endl;
    Require(hit(editor) && s.close.IsEnabled() && s.close.Visibility() == x::Visibility::Visible &&
                s.start.Children().Size() == 1 && !light.Command(),
            "body clamped to first row releases title");
    s.root.RowDefinitions().Clear();
    s.binding->Refresh();
    Require(!light.Command() && s.close.IsEnabled() && !Title::Attach(source, s.row, s.close, s.minimize, s.maximize),
            "implicit single row remains reserved for original controls");
    c::RowDefinition top;
    top.Height({1, x::GridUnitType::Auto});
    s.root.RowDefinitions().Append(top);
    s.root.RowDefinitions().Append(body);
    s.binding->Refresh();
    frame();
    auto retired = light;
    light = group.Children().GetAt(0).as<c::Button>();
    Require(s.Verify(false, 3) == group && light != retired && !retired.Command() && !retired.IsEnabled() &&
                hit(light) && light.Command() && light.Command().CanExecute(light.CommandParameter()) &&
                c::Grid::GetRow(editor) == 1 && editor.IsEnabled(),
            "restored rows renew inputs in the original strip");
    s.binding.reset();
    Require(!light.Command() && s.close.IsEnabled() && s.start.Children().Size() == 1, "detach after recreation");
}

// The measured points check the rendered result only. The Page and
// its Grid perform the placement, including under FlowDirection changes.
void CheckPageTitle(x::Hosting::DesktopWindowXamlSource const &source, HWND window) {
    struct Header {
        c::Grid row;
        c::TextBlock text;
        c::Button close;
        Header() {
            text.Text(L"Page title");
            text.VerticalAlignment(x::VerticalAlignment::Center);
            close.HorizontalAlignment(x::HorizontalAlignment::Right);
            close.Content(c::FontIcon());
            x::Automation::AutomationProperties::SetName(close, L"Close page window");
            row.Children().Append(text);
            row.Children().Append(close);
        }
        bool restored() const {
            return row.Children().Size() == 2 && !row.ColumnDefinitions().Size() && !c::Grid::GetColumn(text) &&
                   !c::Grid::GetColumn(close) && close.IsEnabled() && close.Visibility() == x::Visibility::Visible;
        }
    } first, second;
    c::Page page;
    c::Grid root, toolbar, body;
    for (int i = 0; i < 3; ++i) {
        c::RowDefinition def;
        if (i < 2)
            def.Height({1, x::GridUnitType::Auto});
        root.RowDefinitions().Append(def);
    }
    c::Grid::SetRow(toolbar, 1);
    c::Grid::SetRow(body, 2);
    c::Button back, cancel;
    int navigation{}, original{}, forwarded{}, changes{};
    back.Content(winrt::box_value(L"Back"));
    cancel.Content(winrt::box_value(L"Close document"));
    back.Click([&](auto const &, auto const &) { ++navigation; });
    cancel.Click([&](auto const &, auto const &) { ++original; });
    toolbar.Children().Append(back);
    c::TextBox address;
    address.Text(L"Local address");
    c::ColumnDefinition tool;
    tool.Width({1, x::GridUnitType::Auto});
    toolbar.ColumnDefinitions().Append(tool);
    toolbar.ColumnDefinitions().Append(c::ColumnDefinition());
    c::Grid::SetColumn(address, 1);
    toolbar.Children().Append(address);
    body.Children().Append(cancel);
    root.Children().Append(first.row);
    root.Children().Append(toolbar);
    root.Children().Append(body);
    page.Content(root);
    source.Content(page);
    auto active = &first;
    bool lease{}, allow{}, installedFirst{};
    CaptionEvents events{[&](c::Button const &b) { forwarded += b == active->close && lease ? 1 : 100; },
                         [&](bool take) {
                             if (take && !allow)
                                 return false;
                             if (take)
                                 installedFirst = active->row.Children().Size() == 3 && active->close.IsEnabled() &&
                                                  active->close.Visibility() == x::Visibility::Visible;
                             lease = take;
                             ++changes;
                             return true;
                         }};
    auto attach = [&](c::Button const &b) { return Title::AttachPageTitle(source, active->row, b, events); };
    Require(!attach(cancel) && first.restored() && !changes, "body close cannot become the title action");
    Require(!attach(first.close) && first.restored() && !changes, "refused input lease leaves both original cells");
    allow = true;
    auto binding = attach(first.close);
    Require(binding && lease && changes == 1 && installedFirst, "page light reserved before hiding the original");
    auto frame = [&] { RenderFrame(source, window, root); };
    auto check = [&](bool rtl) {
        frame();
        auto &row = active->row;
        auto strip = row.Children().GetAt(2).as<c::StackPanel>();
        auto key = strip.Children().GetAt(0).as<c::Button>();
        auto transform = key.TransformToVisual(page);
        auto a = transform.TransformPoint({0, 0});
        auto b = transform.TransformPoint({float(key.ActualWidth()), float(key.ActualHeight())});
        auto center = transform.TransformPoint({float(key.ActualWidth() / 2), float(key.ActualHeight() / 2)});
        bool hit{};
        for (auto node : x::Media::VisualTreeHelper::FindElementsInHostCoordinates(center, page))
            if (node == key)
                hit = true;
        std::cout << "page rtl=" << rtl << " edge=" << std::min(a.X, b.X) << " hit=" << hit << " changes=" << changes
                  << std::endl;
        Require(hit && std::abs(std::min(a.X, b.X) - 8) < .5f && key.ActualHeight() > 0 && strip.Children().Size() == 1 &&
                    c::Grid::GetColumn(strip) == int(rtl) && c::Grid::GetColumn(active->text) == int(!rtl) &&
                    c::Grid::GetColumn(active->close) == int(!rtl) && row.ColumnDefinitions().Size() == 2 &&
                    row.ColumnDefinitions().GetAt(int(rtl)).Width().GridUnitType == x::GridUnitType::Auto &&
                    !active->close.IsEnabled() && active->close.Visibility() == x::Visibility::Collapsed &&
                    toolbar.Children().GetAt(0) == back && c::Grid::GetRow(toolbar) == 1 &&
                    c::Grid::GetRow(body) == 2 && std::abs(body.ActualWidth() - root.ActualWidth()) < .5,
                "physical left action, original page toolbar and full body");
        return key;
    };
    if (auto owner = GetWindow(window, GW_OWNER)) {
        EnableWindow(owner, FALSE);
        auto current = check(false);
        Invoke(current);
        frame();
        Require(forwarded == 1 && !IsWindowEnabled(owner) && IsWindowEnabled(window),
                "disabled owner does not block the owned page");
        EnableWindow(window, FALSE);
        Invoke(current);
        frame();
        Require(forwarded == 1 && lease && changes == 1, "disabled child ignores the retained command");
        EnableWindow(window, TRUE);
        auto stale = x::Automation::Peers::ButtonAutomationPeer(current).as<x::Automation::Provider::IInvokeProvider>();
        first.close.Visibility(x::Visibility::Visible);
        first.close.IsEnabled(true);
        Require(first.close.Visibility() == x::Visibility::Collapsed && !first.close.IsEnabled() && changes == 1,
                "original close stays retired after host refresh");
        c::Page replacement;
        c::Grid panel, nextToolbar, document;
        for (int i = 0; i < 3; ++i) {
            c::RowDefinition def;
            if (i < 2)
                def.Height({1, x::GridUnitType::Auto});
            panel.RowDefinitions().Append(def);
        }
        c::Grid::SetRow(nextToolbar, 1);
        c::Grid::SetRow(document, 2);
        panel.Children().Append(second.row);
        panel.Children().Append(nextToolbar);
        panel.Children().Append(document);
        replacement.Content(panel);
        source.Content(replacement);
        active = &second;
        Require(binding->Rebind(second.row, second.close) && first.restored() && lease,
                "whole Page replacement returns the old controls");
        page = replacement;
        root = panel;
        frame();
        auto strip = second.row.Children().GetAt(2).as<c::StackPanel>();
        auto fresh = strip.Children().GetAt(0).as<c::Button>();
        stale.Invoke();
        Invoke(fresh);
        frame();
        Require(fresh != current && forwarded == 2 && !second.close.IsEnabled(),
                "only the visible child page receives close");
        binding->Close();
        EnableWindow(owner, TRUE);
        Require(IsWindowEnabled(owner) && !lease && second.restored(), "owner and child restored separately");
        source.Content(nullptr);
        return;
    }
    auto red = check(false);
    address.Select(0, 5);
    first.row.FlowDirection(x::FlowDirection::RightToLeft);
    page.RequestedTheme(x::ElementTheme::Dark);
    Require(check(true) == red && changes == 1 && address.SelectedText() == L"Local",
            "theme and mirror keep command, lease and selection");
    Invoke(back);
    Invoke(cancel);
    Invoke(red);
    frame();
    Require(navigation == 1 && original == 1 && forwarded == 1,
            "navigation, document and window commands remain independent");
    auto peer = x::Automation::Peers::ButtonAutomationPeer(red).as<x::Automation::Provider::IInvokeProvider>();
    auto row = root.RowDefinitions().GetAt(0);
    row.Height({0, x::GridUnitType::Pixel});
    Require(!lease && first.restored(), "collapsed page row yields the original action");
    row.Height({1, x::GridUnitType::Auto});
    auto renewed = check(true);
    Require(renewed != red && changes == 3 && lease, "page row restored with a fresh command");
    row.MaxHeight(0);
    Require(!lease && first.restored(), "page height cap returns original action");
    row.ClearValue(c::RowDefinition::MaxHeightProperty());
    auto afterCap = check(true);
    Require(lease && changes == 5 && afterCap != renewed && !renewed.IsEnabled(),
            "page height cap removed with a fresh action and no host refresh");
    red.IsEnabled(true);
    peer.Invoke();
    frame();
    Require(forwarded == 1, "retired page action ignored");
    root.Children().SetAt(0, second.row);
    active = &second;
    Require(binding->Rebind(second.row, second.close) && first.restored() && changes == 5,
            "template exchange preserves routing and restores prior button");
    auto current = check(false);
    Invoke(afterCap);
    Invoke(current);
    frame();
    Require(forwarded == 2 && address.SelectedText() == L"Local", "replacement accepts only its own close");
    c::Grid::SetRow(toolbar, 0);
    Require(!lease && second.restored(), "overlapping toolbar immediately restores original");
    c::Grid::SetRow(toolbar, 1);
    check(false);
    binding->Close();
    Require(!lease && second.restored() && changes == 8 && address.SelectedText() == L"Local",
            "page release restores implicit column, button and original input");
    second.close.HorizontalAlignment(x::HorizontalAlignment::Center);
    Require(!attach(second.close) && second.restored() && changes == 8, "ambiguous centered action rejected");
    source.Content(nullptr);
}
// A transparent public XAML element stands in for the host's drag surface.
// Geometry is measured only here, never used to position the light.
void CheckFrameBand(x::Hosting::DesktopWindowXamlSource const &source, HWND window, bool owned) {
    struct Band {
        c::UserControl host;
        c::Grid row;
        c::Frame frame;
        c::Button settings, close;
        c::MenuFlyout menu;
        c::TextBox text;
        c::Border tip{nullptr};
        Band(bool anchor, bool rtl) {
            for (int i = 0; i < 3; ++i) {
                c::ColumnDefinition column;
                column.Width({1, i ? x::GridUnitType::Auto : x::GridUnitType::Star});
                row.ColumnDefinitions().Append(column);
            }
            text.Text(L"Original content");
            frame.Content(text);
            row.Children().Append(frame);
            c::MenuFlyoutItem item;
            item.Text(L"Options");
            menu.Items().Append(item);
            settings.Flyout(menu);
            settings.Content(winrt::box_value(L"Settings"));
            c::Grid::SetColumn(settings, 1);
            row.Children().Append(settings);
            close.Content(winrt::box_value(L"Close"));
            x::Automation::AutomationProperties::SetName(close, L"Close");
            c::Grid::SetColumn(close, 2);
            row.Children().Append(close);
            if (anchor) {
                tip = c::Border();
                tip.Visibility(x::Visibility::Collapsed);
                row.Children().Append(tip);
            }
            host.Content(row);
            if (rtl)
                host.FlowDirection(x::FlowDirection::RightToLeft);
        }
        bool Original() {
            return row.ColumnDefinitions().Size() == 3 && row.Children().Size() == (tip ? 4u : 3u) &&
                   close.Visibility() == x::Visibility::Visible && close.IsEnabled() &&
                   c::Grid::GetColumn(close) == 2 && c::Grid::GetColumn(settings) == 1 &&
                   frame.ReadLocalValue(c::Grid::ColumnProperty()) == x::DependencyProperty::UnsetValue() &&
                   (!tip || tip.ReadLocalValue(c::Grid::ColumnProperty()) == x::DependencyProperty::UnsetValue());
        }
        c::Button Light() {
            auto children = row.Children();
            return children.GetAt(children.Size() - 1).as<c::StackPanel>().Children().GetAt(0).as<c::Button>();
        }
    } first(true, owned), next(false, !owned);
    auto action = winrt::make_self<Command>();
    int requests{}, changes{}, menus{};
    bool held{};
    CaptionEvents events{};
    events.reserve = [&](bool take) {
        held = take;
        ++changes;
        return true;
    };
    if (owned) {
        for (auto const &b : {first.close, next.close}) {
            b.Command(action.as<x::Input::ICommand>());
            b.CommandParameter(winrt::box_value(17));
        }
    } else
        events.invoke = [&](c::Button const &original) {
            if (original == first.close || original == next.close)
                ++requests;
        };
    source.Content(first.host);
    Require(!Title::AttachFrameBand(source, first.settings, events, first.tip) &&
                !Title::AttachFrameBand(source, first.close, events) && first.Original() && changes == 0,
            "unconfirmed business control and unknown overlay remain native");
    auto live = Title::AttachFrameBand(source, first.close, events, first.tip);
    Require(live && held && changes == 1 && first.close.Visibility() == x::Visibility::Collapsed &&
                !IsWindowVisible(window),
            "hidden island handoff before show");
    auto render = [&](Band &b) { RenderFrame(source, window, b.row); };
    auto check = [&](Band &b) {
        render(b);
        auto red = b.Light();
        // Compare against the island viewport. The row's own X axis
        // is mirrored when FlowDirection comes from the root UserControl.
        auto area =
            red.TransformToVisual(nullptr).TransformBounds({0, 0, float(red.ActualWidth()), float(red.ActualHeight())});
        auto screen = x::Automation::Peers::ButtonAutomationPeer(red).GetBoundingRectangle();
        POINT origin{};
        ClientToScreen(window, &origin);
        std::cout << "left=" << area.X << " slot=" << area.Width << " screen=" << screen.X << " origin=" << origin.x
                  << " flow=" << int(b.row.FlowDirection()) << " column="
                  << c::Grid::GetColumn(b.row.Children().GetAt(b.row.Children().Size() - 1).as<x::FrameworkElement>())
                  << std::endl;
        Require(std::abs(area.X - 8) < 1 && area.Width == 20 &&
                    styler::island::XamlLight::Dot(red).ActualWidth() == 12 && b.settings.Flyout() == b.menu &&
                    b.settings.IsEnabled() && b.close.Visibility() == x::Visibility::Collapsed &&
                    b.row.ColumnDefinitions().Size() == 4 &&
                    (!b.tip || c::Grid::GetColumn(b.tip) == c::Grid::GetColumn(b.frame)),
                "single physical left red light, retained settings and popup anchor");
        return red;
    };
    auto old = check(first);
    first.text.Select(2, 4);
    first.host.RequestedTheme(x::ElementTheme::Dark);
    first.host.FlowDirection(owned ? x::FlowDirection::LeftToRight : x::FlowDirection::RightToLeft);
    live->Refresh();
    Require(check(first) == old && changes == 1 && first.text.SelectionLength() == 4,
            "mirror and theme refresh preserve text selection");
    first.menu.Opening([&](auto const &, auto const &) { ++menus; });
    Invoke(first.settings);
    render(first);
    first.menu.Hide();
    render(first);
    Require(menus == 1 && !requests && !action->count, "original flyout opens without close");
    c::Page page;
    first.frame.Content(page);
    live->Refresh();
    Require(check(first) == old && first.frame.Content() == page && changes == 1,
            "content navigation leaves title intact");
    if (owned) {
        action->available = false;
        action->changed(nullptr, nullptr);
        render(first);
        Require(!old.IsEnabled() && held && changes == 1,
                "CanExecute disables the light without revealing the original");
        action->available = true;
        action->changed(nullptr, nullptr);
        render(first);
        Require(old.IsEnabled() && !first.close.IsEnabled(), "permission recovery keeps original disabled");
    }
    Invoke(old);
    render(first);
    Require(owned ? (action->count == 1 && action->last == 17) : requests == 1, "original close dispatch with veto");
    source.Content(next.host);
    Require(live->RebindFrameBand(next.close) && changes == 1 && held && first.Original(),
            "replace root and release old layout without intermediate native caption");
    auto current = check(next);
    Invoke(old);
    render(next);
    Require(requests + action->count == 1, "retired automation peer ignored");
    Invoke(current);
    render(next);
    Require(requests + action->count == 2, "replacement dispatches once");
    next.row.ColumnSpacing(4);
    Require(!held && changes == 2 && next.Original(), "unsupported column gap returns original");
    next.row.ColumnSpacing(0);
    Require(held && changes == 3, "valid columns recover synchronously");
    live->Close();
    Require(!held && changes == 4 && next.Original(), "release restores all columns and commands");
}

void CheckGripperTitle(x::Hosting::DesktopWindowXamlSource const &source, HWND window) {
    struct Header {
        c::Grid row;
        c::FontIcon icon;
        c::TextBlock text;
        c::Border drag;
        c::Button close;
        int span;
        Header(int n) : span(n) {
            for (int i = 0; i < 3; ++i) {
                c::ColumnDefinition col;
                col.Width({1, i == 1 ? x::GridUnitType::Star : x::GridUnitType::Auto});
                row.ColumnDefinitions().Append(col);
            }
            icon.Glyph(L"\xE8A5");
            c::Grid::SetColumn(icon, 0);
            text.Text(L"Local document");
            text.HorizontalAlignment(x::HorizontalAlignment::Left);
            text.VerticalAlignment(x::VerticalAlignment::Center);
            c::Grid::SetColumn(text, 1);
            drag.Background(x::Media::SolidColorBrush({0, 0, 0, 0}));
            c::Grid::SetColumnSpan(drag, n);
            close.HorizontalAlignment(x::HorizontalAlignment::Right);
            close.Content(winrt::box_value(L"X"));
            c::Grid::SetColumn(close, 2);
            x::Automation::AutomationProperties::SetName(close, L"Close window");
            if (n == 3) {
                row.VerticalAlignment(x::VerticalAlignment::Top);
                close.VerticalAlignment(x::VerticalAlignment::Center);
                close.Margin({0, 12, 11, 0});
                icon.Margin({24, 12, 8, 0});
                text.Margin({0, 12, 0, 0});
            } else {
                c::Grid::SetColumn(drag, 0);
                close.VerticalAlignment(x::VerticalAlignment::Top);
                close.Width(32);
                close.Height(24);
                close.Margin({4, 4, 4, 4});
                icon.Margin({0, 0, 12, 0});
            }
            row.Children().Append(icon);
            row.Children().Append(text);
            row.Children().Append(drag);
            row.Children().Append(close);
        }
        bool restored() const {
            return row.Children().Size() == 4 && row.ColumnDefinitions().Size() == 3 && !c::Grid::GetColumn(icon) &&
                   c::Grid::GetColumn(text) == 1 && c::Grid::GetColumn(close) == 2 &&
                   c::Grid::GetColumnSpan(drag) == span && !c::Grid::GetColumn(drag) &&
                   (drag.ReadLocalValue(c::Grid::ColumnProperty()) == x::DependencyProperty::UnsetValue()) ==
                       (span == 3) &&
                   close.IsEnabled() && close.Visibility() == x::Visibility::Visible;
        }
    };
    auto owner = GetWindow(window, GW_OWNER);
    Header first(owner ? 2 : 3), second(owner ? 3 : 2);
    auto active = &first;
    c::Grid outer, panel, content, body, alternate;
    c::Border background;
    outer.Children().Append(panel);
    panel.Children().Append(background);
    panel.Children().Append(content);
    c::RowDefinition top;
    top.Height({1, x::GridUnitType::Auto});
    content.RowDefinitions().Append(top);
    content.RowDefinitions().Append(c::RowDefinition());
    content.Children().Append(first.row);
    c::Grid::SetRow(body, 1);
    c::Grid::SetRow(alternate, 1);
    alternate.Visibility(x::Visibility::Collapsed);
    content.Children().Append(body);
    content.Children().Append(alternate);
    c::TextBox editor;
    editor.Text(L"Local draft");
    editor.VerticalAlignment(x::VerticalAlignment::Top);
    c::Button action;
    int edits{}, closes{}, changes{};
    action.VerticalAlignment(x::VerticalAlignment::Bottom);
    action.Content(winrt::box_value(L"Close document"));
    action.Click([&](auto const &, auto const &) { ++edits; });
    body.Children().Append(editor);
    body.Children().Append(action);
    source.Content(outer);
    bool lease{}, allow{}, staged{};
    CaptionEvents events{[&](auto const &b) { closes += lease && b == active->close ? 1 : 100; },
                         [&](bool take) {
                             if (take && !allow)
                                 return false;
                             if (take)
                                 staged = active->row.Children().Size() == 5 && active->close.IsEnabled() &&
                                          active->close.Visibility() == x::Visibility::Visible;
                             lease = take;
                             ++changes;
                             return true;
                         }};
    auto attach = [&](x::FrameworkElement const &drag, c::Button const &b) {
        return Title::AttachGripperTitle(source, first.row, drag, b, events);
    };
    Require(!attach(action, first.close) && !attach(first.drag, action) && !changes && first.restored(),
            "business controls cannot replace the drag or close route");
    Require(!attach(first.drag, first.close) && first.restored() && !changes,
            "declined handoff restores all original columns");
    allow = true;
    if (owner)
        EnableWindow(owner, FALSE);
    auto binding = attach(first.drag, first.close);
    Require(binding && lease && staged && changes == 1, "light installed before the original close retires");
    auto frame = [&] { RenderFrame(source, window, outer); };
    auto hits = [&](x::FrameworkElement const &target, x::UIElement const &expected) {
        auto center = target.TransformToVisual(outer).TransformPoint(
            {float(target.ActualWidth() / 2), float(target.ActualHeight() / 2)});
        for (auto node : x::Media::VisualTreeHelper::FindElementsInHostCoordinates(center, outer))
            if (node == expected)
                return true;
        return false;
    };
    auto check = [&](bool rtl) {
        frame();
        auto &h = *active;
        auto strip = h.row.Children().GetAt(4).as<c::StackPanel>();
        auto key = strip.Children().GetAt(0).as<c::Button>();
        auto transform = key.TransformToVisual(outer);
        auto a = transform.TransformPoint({0, 0});
        auto b = transform.TransformPoint({float(key.ActualWidth()), float(key.ActualHeight())});
        auto edge = std::min(a.X, b.X);
        bool red = hits(key, key), overlap = hits(key, h.drag), original = hits(h.drag, h.drag);
        std::cout << "gripper span=" << h.span << " rtl=" << rtl << " edge=" << edge << " red=" << red
                  << " overlap=" << overlap << " drag=" << original << " height=" << h.row.ActualHeight() << std::endl;
        Require(lease && red && !overlap && original && std::abs(edge - 8) < .5 && h.drag.ActualWidth() > 0 &&
                    key.ActualHeight() > 0 && strip.Children().Size() == 1 &&
                    c::Grid::GetColumn(strip) == (rtl ? 3 : 0) && c::Grid::GetColumn(h.drag) == int(!rtl) &&
                    c::Grid::GetColumnSpan(h.drag) == h.span && h.row.ColumnDefinitions().Size() == 4 &&
                    panel.Children().GetAt(0) == background && h.close.Visibility() == x::Visibility::Collapsed &&
                    !h.close.IsEnabled() && std::abs(body.ActualWidth() - outer.ActualWidth()) < .5 &&
                    hits(action, action),
                "physical left close, separate drag input and unchanged body");
        return key;
    };
    auto red = check(false);
    editor.Select(0, 5);
    Invoke(action);
    Invoke(red);
    frame();
    Require(edits == 1 && closes == 1 && editor.SelectedText() == L"Local",
            "document and window actions stay distinct");
    auto peer = x::Automation::Peers::ButtonAutomationPeer(red).as<x::Automation::Provider::IInvokeProvider>();
    if (owner) {
        Require(!IsWindowEnabled(owner) && IsWindowEnabled(window), "child accepts input when owner is disabled");
        EnableWindow(window, FALSE);
        Invoke(red);
        frame();
        Require(closes == 1 && lease && changes == 1, "disabled child rejects retained close");
        EnableWindow(window, TRUE);
        first.close.IsEnabled(true);
        first.close.Visibility(x::Visibility::Visible);
        first.close.Margin({4, 8, 4, 8});
        Require(check(false) == red && red.Margin().Top == 8 && red.Margin().Bottom == 8 && red.Margin().Left == 0 &&
                    red.Margin().Right == 0,
                "title restyle keeps vertical spacing without moving the physical edge");
        Require(!first.close.IsEnabled() && first.close.Visibility() == x::Visibility::Collapsed && changes == 1,
                "host style refresh cannot revive the original action");
        first.drag.IsHitTestVisible(false);
        Require(!lease && first.restored(), "inactive drag route withdraws the light");
        first.drag.IsHitTestVisible(true);
    } else {
        first.row.FlowDirection(x::FlowDirection::RightToLeft);
        Require(check(true) == red && changes == 1, "mirror keeps the current input lease");
        top.MaxHeight(0);
        Require(!lease && first.restored(), "zero first row returns original input");
        top.ClearValue(c::RowDefinition::MaxHeightProperty());
    }
    auto fresh = check(!owner);
    Require(fresh != red && changes == 3, "resumed title has a new action");
    red.IsEnabled(true);
    peer.Invoke();
    frame();
    Require(closes == 1, "withdrawn automation peer stays inactive");
    content.Children().SetAt(0, second.row);
    active = &second;
    Require(binding->RebindGripperTitle(second.row, second.drag, second.close) && first.restored() && lease &&
                changes == 3,
            "template exchange retains input ownership");
    auto current = check(false);
    Invoke(fresh);
    Invoke(current);
    frame();
    Require(closes == 2 && edits == 1 && editor.SelectedText() == L"Local", "only the replacement action dispatches");
    if (!owner) {
        c::Grid::SetRow(body, 0);
        Require(!lease && second.restored(), "overlapping body returns the original close");
        c::Grid::SetRow(body, 1);
        second.row.FlowDirection(x::FlowDirection::RightToLeft);
        check(true);
    } else {
        EnableWindow(owner, TRUE);
        Require(IsWindowEnabled(owner), "owner input restored");
    }
    auto height = second.row.ActualHeight();
    auto bodyY = body.TransformToVisual(outer).TransformPoint({0, 0}).Y;
    binding->Close();
    frame();
    std::cout << "release span=" << second.span << " before=" << height << " after=" << second.row.ActualHeight()
              << std::endl;
    Require(std::abs(height - second.row.ActualHeight()) < 1 &&
                std::abs(bodyY - body.TransformToVisual(outer).TransformPoint({0, 0}).Y) < 1,
            "release preserves auto row height and document origin");
    Require(!lease && second.restored() && changes == (owner ? 4 : 6) && editor.SelectedText() == L"Local" &&
                hits(second.close, second.close),
            "original close, drag span and local column values restored");
    source.Content(nullptr);
}
// A host-owned island with the two implicit-column header layouts found in
// local resources. No private shell controls or speech services are loaded.
void CheckFloatingTitle(x::Hosting::DesktopWindowXamlSource const &source, HWND window, HWND bridge) {
    const auto owner = GetWindow(window, GW_OWNER);
    struct Header {
        c::Grid row;
        c::Border drag;
        c::Button close;
        explicit Header(bool large) {
            drag.Background(x::Media::SolidColorBrush({0, 0, 0, 0}));
            close.HorizontalAlignment(x::HorizontalAlignment::Right);
            close.VerticalAlignment(x::VerticalAlignment::Top);
            close.Width(large ? 32 : 24);
            close.Height(24);
            close.Padding({});
            if (large)
                close.Margin({4, 4, 4, 4});
            close.Content(winrt::box_value(L"X"));
            x::Automation::AutomationProperties::SetName(close, L"Close window");
            c::Grid::SetColumn(close, 1);
            row.Children().Append(drag);
            row.Children().Append(close);
        }
        bool returned() const {
            return row.ColumnDefinitions().Size() == 0 && row.Children().Size() == 2 &&
                   row.Children().GetAt(0) == drag && row.Children().GetAt(1) == close &&
                   drag.ReadLocalValue(c::Grid::ColumnProperty()) == x::DependencyProperty::UnsetValue() &&
                   c::Grid::GetColumn(close) == 1 && close.Visibility() == x::Visibility::Visible && close.IsEnabled();
        }
    } first(!!owner), next(!!owner);
    const int width = owner ? 160 : 144, height = owner ? 102 : 80, header = owner ? 32 : 24;
    c::UserControl host;
    host.HorizontalContentAlignment(x::HorizontalAlignment::Stretch);
    host.VerticalContentAlignment(x::VerticalAlignment::Stretch);
    c::Grid root, panel, content, body;
    c::Border tip, background, wrap;
    tip.Visibility(x::Visibility::Collapsed);
    host.Content(root);
    root.Children().Append(tip);
    root.Children().Append(panel);
    panel.Children().Append(content);
    for (auto const &grid : {panel, content}) {
        grid.HorizontalAlignment(x::HorizontalAlignment::Left);
        grid.VerticalAlignment(x::VerticalAlignment::Top);
    }
    content.Width(width);
    content.Height(height);
    c::RowDefinition top;
    top.Height({double(header), x::GridUnitType::Pixel});
    content.RowDefinitions().Append(top);
    content.RowDefinitions().Append(c::RowDefinition());
    c::Grid::SetRowSpan(background, 2);
    content.Children().Append(background);
    content.Children().Append(first.row);
    if (owner) {
        wrap.Child(body);
        c::Grid::SetRow(wrap, 1);
        content.Children().Append(wrap);
    } else {
        c::Grid::SetRow(body, 1);
        content.Children().Append(body);
    }
    c::Button help, settings, record;
    int actions{}, closes{}, exchanges{};
    help.HorizontalAlignment(x::HorizontalAlignment::Right);
    record.HorizontalAlignment(x::HorizontalAlignment::Center);
    settings.HorizontalAlignment(x::HorizontalAlignment::Left);
    for (auto button : {help, settings, record}) {
        button.Width(32);
        button.Height(32);
        body.Children().Append(button);
    }
    help.Click([&](auto const &, auto const &) { actions += 1; });
    settings.Click([&](auto const &, auto const &) { actions += 10; });
    record.Click([&](auto const &, auto const &) { actions += 100; });
    source.Content(host);
    auto active = &first;
    bool lease{}, staged{};
    CaptionEvents events{[&](auto const &b) { closes += lease && b == active->close ? 1 : 100; },
                         [&](bool take) {
                             if (take)
                                 staged = active->row.Children().Size() == 3 && active->close.IsEnabled() &&
                                          active->close.Visibility() == x::Visibility::Visible;
                             lease = take;
                             ++exchanges;
                             return true;
                         }};
    auto attach = [&](c::Button const &b) {
        return Title::AttachGripperTitle(source, first.row, first.drag, b, events);
    };
    // The desktop bridge initially reports an empty XamlRoot. Let the
    // hidden island receive its first size without showing the window.
    RenderFrame(source, window, root, false);
    std::cout << "hidden island=" << host.XamlRoot().Size().Width << "x" << host.XamlRoot().Size().Height << std::endl;
    Require(host.XamlRoot().Size().Width > width && !attach(first.close) && first.returned() && !exchanges,
            "embedded floating panel preserves input");
    auto resize = [&](int w) {
        auto dpi = GetDpiForWindow(window);
        for (auto handle : {window, bridge})
            winrt::check_bool(SetWindowPos(handle, nullptr, 0, 0, MulDiv(w, dpi, 96), MulDiv(height, dpi, 96),
                                           SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOZORDER));
        root.UpdateLayout();
    };
    resize(width);
    RenderFrame(source, window, root, false);
    if (owner) {
        EnableWindow(owner, FALSE);
        Require(!IsWindowEnabled(owner) && IsWindowEnabled(window), "modal child has its own input");
    }
    std::cout << "viewport=" << host.XamlRoot().Size().Width << "x" << host.XamlRoot().Size().Height
              << " header=" << header << " owned=" << !!owner << std::endl;
    Require(!attach(help) && first.returned() && !exchanges, "content action cannot replace window close");
    auto binding = attach(first.close);
    Require(binding && lease && staged && exchanges == 1 && !IsWindowVisible(window),
            "original input retired after staging before show");
    auto frame = [&] { RenderFrame(source, window, root); };
    auto hit = [&](x::FrameworkElement const &target, x::UIElement const &expected) {
        auto p = target.TransformToVisual(root).TransformPoint(
            {float(target.ActualWidth() / 2), float(target.ActualHeight() / 2)});
        for (auto node : x::Media::VisualTreeHelper::FindElementsInHostCoordinates(p, root))
            if (node == expected)
                return true;
        return false;
    };
    auto inspect = [&](bool rtl) {
        frame();
        auto &h = *active;
        auto strip = h.row.Children().GetAt(2).as<c::StackPanel>();
        auto key = strip.Children().GetAt(0).as<c::Button>();
        auto transform = key.TransformToVisual(root);
        auto a = transform.TransformPoint({0, 0});
        auto b = transform.TransformPoint({float(key.ActualWidth()), float(key.ActualHeight())});
        auto edge = std::min(a.X, b.X);
        auto origin = body.TransformToVisual(root).TransformPoint({0, 0});
        std::cout << "rtl=" << rtl << " edge=" << edge << " drag=" << h.drag.ActualWidth() << " body=" << origin.Y
                  << " exchanges=" << exchanges << std::endl;
        Require(lease && std::abs(edge - 8) < .5 && strip.Children().Size() == 1 && h.row.ColumnDefinitions().Size() == 2 &&
                    c::Grid::GetColumn(strip) == int(rtl) && c::Grid::GetColumn(h.drag) == int(!rtl) &&
                    c::Grid::GetColumn(h.close) == 1 && h.close.Visibility() == x::Visibility::Collapsed &&
                    !h.close.IsEnabled() && hit(key, key) && !hit(key, h.drag) && hit(h.drag, h.drag) &&
                    hit(help, help) && hit(settings, settings) && hit(record, record) &&
                    std::abs(origin.Y - header) < .5 && std::abs(body.ActualWidth() - width) < .5,
                "left edge, exclusive drag, fixed header and three content actions");
        return key;
    };
    auto light = inspect(false);
    Invoke(record);
    Invoke(help);
    Invoke(settings);
    Invoke(light);
    frame();
    Require(actions == 111 && closes == 1, "business and close dispatch separately");
    auto peer = x::Automation::Peers::ButtonAutomationPeer(light).as<x::Automation::Provider::IInvokeProvider>();
    if (owner) {
        first.close.Visibility(x::Visibility::Visible);
        first.close.IsEnabled(true);
        first.row.FlowDirection(x::FlowDirection::RightToLeft);
        Require(inspect(true) == light && exchanges == 1, "style refresh and mirroring keep a single live action");
        panel.MaxHeight(1);
        Require(!lease && first.returned(), "clipped floating panel returns the original controls");
        tip.Visibility(x::Visibility::Visible);
        panel.ClearValue(x::FrameworkElement::MaxHeightProperty());
        Require(!lease && first.returned(), "active tip retains the original title");
        tip.Visibility(x::Visibility::Collapsed);
    } else {
        resize(width + 48);
        frame();
        Require(!lease && first.returned(), "larger island withdraws the floating title");
        resize(width);
        frame();
    }
    auto fresh = inspect(!!owner);
    light.IsEnabled(true);
    peer.Invoke();
    frame();
    Require(fresh != light && closes == 1 && exchanges == 3, "old provider stays inactive after return");
    content.Children().SetAt(1, next.row);
    active = &next;
    Require(binding->RebindGripperTitle(next.row, next.drag, next.close) && first.returned() && exchanges == 3,
            "new row retains the native routing lease");
    auto current = inspect(false);
    Invoke(fresh);
    Invoke(current);
    frame();
    Require(closes == 2 && actions == 111, "only current template handles close");
    if (!owner) {
        background.Child(c::TextBlock());
        binding->Refresh();
        Require(!lease && next.returned(), "background with content is not a decoration");
        background.Child(nullptr);
        binding->Refresh();
    }
    binding->Close();
    frame();
    Require(!lease && next.returned() && hit(next.close, next.close) && hit(next.drag, next.drag) && hit(help, help) &&
                exchanges == (owner ? 4 : 6),
            "implicit column and original actions restored");
    if (owner) {
        Require(!IsWindowEnabled(owner), "release leaves owner policy to the host");
        EnableWindow(owner, TRUE);
    }
    source.Content(nullptr);
}
#include "research/xaml-probe/filter-band-check.h"
void CheckCommandBand(PCWSTR path) {
    auto plugin = LoadLibraryExW(path, nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    auto probe = reinterpret_cast<styler::AdapterProbeV1>(GetProcAddress(plugin, "MacdowsTitleLayoutProbeV1"));
    auto attach = reinterpret_cast<styler::AdapterAttachV1>(GetProcAddress(plugin, "MacdowsTitleLayoutAttachV1"));
    auto module = GetModuleHandleW(nullptr);
    HWND controller = CreateWindowW(L"STATIC", L"", WS_POPUP, 0,0,0,0, nullptr,nullptr,module,nullptr);
    WNDCLASSW cls{};
    cls.hInstance = module;
    cls.lpszClassName = L"SingleRowHost";
    cls.lpfnWndProc = [](HWND h,UINT m,WPARAM w,LPARAM l) -> LRESULT {
        if (m == WM_NCCALCSIZE) return 0;
        if (m == WM_NCHITTEST) return HTCAPTION;
        return DefWindowProcW(h,m,w,l);
    };
    Require(plugin && probe && attach && controller && RegisterClassW(&cls), "single row test setup");
    const DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME | WS_CLIPCHILDREN;
    auto window = CreateWindowExW(WS_EX_LAYERED,cls.lpszClassName,L"Host",style,
                                  60,80,960,120,nullptr,nullptr,module,nullptr);
    int closes{};
    Require(window && SetLayeredWindowAttributes(window,0,255,LWA_ALPHA) &&
            SetWindowSubclass(window,CancelDesktopClose,1,DWORD_PTR(&closes)), "host frame");
    x::Hosting::DesktopWindowXamlSource source;
    auto native = source.as<IDesktopWindowXamlSourceNative>();
    winrt::check_hresult(native->AttachToWindow(window));
    HWND bridge{};
    winrt::check_hresult(native->get_WindowHandle(&bridge));
    winrt::check_bool(SetWindowPos(bridge,nullptr,3,3,954,114,SWP_NOACTIVATE|SWP_SHOWWINDOW|SWP_NOZORDER));
    auto glass = CreateWindowExW(WS_EX_LAYERED|WS_EX_NOREDIRECTIONBITMAP,cls.lpszClassName,L"",
                                 WS_CHILD|WS_VISIBLE,3,3,954,114,window,nullptr,module,nullptr);
    c::UserControl wrapper;
    c::Grid row;
    for (int i=0;i<3;++i) {
        c::ColumnDefinition column;
        column.Width({1,i ? x::GridUnitType::Auto : x::GridUnitType::Star});
        row.ColumnDefinitions().Append(column);
    }
    row.Padding({2,2,2,2});
    row.ColumnSpacing(4);
    c::Frame page;
    c::Button settings, close;
    c::MenuFlyout flyout;
    c::TextBlock body;
    body.Text(L"Content");
    page.Content(body);
    settings.Flyout(flyout);
    settings.Content(winrt::box_value(L"Options"));
    close.Content(winrt::box_value(L"Close"));
    x::Automation::AutomationProperties::SetName(close,L"Close");
    c::Grid::SetColumn(settings,1);
    c::Grid::SetColumn(close,2);
    row.Children().Append(page);
    row.Children().Append(settings);
    row.Children().Append(close);
    wrapper.Content(row);
    source.Content(wrapper);
    RenderFrame(source,window,row);
    auto bounds=[&](){
        RECT r{};
        winrt::check_hresult(DwmGetWindowAttribute(window,DWMWA_EXTENDED_FRAME_BOUNDS,&r,sizeof(r)));
        return r;
    };
    auto before=bounds();
    const auto original=GetWindowLongW(window,GWL_STYLE);
    styler::AdapterContextV1 ctx{};
    ctx.window=window;
    ctx.owner=controller;
    ctx.adapterId=296;
    Require(glass && probe(&ctx)==ERROR_NOT_SUPPORTED,"do not replace an unnamed business button");
    close.Name(L"CloseButton");
    auto status=probe(&ctx);
    printf("band probe=%lu width=%g close=%g\n",status,row.ActualWidth(),close.ActualWidth());
    Require(status==ERROR_SUCCESS && SetPropW(window,styler::RequestProperty,controller),"confirmed band");
    auto attached=attach(&ctx);
    RemovePropW(window,styler::RequestProperty);
    printf("band attach=%lu\n",attached);
    Require(attached==ERROR_SUCCESS,"band handoff");
    RenderFrame(source,window,row);
    auto active=bounds();
    Require(EqualRect(&before,&active) && !close.IsEnabled() && close.Visibility()==x::Visibility::Collapsed &&
            settings.IsEnabled() && settings.Flyout()==flyout && page.Content()==body &&
            row.RowDefinitions().Size()==0 && row.Children().Size()==4 && row.ColumnDefinitions().Size()==4,
            "one row, intact menu and page, original key retired");
    auto group=row.Children().GetAt(3).as<c::StackPanel>();
    auto inactive=group.Children().GetAt(1).as<c::StackPanel>();
    Require(inactive.Children().Size()==2 && !inactive.Children().GetAt(0).as<c::Button>().IsEnabled() &&
            !inactive.Children().GetAt(1).as<c::Button>().IsEnabled(),"unavailable roles remain disabled");
    auto center=[&](int i){
        auto read=[&](styler::Metric m){return LONG(SendMessageW(window,styler::DiagnosticMessage(),WPARAM(m),i));};
        return POINT{read(styler::Metric::ButtonCenterX),read(styler::Metric::ButtonCenterY)};
    };
    for(int i=0;i<3;i++) {
        auto pt=center(i);
        printf("slot=%d x=%ld y=%ld\n",i,pt.x-active.left,pt.y-active.top);
        Require(pt.x-active.left==MulDiv(18+i*20,GetDpiForWindow(window),96) && pt.y==center(0).y,"physical left slots");
    }
    Require(row.Padding()==x::Thickness{2,2,2,2} && row.ColumnSpacing()==4,"retain host gutters");
    auto point=center(0);
    Require(SendMessageW(window,WM_NCHITTEST,0,MAKELPARAM(point.x,point.y))==HTCLIENT &&
            SendMessageW(window,WM_NCHITTEST,0,MAKELPARAM(active.left+400,point.y))==HTCAPTION,"red hit and drag");
    ScreenToClient(glass,&point);
    auto click=[&]{
        SendMessageW(glass,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(point.x,point.y));
        SendMessageW(glass,WM_LBUTTONUP,0,MAKELPARAM(point.x,point.y));
    };
    SendMessageW(glass,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(point.x,point.y));
    SendMessageW(glass,WM_CANCELMODE,0,0);
    SendMessageW(glass,WM_LBUTTONUP,0,MAKELPARAM(point.x,point.y));
    RenderFrame(source,window,row);
    Require(!closes,"cancelled native press");
    click();
    RenderFrame(source,window,row);
    Require(closes==1 && IsWindow(window),"native close veto");
    click();
    Require(SendMessageW(window,styler::DetachMessage(),WPARAM(controller),0)==styler::Acknowledged,"release");
    RenderFrame(source,window,row);
    auto restored=bounds();
    Require(closes==1 && EqualRect(&before,&restored) && GetWindowLongW(window,GWL_STYLE)==original &&
            close.IsEnabled() && close.Visibility()==x::Visibility::Visible && settings.Flyout()==flyout &&
            c::Grid::GetColumn(page)==0 && c::Grid::GetColumn(settings)==1 && c::Grid::GetColumn(close)==2 &&
            row.Children().Size()==3 && row.ColumnDefinitions().Size()==3,"restore and reject late release");
    source.Content(nullptr);
    source.Close();
    DestroyWindow(window);
    DestroyWindow(controller);
    puts("PASS single row ownership and rollback");
}

int wmain(int argc, wchar_t **argv) try {
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    auto manager = x::Hosting::WindowsXamlManager::InitializeForCurrentThread();
    HWND owner{};
    if (argc == 3 && !wcscmp(argv[1], L"--command-band")) {
        CheckCommandBand(argv[2]);
        manager.Close();
        return 0;
    }
    if (argc == 3 && (!wcscmp(argv[1], L"--filter-band") || !wcscmp(argv[1], L"--filter-source") ||
                      !wcscmp(argv[1], L"--filter-joint") || !wcscmp(argv[1], L"--filter-content") ||
                      !wcscmp(argv[1], L"--filter-root") || !wcscmp(argv[1], L"--filter-commands"))) {
        CheckFilterBand(argv[2], argv[1]);
        manager.Close();
        return 0;
    }
    const bool directInset = argc == 2 && !wcscmp(argv[1], L"--core-inset-direct");
    if (argc == 2 && (directInset || !wcscmp(argv[1], L"--core-inset") || !wcscmp(argv[1], L"--core-inset-secondary") ||
                      !wcscmp(argv[1], L"--core-inset-conflict") || !wcscmp(argv[1], L"--core-inset-pane"))) {
        CheckCoreInset(!wcscmp(argv[1], L"--core-inset-secondary") || !wcscmp(argv[1], L"--core-inset-conflict"),
                       !wcscmp(argv[1], L"--core-inset-conflict"),
                       directInset || !wcscmp(argv[1], L"--core-inset-pane"), directInset);
        manager.Close();
        return 0;
    }
    if (argc == 2 && !wcscmp(argv[1], L"--core-compact-layers")) {
        CheckFramePresenter(nullptr, nullptr, false, false, true, true, false, false, true, true);
        manager.Close();
        return 0;
    }
    if (argc == 2 && (!wcscmp(argv[1], L"--core-compact") || !wcscmp(argv[1], L"--core-compact-owned") ||
                      !wcscmp(argv[1], L"--core-compact-commands"))) {
        const bool owned = !wcscmp(argv[1], L"--core-compact-owned");
        CheckFramePresenter(nullptr, nullptr, owned, false, true, true, owned,
                            !wcscmp(argv[1], L"--core-compact-commands"), true);
        manager.Close();
        return 0;
    }
    if (argc == 2 && !wcscmp(argv[1], L"--core-disabled-command")) {
        CheckFramePresenter(nullptr, nullptr, false, true, true, true, false, true);
        manager.Close();
        return 0;
    }
    if (argc == 2 && (!wcscmp(argv[1], L"--core-command") || !wcscmp(argv[1], L"--core-command-owned"))) {
        const bool owned = !wcscmp(argv[1], L"--core-command-owned");
        CheckFramePresenter(nullptr, nullptr, owned, false, true, true, owned, true);
        manager.Close();
        return 0;
    }
    if (argc == 2 && (!wcscmp(argv[1], L"--core-session") || !wcscmp(argv[1], L"--core-session-page") ||
                      !wcscmp(argv[1], L"--core-session-frame"))) {
        CheckFramePresenter(nullptr, nullptr, !!wcscmp(argv[1], L"--core-session"), false, true, true,
                            !wcscmp(argv[1], L"--core-session-frame"));
        manager.Close();
        return 0;
    }
    if (argc == 2 && (!wcscmp(argv[1], L"--core-presenter") || !wcscmp(argv[1], L"--core-presenter-page"))) {
        CheckFramePresenter(nullptr, nullptr, !!wcscmp(argv[1], L"--core-presenter"), false, true);
        manager.Close();
        return 0;
    }
    const bool permissionOwned = argc == 2 && !wcscmp(argv[1], L"--frame-permission-owned");
    const bool permission = permissionOwned || (argc == 2 && !wcscmp(argv[1], L"--frame-permission"));
    const bool frameOwned = permissionOwned || (argc == 2 && !wcscmp(argv[1], L"--frame-presenter-owned"));
    const bool framePresenter = permission || frameOwned || (argc == 2 && !wcscmp(argv[1], L"--frame-presenter"));
    bool tabStrip = argc == 2 && !wcscmp(argv[1], L"--tab-strip");
    const bool autoOwned = argc == 3 && !wcscmp(argv[1], L"--discover-owned");
    const bool directBack = (argc == 2 && !wcscmp(argv[1], L"--startup-back-direct")) ||
                            (argc == 3 && !wcscmp(argv[1], L"--discover-back-direct"));
    const bool parallelBack = directBack || (argc == 2 && !wcscmp(argv[1], L"--startup-back-pane")) ||
                              (argc == 3 && !wcscmp(argv[1], L"--discover-back-pane"));
    const bool wrappedBack = parallelBack || (argc == 2 && !wcscmp(argv[1], L"--startup-back-grid")) ||
                             (argc == 3 && !wcscmp(argv[1], L"--discover-back-grid"));
    const bool liveBack = argc == 2 && (wrappedBack || !wcscmp(argv[1], L"--startup-back"));
    const bool startup = liveBack || (argc == 2 && !wcscmp(argv[1], L"--startup-navigation"));
    const bool discoverBack = wrappedBack || liveBack || (argc == 3 && !wcscmp(argv[1], L"--discover-back"));
    const bool discover =
        discoverBack || startup || autoOwned || (argc == 3 && !wcscmp(argv[1], L"--discover-navigation"));
    bool desktop =
        discover || tabStrip || (argc == 2 && (!wcscmp(argv[1], L"--desktop") || !wcscmp(argv[1], L"--desktop-owned")));
    if (frameOwned || autoOwned ||
        (argc == 2 && (!wcscmp(argv[1], L"--desktop-owned") || !wcscmp(argv[1], L"--page-owned") ||
                       !wcscmp(argv[1], L"--gripper-owned") || !wcscmp(argv[1], L"--floating-owned") ||
                       !wcscmp(argv[1], L"--frame-band-owned")))) {
        owner = CreateWindowExW(0, L"STATIC", L"Page owner", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 640,
                                400, nullptr, nullptr, GetModuleHandle(nullptr), nullptr);
        winrt::check_bool(owner != nullptr);
        ShowWindow(owner, SW_SHOWNOACTIVATE);
    }
    bool replaceBridge = argc == 4 && !wcscmp(argv[1], L"--native-bridge");
    bool innerDrag = argc == 4 && !wcscmp(argv[1], L"--native-inner");
    bool refreshDrag = innerDrag || replaceBridge || (argc == 4 && !wcscmp(argv[1], L"--native-refresh"));
    bool nativeDrag = refreshDrag || (argc == 3 && !wcscmp(argv[1], L"--native-drag"));
    bool pageIcon = argc == 2 && !wcscmp(argv[1], L"--page-icon-title");
    DWORD style = nativeDrag ? WS_POPUP | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX
                  : (desktop || pageIcon || framePresenter)
                      ? (owner ? WS_POPUP | WS_CAPTION | WS_SYSMENU : WS_OVERLAPPEDWINDOW)
                      : WS_POPUP;
    WNDCLASSW type{};
    type.hInstance = GetModuleHandleW(nullptr);
    type.lpszClassName = L"IslandNavigationTest";
    type.lpfnWndProc = DefWindowProcW;
    if (startup)
        winrt::check_bool(RegisterClassW(&type) != 0);
    auto window = CreateWindowExW(discover ? WS_EX_NOREDIRECTIONBITMAP : 0, startup ? type.lpszClassName : L"STATIC",
                                  L"Island title check", style, 0, 0, 850, 360, owner, nullptr,
                                  GetModuleHandle(nullptr), nullptr);
    winrt::check_bool(window != nullptr);
    x::Hosting::DesktopWindowXamlSource source;
    auto native = source.as<IDesktopWindowXamlSourceNative>();
    winrt::check_hresult(native->AttachToWindow(window));
    HWND bridge{};
    winrt::check_hresult(native->get_WindowHandle(&bridge));
    SetWindowPos(bridge, nullptr, 0, 0, 850, 360, SWP_NOZORDER | SWP_SHOWWINDOW);
    bool pending = argc == 2 && !wcscmp(argv[1], L"--pending-command");
    if (!pending && (discover || argc == 2 || nativeDrag || (argc == 3 && !wcscmp(argv[1], L"--row-change")))) {
        if (framePresenter)
            CheckFramePresenter(source, window, frameOwned, permission);
        else if (discoverBack)
            CheckDiscoveredBack(source, window, liveBack ? nullptr : argv[2], wrappedBack, parallelBack, directBack);
        else if (discover)
            CheckNavigation(source, window, true, startup ? nullptr : argv[2], startup);
        else if (refreshDrag)
            CheckNativeRefresh(source, window, argv[2], argv[3], replaceBridge, innerDrag);
        else if (argc == 3)
            CheckPresenter(source, window, argv[2], !nativeDrag, nativeDrag);
        else if (!wcscmp(argv[1], L"--row-change"))
            CheckRowEdit(source, window);
        else if (!wcscmp(argv[1], L"--mode-return"))
            CheckModeReturn(source, window);
        else if (!wcscmp(argv[1], L"--inner-lights"))
            CheckModeReturn(source, window, true);
        else if (pageIcon)
            CheckPageIconTitle(source, window);
        else if (tabStrip)
            CheckTabStrip(source, window);
        else if (desktop)
            CheckNavigation(source, window, true);
        else if (!wcscmp(argv[1], L"--frame-band") || !wcscmp(argv[1], L"--frame-band-owned"))
            CheckFrameBand(source, window, !!owner);
        else if (!wcscmp(argv[1], L"--navigation"))
            CheckNavigation(source, window);
        else if (!wcscmp(argv[1], L"--icon-title"))
            CheckIconTitle(source, window);
        else if (!wcscmp(argv[1], L"--form-title"))
            CheckFormTitle(source, window);
        else if (!wcscmp(argv[1], L"--gripper-title") || !wcscmp(argv[1], L"--gripper-owned"))
            CheckGripperTitle(source, window);
        else if (!wcscmp(argv[1], L"--floating-title") || !wcscmp(argv[1], L"--floating-owned"))
            CheckFloatingTitle(source, window, bridge);
        else if (!wcscmp(argv[1], L"--page-owned") || !wcscmp(argv[1], L"--page-title"))
            CheckPageTitle(source, window);
        else if (!wcscmp(argv[1], L"--inset-title"))
            CheckInsetTitle(source, window);
        else
            CheckPresenter(source, window, argv[1]);
        if (!discover && (!desktop || owner))
            source.Close();
        DestroyWindow(window);
        if (owner) {
            Require(IsWindowVisible(owner) && IsWindowEnabled(owner), "owner still available after child destruction");
            DestroyWindow(owner);
        }
        manager.Close();
        return 0;
    }
    Sample s(false);
    if (pending) {
        source.Content(s.root);
        s.binding = Title::Attach(source, s.row, s.close, s.minimize, s.maximize);
        Require(!!s.binding, "attach command title");
        RenderFrame(source, window, s.root);
        auto group = s.Verify(false, 3);
        auto light = group.Children().GetAt(0).as<c::Button>();
        auto navigation = winrt::make_self<Command>();
        s.back.Command(*navigation);
        // Native modal owners can keep a fully enabled XAML tree. A host
        // may also show its dialog inside CanExecute.
        auto send = [&] { light.Command().Execute(light.CommandParameter()); };
        EnableWindow(window, FALSE);
        send();
        EnableWindow(window, TRUE);
        auto disabled = s.action->count;
        s.action->onQuery = [&] { EnableWindow(window, FALSE); };
        send();
        bool duringQuery = !IsWindowEnabled(window);
        EnableWindow(window, TRUE);
        auto afterQuery = s.action->count;
        s.row.Translation({48, 0, 0});
        send();
        s.row.Translation({0, 0, 0});
        group.Scale({1.25f, 1.25f, 1});
        send();
        group.Scale({1, 1, 1});
        std::cout << "interrupt disabled=" << disabled << " query=" << afterQuery << " total=" << s.action->count
                  << std::endl;
        Require(duringQuery && !s.action->count && s.Verify(false, 3) == group,
                "disabled owner, modal query and transformed title reject old commands");
        // A click handler replaces the original before ButtonBase executes ICommand.
        auto token = light.Click([&](auto const &, auto const &) { s.end.Children().RemoveAtEnd(); });
        Invoke(light);
        Invoke(s.back);
        MSG msg{};
        while (!navigation->count && GetMessageW(&msg, nullptr, 0, 0) > 0) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        light.Click(token);
        Require(s.end.Children().Size() == 2 && navigation->last == 4, "click edit and navigation");
        Require(!s.action->count, "detached caption cannot execute before refresh");
        s.end.Children().Append(s.close);
        s.binding->Refresh();
        auto previous = light.Command();
        auto next = winrt::make_self<Command>();
        s.close.Command(*next);
        previous.Execute(s.close.CommandParameter());
        Require(!s.action->count && !next->count && !light.Command() && !light.CommandParameter(),
                "old command retired");
        light = group.Children().GetAt(0).as<c::Button>();
        light.Command().Execute(light.CommandParameter());
        Require(next->count == 1 && next->last == 1, "new command executes once");
        s.start.Children().InsertAt(0, c::Button());
        light.Command().Execute(light.CommandParameter());
        Require(next->count == 1, "displaced light cannot execute");
        s.binding->Refresh();
        s.row.FlowDirection(x::FlowDirection::RightToLeft);
        s.close.CommandParameter(winrt::box_value(8));
        Require(!light.Command() && !light.IsEnabled(), "previous parameter retired");
        light = group.Children().GetAt(0).as<c::Button>();
        light.Command().Execute(light.CommandParameter());
        Require(next->count == 2 && next->last == 8, "mirrored light forwards latest parameter");
        auto red = [&] { return group.Children().GetAt(0).as<c::Button>(); };
        auto yellow = group.Children().GetAt(1);
        auto green = group.Children().GetAt(2);
        auto flush = [&] {
            auto expected = navigation->count + 1;
            Invoke(s.back);
            while (navigation->count < expected && GetMessageW(&msg, nullptr, 0, 0) > 0) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
            Require(navigation->count == expected && navigation->last == 4, "independent navigation delivered");
        };
        int exposed{};
        auto watch = [&](auto const &, auto const &) { ++exposed; };
        auto enabled = s.close.RegisterPropertyChangedCallback(c::Control::IsEnabledProperty(), watch);
        auto shown = s.close.RegisterPropertyChangedCallback(x::UIElement::VisibilityProperty(), watch);
        auto first = red();
        auto saved = first.Command();
        // Invoke can dispatch inline on the island thread. Change the host
        // from Click itself so the edit always precedes ButtonBase::Execute.
        auto editOnClick = [&](auto edit) {
            auto active = red();
            bool ran{};
            auto change = active.Click([&](auto const &, auto const &) {
                ran = true;
                edit();
            });
            Invoke(active);
            flush();
            active.Click(change);
            Require(ran, "host edited the command before execution");
        };
        editOnClick([&] { s.close.CommandParameter(winrt::box_value(10)); });
        int during = next->count - 2;
        saved.Execute(s.close.CommandParameter());
        int retained = next->count - 2 - during;
        auto other = winrt::make_self<Command>();
        editOnClick([&] { s.close.Command(*other); });
        int changedTarget = other->count;
        auto oldParameter = s.close.CommandParameter();
        editOnClick([&] {
            s.close.CommandParameter(winrt::box_value(11));
            s.close.CommandParameter(oldParameter);
        });
        int roundTrip = other->count - changedTarget;
        editOnClick([&] {
            s.close.Command(*next);
            s.close.Command(*other);
        });
        int reselected = other->count - changedTarget - roundTrip;
        std::cout << "stale click parameter=" << during << " retained=" << retained
                  << " changed target=" << changedTarget << " parameter roundtrip=" << roundTrip
                  << " command roundtrip=" << reselected << " original changes=" << exposed << std::endl;
        Require(!during && !retained && !changedTarget && !roundTrip && !reselected && next->count == 2 &&
                    !s.action->count,
                "no stale caption delivery across command or parameter changes");
        RenderFrame(source, window, s.root);
        Require(!exposed && !first.Command() && !first.CommandParameter() && !first.IsHitTestVisible() &&
                    !first.IsEnabled() && red() != first && group.Children().GetAt(1) == yellow &&
                    group.Children().GetAt(2) == green && s.Verify(true, 3) == group,
                "retire only the changed light");
        Invoke(red());
        flush();
        Require(other->count == 1 && other->last == 10, "current command delivered once after handoff");
        s.close.UnregisterPropertyChangedCallback(c::Control::IsEnabledProperty(), enabled);
        s.close.UnregisterPropertyChangedCallback(x::UIElement::VisibilityProperty(), shown);
        auto queried = red();
        other->onQuery = [&] { s.close.CommandParameter(winrt::box_value(12)); };
        queried.Command().Execute(queried.CommandParameter());
        Require(other->count == 1 && !queried.Command() && winrt::unbox_value<int>(red().CommandParameter()) == 12,
                "CanExecute retarget cannot send stale input");
        editOnClick([&] {
            s.close.Command(nullptr);
            s.close.Command(*other);
        });
        Require(!s.close.IsEnabled() && other->count == 1 && red().IsEnabled(),
                "removing and restoring a command cannot revive a stale click");
        Invoke(red());
        flush();
        Require(other->count == 2 && other->last == 12, "updated action remains available");
        auto retired = red();
        s.binding.reset();
        Require(!retired.Command() && !retired.CommandParameter() && s.close.IsEnabled() &&
                    s.close.Visibility() == x::Visibility::Visible && s.end.Children().Size() == 3 &&
                    s.close.Command() == *other && winrt::unbox_value<int>(s.close.CommandParameter()) == 12,
                "detach restores the current host controls");
        source.Close();
        DestroyWindow(window);
        manager.Close();
        return 0;
    }
    c::ColumnDefinition sidebar, body;
    sidebar.Width({120, x::GridUnitType::Pixel});
    s.root.ColumnDefinitions().Append(sidebar);
    s.root.ColumnDefinitions().Append(body);
    c::TextBox editor;
    editor.Text(L"body input");
    c::Grid::SetColumn(editor, 1);
    c::Grid::SetRow(editor, 1);
    s.root.Children().Append(editor);
    source.Content(s.root);
    Require(!Title::Attach(source, s.row, s.close, s.minimize, s.maximize) && s.close.IsEnabled(),
            "reject title limited to sidebar");
    c::Grid::SetColumnSpan(s.row, 2);
    s.row.HorizontalAlignment(x::HorizontalAlignment::Center);
    Require(!Title::Attach(source, s.row, s.close, s.minimize, s.maximize) && s.close.IsEnabled() &&
                s.close.Visibility() == x::Visibility::Visible,
            "reject centered row");
    s.row.HorizontalAlignment(x::HorizontalAlignment::Stretch);
    s.binding = Title::Attach(source, s.row, s.close, s.minimize, s.maximize);
    if (!s.binding)
        std::cerr << "row max " << s.row.MaxWidth() << " transform " << !!s.row.RenderTransform() << " column max "
                  << s.row.ColumnDefinitions().GetAt(0).MaxWidth() << " edge max " << s.start.MaxWidth() << " enabled "
                  << s.close.IsEnabled() << std::endl;
    Require(s.binding && !s.close.IsEnabled() && !IsWindowVisible(window), "before show");
    auto native2 = source.as<IDesktopWindowXamlSourceNative2>();
    auto until = [&](auto done) {
        MSG message{};
        while (!done() && GetMessageW(&message, nullptr, 0, 0) > 0) {
            BOOL handled{};
            winrt::check_hresult(native2->PreTranslateMessage(&message, &handled));
            if (!handled) {
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }
        }
    };
    bool rendered = false, ready = false;
    auto token = x::Media::CompositionTarget::Rendering([&](auto const &, auto const &) {
        if (!rendered)
            ready = s.start.Children().Size() == 2 && !s.close.IsEnabled() &&
                    s.close.Visibility() == x::Visibility::Collapsed &&
                    s.start.Children().GetAt(0).as<x::FrameworkElement>().ActualWidth() > 0;
        rendered = true;
    });
    ShowWindow(window, SW_SHOWNOACTIVATE);
    until([&] { return rendered; });
    x::Media::CompositionTarget::Rendering(token);
    Require(ready, "first XAML rendering");
    auto group = s.Verify(false, 3);
    auto light = group.Children().GetAt(0).as<c::Button>();
    Invoke(light);
    until([&] { return s.action->count != 0; });
    Require(s.action->count == 1 && s.action->last == 1, "original command and parameter");
    Invoke(s.back);
    until([&] { return s.action->count > 1; });
    Require(s.action->count == 2 && s.action->last == 4, "back command");
    s.close.CommandParameter(winrt::box_value(9));
    Require(!light.Command() && !light.IsHitTestVisible(), "old parameter no longer interactive");
    light = group.Children().GetAt(0).as<c::Button>();
    Require(winrt::unbox_value<int>(light.CommandParameter()) == 9, "parameter refresh");
    s.close.IsEnabled(true);
    s.close.Visibility(x::Visibility::Visible);
    s.row.FlowDirection(x::FlowDirection::RightToLeft);
    s.Verify(true, 3);
    s.row.FlowDirection(x::FlowDirection::LeftToRight);
    s.Verify(false, 3);
    s.row.HorizontalAlignment(x::HorizontalAlignment::Center);
    Require(s.close.IsEnabled() && s.start.Children().Size() == 1, "fallback on centered style");
    s.row.HorizontalAlignment(x::HorizontalAlignment::Stretch);
    Require(!s.close.IsEnabled() && s.start.Children().Size() == 2, "recover on full width");
    auto renew = [&] {
        auto current = group.Children().GetAt(0).as<c::Button>();
        Require(current != light && !light.IsEnabled() && !light.IsHitTestVisible() && !light.Command(),
                "retired input remains inactive after recovery");
        light = current;
    };
    renew();
    s.action->available = false;
    s.action->changed(*s.action, nullptr);
    Require(!light.IsEnabled() && !s.close.IsEnabled(), "CanExecute disabled");
    s.action->available = true;
    s.action->changed(*s.action, nullptr);
    Require(light.IsEnabled() && !s.close.IsEnabled(), "CanExecute restored");
    c::Grid::SetColumnSpan(s.row, 1);
    Require(s.close.IsEnabled() && !light.Command() && !light.CommandParameter(), "local title releases command");
    c::Grid::SetColumnSpan(s.row, 2);
    renew();
    Require(!s.close.IsEnabled() && light.Command() && light.Command().CanExecute(light.CommandParameter()) &&
                winrt::unbox_value<int>(light.CommandParameter()) == 9,
            "spanning title restores latest command");
    body.MaxWidth(200);
    Require(s.close.IsEnabled() && s.start.Children().Size() == 1, "bounded body withdraws");
    body.ClearValue(c::ColumnDefinition::MaxWidthProperty());
    s.root.BorderThickness({8, 0, 0, 0});
    Require(s.close.IsEnabled() && s.start.Children().Size() == 1, "inset grid withdraws");
    s.root.BorderThickness({});
    s.row.Clip(x::Media::RectangleGeometry());
    Require(s.close.IsEnabled() && s.start.Children().Size() == 1, "clipped title withdraws");
    s.row.Clip(nullptr);
    renew();
    Require(s.Verify(false, 3) == group && editor.Text() == L"body input" && c::Grid::GetColumn(editor) == 1 &&
                s.root.ColumnDefinitions().GetAt(0) == sidebar,
            "same lights and split body after style changes");
    c::ColumnDefinition newBody, newMiddle;
    newBody.Width({1, x::GridUnitType::Star});
    newMiddle.Width({1, x::GridUnitType::Star});
    s.root.ColumnDefinitions().SetAt(1, newBody);
    s.row.ColumnDefinitions().SetAt(1, newMiddle);
    s.binding->Refresh();
    Require(!s.close.IsEnabled() && s.start.Children().GetAt(0) == group,
            "same lights after host replaces body and title columns");
    newBody.MaxWidth(120);
    Require(s.close.IsEnabled() && !light.Command(), "replacement body constraint withdraws synchronously");
    newBody.ClearValue(c::ColumnDefinition::MaxWidthProperty());
    renew();
    Require(!s.close.IsEnabled() && light.Command() && light.Command().CanExecute(light.CommandParameter()),
            "replacement body constraint cleared");
    newMiddle.Width({0, x::GridUnitType::Star});
    Require(s.close.IsEnabled() && !light.Command(), "zero-weight replacement title releases commands");
    c::ColumnDefinition restored;
    restored.MaxWidth(150);
    s.row.ColumnDefinitions().SetAt(1, restored);
    s.binding->Refresh();
    Require(s.close.IsEnabled() && !light.Command(), "bounded replacement stays withdrawn");
    restored.ClearValue(c::ColumnDefinition::MaxWidthProperty());
    renew();
    Require(!s.close.IsEnabled() && s.start.Children().GetAt(0) == group,
            "new column observed even when replaced during withdrawal");
    c::Grid::SetRow(editor, 0);
    Require(s.close.IsEnabled() && !light.Command(), "body moved over title releases commands");
    c::Grid::SetRow(editor, 1);
    renew();
    c::Grid::SetColumnSpan(s.search, 2);
    Require(s.close.IsEnabled() && !light.Command(), "overlapping search field retains its native layout");
    c::Grid::SetColumnSpan(s.search, 1);
    renew();
    Require(s.Verify(false, 3) == group && editor.Text() == L"body input" &&
                winrt::unbox_value<int>(light.CommandParameter()) == 9,
            "restored columns preserve input and command");
    s.start.Children().RemoveAt(0);
    s.binding->Refresh();
    Require(s.start.Children().GetAt(0) == group, "host child collection refresh");
    Sample replacement(true);
    source.Content(replacement.root);
    Require(s.binding->Rebind(replacement.row, replacement.close), "replace entire command root");
    auto newGroup = replacement.Verify(false, 1);
    s.row.Visibility(x::Visibility::Collapsed);
    Require(!replacement.close.IsEnabled() && !light.Command() &&
                newGroup.Children().GetAt(0).as<c::Button>().Command() != nullptr,
            "only replacement root commands remain live");
    s.binding.reset();
    Require(replacement.close.IsEnabled() && replacement.start.Children().Size() == 1, "replacement root released");
    Require(s.close.IsEnabled() && s.close.Visibility() == x::Visibility::Visible && s.start.Children().Size() == 1 &&
                s.end.Children().Size() == 3 && !light.Command() && c::Grid::GetColumnSpan(s.row) == 2,
            "restore hierarchy and release light command");
    Sample dialog(true);
    source.Content(dialog.root);
    c::ColumnDefinition local;
    local.Width({200, x::GridUnitType::Pixel});
    dialog.root.ColumnDefinitions().Append(local);
    Require(!Title::Attach(source, dialog.row, dialog.close) && dialog.close.IsEnabled(),
            "reject single fixed root column");
    local.Width({1, x::GridUnitType::Star});
    dialog.binding = Title::Attach(source, dialog.row, dialog.close);
    Require(!!dialog.binding, "rebuilt close-only title");
    dialog.Verify(false, 1);
    dialog.close.Command(nullptr);
    Require(dialog.start.Children().Size() == 1 && dialog.close.IsEnabled() &&
                dialog.close.Visibility() == x::Visibility::Visible,
            "withdraw on command removal");
    dialog.close.Command(*dialog.action);
    Require(!dialog.close.IsEnabled() && dialog.start.Children().Size() == 2, "command restored");
    dialog.binding.reset();
    source.Close();
    DestroyWindow(window);
    manager.Close();
    return 0;
} catch (winrt::hresult_error const &e) {
    std::wcerr << L"HRESULT " << std::hex << e.code().value << L" " << e.message().c_str() << std::endl;
    return 1;
} catch (std::exception const &e) {
    std::cerr << "failed " << e.what() << std::endl;
    return 2;
}
