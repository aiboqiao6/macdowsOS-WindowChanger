// Windows.UI.Xaml desktop islands with a dedicated input window or a native caption.
// No app class, package identity, glyph, caption text or pixel heuristics.
#include "island-drag-caption.h"
#include "island-desktop-caption.h"
#include "native-display-events.h"
#include <winrt/Windows.UI.Input.h>
#include <winrt/Windows.UI.Xaml.Documents.h>
#include "island-roots.h"
#include "adapter-registry.h"
#include "adapter-owner-watch.h"
#include <optional>

namespace {
using namespace styler;
using namespace styler::island;
constexpr UINT_PTR profile = 296;
constexpr wchar_t bridgeClass[] = L"Windows.UI.Composition.DesktopWindowContentBridge";
constexpr DWORD commands = WS_SYSMENU | WS_MAXIMIZEBOX | WS_MINIMIZEBOX;

struct CaptionButtons {
    c::Button close{nullptr}, minimize{nullptr}, maximize{nullptr};

    bool Read(c::StackPanel const &panel) {
        if (panel.Children().Size() != 3)
            return false;
        // Exact control roles in a dedicated trailing group. A similarly
        // named command inside the tab presenter can never enter this set.
        for (auto const &element : panel.Children()) {
            auto button = element.try_as<c::Button>();
            if (!button || button.Command())
                return false;
            auto role = button.Name();
            if (role == L"CloseButton" && !close)
                close = button;
            else if (role == L"MinimizeButton" && !minimize)
                minimize = button;
            else if (role == L"MaximizeButton" && !maximize)
                maximize = button;
            else
                return false;
        }
        return close && minimize && maximize;
    }
};

struct Presenter {
    HWND bridge{}, drag{};
    bool awaitingDrag{}, awaitingFrame{}, commandBand{};
    x::FrameworkElement tip{nullptr};
    // A layered input sibling shares the entire client with a single island.
    // Keep normal title rows, app popups and tool windows out of this path.
    static bool BandFrame(HWND frame, DWORD style) noexcept {
        constexpr DWORD mask = WS_OVERLAPPEDWINDOW | WS_POPUP | WS_CHILD;
        constexpr DWORD exMask = WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_CONTEXTHELP | WS_EX_NOACTIVATE;
        return (style & mask) == (WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME) &&
               (GetWindowLongW(frame, GWL_EXSTYLE) & exMask) == WS_EX_LAYERED && !GetMenu(frame) &&
               !GetWindow(frame, GW_OWNER);
    }
    bool ReadCommandBand(HWND frame) {
        RECT area{}, glass{}, content{}, outer{};
        if (!drag || !GetWindowRect(bridge, &content) || !GetWindowRect(drag, &glass) ||
            !EqualRect(&glass, &content) || IsRectEmpty(&content) || !GetClientRect(frame, &area) ||
            !GetWindowRect(frame, &outer))
            return false;
        MapWindowPoints(frame, nullptr, reinterpret_cast<POINT *>(&area), 2);
        auto gap = content.left - area.left;
        if (!EqualRect(&area, &outer) || gap < 0 ||
            content.top - area.top != gap || area.right - content.right != gap || area.bottom - content.bottom != gap)
            return false;
        filterHost = source.Content().try_as<c::UserControl>();
        if (!filterHost || !filterHost.Content() || !(row = filterHost.Content().try_as<c::Grid>()) ||
            row.RowDefinitions().Size() || row.ColumnDefinitions().Size() != 3 || row.ActualWidth() <= 0 || row.ActualHeight() <= 0)
            return false;
        auto cells = row.Children();
        if ((cells.Size() != 3 && cells.Size() != 4) || !cells.GetAt(0).try_as<c::Frame>())
            return false;
        auto settings = cells.GetAt(1).try_as<c::Button>();
        buttons.close = cells.GetAt(2).try_as<c::Button>();
        if (!settings || !settings.Flyout() || !buttons.close || buttons.close.Name() != L"CloseButton" ||
            buttons.close.Flyout() || buttons.close.Command() || !buttons.close.IsEnabled() ||
            buttons.close.Visibility() != x::Visibility::Visible || buttons.close.ActualWidth() <= 0 ||
            settings.ActualWidth() + buttons.close.ActualWidth() > row.ActualWidth())
            return false;
        if (cells.Size() == 4) {
            tip = cells.GetAt(3).try_as<x::FrameworkElement>();
            if (!tip || winrt::get_class_name(tip) != L"Microsoft.UI.Xaml.Controls.TeachingTip")
                return false;
        }
        commandBand = true;
        return true;
    }
    HWND panes[3]{};
    unsigned filterBridges{};
    c::UserControl filterHost{nullptr};
    static unsigned BridgeCount(HWND frame) noexcept {
        unsigned count{};
        HWND child{};
        while ((child = FindWindowExW(frame, child, bridgeClass, nullptr)))
            if (GetWindowThreadProcessId(child, nullptr) == GetCurrentThreadId())
                ++count;
        return count;
    }
    ATOM paneTypes[3]{};
    bool Filter() const noexcept {
        return paneTypes[0] != 0;
    }
    bool MissingPane() const noexcept {
        return Filter() && (!panes[0] || !panes[1] || !panes[2]);
    }
    static bool InputCandidate(HWND child) noexcept {
        constexpr DWORD mask = WS_EX_LAYERED | WS_EX_NOREDIRECTIONBITMAP;
        return (GetWindowLongW(child, GWL_EXSTYLE) & mask) == mask;
    }
    bool MissingChild() const noexcept {
        return !bridge || awaitingDrag;
    }
    bool Wants(HWND child) const noexcept {
        if (bridge)
            return awaitingDrag && child != bridge && InputCandidate(child);
        if (filterBridges && (GetWindowLongW(child, GWL_EXSTYLE) & WS_EX_LAYERED))
            return true;
        wchar_t name[std::size(bridgeClass) + 1]{};
        return GetClassNameW(child, name, int(std::size(name))) == std::size(bridgeClass) - 1 &&
               !wcscmp(name, bridgeClass);
    }
    x::Hosting::DesktopWindowXamlSource source{nullptr};
    c::Grid row{nullptr};
    c::StackPanel panel{nullptr};
    CaptionButtons buttons;
    std::vector<x::FrameworkElement> path;
    c::TextBlock label{nullptr};

