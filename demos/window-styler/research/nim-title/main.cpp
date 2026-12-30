#include "duilib/StdAfx.h"
#include "nim-title.h"
#include <cstdio>

using namespace WindowChangerNim;
static FILE* logFile;
static bool mirrorProbe, mirrorRun, boxSurface;
#define CHECK(expr) do { if (!(expr)) { fprintf(logFile, "FAIL line %d: %s\n", __LINE__, #expr); \
    fflush(logFile); ExitProcess(3); } } while (false)

static void Note(const char* text) { fprintf(logFile, "%s\n", text); fflush(logFile); }

// Structural fixtures only. The original business control remains outside
// the three system roles, even when it describes a recovery action.
static const wchar_t* mainXml = LR"skin(<Window size="1152,840" caption="0,0,0,30" sizebox="3,3,3,3" shadowattached="false">
  <Box>
    <Box>
      <VBox>
        <CaptionHBox name="caption" height="30" bordersize="0,0,0,1">
          <Label width="76" text="Title" />
          <Label width="48" text="Status" />
          <Control name="space" />
          <HBox width="auto">
            <Label width="16" mouse="false" />
            <Label width="66" mouse="false" text="Details" />
            <ButtonEx name="action" width="66" text="Recover" />
          </HBox>
          <CaptionCommand name="minbtn" width="20" height="20" margin="4,6,0,0" />
          <CaptionZoomSlot name="slot" width="21" margin="4,6,0,0">
            <CaptionCommand name="maxbtn" width="20" height="20" />
            <CaptionCommand name="restorebtn" width="20" height="20" visible="false" />
          </CaptionZoomSlot>
          <CaptionCommand name="closebtn" width="20" height="20" margin="4,6,8,0" />
        </CaptionHBox>
        <Button name="body" text="Content" />
      </VBox>
    </Box>
    <VBox name="overlay" mouse="false" />
  </Box>
</Window>)skin";
static const wchar_t* childXml = LR"skin(<Window size="346,460" caption="0,0,0,36" shadowcorner="20,20,20,20">
  <VBox>
    <CaptionHBox name="caption" height="36">
      <Control name="space" />
      <CaptionCommand name="closebtn" width="24" height="24" valign="center" margin="0,0,10,0" />
    </CaptionHBox>
    <Control height="26" />
    <Label height="28" text="Title" />
    <Control height="12" />
    <Button name="body" text="Content" />
  </VBox>
</Window>)skin";

struct Action : ui::Button {};
class Fixture final : public SkinWindow<> {
public:
    bool child;
    TitleRow* row = nullptr;
    int action = 0, body = 0, max = 0, restore = 0, minimize = 0, close = 0;
    explicit Fixture(bool owned) : child(owned) {}
    std::wstring GetSkinFolder() override { return L""; }
    std::wstring GetSkinFile() override { return child ? childXml : mainXml; }
    std::wstring GetWindowClassName() const override { return L"WindowChangerNimSdkCheck"; }
    ui::Control* CreateControl(const std::wstring& type) override {
        if (type == L"ButtonEx") return new Action;
        return WindowChangerNim::CreateControl(type);
    }
    void Watch(const wchar_t* name, int& n) {
        auto button = dynamic_cast<ui::Button*>(FindControl(name));
        CHECK(button);
        button->AttachClick([button, &n](ui::EventArgs* event) {
            CHECK(event->pSender == button);
            ++n;
            return true;
        });
    }
    void OnInitLayout() override {
        // Test the very first submitted surface without the SDK fade from zero alpha.
        if (!boxSurface) SkinWindow<>::OnInitLayout();
    }
    void InitWindow() override {
        row = FindTitleRow(this);
        CHECK(row);
        Watch(L"closebtn", close);
        Watch(L"body", body);
        if (!child) {
            Watch(L"minbtn", minimize);
            Watch(L"maxbtn", max);
            Watch(L"restorebtn", restore);
            Watch(L"action", action);
        }
        if (boxSurface) {
            CHECK(UseLayeredBoxSurface());
            if (!child) {
                auto button = static_cast<ui::Button*>(FindControl(L"action"));
                button->SetBkColor(L"probe");
                button->SetStateTextColor(ui::kControlStateNormal, L"normal");
            }
        }
        if (mirrorProbe) {
            FindControl(L"closebtn")->SetBkColor(L"probe");
            return;
        }
        if (!boxSurface && mirrorRun && (GetWindowLongPtr(GetHWND(), GWL_EXSTYLE) & WS_EX_LAYERED)) {
            CHECK(!row->Enable());
            return;
        }
        CHECK(row->Enable() && row->Active());
        CHECK(!::IsWindowVisible(GetHWND()));
    }
    bool Rtl() const { return !!(GetWindowLongPtr(GetHWND(), GWL_EXSTYLE) & WS_EX_LAYOUTRTL); }
    ui::HBox* Strip() {
        auto strip = dynamic_cast<ui::HBox*>(row->GetItemAt(Rtl() ? row->GetCount() - 1 : 0));
        CHECK(strip && strip->GetCount() == (child ? 1 : 3));
        return strip;
    }
    ui::Control* Light(int index) { return Strip()->GetItemAt(Rtl() && !child ? 2 - index : index); }
};

static void Pump() {
    MSG msg{};
    for (int i = 0; i < 500; ++i) {
        if (!PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE)) return;
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }
    CHECK(false);
}

// Window::Close schedules one delayed WM_CLOSE after the native animation.
static void AwaitClose(HWND hwnd) {
    auto start = GetTickCount();
    while (IsWindow(hwnd)) {
        auto elapsed = GetTickCount() - start;
        CHECK(elapsed < 2000);
        CHECK(MsgWaitForMultipleObjectsEx(0, nullptr, DWORD(2000 - elapsed),
            QS_ALLINPUT, MWMO_INPUTAVAILABLE) == WAIT_OBJECT_0);
        Pump();
    }
}

static POINT Center(ui::Control* c) {
    auto rc = c->GetPos();
    CHECK(rc.GetWidth() > 0 && rc.GetHeight() > 0);
    return { (rc.left + rc.right) / 2, (rc.top + rc.bottom) / 2 };
}

static void Hit(Fixture* w, ui::Control* c, int expected) {
    auto p = Center(c);
    CHECK(w->FindControl(p) == c);
    ClientToScreen(w->GetHWND(), &p);
    CHECK(::SendMessage(w->GetHWND(), WM_NCHITTEST, 0, MAKELPARAM(p.x, p.y)) == expected);
}

static void Mouse(ui::Control* c, bool down) {
    auto p = Center(c);
    ::SendMessage(c->GetWindow()->GetHWND(), down ? WM_LBUTTONDOWN : WM_LBUTTONUP,
        down ? MK_LBUTTON : 0, MAKELPARAM(p.x, p.y));
}

static void Click(ui::Control* c) { Mouse(c, true); Mouse(c, false); Pump(); }

static void CheckMasked(ui::Control* c) {
    CHECK(c && !c->IsVisible() && !c->IsEnabled() && !c->IsMouseEnabled() &&
        !c->IsKeyboardEnabled() && !c->IsActivatable());
}

static int LeftInset() {
    int gap=8;
    ui::DpiManager::GetInstance()->ScaleInt(gap);
    return gap;
}

