// Read the installed application's title tree and public window regions.
#include <unknwn.h>
#include "../../adapter-api.h"
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>

namespace {
constexpr UINT_PTR TitleTreeAdapter = 286;
constexpr UINT_PTR WindowRegionsAdapter = 287;
constexpr UINT_PTR FocusedTreeAdapter = 290;
constexpr UINT_PTR Runtime27TitleTreeAdapter = 289;

std::wstring ReportName(UINT_PTR adapter, DWORD pid, HWND window) {
    const auto prefix = adapter == Runtime27TitleTreeAdapter ? L"winui3-title-2.7-" :
                        adapter == FocusedTreeAdapter ? L"winui3-focus-" :
                        adapter == WindowRegionsAdapter ? L"winui3-regions-" : L"winui3-title-";
    return prefix + std::to_wstring(pid) + L"-" +
        std::to_wstring(reinterpret_cast<UINT_PTR>(window)) + L".txt";
}
}

#ifdef WINUI3_TITLE_READ_DLL
#include "title-roots.h"
#include <winrt/Microsoft.UI.Content.h>
#include <winrt/Microsoft.UI.Input.h>
#include <winrt/Microsoft.UI.Windowing.h>
#include <winrt/Microsoft.UI.Xaml.Data.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include "tab-source-match.h"
#include "../../winui3-tab-route.h"
#include "../../native-composed-frame.h"
#include "../../native-frame-link.h"
#include "../../native-caption-access.h"
#include <winrt/Microsoft.UI.Xaml.Shapes.h>
#include <winrt/Microsoft.UI.Xaml.Media.Imaging.h>
#include <winrt/Microsoft.UI.Xaml.Controls.Primitives.h>
#include <winrt/Microsoft.UI.Xaml.Markup.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>

namespace {
namespace x = winrt::Microsoft::UI::Xaml;
namespace c = x::Controls;
namespace w = winrt::Microsoft::UI::Windowing;
namespace input = winrt::Microsoft::UI::Input;
// Use only the structural readers. Do not prepare templates, attach, or
// change any XAML property while inspecting an installed window.
UINT ValidateMessage();
w::AppWindowTitleBar RequireTitleBar(w::AppWindow const&);
void RestoreValue(x::DependencyObject const&, x::DependencyProperty const&,
                  winrt::Windows::Foundation::IInspectable const&);
#include "../../winui3-titlebar.h"
#include "../../winui3-navigation.h"
using styler::research::winui::Candidates;
using styler::research::winui::ReadRuntime27Sources;
using styler::research::winui::Roots;
std::filesystem::path TitleReadDirectory() {
    HMODULE module{};
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&TitleReadDirectory), &module);
    wchar_t path[32768]{};
    GetModuleFileNameW(module, path, 32768);
    return std::filesystem::path(path).parent_path();
}

