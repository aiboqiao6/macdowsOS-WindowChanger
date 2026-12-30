#include "../../native-frame-link.h"
#include <QApplication>
#include <QMainWindow>
#include <QQuickWindow>
#include <QQuickItem>
#include <QLibrary>
#include <QDebug>
#include <QCloseEvent>
#include <commctrl.h>

using namespace styler;
#define REQUIRE(expr) do { if (!(expr)) { qCritical() << "FAIL" << __LINE__ << #expr; return 1; } } while (false)

struct Surface : QQuickWindow {
    int closes{}, helps{};
    bool event(QEvent *e) override {
        if (e->type() == QEvent::Close) {
            ++closes;
            e->ignore();
            return true;
        }
        return QQuickWindow::event(e);
    }
    bool nativeEvent(const QByteArray &name, void *message, qintptr *result) override {
        auto m = static_cast<MSG *>(message);
        if (m->message == WM_SYSCOMMAND && (m->wParam & 0xfff0) == SC_CONTEXTHELP) {
            ++helps;
            *result = 0;
            return true;
        }
        return QQuickWindow::nativeEvent(name, message, result);
    }
};

static void press(HWND h, UINT id) {
    SendMessageW(h, WM_ENTERMENULOOP, 0, 0);
    SendMessageW(h, WM_INITMENU, WPARAM(GetMenu(h)), 0);
    SendMessageW(h, WM_MENUSELECT, MAKEWPARAM(id, MF_MOUSESELECT), LPARAM(GetMenu(h)));
    SendMessageW(h, WM_MENUSELECT, MAKEWPARAM(0, 0xffff), 0);
    SendMessageW(h, WM_EXITMENULOOP, 0, 0);
    SendMessageW(h, WM_COMMAND, id, 0);
}

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    REQUIRE(argc >= 3);
    QLibrary quick(app.arguments()[1]), native(app.arguments()[2]);
    auto attach = reinterpret_cast<WithNativeFrameV1>(quick.resolve("MacdowsTitleLayoutWithFrameV1"));
    auto open = reinterpret_cast<OpenNativeFrameV1>(native.resolve("MacdowsNativeFrameV1"));
    REQUIRE(attach && open);
    QMainWindow widgets;
    widgets.show();
    QWindow controller;
    AdapterContextV1 c;
    c.owner = HWND(controller.winId());
    c.adapterId = 257;
    c.window = HWND(widgets.winId());
    REQUIRE(attach(&c, nullptr) == ERROR_NOT_SUPPORTED);
    Surface parent;
    parent.resize(700, 500);
    parent.show();
    app.processEvents();
    const auto caption = Qt::CustomizeWindowHint | Qt::WindowTitleHint | Qt::WindowSystemMenuHint | Qt::WindowCloseButtonHint;
    const auto both = Qt::WindowMinMaxButtonsHint;
    struct Mode { const char *name; Qt::WindowFlags flags; QWindow *owner; int count; };
    Mode modes[] = {
        {"window", Qt::Window | caption | both, nullptr, 4},
        {"dialog", Qt::Dialog | caption, &parent, 2},
        {"minimize", Qt::Dialog | caption | Qt::WindowMinimizeButtonHint, widgets.windowHandle(), 3},
        {"maximize", Qt::Dialog | caption | Qt::WindowMaximizeButtonHint, &parent, 3},
        {"both", Qt::Dialog | caption | both, &parent, 4},
        {"help", Qt::Dialog | caption | Qt::WindowContextHelpButtonHint, &parent, 5},
        {"sheet", Qt::Sheet | caption, &parent, 2},
        {"tool", Qt::Tool | caption, &parent, 4},
        {"standalone", Qt::Tool | caption, nullptr, 4},
        {"default", Qt::Dialog, &parent, 2},
        {"tool-size-flags", Qt::Tool | caption | both, &parent, 4},
        {"no-focus", Qt::Dialog | caption | Qt::WindowDoesNotAcceptFocus, &parent, -1},
        {"popup", Qt::Popup, &parent, -1},
        {"frameless", Qt::Tool | Qt::FramelessWindowHint, &parent, -1},
        {"tooltip", Qt::ToolTip, nullptr, -1},
        {"transparent", Qt::Dialog | caption | Qt::WindowTransparentForInput, &parent, -1},
        {"topmost-bare", Qt::Dialog | Qt::WindowStaysOnTopHint, &parent, -1},
        {"topmost", Qt::Dialog | caption | Qt::WindowStaysOnTopHint, &parent, 2},
        {"title-close", Qt::Dialog | Qt::WindowTitleHint | Qt::WindowCloseButtonHint, &parent, 2},
        {"custom-no-close", Qt::Dialog | Qt::CustomizeWindowHint | Qt::WindowTitleHint |
            Qt::WindowSystemMenuHint, &parent, -1},
        {"modal", Qt::Dialog | caption, widgets.windowHandle(), 2},
        {"nested", Qt::Tool | caption, &parent, 4},
    };
    const auto subset = app.arguments().mid(3);
    int tested = 0;
    for (auto mode : modes) {
        if (!subset.isEmpty() && !subset.contains(mode.name)) continue;
        ++tested;
        Surface view;
        view.setFlags(mode.flags);
        view.setTransientParent(mode.owner);
        if (QByteArray(mode.name) == "modal") view.setModality(Qt::WindowModal);
        view.setTitle("Native Quick title");
        view.resize(460, 260);
        QQuickItem business(view.contentItem());
        business.setObjectName("business");
        for (int pass=0; pass<2; ++pass) {
            auto h = c.window = HWND(view.winId());
            const auto style = GetWindowLongW(h, GWL_STYLE);
            const auto ex = GetWindowLongW(h, GWL_EXSTYLE);
            REQUIRE(!IsWindowVisible(h));
            REQUIRE(attach(&c, nullptr) == ERROR_NOT_SUPPORTED);
            if (pass) {
                view.show();
                app.processEvents();
                REQUIRE(IsWindowVisible(h));
            } else REQUIRE(SetPropW(h, PendingShowProperty, c.owner));
            REQUIRE(SetPropW(h, RequestProperty, c.owner));
            REQUIRE(SetPropW(h, AdapterProperty, HANDLE(257)));
            auto result = attach(&c, nullptr);
            qInfo() << mode.name << pass << view.flags() << Qt::hex << style << ex << "probe" << result;
            REQUIRE(!GetMenu(h) && !GetPropW(h, OwnerProperty));
            if (mode.count < 0) {
                if (QByteArray(mode.name) == "topmost-bare")
                    REQUIRE((style & WS_CAPTION) != WS_CAPTION);
                REQUIRE(result == ERROR_NOT_SUPPORTED && attach(&c, open) == ERROR_NOT_SUPPORTED);
                break;
            }
            REQUIRE(result == ERROR_SUCCESS);
            result = attach(&c, open);
            if (result) qWarning() << "open" << result;
            REQUIRE(result == ERROR_SUCCESS);
            RemovePropW(h, RequestProperty);
            RemovePropW(h, PendingShowProperty);
            auto correct = [&] {
                const auto bar = GetMenu(h);
                return bar && GetMenuItemCount(bar) == mode.count &&
                    GetMenuItemID(bar, 0) == 0xefa0 && !(GetWindowLongW(h, GWL_STYLE) & WS_DLGFRAME) &&
                    GetPropW(h, OwnerProperty) == c.owner && business.parentItem() == view.contentItem();
            };
            REQUIRE(correct());
            view.show();
            app.processEvents();
            REQUIRE(correct() && IsWindowVisible(h));
            if (QByteArray(mode.name) == "nested") {
                Surface child;
                child.setFlags(Qt::Dialog | caption);
                child.setTransientParent(&view);
                auto next = c;
                next.window = HWND(child.winId());
                REQUIRE(SetPropW(next.window, PendingShowProperty, c.owner));
                REQUIRE(SetPropW(next.window, RequestProperty, c.owner));
                REQUIRE(SetPropW(next.window, AdapterProperty, HANDLE(257)));
                REQUIRE(attach(&next, open) == ERROR_SUCCESS);
                child.show();
                app.processEvents();
                REQUIRE(GetWindow(next.window, GW_OWNER) == h && GetMenuItemCount(GetMenu(next.window)) == 2);
                press(next.window, 0xefa0);
                app.processEvents();
                REQUIRE(child.closes == 1 && view.closes == pass && correct());
                child.destroy();
                REQUIRE(!IsWindow(next.window) && correct());
            }
            view.hide();
            app.processEvents();
            view.show();
            app.processEvents();
            REQUIRE(correct() && IsWindowVisible(h));
            if (!(ex & WS_EX_TOOLWINDOW) && (style & WS_MAXIMIZEBOX)) {
                press(h, 0xefa2);
                app.processEvents();
                REQUIRE(IsZoomed(h) && correct());
                press(h, 0xefa2);
                app.processEvents();
                REQUIRE(!IsZoomed(h) && correct());
            }
            if (!(ex & WS_EX_TOOLWINDOW) && (style & WS_MINIMIZEBOX)) {
                press(h, 0xefa1);
                app.processEvents();
                REQUIRE(IsIconic(h) && correct());
                ShowWindow(h, SW_RESTORE);
                app.processEvents();
                REQUIRE(!IsIconic(h) && correct());
            }
            if (ex & WS_EX_TOOLWINDOW) {
                for (UINT id : {0xefa1u, 0xefa2u}) {
                    const auto state = GetMenuState(GetMenu(h), id, MF_BYCOMMAND);
                    REQUIRE(state != UINT(-1) && (state & MFS_DISABLED));
                    press(h, id);
                }
                app.processEvents();
                REQUIRE(!IsIconic(h) && !IsZoomed(h) && correct());
            } else if (mode.count == 4) {
                const auto managed = GetWindowLongW(h, GWL_STYLE);
                SetWindowLongW(h, GWL_STYLE, (managed | WS_CAPTION) & ~WS_MINIMIZEBOX);
                app.processEvents();
                REQUIRE(GetMenuItemCount(GetMenu(h)) == 3 && GetMenuItemID(GetMenu(h), 1) == 0xefa2);
                SetWindowLongW(h, GWL_STYLE, managed | WS_CAPTION);
                app.processEvents();
                REQUIRE(correct());
            }
            view.setTitle("Title refreshed");
            view.resize(500, 300);
            SendMessageW(h, WM_THEMECHANGED, 0, 0);
            SendMessageW(h, WM_SETTINGCHANGE, SPI_SETNONCLIENTMETRICS, 0);
            app.processEvents();
            REQUIRE(correct());
            if (ex & WS_EX_CONTEXTHELP) {
                const int before = view.helps;
                REQUIRE(GetMenuItemID(GetMenu(h), 4) == 0xefa4);
                for (UINT id : {0xefa1u, 0xefa2u}) {
                    REQUIRE(GetMenuState(GetMenu(h), id, MF_BYCOMMAND) & MFS_DISABLED);
                    press(h, id);
                }
                app.processEvents();
                REQUIRE(view.helps == before && !IsIconic(h) && !IsZoomed(h) && correct());
                press(h, 0xefa4);
                REQUIRE(view.helps == before+1);
            }
            const int before = view.closes;
            if (QByteArray(mode.name) == "title-close") {
                const auto sys = GetSystemMenu(h, FALSE);
                REQUIRE(sys && EnableMenuItem(sys, SC_CLOSE, MF_BYCOMMAND | MF_GRAYED) != UINT(-1));
                press(h, 0xefa0);
                app.processEvents();
                REQUIRE(view.closes == before && correct());
                REQUIRE(EnableMenuItem(sys, SC_CLOSE, MF_BYCOMMAND | MF_ENABLED) != UINT(-1));
            }
            press(h, 0xefa0);
            app.processEvents();
            REQUIRE(view.closes == before+1 && correct() && view.isVisible());
            REQUIRE(SendMessageW(h, DetachMessage(), WPARAM(c.owner), 0) == Acknowledged);
            REQUIRE(!GetMenu(h) && !GetPropW(h, OwnerProperty) && (GetWindowLongW(h, GWL_STYLE) & WS_CAPTION) == WS_CAPTION);
            REQUIRE(view.transientParent() == mode.owner && business.parentItem() == view.contentItem());
            view.hide();
            view.destroy();
        }
        qInfo() << "PASS" << mode.name;
    }
    REQUIRE(tested && (subset.isEmpty() || tested == subset.size()));
    return 0;
}