static COLORREF FaceColor(Fixture* w, COLORREF rgb) {
    return GetForegroundWindow()==w->GetHWND() ? rgb : RGB(181,181,181);
}

static void Inspect(Fixture* w) {
    CHECK(w->row->Active());
    CHECK(w->row->GetPos().left + LeftInset() == w->Light(0)->GetPos().left);
    CHECK(w->row->GetPos().left == w->GetShadowCorner().left);
    CHECK(w->Light(0)->GetPos().GetWidth() > 0);
    Hit(w, w->FindControl(L"space"), HTCAPTION);
    Hit(w, w->Light(0), HTCLIENT);
    CheckMasked(w->FindControl(L"closebtn"));
    if (!w->child) {
        for (auto name : { L"minbtn", L"maxbtn", L"restorebtn", L"slot" })
            CheckMasked(w->FindControl(name));
        Hit(w, w->Light(1), HTCLIENT);
        Hit(w, w->Light(2), HTCLIENT);
        Hit(w, w->FindControl(L"action"), HTCLIENT);
    }
}

static Fixture* Open(HWND parent) {
    auto w = new Fixture(parent != nullptr);
    CHECK(w->Create(parent, L"NIM title fixture", WS_POPUP | WS_SYSMENU |
        WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_THICKFRAME, mirrorProbe || mirrorRun ? WS_EX_LAYOUTRTL : 0, parent != nullptr && !mirrorRun));
    w->ShowWindow(true, false);
    Pump();
    if (!mirrorProbe && !mirrorRun) Inspect(w);
    return w;
}


static void MirrorEvidence(Fixture* w) {
    auto hwnd = w->GetHWND();
    auto close = w->FindControl(L"closebtn");
    auto p = Center(close);
    RECT bounds{};
    GetWindowRect(hwnd, &bounds);
    POINT visual = p;
    MapWindowPoints(hwnd, nullptr, &visual, 1);
    auto hdc = GetWindowDC(hwnd);
    CHECK(hdc);
    auto layout = GetLayout(hdc);
    SetLayout(hdc, 0); // read physical pixels
    auto left = GetPixel(hdc, visual.x - bounds.left, visual.y - bounds.top);
    auto right = GetPixel(hdc, p.x, p.y);
    SetLayout(hdc, layout);
    ReleaseDC(hwnd, hdc);
    auto client = ::SendMessage(hwnd, WM_NCHITTEST, 0, MAKELPARAM(visual.x, visual.y));
    auto other = ::SendMessage(hwnd, WM_NCHITTEST, 0, MAKELPARAM(bounds.left + p.x, bounds.top + p.y));
    // A layered surface is not readable through GetWindowDC on all desktops.
    if (w->child) {
        auto dc = GetDC(nullptr);
        auto copy = CreateCompatibleDC(dc);
        auto bitmap = CreateCompatibleBitmap(dc, bounds.right - bounds.left, bounds.bottom - bounds.top);
        auto old = SelectObject(copy, bitmap);
        auto printed = PrintWindow(hwnd, copy, 2 /* PW_RENDERFULLCONTENT */);
        fprintf(logFile, "printWindow=%d mapped=%08lx other=%08lx sourceLayout=%lu\n", printed,
            GetPixel(copy, visual.x - bounds.left, visual.y - bounds.top), GetPixel(copy, p.x, p.y),
            GetLayout(w->GetRenderContext()->GetDC()));
        SelectObject(copy, old);
        DeleteObject(bitmap);
        DeleteDC(copy);
        ReleaseDC(nullptr, dc);
    }
    auto source = GetPixel(w->GetRenderContext()->GetDC(), p.x, p.y);
    fprintf(logFile, "child=%d rtl=%d dc=%lu width=%ld stored=%ld mapped=%ld source=%08lx mappedPixel=%08lx otherPixel=%08lx mappedHit=%lld otherHit=%lld\n",
        w->child, !!(GetWindowLongPtr(hwnd, GWL_EXSTYLE) & WS_EX_LAYOUTRTL),
        layout, bounds.right - bounds.left, p.x, visual.x - bounds.left,
        source, left, right, (long long)client, (long long)other);
    fflush(logFile);
}

static void CheckPhysicalLights(Fixture* w) {
    auto hwnd = w->GetHWND();
    RECT window{};
    GetWindowRect(hwnd, &window);
    auto screen = GetWindowDC(hwnd);
    CHECK(screen);
    auto dc = screen;
    HBITMAP bitmap{};
    HGDIOBJ old{};
    if (boxSurface) {
        dc = CreateCompatibleDC(nullptr);
        bitmap = CreateCompatibleBitmap(screen, window.right - window.left, window.bottom - window.top);
        old = SelectObject(dc, bitmap);
        CHECK(PrintWindow(hwnd, dc, 2));
    }
    auto saved = GetLayout(dc);
    SetLayout(dc, 0);
    static const COLORREF expected[] = { RGB(255,95,87), RGB(255,189,46), RGB(40,200,64) };
    long previous = -1;
    for (int i = 0; i < (w->child ? 1 : 3); ++i) {
        auto light = w->Light(i);
        auto p = Center(light);
        MapWindowPoints(hwnd, nullptr, &p, 1);
        auto bounds = light->GetPos();
        POINT edges[2]{{bounds.left, bounds.top}, {bounds.right, bounds.bottom}};
        MapWindowPoints(hwnd, nullptr, edges, 2);
        auto left = edges[0].x - window.left;
        auto actual = GetPixel(dc, p.x - window.left, p.y - window.top);
        fprintf(logFile,"physical child=%d rtl=%d role=%d left=%ld pixel=%06lx\n",
            w->child, w->Rtl(), i, left, actual);
        CHECK(left > previous && (i != 0 || left == w->GetShadowCorner().left + LeftInset()));
        const auto state = light->GetState();
        const bool marked = state == ui::kControlStateHot || state == ui::kControlStatePushed;
        CHECK(actual == (marked ? RGB(76,63,49) : FaceColor(w,expected[i])));
        if (marked && state == ui::kControlStateHot) {
            const auto sample=GetPixel(dc,p.x-window.left+3,p.y-window.top+(i==0?0:3));
            CHECK(sample == FaceColor(w, expected[i]));
        }
        previous = left;
        Hit(w, light, HTCLIENT);
    }
    SetLayout(dc, saved);
    if (boxSurface) {
        if (!w->child) {
            auto action = w->FindControl(L"action");
            Hit(w, action, HTCLIENT);
            auto p = Center(action);
            p.y = action->GetPos().top + 2;
            MapWindowPoints(hwnd, nullptr, &p, 1);
            CHECK(GetPixel(dc, p.x - window.left, p.y - window.top) == RGB(165,34,145));
        }
        SelectObject(dc, old);
        DeleteObject(bitmap);
        DeleteDC(dc);
    }
    ReleaseDC(hwnd, screen);
    Hit(w, w->FindControl(L"space"), HTCAPTION);
}

static void ChangeDirection(Fixture* w, bool rtl) {
    auto hwnd = w->GetHWND();
    auto style = GetWindowLongPtr(hwnd, GWL_EXSTYLE);
    SetWindowLongPtr(hwnd, GWL_EXSTYLE, rtl ? style | WS_EX_LAYOUTRTL : style & ~WS_EX_LAYOUTRTL);
    Pump();
    CHECK(w->Rtl() == rtl);
    CheckPhysicalLights(w);
}

