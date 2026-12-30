// Observe only the presenter hierarchy in a newly created, isolated host.
// Never inspect tab labels, input contents, or the body of the document.
#include "../../island-drag-caption.h"
#include "../../adapter-api.h"
#include "../../adapter-owner-watch.h"
#include <winrt/Windows.UI.Xaml.Automation.Peers.h>
#include <winrt/Windows.UI.Xaml.Automation.Provider.h>
#include "../../island-roots.h"
#include <fstream>
#include <string>

namespace {
using namespace styler;
using namespace styler::island;
constexpr UINT_PTR Profile = 386;
UINT TestMessage() {
    static const auto msg = RegisterWindowMessageW(L"WindowChanger.Research.PrivatePresenter.1");
    return msg;
}
bool PrivateDesktop() {
    wchar_t name[256]{};
    DWORD length{};
    wchar_t expected[256]{};
    auto size = GetEnvironmentVariableW(L"WC_ISLAND_DESKTOP", expected, ARRAYSIZE(expected));
    if (!size || size >= ARRAYSIZE(expected)) return false;
    return GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()), UOI_NAME,
        name, sizeof(name), &length) && !wcscmp(name, expected) && std::wstring_view(name).starts_with(L"WindowChanger-StartupTest-Capture-");
}
void Layout(std::ofstream& log, x::UIElement const& element, unsigned depth) {
    auto e = element.try_as<x::FrameworkElement>();
    if (!e) return;
    log << std::string(depth, ' ') << winrt::to_string(winrt::get_class_name(e))
        << " row=" << c::Grid::GetRow(e) << " column=" << c::Grid::GetColumn(e)
        << " visible=" << (e.Visibility() == x::Visibility::Visible) << " width=" << e.Width()
        << " actual=" << e.ActualWidth() << " height=" << e.ActualHeight();
    if (auto b = e.try_as<c::Button>()) {
        log << " role=" << winrt::to_string(e.Name()) << " enabled=" << b.IsEnabled()
            << " named=" << !x::Automation::AutomationProperties::GetName(e).empty();
    }
    if (auto grid = e.try_as<c::Grid>())
        log << " columns=" << grid.ColumnDefinitions().Size() << " rows=" << grid.RowDefinitions().Size();
    log << '\n';
    if (depth >= 3 || c::Grid::GetRow(e) != 0) return;
    if (auto p = e.try_as<c::Panel>())
        for (auto const& child : p.Children()) Layout(log, child, depth + 1);
}
// Only record types and layout slots in the top branch. Never read
// labels, tab contents or terminal buffers.
void StripLayout(std::ofstream& log, x::DependencyObject const& node, unsigned depth=0) {
    auto e=node.try_as<x::FrameworkElement>();
    if (!e || depth>14) return;
    auto type=winrt::get_class_name(e);
    log << std::string(depth,' ') << winrt::to_string(type) << " r=" << c::Grid::GetRow(e)
        << " c=" << c::Grid::GetColumn(e) << " span=" << c::Grid::GetColumnSpan(e)
        << " visible=" << (e.Visibility()==x::Visibility::Visible);
    if (auto g=e.try_as<c::Grid>()) {
        log << " cols=" << g.ColumnDefinitions().Size() << " rows=" << g.RowDefinitions().Size();
        if (depth < 2) {
            for (const auto& col : g.ColumnDefinitions())
                log << " column=" << int(col.Width().GridUnitType) << "/" << col.Width().Value << "/" << col.ActualWidth();
        }
    }
    if (depth < 3) log << " size=" << e.ActualWidth() << "/" << e.ActualHeight()
                       << " hit=" << e.IsHitTestVisible() << " direction=" << int(e.FlowDirection());
    log << std::endl;
    if (c::Grid::GetRow(e)>0 || e.try_as<c::ListViewBase>() || e.try_as<c::Primitives::ButtonBase>() ||
        e.try_as<c::TextBlock>() || type==L"Microsoft.UI.Xaml.Controls.TabViewListView" ||
        type==L"Microsoft.Terminal.Control.TermControl") return;
    auto n=x::Media::VisualTreeHelper::GetChildrenCount(node);
    for(int i=0;i<n && i<10;++i) StripLayout(log,x::Media::VisualTreeHelper::GetChild(node,i),depth+1);
}
// This is a temporary host for the release whose original title source was
// checked. These sample-specific roles never enter the runtime registry.
struct Sample {
    HWND frame{}, drag{}, owner{};
    HANDLE process{};
    AdapterOwnerWatch watch;
    std::ofstream log;
    std::shared_ptr<Title> title;
    c::Grid row{nullptr};
    c::ContentPresenter tabs{nullptr};
    Value content{nullptr};
    c::StackPanel panel{nullptr};
    c::Button red{nullptr}, yellow{nullptr}, green{nullptr};
    unsigned depth{}, commands{};
    bool changing{};