    // Preserve the entire cell, including any host-owned template, focus
    // scope and bindings. Only inspect one explicit UserControl content slot.
    template <class Role> static bool NavigationRole(x::FrameworkElement const &cell) {
        if (cell.try_as<Role>())
            return true;
        auto wrapper = cell.try_as<c::UserControl>();
        return wrapper && wrapper.Content().try_as<Role>();
    }
    x::FrameworkElement search{nullptr}, profileCell{nullptr};
    c::Frame modal{nullptr};
    x::FrameworkElement inset{nullptr};
    bool ReadNavigation() {
        // Recognize the root header only. A search bar inside the document,
        // or a second visible first-row control, must not retire the caption.
        auto content = source.Content();
        if (auto wrapper = content.try_as<c::UserControl>())
            content = wrapper.Content();
        auto root = content.try_as<c::Grid>();
        if (!root || root.RowDefinitions().Size() != 2 ||
            root.RowDefinitions().GetAt(0).Height().GridUnitType != x::GridUnitType::Auto ||
            root.RowDefinitions().GetAt(1).Height().GridUnitType != x::GridUnitType::Star)
            return false;
        c::Grid header{nullptr};
        x::FrameworkElement candidate{nullptr};
        c::Frame layer{nullptr};
        for (auto const &child : root.Children()) {
            auto element = child.try_as<x::FrameworkElement>();
            if (!element || c::Grid::GetRow(element) != 0)
                continue;
            if (auto frame = element.try_as<c::Frame>(); frame && c::Grid::GetRowSpan(frame) == 2) {
                if (layer || !header)
                    return false;
                layer = frame;
            } else if (element.Visibility() == x::Visibility::Visible) {
                // Let Title verify the independent navigation branch and
                // reject any other overlapping input before retiring DWM.
                if (candidate && !layer && c::Grid::GetRowSpan(element) == 2 && element.try_as<c::Grid>())
                    continue;
                if (header || c::Grid::GetRowSpan(element) != 1)
                    return false;
                auto control = element.try_as<c::UserControl>();
                if (control && !control.Content())
                    return false;
                header = control ? control.Content().try_as<c::Grid>() : element.try_as<c::Grid>();
                if (!header)
                    return false;
                if (control || header.ColumnDefinitions().Size() == 3)
                    candidate = element;
            }
        }
        if (candidate) {
            if (!Title::IsNavigationInset(source, candidate, layer))
                return false;
            for (auto const &item : header.Children())
                if (auto text = item.try_as<c::TextBlock>())
                    label = text;
            if (!label)
                return false;
            row = header;
            inset = candidate;
            modal = layer;
            return true;
        }
        if (!header || header.ColumnDefinitions().Size() != 4 || header.Children().Size() != 4)
            return false;
        bool spanningDrag{}, navigation{};
        x::FrameworkElement field{nullptr}, account{nullptr};
        for (auto const &part : header.Children()) {
            auto element = part.try_as<x::FrameworkElement>();
            if (!element || c::Grid::GetRow(element) || c::Grid::GetRowSpan(element) != 1)
                return false;
            auto col = c::Grid::GetColumn(element), span = c::Grid::GetColumnSpan(element);
            if (!col && span == 4 && element.try_as<x::Shapes::Rectangle>())
                spanningDrag = true;
            else if (!col && span == 2 && NavigationRole<c::AutoSuggestBox>(element))
                field = element;
            else if (col == 3 && span == 1 && NavigationRole<c::Button>(element))
                account = element;
            else if (!col && span == 1) {
                auto group = element.try_as<c::StackPanel>();
                navigation = group && group.Orientation() == c::Orientation::Horizontal && group.Children().Size() &&
                             group.Children().GetAt(0).try_as<c::Button>();
            } else
                return false;
        }
        if (!spanningDrag || !navigation || !field || !account)
            return false;
        row = header;
        search = field;
        profileCell = account;
        modal = layer;
        return true;
    }

    // Follow the unique first-row branch only. Never walk tab items, document
    // content or toolbar descendants in search of something resembling a title.
    bool ReadTabStrip(x::FrameworkElement node) {
        using Tree = x::Media::VisualTreeHelper;
        while (node && path.size() < 8) {
            path.push_back(node);
            if (winrt::get_class_name(node) == L"Microsoft.UI.Xaml.Controls.TabView")
                break;
            if (node.try_as<c::Primitives::ButtonBase>() || node.try_as<c::ItemsControl>() ||
                node.try_as<c::TextBox>() || node.try_as<c::ScrollViewer>())
                return false;
            auto count = Tree::GetChildrenCount(node);
            if (count > 8 || (!node.try_as<c::Grid>() && count != 1))
                return false;
            x::FrameworkElement first{nullptr};
            for (int i = 0; i < count; ++i) {
                auto child = Tree::GetChild(node, i).try_as<x::FrameworkElement>();
                if (!child || c::Grid::GetRow(child))
                    continue;
                // A tab host can collapse the whole TabView for a single
                // document. Its parent still owns the visible header row.
                if (child.Visibility() != x::Visibility::Visible &&
                    winrt::get_class_name(child) != L"Microsoft.UI.Xaml.Controls.TabView")
                    continue;
                if (first)
                    return false;
                first = child;
            }
            node = first;
        }
        if (!node || winrt::get_class_name(node) != L"Microsoft.UI.Xaml.Controls.TabView" ||
            Tree::GetChildrenCount(node) != 1)
            return false;
        auto root = Tree::GetChild(node, 0).try_as<c::Grid>();
        if (!root || root.RowDefinitions().Size() != 2 || root.Children().Size() != 2 ||
            c::Grid::GetRow(root.Children().GetAt(1).as<x::FrameworkElement>()) != 1)
            return false;
        path.push_back(root);
        row = root.Children().GetAt(0).try_as<c::Grid>();
        if (!row || row.ColumnDefinitions().Size() != 4 || row.Children().Size() != 6)
            return false;
        auto parts = row.Children();
        constexpr int columns[]{0, 2, 0, 1, 2, 3};
        for (uint32_t i = 0; i < 6; ++i) {
            auto e = parts.GetAt(i).as<x::FrameworkElement>();
            if (c::Grid::GetColumn(e) != columns[i] || c::Grid::GetColumnSpan(e) != (i == 1 ? 2 : 1))
                return false;
        }
        return parts.GetAt(0).try_as<c::Border>() && parts.GetAt(1).try_as<c::Border>() &&
               parts.GetAt(2).try_as<c::ContentPresenter>() &&
               winrt::get_class_name(parts.GetAt(3)) == L"Microsoft.UI.Xaml.Controls.Primitives.TabViewListView" &&
               parts.GetAt(4).try_as<c::Border>() && parts.GetAt(5).try_as<c::ContentPresenter>();
    }
    bool SystemFrame(HWND frame) {
        const auto ex = GetWindowLongW(frame, GWL_EXSTYLE);
        if ((ex & (WS_EX_NOREDIRECTIONBITMAP | WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_TRANSPARENT |
                   WS_EX_NOACTIVATE)) != WS_EX_NOREDIRECTIONBITMAP ||
            !HasSingleIslandBridge(frame, bridge) || GetMenu(frame) || (GetClassLongW(frame, GCL_STYLE) & CS_NOCLOSE))
            return false;
        auto input = FindWindowExW(bridge, nullptr, L"Windows.UI.Input.InputSite.WindowClass", nullptr);
        if (!input || GetWindowThreadProcessId(input, nullptr) != GetCurrentThreadId())
            return false;
        const DWORD style = GetWindowLongW(frame, GWL_STYLE);
        if (IsIslandContentStyle(style)) {
            awaitingFrame = true;
            return true;
        }
        if ((style & (WS_OVERLAPPEDWINDOW | WS_POPUP)) != WS_OVERLAPPEDWINDOW && !IsOwnedIslandDialog(frame, style))
            return false;
        RECT bounds{};
        if (!GetWindowRect(frame, &bounds) || IsRectEmpty(&bounds))
            return false;
        WINDOWPOS pos{frame, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER};
        NCCALCSIZE_PARAMS actual{{bounds, bounds, bounds}, &pos};
        auto expected = actual;
        SendMessageW(frame, WM_NCCALCSIZE, TRUE, LPARAM(&actual));
        DefWindowProcW(frame, WM_NCCALCSIZE, TRUE, LPARAM(&expected));
        return !EqualRect(&bounds, expected.rgrc) && EqualRect(actual.rgrc, expected.rgrc);
    }