static void NarrowRun() {
    auto w = Open(nullptr);
    auto hwnd = w->GetHWND();
    auto strip = w->Strip();
    auto red = w->Light(0);
    auto close = w->FindControl(L"closebtn");
    auto action = w->FindControl(L"action");
    auto owner = action->GetParent();
    auto resize = [&](int width) {
        CHECK(SetWindowPos(hwnd, nullptr, 0, 0, width, 480,
            SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE));
        Pump();
        fprintf(logFile, "rowWidth=%d active=%d stripVisible=%d closeVisible=%d\n",
                w->row->GetWidth(), w->row->Active(), strip->IsVisible(), close->IsVisible());
    };
    w->SetFocus(red);
    CHECK(w->GetFocus() == red);
    resize(300);
    CHECK(!w->row->Active() && !strip->IsVisible() && close->IsVisible() && close->IsEnabled());
    CHECK(w->GetFocus() == close);
    red->Activate();
    CHECK(!w->close);
    resize(360);
    CHECK(w->row->Active() && w->Strip() == strip && w->GetFocus() == red);
    CheckMasked(close);
    CheckPhysicalLights(w);
    w->SetFocus(action);
    auto spacer = w->FindControl(L"space");
    spacer->SetMinWidth(80);
    Pump();
    CHECK(!w->row->Active() && w->GetFocus() == action);
    spacer->SetMinWidth(0);
    Pump();
    CHECK(w->row->Active() && w->GetFocus() == action && action->GetParent() == owner);
    Hit(w, action, HTCLIENT);
    Click(action);
    CHECK(w->action == 1);
    resize(300);
    w->row->Disable();
    CHECK(!w->row->Enable() && !w->row->Active());
    strip = w->Strip();
    Pump();
    CHECK(!strip->IsVisible() && close->IsVisible() && close->IsEnabled());
    resize(420);
    CHECK(w->row->Active() && w->Strip() == strip && strip->IsVisible());
    CheckMasked(close);
    DestroyWindow(hwnd);
    Note("PASS mirrored overflow, focus on pause/resume, spacer minimum, business action, narrow attach");
}

static void MirrorRun() {
    auto w = Open(nullptr);
    auto red = w->Light(0);
    auto green = w->Light(2);
    for (auto name : { L"closebtn", L"minbtn", L"maxbtn", L"restorebtn" })
        CheckMasked(w->FindControl(name));
    CheckMasked(w->FindControl(L"maxbtn")->GetParent());
    CheckPhysicalLights(w);
    Click(w->FindControl(L"action"));
    CHECK(w->action == 1);
    if (auto subtitle = dynamic_cast<ui::Label*>(w->FindControl(L"sub_title"))) {
        auto action = w->FindControl(L"action");
        auto tools = action->GetParent();
        tools->SetVisible(false);
        subtitle->SetText(L"Updated status with a longer title");
        Pump();
        CHECK(FindTitleRow(w) == w->row && w->Light(0) == red);
        CheckMasked(w->FindControl(L"closebtn"));
        tools->SetVisible(true);
        Pump();
        Hit(w, action, HTCLIENT);
        Click(action);
        CHECK(w->action == 2 && !w->close && w->Light(0) == red);
        Note("PASS unnamed row, masked originals, auto-size labels and action hide/show");
    }
    Mouse(green, true);
    ChangeDirection(w, false);
    Mouse(green, false);
    CHECK(!w->max && !w->restore && green == w->Light(2));
    ChangeDirection(w, true);
    CHECK(red == w->Light(0));
    Click(green);
    CHECK(w->max == 1 && IsZoomed(w->GetHWND()));
    Click(green);
    CHECK(w->restore == 1 && !IsZoomed(w->GetHWND()));
    w->row->Disable();
    CHECK(w->row->GetCount() == 7 && w->FindControl(L"closebtn")->IsVisible());
    CHECK(w->row->Enable());
    Pump();
    CheckPhysicalLights(w);
    auto child = Open(w->GetHWND());
    CheckMasked(child->FindControl(L"closebtn"));
    CheckPhysicalLights(child);
    auto childHwnd = child->GetHWND();
    Click(child->Light(0));
    AwaitClose(childHwnd);
    CHECK(IsWindow(w->GetHWND()));
    auto layered = new Fixture(true);
    CHECK(layered->Create(w->GetHWND(), L"Layered mirror", WS_POPUP, WS_EX_LAYOUTRTL, true));
    CHECK(!layered->row->Active() && layered->row->GetCount() == 2);
    CHECK(layered->FindControl(L"closebtn")->IsVisible());
    DestroyWindow(layered->GetHWND());
    DestroyWindow(w->GetHWND());
    Note("PASS nonlayered mirrored first display, direction handoff, actions, owned close, layered fallback");
}

static void SetRtl(Fixture* w, bool rtl) {
    auto hwnd = w->GetHWND();
    auto style = GetWindowLongPtr(hwnd, GWL_EXSTYLE);
    SetWindowLongPtr(hwnd, GWL_EXSTYLE, rtl ? style | WS_EX_LAYOUTRTL : style & ~WS_EX_LAYOUTRTL);
    CHECK(w->Rtl() == rtl);
}

static Fixture* LayeredSwitch(HWND parent) {
    auto w = new Fixture(parent != nullptr);
    HWND hwnd = w->Create(parent, L"Layered handoff", WS_POPUP | WS_SYSMENU |
        WS_MINIMIZEBOX | WS_MAXIMIZEBOX, WS_EX_LAYOUTRTL, true);
    CHECK(hwnd);
    w->ShowWindow(true, false);
    Pump();
    auto row = w->row;
    auto close = w->FindControl(L"closebtn");
    int count = parent ? 2 : 7;
    CHECK(!row->Active() && row->GetCount() == count && close->IsVisible() && close->IsEnabled());
    row->Disable();
    SetRtl(w, false);
    Pump();
    CHECK(!row->Active() && row->GetCount() == count);
    SetRtl(w, true);
    Pump();
    CHECK(!row->Enable());
    w->SetFocus(close);
    Mouse(close, true);
    CHECK(close->IsMouseFocused());
    SetRtl(w, false);
    Pump();
    CHECK(row->Active());
    auto red = w->Light(0);
    auto strip = w->Strip();
    CHECK(w->GetFocus() == red && !close->IsMouseFocused());
    Mouse(close, false);
    CHECK(!w->close);
    Inspect(w);
    auto checkPaint = [&]() {
        auto p = Center(red);
        auto dc = w->GetRenderContext()->GetDC();
        auto pixel = GetPixel(dc, p.x, p.y);
        fprintf(logFile, "child=%d left=%ld shadow=%ld source=%06lx\n",
            w->child, red->GetPos().left, w->GetShadowCorner().left, pixel);
        CHECK(pixel == FaceColor(w,RGB(255,95,87)));
        if (!parent) {
            auto yellow = Center(w->Light(1)), green = Center(w->Light(2));
            CHECK(p.x < yellow.x && yellow.x < green.x);
            CHECK(GetPixel(dc, yellow.x, yellow.y) == FaceColor(w,RGB(255,189,46)));
            CHECK(GetPixel(dc, green.x, green.y) == FaceColor(w,RGB(40,200,64)));
        }
    };
    checkPaint();
    Mouse(red, true);
    CHECK(red->IsMouseFocused());
    SetRtl(w, true);
    Pump();
    CHECK(!row->Active() && !strip->IsVisible() && close->IsVisible() && close->IsEnabled());
    CHECK(w->GetFocus() == close);
    SetRtl(w, false);
    Pump();
    Mouse(red, false);
    CHECK(!w->close && row->Active() && strip == w->Strip() && red == w->Light(0));
    Inspect(w);
    checkPaint();
    Mouse(red, true);
    SetRtl(w, true);
    SetRtl(w, false);
    Mouse(red, false);
    Pump();
    CHECK(!w->close && row->Active() && strip == w->Strip());
    if (!parent) {
        auto action = w->FindControl(L"action");
        auto group = action->GetParent();
        w->SetFocus(action);
        SetRtl(w, true);
        Pump();
        SetRtl(w, false);
        Pump();
        CHECK(w->GetFocus() == action && action->GetParent() == group);
        Click(action);
        CHECK(w->action == 1);
    }
    Click(w->FindControl(L"body"));
    CHECK(w->body == 1);
    return w;
}