    bool Bind(x::Hosting::DesktopWindowXamlSource const& source) {
        auto root = source.Content().as<c::Grid>();
        Layout(log, root, 0);
        if (root.Children().Size() != 2) return false;
        row = root.Children().GetAt(0).as<c::Grid>();
        if (row.Children().Size() != 4) return false;
        tabs = row.Children().GetAt(0).as<c::ContentPresenter>();
        content = tabs.Content();
        panel = row.Children().GetAt(2).as<c::StackPanel>();
        if (!content || panel.Children().Size() != 3) return false;
        yellow = panel.Children().GetAt(0).as<c::Button>();
        green = panel.Children().GetAt(1).as<c::Button>();
        red = panel.Children().GetAt(2).as<c::Button>();
        if (yellow.Name() != L"MinimizeButton" || green.Name() != L"MaximizeButton" ||
            red.Name() != L"CloseButton") return false;
        for (auto const& b : {red, yellow, green}) {
            auto tip = c::ToolTipService::GetToolTip(b).try_as<c::ToolTip>();
            auto text = tip ? tip.Content().try_as<c::TextBlock>() : nullptr;
            log << "tooltip=" << (text && !text.Text().empty()) << std::endl;
        }
        title = DragCaption::Attach(source, drag, row, red, yellow, green, [this](c::Button const& b) {
            if (b != red && b != yellow && b != green) return;
            UINT op = b == red ? SC_CLOSE : b == yellow ? SC_MINIMIZE : IsZoomed(frame) ? SC_RESTORE : SC_MAXIMIZE;
            log << "windowCommand=" << op << " count=" << ++commands << std::endl;
            PostMessageW(frame, WM_SYSCOMMAND, op, 0);
        });
        log << "bound=" << !!title << std::endl;
        return !!title;
    }
    bool Start() {
        wchar_t dir[32768]{};
        DWORD n = GetEnvironmentVariableW(L"WC_ISLAND_OBSERVATION", dir, ARRAYSIZE(dir));
        if (!n || n >= ARRAYSIZE(dir)) return false;
        log.open(std::wstring(dir) + L"\\layout.log");
        log << "pid=" << GetCurrentProcessId() << " thread=" << GetCurrentThreadId() << std::endl;
        drag = FindWindowExW(frame, nullptr, L"DRAG_BAR_WINDOW_CLASS", nullptr);
        if (drag && FindWindowExW(frame, drag, L"DRAG_BAR_WINDOW_CLASS", nullptr)) return false;
        xaml_abi::Objects objects;
        if (!xaml_abi::Enumerate(objects)) return false;
        for (auto const& object : objects) {
            Value inspectable{nullptr};
            winrt::copy_from_abi(inspectable, object.Get());
            auto source = inspectable.try_as<x::Hosting::DesktopWindowXamlSource>();
            if (!source) continue;
            HWND child{};
            winrt::check_hresult(source.as<IDesktopWindowXamlSourceNative>()->get_WindowHandle(&child));
            if (!child || GetParent(child) != frame || GetWindowThreadProcessId(child, nullptr) != GetCurrentThreadId())
                continue;
            log << "source=" << child << " drag=" << drag << std::endl;
            if (!drag) {
                // A multi-island frame can host several independent strips.
                // Inspect layout roles only, without changing any view.
                StripLayout(log,source.Content());
                continue;
            }
            return Bind(source);
        }
        return false;
    }
    bool Inspect(WPARAM action) {
        if (!title || row.Children().Size() != 5 || action > 2) return false;
        auto group = row.Children().GetAt(4).as<c::StackPanel>();
        if (group.Children().Size() != 3) return false;
        auto left = group.TransformToVisual(row).TransformPoint({}).X;
        bool hidden = true, names = true;
        for (auto const& b : {red, yellow, green})
            hidden &= b.Visibility() == x::Visibility::Collapsed && !b.IsEnabled();
        for (auto const& b : group.Children())
            names &= !x::Automation::AutomationProperties::GetName(b).empty();
        bool same = content == tabs.Content() && tabs.ActualWidth() > 0;
        log << "left=" << left << " width=" << group.ActualWidth() << " oldWidth=" << panel.ActualWidth()
            << " hidden=" << hidden << " tabs=" << same << " named=" << names << " zoom=" << IsZoomed(frame)
            << " action=" << action << std::endl;
        if (left || !group.ActualWidth() || panel.ActualWidth() || !same || !hidden || !names) return false;
        if (action) {
            auto b = group.Children().GetAt(unsigned(action)).as<c::Button>();
            x::Automation::Peers::ButtonAutomationPeer(b).as<x::Automation::Provider::IInvokeProvider>().Invoke();
        }
        return true;
    }
};
Sample test;
LRESULT CALLBACK Observe(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
void Release() noexcept {
    test.changing = true;
    test.watch.Stop();
    RemoveWindowSubclass(test.frame, Observe, Profile);
    if (GetPropW(test.frame, OwnerProperty) == test.owner) {
        for (auto name : {OwnerProperty, AdapterProperty, InlineProperty, AttachTimingProperty, SynchronousStartupProperty})
            RemovePropW(test.frame, name);
    }
    test.title.reset();
    try {
        if (test.row && test.red && test.yellow && test.green)
            test.log << "restored=" << (test.row.Children().Size() == 4 && test.row.ColumnDefinitions().Size() == 3 &&
                test.red.IsEnabled() && test.green.IsEnabled() && test.yellow.IsEnabled() &&
                test.red.Visibility() == x::Visibility::Visible && test.tabs.Content() == test.content) << std::endl;
    } catch (...) {}
    test.row = nullptr;
    test.red = test.yellow = test.green = nullptr;
    test.tabs = nullptr;
    test.content = nullptr;
    test.panel = nullptr;
    test.log.close();
    if (test.process) CloseHandle(test.process);
    test.process = test.frame = test.owner = nullptr;
    test.changing = false;
}
LRESULT CALLBACK Observe(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR) {
    bool busy = test.depth || test.changing;
    if (msg == QueryMessage()) return busy ? TransitionBusy : Acknowledged;
    if (msg == DiagnosticMessage()) return w == WPARAM(Metric::AdapterMode) ? Profile : 0;
    if (msg == DetachMessage()) {
        if (HWND(w) != test.owner || !test.watch.Matches(l)) return 0;
        if (busy) return TransitionBusy;
        Release();
        return Acknowledged;
    }
    if (test.watch.Take(msg, w, l)) {
        if (test.watch.ReleaseRequested() || !IsWindow(test.owner) || WaitForSingleObject(test.process, 0) == WAIT_OBJECT_0) {
            if (busy) test.watch.Defer();
            else Release();
        }
        return 0;
    }
    if (msg == WM_NCDESTROY) {
        Release();
        return DefSubclassProc(h, msg, w, l);
    }
    ++test.depth;
    LRESULT result{};
    if (msg == TestMessage()) {
        try { if (!busy && PrivateDesktop()) result = test.Inspect(w); }
        catch (...) { test.log << "inspect-error=" << std::hex << winrt::to_hresult() << std::endl; }
    } else result = DefSubclassProc(h, msg, w, l);
    --test.depth;
    if (!test.depth && !test.changing && test.frame == h) test.watch.Resume();
    return result;
}
}
extern "C" __declspec(dllexport) DWORD WINAPI MacdowsTitleLayoutProbeV1(const styler::AdapterContextV1* c) {
    return styler::ValidContext(c) && c->adapterId == Profile && !test.frame && PrivateDesktop() &&
        GetWindowThreadProcessId(c->window, nullptr) == GetCurrentThreadId() &&
        !GetPropW(c->window, styler::OwnerProperty) && xaml_abi::Runtime() ? ERROR_SUCCESS : ERROR_NOT_SUPPORTED;
}
extern "C" __declspec(dllexport) DWORD WINAPI MacdowsTitleLayoutAttachV1(const styler::AdapterContextV1* c) {
    if (MacdowsTitleLayoutProbeV1(c) != ERROR_SUCCESS) return ERROR_NOT_SUPPORTED;
    test.changing = true;
    test.frame = c->window;
    test.owner = c->owner;
    DWORD pid{};
    GetWindowThreadProcessId(test.owner, &pid);
    test.process = OpenProcess(SYNCHRONIZE, FALSE, pid);
    try {
        if (test.process && test.watch.Start(test.frame, test.process, test.owner) && test.Start() &&
            SetWindowSubclass(test.frame, Observe, Profile, 0) && SetPropW(test.frame, styler::OwnerProperty, test.owner)) {
            test.changing = false;
            test.watch.Resume();
            return ERROR_SUCCESS;
        }
    } catch (...) { test.log << "error=" << std::hex << winrt::to_hresult() << std::endl; }
    Release();
    return ERROR_NOT_SUPPORTED;
}
