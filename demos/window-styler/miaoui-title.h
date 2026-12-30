#pragma once
// MiaoUI Lite, C++17. One binding per title template, on its UI thread.
#include <Windows.h>
#include <dwmapi.h>
#pragma comment(lib, "dwmapi.lib")
#include <Mui.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <functional>
#include <memory>
#include <exception>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace styler::miaoui {
using Control = Mui::Ctrl::UIControl;
using Button = Mui::Ctrl::UIButton;
using Label = Mui::Ctrl::UILabel;
using Node = Mui::Render::UINodeBase;

// The host supplies the same action that handles the original button.
// Always use the host model for permissions while originals are suppressed.
struct Availability {
    bool close = true, minimize = true;
    // Visibility is independent of permission. Preserve both on handback.
    bool showClose = true, showMinimize = true;
    bool zoom = true, showZoom = true;
};
using Action = std::function<void(Button &)>;

class Title final : public Control {
    class Lamp final : public Button {
        Title &owner;
        int index;
        void OnPaintProc(MPCPaintParam p) override {
            // The renderer supplies the button's own canvas, including cache
            // translation. LinearH handles placement, scaling and hit testing.
            const auto &bounds = *p->destRect;
            const int width = bounds.GetWidth(), height = bounds.GetHeight();
            const int diameter = (std::min)(height, (width * 12 + 10) / 20);
            if (diameter <= 0)
                return;
            const int left = bounds.left + (width - diameter) / 2;
            const int top = bounds.top + (height - diameter) / 2;
            using Mui::Color::M_RGBA;
            const auto alpha = p->blendedAlpha;
            const bool enabled = IsEnabled() && IsWindowEnabled(GetParentWin()->GetWindowHandle<HWND>());
            const bool hover = enabled && owner.hovered.load() == this;
            const bool down = hover && owner.pressed.load() == this;
            const int r = index == 2 ? 40 : 255;
            const int g = index == 0 ? 95 : index == 1 ? 189 : 200;
            const int b = index == 0 ? 87 : index == 1 ? 46 : 64;
            auto disk = [&](int inset, int shade) {
                auto color = enabled ? M_RGBA(r * 100 / shade, g * 100 / shade, b * 100 / shade, alpha)
                                     : M_RGBA(150, 150, 150, alpha);
                if (auto brush = p->render->CreateBrush(color))
                    p->render->FillEllipse({left + inset, top + inset, left + diameter - inset,
                                            top + diameter - inset}, brush);
            };
            if (enabled && !hover && !owner.focused.load() && diameter >= 6) {
                disk(0, 125);
                disk((diameter + 6) / 12, 100);
            } else {
                disk(0, down ? 140 : 100);
            }
            if (!hover || diameter < 6)
                return;
            const int x = left + diameter / 2, y = top + diameter / 2;
            const int span = index == 0 ? (diameter + 3) / 6 : (diameter + 1) / 4;
            if (auto pen = p->render->CreatePen((diameter + 4) / 9, M_RGBA(76, 63, 49, alpha))) {
                if (index == 0) {
                    p->render->DrawLine({x - span, y - span}, {x + span, y + span}, pen);
                    p->render->DrawLine({x - span, y + span}, {x + span, y - span}, pen);
                } else {
                    p->render->DrawLine({x - span, y}, {x + span, y}, pen);
                    if (index == 2)
                        p->render->DrawLine({x, y - span}, {x, y + span}, pen);
                }
            }
        }
        bool OnMouseMessage(Mui::MEventCodeEnum event, Mui::_m_param, Mui::_m_param) override {
            if (event == Mui::M_MOUSE_LEAVE) {
                owner.Cancel();
            } else if (event == Mui::M_MOUSE_HOVER || event == Mui::M_MOUSE_MOVE) {
                if (owner.hovered.load() != this && owner.Ready(index)) {
                    owner.hovered = this;
                    UpdateDisplay(true);
                }
            } else if (event == Mui::M_MOUSE_LBDOWN) {
                if (owner.Ready(index)) {
                    owner.hovered = owner.pressed = this;
                    UpdateDisplay(true);
                }
            } else if (event == Mui::M_MOUSE_LBUP) {
                if (owner.pressed.exchange(nullptr) == this) {
                    UpdateDisplay(true);
                    if (owner.hovered.load() == this && owner.Ready(index)) {
                        auto action = owner.action;
                        action(*owner.sources[index]);
                    }
                }
            }
            return true;
        }

