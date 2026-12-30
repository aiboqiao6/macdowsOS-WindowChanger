#pragma once
// A session belongs to the thread which owns this Window.Current. It is
// never constructed from another process's ApplicationFrameWindow HWND.
#include "island-title.h"

namespace styler::island {
class CorePresenterSession final {
    using Core = winrt::Windows::UI::Core::CoreWindow;
    struct Parts {
        c::Grid title{nullptr};
        c::Button close{nullptr}, minimize{nullptr}, maximize{nullptr};
        // Search the single header branch only. Names belong to original
        // controls, not to their visible strings or automation descriptions.
        static c::Grid Body(x::UIElement const &content) {
            return Title::PresenterBody(content);
        }
        bool Read(x::UIElement content, bool commandMode) {
            auto grid = Body(content);
            if (!grid)
                return false;
            for (auto const &item : grid.Children()) {
                auto element = item.try_as<x::FrameworkElement>();
                if (!element)
                    return false;
                if (c::Grid::GetRow(element) || item.Visibility() != x::Visibility::Visible)
                    continue;
                if (title || !(title = item.try_as<c::Grid>()))
                    return false;
            }
            if (!title)
                return false;
            const auto columns = title.ColumnDefinitions().Size();
            if (columns != 2 && columns != 3)
                return false;
            c::StackPanel panel{nullptr};
            for (auto const &item : title.Children()) {
                auto candidate = item.try_as<c::StackPanel>();
                if (!candidate)
                    continue;
                if (panel || c::Grid::GetColumn(candidate) != int(columns - 1))
                    return false;
                panel = candidate;
            }
            if (!panel || panel.Orientation() != c::Orientation::Horizontal)
                return false;
            for (auto const &item : panel.Children()) {
                auto button = item.try_as<c::Button>();
                if (!button || bool(button.Command()) != commandMode)
                    return false;
                auto name = button.Name();
                if (!close && name == L"CloseButton")
                    close = button;
                else if (!minimize && name == L"MinimizeButton")
                    minimize = button;
                else if (!maximize && name == L"MaximizeButton")
                    maximize = button;
                else
                    return false;
            }
            return !!close;
        }
    };
    struct Routing {
        CaptionEvents commands;
        std::function<bool()> suppressed;
        bool held{}, moving{};
        bool Reserve(bool acquire) {
            if (!acquire && moving)
                return true;
            if (acquire == held)
                return !held || suppressed();
            if (!acquire) {
                held = false;
                return commands.reserve(false);
            }
            held = commands.reserve(true);
            return held;
        }
        void Release() noexcept {
            moving = false;
            try {
                Reserve(false);
            } catch (...) {
            }
        }
    };
    std::shared_ptr<Routing> route;
    std::unique_ptr<NavigationCaption> inset;
    Core core{nullptr};
    x::UIElement content{nullptr};
    x::XamlRoot submittedRoot{nullptr};
    // Desktop XAML can report null from Window.Content even after a
    // successful assignment. Remember only the root that this thread
    // submitted to this CoreWindow. Never accept another island as proof.
    struct Submitted {
        winrt::weak_ref<Core> view;
        winrt::weak_ref<x::XamlRoot> root;
    };
    static Submitted &LastSubmission() {
        static thread_local Submitted last;
        return last;
    }
    std::shared_ptr<Title> binding;
    bool busy{}, closed{};
    bool Local() const {
        return !closed && core && core == Core::GetForCurrentThread();
    }
    CaptionEvents Events() const {
        return {route->commands.invoke, [state = route](bool value) { return state->Reserve(value); },
                route->commands.enabled};
    }
    // The previous binding must be retired before the host changes its
    // tree. Keep the frame reservation across a successful replacement.
    struct Transfer {
        CorePresenterSession &owner;
        explicit Transfer(CorePresenterSession &session) : owner(session) {
            owner.busy = owner.route->moving = true;
            if (auto previous = std::exchange(owner.binding, {}))
                previous->Close();
        }
        ~Transfer() {
            owner.route->moving = false;
            if (owner.closed && owner.binding) {
                owner.binding->Close();
                owner.binding.reset();
            }
            if (!owner.binding)
                owner.route->Release();
            owner.busy = false;
        }
    };
    bool Current(bool allowHidden = false) const {
        if (!Local() || !content)
            return false;
        auto host = x::Window::Current();
        auto root = content.XamlRoot();
        if (!host || host.CoreWindow() != core || !root)
            return false;
        auto reported = host.Content();
        if (reported && reported != content)
            return false;
        // Before activation XamlRoot.Content can throw E_POINTER. Only a
        // change inside our own previously submitted tree may run then.
        if (!root.IsHostVisible())
            return allowHidden && !core.Visible() && root == submittedRoot;
        return root.Content() == content;
    }
    void Connect(x::UIElement const &prior = nullptr) {
        if (!Local() || !content || (!prior && !Current(true)))
            return;
        if (auto frame = content.try_as<c::Frame>()) {
            frame.ApplyTemplate();
            frame.UpdateLayout();
        }
        Parts parts;
        if (!inset && !parts.Read(content, !route->commands.invoke))
            return;
        auto root = content.XamlRoot();
        if (!root || (prior && prior.XamlRoot() && prior.XamlRoot() != root))
            return;
        // Desktop XAML may publish the new Content at the next layout pass.
        // Bind the submitted tree now. Only the committed tree accepts input.
        auto current = [root, view = core, body = content,
                        old = prior ? winrt::make_weak(prior) : winrt::weak_ref<x::UIElement>{}](bool staging) {
            auto host = x::Window::Current();
            if (!host || host.CoreWindow() != view || body.XamlRoot() != root)
                return false;
            auto reported = host.Content();
            if (reported && reported != body)
                return false;
            if (!root.IsHostVisible())
                return staging && !view.Visible();
            auto live = root.Content();
            if (live == body)
                return true;
            return staging && live && live == old.get() && !body.as<x::FrameworkElement>().IsLoaded();
        };
        if (inset) {
            auto next = std::shared_ptr<Title>(new Title);
            next->navigationRoot = root;
            next->coreContent = content;
            next->frameInput = [view = core, current] {
                return current(false) && view.Visible() && view.IsInputEnabled();
            };
            next->events.reserve = Events().reserve;
            next->navigation = std::make_unique<NavigationCaption>(*inset);
            next->navigation->originalsSuppressed = [state = route, current] {
                return current(true) && state->suppressed();
            };
            // Only the unique first-row header can own the caption.
            // Title checks its exact columns, text, spans and input ownership.
            auto grid = Parts::Body(content);
            if (!grid)
                return;
            x::FrameworkElement header{nullptr};
            for (auto const &item : grid.Children()) {
                if (item.Visibility() != x::Visibility::Visible)
                    continue;
                auto element = item.try_as<x::FrameworkElement>();
                if (!element)
                    return;
                if (c::Grid::GetRow(element))
                    continue;
                if (header && c::Grid::GetRowSpan(element) == 2 && item.try_as<c::Grid>())
                    continue;
                if (header || c::Grid::GetRowSpan(element) != 1)
                    return;
                header = element;
            }
            if (!header || !current(true))
                return;
            auto title = Title::InsetRow(header);
            if (!next->BindNavigation(title, nullptr, nullptr, nullptr, header))
                return;
            if (auto notify = inset->connected)
                notify(next);
            if (!closed && next->CurrentPresenter())
                binding = next;
            return;
        }
        binding = Title::BindFrame(
            root, parts.title, parts.close, parts.minimize, parts.maximize,
            {Events(), [state = route, current] { return current(true) && state->suppressed(); },
             [view = core, current] { return current(false) && view.Visible() && view.IsInputEnabled(); }},
            content);
    }