void ReadTitleNode(std::ostream &log, x::DependencyObject const &node, x::UIElement const &root, unsigned &budget,
                   unsigned depth = 0) {
    if (!node || !budget || depth > 24)
        return;
    --budget;
    auto element = node.try_as<x::FrameworkElement>();
    winrt::Windows::Foundation::Point point{};
    if (element) {
        point = element.TransformToVisual(root).TransformPoint({0, 0});
        if (point.Y > 120)
            return;
    }
    log << std::string(depth, ' ') << winrt::to_string(winrt::get_class_name(node));
    if (element)
        log << " name=" << winrt::to_string(element.Name()) << " xy=" << point.X << ',' << point.Y
            << " size=" << element.ActualWidth() << ',' << element.ActualHeight()
            << " visible=" << static_cast<int>(element.Visibility())
            << " enabled=" << (element.try_as<c::Control>() ? element.as<c::Control>().IsEnabled() : true);
    if (element && depth <= 10 && (point.Y == 0 || depth <= 4)) {
        auto m = element.Margin();
        log << " cell=" << c::Grid::GetRow(element) << ',' << c::Grid::GetColumn(element)
            << ',' << c::Grid::GetColumnSpan(element) << " hit=" << element.IsHitTestVisible()
            << " margin=" << m.Left << ',' << m.Top << ',' << m.Right << ',' << m.Bottom
            << " align=" << int(element.HorizontalAlignment()) << " user=" << bool(element.try_as<c::UserControl>());
        log << " rowSpan=" << c::Grid::GetRowSpan(element) << " opacity=" << element.Opacity()
            << " width=" << element.Width() << " maxWidth=" << element.MaxWidth()
            << " clip=" << bool(element.Clip()) << " transform="
            << (element.ReadLocalValue(x::UIElement::RenderTransformProperty()) != x::DependencyProperty::UnsetValue());
        if (auto panel = element.try_as<c::Panel>()) {
            log << " panelItems=" << panel.Children().Size();
            if (c::Grid::GetColumnSpan(element) == 3)
                for (auto child : panel.Children()) log << " item=" << winrt::to_string(winrt::get_class_name(child));
        }
        if (auto slot = element.try_as<c::ContentPresenter>())
            log << " columnBound=" << bool(slot.GetBindingExpression(c::Grid::ColumnProperty()))
                << " contentPresent=" << bool(slot.Content());
        if (auto ctrl = element.try_as<c::Control>()) {
            auto padding = ctrl.Padding();
            log << " padding=" << padding.Left << ',' << padding.Top << ',' << padding.Right;
        }
        if (auto panel = element.try_as<c::Grid>()) {
            log << " children=" << panel.Children().Size() << " rows=";
            for (auto row : panel.RowDefinitions())
                log << int(row.Height().GridUnitType) << ':' << row.Height().Value << ',';
            log << " cols=";
            for (auto column : panel.ColumnDefinitions())
                log << int(column.Width().GridUnitType) << ':' << column.Width().Value << ',';
        }
    }
    if (auto tabs = node.try_as<c::TabView>())
        log << " tabHeaderEmpty=" << !tabs.TabStripHeader() << " tabHeaderLocalUnset="
            << (tabs.ReadLocalValue(c::TabView::TabStripHeaderProperty()) == x::DependencyProperty::UnsetValue())
            << " tabHeaderBound=" << static_cast<bool>(tabs.GetBindingExpression(c::TabView::TabStripHeaderProperty()))
            << " tabHeaderTemplate=" << static_cast<bool>(tabs.TabStripHeaderTemplate())
            << " tabFlow=" << static_cast<int>(tabs.FlowDirection())
            << " tabTheme=" << static_cast<int>(tabs.ActualTheme()) << " tabCount=" << tabs.TabItems().Size();
    log << '\n';
    for (int i = 0, count = x::Media::VisualTreeHelper::GetChildrenCount(node); i < count && budget; ++i)
        ReadTitleNode(log, x::Media::VisualTreeHelper::GetChild(node, i), root, budget, depth + 1);
}
bool IsActiveCaptureDesktop() {
    auto name = [](HDESK desktop) -> std::wstring {
        wchar_t buffer[256]{};
        if (!desktop || !GetUserObjectInformationW(desktop, UOI_NAME, buffer, sizeof(buffer), nullptr))
            return {};
        return buffer;
    };
    const auto input = OpenInputDesktop(0, FALSE, DESKTOP_READOBJECTS);
    if (!input)
        return false;
    const auto current = name(input);
    CloseDesktop(input);
    return current.starts_with(L"WindowChanger-Capture-") && current == name(GetThreadDesktop(GetCurrentThreadId()));
}

struct WindowGeometry {
    RECT outer{}, client{};
    POINT origin{};
    UINT dpi{};

    bool Read(HWND window) {
        WindowGeometry current{};
        if (!GetWindowRect(window, &current.outer) || !GetClientRect(window, &current.client) ||
            !ClientToScreen(window, &current.origin) || !(current.dpi = GetDpiForWindow(window)))
            return false;
        *this = current;
        return true;
    }
    bool Matches(HWND window) const {
        WindowGeometry current;
        return current.Read(window) && EqualRect(&current.outer, &outer) && EqualRect(&current.client, &client) &&
               current.origin.x == origin.x && current.origin.y == origin.y && current.dpi == dpi;
    }
};