      public:
        Lamp(Title &parent, int role) : Button(&parent, {}), owner(parent), index(role) {
            AutoSize(false, false);
            SetEnableFocus(false);
        }
    };

    Control &row, &outer;
    Label *label{};
    std::array<Button *, 3> sources{};
    std::array<Lamp *, 3> lamps{};
    std::array<Mui::UISize, 3> sizes{};
    std::array<bool, 3> enabled{}, shown{};
    Action action;
    // Input runs on the host thread. Painting may run on Lite's renderer.
    std::atomic<Lamp *> hovered{}, pressed{};
    std::atomic<bool> focused{true};
    bool active{};

    Title(Control &bar, Control &parent) : row(bar), outer(parent) {
        row.AddChildren(this);
        SetAlignType(Mui::UIAlignment_LinearH, false);
        // The container is percentage-sized. Only its leading inset uses
        // physical pixels. Its children keep the host's normal DPI scale.
        EnableDPIScale(false);
        SetPadding({8, 0, 0, 0}, false);
        AutoSize(false, false);
        SetSizeUnit({Node::Percentage, Node::Percentage}, false);
        SetMsgIgnore(true, false); // empty space still belongs to the original drag row
        lamps[0] = new Lamp(*this, 0);
        lamps[1] = new Lamp(*this, 1);
        lamps[2] = new Lamp(*this, 2);
    }
    bool Ready(int i) const {
        return active && sources[i] && shown[i] && enabled[i] && row.IsEnabled() && row.IsVisible() && IsVisible() &&
               IsEnabled() && lamps[i]->IsVisible() && lamps[i]->IsEnabled() && sources[i]->GetParent() == &row &&
               !sources[i]->IsVisible() && !sources[i]->IsEnabled() && label->GetParent() == this &&
               row.GetAlignType() == Mui::UIAlignment_LinearHL &&
               IsWindowEnabled(GetParentWin()->GetWindowHandle<HWND>());
    }
    bool Align() {
        auto hwnd = GetParentWin()->GetWindowHandle<HWND>();
        if (!hwnd || IsIconic(hwnd))
            return false;
        const UINT dpi = GetDpiForWindow(hwnd);
        if (!dpi)
            return false;
        POINT origin{};
        RECT visible{};
        int inset = Frame().left;
        if (SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &visible, sizeof(visible))) &&
            !IsRectEmpty(&visible) && ClientToScreen(hwnd, &origin))
            inset += origin.x - visible.left;
        const int gap = (std::max)(0, MulDiv(8, dpi, 96) - inset);
        if (GetPadding().left == gap)
            return false;
        SetPadding({gap, 0, 0, 0}, false);
        UpdateLayout();
        return true;
    }
    void Apply(Availability permissions) {
        enabled = {permissions.close, permissions.minimize, permissions.zoom};
        shown = {permissions.showClose, permissions.showMinimize, permissions.showZoom};
        for (int i = 0; i < 3; ++i) {
            lamps[i]->SetVisible(sources[i] && shown[i], false);
            if (!sources[i]) {
                lamps[i]->SetSize(0, 0, false);
                lamps[i]->SetEnabled(false, false);
                continue;
            }
            auto &source = *sources[i];
            const auto size = source.GetSize();
            if (size.width > 0 && size.height > 0)
                sizes[i] = size;
            // Keep the native height and the true source size for handback.
            // LinearH reserves a uniform command width across skins.
            lamps[i]->SetSize(shown[i] ? 20 : 0, shown[i] ? sizes[i].height : 0, false);
            lamps[i]->SetEnabled(shown[i] && enabled[i], false);
            // LinearHL still reserves invisible entries in MiaoUI Lite.
            source.SetEnabled(false, false);
            source.SetVisible(false, false);
            source.SetSize(0, 0, false);
        }
        row.UpdateLayout();
        Align();
    }

  public:
    // The caller identifies command objects, never by text or position.
    // The full-width right-to-left row and final sibling label are the
    // two original parts of this template. Other row actions stay in place.
    static Title *Attach(Control &bar, Label &text, Button &close, Button *minimize, Action invoke,
                         Button *zoom = nullptr) {
        auto parent = dynamic_cast<Control *>(bar.GetParent());
        auto window = bar.GetParentWin();
        if (!parent || !window || !invoke || minimize == &close || zoom == &close || (zoom && zoom == minimize) ||
            text.GetParent() != parent || parent->GetAlignType() != Mui::UIAlignment_Absolute ||
            bar.GetAlignType() != Mui::UIAlignment_LinearHL || bar.GetSizeUnit().x_w != Node::Percentage ||
            bar.GetSize().width != 100 || bar.AutoSize() || !bar.IsVisible() || !bar.IsEnabled() ||
            dynamic_cast<Button *>(&text))
            return nullptr;
        std::vector<Node *> children;
        parent->GetChildrenList(children);
        if (children.empty() || children.back() != &text)
            return nullptr;
        for (auto source : {&close, minimize, zoom}) {
            if (source && (source->GetParent() != &bar || source->AutoSize() ||
                           source->GetSizeUnit().x_w != Node::Pixel || source->GetSizeUnit().y_h != Node::Pixel ||
                           source->GetSize().width <= 0 || source->GetSize().height <= 0))
                return nullptr;
        }
        const Availability permissions{close.IsEnabled(),         minimize && minimize->IsEnabled(),
                                       close.IsVisible(),         minimize && minimize->IsVisible(),
                                       zoom && zoom->IsEnabled(), zoom && zoom->IsVisible()};
        Title *title{};
        children.clear();
        bar.GetChildrenList(children);
        for (auto child : children) {
            if (auto existing = dynamic_cast<Title *>(child)) {
                if (existing->active || &existing->outer != parent || children.back() != existing)
                    return nullptr;
                title = existing;
            }
        }
        window->GetRender()->RunTask([&] {
            if (!title)
                title = new Title(bar, *parent);
            title->label = &text;
            title->sources = {&close, minimize, zoom};
            title->action = std::move(invoke);
            title->SetSize(100, 100, false);
            title->SetVisible(true, false);
            parent->RemoveChildren(&text);
            title->AddChildren(&text);
            title->active = true;
            title->Apply(permissions);
        });
        // RunTask updates geometry on the renderer. Lite wakes its idle
        // paint thread only for invalidations issued from another thread.
        bar.UpdateDisplay();
        return title;
    }
    // For XML-created sibling labels the host need only identify the
    // original command endpoints. Resolve their common row and the single
    // trailing label from the framework tree, without theme-specific IDs.
    static Title *Attach(Button &close, Button *minimize, Action invoke, Button *zoom = nullptr) {
        auto bar = dynamic_cast<Control *>(close.GetParent());
        auto parent = bar ? dynamic_cast<Control *>(bar->GetParent()) : nullptr;
        if (!parent || (minimize && minimize->GetParent() != bar))
            return nullptr;
        std::vector<Node *> children;
        parent->GetChildrenList(children);
        if (children.size() < 2 || children[children.size() - 2] != bar)
            return nullptr;
        auto label = dynamic_cast<Label *>(children.back());
        return label ? Attach(*bar, *label, close, minimize, std::move(invoke), zoom) : nullptr;
    }
    // The host supplies its own caption row, never a whole-window search.
    // XML names are either role names or <row>_<role>. Unrelated commands
    // remain in the original right-to-left row.
    static Title *AttachDeclared(Control &bar, Action invoke) {
        if (!invoke || bar.GetAlignType() != Mui::UIAlignment_LinearHL)
            return nullptr;
        auto id = bar.GetName();
        std::wstring_view prefix = id.empty() ? std::wstring_view{} : id.view();
        std::vector<Node *> children;
        bar.GetChildrenList(children);
        std::array<Button *, 3> commands{};
        for (auto child : children) {
            auto name = child->GetName();
            if (name.empty())
                continue;
            auto role = name.view();
            bool scoped = !prefix.empty() && role.size() > prefix.size() && role.substr(0, prefix.size()) == prefix &&
                          role[prefix.size()] == L'_';
            if (scoped)
                role.remove_prefix(prefix.size() + 1);
            int index;
            if (role == L"Close" || role == L"close" || role == L"CloseButton")
                index = 0;
            else if (role == L"Minimize" || role == L"Minisize" || role == L"minimize" || role == L"MinimizeButton")
                index = 1;
            else if (role == L"Maximize" || role == L"MaximizeButton" || role == L"zoom" || role == L"MaximizeRestore")
                index = 2;
            else if (scoped && dynamic_cast<Button *>(child))
                return nullptr;
            else
                continue;
            auto button = dynamic_cast<Button *>(child);
            if (!button || commands[index])
                return nullptr;
            commands[index] = button;
        }
        return commands[0] ? Attach(*commands[0], commands[1], std::move(invoke), commands[2]) : nullptr;
    }
    // Keep the pointer passed to Dispatch current, including during a host
    // mutation which destroys the old tree or fails part way through.
    template <class Write> static bool Commit(Title *&binding, Write &&write, Action invoke) {
        if (auto prior = std::exchange(binding, nullptr))
            prior->Stop();
        Control *row = std::forward<Write>(write)();
        if (!row || binding)
            return false;
        binding = AttachDeclared(*row, std::move(invoke));
        return binding != nullptr;
    }
    Button *Light(int index) const {
        return active && index >= 0 && index < 3 && sources[index] ? lamps[index] : nullptr;
    }
    void Cancel() {
        auto down = pressed.exchange(nullptr);
        auto over = hovered.exchange(nullptr);
        if (over)
            over->UpdateDisplay(true);
        if (down && down != over)
            down->UpdateDisplay(true);
    }
    bool NeedsSuppression() const {
        for (auto source : sources)
            if (source &&
                (source->IsEnabled() || source->IsVisible() || source->GetSize().width || source->GetSize().height))
                return true;
        return false;
    }
    // Chain from the host event source after its own window notifications.
    // The Lite GDI+ backend cannot allocate a zero-area canvas on minimize.
    static Mui::_m_result Dispatch(Title *title, const Mui::MWndDefEventSource &next, Mui::MEventCodeEnum event,
                                   Mui::_m_param param) {
        const auto code = static_cast<int>(event);
        const bool restyle =
            code == WM_THEMECHANGED || code == WM_STYLECHANGED || code == WM_SYSCOLORCHANGE || code == WM_SETTINGCHANGE;
        // Lite translates WM_MOVE and WM_KEYDOWN before host dispatch.
        // Programmatic moves do not enter the interactive move loop.
        using Message = std::pair<Mui::_m_param, Mui::_m_param>;
        const auto args = reinterpret_cast<const Message *>(param);
        const bool escape = event == Mui::M_WND_KEYDOWN && args && args->first == VK_ESCAPE;
        if (title &&
            (escape || event == Mui::M_WND_MOVE || event == Mui::M_WND_KILLFOCUS || event == Mui::M_MOUSE_LEAVE ||
             event == Mui::M_MOUSE_LBDOWN || event == Mui::M_WND_SIZE || code == WM_CAPTURECHANGED ||
             code == WM_CANCELMODE || code == WM_ENABLE || code == WM_SHOWWINDOW || code == WM_ACTIVATE ||
             code == WM_ACTIVATEAPP || code == WM_ENTERMENULOOP || code == WM_ENTERSIZEMOVE || code == WM_DPICHANGED ||
             code == WM_DISPLAYCHANGE || code == WM_DWMCOMPOSITIONCHANGED || code == WM_DWMCOLORIZATIONCOLORCHANGED ||
             restyle))
            title->Cancel();
        if (title && title->active) {
            if (event == Mui::M_WND_SETFOCUS || event == Mui::M_WND_KILLFOCUS ||
                ((code == WM_ACTIVATE || code == WM_ENABLE) && args)) {
                if (code != WM_ENABLE)
                    title->focused = code == WM_ACTIVATE ? LOWORD(args->first) != WA_INACTIVE
                                                         : event == Mui::M_WND_SETFOCUS;
                for (auto lamp : title->lamps)
                    lamp->UpdateDisplay(true);
            }
            const auto pos = code == WM_WINDOWPOSCHANGED && args
                                 ? reinterpret_cast<const WINDOWPOS *>(args->second) : nullptr;
            if (event == Mui::M_WND_SIZE || (pos && (pos->flags & (SWP_FRAMECHANGED | SWP_SHOWWINDOW))) ||
                code == WM_SHOWWINDOW ||
                code == WM_DPICHANGED || code == WM_DWMCOMPOSITIONCHANGED) {
                bool changed = false;
                title->GetParentWin()->GetRender()->RunTask([&] { changed = title->Align(); });
                if (changed) {
                    title->Cancel();
                    title->row.UpdateDisplay();
                }
            }
        }
        // Direct destruction and owner shutdown bypass WM_CLOSE. Stop the
        // Lite paint thread before the derived native window is destructed.
        if (code == WM_DESTROY)
            next(Mui::M_WND_CLOSE, 0);
        if (event == Mui::M_WND_SIZE && args) {
            if (args->first == SIZE_MINIMIZED || !LOWORD(args->second) || !HIWORD(args->second))
                return 0;
        }
        if (title && title->active && restyle)
            title->Refresh({title->enabled[0], title->enabled[1], title->shown[0], title->shown[1], title->enabled[2],
                            title->shown[2]});
        return next(event, param);
    }
    // Call from the host's permission, theme and style notifications.
    void Refresh(Availability permissions) {
        Cancel();
        if (active) {
            GetParentWin()->GetRender()->RunTask([&] { Apply(permissions); });
            row.UpdateDisplay();
        }
    }
    // Stop before replacing any referenced objects. Keep an inert zero-size
    // child for reuse: this framework holds the last hover target until move.
    void Stop() {
        Cancel();
        if (!active)
            return;
        GetParentWin()->GetRender()->RunTask([&] {
            active = false;
            RemoveChildren(label);
            outer.AddChildren(label);
            SetVisible(false, false);
            SetSize(0, 0, false);
            for (int i = 0; i < 3; ++i) {
                if (auto source = sources[i]) {
                    lamps[i]->SetEnabled(false, false);
                    source->SetSize(sizes[i], false);
                    source->SetEnabled(enabled[i], false);
                    source->SetVisible(shown[i], false);
                }
            }
            sources = {};
            label = nullptr;
            GetParentWin()->UpdateLayout(nullptr);
        });
        action = {};
        outer.UpdateDisplay();
    }
};