    static bool FilterProxy(x::DependencyObject const &node) {
        // The search box lives in a deferred control template. Validate
        // the proxy together with the title/alternate button and three
        // input layers, without forcing ApplyTemplate on the host.
        return !!node.try_as<c::Control>();
    }
    bool ReadFilter(HWND frame, bool *awaitingInputs = nullptr) {
        if (!IslandSearchBand(frame, panes, awaitingInputs))
            return false;
        for (unsigned i = 0; i < 3; ++i)
            paneTypes[i] = GetClassWord(panes[i], GCW_ATOM);
        xaml_abi::Objects objects;
        if (!xaml_abi::Enumerate(objects))
            return false;
        for (auto const &object : objects) {
            Value value{nullptr};
            winrt::copy_from_abi(value, object.Get());
            auto island = value.try_as<x::Hosting::DesktopWindowXamlSource>();
            HWND child{};
            if (!island || FAILED(island.as<IDesktopWindowXamlSourceNative>()->get_WindowHandle(&child)) || !child ||
                GetParent(child) != frame || GetWindowThreadProcessId(child, nullptr) != GetCurrentThreadId())
                continue;
            auto wrapper = island.Content().try_as<c::UserControl>();
            auto filterGrid = wrapper ? wrapper.Content().try_as<c::Grid>() : nullptr;
            if (!filterGrid || filterGrid.ColumnDefinitions().Size() != 3 || filterGrid.RowDefinitions().Size() ||
                filterGrid.Children().Size() != 3 || !filterGrid.Children().GetAt(0).try_as<c::TextBlock>() ||
                !filterGrid.Children().GetAt(1).try_as<c::Grid>() || !FilterProxy(filterGrid.Children().GetAt(2)))
                continue;
            if (source)
                return false;
            source = island;
            bridge = child;
            filterHost = wrapper;
            row = filterGrid;
        }
        if (!source)
            return false;
        filterBridges = BridgeCount(frame);
        return filterBridges >= 2;
    }
    bool Read(HWND frame, bool reconnecting = false) {
        bridge = FindWindowExW(frame, nullptr, bridgeClass, nullptr);
        if (!bridge || GetWindowThreadProcessId(bridge, nullptr) != GetCurrentThreadId())
            return false;
        if (FindWindowExW(frame, bridge, bridgeClass, nullptr))
            return ReadFilter(frame);
        for (auto h = GetWindow(frame, GW_CHILD); h; h = GetWindow(h, GW_HWNDNEXT)) {
            if (h == bridge || !InputCandidate(h))
                continue;
            if (drag || GetWindowThreadProcessId(h, nullptr) != GetCurrentThreadId() || GetWindow(h, GW_CHILD) ||
                GetDlgCtrlID(h) || (GetWindowLongW(h, GWL_STYLE) & (WS_TABSTOP | WS_CHILD)) != WS_CHILD)
                return false;
            drag = h;
        }
        const bool native = !drag && SystemFrame(frame);
        if (!drag && !native && !reconnecting)
            return false;
        xaml_abi::Objects objects;
        if (!xaml_abi::Enumerate(objects))
            return false;
        for (auto const &object : objects) {
            Value inspectable{nullptr};
            winrt::copy_from_abi(inspectable, object.Get());
            auto island = inspectable.try_as<x::Hosting::DesktopWindowXamlSource>();
            if (!island)
                continue;
            HWND child{};
            if (FAILED(island.as<IDesktopWindowXamlSourceNative>()->get_WindowHandle(&child)) || child != bridge)
                continue;
            if (source)
                return false;
            source = island;
        }
        if (!source || !source.Content()) {
            source = nullptr;
            awaitingDrag = !drag;
            return false;
        }
        if (drag && BandFrame(frame, GetWindowLongW(frame, GWL_STYLE)))
            return ReadCommandBand(frame);
        if (native) {
            if (!awaitingFrame && ReadNavigation())
                return true;
            if (IsOwnedIslandDialog(frame, GetWindowLongW(frame, GWL_STYLE)))
                return false;
            if (!ReadTabStrip(source.Content().try_as<x::FrameworkElement>()))
                return false;
            // ReadTabStrip ends with the TabView and its two-row template.
            return !awaitingFrame || path[path.size() - 2].Visibility() == x::Visibility::Collapsed;
        }
        auto root = source.Content().try_as<c::Grid>();
        if (!root || root.Children().Size() != 2 || root.RowDefinitions().Size() != 2 ||
            root.RowDefinitions().GetAt(0).Height().GridUnitType != x::GridUnitType::Auto ||
            root.RowDefinitions().GetAt(1).Height().GridUnitType != x::GridUnitType::Star ||
            c::Grid::GetRow(root.Children().GetAt(1).as<x::FrameworkElement>()) != 1)
            return false;
        row = root.Children().GetAt(0).try_as<c::Grid>();
        if (!row || row.Children().Size() != 4 || row.ColumnDefinitions().Size() != 3 ||
            row.VerticalAlignment() != x::VerticalAlignment::Top)
            return false;
        auto tabs = row.Children().GetAt(0).try_as<c::ContentPresenter>();
        auto grip = row.Children().GetAt(1).try_as<c::Border>();
        panel = row.Children().GetAt(2).try_as<c::StackPanel>();
        auto rule = row.Children().GetAt(3).try_as<c::Border>();
        if (!tabs || !tabs.Content() || !grip || grip.Child() || grip.MinWidth() <= 0 || !panel ||
            panel.HorizontalAlignment() != x::HorizontalAlignment::Right || !rule ||
            rule.VerticalAlignment() != x::VerticalAlignment::Bottom || c::Grid::GetColumn(tabs) != 0 ||
            c::Grid::GetColumn(grip) != 1 || c::Grid::GetColumn(panel) != 2 || c::Grid::GetColumnSpan(rule) != 2)
            return false;
        if (!buttons.Read(panel))
            return false;
        // A content-only popup can retain the complete collapsed title.
        // Never claim a visible popup that lacks the normal window commands.
        return reconnecting || (GetWindowLongW(frame, GWL_STYLE) & commands) == commands ||
               (drag && row.Visibility() == x::Visibility::Collapsed);
    }
};

bool Eligible(AdapterContextV1 const *ctx) {
    if (!ValidContext(ctx) || ctx->adapterId != profile)
        return false;
    auto h = ctx->window;
    const auto style = GetWindowLongW(h, GWL_STYLE);
    HWND panes[3]{};
    return GetWindowThreadProcessId(h, nullptr) == GetCurrentThreadId() && GetAncestor(h, GA_ROOT) == h &&
           !GetPropW(h, OwnerProperty) && !GetPropW(h, OwnerLeaseProperty) &&
           ((style & commands) == commands || Presenter::BandFrame(h, style) || IsOwnedIslandDialog(h, style) || IsIslandContentStyle(style) ||
            (GetWindow(h, GW_OWNER) && IslandSearchBand(h, panes)) ||
            (style & (WS_POPUP | WS_CAPTION | commands)) == WS_POPUP) &&
           !(GetWindowLongW(h, GWL_EXSTYLE) & WS_EX_CONTEXTHELP) && xaml_abi::Runtime();
}

class Binding final : public std::enable_shared_from_this<Binding> {
    HWND frame{}, owner{};
    HANDLE process{};
    AdapterOwnerWatch watch;
    Presenter view;
    SystemZoomMenu zoomMenu;
    mutable InitialZoomMenu initialMenu;
    std::shared_ptr<Binding> active;
    std::shared_ptr<Title> title;
    winrt::event_token unloaded{}, panelUnloaded{}, panelSize{};
    x::UIElement::PointerPressed_revoker dragPress;
    x::UIElement::DoubleTapped_revoker dragDouble;
    x::UIElement::RightTapped_revoker dragMenu;
    bool changing{}, queued{}, withdrawn{};
    std::optional<int64_t> showTitle, filterContent;
    c::Border emptySource{nullptr};
    winrt::event_token rootLayout{};
    winrt::Windows::UI::Core::CoreDispatcher dispatcher{nullptr};