void ReadInstalledTitle(HWND target, UINT_PTR adapter) {
    std::ofstream log(TitleReadDirectory() / ReportName(adapter, GetCurrentProcessId(), target));
    log << "readOnly=true hwnd=" << target << " dpi=" << GetDpiForWindow(target) << '\n';
    RECT outer{}, client{};
    POINT origin{};
    GetWindowRect(target, &outer);
    GetClientRect(target, &client);
    ClientToScreen(target, &origin);
    log << "outer=" << outer.left << ',' << outer.top << ',' << outer.right << ',' << outer.bottom
        << " client=" << client.right << ',' << client.bottom << " clientOrigin=" << origin.x << ',' << origin.y
        << '\n';
    try {
        if (adapter == FocusedTreeAdapter) {
            // Public WinUI API only. Never move focus to obtain a root.
            auto focused = x::Input::FocusManager::GetFocusedElement();
            auto element = focused ? focused.try_as<x::UIElement>() : nullptr;
            auto scope = element ? element.XamlRoot() : nullptr;
            auto env = scope ? scope.ContentIslandEnvironment() : nullptr;
            auto root = scope ? scope.Content() : nullptr;
            if (!root || !env || env.AppWindowId().Value != reinterpret_cast<uint64_t>(target)) {
                log << "focusedRootUnavailable=true\n";
                return;
            }
            unsigned budget = 1000;
            log << "focusedRootMatched=true\n";
            ReadTitleNode(log, root, root, budget);
            log << "scanCompleted=true\n";
            return;
        }
        auto sources = adapter == Runtime27TitleTreeAdapter ? ReadRuntime27Sources() : Roots();
        log << "guardedSources=" << sources.size() << '\n';
        for (auto const &source : sources) {
            // A closed source's Content getter need not return or throw safely.
            // Inspect its bridge before touching the original content.
            auto bridge = source.SiteBridge();
            if (!bridge || bridge.IsClosed()) {
                log << "closedSourceSkipped=true\n";
                continue;
            }
            if (auto root = source.Content()) {
                auto xamlRoot = root.XamlRoot();
                if (!xamlRoot) {
                    log << "unloadedSourceSkipped=true\n";
                    continue;
                }
                auto id = xamlRoot.ContentIslandEnvironment().AppWindowId();
                log << "windowId=" << id.Value << " target=" << reinterpret_cast<uint64_t>(target)
                    << " scale=" << root.XamlRoot().RasterizationScale() << '\n';
                if (id.Value != reinterpret_cast<uint64_t>(target))
                    continue;
                auto window = w::AppWindow::GetFromWindowId(id);
                log << "extends=" << window.TitleBar().ExtendsContentIntoTitleBar() << '\n';
                if (auto presenter = window.Presenter().try_as<w::OverlappedPresenter>())
                    log << "hasTitleBar=" << presenter.HasTitleBar() << " hasBorder=" << presenter.HasBorder() << '\n';
                try {
                    c::Frame frame{nullptr};
                    auto page = StandardTitle::Page(root, &frame);
                    log << "titlePage=" << bool(page)
                        << " fixedRow=" << NavigationTitle::Shape(page, true)
                        << " autoRow=" << NavigationTitle::Shape(page, false)
                        << " heightMode=" << int(window.TitleBar().PreferredHeightOption())
                        << " hasMenu=" << bool(GetMenu(target)) << '\n';
                    if (page) {
                        log << "declaredPage loaded=" << page.IsLoaded() << " frame=" << bool(frame)
                            << " rows=" << page.RowDefinitions().Size() << " cols=" << page.ColumnDefinitions().Size()
                            << " children=" << page.Children().Size() << " full=" << StandardTitle::FullGrid(page)
                            << " name=" << winrt::to_string(page.Name()) << " rootContent="
                            << (root.try_as<c::ContentControl>() && root.as<c::ContentControl>().Content() ? winrt::to_string(winrt::get_class_name(root.as<c::ContentControl>().Content())) : "") << '\n';
                        if (page.Children().Size() == 1 && page.RowDefinitions().Size() == 2) {
                            auto item = page.Children().GetAt(0).as<x::FrameworkElement>();
                            log << "declaredChild=" << winrt::to_string(winrt::get_class_name(item))
                                << " cell=" << c::Grid::GetRow(item) << ',' << c::Grid::GetColumn(item)
                                << " span=" << c::Grid::GetRowSpan(item) << ',' << c::Grid::GetColumnSpan(item)
                                << " loadingBody=" << bool(NavigationTitle::LoadingBody(page)) << " rows=";
                            for (auto row : page.RowDefinitions())
                                log << int(row.Height().GridUnitType) << ':' << row.Height().Value << ',';
                            log << '\n';
                        }
                        auto nav = NavigationTitle::Find(page, frame, false, target, false);
                        log << "navigationMatch=" << bool(nav.page) << " commandPresenter="
                            << nav.templated.commandPresenter << '\n';
                    }
                } catch (...) { log << "layoutReadError=" << std::hex << winrt::to_hresult() << std::dec << '\n'; }
                auto child = reinterpret_cast<HWND>(bridge.WindowId().Value);
                RECT rect{};
                GetWindowRect(child, &rect);
                log << "islandHwnd=" << child << " parent=" << GetParent(child)
                    << " root=" << GetAncestor(child, GA_ROOT) << " rect=" << rect.left << ',' << rect.top << ','
                    << rect.right << ',' << rect.bottom << '\n';
                if (auto element = root.try_as<x::FrameworkElement>())
                    log << "actualTheme=" << static_cast<int>(element.ActualTheme()) << '\n';
                if (IsWindowVisible(child) && rect.left >= origin.x && rect.left - origin.x <= 96 &&
                    rect.top >= origin.y && rect.top - origin.y <= 96 && rect.bottom - rect.top <= 120) {
                    const auto control = root.try_as<c::UserControl>();
                    const auto content = control ? control.Content() : nullptr;
                    const auto button = content ? content.try_as<c::Button>() : nullptr;
                    log << "leadingTitleUserControl=" << static_cast<bool>(control)
                        << " directButton=" << static_cast<bool>(button);
                    if (control)
                        log << " rootSize=" << control.ActualWidth() << ',' << control.ActualHeight();
                    if (button)
                        log << " buttonAlignment=" << static_cast<int>(button.HorizontalAlignment()) << ','
                            << static_cast<int>(button.VerticalAlignment());
                    log << '\n';
                }
                std::vector<c::Grid> candidates;
                Candidates(root, candidates);
                log << "namedTitleGridCandidates=" << candidates.size() << '\n';
                unsigned budget = 1000;
                ReadTitleNode(log, root, root, budget);
                log << "remainingBudget=" << budget << '\n';
                auto pointer = input::InputNonClientPointerSource::GetForWindowId(id);
                for (auto region : pointer.GetRegionRects(input::NonClientRegionKind::Caption))
                    log << "caption=" << region.X << ',' << region.Y << ',' << region.Width << ',' << region.Height << '\n';
            }
        }
        auto tabTitle = styler::research::winui::MatchTabTitle(target, sources);
        log << "experimentalTabTitleCandidate=" << static_cast<bool>(tabTitle) << '\n';
        log << "scanCompleted=true\n";
    } catch (...) {
        log << "HRESULT=" << std::hex << winrt::to_hresult() << '\n';
    }
}