// Pass the host's original source callback here, instead of registering
// a second source. Each context owns one session through its event chain.
class WindowTitle final {
    Mui::MWindowCtx *context{};
    Title *binding{};
    Action invoke;
    WindowTitle(Mui::MWindowCtx *ctx, Action action) : context(ctx), invoke(std::move(action)) {}

    static Mui::_m_result Route(std::shared_ptr<WindowTitle> self, std::shared_ptr<Mui::MWndSourceCallback> host,
                                Mui::MWindowCtx *ctx, Mui::MWndDefEventSource next, Mui::MEventCodeEnum event,
                                Mui::_m_param param) {
        // The default destroy handler deletes ctx and its callback in place.
        if (static_cast<int>(event) == WM_DESTROY) {
            self->context = nullptr;
            self->binding = nullptr;
        }
        if (!host)
            return Title::Dispatch(self->binding, next, event, param);
        // Lite host callbacks may consume a notification or change controls
        // after calling next. Reconcile a consumed refresh before returning.
        const int message = static_cast<int>(event);
        const bool style = message == WM_THEMECHANGED || message == WM_STYLECHANGED || message == WM_SYSCOLORCHANGE ||
                           message == WM_SETTINGCHANGE;
        if (style && self->binding)
            self->binding->Cancel();
        auto result = (*host)(
            ctx, [self, next](auto code, auto args) { return Title::Dispatch(self->binding, next, code, args); }, event,
            param);
        if (style && self->binding && self->binding->NeedsSuppression())
            Title::Dispatch(self->binding, [](auto, auto) -> Mui::_m_result { return 0; }, event, param);
        return result;
    }