    UINT Command(size_t role) const noexcept {
        const auto style = GetWindowLongW(frame, GWL_STYLE);
        if (!(style & WS_SYSMENU) || !IsWindowEnabled(frame))
            return 0;
        if (role == 0 && !(GetClassLongW(frame, GCL_STYLE) & CS_NOCLOSE))
            return SC_CLOSE;
        if (role == 1 && (style & WS_MINIMIZEBOX))
            return SC_MINIMIZE;
        if (role == 2 && (style & WS_MAXIMIZEBOX))
            return IsZoomed(frame) ? SC_RESTORE : SC_MAXIMIZE;
        return 0;
    }
    UINT PendingCommand(c::Button const &button) const noexcept {
        if (!active || changing || queued || !title || !IsWindowVisible(frame) || IsIconic(frame) ||
            GetPropW(frame, OwnerProperty) != owner || !IsWindow(owner))
            return 0;
        UINT command{};
        if (button == view.buttons.close)
            command = Command(0);
        else if (button == view.buttons.minimize)
            command = Command(1);
        else if (button == view.buttons.maximize)
            command = Command(2);
        if (!command || !initialMenu.Enabled(frame, command))
            return 0;
        return command;
    }
    // Queue only a reference to our action. Posting WM_SYSCOMMAND itself
    // would let a delayed close outlive a modal, template change or detach.
    // A presenter can change pages and back before the posted close runs.
    // Keep the observation scoped to that request, even on cancellation.
    struct CloseWatch {
        c::ContentPresenter tabs{nullptr};
        c::Primitives::Selector pages{nullptr};
        int64_t contentToken{};
        winrt::event_token selectionToken{};
        bool watching{}, changed{};
        static c::Primitives::Selector Selector(Value const &content) {
            if (auto direct = content.try_as<c::Primitives::Selector>())
                return direct;
            // TabView owns its selector in the four-column strip. Use the
            // same template contract for a strip hosted inside a presenter.
            Presenter branch;
            if (branch.ReadTabStrip(content.try_as<x::FrameworkElement>()))
                return branch.row.Children().GetAt(3).try_as<c::Primitives::Selector>();
            return nullptr;
        }
        ~CloseWatch() noexcept {
            if (selectionToken.value)
                pages.SelectionChanged(selectionToken);
            if (watching) {
                try {
                    tabs.UnregisterPropertyChangedCallback(c::ContentPresenter::ContentProperty(), contentToken);
                } catch (...) {
                }
            }
        }
    };
    struct Pending {
        WPARAM token{};
        UINT command{};
        c::Button button{nullptr}, light{nullptr};
        std::shared_ptr<CloseWatch> close;
    };
    std::array<Pending, 3> pending{};
    static UINT ActionMessage() noexcept {
        static const auto msg = RegisterWindowMessageW(L"Macdows.WindowStyler.IslandAction.v1");
        return msg;
    }
    void Invoke(c::Button const &button) noexcept {
        const auto command = PendingCommand(button);
        if (!command)
            return;
        auto light = title->ActiveLight(button);
        LUID id{};
        if (!light || !AllocateLocallyUniqueId(&id))
            return;
        const auto token = (WPARAM(DWORD(id.HighPart)) << 32) | id.LowPart;
        auto &request = pending[command == SC_CLOSE ? 0 : command == SC_MINIMIZE ? 1 : 2];
        Pending next{token, command, button, light, {}};
        if (command == SC_CLOSE && !view.commandBand) {
            try {
                auto scope = std::make_shared<CloseWatch>();
                scope->tabs = view.row.Children().GetAt(0).as<c::ContentPresenter>();
                auto content = scope->tabs.Content();
                if (!content)
                    return;
                auto invalidate = [weak = std::weak_ptr<CloseWatch>(scope)](auto const &, auto const &) {
                    if (auto watch = weak.lock())
                        watch->changed = true;
                };
                scope->contentToken =
                    scope->tabs.RegisterPropertyChangedCallback(c::ContentPresenter::ContentProperty(), invalidate);
                scope->watching = true;
                scope->pages = CloseWatch::Selector(content);
                if (scope->pages)
                    scope->selectionToken = scope->pages.SelectionChanged(invalidate);
                next.close = std::move(scope);
            } catch (...) {
                return;
            }
        }
        if (PostMessageW(frame, ActionMessage(), token, 0))
            request = std::move(next);
    }
    void Dispatch(WPARAM token) noexcept {
        for (auto &slot : pending) {
            if (!slot.command || slot.token != token)
                continue;
            auto request = std::exchange(slot, Pending{});
            if (request.close) {
                try {
                    if (request.close->changed || view.row.Children().GetAt(0) != request.close->tabs)
                        return;
                } catch (...) {
                    return;
                }
                request.close.reset();
            }
            if (PendingCommand(request.button) == request.command &&
                title->ActiveLight(request.button) == request.light)
                SendMessageW(frame, WM_SYSCOMMAND, request.command, 0);
            return;
        }
    }
    // An island can disappear without its input HWND or a parent notification.
    // Observe just this bridge, including when it is the first child to return.
    static LRESULT CALLBACK Bridge(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR data) {
        auto self = reinterpret_cast<Binding *>(data)->weak_from_this().lock();
        if (self && (self->view.Filter() || self->view.commandBand)) {
            // With the native icon slot vacated, part of the group can be
            // exposed directly on the bridge, outside all three drag panes.
            if (auto handled = self->NativeGesture(h, msg, w, l))
                return *handled;
        }
        if (msg != WM_NCDESTROY)
            return DefSubclassProc(h, msg, w, l);
        RemoveWindowSubclass(h, Bridge, id);
        if (self && self->view.bridge == h) {
            self->view.bridge = nullptr;
            self->TemplateChanged();
        }
        return DefSubclassProc(h, msg, w, l);
    }
    // Either a layered pane or the top-level frame can own the native
    // drag hit over an island button. Leave the XAML InputSite alone.
    bool NativeInput() const noexcept {
        return view.Filter() || view.commandBand || (view.drag && view.panel);
    }
    HWND pressWindow{};
    UINT32 pressPointer{};
    c::Button pressed{nullptr};
    void CancelPress() noexcept {
        auto old = std::exchange(pressWindow, nullptr);
        pressed = nullptr;
        // WM_POINTER uses implicit capture, released by USER32 at pointer up.
        if (!std::exchange(pressPointer, 0u) && old && GetCapture() == old)
            ReleaseCapture();
    }
    c::Button NativeTarget(HWND client, LPARAM position) const noexcept {
        if (!active || changing || queued || !NativeInput() || !view.bridge || !title || !IsWindowVisible(frame) ||
            IsIconic(frame) || GetPropW(frame, OwnerProperty) != owner || !IsWindow(owner))
            return nullptr;
        // Map only the native input event into the live island peer's
        // coordinate space. The XAML layout owns all button bounds.
        POINT point{short(LOWORD(position)), short(HIWORD(position))};
        if (client && !ClientToScreen(client, &point))
            return nullptr;
        if (!ScreenToClient(view.bridge, &point))
            return nullptr;
        auto current = title;
        return current->NativeLightAt({float(point.x), float(point.y)});
    }
    std::optional<LRESULT> NativeGesture(HWND h, UINT msg, WPARAM w, LPARAM l) noexcept {
        if (msg == WM_NCHITTEST) {
            auto result = DefSubclassProc(h, msg, w, l);
            if ((result == HTCAPTION || result == HTSYSMENU || ((view.Filter() || view.commandBand) && result == HTTRANSPARENT)) &&
                NativeTarget(nullptr, l))
                return HTCLIENT;
            return result;
        }
        // Layered input siblings can consume pointer messages before
        // USER32 promotes them to mouse input. Own only a primary press on
        // a live button. Other pointers and the search field stay native.
        if ((view.Filter() || view.commandBand) && msg == WM_POINTERDOWN && IS_POINTER_PRIMARY_WPARAM(w) &&
            IS_POINTER_FIRSTBUTTON_WPARAM(w) && !IS_POINTER_CANCELED_WPARAM(w)) {
            if (auto button = NativeTarget(nullptr, l)) {
                if (!pressWindow) {
                    pressPointer = GET_POINTERID_WPARAM(w);
                    pressWindow = h;
                    pressed = button;
                }
                return 0;
            }
        }
        if (pressPointer && pressWindow == h && GET_POINTERID_WPARAM(w) == pressPointer &&
            (msg == WM_POINTERUP || msg == WM_POINTERUPDATE || msg == WM_POINTERCAPTURECHANGED)) {
            if (msg == WM_POINTERCAPTURECHANGED || IS_POINTER_CANCELED_WPARAM(w))
                CancelPress();
            else if (msg == WM_POINTERUP) {
                auto button = pressed;
                auto current = title;
                CancelPress();
                if (button && current && NativeTarget(nullptr, l) == button && current == title)
                    current->ActivateNativeLight(button);
            }
            return 0;
        }
        if (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK) {
            if (auto button = NativeTarget(h, l)) {
                CancelPress();
                if (GetCapture() && GetCapture() != h)
                    return 0;
                SetCapture(h);
                if (GetCapture() == h && NativeTarget(h, l) == button) {
                    pressed = button;
                    pressWindow = h;
                } else if (GetCapture() == h)
                    ReleaseCapture();
                return 0;
            }
        } else if (pressWindow == h) {
            if (!pressPointer && msg == WM_LBUTTONUP) {
                auto button = pressed;
                auto current = title;
                const bool matching = GetCapture() == h && button && button == NativeTarget(h, l);
                CancelPress();
                if (matching && current && current == title && button == NativeTarget(h, l))
                    current->ActivateNativeLight(button);
                return 0;
            }
            if (msg == WM_MOUSEMOVE && GetCapture() == h)
                return 0;
            if (msg == WM_CAPTURECHANGED || msg == WM_CANCELMODE || msg == WM_NCDESTROY ||
                (msg == WM_SHOWWINDOW && !w) || (msg == WM_ENABLE && !w))
                CancelPress();
        }
        return {};
    }
    static LRESULT CALLBACK Glass(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR data) {
        auto self = reinterpret_cast<Binding *>(data)->weak_from_this().lock();
        if (self) {
            if (auto handled = self->NativeGesture(h, msg, w, l))
                return *handled;
        }
        if (msg == WM_NCDESTROY) {
            RemoveWindowSubclass(h, Glass, id);
            if (self) {
                if (self->view.commandBand && self->view.drag == h) {
                    self->view.drag = nullptr;
                    self->TemplateChanged();
                    return DefSubclassProc(h, msg, w, l);
                }
                for (auto &pane : self->view.panes)
                    if (pane == h)
                        pane = nullptr;
                self->RepairPanes(h);
            }
        }
        return DefSubclassProc(h, msg, w, l);
    }
    // The input panes have no ownership of the XAML title. Preserve its
    // command bindings, layout and native suppression across independent
    // HWND replacement. Match only the atoms validated for this frame.
    void RepairPanes(HWND retiring = nullptr) noexcept {
        if (!active || changing || queued || !title || !view.MissingPane())
            return;
        HWND next[3]{};
        for (auto child = GetWindow(frame, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
            if (child == retiring || child == view.bridge || child == view.panes[0] || child == view.panes[1] ||
                child == view.panes[2] || !(GetWindowLongW(child, GWL_EXSTYLE) & WS_EX_LAYERED) ||
                (GetWindowLongW(child, GWL_STYLE) & (WS_CHILD | WS_CAPTION | WS_TABSTOP | WS_CLIPCHILDREN)) !=
                    WS_CHILD ||
                GetWindow(child, GW_CHILD) || GetWindowThreadProcessId(child, nullptr) != GetCurrentThreadId())
                continue;
            const auto type = GetClassWord(child, GCW_ATOM);
            unsigned slot = 0;
            while (slot < 3 && (view.panes[slot] || next[slot] || view.paneTypes[slot] != type))
                ++slot;
            if (slot == 3) {
                // Do not guess which of two competing replacements is the input proxy.
                if (type == view.paneTypes[0] || type == view.paneTypes[1] || type == view.paneTypes[2]) {
                    TemplateChanged();
                    return;
                }
                continue;
            }
            next[slot] = child;
        }
        for (unsigned i = 0; i < 3; ++i)
            if (next[i]) {
                if (!SetWindowSubclass(next[i], Glass, profile, DWORD_PTR(this))) {
                    TemplateChanged();
                    return;
                }
                view.panes[i] = next[i];
            }
        if (view.MissingPane())
            AwaitChild();
        else
            EndWait();
    }
    void UnsubscribeRow() noexcept {
        if (emptySource) {
            try {
                emptySource.LayoutUpdated(rootLayout);
            } catch (...) {
            }
            emptySource = nullptr;
            rootLayout = {};
        }
        if (filterContent) {
            try {
                view.filterHost.UnregisterPropertyChangedCallback(c::UserControl::ContentProperty(), *filterContent);
            } catch (...) {
            }
            filterContent.reset();
        }
        if (unloaded.value) {
            try {
                if (view.filterHost)
                    view.filterHost.Unloaded(unloaded);
                else if (view.row)
                    view.row.Unloaded(unloaded);
            } catch (...) {
            }
            unloaded = {};
        }
    }
    void ClearTitle() noexcept {
        dragPress.revoke();
        dragDouble.revoke();
        dragMenu.revoke();
        CancelPress();
        pending = {};
        if (view.commandBand && view.drag)
            RemoveWindowSubclass(view.drag, Glass, profile);
        for (auto pane : view.panes)
            if (pane)
                RemoveWindowSubclass(pane, Glass, profile);
        if (view.bridge)
            RemoveWindowSubclass(view.bridge, Bridge, profile);
        if (showTitle) {
            try {
                view.row.UnregisterPropertyChangedCallback(x::UIElement::VisibilityProperty(), *showTitle);
            } catch (...) {
            }
            showTitle.reset();
        }
        UnsubscribeRow();
        if (view.panel && panelSize.value) {
            try {
                view.panel.SizeChanged(panelSize);
            } catch (...) {
            }
            panelSize = {};
        }
        if (view.panel && panelUnloaded.value) {
            try {
                view.panel.Unloaded(panelUnloaded);
            } catch (...) {
            }
            panelUnloaded = {};
        }
        withdrawn = false;
        if (auto previous = std::move(title))
            previous->Close();
        view = {};
    }
    // The original panel normally measures empty. A replacement control
    // participates in layout again before the next XAML render. Resolve
    // only that panel, keeping the native drag lease and the tab presenter.
    void PanelChanged() noexcept {
        if (!active || changing || !title || !view.panel)
            return;
        try {
            CaptionButtons next;
            const bool recognized = next.Read(view.panel);
            if (recognized && !withdrawn && next.close == view.buttons.close &&
                next.minimize == view.buttons.minimize && next.maximize == view.buttons.maximize)
                return;
            auto current = title;
            changing = true;
            if (!recognized) {
                // A fourth action or a missing role belongs to the host.
                // Recheck the original membership before yielding the row.
                withdrawn = true;
                current->Refresh();
            } else {
                auto row = view.row;
                if (!current->Rebind(row, next.close, next.minimize, next.maximize)) {
                    if (active)
                        Release();
                    return;
                }
                if (!active)
                    return;
                view.buttons = std::move(next);
                withdrawn = false;
            }
            changing = false;
            if (active)
                watch.Resume();
        } catch (...) {
            if (active)
                Release();
        }
    }
    // WS_EX_NOPARENTNOTIFY can suppress the frame's WM_PARENTNOTIFY. Only
    // listen while a required child is absent, on its own UI thread. Resolve
    // the owner via the live subclass so a queued event cannot keep it alive.
    HWINEVENTHOOK childCreated{};
    static void CALLBACK Created(HWINEVENTHOOK hook, DWORD, HWND child, LONG object, LONG item, DWORD thread,
                                 DWORD) noexcept {
        if (!child || object != OBJID_WINDOW || item != CHILDID_SELF || thread != GetCurrentThreadId() ||
            GetWindowThreadProcessId(child, nullptr) != thread)
            return;
        const auto parent = GetAncestor(child, GA_PARENT);
        DWORD_PTR data{};
        if (!parent || !GetWindowSubclass(parent, Control, profile, &data))
            return;
        auto self = reinterpret_cast<Binding *>(data)->weak_from_this().lock();
        if (!self || self->childCreated != hook)
            return;
        if (self->view.MissingPane())
            self->RepairPanes();
        else if (self->view.Wants(child))
            self->TemplateChanged();
    }
    void AwaitChild() noexcept {
        if (childCreated)
            return;
        // The async accessibility notification can arrive after XAML has
        // rendered the replacement bridge. Request the creation event on
        // this UI thread while its child is missing. Created only queues
        // the presenter work, leaving the child's constructor undisturbed.
        const auto thread = GetCurrentThreadId();
        const auto processId = GetCurrentProcessId();
        HMODULE module{};
        if (!view.Filter() && !view.filterBridges &&
            GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                               reinterpret_cast<LPCWSTR>(&Created), &module))
            childCreated = SetWinEventHook(EVENT_OBJECT_CREATE, EVENT_OBJECT_CREATE, module, Created, processId, thread,
                                           WINEVENT_INCONTEXT);
        if (!childCreated)
            childCreated = SetWinEventHook(EVENT_OBJECT_CREATE, EVENT_OBJECT_CREATE, nullptr, Created, processId,
                                           thread, WINEVENT_OUTOFCONTEXT);
    }
    void EndWait() noexcept {
        if (childCreated)
            UnhookWinEvent(std::exchange(childCreated, nullptr));
    }
    bool InputLost() noexcept {
        if (!active || changing || !title || !view.drag)
            return false;
        const auto old = std::exchange(view.drag, nullptr);
        view.awaitingDrag = true;
        // The replacement can be created before or after the old HWND is
        // destroyed. Keep the parent notification as the direct path.
        for (auto h = GetWindow(frame, GW_CHILD); h; h = GetWindow(h, GW_HWNDNEXT)) {
            if (h != old && h != view.bridge && Presenter::InputCandidate(h)) {
                TemplateChanged();
                return true;
            }
        }
        AwaitChild();
        return true;
    }
    void CaptionText() noexcept {
        try {
            wchar_t text[512]{};
            GetWindowTextW(frame, text, int(std::size(text)));
            if (view.label)
                view.label.Text(text);
        } catch (...) {
        }
    }
    bool LabelAvailable(Value const &sender) const noexcept {
        if (!view.label || view.label != sender || !active || changing || queued || !title || !IsWindowEnabled(frame) ||
            !IsWindowVisible(frame) || IsIconic(frame))
            return false;
        if (!view.inset)
            return true;
        // The app owns this label. Do not consume selectable text, links,
        // context actions or input during a temporary native-frame handback.
        try {
            SIZE extent{};
            if ((view.modal && view.modal.Visibility() == x::Visibility::Visible && view.modal.Content()) ||
                view.label.IsTextSelectionEnabled() || view.label.ContextFlyout() || !title->MeasureActiveGroup(extent))
                return false;
            for (auto const &part : view.label.Inlines())
                if (!part.try_as<x::Documents::Run>())
                    return false;
            return true;
        } catch (...) {
            return false;
        }
    }
    void ConnectLabel() {
        auto weak = weak_from_this();
        auto label = view.label;
        dragMenu = label.RightTapped(winrt::auto_revoke, [weak](auto const &sender, auto const &e) {
            auto self = weak.lock();
            if (self && !e.Handled() && self->LabelAvailable(sender) &&
                PostMessageW(self->frame, WM_NCRBUTTONUP, HTCAPTION, GetMessagePos()))
                e.Handled(true);
        });
        dragDouble = label.DoubleTapped(winrt::auto_revoke, [weak](auto const &sender, auto const &e) {
            auto self = weak.lock();
            if (self && !e.Handled() && self->LabelAvailable(sender) && self->Command(2) &&
                PostMessageW(self->frame, WM_NCLBUTTONDBLCLK, HTCAPTION, GetMessagePos()))
                e.Handled(true);
        });
        dragPress = label.PointerPressed(winrt::auto_revoke, [weak](auto const &sender, auto const &e) {
            auto self = weak.lock();
            if (!self || e.Handled() || !self->LabelAvailable(sender) ||
                !e.GetCurrentPoint(self->view.label).Properties().IsLeftButtonPressed())
                return;
            // USER32 gets the actual event position, XAML owns all sizing.
            ReleaseCapture();
            if (self->LabelAvailable(sender))
                PostMessageW(self->frame, WM_NCLBUTTONDOWN, HTCAPTION, GetMessagePos());
        });
    }
    bool ConnectTabs() {
        auto weak = weak_from_this();
        view.label = c::TextBlock();
        CaptionText();
        auto label = view.label;
        label.MaxWidth(12 * label.FontSize());
        label.TextTrimming(x::TextTrimming::CharacterEllipsis);
        label.VerticalAlignment(x::VerticalAlignment::Center);
        label.Margin({6, 0, 8, 0});
        ConnectLabel();
        title =
            Title::AttachTabStrip(view.row, view.path, label,
                                  DesktopCaption::Commands(view.source, L"Close", L"Minimize", L"Maximize or restore"));
        if (!title)
            return false;
        unloaded = view.row.Unloaded([weak](auto const &sender, auto const &) {
            if (auto self = weak.lock(); self && sender == self->view.row)
                self->TemplateChanged();
        });
        return true;
    }
    void SubscribeFilter() {
        auto weak = weak_from_this();
        filterContent = view.filterHost.RegisterPropertyChangedCallback(
            c::UserControl::ContentProperty(), [weak](auto const &sender, auto const &) {
                if (auto self = weak.lock(); self && sender == self->view.filterHost)
                    self->TemplateChanged();
            });
        unloaded = view.filterHost.Unloaded([weak](auto const &sender, auto const &) {
            if (auto self = weak.lock(); self && sender == self->view.filterHost)
                self->TemplateChanged();
        });
    }
    // DesktopWindowXamlSource has no ContentChanged event. Its internal
    // Border is destroyed with the old root. Keep neither the old controls
    // nor a rendering loop: a detached element receives the next layout pass
    // only while the source is empty. Stop immediately on remount or detach.
    bool WaitForFilterRoot() {
        if (!view.filterBridges || !view.bridge || !view.source)
            return false;
        auto element = view.source.Content();
        auto wrapper = element.try_as<c::UserControl>();
        if (element && (!wrapper || wrapper.Content()))
            return false;
        EndWait();
        pending = {};
        if (auto old = std::move(title))
            old->Close();
        view.row = nullptr;
        if (wrapper && wrapper == view.filterHost)
            return true;
        UnsubscribeRow();
        view.filterHost = wrapper;
        if (wrapper) {
            SubscribeFilter();
        } else {
            emptySource = c::Border();
            rootLayout = emptySource.LayoutUpdated([weak = weak_from_this()](auto const &, auto const &) {
                auto self = weak.lock();
                if (!self || !self->active || self->changing || self->queued || !self->emptySource ||
                    !self->view.bridge)
                    return;
                try {
                    if (self->view.source.Content())
                        self->Reconnect();
                } catch (...) {
                    self->Release();
                }
            });
        }
        return true;
    }
    bool frameZoomed{}, frameIconic{};
    void AlignFrame() noexcept {
        auto current = title;
        const auto bridge = view.bridge;
        if (!current || !bridge || !frame || queued || GetParent(bridge) != frame)
            return;
        frameIconic = !!IsIconic(frame);
        if (frameIconic)
            return;
        frameZoomed = !!IsZoomed(frame);
        if (frameZoomed) {
            current->SetFrameInset(0);
            return;
        }
        RECT visible{}, island{};
        const UINT dpi = GetDpiForWindow(bridge);
        if (!dpi || !GetWindowRect(bridge, &island) ||
            FAILED(DwmGetWindowAttribute(frame, DWMWA_EXTENDED_FRAME_BOUNDS, &visible, sizeof(visible))) ||
            IsRectEmpty(&visible))
            return;
        // Do not consume a navigation rail or a document island's offset.
        const LONG gap = island.left - visible.left;
        current->SetFrameInset(gap > 0 && gap <= MulDiv(8, dpi, 96) ? gap * 96. / dpi : 0.);
    }
    bool Connect(unsigned missingFilter = 0) {
        auto weak = weak_from_this();
        // A document island can outlive its separate title. Never switch to
        // the document's single-island route during that interval. Once the
        // complete set returns, an incompatible template must yield normally.
        bool awaitingInputs{};
        const bool ready = missingFilter ? view.ReadFilter(frame, &awaitingInputs) : view.Read(frame, !!active);
        if (missingFilter && !ready) {
            const bool waiting = awaitingInputs || (!view.source && Presenter::BridgeCount(frame) < missingFilter);
            view = {};
            if (!waiting)
                return false;
            view.filterBridges = missingFilter;
            return true;
        }
        if (view.bridge && (ready || view.awaitingDrag) &&
            !SetWindowSubclass(view.bridge, Bridge, profile, DWORD_PTR(this))) {
            view.awaitingDrag = false;
            return false;
        }
        if (!ready)
            return false;
        if (view.drag)
            EndWait();
        dispatcher = view.row.Dispatcher();
        if (view.commandBand) {
            if (!SetWindowSubclass(view.drag, Glass, profile, DWORD_PTR(this)))
                return false;
            auto actions = DesktopCaption::Commands(view.source, L"Close", L"Minimize", L"Maximize");
            if (!actions.reserve || !actions.connected || !actions.originalsSuppressed || !actions.close.state)
                return false;
            CaptionEvents events{
                [weak](c::Button const &button) {
                    if (auto self = weak.lock())
                        self->Invoke(button);
                },
                std::move(actions.reserve),
                [query = actions.close.state](size_t role) {
                    return role == 0 && query() == NavigationCaption::State::Enabled;
                }};
            title = Title::AttachFrameBand(view.source, view.buttons.close, std::move(events), view.tip,
                                           std::move(actions.originalsSuppressed));
            if (!title)
                return false;
            actions.connected(title);
            SubscribeFilter();
            return true;
        }
        if (view.Filter()) {
            EndWait();
            for (auto pane : view.panes)
                if (!SetWindowSubclass(pane, Glass, profile, DWORD_PTR(this)))
                    return false;
            title = Title::AttachFilter(
                view.row, DesktopCaption::Commands(view.source, L"Close", L"Minimize", L"Maximize or restore", true));
            if (!title)
                return false;
            SubscribeFilter();
            return true;
        }
        if (view.search || view.inset) {
            EndWait();
            auto routing = DesktopCaption::Commands(view.source, L"Close", L"Minimize", L"Maximize or restore");
            title = view.inset ? Title::AttachInsetTitle(view.inset, std::move(routing), view.modal)
                               : Title::AttachNavigation(view.row, view.search, view.profileCell, std::move(routing),
                                                         view.modal);
            if (!title)
                return false;
            if (view.inset)
                ConnectLabel();
            unloaded = view.row.Unloaded([weak](auto const &sender, auto const &) {
                if (auto self = weak.lock(); self && sender == self->view.row)
                    self->TemplateChanged();
            });
            return true;
        }
        if (!view.path.empty()) {
            EndWait();
            // Do not change layout, input or window styles while the host
            // has no caption. Re-read both the island and the system frame
            // on the first complete style, including the native NCCALCSIZE check.
            return view.awaitingFrame || ConnectTabs();
        }
        if (view.row.Visibility() == x::Visibility::Collapsed) {
            // No native input handoff while the host has no title. Resolve
            // the entire template again after the host finishes showing it.
            showTitle = view.row.RegisterPropertyChangedCallback(
                x::UIElement::VisibilityProperty(), [weak](auto const &sender, auto const &) {
                    if (auto self = weak.lock(); self && sender == self->view.row)
                        self->TemplateChanged();
                });
            unloaded = view.row.Unloaded([weak](auto const &sender, auto const &) {
                if (auto self = weak.lock(); self && sender == self->view.row)
                    self->TemplateChanged();
            });
            return true;
        }
        auto const &keys = view.buttons;
        title = DragCaption::Attach(
            view.source, view.drag, view.row, keys.close, keys.minimize, keys.maximize,
            [weak](c::Button const &button) {
                if (auto self = weak.lock())
                    self->Invoke(button);
            },
            [weak] {
                if (auto self = weak.lock())
                    return self->InputLost();
                return false;
            },
            [weak](size_t role) {
                auto self = weak.lock();
                return self && self->Command(role) != 0;
            });
        if (!title)
            return false;
        view.awaitingDrag = !view.drag;
        auto unloadedHandler = [weak](auto const &sender, auto const &) {
            if (auto self = weak.lock(); self && (sender == self->view.row || sender == self->view.panel))
                self->TemplateChanged();
        };
        unloaded = view.row.Unloaded(unloadedHandler);
        panelUnloaded = view.panel.Unloaded(unloadedHandler);
        panelSize = view.panel.SizeChanged([weak](auto const &sender, auto const &) {
            if (auto self = weak.lock(); self && sender == self->view.panel)
                self->PanelChanged();
        });
        return true;
    }
    void Reconnect() noexcept {
        changing = true;
        try {
            if (!WaitForFilterRoot()) {
                const unsigned missingFilter = view.filterBridges;
                ClearTitle();
                if (!active)
                    return;
                const bool ready = Connect(missingFilter);
                if (ready && active)
                    AlignFrame();
                // Only a missing child is transient. A complete but
                // different layout must keep its original controls.
                if (!active || (!ready && (missingFilter || !view.MissingChild()))) {
                    Release();
                    return;
                }
                if (view.MissingChild())
                    AwaitChild();
            }
            changing = false;
            watch.Resume();
        } catch (...) {
            Release();
        }
    }
    // Defer only a structural replacement, once, until the host has
    // finished editing the tree. Ordinary resizes use the XAML properties.
    void TemplateChanged() noexcept {
        if (!active || changing || queued || !dispatcher)
            return;
        queued = true;
        try {
            dispatcher.RunAsync(winrt::Windows::UI::Core::CoreDispatcherPriority::High, [weak = weak_from_this()] {
                auto self = weak.lock();
                if (!self || !self->active)
                    return;
                self->queued = false;
                self->Reconnect();
            });
        } catch (...) {
            queued = false;
        }
    }
    void Release() noexcept {
        changing = true;
        active.reset();
        EndWait();
        RemoveWindowSubclass(frame, Control, profile);
        watch.Stop();
        if (GetPropW(frame, OwnerProperty) == owner) {
            for (auto key : {OwnerProperty, AdapterProperty, AttachTimingProperty, SynchronousStartupProperty})
                RemovePropW(frame, key);
        }
        ClearTitle();
        dispatcher = nullptr;
        if (process)
            CloseHandle(std::exchange(process, nullptr));
    }
    static LRESULT CALLBACK Control(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR data) {
        auto self = reinterpret_cast<Binding *>(data)->shared_from_this();
        if (self->NativeInput()) {
            if (auto handled = self->NativeGesture(h, msg, w, l))
                return *handled;
            if (msg == WM_ENABLE || (msg == WM_STYLECHANGING && int(w) == GWL_STYLE && l &&
                                     ((reinterpret_cast<STYLESTRUCT *>(l)->styleNew ^
                                       reinterpret_cast<STYLESTRUCT *>(l)->styleOld) &
                                      (commands | WS_DISABLED | WS_VISIBLE | WS_CAPTION))))
                self->CancelPress();
        }
        if (msg == QueryMessage())
            return self->changing ? TransitionBusy : Acknowledged;
        if (msg >= 0xc000 && msg == ActionMessage()) {
            self->Dispatch(w);
            return 0;
        }
        if (msg == DiagnosticMessage()) {
            const auto metric = Metric(w);
            if (metric == Metric::AdapterMode)
                return profile;
            const bool original =
                metric == Metric::InlineOriginalButtonsVisible || metric == Metric::InlineOriginalButtonsEnabled;
            const bool center = metric == Metric::ButtonCenterX || metric == Metric::ButtonCenterY;
            if (!original && !center && metric != Metric::InlineKind && metric != Metric::InlineWidth &&
                metric != Metric::InlineHeight)
                return 0;
            auto current = self->title;
            SIZE extent{};
            if (self->changing || self->queued || !current || !current->MeasureActiveGroup(extent))
                return original ? 1 : 0;
            if (center) {
                POINT point{};
                auto bridge = self->view.bridge;
                if (l < 0 || l > 2 || IsIconic(h) || !IsWindowVisible(h) || !bridge || !IsWindowVisible(bridge) ||
                    !current->MeasureLightCenter(size_t(l), point) || !ClientToScreen(bridge, &point))
                    return 0;
                return metric == Metric::ButtonCenterX ? point.x : point.y;
            }
            if (metric == Metric::InlineKind)
                return profile;
            if (metric == Metric::InlineWidth)
                return extent.cx;
            if (metric == Metric::InlineHeight)
                return extent.cy;
            return 0;
        }
        if (msg == DetachMessage()) {
            if (reinterpret_cast<HWND>(w) != self->owner || !self->watch.Matches(l))
                return 0;
            if (self->changing)
                return TransitionBusy;
            self->Release();
            return Acknowledged;
        }
        if (self->watch.Take(msg, w, l)) {
            if (self->watch.ReleaseRequested() || !IsWindow(self->owner) ||
                WaitForSingleObject(self->process, 0) == WAIT_OBJECT_0) {
                if (self->changing)
                    self->watch.Defer();
                else
                    self->Release();
            }
            return 0;
        }
        if (msg == WM_ENTERMENULOOP || msg == WM_INITMENU || msg == WM_INITMENUPOPUP || msg == WM_EXITMENULOOP)
            self->zoomMenu.Observe(h, msg, w);
        // SetWindowPos can move or resize the frame outside a sizing loop.
        // Preserve clicks for z-order and frame-only notifications.
        constexpr UINT stationary = SWP_NOMOVE | SWP_NOSIZE;
        const auto position = msg == WM_WINDOWPOSCHANGED ? reinterpret_cast<const WINDOWPOS *>(l) : nullptr;
        // A temporary switch can leave the same XAML buttons in place.
        // Revoke only this frame's outstanding requests, not the controls.
        if ((msg == WM_ACTIVATE && LOWORD(w) == WA_INACTIVE) ||
            ((msg == WM_SHOWWINDOW || msg == WM_ACTIVATEAPP) && !w) || msg == WM_ENTERMENULOOP ||
            msg == WM_ENTERSIZEMOVE || msg == WM_CANCELMODE || styler::TitleDisplayChanged(msg) ||
            msg == WM_THEMECHANGED || msg == WM_DPICHANGED || msg == WM_SYSCOLORCHANGE ||
            (msg == WM_SETTINGCHANGE && (w == SPI_SETHIGHCONTRAST || w == SPI_SETNONCLIENTMETRICS)) ||
            (msg == WM_SIZE && w == SIZE_MINIMIZED) ||
            (position && (position->flags & (stationary | SWP_HIDEWINDOW)) != stationary)) {
            self->CancelPress();
            self->pending = {};
        }
        // A maximize/restore round trip can finish before the queued action
        // is dispatched. Expire only green when its target state is reached.
        else if (msg == WM_SIZE && ((w == SIZE_MAXIMIZED && self->pending[2].command == SC_MAXIMIZE) ||
                                    (w == SIZE_RESTORED && self->pending[2].command == SC_RESTORE)))
            self->pending[2] = {};
        if (msg == WM_ACTIVATE && self->title && !self->changing)
            self->title->Activation(LOWORD(w) != WA_INACTIVE);
        if (msg == WM_SETTEXT && self->view.label && !self->view.inset) {
            auto result = DefSubclassProc(h, msg, w, l);
            if (result && self->active)
                self->CaptionText();
            return result;
        }
        if (msg == WM_NCDESTROY)
            self->Release();
        else if (msg == WM_ENABLE || (msg == WM_STYLECHANGED && int(w) == GWL_STYLE && l)) {
            auto change = reinterpret_cast<const STYLESTRUCT *>(l);
            if (msg == WM_STYLECHANGED && self->view.awaitingFrame &&
                (change->styleNew & (WS_OVERLAPPEDWINDOW | WS_POPUP | WS_CHILD)) == WS_OVERLAPPEDWINDOW)
                self->TemplateChanged();
            else if (msg == WM_ENABLE || ((change->styleOld ^ change->styleNew) & (commands | WS_DISABLED))) {
                auto current = self->title;
                if (current && !self->changing)
                    current->RefreshCommands();
            }
        } else if (msg == WM_PARENTNOTIFY && LOWORD(w) == WM_CREATE) {
            if (self->view.MissingPane())
                self->RepairPanes();
            else if (self->view.MissingChild() && self->view.Wants(reinterpret_cast<HWND>(l)))
                self->TemplateChanged();
        }
        // Reuse native frame transitions. Ordinary WM_SIZE during resize
        // and pure moves never trigger a DWM query or a XAML layout write.
        const bool state = msg == WM_SIZE && w != SIZE_MINIMIZED &&
                           (self->frameIconic || self->frameZoomed != (w == SIZE_MAXIMIZED));
        if (msg == WM_SIZE && w == SIZE_MINIMIZED)
            self->frameIconic = true;
        const bool align = state || msg == WM_DPICHANGED || msg == WM_THEMECHANGED ||
                           (position && (position->flags & (SWP_SHOWWINDOW | SWP_FRAMECHANGED)));
        auto result = DefSubclassProc(h, msg, w, l);
        if (align && self->active && !self->changing)
            self->AlignFrame();
        return result;
    }