static void LayeredRun() {
    auto main = LayeredSwitch(nullptr);
    auto hwnd = main->GetHWND();
    auto child = LayeredSwitch(hwnd);
    auto owned = child->GetHWND();
    CHECK(::GetWindow(owned, GW_OWNER) == hwnd);
    Click(child->Light(0));
    AwaitClose(owned);
    CHECK(!IsWindow(owned) && IsWindow(hwnd));
    auto replacement = new Fixture(true);
    auto test = replacement->Create(hwnd, L"Replacement", WS_POPUP, WS_EX_LAYOUTRTL, true);
    CHECK(test);
    auto row = replacement->row;
    CHECK(row->RemoveAt(1));
    Pump();
    auto changed = new Command;
    changed->SetName(L"closebtn");
    changed->SetFixedWidth(24);
    CHECK(row->Add(changed));
    SetRtl(replacement, false);
    replacement->ShowWindow(true, false);
    Pump();
    CHECK(!row->Active() && row->GetCount() == 2 && changed->IsVisible() && changed->IsEnabled());
    CHECK(replacement->FindControl(L"closebtn") == changed && row->Enable());
    DestroyWindow(test);
    Note("same-name replacement requires new host confirmation");
    main->row->Disable();
    Pump();
    CHECK(main->row->GetCount() == 7 && main->FindControl(L"closebtn")->IsEnabled());
    DestroyWindow(hwnd);
    Note("PASS layered direction handoff, cancelled deferred attach, focus, rapid reversal, actions, owned close and undo");
}

static std::vector<COLORREF> ActionPixels(Fixture* w) {
    auto r = w->FindControl(L"action")->GetPos();
    MapWindowPoints(w->GetHWND(), nullptr, reinterpret_cast<POINT*>(&r), 2);
    RECT bounds{};
    GetWindowRect(w->GetHWND(), &bounds);
    auto dc = w->GetRenderContext()->GetDC();
    std::vector<COLORREF> pixels;
    for (int y = r.top; y < r.bottom; ++y)
        for (int x = r.left; x < r.right; ++x)
            pixels.push_back(GetPixel(dc, x - bounds.left, y - bounds.top));
    CHECK(!pixels.empty() && std::count_if(pixels.begin(), pixels.end(),
        [](COLORREF c) { return c != RGB(165,34,145); }) > 20);
    return pixels;
}

static Fixture* OpenSurface(HWND parent) {
    auto w = new Fixture(parent != nullptr);
    auto hwnd = w->Create(parent, L"Layered boxes", WS_POPUP | WS_SYSMENU |
        WS_MINIMIZEBOX | WS_MAXIMIZEBOX, WS_EX_LAYOUTRTL, true);
    CHECK(hwnd);
    w->ShowWindow(true, false);
    Pump();
    CHECK(w->row->Active());
    CheckPhysicalLights(w);
    auto red = w->Light(0);
    auto close = w->FindControl(L"closebtn");
    CheckMasked(close);
    std::vector<COLORREF> lettering;
    if (!parent) {
        auto dot = Center(red);
        auto blank = Center(w->FindControl(L"space"));
        ClientToScreen(hwnd, &dot);
        ClientToScreen(hwnd, &blank);
        CHECK(WindowFromPoint(dot) == hwnd);
        CHECK(WindowFromPoint(blank) != hwnd);
        lettering = ActionPixels(w);
        Note("PASS first submitted alpha matches red and transparent space");
    }
    Mouse(red, true);
    ChangeDirection(w, false);
    if (!parent) {
        CHECK(lettering == ActionPixels(w));
        Note("PASS business text retains orientation");
    }
    Mouse(red, false);
    CHECK(!w->close && w->Light(0) == red);
    ChangeDirection(w, true);
    close->SetEnabled(false);
    Pump();
    CHECK(!red->IsEnabled());
    auto p = Center(red);
    ClientToScreen(hwnd, &p);
    RECT bounds{};
    GetWindowRect(hwnd, &bounds);
    CHECK(GetPixel(w->GetRenderContext()->GetDC(), p.x - bounds.left, p.y - bounds.top) == RGB(150,150,150));
    close->SetEnabled(true);
    Pump();
    CheckPhysicalLights(w);
    CheckMasked(close);
    Click(w->FindControl(L"body"));
    CHECK(w->body == 1);
    if (!parent) {
        Click(w->FindControl(L"action"));
        CHECK(w->action == 1);
    }
    return w;
}

static void SurfaceRun() {
    ui::GlobalManager::AddTextColor(L"probe", L"#ffa52291");
    auto main = OpenSurface(nullptr);
    auto hwnd = main->GetHWND();
    auto child = OpenSurface(hwnd);
    auto owned = child->GetHWND();
    Click(child->Light(0));
    AwaitClose(owned);
    CHECK(IsWindow(hwnd) && !IsWindow(owned));
    main->row->Disable();
    Pump();
    auto close = main->FindControl(L"closebtn");
    CHECK(close->IsVisible() && close->IsEnabled() && main->row->GetCount() == 7);
    Hit(main, close, HTCLIENT);
    Click(main->FindControl(L"action"));
    CHECK(main->action == 2);
    DestroyWindow(hwnd);
    Note("PASS layered boxes: initial and switched layout, native hit, partial repaint, owned close, action and release");
}

