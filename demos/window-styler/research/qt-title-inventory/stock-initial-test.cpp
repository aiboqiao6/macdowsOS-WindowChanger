#include "../../startup-hook.h"
#include <oleacc.h>
#include <commctrl.h>
#include <QApplication>
#include <QAbstractButton>
#include <QDockWidget>
#include <QFile>
#include <QFileInfo>
#include <QLayout>
#include <QMainWindow>
#include <QLineEdit>
#include <QTimer>
#include <QToolButton>
#include <string_view>

namespace {
QFile trace;
void record(const QString &text) {
    trace.write(text.toUtf8() + '\n');
    trace.flush();
}
class Panel final : public QDockWidget {
  public:
    using QDockWidget::QDockWidget;
    int shows{}, paints{}, nativeShows{}, badShows{}, badPaints{}, badFrame{};
    bool observe = true;
    bool menuOpened{}, menuExited{};
    HWND menuOwner{};
    static LRESULT CALLBACK observeMenu(HWND window, UINT message, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR context) {
        auto *panel = reinterpret_cast<Panel *>(context);
        if (message == WM_ENTERMENULOOP || message == WM_INITMENU || message == WM_INITMENUPOPUP ||
            message == WM_EXITMENULOOP)
            record(QString("menu event=%1 target=%2").arg(message).arg(window == panel->menuOwner));
        if (message == WM_INITMENUPOPUP) {
            panel->menuOpened =
                window == panel->menuOwner && HIWORD(l) && reinterpret_cast<HMENU>(w) == GetSystemMenu(window, FALSE);
            record(QString("popup system=%1 matched=%2").arg(HIWORD(l)).arg(panel->menuOpened));
        }
        if (message == WM_EXITMENULOOP && window == panel->menuOwner)
            panel->menuExited = true;
        return DefSubclassProc(window, message, w, l);
    }
    QAbstractButton *key(int n) const {
        auto *row = titleBarWidget();
        auto *l = row ? row->layout() : nullptr;
        auto *slot = l ? l->itemAt(n) : nullptr;
        return slot ? qobject_cast<QAbstractButton *>(slot->widget()) : nullptr;
    }
    bool ready() const {
        auto *old = findChild<QAbstractButton *>("qt_dockwidget_closebutton", Qt::FindDirectChildrenOnly);
        auto *red = key(0);
        return old && old->isHidden() && !old->isEnabled() && red && !red->isHidden() && red->isEnabled() &&
               (!isFloating() || windowFlags().testFlag(Qt::FramelessWindowHint));
    }
    void state(QString reason) {
        auto *host = qobject_cast<QMainWindow *>(parentWidget());
        auto *close = findChild<QAbstractButton *>("qt_dockwidget_closebutton", Qt::FindDirectChildrenOnly);
        record(QString("%1 %2 float=%3 hidden=%4 visible=%5 inArea=%6 closeHidden=%7 slot=%8 ready=%9")
                   .arg(objectName(), reason)
                   .arg(isFloating())
                   .arg(isHidden())
                   .arg(isVisible())
                   .arg(host && host->dockWidgetArea(this) != Qt::NoDockWidgetArea)
                   .arg(close && close->isHidden())
                   .arg(bool(titleBarWidget()))
                   .arg(ready()));
    }
    bool event(QEvent *e) override {
        if (observe) {
            switch (e->type()) {
            case QEvent::Polish:
                state("polish");
                record(QString("flags=%1 normalizedExtra=%2")
                           .arg(quint32(windowFlags()), 0, 16)
                           .arg(quint32(windowFlags() ^ (Qt::Tool | Qt::CustomizeWindowHint | Qt::WindowTitleHint |
                                                         Qt::WindowCloseButtonHint)),
                                0, 16));
                break;
            case QEvent::ParentChange:
                state("parent");
                break;
            case QEvent::WinIdChange:
                state("hwnd");
                break;
            case QEvent::Show:
                ++shows;
                badShows += !ready();
                state("show");
                break;
            case QEvent::Hide:
                state("hide");
                break;
            case QEvent::Paint:
                if (!paints++)
                    state("firstPaint");
                badPaints +=
                    !ready() || !key(0)->isVisible() || 
                    key(0)->x() != (features().testFlag(QDockWidget::DockWidgetVerticalTitleBar) ? 0 : 8) ||
                    titleBarWidget()->childAt(key(0)->mapTo(titleBarWidget(), key(0)->rect().center())) != key(0);
                break;
            default:
                break;
            }
        }
        return QDockWidget::event(e);
    }
    bool nativeEvent(const QByteArray &kind, void *raw, qintptr *result) override {
        const auto *m = static_cast<const MSG *>(raw);
        if (observe && isFloating() && m) {
            const bool show = m->message == WM_SHOWWINDOW && m->wParam;
            if (show)
                ++nativeShows;
            if (show || (m->message == WM_STYLECHANGED && IsWindowVisible(m->hwnd)) || m->message == WM_NCPAINT ||
                m->message == WM_PAINT) {
                auto style = GetWindowLongPtrW(m->hwnd, GWL_STYLE);
                bool caption = (style & WS_CAPTION) == WS_CAPTION;
                if (show || caption)
                    record(QString("%1 native=%2 caption=%3").arg(objectName()).arg(m->message).arg(caption));
                if (caption && (show || IsWindowVisible(m->hwnd)))
                    ++badFrame;
            }
        }
        return QDockWidget::nativeEvent(kind, raw, result);
    }
    bool check() {
        record(QString("%1 shows=%2 paints=%3 nativeShows=%4 badShows=%5 badPaints=%6 badFrame=%7")
                   .arg(objectName())
                   .arg(shows)
                   .arg(paints)
                   .arg(nativeShows)
                   .arg(badShows)
                   .arg(badPaints)
                   .arg(badFrame));
        HWND native = reinterpret_cast<HWND>(internalWinId());
        auto menu = GetSystemMenu(native, FALSE);
        auto style = GetWindowLongPtrW(native, GWL_STYLE);
        record(QString("%1 system=%2 menu=%3 close=%4 move=%5 size=%6")
                   .arg(objectName())
                   .arg(!!(style & WS_SYSMENU))
                   .arg(bool(menu))
                   .arg(menu && GetMenuState(menu, SC_CLOSE, MF_BYCOMMAND) != UINT(-1))
                   .arg(menu && GetMenuState(menu, SC_MOVE, MF_BYCOMMAND) != UINT(-1))
                   .arg(menu && GetMenuState(menu, SC_SIZE, MF_BYCOMMAND) != UINT(-1)));
        TITLEBARINFOEX info{};
        info.cbSize = sizeof(info);
        SendMessageW(native, WM_GETTITLEBARINFOEX, 0, reinterpret_cast<LPARAM>(&info));
        auto &bounds = info.rgrect[5];
        auto hit = IsRectEmpty(&bounds)
                       ? HTNOWHERE
                       : SendMessageW(native, WM_NCHITTEST, 0,
                                      MAKELPARAM((bounds.left + bounds.right) / 2, (bounds.top + bounds.bottom) / 2));
        TITLEBARINFO title{sizeof(TITLEBARINFO)};
        bool obtained = GetTitleBarInfo(native, &title);
        constexpr auto off = STATE_SYSTEM_INVISIBLE | STATE_SYSTEM_OFFSCREEN | STATE_SYSTEM_UNAVAILABLE;
        IAccessible *access = nullptr;
        auto hr =
            AccessibleObjectFromWindow(native, OBJID_TITLEBAR, IID_IAccessible, reinterpret_cast<void **>(&access));
        long states[2]{-1, -1};
        if (SUCCEEDED(hr) && access) {
            for (int n = 0; n < 2; ++n) {
                VARIANT child{}, out{};
                child.vt = VT_I4;
                child.lVal = n ? 5 : CHILDID_SELF;
                if (SUCCEEDED(access->get_accState(child, &out)) && out.vt == VT_I4)
                    states[n] = out.lVal;
                VariantClear(&out);
            }
            access->Release();
        }
        bool oldOff = hit != HTCLOSE && (style & WS_CAPTION) != WS_CAPTION &&
                      ((info.rgstate[0] | info.rgstate[5]) & off || IsRectEmpty(&bounds)) && obtained &&
                      ((title.rgstate[0] | title.rgstate[5]) & off) &&
                      (FAILED(hr) || (states[0] != -1 && (states[0] & off)) || (states[1] != -1 && (states[1] & off)));
        record(QString("%1 oldCloseOff=%2 hit=%3 ex=%4/%5 title=%6/%7 msaa=%8/%9")
                   .arg(objectName())
                   .arg(oldOff)
                   .arg(hit)
                   .arg(info.rgstate[0])
                   .arg(info.rgstate[5])
                   .arg(title.rgstate[0])
                   .arg(title.rgstate[5])
                   .arg(states[0])
                   .arg(states[1]));
        return oldOff && (style & WS_SYSMENU) && menu && GetMenuState(menu, SC_CLOSE, MF_BYCOMMAND) != UINT(-1) &&
               GetMenuState(menu, SC_MOVE, MF_BYCOMMAND) != UINT(-1) &&
               GetMenuState(menu, SC_SIZE, MF_BYCOMMAND) != UINT(-1) && shows == 1 && nativeShows == 1 && paints &&
               !badShows && !badPaints && !badFrame && isVisible() && isFloating() && ready();
    }
};
} // namespace