// The startup observer uses these offsets from the physical leading edge.
// A child occupying the point can differ from the window selected by hit testing.
constexpr std::array LeadingOffsets{POINT{16, 16}, POINT{36, 16}, POINT{56, 16}, POINT{36, 36}};

struct LeadingHit {
    HWND geometricChild{}, owner{};
    DWORD ownerThread{};
    std::optional<LRESULT> childHit, ownerHit;
    bool operator==(const LeadingHit &) const = default;
};

using LeadingHits = std::array<LeadingHit, LeadingOffsets.size()>;

LeadingHits ReadLeadingHits(HWND target, const WindowGeometry &geometry, UINT dpi) {
    LeadingHits hits{};
    const auto thread = GetCurrentThreadId();
    for (size_t i = 0; i < hits.size(); ++i) {
        const POINT point{geometry.outer.left + MulDiv(LeadingOffsets[i].x, dpi, 96),
                          geometry.outer.top + MulDiv(LeadingOffsets[i].y, dpi, 96)};
        const POINT client{point.x - geometry.origin.x, point.y - geometry.origin.y};
        const auto read = [&](HWND window) -> std::optional<LRESULT> {
            if (!window || GetWindowThreadProcessId(window, nullptr) != thread ||
                (window != target && GetAncestor(window, GA_ROOT) != target) ||
                point.x < SHRT_MIN || point.x > SHRT_MAX || point.y < SHRT_MIN || point.y > SHRT_MAX)
                return std::nullopt;
            return SendMessageW(window, WM_NCHITTEST, 0, MAKELPARAM(point.x, point.y));
        };

        auto &hit = hits[i];
        if (PtInRect(&geometry.client, client)) {
            const auto child = ChildWindowFromPointEx(target, client, CWP_SKIPINVISIBLE | CWP_SKIPTRANSPARENT);
            if (child != target)
                hit.geometricChild = child;
        }
        hit.owner = WindowFromPoint(point);
        hit.ownerThread = GetWindowThreadProcessId(hit.owner, nullptr);
        hit.ownerHit = read(hit.owner);
        hit.childHit = hit.geometricChild == hit.owner ? hit.ownerHit : read(hit.geometricChild);
    }
    return hits;
}