  public:
    WindowTitle(const WindowTitle &) = delete;
    WindowTitle &operator=(const WindowTitle &) = delete;
    using Resolve = std::function<Control *(Control &)>;
    static std::shared_ptr<WindowTitle> InitWindow(Mui::MWindowCtx &ctx, Mui::MWndInitUICallback build, bool visible,
                                                   Resolve resolve, Action action, Mui::MWndSourceCallback host = {}) {
        if (!build || !resolve || !action)
            return {};
        auto self = std::shared_ptr<WindowTitle>(new WindowTitle(&ctx, std::move(action)));
        const bool created = ctx.InitWindow(
            [&](auto window, auto root, auto xml) {
                auto original = host ? std::make_shared<Mui::MWndSourceCallback>(std::move(host)) : nullptr;
                window->SetEventSourceCallback([self, original](auto w, auto next, auto e, auto p) {
                    return Route(self, original, w, std::move(next), e, p);
                });
                if (!build(window, root, xml))
                    return false;
                auto row = resolve(*root);
                if (row && row->GetParentWin() == window->Base())
                    self->binding = Title::AttachDeclared(*row, self->invoke);
                return true; // a different template still gets the original window
            },
            visible);
        return created ? self : nullptr;
    }
    // Keep the same notification target (including stateful handlers) for
    // the original controls and the lamps. No synthetic system commands.
    static std::shared_ptr<WindowTitle> InitDeclaredWindow(Mui::MWindowCtx &ctx, Mui::MWndInitUICallback build,
                                                           bool visible, const std::wstring &rowName,
                                                           Mui::MWndEventCallback notify,
                                                           Mui::MWndSourceCallback host = {}) {
        if (!build || !notify || rowName.empty())
            return {};
        auto handler = std::make_shared<Mui::MWndEventCallback>(std::move(notify));
        ctx.SetEventCallback(
            [handler](auto w, auto e, auto control, auto param) { return (*handler)(w, e, control, param); });
        return InitWindow(
            ctx, std::move(build), visible, [rowName](Control &root) { return root.Child(rowName); },
            [handler, window = &ctx](Button &source) { (*handler)(window, Mui::Event_Mouse_LClick, &source, 0); },
            std::move(host));
    }
    Title *Current() const {
        return binding;
    }
    void Stop() {
        if (auto prior = std::exchange(binding, nullptr))
            prior->Stop();
    }
    // UI thread entry. Only mutate the control tree in write. No HWND
    // calls or synchronous messages from inside the rendering task.
    template <class Write> bool Restyle(Write &&write) {
        if (!context)
            return false;
        auto window = context->Base();
        std::exception_ptr failure;
        window->GetRender()->RunTask([&] {
            try {
                Title::Commit(
                    binding,
                    [&]() -> Control * {
                        Control *row = std::forward<Write>(write)();
                        return row && row->GetParentWin() == window ? row : nullptr;
                    },
                    invoke);
            } catch (...) {
                failure = std::current_exception();
            }
        });
        window->UpdateDisplay(nullptr);
        if (failure)
            std::rethrow_exception(failure);
        return binding != nullptr;
    }
};
} // namespace styler::miaoui