static void LayeredSurface() {
    ui::GlobalManager::AddTextColor(L"probe", L"#ffa52291");
    std::wstring transparent(childXml);
    // Remove the shadow's rectangular alpha repair so blank pixels pass through.
    transparent.insert(transparent.find(L"shadowcorner"), L"shadowattached=\"false\" ");
    auto saved = childXml;
    childXml = transparent.c_str();
    auto w = new Fixture(true);
    HWND hwnd = w->Create(nullptr, L"Layered surface", WS_POPUP, WS_EX_LAYOUTRTL, true);
    childXml = saved;
    CHECK(hwnd);
    w->ShowWindow(true, false);
    Pump();
    auto close = w->FindControl(L"closebtn");
    auto logical = Center(close);
    RECT rc{};
    GetWindowRect(hwnd, &rc);
    POINT mapped = logical, opposite{rc.left + logical.x, rc.top + logical.y};
    ClientToScreen(hwnd, &mapped);
    auto dc = w->GetRenderContext()->GetDC();
    auto original = GetLayout(dc);
    auto sample = [&](const char* stage) {
        fprintf(logFile, "%s client=%ld screen=%ld other=%ld alphaHit=%d oppositeAlphaHit=%d clientHit=%lld oppositeHit=%lld\n",
            stage, logical.x, mapped.x, opposite.x, WindowFromPoint(mapped) == hwnd, WindowFromPoint(opposite) == hwnd,
            (long long)SendMessage(hwnd, WM_NCHITTEST, 0, MAKELPARAM(mapped.x, mapped.y)),
            (long long)SendMessage(hwnd, WM_NCHITTEST, 0, MAKELPARAM(opposite.x, opposite.y)));
        MirrorEvidence(w);
    };
    sample("initial");
    auto submit = [&](DWORD layout, const char* name) {
        POINT origin{};
        SIZE size{rc.right - rc.left, rc.bottom - rc.top};
        BLENDFUNCTION alpha{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
        CHECK(SetLayout(dc, layout) != GDI_ERROR);
        CHECK(UpdateLayeredWindow(hwnd, nullptr, nullptr, &size, dc, &origin, 0, &alpha, ULW_ALPHA));
        CHECK(SetLayout(dc, original) != GDI_ERROR);
        sample(name);
    };
    submit(original, "source-original");
    submit(LAYOUT_RTL, "source-rtl");
    submit(original, "source-restored");
    DestroyWindow(hwnd);
}

// Exercise the SDK factory and its built-in closebtn binding without the custom title factory.
class NativeChild final : public ui::WindowImplBase {
public:
    int actions = 0;
    std::wstring GetSkinFolder() override { return L""; }
    std::wstring GetSkinFile() override { return L"native.xml"; }
    std::wstring GetWindowClassName() const override { return L"WindowChangerNativeSkin"; }
    void InitWindow() override {
        CHECK(!::IsWindowVisible(GetHWND()));
        auto body = dynamic_cast<ui::Button*>(FindControl(L"body"));
        CHECK(body);
        body->AttachClick([this](ui::EventArgs*) { ++actions; return true; });
    }
};

static void CheckNativeChild() {
    auto owner = CreateWindowEx(0, L"STATIC", L"Owner", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, nullptr, nullptr);
    CHECK(owner);
    auto child = new NativeChild;
    auto hwnd = child->Create(owner, L"Native skin", WS_POPUP | WS_SYSMENU, 0, true);
    Note("created native skin");
    CHECK(hwnd && GetWindow(hwnd, GW_OWNER) == owner);
    child->ShowWindow(true, false);
    Pump();
    Note("shown native skin");
    auto red = dynamic_cast<ui::Button*>(child->FindControl(L"closebtn"));
    CHECK(red);
    auto row = dynamic_cast<ui::HBox*>(red->GetParent());
    CHECK(row && row->GetCount() == 2 && row->GetItemAt(0) == red);
    auto inspect = [&](COLORREF expected) {
        RedrawWindow(hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
        Pump();
        CHECK(red->GetPos().left == child->GetShadowCorner().left + LeftInset());
        auto p = Center(red);
        auto dc = child->GetRenderContext()->GetDC();
        auto pixel = GetPixel(dc, p.x, p.y);
        fprintf(logFile, "left=%ld shadow=%ld pixel=%06lx\n", red->GetPos().left,
            child->GetShadowCorner().left, pixel);
        CHECK(pixel == expected);
        CHECK(GetPixel(dc, red->GetPos().left, p.y) != expected);
        POINT oldSite{row->GetPos().right - 22, p.y}; // original 24-wide button and 10 margin
        ClientToScreen(hwnd, &oldSite);
        CHECK(SendMessage(hwnd, WM_NCHITTEST, 0, MAKELPARAM(oldSite.x, oldSite.y)) == HTCAPTION);
    };
    inspect(RGB(255,95,87));
    const auto center = Center(red);
    // The inactive desktop has no physical pointer. Feed the toolkit
    // enter event directly and sample before USER posts a leave.
    CHECK(child->FindControl(center)==red);
    red->HandleMessageTemplate(ui::kEventMouseEnter,0,0,0,ui::CPoint(center.x,center.y));
    CHECK(red->GetState()==ui::kControlStateHot);
    auto pixel = [&](int offset) {
        RedrawWindow(hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
        auto color = GetPixel(child->GetRenderContext()->GetDC(),center.x+offset,center.y);
        fprintf(logFile, "state=%d offset=%d color=%06lx\n", int(red->GetState()),offset,color);
        return color;
    };
    CHECK(pixel(0) != RGB(255,95,87));
    const auto warm = pixel(4);
    Mouse(red,true);
    CHECK(red->GetState()==ui::kControlStatePushed);
    CHECK(pixel(4) != warm);
    SendMessage(hwnd, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(70,center.y));
    SendMessage(hwnd, WM_LBUTTONUP, 0, MAKELPARAM(70,center.y));
    Pump();
    CHECK(IsWindow(hwnd));
    Note("native hover, press and drag-out OK");
    red->SetEnabled(false);
    inspect(RGB(150,150,150));
    Click(red);
    CHECK(IsWindow(hwnd));
    Click(child->FindControl(L"body"));
    CHECK(child->actions == 1);
    red->SetEnabled(true);
    SendMessage(hwnd, WM_THEMECHANGED, 0, 0);
    inspect(RGB(255,95,87));
    Click(red);
    AwaitClose(hwnd);
    CHECK(IsWindow(owner));
    DestroyWindow(owner);
    Note("native owned child: PNG, drag, disabled, body, theme and SDK close OK");
}

int wmain(int argc, wchar_t** argv) {
    const bool nativeSkin = argc == 4 && !wcscmp(argv[3], L"--native-skin");
    const bool zoomInput = argc == 4 && !wcscmp(argv[3], L"--zoom-input");
    const bool prepared = argc == 4 && !wcscmp(argv[3], L"--prepared");
    if (prepared) {
        mainXml = L"main.xml";
        childXml = L"child.xml";
    }
    const bool panel = argc == 4 && !wcscmp(argv[3], L"--panel");
    const bool notice = argc == 4 && !wcscmp(argv[3], L"--notice");
    const bool rowState = argc == 4 && !wcscmp(argv[3], L"--row-state");
    const bool cancel = rowState || (argc == 4 && !wcscmp(argv[3], L"--cancel-title"));
    const bool surface = argc == 4 && !wcscmp(argv[3], L"--layered-surface");
    mirrorProbe = surface || (argc == 4 && !wcscmp(argv[3], L"--mirror-probe"));
    const bool layered = argc == 4 && !wcscmp(argv[3], L"--layered-mirror");
    const bool narrow = argc == 4 && !wcscmp(argv[3], L"--narrow");
    boxSurface = argc == 4 && !wcscmp(argv[3], L"--layered-box");
    mirrorRun = prepared || boxSurface || layered || narrow || (argc == 4 && !wcscmp(argv[3], L"--mirror"));
    if ((argc != 3 && !nativeSkin && !zoomInput && !panel && !notice && !cancel && !mirrorProbe && !mirrorRun) || _wfopen_s(&logFile, argv[2], L"wt")) return 2;
    SetErrorMode(SEM_NOGPFAULTERRORBOX | SEM_FAILCRITICALERRORS);
    OleInitialize(nullptr);
    ui::GlobalManager::Startup(std::wstring(argv[1]) + L"\\", {}, false, L"theme", L"lang");
    Note("SDK started");
    if (nativeSkin) {
        CheckNativeChild();
        ui::GlobalManager::Shutdown();
        OleUninitialize();
        Note("PASS");
        fclose(logFile);
        return 0;
    }
    if (panel) {
        auto w = Open(nullptr);
        auto layer = w->row->GetParent()->GetParent();
        auto strip = w->Strip();
        auto red = w->Light(0);
        auto close = w->FindControl(L"closebtn");
        // Full client Box with a centered card, separate from the caption.
        auto shade = new ui::Box;
        auto card = new ui::VBox;
        card->SetFixedWidth(420);
        card->SetFixedHeight(210);
        card->SetHorAlignType(ui::kHorAlignCenter);
        card->SetVerAlignType(ui::kVerAlignCenter);
        auto dismiss = new ui::Button;
        dismiss->SetFixedWidth(20);
        dismiss->SetFixedHeight(20);
        dismiss->SetHorAlignType(ui::kHorAlignRight);
        dismiss->SetMargin(ui::UiRect(0, 10, 10, 0));
        auto body = new ui::VBox;
        auto action = new ui::Button;
        action->SetFixedWidth(DUI_LENGTH_STRETCH);
        action->SetFixedHeight(36);
        action->SetText(L"Inspect");
        CHECK(body->Add(action) && card->Add(dismiss) && card->Add(body) && shade->Add(card));
        int dismissed = 0, actions = 0;
        dismiss->AttachClick([&](ui::EventArgs*) { ++dismissed; shade->SetVisible_(false); return true; });
        action->AttachClick([&](ui::EventArgs*) { ++actions; return true; });
        Mouse(red, true);
        CHECK(red->IsMouseFocused() && layer->Add(shade));
        // A previously queued action can arrive before SDK layout.
        red->Activate();
        CHECK(w->close == 0 && !close->IsVisible());
        Pump();
        fprintf(logFile, "panel shown active=%d original=%d light enabled=%d\n",
                w->row->Active(), close->IsVisible(), red->IsEnabled());
        CHECK(w->row->Active() && w->Strip() == strip && !red->IsEnabled());
        CheckMasked(close);
        for (int i = 0; i < 3; ++i) {
            auto light = w->Light(i);
            CHECK(!light->IsEnabled() && !light->IsKeyboardEnabled() && !light->IsMouseEnabled());
            CHECK(w->FindControl(Center(light)) == shade);
            light->Activate();
        }
        CHECK(!w->close && !w->minimize && !w->max && !w->restore);
        Note("queued command and covered caption mouse and keyboard commands blocked");
        Mouse(red, false);
        Hit(w, action, HTCLIENT);
        Click(action);
        Hit(w, dismiss, HTCLIENT);
        Click(dismiss);
        CHECK(dismissed == 1 && actions == 1 && !w->close && !w->body);
        Inspect(w);
        CHECK(w->Strip() == strip && red->IsEnabled());
        Note("panel dismissed without closing the frame, same strip restored");
        Mouse(red, true);
        shade->SetVisible_(true);
        Pump();
        CHECK(!red->IsEnabled() && !close->IsVisible());
        CHECK(layer->Remove(shade));
        Pump();
        Mouse(red, false);
        Inspect(w);
        Click(w->FindControl(L"action"));
        CHECK(w->action == 1 && w->close == 0 && red->IsEnabled());
        w->row->Disable();
        CHECK(close->IsEnabled() && close->IsVisible());
        Note("PASS panel reopened and removed, stale press blocked, original action and release");
        DestroyWindow(w->GetHWND());
        ui::GlobalManager::Shutdown();
        OleUninitialize();
        fclose(logFile);
        return 0;
    }
    if (notice) {
        auto w = Open(nullptr);
        auto layer = dynamic_cast<ui::VBox*>(w->FindControl(L"overlay"));
        auto strip = w->Strip();
        auto red = w->Light(0);
        auto close = w->FindControl(L"closebtn");
        CHECK(layer);
        auto layout = layer->GetLayout();
        const int height = w->row->GetFixedHeight();
        layout->SetPadding(ui::UiRect(0, height, 0, 20), false);
        auto note = new ui::Button;
        note->SetFixedWidth(DUI_LENGTH_STRETCH);
        note->SetFixedHeight(36);
        note->SetText(L"Notification");
        int clicks = 0;
        note->AttachClick([&](ui::EventArgs*) { ++clicks; return true; });
        CHECK(layer->Add(note));
        Pump();
        fprintf(logFile, "notice active=%d old close=%d title bottom=%d notice top=%d\n",
            w->row->Active(), close->IsVisible(), w->row->GetPos().bottom, note->GetPos().top);
        CHECK(w->row->Active() && w->Strip() == strip && note->GetPos().top >= w->row->GetPos().bottom);
        Inspect(w);
        Hit(w, note, HTCLIENT);
        Click(note);
        Click(w->FindControl(L"action"));
        CHECK(clicks == 1 && w->action == 1);
        Note("notice button and original title action OK");
        Mouse(red, true);
        CHECK(red->IsMouseFocused());
        layout->SetPadding(ui::UiRect(0, 0, 0, 0), false);
        Pump();
        CHECK(!w->row->Active() && close->IsVisible() && !strip->IsVisible());
        layout->SetPadding(ui::UiRect(0, height, 0, 20), false);
        Pump();
        Mouse(red, false);
        CHECK(w->close == 0 && w->Strip() == strip);
        Inspect(w);
        note->SetMargin(ui::UiRect(0, -height, 0, 0));
        Pump();
        CHECK(!w->row->Active() && close->IsVisible());
        note->SetMargin(ui::UiRect(0, 0, 0, 0));
        Pump();
        Inspect(w);
        CHECK(layer->Remove(note));
        Pump();
        Inspect(w);
        w->row->Disable();
        CHECK(close->IsEnabled() && close->IsVisible() && !w->close);
        Note("PASS notification and title actions, overlap withdrawal, stale close blocked, removal and release");
        DestroyWindow(w->GetHWND());
        ui::GlobalManager::Shutdown();
        OleUninitialize();
        fclose(logFile);
        return 0;
    }
    if (cancel) {
        auto owner = Open(nullptr);
        auto child = Open(owner->GetHWND());
        const HWND hwnd = child->GetHWND();
        auto red = child->Light(0);
        auto interrupted = [&](auto change, const char* name) {
            Mouse(red, true);
            CHECK(red->IsMouseFocused() && GetCapture() == hwnd);
            change();
            Mouse(red, false);
            fprintf(logFile, "%s stale=%d\n", name, child->close);
            fflush(logFile);
            CHECK(!child->close && !red->IsMouseFocused());
        };
        if (rowState) {
            auto row = child->row;
            interrupted([&] { row->SetVisible_(false); row->SetVisible_(true); }, "row visibility");
            interrupted([&] {
                auto column = row->GetParent();
                column->SetVisible_(false);
                column->SetVisible_(true);
            }, "parent visibility");
            interrupted([&] {
                row->SetMouseChildEnabled(false);
                row->SetMouseChildEnabled(true);
            }, "child input");
            interrupted([&] { row->SetEnabled(false); row->SetEnabled(true); }, "row enabled");
        } else {
            interrupted([&] {
                RECT rc{};
                CHECK(GetWindowRect(hwnd, &rc));
                for (int delta : {64, 0})
                    CHECK(SetWindowPos(hwnd, nullptr, 0, 0, rc.right-rc.left+delta, rc.bottom-rc.top,
                                       SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOZORDER));
            }, "resize round trip");
            interrupted([&] {
                RECT rc{};
                CHECK(GetWindowRect(hwnd, &rc));
                for (int delta : {64, 0})
                    CHECK(SetWindowPos(hwnd, nullptr, rc.left+delta, rc.top, 0, 0,
                                       SWP_NOACTIVATE | SWP_NOSIZE | SWP_NOZORDER));
            }, "programmatic move round trip");
            interrupted([&] {
                SendMessage(hwnd, WM_KEYDOWN, VK_ESCAPE, 1);
                SendMessage(hwnd, WM_KEYUP, VK_ESCAPE, 0xc0000001);
            }, "escape");
            interrupted([&] {
                SendMessage(hwnd, WM_ENTERMENULOOP, TRUE, 0);
                SendMessage(hwnd, WM_EXITMENULOOP, TRUE, 0);
            }, "menu loop");
            interrupted([&] {
                SendMessage(hwnd, WM_ENTERSIZEMOVE, 0, 0);
                SendMessage(hwnd, WM_EXITSIZEMOVE, 0, 0);
            }, "move loop");
            interrupted([&] {
                SendMessage(hwnd, WM_ACTIVATEAPP, FALSE, 0);
                SendMessage(hwnd, WM_ACTIVATEAPP, TRUE, 0);
            }, "application round trip");
            interrupted([&] {
                SendMessage(hwnd, WM_ACTIVATE, WA_INACTIVE, 0);
                SendMessage(hwnd, WM_ACTIVATE, WA_ACTIVE, 0);
            }, "window round trip");
            interrupted([&] { SendMessage(hwnd, WM_SYSCOLORCHANGE, 0, 0); }, "palette");
            interrupted([&] { SendMessage(hwnd, WM_SETTINGCHANGE, SPI_SETHIGHCONTRAST, 0); }, "contrast");
            interrupted([&] { SendMessage(hwnd, WM_THEMECHANGED, 0, 0); }, "theme refresh");
            interrupted([&] { SendMessage(hwnd, WM_DISPLAYCHANGE, 32, 0); }, "display");
            interrupted([&] { SendMessage(hwnd, WindowChangerNim::compositionChanged, 0, 0); }, "composition");
            interrupted([&] { SendMessage(hwnd, WindowChangerNim::colorizationChanged, 0, 0); }, "accent");
            interrupted([&] {
                CHECK(ReleaseCapture());
                SetCapture(hwnd); // A fresh capture must not rearm the old gesture.
            }, "release and reacquire");
            interrupted([&] {
                SetFocus(owner->GetHWND());
                CHECK(GetFocus() == owner->GetHWND());
                SetFocus(hwnd);
            }, "focus round trip");
        }
        Click(child->FindControl(L"body"));
        CHECK(child->body == 1 && !owner->close);
        Click(red);
        AwaitClose(hwnd);
        CHECK(IsWindow(owner->GetHWND()));
        DestroyWindow(owner->GetHWND());
        Note("PASS owned close, client action, owner retained");
        ui::GlobalManager::Shutdown();
        OleUninitialize();
        fclose(logFile);
        return 0;
    }
    if (surface || mirrorRun) {
        if (surface) LayeredSurface();
        else if (boxSurface) SurfaceRun();
        else if (layered) LayeredRun();
        else if (narrow) NarrowRun();
        else MirrorRun();
        ui::GlobalManager::Shutdown();
        OleUninitialize();
        fclose(logFile);
        return 0;
    }
    if (mirrorProbe) {
        ui::GlobalManager::AddTextColor(L"probe", L"#ffa52291");
        auto main = Open(nullptr);
        MirrorEvidence(main);
        auto child = Open(main->GetHWND());
        MirrorEvidence(child);
        DestroyWindow(child->GetHWND());
        DestroyWindow(main->GetHWND());
        ui::GlobalManager::Shutdown();
        OleUninitialize();
        fclose(logFile);
        return 0;
    }
    auto w = Open(nullptr);
    if (zoomInput) {
        auto slot = dynamic_cast<ZoomSlot*>(w->FindControl(L"slot"));
        auto green = w->Light(2);
        auto maximize = w->FindControl(L"maxbtn");
        CHECK(slot && green->IsMouseEnabled());
        const bool keyboard = green->IsKeyboardEnabled();
        Mouse(green, true);
        CHECK(green->IsMouseFocused());
        slot->SetMouseChildEnabled(false);
        const bool blocked = !green->IsMouseEnabled() && w->FindControl(Center(green)) != green;
        slot->SetMouseChildEnabled(true);
        Mouse(green, false);
        Pump();
        fprintf(logFile, "blocked=%d staleMax=%d\n", blocked, w->max);
        CHECK(blocked && !w->max && !IsZoomed(w->GetHWND()));
        slot->SetMouseChildEnabled(false);
        CHECK(green->IsKeyboardEnabled() == keyboard && green->IsEnabled());
        Click(green);
        Click(w->FindControl(L"action"));
        CHECK(!w->max && w->action == 1 && w->Light(0)->IsMouseEnabled() && w->Light(1)->IsMouseEnabled());
        slot->SetMouseChildEnabled(true);
        Click(green);
        CHECK(w->max == 1 && IsZoomed(w->GetHWND()));
        slot->SetMouseChildEnabled(false);
        CHECK(!green->IsMouseEnabled());
        slot->SetMouseChildEnabled(true);
        Click(green);
        CHECK(w->restore == 1 && !IsZoomed(w->GetHWND()));
        maximize->SetMouseEnabled(false);
        slot->SetMouseChildEnabled(false);
        slot->SetMouseChildEnabled(true);
        CHECK(!green->IsMouseEnabled());
        maximize->SetMouseEnabled(true);
        slot->SetMouseChildEnabled(false);
        w->row->Disable();
        Pump();
        CHECK(maximize->IsVisible() && maximize->IsMouseEnabled() &&
              !slot->IsMouseChildEnabled() && w->FindControl(Center(maximize)) != maximize);
        slot->SetMouseChildEnabled(true);
        CHECK(w->FindControl(Center(maximize)) == maximize);
        Note("native handoff complete");
        auto hwnd = w->GetHWND();
        w->Close();
        AwaitClose(hwnd);
        Note("window closed");
        ui::GlobalManager::Shutdown();
        OleUninitialize();
        Note("PASS zoom slot mouse policy, keyboard, actions, maximize/restore and native handoff");
        fclose(logFile);
        return 0;
    }
    Note("main before show, full left edge, five masked originals, hit and drag OK");
    auto row = w->row;
    auto strip = w->Strip();
    auto action = w->FindControl(L"action");
    auto group = action->GetParent();
    auto maximize = w->FindControl(L"maxbtn");
    auto restore = w->FindControl(L"restorebtn");
    auto close = w->FindControl(L"closebtn");
    Click(action);
    Click(w->FindControl(L"body"));
    CHECK(w->body == 1 && w->action == 1 && !w->max && !w->restore);
    auto green = w->Light(2);
    Mouse(green, true);
    CHECK(green->IsMouseFocused());
    maximize->SetVisible(false);
    CHECK(green->IsVisible() && !green->IsEnabled());
    restore->SetVisible(true);
    Mouse(green, false);
    CHECK(!w->max && !w->restore && !green->IsMouseFocused());
    restore->SetVisible(false);
    maximize->SetVisible(true);
    Pump();
    Click(green);
    CHECK(w->max == 1 && !w->restore && IsZoomed(w->GetHWND()));
    Inspect(w);
    Click(green);
    CHECK(w->max == 1 && w->restore == 1 && !IsZoomed(w->GetHWND()));
    Click(w->Light(1));
    CHECK(w->minimize == 1 && IsIconic(w->GetHWND()));
    ::ShowWindow(w->GetHWND(), SW_RESTORE);
    Pump();
    CHECK(w->Strip() == strip && w->Light(2) == green);
    Note("business/body, press retarget, original max/restore/minimize OK");
    close->SetEnabled(false);
    close->SetKeyboardEnabled(false);
    CHECK(!w->Light(0)->IsEnabled());
    close->Activate();
    w->Light(0)->Activate();
    CHECK(!w->close);
    close->SetEnabled(true);
    CHECK(w->Light(0)->IsEnabled() && !w->Light(0)->IsKeyboardEnabled());
    close->SetVisible(false);
    Pump();
    CHECK(!w->Light(0)->IsVisible());
    close->SetVisible(true);
    Pump();
    CHECK(w->Light(0)->IsVisible() && w->Strip() == strip);
    auto overlay = dynamic_cast<ui::VBox*>(w->FindControl(L"overlay"));
    Mouse(green, true);
    CHECK(green->IsMouseFocused());
    overlay->SetMouseEnabled(true);
    row->Arrange();
    Pump();
    CHECK(!row->Active() && close->IsVisible() && !strip->IsVisible());
    overlay->SetMouseEnabled(false);
    row->Arrange();
    Pump();
    CHECK(row->Active() && w->Strip() == strip);
    Mouse(green, false);
    CHECK(w->max == 1 && w->restore == 1);
    Inspect(w);
    row->SetFixedWidth(400);
    Pump();
    CHECK(!row->Active() && close->IsVisible());
    row->SetFixedWidth(DUI_LENGTH_STRETCH);
    Pump();
    CHECK(row->Active() && w->Strip() == strip);
    Note("partial width rejected and pending click cancelled across pause");
    w->SetFocus(green);
    row->Disable();
    CHECK(row->GetCount() == 7 && w->GetFocus() == maximize);
    CHECK(close->IsVisible() && close->IsEnabled() && !close->IsKeyboardEnabled());
    CHECK(maximize->IsVisible() && !restore->IsVisible());
    CHECK(action->GetParent() == group);
    CHECK(row->Enable() && w->GetFocus() == w->Light(2));
    Pump();
    Inspect(w);
    Click(action);
    CHECK(w->action == 2 && w->restore == 1);
    Note("skin state, overlap pause/resume, focus handoff, undo and reattach OK");
    auto retired = w->Light(0);
    Mouse(retired, true);
    CHECK(retired->IsMouseFocused());
    ui::WindowBuilder builder;
    auto next = builder.Create(mainXml, [w](const std::wstring& type) { return w->CreateControl(type); }, w);
    CHECK(next && w->AttachSkin(next));
    w->row = dynamic_cast<TitleRow*>(w->FindControl(L"caption"));
    CHECK(w->row && w->row != row);
    CHECK(w->row->Enable());
    w->Watch(L"closebtn", w->close);
    w->Watch(L"body", w->body);
    w->Watch(L"action", w->action);
    retired->Activate();
    Mouse(retired, false);
    CHECK(!w->close);
    Pump();
    CHECK(w->FindControl(L"caption") == w->row);
    CHECK(w->FindControl(L"body"));
    Inspect(w);
    Click(w->FindControl(L"body"));
    Click(w->FindControl(L"action"));
    CHECK(w->body == 2 && w->action == 3);
    Note("same-name skin replacement, stale press dropped, business/body OK");
    auto child = Open(w->GetHWND());
    auto childHwnd = child->GetHWND();
    CHECK(::GetWindow(childHwnd, GW_OWNER) == w->GetHWND());
    auto childRow = child->row;
    childRow->Disable();
    auto caption = child->GetCaptionRect();
    ui::UiRect empty(0, 0, 0, 0);
    child->SetCaptionRect(empty);
    CHECK(!childRow->Enable() && childRow->GetCount() == 2);
    CHECK(child->FindControl(L"closebtn")->IsVisible());
    child->SetCaptionRect(caption);
    CHECK(childRow->Enable());
    Pump();
    auto old = child->Light(0);
    Mouse(old, true);
    CHECK(old->IsMouseFocused());
    child->row->Disable();
    old->Activate();
    Mouse(old, false);
    CHECK(!child->close && child->row->GetCount() == 2);
    Note("zero caption rejected without hiding child close");
    CHECK(child->row->Enable());
    Pump();
    Inspect(child);
    Note("owned child press revoked");
    auto red = child->Light(0);
    auto interrupt = [&](const char* stage, auto change) {
        Mouse(red, true);
        CHECK(red->IsMouseFocused());
        change();
        Mouse(red, false);
        fprintf(logFile, "%s stale=%d focused=%d\n", stage, child->close, red->IsMouseFocused());
        fflush(logFile);
        CHECK(!child->close && !red->IsMouseFocused() && child->Light(0) == red);
    };
    interrupt("disabled child", [&] {
        EnableWindow(childHwnd, FALSE);
        red->Activate();
        EnableWindow(childHwnd, TRUE);
    });
    interrupt("hidden child", [&] {
        ShowWindow(childHwnd, SW_HIDE);
        red->Activate();
        ShowWindow(childHwnd, SW_SHOWNOACTIVATE);
    });
    interrupt("cancel mode", [&] { SendMessage(childHwnd, WM_CANCELMODE, 0, 0); });
    interrupt("transfer capture", [&] {
        SetCapture(w->GetHWND());
        CHECK(GetCapture() == w->GetHWND());
        ReleaseCapture();
    });
    Inspect(child);
    Click(child->FindControl(L"body"));
    CHECK(child->body == 1 && w->close == 0);
    Note("child body independent after interruptions");
    Click(child->Light(0));
    CHECK(!IsWindow(childHwnd) || child->close == 1);
    AwaitClose(childHwnd);
    CHECK(!IsWindow(childHwnd) && IsWindow(w->GetHWND()));
    Note("owned layered child, shadow edge, stale press dropped, original close OK");
    auto hwnd = w->GetHWND();
    Click(w->Light(0));
    CHECK(w->close == 1);
    w->Close();
    AwaitClose(hwnd);
    CHECK(!IsWindow(hwnd));
    ui::GlobalManager::Shutdown();
    OleUninitialize();
    Note("PASS");
    fclose(logFile);
    return 0;
}