  public:
    enum class Result {
        Rejected,
        Native,
        Lights
    };
    CorePresenterSession(CaptionEvents commands, std::function<bool()> suppressedByFrame)
        : route(std::make_shared<Routing>()), core(Core::GetForCurrentThread()) {
        // In command mode the original ICommand owns both CanExecute and
        // Execute. Mixing it with a host permission callback is ambiguous.
        if (bool(commands.invoke) != bool(commands.enabled) || !commands.reserve || !suppressedByFrame || !core)
            throw winrt::hresult_invalid_argument();
        route->commands = std::move(commands);
        route->suppressed = std::move(suppressedByFrame);
    }
    // Opt in only for views whose inset title is owned by this frame.
    explicit CorePresenterSession(NavigationCaption commands)
        : route(std::make_shared<Routing>()), inset(std::make_unique<NavigationCaption>(std::move(commands))),
          core(Core::GetForCurrentThread()) {
        if (!core || inset->island || inset->waitingForShow || !inset->close.invoke || !inset->reserve ||
            !inset->originalsSuppressed)
            throw winrt::hresult_invalid_argument();
        route->commands.reserve = std::move(inset->reserve);
        route->suppressed = std::move(inset->originalsSuppressed);
    }
    CorePresenterSession(CorePresenterSession const &) = delete;
    CorePresenterSession &operator=(CorePresenterSession const &) = delete;
    ~CorePresenterSession() {
        Close();
    }