void ReadWindowRegions(HWND target) {
    std::ofstream log(TitleReadDirectory() / ReportName(WindowRegionsAdapter, GetCurrentProcessId(), target));
    WindowGeometry geometry;
    if (!geometry.Read(target))
        return;
    const auto &[outer, client, origin, dpi] = geometry;
    log << "readOnly=true hwnd=" << target << " dpi=" << dpi << '\n';
    log << "window=" << outer.left << ',' << outer.top << ',' << outer.right << ',' << outer.bottom
        << " client=" << client.right << ',' << client.bottom << " clientOrigin=" << origin.x << ',' << origin.y
        << '\n';
    try {
        const bool sampleHits = dpi && IsActiveCaptureDesktop();
        const auto hits = sampleHits ? ReadLeadingHits(target, geometry, dpi) : LeadingHits{};
        // The desktop WindowId is HWND-backed. Verify the public AppWindow's
        // identity and physical geometry before associating its regions.
        const winrt::Microsoft::UI::WindowId id{reinterpret_cast<UINT_PTR>(target)};
        const auto window = w::AppWindow::GetFromWindowId(id);
        if (!window || window.Id().Value != id.Value) {
            log << "appWindowIdentityMatched=false\n";
            return;
        }
        const auto position = window.Position();
        const auto size = window.Size();
        log << "appWindow=" << position.X << ',' << position.Y << ',' << size.Width << ',' << size.Height << '\n';
        if (position.X != outer.left || position.Y != outer.top || size.Width != outer.right - outer.left ||
            size.Height != outer.bottom - outer.top) {
            log << "appWindowGeometryMatched=false\n";
            return;
        }
        const auto bar = window.TitleBar();
        log << "extends=" << bar.ExtendsContentIntoTitleBar() << " height=" << bar.Height()
            << " leftInset=" << bar.LeftInset() << " rightInset=" << bar.RightInset() << '\n';
        const auto pointer = input::InputNonClientPointerSource::GetForWindowId(id);
        if (!pointer) {
            log << "pointerSourceAvailable=false\n";
            return;
        }
        using Kind = input::NonClientRegionKind;
        constexpr std::pair<Kind, const char *> kinds[]{
            {Kind::Caption, "caption"}, {Kind::Passthrough, "passthrough"}, {Kind::Icon, "icon"},
            {Kind::Close, "close"}, {Kind::Minimize, "minimize"}, {Kind::Maximize, "maximize"}};
        for (const auto &[kind, name] : kinds) {
            const auto rects = pointer.GetRegionRects(kind);
            log << name << "Count=" << rects.size() << '\n';
            for (const auto &rect : rects)
                log << name << '=' << rect.X << ',' << rect.Y << ',' << rect.Width << ',' << rect.Height << '\n';
        }
        if (sampleHits) {
            const auto thread = GetCurrentThreadId();
            const bool stable = geometry.Matches(target) && GetDpiForWindow(target) == dpi &&
                                GetWindowThreadProcessId(target, nullptr) == thread &&
                                hits == ReadLeadingHits(target, geometry, dpi) && geometry.Matches(target);
            const auto hitText = [](const std::optional<LRESULT> &value) {
                return value ? std::to_string(*value) : "unavailable";
            };
            log << "leadingHitsStable=" << stable << " guiThread=" << thread << '\n';
            for (size_t i = 0; i < hits.size(); ++i) {
                const auto &hit = hits[i];
                log << "leadingHitDip=" << LeadingOffsets[i].x << ',' << LeadingOffsets[i].y
                    << " geometricChild=" << hit.geometricChild << " childHit=" << hitText(hit.childHit)
                    << " owner=" << hit.owner << " ownerThread=" << hit.ownerThread
                    << " ownerHit=" << hitText(hit.ownerHit) << '\n';
            }
        }

        log << "scanCompleted=true\n";
    } catch (...) {
        log << "HRESULT=" << std::hex << winrt::to_hresult() << '\n';
    }
}
}