int main(int argc, char **argv) {
    wchar_t name[128]{};
    if (!GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()), UOI_NAME, name, sizeof name, nullptr) ||
        !std::wstring_view(name).starts_with(styler::StartupTestDesktopPrefix))
        return 9;
    QApplication app(argc, argv);
    trace.setFileName(qEnvironmentVariable("WC_FLOAT_EVIDENCE"));
    if (!trace.open(QFile::NewOnly | QFile::WriteOnly))
        return 8;
    auto library = GetModuleHandleW(L"WindowChangerMdi.dll");
    wchar_t loaded[32768]{};
    if (!library || !GetModuleFileNameW(library, loaded, 32768) ||
        QFileInfo(QString::fromWCharArray(loaded)) !=
            QFileInfo(qEnvironmentVariable("QT_PLUGIN_PATH") + "/generic/WindowChangerMdi.dll"))
        return 14;
    record(QString("loaded %1").arg(QString::fromWCharArray(loaded)));
    QMainWindow main;
    main.setCentralWidget(new QWidget);
    main.resize(800, 550);
    auto setup = [&](QString name, bool hide) {
        auto *p = new Panel(name, &main);
        p->setObjectName(name);
        p->setWidget(new QLineEdit("keep"));
        main.addDockWidget(Qt::LeftDockWidgetArea, p);
        if (hide)
            p->hide();
        p->state("beforeFloat");
        p->setFloating(true);
        p->state("afterFloat");
        return p;
    };
    auto *hidden = setup("hidden", true);
    auto *initial = setup("initial", false);
    auto *vertical = new Panel("Vertical", &main);
    vertical->setObjectName("vertical");
    vertical->setWidget(new QWidget);
    vertical->setFeatures(vertical->features() | QDockWidget::DockWidgetVerticalTitleBar);
    vertical->setLayoutDirection(Qt::RightToLeft);
    main.addDockWidget(Qt::RightDockWidgetArea, vertical);
    vertical->hide();
    vertical->setFloating(true);
    vertical->resize(280, 360);
    auto *custom = new QDockWidget("Application title", &main);
    custom->setWidget(new QWidget);
    auto *own = new QToolButton;
    custom->setTitleBarWidget(own);
    main.addDockWidget(Qt::RightDockWidgetArea, custom);
    auto *special = new QDockWidget("Other flags", &main);
    special->setWidget(new QWidget);
    main.addDockWidget(Qt::LeftDockWidgetArea, special);
    special->hide();
    special->setFloating(true);
    special->setWindowFlag(Qt::WindowStaysOnTopHint);
    auto specialFlags = special->windowFlags();
    auto saved = [] {
        QMainWindow source;
        QDockWidget original("Restored", &source);
        original.setObjectName("restored");
        original.setWidget(new QWidget);
        source.addDockWidget(Qt::RightDockWidgetArea, &original);
        original.hide();
        original.setFloating(true);
        return source.saveState();
    }();
    QMainWindow other;
    other.resize(560, 360);
    auto *restored = new Panel("Restored", &other);
    restored->setObjectName("restored");
    restored->setWidget(new QLineEdit("restore me"));
    other.addDockWidget(Qt::LeftDockWidgetArea, restored);
    if (!other.restoreState(saved) || !restored->isFloating())
        return 10;
    other.show();
    restored->show();
    main.show();
    special->show();
    vertical->show();
    hidden->show();
    initial->show();
    QTimer::singleShot(250, &app, [&] {
        if (special->windowFlags() != specialFlags || special->titleBarWidget() || custom->titleBarWidget() != own)
            return app.exit(7);
        record("PASS host title and extra flags unchanged");
        const bool h = hidden->check(), i = initial->check();
        auto native = reinterpret_cast<HWND>(special->internalWinId());
        record(QString("stock extra flags system=%1 menu=%2")
                   .arg(bool(GetWindowLongPtrW(native, GWL_STYLE) & WS_SYSMENU))
                   .arg(bool(GetSystemMenu(native, FALSE))));
        bool startsVertical =
            vertical->check() && vertical->titleBarWidget()->geometry().right() < vertical->widget()->x() &&
            vertical->key(0)->y() == 0 && vertical->key(2) && vertical->key(2)->y() > vertical->key(0)->height();
        record(QString("vertical first show left=%1").arg(startsVertical));
        const bool all = restored->check() && h && i && startsVertical;
        auto hwnd = reinterpret_cast<HWND>(hidden->internalWinId());
        if (!SetWindowSubclass(reinterpret_cast<HWND>(main.internalWinId()), Panel::observeMenu, 1,
                               reinterpret_cast<DWORD_PTR>(hidden)))
            return app.exit(13);
        auto observe = [&](HWND target) {
            hidden->menuOwner = target;
            hidden->menuOpened = hidden->menuExited = false;
            SetActiveWindow(target);
            record(QString("tool active=%1 adapted=%2").arg(GetActiveWindow() == target).arg(target == hwnd));
            if (!SetWindowSubclass(target, Panel::observeMenu, 1, reinterpret_cast<DWORD_PTR>(hidden)))
                return false;
            const auto timeout = SetTimer(nullptr, 0, 100, [](HWND, UINT, UINT_PTR id, DWORD) {
                KillTimer(nullptr, id);
                GUITHREADINFO gui{sizeof(GUITHREADINFO)};
                GetGUIThreadInfo(GetCurrentThreadId(), &gui);
                record(QString("menu active=%1 ownerActive=%2")
                           .arg(bool(gui.flags & GUI_SYSTEMMENUMODE))
                           .arg(gui.hwndMenuOwner == gui.hwndActive));
                EndMenu();
            });
            SendMessageW(target, WM_SYSCOMMAND, SC_KEYMENU, VK_SPACE);
            KillTimer(nullptr, timeout);
            QCoreApplication::processEvents();
            RemoveWindowSubclass(target, Panel::observeMenu, 1);
            record(QString("native keyboard menu opened=%1 exited=%2").arg(hidden->menuOpened).arg(hidden->menuExited));
            return hidden->menuOpened && hidden->menuExited;
        };
        const bool stockOpened = observe(native);
        const bool toolOpened = observe(hwnd);
        RemoveWindowSubclass(reinterpret_cast<HWND>(main.internalWinId()), Panel::observeMenu, 1);
        if (!all)
            return app.exit(1);
        if (!stockOpened || !toolOpened)
            return app.exit(11);
        auto menu = GetSystemMenu(hwnd, FALSE);
        EnableMenuItem(menu, SC_CLOSE, MF_BYCOMMAND | MF_GRAYED);
        hidden->key(0)->click();
        if (!hidden->isVisible())
            return app.exit(12);
        EnableMenuItem(menu, SC_CLOSE, MF_BYCOMMAND | MF_ENABLED);
        record("PASS disabled original close respected");
        auto features = hidden->features();
        hidden->setFeatures(features & ~QDockWidget::DockWidgetClosable);
        if (!hidden->key(0) || !hidden->key(0)->isHidden() || (GetWindowLongPtrW(hwnd, GWL_STYLE) & WS_SYSMENU) ||
            !hidden->key(2) || !hidden->key(2)->isVisible())
            return app.exit(15);
        hidden->setFeatures(features);
        if (!hidden->ready() || !(GetWindowLongPtrW(hwnd, GWL_STYLE) & WS_SYSMENU) || hidden->shows != 1 ||
            hidden->nativeShows != 1 || hidden->badFrame || hidden->badPaints ||
            hwnd != reinterpret_cast<HWND>(hidden->internalWinId()))
            return app.exit(16);
        record("PASS close capability withdrawn and restored on same visible HWND");
        hidden->observe = initial->observe = false;
        auto *row = hidden->titleBarWidget();
        auto *control = hidden->key(2);
        if (!control || !control->isVisible() || !control->isEnabled())
            return app.exit(2);
        control->click();
        if (hidden->isFloating() || !hidden->ready() || hidden->titleBarWidget() != row)
            return app.exit(3);
        control->click();
        if (!hidden->isFloating() || !hidden->ready() || hidden->titleBarWidget() != row ||
            !(GetWindowLongPtrW(reinterpret_cast<HWND>(hidden->internalWinId()), GWL_STYLE) & WS_SYSMENU))
            return app.exit(4);
        hidden->key(0)->click();
        if (!hidden->isHidden() || hidden->toggleViewAction()->isChecked())
            return app.exit(5);
        hidden->toggleViewAction()->trigger();
        QTimer::singleShot(120, &app, [&, row] {
            if (hidden->titleBarWidget() != row || !hidden->ready() || !hidden->isVisible() || !initial->ready() ||
                qobject_cast<QLineEdit *>(hidden->widget())->text() != "keep")
                return app.exit(6);
            record("PASS original docking command, float, close, view action and same body");
            app.exit(0);
        });
    });
    return app.exec();
}