    // A frame may supply its command contract after activation. Adopt the
    // live tree on its owning thread without assigning Content a second time.
    Result AttachCurrent() {
        if (busy || content || !Local() || !core.Visible())
            return Result::Rejected;
        auto host = x::Window::Current();
        if (!host || host.CoreWindow() != core)
            return Result::Rejected;
        auto body = host.Content();
        if (!body) {
            auto &last = LastSubmission();
            auto known = last.root.get();
            if (!known || last.view.get() != core || !known.IsHostVisible())
                return Result::Rejected;
            body = known.Content();
            if (!body || body.XamlRoot() != known)
                return Result::Rejected;
        }
        auto root = body ? body.XamlRoot() : nullptr;
        if (!root || !root.IsHostVisible() || root.Content() != body)
            return Result::Rejected;
        Transfer transfer(*this);
        content = body;
        submittedRoot = root;
        Connect();
        return binding && !closed ? Result::Lights : Result::Native;
    }

    // Replaces Window.Content(value), including the first hidden assignment.
    // An unsupported page is still assigned. No native command is retired
    // until the original layout has passed Title's complete checks.
    Result SetContent(x::UIElement const &next) {
        if (busy || !Local() || !next || next.XamlRoot())
            return Result::Rejected;
        auto host = x::Window::Current();
        if (!host || host.CoreWindow() != core)
            return Result::Rejected;
        bool initial = !content;
        if (initial ? (core.Visible() || host.Content()) : !Current(bool(inset)))
            return Result::Rejected;
        Transfer transfer(*this);
        if (closed)
            return Result::Rejected;
        Parts parts;
        if (initial) {
            if (auto frame = next.try_as<c::Frame>())
                frame.ApplyTemplate();
        }
        if (inset) {
            auto prior = content;
            if (initial) {
                if (!Title::AssignHidden(host, next))
                    return Result::Rejected;
            } else
                host.Content(next);
            if (closed)
                return Result::Native;
            content = next;
            submittedRoot = next.XamlRoot();
            Connect(prior);
        } else if (initial && parts.Read(next, !route->commands.invoke)) {
            binding = Title::AttachCorePresenter(parts.title, parts.close, parts.minimize, parts.maximize, Events(),
                                                 route->suppressed, next);
            if (!next.XamlRoot())
                return Result::Rejected;
            content = next;
        } else {
            auto prior = content;
            host.Content(next);
            content = next;
            if (!initial)
                Connect(prior);
        }
        if (!closed) {
            submittedRoot = next.XamlRoot();
            if (submittedRoot)
                LastSubmission() = {winrt::make_weak(core), winrt::make_weak(submittedRoot)};
        }
        return binding && !closed ? Result::Lights : Result::Native;
    }
    // Use for synchronous Frame navigation or rebuilding a Page's header.
    // The host still runs its original mutation exactly once.
    template <class Write> Result Commit(Write &&write) {
        if (busy || !Current(true))
            return Result::Rejected;
        Transfer transfer(*this);
        if (closed)
            return Result::Rejected;
        std::forward<Write>(write)();
        Connect();
        return binding && !closed ? Result::Lights : Result::Native;
    }
    void Refresh() {
        if (busy || !Local())
            return;
        if (auto live = binding)
            live->Refresh();
    }
    c::Button ActiveLight(c::Button const &source) const noexcept {
        if (auto live = binding; live && !busy && !closed)
            return live->ActiveLight(source);
        return nullptr;
    }
    void Close() noexcept {
        if (closed)
            return;
        closed = true;
        if (auto live = std::exchange(binding, {}))
            live->Close();
        if (!busy)
            route->Release();
        submittedRoot = nullptr;
        content = nullptr;
        core = nullptr;
    }
};
} // namespace styler::island