  public:
    DWORD Attach(AdapterContextV1 const &ctx) noexcept {
        changing = true;
        frame = ctx.window;
        initialMenu.Capture(frame);
        owner = ctx.owner;
        DWORD pid{};
        GetWindowThreadProcessId(owner, &pid);
        process = OpenProcess(SYNCHRONIZE, FALSE, pid);
        try {
            if (process && ActionMessage() && watch.Start(frame, process, owner) && Connect() &&
                !watch.ReleaseRequested() && GetPropW(frame, RequestProperty) == owner &&
                !GetPropW(frame, OwnerProperty) && SetWindowSubclass(frame, Control, profile, DWORD_PTR(this)) &&
                SetPropW(frame, OwnerProperty, owner)) {
                active = shared_from_this();
                AlignFrame();
                changing = false;
                watch.Resume();
                return ERROR_SUCCESS;
            }
        } catch (...) {
        }
        Release();
        return ERROR_NOT_SUPPORTED;
    }
};
} // namespace

extern "C" __declspec(dllexport) DWORD WINAPI MacdowsTitleLayoutProbeV1(const styler::AdapterContextV1 *ctx) {
    try {
        if (Eligible(ctx) && Presenter{}.Read(ctx->window))
            return ERROR_SUCCESS;
    } catch (...) {
    }
    return ERROR_NOT_SUPPORTED;
}
extern "C" __declspec(dllexport) DWORD WINAPI MacdowsTitleLayoutAttachV1(const styler::AdapterContextV1 *ctx) {
    if (!Eligible(ctx) || GetPropW(ctx->window, styler::RequestProperty) != ctx->owner)
        return ERROR_NOT_SUPPORTED;
    try {
        return std::make_shared<Binding>()->Attach(*ctx);
    } catch (...) {
        return ERROR_NOT_ENOUGH_MEMORY;
    }
}