extern "C" __declspec(dllexport) DWORD WINAPI MacdowsTitleLayoutProbeV1(const styler::AdapterContextV1 *context) {
    if (!styler::ValidContext(context) || GetWindowThreadProcessId(context->window, nullptr) != GetCurrentThreadId())
        return ERROR_INVALID_PARAMETER;
    if (context->adapterId == WindowRegionsAdapter)
        ReadWindowRegions(context->window);
    else if (context->adapterId == TitleTreeAdapter || context->adapterId == Runtime27TitleTreeAdapter ||
             context->adapterId == FocusedTreeAdapter)
        ReadInstalledTitle(context->window, context->adapterId);
    return ERROR_NOT_SUPPORTED;
}

extern "C" __declspec(dllexport) DWORD WINAPI MacdowsTitleLayoutAttachV1(const styler::AdapterContextV1 *) {
    return ERROR_NOT_SUPPORTED;
}
#else
#include "../../session.h"
#include <iostream>

int wmain(int argc, wchar_t **argv) {
    UINT_PTR adapter = TitleTreeAdapter;
    if (argc == 3 && std::wstring_view(argv[1]) == L"--regions")
        adapter = WindowRegionsAdapter;
    else if (argc == 3 && std::wstring_view(argv[1]) == L"--focus")
        adapter = FocusedTreeAdapter;
    else if (argc == 3 && std::wstring_view(argv[1]) == L"--runtime-2.7")
        adapter = Runtime27TitleTreeAdapter;
    else if (argc != 2)
        return ERROR_INVALID_PARAMETER;
    wchar_t *end{};
    auto value = wcstoull(argv[argc - 1], &end, 0);
    if (!value || !end || *end)
        return ERROR_INVALID_PARAMETER;
    auto target = reinterpret_cast<HWND>(value);
    if (!IsWindow(target))
        return ERROR_INVALID_WINDOW_HANDLE;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (GetPropW(target, styler::OwnerProperty) || GetPropW(target, styler::InlineProperty))
        return ERROR_ALREADY_EXISTS;
    DWORD pid{};
    GetWindowThreadProcessId(target, &pid);
    const auto report = std::filesystem::path(styler::ExecutableDirectory()) / ReportName(adapter, pid, target);
    auto previous = std::filesystem::exists(report) ? std::filesystem::last_write_time(report)
                                                    : std::filesystem::file_time_type::min();
    RECT outer{}, client{}, outerAfter{}, clientAfter{};
    GetWindowRect(target, &outer);
    GetClientRect(target, &client);
    const auto style = GetWindowLongPtrW(target, GWL_STYLE);
    WNDCLASSW cls{};
    cls.hInstance = GetModuleHandleW(nullptr);
    cls.lpfnWndProc = DefWindowProcW;
    cls.lpszClassName = styler::ControllerClass;
    RegisterClassW(&cls);
    auto owner = CreateWindowW(cls.lpszClassName, L"WinUI title research", 0, 0, 0, 0, 0, nullptr, nullptr,
                               cls.hInstance, nullptr);
    if (!owner)
        return GetLastError();
    bool attached{};
    {
        styler::Session session(owner);
        attached = session.Apply(target, static_cast<styler::Adapter>(adapter)).ok || session.Owns(target);
    }
    DestroyWindow(owner);
    GetWindowRect(target, &outerAfter);
    GetClientRect(target, &clientAfter);
    if (attached || GetPropW(target, styler::OwnerProperty) || GetPropW(target, styler::InlineProperty) ||
        !EqualRect(&outer, &outerAfter) || !EqualRect(&client, &clientAfter) ||
        GetWindowLongPtrW(target, GWL_STYLE) != style)
        return ERROR_INVALID_STATE;
    if (!std::filesystem::exists(report) || std::filesystem::last_write_time(report) <= previous)
        return ERROR_INVALID_DATA;
    std::ifstream log(report);
    const std::string data{std::istreambuf_iterator<char>(log), {}};
    std::cout << data;
    return data.find("scanCompleted=true") != std::string::npos ? 0 : ERROR_INVALID_DATA;
}
#endif
