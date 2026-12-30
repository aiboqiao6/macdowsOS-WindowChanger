#include "../../miaoui-title.h"
#include <cstdio>
#include <fstream>
#include <filesystem>
static std::wstring originalTemplate;
using namespace styler::miaoui;
static FILE *logFile;
static bool declared, session, feedback;
static int failures;
static void Trace() {
    void *frames[32]{};
    int count = CaptureStackBackTrace(0, 32, frames, nullptr);
    for (int i = 0; i < count; ++i)
        fprintf(logFile, "stack %llx\n", (unsigned long long)frames[i] - (unsigned long long)GetModuleHandle(nullptr));
    fflush(logFile);
    TerminateProcess(GetCurrentProcess(), 5);
}
static void Check(bool pass, const char *what) {
    fprintf(logFile, "%s %s\n", pass ? "PASS" : "FAIL", what);
    failures += !pass;
    fflush(logFile);
}
struct Painted final : Control {
    HANDLE event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    ~Painted() override { CloseHandle(event); }
    void OnPaintProc(MPCPaintParam) override { SetEvent(event); }
};
struct Sample {
    std::shared_ptr<WindowTitle> lifetime;
    int shows{}, themes{}, vetoes{};
    Painted *painted{};
    struct Face {
        int mark{}, diagonal{}, horizontal{}, vertical{}, dark{}, bright{}, gray{}, rim{};
    };
    Face Read(int slot) {
        // A renderer barrier alone does not issue WM_PAINT. Use the real
        // window's paint event and inspect only the requested lamp canvas.
        // Flush work enqueued by the preceding style/permission change
        // before arming the sentinel for this whole-window draw.
        row->GetParentWin()->GetRender()->RunTask([] {});
        ResetEvent(painted->event);
        row->GetParentWin()->UpdateDisplay(nullptr);
        InvalidateRect(hwnd, nullptr, FALSE);
        UpdateWindow(hwnd);
        Face face{};
        if (WaitForSingleObject(painted->event, 1200) != WAIT_OBJECT_0) {
            Check(false, "render timeout");
            return face;
        }
        auto render = row->GetParentWin()->GetRender();
        render->RunTask([&] {
            auto gdip = render->GetBase<Mui::Render::MRender_GDIP>();
            HDC dc = reinterpret_cast<HDC>(gdip->GetDC());
            const auto box = title->Light(slot)->Frame();
            const int radius = MulDiv(6, GetDpiForWindow(hwnd), 96);
            const int cx = (box.left + box.right) / 2, cy = (box.top + box.bottom) / 2;
            for (int y = -radius; y <= radius; ++y) {
                for (int x = -radius; x <= radius; ++x) {
                    if (x*x + y*y > radius*radius) continue;
                    const auto pixel = GetPixel(dc, cx + x, cy + y);
                    const int r = GetRValue(pixel), g = GetGValue(pixel), b = GetBValue(pixel);
                    if (x*x + y*y <= radius*radius/2 && r < 105 && g < 100 && b < 92) {
                        ++face.mark;
                        if (abs(x) >= 2 && abs(y) >= 2) ++face.diagonal;
                        if (abs(x) >= 2 && abs(y) <= 1) ++face.horizontal;
                        if (abs(x) <= 1 && abs(y) >= 2) ++face.vertical;
                    }
                    if (r == 150 && g == 150 && b == 150) ++face.gray;
                    const int value = slot == 2 ? g : r;
                    const int base = slot == 2 ? 200 : 255;
                    if (value == base && b < 130) ++face.bright;
                    if (value == base * 100 / 140 && b < 130) ++face.dark;
                    if (value == base * 100 / 125 && b < 130) ++face.rim;
                }
            }
            gdip->ReleaseDC();
        });
        fprintf(logFile, "slot=%d ink=%d diag=%d h=%d v=%d bright=%d dark=%d gray=%d rim=%d\n",
                slot, face.mark, face.diagonal, face.horizontal, face.vertical, face.bright, face.dark, face.gray,
                face.rim);
        return face;
    }
    bool Edge() {
        RECT frame{};
        POINT origin{};
        if (FAILED(DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &frame, sizeof(frame))) ||
            !ClientToScreen(hwnd, &origin)) return false;
        for (int i = 0; i < 3; ++i) {
            auto box = title->Light(i)->Frame();
            const int actual = origin.x - frame.left + (box.left + box.right) / 2;
            const int expected = MulDiv(18 + 20 * i, GetDpiForWindow(hwnd), 96);
            fprintf(logFile, "border=%ld lamp=%d expected=%d actual=%d\n", origin.x - frame.left, i, expected, actual);
            if (abs(actual - expected) > 1) return false;
        }
        return true;
    }
    bool Colors() {
        // Deliver the initial WM_PAINT normally dispatched by the UI loop.
        UpdateWindow(hwnd);
        if (WaitForSingleObject(painted->event, 2000) != WAIT_OBJECT_0)
            return false;
        int red = 0, yellow = 0;
        auto render = row->GetParentWin()->GetRender();
        render->RunTask([&] {
            auto gdip = render->GetBase<Mui::Render::MRender_GDIP>();
            HDC dc = reinterpret_cast<HDC>(gdip->GetDC());
            for (int i = 0; i < 2; ++i) {
                auto rect = title->Light(i)->Frame();
                for (int y = rect.top; y < rect.bottom; ++y)
                    for (int x = rect.left; x < rect.right; ++x) {
                        auto rgb = GetPixel(dc, x, y);
                        if (GetRValue(rgb) > 180 && GetBValue(rgb) < 130) {
                            if (!i && GetGValue(rgb) < 140) ++red;
                            if (i && GetGValue(rgb) > 140) ++yellow;
                        }
                    }
            }
            gdip->ReleaseDC();
        });
        fprintf(logFile, "first canvas red=%d yellow=%d\n", red, yellow);
        return red && yellow;
    }
    Title *title{};
    Control *row{};
    Label *text{};
    Button *close{}, *minimize{}, *zoom{}, *save{};
    int zooms{};
    HWND hwnd{};
    int closes{}, minimizes{}, saves{}, originals{};
    Action Commands() {
        return [this](Button &button) {
            if (&button == close)
                ++closes; // original application veto
            else if (&button == minimize) {
                ++minimizes;
                ShowWindow(hwnd, SW_MINIMIZE);
            } else if (&button == zoom) {
                ++zooms;
                ShowWindow(hwnd, IsZoomed(hwnd) ? SW_RESTORE : SW_MAXIMIZE);
            }
        };
    }
    Title *Mount() {
        return Title::Attach(*close, minimize, Commands(), zoom);
    }
    bool Create(Mui::MiaoUI &engine, HWND owner = nullptr, bool three = false) {
        auto ctx = engine.CreateWindowCtx(Mui::UIRect(0, 0, 490, 310), feedback ? Mui::MiaoUI::MWindowType::NoTitleBar : Mui::MiaoUI::MWindowType::Popup,
                                          L"Title test", !owner, true, reinterpret_cast<Mui::_m_param>(owner));
        if (!ctx)
            return false;
        hwnd = ctx->Base()->GetWindowHandle<HWND>();
        if (!session) ctx->SetEventSourceCallback([this](auto, auto next, auto event, auto param) {
            if (feedback && static_cast<int>(event) == WM_ENABLE)
                fprintf(logFile, "enable message=%d\n", !!IsWindowEnabled(hwnd));
            return Title::Dispatch(title, next, event, param);
        });
        ctx->SetEventCallback([this](auto, auto event, auto control, auto) {
            if (event == Mui::Event_Mouse_LClick) {
                if (control == save) ++saves;
                if (control == close || control == minimize) ++originals;
            }
            return false;
        });
        auto build = [&](Mui::MWindowCtx *, Control *root, Mui::XML::MuiXML *xml) {
            std::wstring markup = LR"(<UIControl size="100%,35" align="Absolute">
                <UIControl size="100%,1" name="border"/>
                <UIControl size="100%,100%" name="bar" align="LinearHL">
                  <UIButton size="35,30" name="close" autoSize="false"/>)";
            if (three) markup += LR"(<UIButton size="35,30" name="zoom" autoSize="false"/>)";
            if (!owner || three)
                markup += LR"(<UIButton size="35,30" name="minimize" autoSize="false"/>)";
            markup += LR"(<UIControl frame="3,12,1,8"/>
                  <UIButton frame="3,0,35,30" name="save" enable="false" autoSize="false"/>
                </UIControl>
                <UILabel pos="10,10" fontSize="12" text="Settings" name="title"/>
            </UIControl>)";
            const bool original = !feedback && !owner && !originalTemplate.empty();
            if (original) markup = originalTemplate;
            if (!xml->CreateUIFromXML(root, markup))
                return false;
            row = root->Child(original ? L"Titlebar" : L"bar");
            text = root->Child<Label>(original ? L"windTitle" : L"title");
            close = root->Child<Button>(original ? L"Titlebar_Close" : L"close");
            minimize = root->Child<Button>(original ? L"Titlebar_Minisize" : L"minimize");
            if (three) zoom = root->Child<Button>(L"zoom");
            save = root->Child<Button>(original ? L"savecfg1" : L"save");
            if (!row || !text || !close || !save || (!owner && !minimize))
                return false;
            if (original) text->SetAttribute(L"text", L"Settings");
            Check(!Title::Attach(*row, *text, *close, minimize, {}) && close->IsVisible() && close->IsEnabled(),
                  "missing command handoff leaves source untouched");
            if (declared) {
                if (!Title::Commit(title, [&]{return row;}, Commands())) return false;
            } else if (!session) title = Mount();
            painted = new Painted();
            root->AddChildren(painted);
            painted->SetSize(1, 1, false);
            painted->SetMsgIgnore(true);
            return session || title != nullptr;
        };
        if (!session) return ctx->InitWindow(build, true);
        lifetime = WindowTitle::InitWindow(*ctx, build, true, [&](Control &) { return row; }, Commands(),
            [this](auto, auto next, auto e, auto p) -> Mui::_m_result {
                if (static_cast<int>(e) == WM_SHOWWINDOW && close && !close->IsVisible()) ++shows;
                if (static_cast<int>(e) == WM_THEMECHANGED) {
                    ++themes;
                    close->SetVisible(true, false);
                    return 1;
                }
                if (e == Mui::M_WND_CLOSE) { ++vetoes; return 1; }
                return next(e, p);
            });
        title = lifetime ? lifetime->Current() : nullptr;
        return title != nullptr;
    }
    bool Left() {
        auto first = title->Light(0)->Frame(), last = title->Light(minimize ? 1 : 0)->Frame();
        fprintf(logFile, "row=%d..%d red=%d..%d last=%d..%d text=%d..%d save=%d..%d\n",
                row->Frame().left, row->Frame().right, first.left, first.right, last.left, last.right,
                text->Frame().left, text->Frame().right, save->Frame().left, save->Frame().right);
        const int slot = first.right - first.left;
        const int inset = first.left - row->Frame().left;
        return abs(inset * 20 - 8 * slot) <= 20 && title->Light(0)->GetSize().width == 20 && slot > 0 &&
               (!minimize || last.left == first.right) && last.right <= text->Frame().left &&
               text->Frame().right <= save->Frame().left && save->GetParent() == row &&
               !close->IsEnabled() && !close->IsVisible() &&
               (!minimize || (!minimize->IsEnabled() && !minimize->IsVisible()));
    }
    // Read the result of layout only in the probe, to drive framework hit testing.
    void Click(Control *target, bool down = true, bool up = true) {
        auto r = target->Frame();
        auto pt = MAKELPARAM((r.left + r.right) / 2, (r.top + r.bottom) / 2);
        SendMessageW(hwnd, WM_MOUSEMOVE, 0, pt);
        if (down) SendMessageW(hwnd, WM_LBUTTONDOWN, MK_LBUTTON, pt);
        if (up) SendMessageW(hwnd, WM_LBUTTONUP, 0, pt);
    }
};
int wmain(int argc, wchar_t **argv) {
    feedback = argc == 4 && !wcscmp(argv[3], L"--feedback");
    session = argc == 4 && !wcscmp(argv[3], L"--session");
    declared = argc == 4 && !wcscmp(argv[3], L"--declared");
    wchar_t desktop[256]{};
    DWORD bytes{};
    if (!GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()), UOI_NAME, desktop, sizeof desktop, &bytes) ||
        wcsstr(desktop, L"WindowChanger-StartupTest-Capture-") != desktop || (argc != 2 && argc != 3 && !declared && !session && !feedback) ||
        _wfopen_s(&logFile, argv[1], L"w"))
        return 2;
    if (argc >= 3) {
        std::ifstream file(std::filesystem::path(argv[2]), std::ios::binary);
        std::string xml((std::istreambuf_iterator<char>(file)), {});
        if (xml.empty()) return 5;
        originalTemplate.assign(xml.begin(), xml.end());
        fprintf(logFile, "original template length=%zu\n", xml.size());
    }
    _set_purecall_handler([] { fprintf(logFile, "pure virtual call\n"); Trace(); });
    std::set_terminate(Trace);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    Mui::MiaoUI engine;
    std::wstring error;
    Sample main, child;
    if (!engine.InitEngine(error, Mui::MiaoUI::Render::Gdiplus) || !main.Create(engine, nullptr, feedback))
        return 3;
    if (feedback) {
        Check(main.Edge(), "normal physical edge");
        SendMessageW(main.hwnd, WM_SETFOCUS, 0, 0);
        auto normal = main.Read(0);
        Check(normal.bright > 48 && !normal.mark && !normal.rim, "active plain face");
        for (int i = 0; i < 3; ++i) {
            auto lamp = main.title->Light(i);
            main.Click(lamp, false, false);
            auto hover = main.Read(i);
            Check(hover.bright && hover.mark && (i == 0 ? hover.diagonal > 0 :
                  hover.horizontal && (i == 1 ? !hover.vertical : hover.vertical > 0)), "hover glyph matches command");
            main.Click(lamp, true, false);
            auto down = main.Read(i);
            Check(down.dark > 32 && !down.bright && down.mark, "darker pressed face with glyph");
            SendMessageW(main.hwnd, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(290, 90));
            auto out = main.Read(i);
            Check(out.bright && !out.dark && !out.mark, "drag out clears glyph");
            main.Click(lamp, false, true);
        }
        Check(!main.closes && !main.minimizes && !main.zooms, "no command on reentry");
        SendMessageW(main.hwnd, WM_KILLFOCUS, 0, 0);
        auto inactive = main.Read(2);
        Check(inactive.bright && inactive.rim && !inactive.mark, "inactive inside rim");
        SendMessageW(main.hwnd, WM_SETFOCUS, 0, 0);
        main.title->Refresh({false, true});
        auto disabled = main.Read(0);
        Check(disabled.gray > 48 && !disabled.mark, "disabled gray face");
        main.title->Refresh({true, true});
        ::EnableWindow(main.hwnd, FALSE);
        Check(!IsWindowEnabled(main.hwnd), "test host refused input");
        Check(main.Read(0).gray > 48, "host disabled");
        ::EnableWindow(main.hwnd, TRUE);
        Check(!!IsWindowEnabled(main.hwnd), "test host accepts input");
        Check(main.Read(0).bright > 48, "host enabled");
        ShowWindow(main.hwnd, SW_MAXIMIZE);
        Check(main.Edge(), "maximized physical edge");
        ShowWindow(main.hwnd, SW_RESTORE);
        Check(main.Edge(), "restored physical edge");
        main.title->Stop();
        DestroyWindow(main.hwnd);
        fprintf(logFile, "failures=%d\n", failures);
        fclose(logFile);
        return failures ? 1 : 0;
    }
    if (session) {
        Sample nested;
        if (!child.Create(engine, main.hwnd) || !nested.Create(engine, child.hwnd, true)) return 8;
        Check(main.shows && child.shows && nested.shows && main.Colors() && main.Left() &&
              child.Left() && nested.Left() && nested.title->Light(2), "suppression before first show across three contexts");
        SendMessageW(child.hwnd, WM_CLOSE, 0, 0);
        if (!IsWindow(child.hwnd)) return 9;
        Check(child.vetoes == 1 && IsWindow(child.hwnd), "host close veto retained");
        SendMessageW(nested.hwnd, WM_THEMECHANGED, 0, 0);
        Check(nested.themes == 1 && nested.Left(), "host theme write followed by suppression");
        auto old = main.title->Light(0);
        main.Click(old, true, false);
        int writes{};
        bool onRender{};
        Check(main.lifetime->Restyle([&] {
            ++writes;
            onRender = main.row->GetParentWin()->GetRender()->IsTaskThread() && main.close->IsVisible();
            main.minimize->SetEnabled(false, false);
            return main.row;
        }) && onRender && writes == 1 && main.Left() && !main.title->Light(1)->IsEnabled(),
              "skin transition occupies one render task");
        main.Click(old, false, true);
        Check(!main.closes, "old press cancelled");
        Check(!main.lifetime->Restyle([&] {return child.row;}) && !main.lifetime->Current() &&
              main.close->IsVisible() && child.Left(), "cross-window handoff rejected");
        bool caught{};
        try { main.lifetime->Restyle([]() -> Control * { throw 7; }); } catch (int n) { caught = n == 7; }
        Check(caught && main.close->IsVisible(), "skin error returned to UI thread");
        Check(main.lifetime->Restyle([&] {return main.row;}) && main.Left(), "recovery after skin error");
        nested.Click(nested.title->Light(2));
        Check(nested.zooms == 1 && IsZoomed(nested.hwnd), "nested original zoom");
        child.lifetime->Stop();
        Check(child.close->IsVisible() && !child.lifetime->Current(), "explicit release");
        DestroyWindow(main.hwnd);
        Check(!main.lifetime->Current() && !nested.lifetime->Current() && !IsWindow(nested.hwnd) &&
              !child.lifetime->Restyle([&] { ++writes; return child.row; }) && writes == 1,
              "owner destruction invalidates all sessions");
        fprintf(logFile, "failures=%d\n", failures);
        fclose(logFile);
        return failures ? 1 : 0;
    }
    if (declared) {
        Check(main.Left() && !main.save->IsEnabled() && main.Colors(), "declared XML roles at first paint");
        auto red = main.title->Light(0);
        main.Click(red, true, false);
        int writes{};
        Check(Title::Commit(main.title, [&] {
            ++writes;
            Check(!main.title && main.close->IsVisible(), "old binding retired before skin write");
            main.minimize->SetEnabled(false, false);
            return main.row;
        }, main.Commands()) && writes == 1 && main.Left(), "single synchronous skin write");
        if (!main.title) return 6;
        main.Click(red, false, true);
        Check(!main.closes && !main.title->Light(1)->IsEnabled(), "old press revoked and disabled permission carried");
        auto rename = [&](const wchar_t* name) {
            return Title::Commit(main.title, [&] {
                main.save->SetAttribute(L"name", name);
                return main.row;
            }, main.Commands());
        };
        Check(!rename(L"CloseButton") && !main.title && main.close->IsVisible(), "duplicate close rejected");
        Check(!rename(L"Titlebar_Unknown") && !main.title && main.close->IsVisible(), "unknown scoped command retained");
        Check(rename(L"savecfg1") && main.Left(), "reclaim repaired row");
        if (!main.title) return 7;
        main.save->SetEnabled(true);
        main.Click(main.save);
        main.Click(main.title->Light(0));
        Check(main.saves == 1 && main.closes == 1 && !main.originals && IsWindow(main.hwnd), "save and native veto");
        if (!child.Create(engine, main.hwnd)) return 8;
        child.Click(child.title->Light(0));
        Check(child.Left() && !child.title->Light(1) && child.closes == 1 && main.closes == 1, "owned single action");
        Sample triple;
        if (!triple.Create(engine, child.hwnd, true)) return 9;
        auto green = triple.title->Light(2);
        if (!green) return 10;
        triple.Click(green);
        Check(IsZoomed(triple.hwnd) && triple.zooms == 1, "nested maximize");
        triple.Click(green);
        Check(!IsZoomed(triple.hwnd) && triple.zooms == 2 && triple.Left(), "nested restore");
        triple.title->Stop();
        DestroyWindow(triple.hwnd);
        child.title->Stop();
        DestroyWindow(child.hwnd);
        Check(!Title::Commit(main.title, []() -> Control* {return nullptr;}, main.Commands()) &&
              !main.title && main.close->IsVisible() && !main.minimize->IsEnabled(), "template removal restores latest model");
        SendMessageW(main.hwnd, WM_CLOSE, 0, 0);
        Check(!IsWindow(main.hwnd), "declared frame destroyed");
        fprintf(logFile, "failures=%d\n", failures);
        fclose(logFile);
        return failures ? 1 : 0;
    }
    Check(main.Left() && !main.save->IsEnabled(), "first layout preserves disabled business control");
    Check(main.Colors(), "renderer draws both lights in their allocated slots");
    main.save->SetEnabled(true);
    main.Click(main.save);
    main.Click(main.title->Light(0));
    Check(main.saves == 1 && main.closes == 1 && !main.originals && IsWindow(main.hwnd), "save and close veto");
    auto* red = main.title->Light(0);
    auto* yellow = main.title->Light(1);
    const auto leading = red->Frame().left;
    main.Click(red, true, false);
    main.title->Refresh({true, true, false, true});
    SendMessageW(main.hwnd, WM_THEMECHANGED, 0, 0);
    Check(!red->IsVisible() && !red->IsEnabled() && !red->GetSize().width &&
          yellow->Frame().left == leading && !main.close->IsVisible() &&
          !main.close->IsEnabled(), "yellow moves to first layout slot across restyle");
    main.title->Refresh({true, true});
    main.Click(red, false, true);
    Check(main.closes == 1 && main.Left(), "hidden close cannot resume an old press");
    main.title->Refresh({true, false, false, false});
    Check(!red->IsVisible() && !yellow->IsVisible() && !yellow->GetSize().width &&
          main.save->GetParent() == main.row && main.text->Frame().left < 35,
          "both commands hidden release their layout slots");
    main.Click(main.save);
    Check(main.saves == 2, "save survives title command removal");
    main.title->Stop();
    Check(!main.close->IsVisible() && main.close->IsEnabled() && !main.minimize->IsVisible() &&
          !main.minimize->IsEnabled(), "handback preserves independent visibility and permission");
    Check(main.Mount() == main.title && !red->IsVisible() && !yellow->IsVisible(),
          "reclaim initially hidden roles without a flash");
    main.title->Refresh({true, true, true, false});
    Check(red->IsVisible() && !yellow->IsVisible() && red->Frame().left == leading,
          "close-only layout retains its source objects");
    main.title->Refresh({true, true});
    main.Click(main.title->Light(1));
    Check(main.minimizes == 1 && IsIconic(main.hwnd), "yellow minimizes");
    ShowWindow(main.hwnd, SW_RESTORE);
    main.Click(main.title->Light(0), true, false);
    main.close->SetVisible(true, false);
    main.close->SetEnabled(true, false);
    SendMessageW(main.hwnd, WM_THEMECHANGED, 0, 0);
    Check(main.Left(), "theme notification hides republished original");
    main.title->Refresh({false, true});
    Check(main.Left() && !main.title->Light(0)->IsEnabled(), "theme reasserts suppression and denies close");
    main.title->Refresh({true, true});
    main.Click(main.title->Light(0), false, true);
    Check(main.closes == 1, "permission round trip cancels press");
    for (UINT change : {WM_SYSCOLORCHANGE, WM_SETTINGCHANGE, WM_DISPLAYCHANGE, WM_DWMCOMPOSITIONCHANGED,
                        WM_DWMCOLORIZATIONCOLORCHANGED, WM_ENTERMENULOOP, WM_ENTERSIZEMOVE}) {
        const auto previous = main.closes;
        main.Click(main.title->Light(0), true, false);
        SendMessageW(main.hwnd, change, change == WM_SETTINGCHANGE ? SPI_SETHIGHCONTRAST : 0, 0);
        if (change == WM_ENTERMENULOOP) SendMessageW(main.hwnd, WM_EXITMENULOOP, 0, 0);
        if (change == WM_ENTERSIZEMOVE) SendMessageW(main.hwnd, WM_EXITSIZEMOVE, 0, 0);
        main.Click(main.title->Light(0), false, true);
        Check(main.closes == previous && main.Left(), change == WM_SYSCOLORCHANGE ? "palette cancels press" :
              change == WM_SETTINGCHANGE ? "contrast cancels press" :
              change == WM_DISPLAYCHANGE ? "display cancels press" :
              change == WM_DWMCOMPOSITIONCHANGED ? "composition cancels press" :
              change == WM_DWMCOLORIZATIONCOLORCHANGED ? "accent cancels press" :
              change == WM_ENTERMENULOOP ? "menu cancels press" : "move cancels press");
    }
    SetWindowPos(main.hwnd, nullptr, 0, 0, 650, 300, SWP_NOMOVE | SWP_NOZORDER);
    SetWindowLongPtrW(main.hwnd, GWL_EXSTYLE, GetWindowLongPtrW(main.hwnd, GWL_EXSTYLE) | WS_EX_LAYOUTRTL);
    main.title->Refresh({true, true});
    Check(main.Left(), "resize and RTL host preserve physical left in MiaoUI layout");
    if (!child.Create(engine, main.hwnd))
        return 4;
    child.Click(child.title->Light(0));
    Check(GetWindow(child.hwnd, GW_OWNER) == main.hwnd && child.Left() && !child.title->Light(1) &&
          child.closes == 1 && main.closes == 1, "owned close-only window has independent veto");
    main.Click(main.title->Light(0), true, false);
    EnableWindow(main.hwnd, FALSE);
    EnableWindow(main.hwnd, TRUE);
    main.Click(main.title->Light(0), false, true);
    Check(main.closes == 1, "owner modal round trip cancels pending red");
    child.title->Stop();
    Check(child.close->IsVisible(), "child handback");
    DestroyWindow(child.hwnd);
    Check(!IsWindow(child.hwnd), "child destroyed");
    main.title->Refresh({true, false});
    main.title->Stop();
    Check(main.close->IsEnabled() && main.close->IsVisible() && main.minimize->IsVisible() &&
          !main.minimize->IsEnabled() && main.text->GetParent() == main.row->GetParent() &&
          main.close->GetSize().width == 35 && main.text->Frame().left < 35, "restore latest permission and original label");
    main.Click(main.close);
    Check(main.originals == 1 && main.closes == 1, "original command works after detach");
    Check(main.Mount() == main.title && main.Left() && !main.title->Light(1)->IsEnabled(), "reuse single strip");
    // No move/size loop is entered when the host repositions itself.
    main.title->Refresh({true, true});
    const auto rejected = main.closes;
    RECT original{}, shifted{}, restored{};
    const auto flags = SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE;
    Check(!!GetWindowRect(main.hwnd, &original), "read original host placement");
    main.Click(main.title->Light(0), true, false);
    Check(SetWindowPos(main.hwnd, nullptr, original.left + GetSystemMetrics(SM_CXSIZE), original.top, 0, 0, flags) &&
          GetWindowRect(main.hwnd, &shifted) && original.left != shifted.left &&
          SetWindowPos(main.hwnd, nullptr, original.left, original.top, 0, 0, flags) &&
          GetWindowRect(main.hwnd, &restored) && EqualRect(&original, &restored), "programmatic move and return");
    main.Click(main.title->Light(0), false, true);
    Check(main.closes == rejected && main.Left(), "programmatic move invalidates old close");
    const auto beforeEscape = main.closes;
    main.Click(main.title->Light(0), true, false);
    SendMessageW(main.hwnd, WM_KEYDOWN, VK_ESCAPE, 1);
    SendMessageW(main.hwnd, WM_KEYUP, VK_ESCAPE, 0xc0000001);
    main.Click(main.title->Light(0), false, true);
    Check(main.closes == beforeEscape, "escape cancels pending close");
    const auto next = main.closes;
    main.Click(main.title->Light(0));
    Check(main.closes == next + 1 && main.Left(), "fresh close after interruptions");
    Sample triple;
    if (!triple.Create(engine, main.hwnd, true)) return 6;
    auto green = triple.title->Light(2);
    Check(green && green->IsVisible() && !triple.zoom->IsVisible() &&
          green->Frame().left == triple.title->Light(1)->Frame().right &&
          green->GetSize().width == 20, "third slot in owned window");
    if (!green) return 7;
    triple.Click(green);
    Check(triple.zooms == 1 && IsZoomed(triple.hwnd), "maximize through original action");
    triple.Click(green);
    Check(triple.zooms == 2 && !IsZoomed(triple.hwnd), "restore through original action");
    triple.Click(green, true, false);
    triple.title->Refresh({true, true, true, false, false, true});
    SendMessageW(triple.hwnd, WM_THEMECHANGED, 0, 0);
    triple.Click(green, false, true);
    Check(!green->IsEnabled() && triple.zooms == 2 && green->Frame().left ==
          triple.title->Light(0)->Frame().right, "disabled zoom and hidden minimize across skin change");
    triple.title->Stop();
    Check(triple.zoom->IsVisible() && !triple.zoom->IsEnabled() && !triple.minimize->IsVisible(),
          "owned window handback preserves zoom and minimize capabilities");
    DestroyWindow(triple.hwnd);
    main.title->Stop();
    SendMessageW(main.hwnd, WM_CLOSE, 0, 0);
    Check(!IsWindow(main.hwnd), "normal frame close");
    fprintf(logFile, "failures=%d\n", failures);
    fclose(logFile);
    return failures ? 1 : 0;
}
