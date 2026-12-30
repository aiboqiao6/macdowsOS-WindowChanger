#include "adapter-api.h"
#include "research/qt-title-inventory/main-frame-check.h"
#ifdef STYLER_TEST_SESSION
#include "host-client.h"
#include <thread>
#include <commctrl.h>
#endif
#include <functional>
#include "tests/controller/qt-first-show.h"
#include "startup-bridge/api.h"
#include "startup-bridge/local-thread.h"
#include "startup-hook.h"
#include "window-rules.h"
#include <QEventLoop>
#include <QAbstractNativeEventFilter>
#include <QPointer>
#include <QTimer>
#include <algorithm>
#include <array>
#include <iostream>
#include <memory>
#include <new>
#include <type_traits>
#include <QApplication>
#include <QBackingStore>
#include <QWindow>
#include <QWidget>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QMouseEvent>
#include <QKeyEvent>
#include <QMainWindow>
#include <QDialog>
#include <QMenuBar>
#include <QMenu>
#include <QMdiArea>
#include <QMdiSubWindow>
#include <QCloseEvent>
#include <QStyleOptionTitleBar>
#include <QDockWidget>
#include <QToolBar>
#include <QTabBar>
#include <QSplitter>
#include <QStackedWidget>
#include <QScrollArea>
#include <QToolBox>
#include <QGroupBox>
#include <QTabWidget>
#include <QFile>
#include <QWinEventNotifier>
#include <QPushButton>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QStyleFactory>
#include <QProxyStyle>
#include <QLabel>

#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
using NativeEventResult = long;
constexpr UINT_PTR WidgetsAdapterId = styler::Qt5WidgetsAdapter;
#else
using NativeEventResult = qintptr;
constexpr UINT_PTR WidgetsAdapterId = styler::Qt6WidgetsAdapter;
#endif

// Ordinary application layouts. Styling is loaded later by the external host.
namespace {
void PaintCount(HWND window) {
    SetPropW(window, styler::SamplePaintProperty,
             reinterpret_cast<HANDLE>(reinterpret_cast<UINT_PTR>(GetPropW(window, styler::SamplePaintProperty)) + 1));
}
class Browser : public QWidget {
  public:
    explicit Browser(QWidget *owner = nullptr, Qt::WindowType type = Qt::Window)
        : QWidget(owner, type == Qt::Dialog ? Qt::Dialog : Qt::Widget) {
        setWindowTitle("Qt Widgets / original tab row");
        auto flags = type | Qt::FramelessWindowHint | Qt::WindowSystemMenuHint | Qt::WindowCloseButtonHint;
        if (!owner)
            flags |= Qt::WindowMinMaxButtonsHint;
        setWindowFlags(flags);
        resize(820, 500);
        setStyleSheet("QWidget { background: #f6f5f3; color: #30343b; font: 14px 'Segoe UI'; } QTabBar::tab { padding: "
                      "10px 28px; background: #e1e3e8; border: 0; } QTabBar::tab:selected { background: #ffffff; } "
                      "QLineEdit { background: white; padding: 10px; border: 1px solid #d9dce2; border-radius: 8px; } "
                      "QPushButton { border: 0; padding: 8px 12px; }");
        auto *layout = new QVBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(0);
        layout->addWidget(BuildTitleRow());
        auto *address = new QLineEdit("https://example.local/research");
        address->setObjectName("addressField");
        layout->addWidget(address);
        auto *body = new QLabel("Qt Widgets\n\nOriginal tabs and editable address field\n\nResize this window — the "
                                "layout belongs to this process.");
        body->setAlignment(Qt::AlignCenter);
        layout->addWidget(body, 1);
    }

    void ExpectTitlePaint() {
        recordedFirstPaint_ = false;
        RemovePropW(reinterpret_cast<HWND>(winId()), styler::SamplePaintStateProperty);
    }

    UINT_PTR FirstTitlePaint() {
        if (!recordedFirstPaint_) {
            QEventLoop observation;
            waitingForPaint_ = &observation;
            QTimer::singleShot(2000, &observation, &QEventLoop::quit);
            observation.exec();
            waitingForPaint_ = nullptr;
        }
        return reinterpret_cast<UINT_PTR>(GetPropW(reinterpret_cast<HWND>(winId()), styler::SamplePaintStateProperty));
    }

  private:
    QEventLoop *waitingForPaint_{};
    int menuClicks_{};
    unsigned titleActions_{};
    bool recordedFirstPaint_{};
    void RecordFirstTitlePaint() {
        if (!recordedFirstPaint_) {
            recordedFirstPaint_ = true;
            auto *header = layout()->menuBar();
            if (!header)
                header = findChild<QWidget *>("windowTitleBar", Qt::FindDirectChildrenOnly);
            auto *lights =
                header ? header->findChild<QWidget *>("macdowsInjectedLights", Qt::FindDirectChildrenOnly) : nullptr;
            auto *first = lights && lights->layout() && lights->layout()->count()
                              ? lights->layout()->itemAt(0)->widget()
                              : nullptr;
            const bool laidOut = lights && lights->isVisible() && lights->width() > 0 &&
                                 header->x() == contentsRect().left() + (layout()->indexOf(header) >= 0
                                                                           ? layout()->contentsMargins().left() : 0) &&
                                 lights->x() == header->contentsRect().left() &&
                                 first && first->isVisible() &&
                                 first->mapTo(this, QPoint{}).x() == 8;
            if (!laidOut && first)
                std::cout << "first paint: header=" << header->x() << " widget=" << contentsRect().left()
                          << " layout=" << layout()->contentsMargins().left() << " lights=" << lights->x()
                          << " inner=" << lights->layout()->contentsMargins().left()
                          << " key=" << first->mapTo(this, QPoint{}).x() << std::endl;
            bool originalsSuppressed = header != nullptr;
            for (const char *name : {"closeButton", "minimizeButton", "maximizeButton"}) {
                auto *button = header ? header->findChild<QPushButton *>(QLatin1String(name)) : nullptr;
                const bool expected = !parentWidget() || QLatin1String(name) == QLatin1String("closeButton");
                originalsSuppressed &= expected ? button && button->isHidden() && !button->isEnabled() : !button;
            }
            if (auto *restore = header ? header->findChild<QPushButton *>("windowRestoreButton") : nullptr) {
                originalsSuppressed &= restore->isHidden() && !restore->isEnabled() && lights &&
                                       lights->layout()->count() == 3 &&
                                       lights->layout()->itemAt(2)->widget()->isVisible();
            }
            UINT_PTR paintState = laidOut && originalsSuppressed ? 2 : 3;
            if (!(windowFlags() & Qt::FramelessWindowHint)) {
                const auto nativeStyle = GetWindowLongPtrW(reinterpret_cast<HWND>(winId()), GWL_STYLE);
                paintState = !lights && (nativeStyle & WS_CAPTION) == WS_CAPTION ? 4 : 3;
            }
            SetPropW(reinterpret_cast<HWND>(winId()), styler::SamplePaintStateProperty,
                     reinterpret_cast<HANDLE>(paintState));
            if (waitingForPaint_)
                waitingForPaint_->quit();
        }
    }

    QWidget *BuildTitleRow() {
        auto *header = new QWidget;
        header->setObjectName("windowTitleBar");
        header->setFixedHeight(40);
        auto *row = new QHBoxLayout(header);
        row->setContentsMargins(0, 0, 0, 0);
        row->setSpacing(0);
        auto *tabs = new QTabBar;
        tabs->installEventFilter(this);
        tabs->addTab("Home");
        tabs->addTab("Research");
        tabs->addTab("Downloads");
        tabs->setExpanding(false);
        row->addWidget(tabs, 1);
        auto *menu = new QPushButton("Menu");
        menu->setObjectName("fixtureMenuButton");
        row->addWidget(menu);
        connect(menu, &QPushButton::clicked, this, [this] { ++menuClicks_; });
        const char *names[]{"minimizeButton", "maximizeButton", "closeButton"};
        const QString labels[]{QStringLiteral("−"), QStringLiteral("□"), QStringLiteral("×")};
        for (int i = parentWidget() ? 2 : 0; i < 3; ++i) {
            auto *button = new QPushButton(labels[i]);
            button->setObjectName(names[i]);
            button->setFixedWidth(40);
            row->addWidget(button);
            connect(button, &QPushButton::clicked, this, [this, i] {
                if (i == 0) {
                    titleActions_ |= 1;
                    showMinimized();
                } else if (i == 1) {
                    titleActions_ |= isMaximized() ? 4 : 2;
                    if (isMaximized())
                        showNormal();
                    else
                        showMaximized();
                } else
                    close();
            });
        }
        return header;
    }

  protected:
    bool eventFilter(QObject *watched, QEvent *event) override {
        if (event->type() == QEvent::Paint)
            RecordFirstTitlePaint();
        return QWidget::eventFilter(watched, event);
    }

    bool nativeEvent(const QByteArray &type, void *event, NativeEventResult *result) override {
        const auto &msg = *static_cast<const MSG *>(event);
        static const UINT geometry = RegisterWindowMessageW(L"Macdows.Test.TitleGeometry.v1");
        if (msg.message == geometry) {
            auto *header = findChild<QWidget *>("windowTitleBar", Qt::FindDirectChildrenOnly);
            auto *lights = header ? header->findChild<QWidget *>("macdowsInjectedLights") : nullptr;
            auto *tabs = header ? header->findChild<QTabBar *>() : nullptr;
            *result = -1;
            if (!lights || !lights->isVisible())
                return true;
            const auto scale = [this](int n) { return qRound(n * devicePixelRatioF()); };
            switch (static_cast<styler::Metric>(msg.wParam)) {
            case styler::Metric::InlineLeft:
                *result = scale(lights->mapTo(this, QPoint{}).x());
                break;
            case styler::Metric::InlineTop:
                *result = scale(lights->mapTo(this, QPoint{}).y());
                break;
            case styler::Metric::InlineTabsLeft:
                if (tabs)
                    *result = scale(tabs->mapTo(this, QPoint{}).x());
                break;
            case styler::Metric::InlineTabIndex:
                if (tabs)
                    *result = tabs->currentIndex();
                break;
            case styler::Metric::ButtonCenterX:
            case styler::Metric::ButtonCenterY:
                if (msg.lParam >= 0 && msg.lParam < 3 && lights->layout() && msg.lParam < lights->layout()->count()) {
                    auto *button = lights->layout()->itemAt(static_cast<int>(msg.lParam))->widget();
                    if (button) {
                        auto center = button->mapTo(this, button->rect().center());
                        POINT point{scale(center.x()), scale(center.y())};
                        ClientToScreen(msg.hwnd, &point);
                        *result = static_cast<styler::Metric>(msg.wParam) == styler::Metric::ButtonCenterX ? point.x
                                                                                                           : point.y;
                    }
                }
                break;
            default:
                break;
            }
            return true;
        }
        if (msg.message == WM_WINDOWPOSCHANGING && msg.lParam &&
            (reinterpret_cast<const WINDOWPOS *>(msg.lParam)->flags & SWP_SHOWWINDOW) &&
            !GetPropW(msg.hwnd, styler::SampleShowStateProperty)) {
            const auto lease = GetPropW(msg.hwnd, styler::OwnerProperty);
            const auto request = GetPropW(msg.hwnd, styler::RequestProperty);
            const auto reply = GetPropW(msg.hwnd, styler::ResultProperty);
#ifdef STYLER_TEST_HOOK_NAME
            if (GetModuleHandleW(STYLER_TEST_HOOK_NAME))
                SetPropW(msg.hwnd, qt_fixture::ModuleAtShow, reinterpret_cast<HANDLE>(1));
#endif
            if (request)
                SetPropW(msg.hwnd, qt_fixture::RequestAtShow, request);
            if (reply)
                SetPropW(msg.hwnd, qt_fixture::ReplyAtShow, reply);
            SetPropW(msg.hwnd, styler::SampleShowStateProperty, reinterpret_cast<HANDLE>(UINT_PTR(lease ? 2 : 3)));
        }
        if (msg.message >= 0xc000 && msg.message == styler::ApplyMessage() && msg.lParam == styler::Version &&
            !GetPropW(msg.hwnd, qt_fixture::ApplyPhase)) {
            const UINT_PTR phase = recordedFirstPaint_ ? 3 : IsWindowVisible(msg.hwnd) ? 2 : 1;
            if (const auto reply = GetPropW(msg.hwnd, styler::ResultProperty))
                SetPropW(msg.hwnd, qt_fixture::ApplyReply, reply);
            SetPropW(msg.hwnd, qt_fixture::ApplyPhase, reinterpret_cast<HANDLE>(phase));
        }
        if (msg.message == WM_APP + 66) {
            const auto refreshMode = reinterpret_cast<MSG *>(event)->wParam;
            auto *header = layout()->itemAt(0)->widget();
            if (refreshMode == 3) {
                header->show();
                *result = 1;
                return true;
            }
            if (refreshMode == 2)
                header->hide();
            for (auto *button : findChildren<QPushButton *>()) {
                button->show();
                button->setEnabled(true);
            }
            *result = 1;
            return true;
        }
        if (reinterpret_cast<MSG *>(event)->message == WM_APP + 67) {
            int enabled{};
            for (auto *button : findChildren<QPushButton *>())
                enabled += button->objectName() != "fixtureMenuButton" && button->isEnabled();
            *result = enabled;
            return true;
        }
        if (reinterpret_cast<MSG *>(event)->message == WM_APP + 68) {
            delete layout()->itemAt(0)->widget();
            auto *header = BuildTitleRow();
            static_cast<QVBoxLayout *>(layout())->insertWidget(0, header);
            header->show();
            *result = 1;
            return true;
        }
        if (reinterpret_cast<MSG *>(event)->message == WM_APP + 69) {
            auto *button = findChild<QPushButton *>("fixtureMenuButton");
            if (button && button->isVisible() && button->isEnabled())
                button->click();
            *result = menuClicks_;
            return true;
        }
        if (reinterpret_cast<MSG *>(event)->message == WM_APP + 70) {
            setLayoutDirection(reinterpret_cast<MSG *>(event)->wParam ? Qt::RightToLeft : Qt::LeftToRight);
            *result = 1;
            return true;
        }
        if (msg.message == WM_APP + 82) {
            auto *owned = new Browser(this, msg.wParam ? Qt::Dialog : Qt::Window);
            owned->setAttribute(Qt::WA_DeleteOnClose);
            owned->setWindowTitle("Qt Widgets / owned title");
            if (msg.wParam)
                owned->setWindowModality(Qt::WindowModal);
            owned->show();
            *result = static_cast<qintptr>(owned->winId());
            return true;
        }
        if (msg.message == WM_APP + 75 || msg.message == WM_APP + 83) {
            auto *owned = new Browser(this);
            owned->setAttribute(Qt::WA_DeleteOnClose);
            owned->setWindowTitle("Qt Widgets / deferred original title");
            owned->layout()->itemAt(0)->widget()->setObjectName("waitingTitleBar");
            if (msg.message == WM_APP + 75)
                owned->show();
            *result = static_cast<qintptr>(owned->winId());
            return true;
        }
        if (reinterpret_cast<MSG *>(event)->message == WM_APP + 76) {
            layout()->itemAt(0)->widget()->setObjectName("windowTitleBar");
            hide();
            recordedFirstPaint_ = false;
            RemovePropW(reinterpret_cast<HWND>(winId()), styler::SamplePaintStateProperty);
            *result = 1;
            return true;
        }
        if (reinterpret_cast<MSG *>(event)->message == WM_APP + 77) {
            show();
            *result = 1;
            return true;
        }
        if (reinterpret_cast<MSG *>(event)->message == WM_APP + 78) {
            const bool frameless = reinterpret_cast<MSG *>(event)->wParam != 0;
            setWindowFlag(Qt::FramelessWindowHint, frameless);
            QWidget *header = layout()->itemAt(0)->widget();
            for (auto *button : header->findChildren<QPushButton *>())
                if (button->objectName() != "fixtureMenuButton")
                    button->setVisible(frameless);
            recordedFirstPaint_ = false;
            RemovePropW(reinterpret_cast<HWND>(winId()), styler::SamplePaintStateProperty);
            show();
            *result = static_cast<qintptr>(winId());
            return true;
        }
        if (reinterpret_cast<MSG *>(event)->message == WM_APP + 80) {
            auto *button = findChild<QPushButton *>("maximizeButton");
            if (button)
                button->setEnabled(reinterpret_cast<MSG *>(event)->wParam != 0);
            *result = button ? 1 : 0;
            return true;
        }
        if (reinterpret_cast<MSG *>(event)->message == WM_APP + 81) {
            *result = titleActions_ | (isMaximized() ? 8 : 0);
            return true;
        }
        if (reinterpret_cast<MSG *>(event)->message == WM_PAINT)
            PaintCount(reinterpret_cast<HWND>(winId()));
        return QWidget::nativeEvent(type, event, result);
    }
};

// Some title bars swap two distinct actions on every window state change.
class SplitCaptionBrowser final : public Browser {
  public:
    QWidget *header = findChild<QWidget *>("windowTitleBar");
    QPushButton *maximize = header->findChild<QPushButton *>("maximizeButton");
    QPushButton *restore = new QPushButton("Restore");
    unsigned maximizes{}, restores{};
    SplitCaptionBrowser() {
        restore->setObjectName("windowRestoreButton");
        header->layout()->addWidget(restore);
        restore->hide();
        disconnect(maximize, &QPushButton::clicked, this, nullptr);
        connect(maximize, &QPushButton::clicked, this, [this] {
            ++maximizes;
            showMaximized();
        });
        connect(restore, &QPushButton::clicked, this, [this] {
            ++restores;
            showNormal();
        });
    }

    bool CheckPaint() {
        findChild<QTabBar *>()->update();
        return FirstTitlePaint() == 2;
    }

  protected:
    void changeEvent(QEvent *event) override {
        Browser::changeEvent(event);
        if (event->type() == QEvent::WindowStateChange) {
            maximize->setVisible(!isMaximized());
            restore->setVisible(isMaximized());
        }
    }
};

bool AttachFixture(const QString &path, QWidget &owner, QWidget &window) {
    using namespace styler;
    const auto module = LoadLibraryW(path.toStdWString().c_str());
    const auto attach =
        module ? reinterpret_cast<AdapterAttachV1>(GetProcAddress(module, "MacdowsTitleLayoutAttachV1")) : nullptr;
    AdapterContextV1 context;
    context.window = reinterpret_cast<HWND>(window.winId());
    context.owner = reinterpret_cast<HWND>(owner.winId());
    context.adapterId = WidgetsAdapterId;
    if (!attach) {
        std::cerr << "Fixture adapter load failed, Win32=" << GetLastError() << std::endl;
        return false;
    }
    const DWORD result = attach(&context);
    if (result != ERROR_SUCCESS && result != ERROR_NOT_SUPPORTED)
        std::cerr << "Fixture attach failed, Win32=" << result << std::endl;
    return result == ERROR_SUCCESS;
}

bool DetachFixture(QWidget &owner, QWidget &window) {
    return SendMessageW(reinterpret_cast<HWND>(window.winId()), styler::DetachMessage(),
                        static_cast<WPARAM>(owner.winId()), 0) == styler::Acknowledged;
}

// Exercise the registered Widgets module without Qt's optional generic plugin.
// The native title belongs to the frame. Only its document children are eligible.
int CheckMdiSession(const QString &path, bool wrapped = false, const QString &empty = {}) {
    std::cout << "Qt headers=" << QT_VERSION_STR << " runtime=" << qVersion() << " nested=" << wrapped << std::endl;
    using namespace styler;
    struct Editor final : QLineEdit {
        int closes{};
        void closeEvent(QCloseEvent *event) override {
            ++closes;
            event->ignore();
        }
    };
    struct Observe final : QObject {
        int first{-1};
        bool eventFilter(QObject *target, QEvent *event) override {
            if (first < 0 && event->type() == QEvent::Paint) {
                auto *doc = static_cast<QMdiSubWindow *>(target);
                auto *row = doc->layout()->menuBar();
                first = row && row->isVisible() && row->layout() && row->layout()->count() >= 3 &&
                        doc->testAttribute(Qt::WA_LayoutOnEntireRect);
            }
            return false;
        }
    };
    const auto settle = [] {
        QCoreApplication::processEvents();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QCoreApplication::processEvents();
    };
    auto verify = [](bool ok, const char *label) {
        std::cout << (ok ? "PASS " : "FAIL ") << label << std::endl;
        return ok;
    };
    auto button = [](QWidget *row, int i) -> QAbstractButton * {
        if (!row || !row->isVisible() || !row->layout() || row->layout()->count() <= i)
            return nullptr;
        return qobject_cast<QAbstractButton *>(row->layout()->itemAt(i)->widget());
    };
    QWidget owner;
    QMainWindow host;
    host.resize(900, 540);
    auto *area = new QMdiArea;
    QWidget *root = area;
    QSplitter *split = nullptr;
    QStackedWidget *pages = nullptr;
    QHBoxLayout *body = nullptr;
    QLineEdit *filter = nullptr;
    QMdiSubWindow *secondary = nullptr, *privateDoc = nullptr;
    QTabWidget *tabsAtStart = nullptr;
    const bool lateCenter = empty == "--late-center";
    const bool home = empty == "--home-tab";
    const bool delayedLayout = empty.startsWith("--start-late-");
    const bool groupStart = empty == "--start-group" || empty == "--start-late-group";
    const bool frameStart = empty == "--start-frame" || empty == "--start-late-frame";
    const bool customLayout = empty == "--start-custom" || empty == "--start-late-custom";
    const bool gridStart = customLayout || empty == "--start-grid" || groupStart || frameStart || delayedLayout;
    QGroupBox *group = nullptr;
    const bool stackStart = empty == "--start-stack";
    const bool splitStart = empty == "--start-split";
    const bool tabsStart = empty == "--start-tabs";
    const bool scrollStart = empty == "--start-scroll";
    const bool toolStart = empty == "--start-toolbox";
    QScrollArea *scroll = nullptr;
    QToolBox *tools = nullptr;
    const bool businessStart = gridStart || stackStart || splitStart || tabsStart || scrollStart || toolStart;
    QGridLayout *grid = nullptr;
    QLayout *workspaceLayout = nullptr;
    QPointer<QPushButton> start;
    int started{};
    if (empty == "--empty-tabs" || home)
        root = tabsAtStart = new QTabWidget;
    if (home) {
        start = new QPushButton("Open document");
        QObject::connect(start.data(), &QPushButton::clicked, &host, [&] { ++started; });
        tabsAtStart->addTab(start, "Home");
    }
    if (businessStart) {
        start = new QPushButton("Open document");
        QObject::connect(start.data(), &QPushButton::clicked, &host, [&] { ++started; });
        if (scrollStart) {
            root = scroll = new QScrollArea;
            scroll->setWidgetResizable(true);
            scroll->setWidget(start);
        } else if (toolStart) {
            root = tools = new QToolBox;
            tools->addItem(start, "Open");
        } else if (gridStart) {
            if (groupStart) {
                root = group = new QGroupBox("Documents");
                group->setCheckable(true);
            } else if (frameStart)
                root = new QFrame;
            else
                root = new QWidget;
            grid = delayedLayout || customLayout ? new QGridLayout : new QGridLayout(root);
            if (customLayout) {
                // This layout is neither a QBoxLayout nor a QGridLayout.
                class WorkspaceLayout final : public QLayout {
                    QLayout *body;

                  public:
                    explicit WorkspaceLayout(QGridLayout *grid) : body(grid) {
                        addChildLayout(grid);
                    }
                    void addItem(QLayoutItem *item) override {
                        body->addItem(item);
                    }
                    int count() const override {
                        return body ? 1 : 0;
                    }
                    QLayoutItem *itemAt(int i) const override {
                        return i == 0 ? body : nullptr;
                    }
                    QLayoutItem *takeAt(int i) override {
                        auto *item = itemAt(i);
                        if (item) {
                            body->setParent(nullptr);
                            body = nullptr;
                        }
                        return item;
                    }
                    QSize sizeHint() const override {
                        return body ? body->sizeHint() : QSize();
                    }
                    void setGeometry(const QRect &rect) override {
                        QLayout::setGeometry(rect);
                        if (body)
                            body->setGeometry(contentsRect());
                    }
                };
                workspaceLayout = new WorkspaceLayout(grid);
                if (!delayedLayout)
                    root->setLayout(workspaceLayout);
            }
            filter = new QLineEdit("Business filter");
            grid->addWidget(filter, 0, 0);
            grid->addWidget(start, 0, 1);
        } else if (splitStart) {
            root = split = new QSplitter;
            // A button alone limits the entire splitter to one control's
            // height before the first document has been inserted.
            auto *page = new QWidget;
            auto *column = new QVBoxLayout(page);
            filter = new QLineEdit("Business filter");
            column->addWidget(filter);
            column->addWidget(start);
            column->addStretch();
            split->addWidget(page);
        } else if (tabsStart) {
            root = tabsAtStart = new QTabWidget;
            tabsAtStart->addTab(start, "Open");
            tabsAtStart->addTab(new QLabel("History"), "History");
        } else {
            root = pages = new QStackedWidget;
            pages->addWidget(start);
        }
    }
    if (empty == "--empty-stack")
        root = pages = new QStackedWidget;
    if (empty == "--empty-split")
        root = split = new QSplitter;
    if (wrapped) {
        root = new QWidget;
        auto *column = new QVBoxLayout(root);
        filter = new QLineEdit("Find in workspace");
        column->addWidget(filter);
        body = new QHBoxLayout;
        column->addLayout(body);
        split = new QSplitter;
        body->addWidget(split);
        pages = new QStackedWidget;
        pages->addWidget(area);
        pages->addWidget(new QLabel("Other page"));
        split->addWidget(pages);
        auto *second = new QMdiArea;
        auto *tabs = new QTabWidget;
        tabs->addTab(second, "Review");
        tabs->addTab(new QLabel("History"), "History");
        split->addWidget(tabs);
        secondary = second->addSubWindow(new Editor);
        secondary->show();
        // A separate embedded main window owns its own menu and documents.
        auto *unrelated = new QMainWindow;
        auto *privateArea = new QMdiArea;
        unrelated->setCentralWidget(privateArea);
        privateDoc = privateArea->addSubWindow(new Editor);
        privateDoc->show();
        pages->addWidget(unrelated);
    }
    // An application may show a blank page before installing its content
    // layout. Keep the public page registered throughout both insertions.
    auto *contentPage = root;
    if (empty == "--start-late-tabs") {
        auto *container = new QTabWidget;
        container->addTab(contentPage, "Documents");
        container->addTab(new QLabel("History"), "History");
        root = container;
    } else if (empty == "--start-late-stack") {
        auto *container = new QStackedWidget;
        container->addWidget(contentPage);
        root = container;
    } else if (empty == "--start-late-split") {
        auto *container = new QSplitter;
        container->addWidget(contentPage);
        container->addWidget(new QLabel("Summary"));
        root = container;
    } else if (empty == "--start-late-scroll") {
        auto *container = new QScrollArea;
        container->setWidgetResizable(true);
        container->setWidget(contentPage);
        root = container;
    } else if (empty == "--start-late-toolbox") {
        auto *container = new QToolBox;
        container->addItem(contentPage, "Documents");
        root = container;
    }
    if (!lateCenter)
        host.setCentralWidget(root);
    if (delayedLayout && frameStart) {
        area->setParent(root);
        area->hide();
    }
    auto *editor = new Editor;
    editor->setText("Saved text");
    auto *doc = area->addSubWindow(editor);
    doc->resize(460, 260);
    doc->show();
    Observe first;
    doc->installEventFilter(&first);
    auto *menu = doc->systemMenu();
    const auto actions = menu->actions();
    auto *style = doc->style();
    const auto controller = reinterpret_cast<HWND>(owner.winId());
    const auto window = reinterpret_cast<HWND>(host.winId());
    auto *module = LoadLibraryW(path.toStdWString().c_str());
    auto probe =
        module ? reinterpret_cast<AdapterProbeV1>(GetProcAddress(module, "MacdowsTitleLayoutProbeV1")) : nullptr;
    AdapterContextV1 ctx;
    ctx.window = window;
    ctx.owner = controller;
    ctx.adapterId = WidgetsAdapterId;
    if (!probe || !SetPropW(controller, HostParentProperty, controller) ||
        !SetPropW(window, AdapterProperty, reinterpret_cast<HANDLE>(WidgetsAdapterId)))
        return 2;
    if (!verify(probe(&ctx) == ERROR_NOT_SUPPORTED && !AttachFixture(path, owner, host) &&
                    !GetPropW(window, OwnerProperty) && !doc->layout()->menuBar(),
                "per-window rules leave children alone"))
        return 3;
    if (!SetPropW(controller, AutomaticDialogsProperty, controller))
        return 4;
    QAction *earlyAction = nullptr;
    if (lateCenter || home) {
        const DWORD expected = home ? ERROR_SUCCESS : ERROR_NOT_SUPPORTED;
        if (!verify(!host.menuWidget() && probe(&ctx) == expected && !host.menuWidget() &&
                        !GetPropW(window, OwnerProperty),
                    "probe never creates a menu or takes ownership"))
            return 34;
        auto *original = host.menuBar();
        if (!verify(probe(&ctx) == expected && !GetPropW(window, OwnerProperty),
                    "empty menu does not change central layout eligibility"))
            return 35;
        earlyAction = original->addAction("Inspect");
        if (lateCenter) {
            auto *plain = new QPushButton("Ordinary content");
            host.setCentralWidget(plain);
            if (!verify(probe(&ctx) == ERROR_NOT_SUPPORTED && host.takeCentralWidget() == plain &&
                            !GetPropW(window, OwnerProperty),
                        "plain central content not claimed by menu"))
                return 40;
            delete plain;
        }
    }
    if (!verify(probe(&ctx) == ERROR_SUCCESS && !GetPropW(window, OwnerProperty) && !doc->layout()->menuBar() &&
                    doc->style() == style,
                "read-only automatic document probe"))
        return 4;
    if (!verify(AttachFixture(path, owner, host) && IsOriginalTitlePending(window) &&
                    !GetPropW(window, InlineProperty) && GetPropW(window, OwnerProperty) == controller,
                "child session leaves system title unclaimed"))
        return 5;
    host.show();
    settle();
    if (!empty.isEmpty()) {
        std::cout << "initial workspace " << empty.toStdString() << std::endl;
        if (!verify(first.first < 0 && !doc->layout()->menuBar() && doc->style() == style &&
                        IsOriginalTitlePending(window) && !GetPropW(window, InlineProperty),
                    "waiting for documents keeps the native frame and detached document unchanged"))
            return 30;
        if (home) {
            start->click();
            if (!verify(started == 1 && start->isVisible() && tabsAtStart->currentWidget() == start,
                        "initial business tab remains usable"))
                return 36;
        }
        if (delayedLayout) {
            if (!frameStart) {
                area->setParent(contentPage);
                area->hide();
                settle();
            }
            if (!verify(!contentPage->layout() && !doc->layout()->menuBar() && doc->style() == style,
                        "an unmanaged child is not a document workspace"))
                return 48;
            contentPage->setLayout(customLayout ? workspaceLayout : grid);
            start->show();
            filter->show();
        }
        if (businessStart) {
            start->click();
            if (filter)
                filter->selectAll();
            if (!verify(started == 1 && start->isVisible() && !host.menuWidget() && host.centralWidget() == root &&
                            (GetWindowLongPtrW(window, GWL_STYLE) & WS_CAPTION) == WS_CAPTION,
                        "business content stays live without a menu or a new frame title"))
                return 41;
        }
        auto populate = [&] {
            if (scroll) {
                scroll->takeWidget();
                scroll->setWidget(area);
            } else if (tools) {
                tools->addItem(area, "Workspace");
                tools->setCurrentWidget(area);
            } else if (gridStart)
                grid->addWidget(area, 1, 0, 1, 2);
            else if (stackStart) {
                pages->addWidget(area);
                pages->setCurrentWidget(area);
            } else if (lateCenter)
                host.setCentralWidget(area);
            else if (tabsAtStart) {
                tabsAtStart->addTab(area, "Workspace");
                tabsAtStart->setCurrentWidget(area);
            } else if (pages)
                pages->addWidget(area);
            else
                split->addWidget(area);
            area->show();
            area->grab();
            if (splitStart) {
                auto *title = doc->layout()->menuBar();
                std::cout << "split members=" << split->count() << " index=" << split->indexOf(area)
                          << " area=" << area->width() << 'x' << area->height()
                          << " viewport=" << area->viewport()->width() << 'x' << area->viewport()->height()
                          << " document=" << doc->isVisible() << " first=" << first.first << " title=" << bool(title)
                          << " shown=" << (title && title->isVisible()) << std::endl;
            }
        };
        populate();
        if (!verify(first.first == 1 && button(doc->layout()->menuBar(), 0),
                    "first area acquired on synchronous draw before posted events"))
            return 31;
        if (lateCenter) {
            if (!verify(host.takeCentralWidget() == area && !host.centralWidget(),
                        "frame returns to no central widget"))
                return 37;
        } else if (scroll) {
            if (!verify(scroll->takeWidget() == area && !doc->layout()->menuBar(),
                        "takeWidget immediately hands back document title"))
                return 43;
            scroll->setWidget(start);
        } else if (tools) {
            tools->removeItem(tools->indexOf(area));
            if (!verify(!doc->layout()->menuBar() && tools->currentWidget() == start,
                        "removed tool page returns to its original title"))
                return 44;
        } else if (gridStart) {
            grid->removeWidget(area);
            area->hide();
        } else if (tabsAtStart) {
            tabsAtStart->removeTab(tabsAtStart->indexOf(area));
            if (tabsStart)
                tabsAtStart->setCurrentWidget(start);
        } else if (pages)
            pages->removeWidget(area);
        else
            area->setParent(nullptr);
        settle();
        if (!verify(!doc->layout()->menuBar() && doc->style() == style &&
                        !doc->testAttribute(Qt::WA_LayoutOnEntireRect),
                    "last area removed, original document returned"))
            return 32;
        if (home) {
            if (!start || !start->isVisible())
                return 38;
            start->click();
            if (!verify(started == 2 && tabsAtStart->currentWidget() == start,
                        "business tab retained after workspace removal"))
                return 39;
        }
        if (businessStart) {
            start->click();
            if (!verify(started == 2 && start->isVisible() && !host.menuWidget() &&
                            (scroll       ? scroll->widget() == start && !area->parentWidget()
                             : tools      ? tools->count() == 1 && tools->currentWidget() == start
                             : splitStart ? !area->parentWidget()
                             : tabsStart  ? tabsAtStart->count() == 2
                                          : area->parentWidget() == contentPage) &&
                            (!filter || filter->selectedText() == "Business filter"),
                        "layout removal keeps the business action, selection and page structure"))
                return 42;
        }
        first.first = -1;
        populate();
        if (!verify(first.first == 1 && button(doc->layout()->menuBar(), 0),
                    "central container acquires a reinserted area on the first draw"))
            return 33;
        settle();
    }
    auto *row = doc->layout()->menuBar();
    auto *close = button(row, 0);
    auto *maximize = button(row, 2);
    if (!verify(first.first == 1 && close && maximize && close->isEnabled() && close->isVisible() &&
                    close->x() < maximize->x() && host.centralWidget() == root &&
                    (GetWindowLongPtrW(window, GWL_STYLE) & WS_CAPTION) == WS_CAPTION,
                "first paint has original document slot and left lights"))
        return 6;
    QStyleOptionTitleBar options;
    options.initFrom(doc);
    options.titleBarFlags = doc->windowFlags();
    options.subControls = QStyle::SC_All;
    if (!verify(doc->style()
                        ->subControlRect(QStyle::CC_TitleBar, &options, QStyle::SC_TitleBarCloseButton, doc)
                        .isEmpty() &&
                    doc->systemMenu() == menu && menu->actions() == actions,
                "stock close has no hit region, same commands"))
        return 7;
    if (empty == "--start-late-stack") {
        auto *stack = qobject_cast<QStackedWidget *>(root);
        auto *blank = new QFrame;
        stack->addWidget(blank);
        stack->setCurrentWidget(blank);
        // No event loop between revealing the empty page and painting
        // its new workspace. The first frame already needs its controls.
        auto *extra = new QMdiArea;
        auto *added = extra->addSubWindow(new Editor);
        Observe observed;
        added->installEventFilter(&observed);
        added->show();
        auto *layout = new QVBoxLayout(blank);
        layout->addWidget(extra);
        extra->show();
        extra->grab();
        if (!verify(observed.first == 1 && button(added->layout()->menuBar(), 0),
                    "new blank stack page takes its first document without posted events"))
            return 49;
        stack->removeWidget(blank);
        settle();
        if (!verify(stack->currentWidget() == contentPage && !added->layout()->menuBar() &&
                        button(doc->layout()->menuBar(), 0) == close,
                    "unregistered page releases its title and the original page retains its controls"))
            return 50;
        delete blank;
    }
    if (group) {
        QPointer<QAbstractButton> red(close);
        auto pointer = [&](QEvent::Type type) {
            if (!red)
                return;
            const QPoint local = red->rect().center();
            QMouseEvent event(type, local, red->mapTo(&host, local), red->mapToGlobal(local),
                              type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                              type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, Qt::NoModifier);
            QCoreApplication::sendEvent(red, &event);
        };
        pointer(QEvent::MouseButtonPress);
        if (!verify(red && red->isDown(), "group press starts on the document"))
            return 45;
        group->setChecked(false);
        if (!verify(red && !red->isEnabled() && !start->isEnabled(), "group disables document and action"))
            return 46;
        group->setChecked(true);
        pointer(QEvent::MouseMove);
        pointer(QEvent::MouseButtonRelease);
        if (!verify(red && !red->isDown() && red->isEnabled() && start->isEnabled() && !editor->closes,
                    "group reactivation rejects stale release"))
            return 47;
    }
    // Some installed frames publish their menu after showing the area.
    auto *bar = host.menuBar();
    auto *business = earlyAction ? earlyAction : bar->addAction("Inspect");
    int calls{};
    QObject::connect(business, &QAction::triggered, &host, [&] { ++calls; });
    settle();
    editor->selectAll();
    business->trigger();
    close->click();
    if (!verify(calls == 1 && editor->closes == 1 && doc->isVisible() && editor->selectedText() == "Saved text",
                "original menu, selection and close veto"))
        return 8;
    maximize->click();
    settle();
    auto *old = doc->maximizedButtonsWidget();
    auto *restore = button(bar->cornerWidget(Qt::TopLeftCorner), 2);
    if (!verify(doc->isMaximized() && old && old->isHidden() && !old->isEnabled() && restore &&
                    bar->actions().contains(business),
                "maximized menu hides and disables original controls"))
        return 9;
    restore->click();
    settle();
    if (!verify(!doc->isMaximized() && button(doc->layout()->menuBar(), 0), "original document restored"))
        return 10;
    struct NestedDetach final : QObject {
        HWND frame{}, owner{};
        LRESULT result{};
        QMdiArea *area{};
        QPointer<QMdiSubWindow> opened;
        Observe paint;
        bool eventFilter(QObject *, QEvent *event) override {
            if (event->type() == QEvent::StyleChange && !result) {
                result = SendMessageW(frame, styler::DetachMessage(), reinterpret_cast<WPARAM>(owner), 0);
                // A style callback may open and draw another document before
                // the original style change returns to the GUI event loop.
                opened = area->addSubWindow(new Editor);
                opened->installEventFilter(&paint);
                opened->show();
                opened->grab();
            }
            return false;
        }
    } nested;
    nested.area = area;
    nested.frame = window;
    nested.owner = controller;
    auto *late = area->addSubWindow(new Editor);
    late->installEventFilter(&nested);
    Observe next;
    late->installEventFilter(&next);
    late->show();
    settle();
    if (!verify(next.first == 1 && button(late->layout()->menuBar(), 0), "new document before first paint"))
        return 11;
    late->removeEventFilter(&nested);
    if (!verify(nested.result == TransitionBusy && GetPropW(window, OwnerProperty) == controller,
                "nested detach during a style update deferred"))
        return 17;
    if (!verify(nested.opened && nested.paint.first == 1 && button(nested.opened->layout()->menuBar(), 0),
                "document opened inside style callback has lights on first draw"))
        return 20;
    delete nested.opened.data();
    area->removeSubWindow(late);
    settle();
    if (!verify(!late->layout()->menuBar() && !late->testAttribute(Qt::WA_LayoutOnEntireRect),
                "removed document returned to Qt"))
        return 12;
    delete late;
    auto *custom = area->addSubWindow(new Editor);
    auto *commands = new QMenu(custom);
    auto *action = commands->addAction("Close");
    QObject::connect(action, &QAction::triggered, &host, [&] { ++calls; });
    custom->setSystemMenu(commands);
    custom->show();
    settle();
    action->trigger();
    if (!verify(!custom->layout()->menuBar() && calls == 2 && custom->systemMenu() == commands &&
                    !custom->testAttribute(Qt::WA_LayoutOnEntireRect),
                "custom document command retained"))
        return 13;
    if (wrapped) {
        auto *sibling = button(secondary->layout()->menuBar(), 0);
        if (!verify(sibling && sibling != button(doc->layout()->menuBar(), 0) && !privateDoc->layout()->menuBar(),
                    "independent split areas keep separate controls, embedded main window excluded"))
            return 21;
        sibling->click();
        if (!verify(static_cast<Editor *>(secondary->widget())->closes == 1 && editor->closes == 1,
                    "sibling close veto routed only to its own document"))
            return 22;
        auto *prior = doc->layout()->menuBar();
        pages->setCurrentIndex(2);
        settle();
        if (!verify(!privateDoc->layout()->menuBar() && !privateDoc->testAttribute(Qt::WA_LayoutOnEntireRect),
                    "embedded main window keeps its own system commands on show"))
            return 23;
        pages->setCurrentWidget(area);
        settle();
        if (!verify(prior == doc->layout()->menuBar() && button(prior, 0) && filter->text() == "Find in workspace",
                    "stack switch keeps the same title and adjacent editor"))
            return 24;
        auto *extra = new QMdiArea;
        auto *added = extra->addSubWindow(new Editor);
        Observe observed;
        added->installEventFilter(&observed);
        added->show();
        body->addWidget(extra);
        extra->show();
        extra->grab();
        if (!verify(observed.first == 1 && button(added->layout()->menuBar(), 0),
                    "area added to an existing layout acquired before synchronous draw"))
            return 25;
        body->removeWidget(extra);
        settle();
        if (!verify(extra->parentWidget() == root && !added->layout()->menuBar() &&
                        !added->testAttribute(Qt::WA_LayoutOnEntireRect) && button(doc->layout()->menuBar(), 0),
                    "layout removal hands back just the removed area"))
            return 26;
        extra->hide();
        observed.first = -1;
        body->addWidget(extra);
        extra->show();
        extra->grab();
        if (!verify(observed.first == 1 && button(added->layout()->menuBar(), 0),
                    "reinserted area acquired without a parent change"))
            return 27;
        delete extra;
        settle();
        body->removeWidget(split);
        settle();
        if (!verify(split->parentWidget() == root && !doc->layout()->menuBar() && !secondary->layout()->menuBar(),
                    "removed splitter returns both areas while keeping its parent"))
            return 30;
        split->hide();
        first.first = -1;
        body->addWidget(split);
        split->show();
        split->grab();
        if (!verify(first.first == 1 && button(doc->layout()->menuBar(), 0) &&
                        button(secondary->layout()->menuBar(), 0),
                    "same splitter resumes both titles before synchronous draw"))
            return 31;
        auto *removed = split->replaceWidget(0, new QLabel("Replacement"));
        settle();
        if (!verify(removed == pages && !doc->layout()->menuBar() && doc->style() == style &&
                        button(secondary->layout()->menuBar(), 0),
                    "moving a container returns its subtree without disturbing the other pane"))
            return 28;
        auto *placeholder = split->replaceWidget(0, pages);
        delete placeholder;
        pages->show();
        settle();
        if (!verify(button(doc->layout()->menuBar(), 0) && button(secondary->layout()->menuBar(), 0),
                    "restored container reacquires descendants"))
            return 29;
    }
    auto *central = host.takeCentralWidget();
    settle();
    if (!verify(central == root && !doc->layout()->menuBar() && doc->style() == style &&
                    (!secondary || !secondary->layout()->menuBar()),
                "central area transfer releases document title"))
        return 18;
    host.setCentralWidget(root);
    root->show();
    settle();
    if (!verify(button(doc->layout()->menuBar(), 0), "returned central area rebinds original document"))
        return 19;
    area->setActiveSubWindow(doc);
    doc->showMaximized();
    settle();
    if (!verify(button(bar->cornerWidget(Qt::TopLeftCorner), 0) && DetachFixture(owner, host),
                "detach while maximized"))
        return 14;
    settle();
    old = doc->maximizedButtonsWidget();
    if (!verify(old && old->isVisible() && old->isEnabled() && bar->cornerWidget(Qt::TopRightCorner) == old &&
                    bar->cornerWidget(Qt::TopLeftCorner) == doc->maximizedSystemMenuIconWidget() &&
                    !GetPropW(window, OwnerProperty) && !GetPropW(window, OwnerLeaseProperty) &&
                    !GetPropW(window, InlineProperty) && !GetPropW(window, chrome::OriginalTitleProperty),
                "original menu corners and controller metadata restored"))
        return 15;
    doc->showNormal();
    auto *after = area->addSubWindow(new Editor);
    after->show();
    settle();
    business->trigger();
    if (!verify(!after->layout()->menuBar() && !doc->layout()->menuBar() && doc->style() == style &&
                    !doc->testAttribute(Qt::WA_LayoutOnEntireRect) && editor->text() == "Saved text" &&
                    (!secondary ||
                     (!secondary->layout()->menuBar() && !secondary->testAttribute(Qt::WA_LayoutOnEntireRect))) &&
                    menu == doc->systemMenu() && menu->actions() == actions && calls == 3,
                "no observer after detach"))
        return 16;
    return 0;
}

// No probe, module loading or attach call. Exercise the controller's real
// discovery path with a nested central workspace, then create a dock.
int CheckNestedDesktop(bool late, bool lateCenter, bool businessStart) {
    using namespace styler;
    const auto folder = qEnvironmentVariable("WC_DOCK_CHECK");
    const auto pid = DWORD(qEnvironmentVariableIntValue("WC_DOCK_PID"));
    if (folder.isEmpty() || !pid)
        return 2;
    QFile log(folder + "/layout.log");
    if (!log.open(QFile::WriteOnly | QFile::NewOnly))
        return 3;
    auto write = [&](QByteArray line) {
        log.write(line + '\n');
        log.flush();
    };
    auto verify = [&](bool ok, const char *item) {
        write(QByteArray(ok ? "PASS " : "FAIL ") + item);
        return ok;
    };
    write(QByteArray("Qt headers=") + QT_VERSION_STR + " runtime=" + qVersion());
    struct First final : QObject {
        int valid{-1};
        bool eventFilter(QObject *obj, QEvent *event) override {
            if (valid < 0 && event->type() == QEvent::Paint) {
                auto *doc = static_cast<QMdiSubWindow *>(obj);
                auto *row = doc->layout()->menuBar();
                auto *layout = row ? row->layout() : nullptr;
                auto *red = layout && layout->count() >= 3 ? layout->itemAt(0)->widget() : nullptr;
                valid = red && red->width() == 20 && red->isVisible() && red->isEnabled() &&
                        red->x() == layout->contentsMargins().left() &&
                        red->x() == doc->contentsMargins().left() + 8 && doc->testAttribute(Qt::WA_LayoutOnEntireRect);
            }
            return false;
        }
    } first;
    struct Main final : QMainWindow {
        int vetoes{}, commands{};
        HMENU source{}, popup{};
        bool painted{}, firstTitle{};
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
        bool platformTitleVisible() const {
            // The platform companion is enumerated under this HWND.
            bool visible = false;
            EnumChildWindows(
                reinterpret_cast<HWND>(internalWinId()),
                [](HWND h, LPARAM result) -> BOOL {
                    wchar_t name[64]{};
                    if (IsWindowVisible(h) && GetClassNameW(h, name, 64) && !wcscmp(name, L"_q_titlebar"))
                        *reinterpret_cast<bool *>(result) = true;
                    return TRUE;
                },
                LPARAM(&visible));
            return visible;
        }
#endif
        bool ready() const {
            auto h = reinterpret_cast<HWND>(internalWinId());
            if (!QtMainFrameReady(h, source ? 2 : 0))
                return false;
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
            if (windowFlags().testFlag(Qt::ExpandedClientAreaHint) && platformTitleVisible())
                return false;
#endif
            if (!source)
                return true;
            auto displayed = GetMenu(h);
            return displayed != source && GetMenuItemCount(source) == 2 && GetSubMenu(source, 0) == popup &&
                   GetSubMenu(displayed, 4) == popup && (GetMenuState(displayed, 4, MF_BYPOSITION) & MF_MENUBREAK) &&
                   GetMenuItemID(source, 1) == 431 && GetMenuItemID(displayed, 5) == 431;
        }
        bool nativeEvent(const QByteArray &type, void *event, NativeEventResult *result) override {
            const auto &msg = *static_cast<MSG *>(event);
            if (source && msg.message == WM_MENUCOMMAND && msg.wParam == 1 && HMENU(msg.lParam) == source) {
                ++commands;
                *result = 0;
                return true;
            }
            return QMainWindow::nativeEvent(type, event, result);
        }
        bool event(QEvent *ev) override {
            if (ev->type() == QEvent::Close) {
                ev->ignore();
                ++vetoes;
                return true;
            }
            if (!painted && ev->type() == QEvent::Paint) {
                painted = true;
                firstTitle = ready();
            }
            return QMainWindow::event(ev);
        }
    } host;
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
    const bool expanded = qEnvironmentVariableIsSet("WC_TEST_QT_EXPANDED");
    if (expanded)
        host.setWindowFlags(host.windowFlags() | Qt::ExpandedClientAreaHint | Qt::NoTitleBarBackgroundHint);
#endif
    host.resize(900, 550);
    auto *tabs = new QTabWidget;
    auto *page = new QWidget;
    auto *grid = new QGridLayout(page);
    auto *area = new QMdiArea;
    auto *filter = new QLineEdit("Workspace filter");
    grid->addWidget(filter, 0, 0);
    grid->addWidget(area, 1, 0);
    auto insertPages = [&] {
        tabs->addTab(page, "Documents");
        tabs->addTab(new QLabel("History"), "History");
    };
    if (!late)
        insertPages();
    QPointer<QWidget> business;
    QGridLayout *layout = nullptr;
    QPointer<QPushButton> launch;
    int launches = 0;
    if (businessStart) {
        business = new QWidget;
        layout = new QGridLayout(business);
        launch = new QPushButton("Launch");
        QObject::connect(launch.data(), &QAbstractButton::clicked, &host, [&] { ++launches; });
        layout->addWidget(launch, 0, 0);
        host.setCentralWidget(business);
    } else if (!lateCenter)
        host.setCentralWidget(tabs);
    const bool bare = lateCenter && qEnvironmentVariableIsSet("WC_TEST_QT_BARE_FRAME");
    QMenuBar *menu = nullptr;
    QAction *action = nullptr;
    int called = 0;
    auto addMenu = [&] {
        menu = host.menuBar();
        action = menu->addAction("Inspect");
        QObject::connect(action, &QAction::triggered, [&] { ++called; });
    };
    if (!bare)
        addMenu();
    auto *editor = new QLineEdit("Original document");
    auto *doc = area->addSubWindow(editor);
    auto *system = doc->systemMenu();
    auto *style = doc->style();
    doc->installEventFilter(&first);
    doc->show();
    if (!late && !lateCenter && !businessStart && qEnvironmentVariableIsSet("WC_TEST_QT_HMENU")) {
        host.popup = CreatePopupMenu();
        host.source = CreateMenu();
        if (!AppendMenuW(host.popup, MF_STRING, 430, L"Details") ||
            !AppendMenuW(host.source, MF_POPUP, UINT_PTR(host.popup), L"&View") ||
            !AppendMenuW(host.source, MF_STRING, 431, L"&Inspect") ||
            !SetMenu(reinterpret_cast<HWND>(host.winId()), host.source))
            return 33;
    }
    host.show();
    auto settle = [] {
        QEventLoop loop;
        QTimer::singleShot(160, &loop, &QEventLoop::quit);
        loop.exec();
    };
    settle();
    const auto frame = reinterpret_cast<HWND>(host.internalWinId());
    const auto owner = static_cast<HWND>(GetPropW(frame, OwnerProperty));
    const auto controller = static_cast<HWND>(GetPropW(owner, HostParentProperty));
    DWORD ownerPid{};
    if (controller)
        GetWindowThreadProcessId(controller, &ownerPid);
    if (businessStart) {
        launch->click();
        if (!verify(launches == 1 && launch->isVisible() && host.centralWidget() == business && ownerPid == pid &&
                        host.ready() && first.valid == -1 && !doc->layout()->menuBar() && host.menuWidget() == menu,
                    "business grid and menu remain available before the first document"))
            return 17;
        layout->addWidget(tabs, 1, 0);
        tabs->show();
        tabs->grab();
        launch->click();
        if (!verify(first.valid == 1 && launches == 2 && launch->isVisible() && menu->actions().contains(action),
                    "prebuilt nested documents acquired before grid insertion paints"))
            return 18;
        settle();
    }
    if (lateCenter) {
        if (!verify(!host.centralWidget() && ownerPid == pid && host.ready() && first.valid == -1 &&
                        !doc->layout()->menuBar() && (bare ? !host.menuWidget() : menu->actions().contains(action)),
                    bare ? "empty main window keeps its title without creating a menu"
                         : "menu available before central widget exists"))
            return 15;
        host.setCentralWidget(tabs);
        tabs->show();
        tabs->grab();
        if (!verify(first.valid == 1 && host.centralWidget() == tabs,
                    "nested workspace ready on first synchronous draw"))
            return 16;
        if (bare) {
            if (!verify(!host.menuWidget(), "document insertion did not create a menu"))
                return 38;
            addMenu();
            SendMessageW(frame, WM_THEMECHANGED, 0, 0);
        }
        settle();
    }
    if (late) {
        if (!verify(tabs->count() == 0 && ownerPid == pid && host.ready() && first.valid == -1 &&
                        !doc->layout()->menuBar() && host.firstTitle,
                    "main title ready before the first page"))
            return 12;
        auto *start = new QPushButton("Start");
        int starts{};
        QObject::connect(start, &QAbstractButton::clicked, [&] { ++starts; });
        tabs->addTab(start, "Home");
        start->click();
        settle();
        if (!verify(starts == 1 && tabs->currentWidget() == start && start->isVisible() && start->isEnabled() &&
                        !doc->layout()->menuBar() && host.ready(),
                    "business page alone remains usable and unmodified"))
            return 13;
        tabs->removeTab(0);
        delete start;
        settle();
        insertPages();
        page->grab();
        if (!verify(first.valid == 1, "first draw of delayed workspace after removing the only page"))
            return 14;
        settle();
    }
    write("first=" + QByteArray::number(first.valid) +
          " adapter=" + QByteArray::number(qulonglong(reinterpret_cast<UINT_PTR>(GetPropW(frame, AdapterProperty)))));
    if (!verify(ownerPid == pid && host.ready() &&
                    reinterpret_cast<UINT_PTR>(GetPropW(frame, AdapterProperty)) == WidgetsAdapterId &&
                    !GetModuleHandleW(L"WindowChangerMdi.dll") && host.firstTitle,
                "main title at first paint and document session share the Qt adapter"))
        return 4;
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
    auto expandedReady = [&](bool transparent) {
        auto *win = host.windowHandle();
        return win && host.windowFlags().testFlag(Qt::ExpandedClientAreaHint) &&
               !win->flags().testFlag(Qt::ExpandedClientAreaHint) &&
               win->flags().testFlag(Qt::NoTitleBarBackgroundHint) == transparent &&
               win->safeAreaMargins().top() == 0 && menu->isVisible() && menu->y() == 0 && host.ready();
    };
    if (expanded) {
        if (!verify(expandedReady(true), "Qt withdraws its expanded caption, Qt menu starts the client"))
            return 40;
        host.windowHandle()->setFlags(host.windowFlags() & ~Qt::NoTitleBarBackgroundHint);
        if (!verify(!host.platformTitleVisible(), "secondary caption retired synchronously"))
            return 44;
        settle();
        if (!verify(expandedReady(false), "reapplied platform flags keep the expanded caption retired"))
            return 43;
        if (host.source) {
            // Refuse a conflicting native command before touching Qt's
            // companion, including during the first show of a second frame.
            Main conflict;
            conflict.setWindowFlags(host.windowFlags());
            conflict.setCentralWidget(new QLineEdit("Business input"));
            const auto other = reinterpret_cast<HWND>(conflict.winId());
            const auto own = CreateMenu();
            if (!own || !AppendMenuW(own, MF_STRING, 0xefa0, L"&Inspect") || !SetMenu(other, own))
                return 45;
            bool withdrawn = false;
            QObject::connect(conflict.windowHandle(), &QWindow::flagsChanged, &conflict, [&](Qt::WindowFlags flags) {
                if (!(flags & Qt::ExpandedClientAreaHint))
                    withdrawn = true;
            });
            conflict.show();
            settle();
            if (!verify(!withdrawn && conflict.platformTitleVisible() &&
                            conflict.windowHandle()->safeAreaMargins().top() > 0 && GetMenu(other) == own &&
                            GetMenuItemID(own, 0) == 0xefa0 && !GetPropW(other, InlineProperty) && expandedReady(false),
                        "conflicting native command leaves the second expanded window untouched"))
                return 46;
        }
    }
#endif
    QPointer<QWidget> row = doc->layout()->menuBar();
    if (!verify(first.valid == 1 && row && doc->systemMenu() == system && editor->text() == "Original document",
                "nested document acquired at first paint"))
        return 5;
    auto *panel = new QDockWidget("Properties", &host);
    panel->setWidget(new QLineEdit("Properties input"));
    host.addDockWidget(Qt::RightDockWidgetArea, panel);
    panel->show();
    settle();
    auto *close = panel->findChild<QAbstractButton *>("qt_dockwidget_closebutton", Qt::FindDirectChildrenOnly);
    auto *title = panel->titleBarWidget();
    if (!verify(title && title->isVisible() && close && !close->isEnabled() && close->isHidden(),
                "new stock panel acquired on the same controller"))
        return 6;
    tabs->setCurrentIndex(1);
    settle();
    tabs->setCurrentIndex(0);
    settle();
    action->trigger();
    if (!verify(row && doc->layout()->menuBar() == row && row->isVisible() && called == 1 &&
                    filter->text() == "Workspace filter" && panel->titleBarWidget() == title,
                "switching tabs keeps the document, panel, menu and filter"))
        return 7;
    if (!late && !lateCenter && !businessStart) {
        if (host.source) {
            auto original = host.source;
            auto oldPopup = host.popup;
            auto next = CreateMenu();
            auto popup = CreatePopupMenu();
            MENUINFO info{sizeof(info), MIM_STYLE, MNS_NOTIFYBYPOS};
            if (!SetMenuInfo(next, &info) || !AppendMenuW(popup, MF_STRING, 432, L"Properties") ||
                !AppendMenuW(next, MF_POPUP, UINT_PTR(popup), L"&Tools") ||
                !AppendMenuW(next, MF_STRING, 431, L"&Inspect") || !SetMenu(frame, next))
                return 34;
            host.source = next;
            host.popup = popup;
            DrawMenuBar(frame);
            if (!verify(host.ready() && GetSubMenu(original, 0) == oldPopup && DestroyMenu(original),
                        "menu replacement leaves the old popup with its owner"))
                return 35;
            ModifyMenuW(next, 1, MF_BYPOSITION | MF_STRING, 431, L"Inspect &again");
            DrawMenuBar(frame);
            wchar_t label[64]{};
            GetMenuStringW(GetMenu(frame), 5, label, 64, MF_BYPOSITION);
            SendMessageW(frame, WM_MENUCOMMAND, 5, LPARAM(GetMenu(frame)));
            if (!verify(host.commands == 1 && !wcscmp(label, L"Inspect &again") && host.ready(),
                        "refreshed command reaches Qt with its original handle and index"))
                return 36;
            auto ex = GetWindowLongW(frame, GWL_EXSTYLE);
            SetWindowLongW(frame, GWL_EXSTYLE, ex | WS_EX_LAYOUTRTL);
            DrawMenuBar(frame);
            if (!verify(host.ready(), "mirrored native menu keeps lights at physical left"))
                return 37;
            SetWindowLongW(frame, GWL_EXSTYLE, ex);
            DrawMenuBar(frame);
        }
        host.setWindowTitle("Updated workspace");
        host.setLayoutDirection(Qt::RightToLeft);
        SendMessageW(frame, WM_THEMECHANGED, 0, 0);
        settle();
        if (!verify(host.ready() && menu == host.menuWidget() && menu->actions().contains(action),
                    "title, theme and mirrored workspace keep the original menu"))
            return 21;
        host.setLayoutDirection(Qt::LeftToRight);
        host.showMaximized();
        settle();
        MONITORINFO monitor{sizeof(monitor)};
        RECT bounds{};
        POINT origin{};
        if (!verify(host.ready() && GetClientRect(frame, &bounds) &&
                        GetMonitorInfoW(MonitorFromWindow(frame, MONITOR_DEFAULTTONEAREST), &monitor) &&
                        ClientToScreen(frame, &origin) && origin.y + bounds.bottom <= monitor.rcWork.bottom,
                    "maximized client stays inside the work area"))
            return 25;
        host.showNormal();
        settle();
        host.showFullScreen();
        settle();
        if (!verify(host.isFullScreen() && GetMenu(frame) == host.source &&
                        !(GetWindowLongW(frame, GWL_STYLE) & WS_CAPTION) && !GetPropW(frame, InlineProperty) &&
                        GetPropW(frame, OwnerProperty) == owner,
                    "fullscreen drops only the main row"))
            return 22;
        host.showNormal();
        settle();
        if (!verify(host.ready() && host.internalWinId() == WId(frame) && menu == host.menuWidget() &&
                        doc->systemMenu() == system && panel->titleBarWidget(),
                    "restore from fullscreen without a second caption"))
            return 23;
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
        if (expanded && !verify(expandedReady(false), "expanded title remains retired after fullscreen"))
            return 42;
#endif
        // Submit a menu selection through the same window procedure as USER32.
        SendMessageW(frame, WM_ENTERMENULOOP, 0, 0);
        SendMessageW(frame, WM_MENUSELECT, MAKEWPARAM(0xefa0, MF_MOUSESELECT), LPARAM(GetMenu(frame)));
        if (host.source)
            SendMessageW(frame, WM_MENUCOMMAND, 0, LPARAM(GetMenu(frame)));
        SendMessageW(frame, WM_MENUSELECT, MAKEWPARAM(0, 0xffff), 0);
        SendMessageW(frame, WM_EXITMENULOOP, 0, 0);
        if (!host.source)
            SendMessageW(frame, WM_COMMAND, 0xefa0, 0);
        settle();
        if (!verify(host.vetoes == 1 && host.isVisible() && doc->isVisible() && host.ready(),
                    "red dispatches to the main window and respects its veto"))
            return 24;
    }
    area->setActiveSubWindow(doc);
    doc->showMaximized();
    settle();
    auto *buttons = doc->maximizedButtonsWidget();
    if (!verify(buttons && buttons->isHidden() && !buttons->isEnabled() && menu->actions().contains(action),
                "native maximized group retired"))
        return 8;
    if (businessStart) {
        host.showFullScreen();
        settle();
        if (!verify(!GetMenu(frame) && host.isFullScreen() && GetPropW(frame, OwnerProperty) == owner,
                    "fullscreen retains the document session until controller exit"))
            return 26;
    }
    struct Dialog final : QDialog {
        using QDialog::QDialog;
        int help{}, vetoes{};
        bool painted{}, firstTitle{};
        bool nativeEvent(const QByteArray &type, void *event, NativeEventResult *result) override {
            const auto &msg = *static_cast<MSG *>(event);
            if (msg.message == WM_SYSCOMMAND && (msg.wParam & 0xfff0) == SC_CONTEXTHELP) {
                ++help;
                *result = 0;
                return true;
            }
            return QDialog::nativeEvent(type, event, result);
        }
        void closeEvent(QCloseEvent *e) override {
            ++vetoes;
            e->ignore();
        }
        void paintEvent(QPaintEvent *e) override {
            if (!painted)
                firstTitle = QtDialogFrameReady(reinterpret_cast<HWND>(internalWinId()));
            painted = true;
            QDialog::paintEvent(e);
        }
    };
    std::unique_ptr<Dialog> dialog, nestedTool;
    HWND nestedHandle{};
    HWND child{};
    QLineEdit *input{};
    if (lateCenter) {
        auto choose = [](HWND child, UINT command) {
            SendMessageW(child, WM_ENTERMENULOOP, 0, 0);
            SendMessageW(child, WM_MENUSELECT, MAKEWPARAM(command, MF_MOUSESELECT), LPARAM(GetMenu(child)));
            SendMessageW(child, WM_MENUSELECT, MAKEWPARAM(0, 0xffff), 0);
            SendMessageW(child, WM_EXITMENULOOP, 0, 0);
            SendMessageW(child, WM_COMMAND, command, 0);
        };
        Dialog tool(&host, Qt::Tool);
        tool.resize(340, 170);
        tool.setWindowTitle("Search");
        auto *toolBody = new QVBoxLayout(&tool);
        auto *find = new QPushButton("Find next");
        toolBody->addWidget(find);
        int finds{};
        QObject::connect(find, &QPushButton::clicked, &tool, [&] { ++finds; });
        tool.show();
        settle();
        const auto handle = reinterpret_cast<HWND>(tool.internalWinId());
        write("tool style=" + QByteArray::number(uint(GetWindowLongW(handle, GWL_STYLE)), 16) +
              " ex=" + QByteArray::number(uint(GetWindowLongW(handle, GWL_EXSTYLE)), 16) +
              " items=" + QByteArray::number(GetMenuItemCount(GetMenu(handle))));
        if (!verify(tool.firstTitle && QtDialogFrameReady(handle) && GetWindow(handle, GW_OWNER) == frame &&
                        (GetWindowLongW(handle, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) && IsWindowEnabled(frame),
                    "modeless tool first paint has three slots with active owner"))
            return 33;
        tool.setWindowTitle("Search again");
        SendMessageW(handle, WM_THEMECHANGED, 0, 0);
        find->click();
        choose(handle, 0xefa0);
        settle();
        if (!verify(finds == 1 && tool.vetoes == 1 && !host.vetoes && QtDialogFrameReady(handle),
                    "tool refresh preserves action and vetoable close"))
            return 34;
        tool.hide();
        tool.show();
        settle();
        if (!verify(QtDialogFrameReady(reinterpret_cast<HWND>(tool.internalWinId())) && host.ready(),
                    "tool reopens with one title and intact main window"))
            return 35;
        tool.hide();
        dialog = std::make_unique<Dialog>(&host, Qt::Dialog | Qt::WindowTitleHint | Qt::WindowSystemMenuHint |
                                                     Qt::WindowCloseButtonHint | Qt::WindowContextHelpButtonHint);
        dialog->setWindowTitle("Document settings");
        auto *body = new QVBoxLayout(dialog.get());
        input = new QLineEdit("Unsaved draft");
        body->addWidget(input);
        auto *apply = new QPushButton("Apply");
        body->addWidget(apply);
        QObject::connect(apply, &QPushButton::clicked, input, [input] { input->insert("!"); });
        dialog->open();
        settle();
        child = reinterpret_cast<HWND>(dialog->internalWinId());
        write("dialog style=" + QByteArray::number(uint(GetWindowLongW(child, GWL_STYLE)), 16) +
              " ex=" + QByteArray::number(uint(GetWindowLongW(child, GWL_EXSTYLE)), 16) +
              " flags=" + QByteArray::number(uint(dialog->windowFlags()), 16) +
              " items=" + QByteArray::number(GetMenuItemCount(GetMenu(child))));
        if (!verify(dialog->firstTitle && GetWindow(child, GW_OWNER) == frame &&
                        GetPropW(child, OwnerProperty) == owner &&
                        (GetWindowLongW(child, GWL_EXSTYLE) & WS_EX_CONTEXTHELP) && !IsWindowEnabled(frame),
                    "modal dialog first paint has red, two disabled lights, title and context help"))
            return 29;
        choose(child, 0xefa1);
        choose(child, 0xefa2);
        settle();
        if (!verify(!IsIconic(child) && !IsZoomed(child) && !dialog->vetoes && !dialog->help &&
                        QtDialogFrameReady(child), "disabled lights leave the modal dialog unchanged"))
            return 38;
        // Exercise both directions of the row-width threshold. Only the
        // fixture relaxes its layout's minimum; production respects it.
        const auto fullSize = dialog->size();
        const auto minimum = dialog->minimumSize();
        const auto constraint = body->sizeConstraint();
        body->setSizeConstraint(QLayout::SetNoConstraint);
        dialog->setMinimumSize(0, 0);
        dialog->resize(108, fullSize.height());
        settle();
        write("compact width=" + QByteArray::number(dialog->width()) +
              " items=" + QByteArray::number(GetMenuItemCount(GetMenu(child))));
        if (!verify(QtFrameReady(child, {0xefa0, 0xefa3, 0xefa4}) &&
                        !(GetMenuState(GetMenu(child), 0xefa4, MF_BYCOMMAND) & MFS_DISABLED) &&
                        dialog->height() == fullSize.height() && input->text() == "Unsaved draft",
                    "compact help row preserves height, help and draft"))
            return 39;
        dialog->resize(fullSize);
        dialog->setMinimumSize(minimum);
        body->setSizeConstraint(constraint);
        settle();
        if (!verify(QtDialogFrameReady(child) && dialog->size() == fullSize && input->text() == "Unsaved draft",
                    "wide help row restores both disabled lights without a second row"))
            return 40;
        dialog->setWindowTitle("Edited document settings");
        SendMessageW(child, WM_THEMECHANGED, 0, 0);
        choose(child, 0xefa4);
        choose(child, 0xefa0);
        input->deselect();
        input->end(false);
        apply->click();
        settle();
        write("help=" + QByteArray::number(dialog->help) + " vetoes=" + QByteArray::number(dialog->vetoes) +
              " action=" + input->text().toUtf8() + " title=" + QByteArray::number(QtDialogFrameReady(child)));
        if (!verify(dialog->help == 1 && dialog->vetoes == 1 && !host.vetoes && dialog->isVisible() &&
                        input->text() == "Unsaved draft!" && QtDialogFrameReady(child),
                    "help, veto and original action keep independent commands after refresh"))
            return 30;
        dialog->reject();
        dialog->open();
        settle();
        const auto reopened = reinterpret_cast<HWND>(dialog->internalWinId());
        write("same=" + QByteArray::number(reopened == child) + " main=" + QByteArray::number(host.ready()) +
              " child=" + QByteArray::number(QtDialogFrameReady(reopened)) +
              " style=" + QByteArray::number(uint(GetWindowLongW(reopened, GWL_STYLE)), 16) +
              " ex=" + QByteArray::number(uint(GetWindowLongW(reopened, GWL_EXSTYLE)), 16) +
              " items=" + QByteArray::number(GetMenuItemCount(GetMenu(reopened))));
        // Switching window modality can recreate the native dialog. Verify
        // the outgoing lease as well as the new first row.
        if (!verify((reopened == child || !IsWindow(child) || !GetPropW(child, OwnerProperty)) &&
                        GetPropW(reopened, OwnerProperty) == owner && GetWindow(reopened, GW_OWNER) == frame &&
                        QtDialogFrameReady(reopened) && host.ready() && input->text() == "Unsaved draft!",
                    "reopen preserves edit and a single dialog row"))
            return 31;
        child = reopened;
        // A search tool belongs to the editing control, whose window is
        // the modal dialog. The main frame must stay blocked throughout.
        nestedTool = std::make_unique<Dialog>(input, Qt::Tool);
        nestedTool->setWindowTitle("Search in settings");
        auto *searchLayout = new QVBoxLayout(nestedTool.get());
        auto *select = new QPushButton("Select all");
        searchLayout->addWidget(select);
        QObject::connect(select, &QPushButton::clicked, input, &QLineEdit::selectAll);
        nestedTool->show();
        settle();
        nestedHandle = reinterpret_cast<HWND>(nestedTool->internalWinId());
        write("nested owner=" + QByteArray::number(GetWindow(nestedHandle, GW_OWNER) == child) +
              " items=" + QByteArray::number(GetMenuItemCount(GetMenu(nestedHandle))));
        if (!verify(nestedTool->firstTitle && QtDialogFrameReady(nestedHandle) &&
                        GetWindow(nestedHandle, GW_OWNER) == child && GetPropW(nestedHandle, OwnerProperty) == owner &&
                        IsWindowEnabled(nestedHandle) && IsWindowEnabled(child) && !IsWindowEnabled(frame),
                    "tool from modal editor ready on first paint with direct native owner"))
            return 36;
        select->click();
        SendMessageW(nestedHandle, WM_THEMECHANGED, 0, 0);
        choose(nestedHandle, 0xefa0);
        settle();
        if (!verify(input->selectedText() == input->text() && nestedTool->vetoes == 1 && dialog->vetoes == 1 &&
                        !host.vetoes && QtDialogFrameReady(nestedHandle) && QtDialogFrameReady(child),
                    "nested tool action, theme and close veto remain local"))
            return 37;
    }
    auto process = OpenProcess(SYNCHRONIZE, FALSE, pid);
    auto event = OpenEventW(EVENT_MODIFY_STATE, FALSE, qEnvironmentVariable("WC_DOCK_STOP").toStdWString().c_str());
    if (!process || !event)
        return 9;
    QEventLoop wait;
    {
        QWinEventNotifier ended(process);
        QObject::connect(&ended, &QWinEventNotifier::activated, &wait, &QEventLoop::quit);
        QTimer::singleShot(6000, &wait, &QEventLoop::quit);
        if (SetEvent(event))
            wait.exec();
    }
    const bool stopped = WaitForSingleObject(process, 0) == WAIT_OBJECT_0;
    CloseHandle(process);
    CloseHandle(event);
    settle();
    if (nestedTool) {
        if (!verify(stopped && QtMainFrameReturned(nestedHandle) && !GetPropW(nestedHandle, OwnerProperty) &&
                        (GetWindowLongW(nestedHandle, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) &&
                        GetWindow(nestedHandle, GW_OWNER) == child && nestedTool->isVisible() &&
                        input->selectedText() == input->text(),
                    "nested tool returned with selection and owner intact"))
            return 38;
        nestedTool.reset();
    }
    if (dialog) {
        if (!verify(stopped && QtMainFrameReturned(child) && !GetPropW(child, OwnerProperty) &&
                        (GetWindowLongW(child, GWL_EXSTYLE) & WS_EX_CONTEXTHELP) && dialog->isVisible() &&
                        input->text() == "Unsaved draft!",
                    "visible dialog returned with help and edit intact"))
            return 32;
        dialog->reject();
        settle();
    }
    if (businessStart) {
        if (!verify(stopped && host.isFullScreen() && !(GetWindowLongW(frame, GWL_STYLE) & WS_CAPTION) &&
                        !GetMenu(frame) && !GetPropW(frame, OwnerProperty),
                    "controller exit leaves fullscreen borderless"))
            return 27;
        host.showNormal();
        settle();
        if (!verify(QtMainFrameReturned(frame, host.source), "original main title restored on leaving fullscreen"))
            return 28;
    }
    if (!verify(stopped && !GetPropW(frame, OwnerProperty) && !GetPropW(frame, AdapterProperty) &&
                    QtMainFrameReturned(frame, host.source) && !panel->titleBarWidget() && close->isEnabled() &&
                    close->isVisible() && doc->maximizedButtonsWidget() == buttons && buttons->isEnabled() &&
                    buttons->isVisible() && menu->cornerWidget(Qt::TopRightCorner) == buttons,
                "controller exit restored original panel and maximized controls"))
        return 10;
    doc->showNormal();
    settle();
    action->trigger();
    if (!verify(doc->style() == style && !doc->layout()->menuBar() && !doc->testAttribute(Qt::WA_LayoutOnEntireRect) &&
                    called == 2 && doc->systemMenu() == system && doc->widget() == editor,
                "original editor, style and menu after restore"))
        return 11;
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
    if (expanded) {
        auto *win = host.windowHandle();
        if (win)
            write("returned flags=" + QByteArray::number(unsigned(win->flags()), 16) +
                  " companion=" + QByteArray::number(host.platformTitleVisible()) + " top=" +
                  QByteArray::number(win->safeAreaMargins().top()) + " menu=" + QByteArray::number(menu->y()) +
                  " original=" + QByteArray::number(QtMainFrameReturned(frame, host.source)));
        if (!verify(win && win->flags().testFlag(Qt::ExpandedClientAreaHint) &&
                        !win->flags().testFlag(Qt::NoTitleBarBackgroundHint) && host.platformTitleVisible() &&
                        win->safeAreaMargins().top() > 0 && menu->y() >= win->safeAreaMargins().top() &&
                        frame == reinterpret_cast<HWND>(host.internalWinId()) &&
                        QtMainFrameReturned(frame, host.source),
                    "same HWND, expanded safe area and Qt menu restored"))
            return 41;
    }
#endif
    if (host.source) {
        SendMessageW(frame, WM_MENUCOMMAND, 1, LPARAM(GetMenu(frame)));
        if (!verify(host.commands == 2 && GetSubMenu(host.source, 0) == host.popup &&
                        GetMenuItemCount(host.source) == 2,
                    "latest native menu returned, original command callable"))
            return 38;
    }
    write("PASS");
    return 0;
}

// The only production component loaded here is the registered Widgets
// adapter. Probe and attach against a native frame with no document area.
enum class DockWidth {
    Default,
    Capped,
    Relaxed,
    Locked,
    Styled,
    Panel
};
int CheckStockSession(const QString &path, bool visibleStock = false, bool liveStock = false, bool compact = false,
                      DockWidth width = DockWidth::Default, bool workspace = false) {
    const bool bounded = width != DockWidth::Default;
    const bool relaxed = width == DockWidth::Relaxed;
    const bool localStyle = width == DockWidth::Styled;
    const bool locked = localStyle || width == DockWidth::Locked;
    const bool independent = width == DockWidth::Panel;
    using namespace styler;
    std::cout << "Widgets runtime " << qVersion() << std::endl;
    struct Panel final : QDockWidget {
        using QDockWidget::QDockWidget;
        int closes{}, first{-1}, hides{};
        int clipped{};
        bool checkContent{};
        bool veto{true};
        void closeEvent(QCloseEvent *e) override {
            ++closes;
            if (veto)
                e->ignore();
            else
                QDockWidget::closeEvent(e);
        }
        void hideEvent(QHideEvent *e) override {
            ++hides;
            QDockWidget::hideEvent(e);
        }
        QAbstractButton *old(const char *name = "qt_dockwidget_closebutton") const {
            return findChild<QAbstractButton *>(name, Qt::FindDirectChildrenOnly);
        }
        QAbstractButton *key(int index) const {
            auto *row = titleBarWidget();
            auto *line = row ? row->layout() : nullptr;
            if (!line || line->count() != 3)
                return nullptr;
            return qobject_cast<QAbstractButton *>(line->itemAt(index)->widget());
        }
        bool valid() const {
            auto *red = key(0);
            auto *toggle = key(2);
            auto *source = old();
            auto *originalFloat = old("qt_dockwidget_floatbutton");
            return red && red->width() == 20 && red->x() ==
                       (features().testFlag(QDockWidget::DockWidgetVerticalTitleBar) ? 0 : 8) &&
                   red->isVisible() && red->isEnabled() && toggle &&
                   toggle->isVisible() && source && !source->isEnabled() && source->isHidden() && originalFloat &&
                   originalFloat->isHidden() &&
                   titleBarWidget()->childAt(red->mapToParent(red->rect().center())) == red;
        }
        void paintEvent(QPaintEvent *e) override {
            if (first == -1)
                first = valid();
            if (checkContent && isFloating() && widget() &&
                (widget()->height() != widget()->sizeHint().height() || !rect().contains(widget()->geometry()) ||
                 (titleBarWidget() && titleBarWidget()->geometry().intersects(widget()->geometry())))) {
                ++clipped;
                std::cout << "clipped paint=" << clipped << " outer=" << height() << " content=" << widget()->height()
                          << "/" << widget()->sizeHint().height()
                          << " title=" << (titleBarWidget() ? titleBarWidget()->height() : 0)
                          << " policy=" << layout()->sizeConstraint() << std::endl;
            }
            QDockWidget::paintEvent(e);
        }
    };
    auto settle = [] {
        QCoreApplication::processEvents();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QCoreApplication::processEvents();
    };
    auto verify = [](bool ok, const char *what) {
        std::cout << (ok ? "PASS " : "FAIL ") << what << std::endl;
        return ok;
    };
    QMainWindow host, other;
    QWidget owner;
    host.resize(820, 500);
    host.setCentralWidget(new QWidget);
    auto *custom = new QDockWidget("Custom", &host);
    auto *inspect = new QPushButton("Inspect");
    custom->setWidget(new QWidget);
    custom->setTitleBarWidget(inspect);
    host.addDockWidget(Qt::LeftDockWidgetArea, custom);
    auto *menu = host.menuBar()->addAction("Inspect");
    int business{}, floats{};
    QObject::connect(inspect, &QAbstractButton::clicked, [&] { ++business; });
    QObject::connect(menu, &QAction::triggered, [&] { ++business; });
    auto *module = LoadLibraryW(path.toStdWString().c_str());
    auto probe =
        module ? reinterpret_cast<AdapterProbeV1>(GetProcAddress(module, "MacdowsTitleLayoutProbeV1")) : nullptr;
    AdapterContextV1 ctx;
    ctx.window = reinterpret_cast<HWND>(host.winId());
    ctx.owner = reinterpret_cast<HWND>(owner.winId());
    ctx.adapterId = WidgetsAdapterId;
    if (!probe || !SetPropW(ctx.owner, HostParentProperty, ctx.owner) ||
        !SetPropW(ctx.owner, AutomaticDialogsProperty, ctx.owner))
        return 2;
    if (!verify(probe(&ctx) == ERROR_NOT_SUPPORTED && custom->titleBarWidget() == inspect &&
                    !GetPropW(ctx.window, OwnerProperty),
                "custom-only native frame declined"))
        return 3;
    auto *panel = new Panel("Inspector", &host);
    QPointer<QStyle> local;
    if (localStyle) {
        local = QStyleFactory::create("Windows");
        if (!local)
            return 108;
        local->setParent(&host);
        panel->setStyle(local);
        inspect->setStyle(local);
    }
    auto *input = liveStock && !compact ? nullptr : new QLineEdit("Original editor");
    if (visibleStock && !liveStock) {
        input->setFixedWidth(240);
        // Keep the fallback case distinct from a plain fixed-width body.
        auto *customStyle = new QProxyStyle;
        customStyle->setParent(panel);
        panel->setStyle(customStyle);
    }
    auto *liveEditor = liveStock && !compact ? new QPlainTextEdit("Original editor") : nullptr;
    auto *panelEditor = liveEditor ? static_cast<QWidget *>(liveEditor) : input;
    if (relaxed || locked)
        panelEditor->setFixedWidth(440);
    else if (bounded && !independent)
        panelEditor->setMaximumWidth(440);
    panel->setWidget(panelEditor);
    auto selected = [&] {
        return (liveEditor ? liveEditor->textCursor().selectedText() : input->selectedText()) == "Original";
    };
    host.addDockWidget(Qt::RightDockWidgetArea, panel);
    auto *view = panel->toggleViewAction();
    auto *source = panel->old();
    auto *oldFloat = panel->old("qt_dockwidget_floatbutton");
    if (!source || !oldFloat)
        return 4;
    QObject::connect(oldFloat, &QAbstractButton::clicked, [&] { ++floats; });
    if (visibleStock) {
        host.show();
        panel->setFloating(true);
        panel->show();
        settle();
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
        if (independent) {
            panel->layout()->setHorizontalSizeConstraint(QLayout::SetNoConstraint);
            panel->setMinimumWidth(230);
            panel->setMaximumWidth(440);
            settle();
        }
#endif
        auto limitsIntact = [&] {
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
            if (independent)
                return panel->layout()->horizontalSizeConstraint() == QLayout::SetNoConstraint &&
                       panel->layout()->verticalSizeConstraint() == QLayout::SetMinAndMaxSize &&
                       panel->minimumWidth() == 230 && panel->maximumWidth() == 440 &&
                       panelEditor->maximumWidth() > 440;
#endif
            return QLayout::SetMinAndMaxSize == panel->layout()->sizeConstraint();
        };
        if (bounded) {
            panel->resize(panel->maximumWidth(), panel->height());
            settle();
            std::cout << "capped native width=" << panel->width() << " range=" << panel->minimumWidth() << "/"
                      << panel->maximumWidth() << " body=" << panelEditor->width() << "/" << panelEditor->maximumWidth()
                      << std::endl;
            if (!verify(((relaxed || locked) ? panel->minimumWidth() == panel->width()
                                             : panel->minimumWidth() < panel->width()) &&
                            panel->width() == panel->maximumWidth() && panelEditor->width() == 440 && limitsIntact(),
                        "body at native width limit"))
                return 99;
        }
        const auto handle = panel->internalWinId();
        const auto flags = panel->windowFlags();
        const auto hides = panel->hides;
        if (liveEditor) {
            auto cursor = liveEditor->textCursor();
            cursor.setPosition(8, QTextCursor::KeepAnchor);
            liveEditor->setTextCursor(cursor);
        } else
            input->setSelection(0, 8);
        auto w = reinterpret_cast<HWND>(handle);
        RECT originalFrame{};
        GetWindowRect(w, &originalFrame);
        auto originalStyle = GetWindowLongW(w, GWL_STYLE);
        RECT themed = originalFrame;
        auto frameMatches = [&](const RECT &frame) {
            if (EqualRect(&frame, &originalFrame))
                return true;
            const auto dx = frame.left - originalFrame.left, dy = frame.top - originalFrame.top;
            const auto dr = frame.right - originalFrame.right, db = frame.bottom - originalFrame.bottom;
            std::cout << "frame delta=" << dx << "/" << dy << "/" << dr << "/" << db << std::endl;
            // A local style change can round the vertical origin by one
            // device pixel. Still require identical extents and no drift.
            if (localStyle)
                return !dx && !dr && dy == db && std::abs(dy) <= 1;
            // On a fixed-size tool a theme change can round a device edge.
            return (locked || independent) && compact && std::abs(dx) <= 1 && std::abs(dy) <= 1 && std::abs(dr) <= 1 &&
                   std::abs(db) <= 1;
        };
        auto grips = [w](const RECT &rect) {
            auto hit = [w](int x, int y) { return SendMessageW(w, WM_NCHITTEST, 0, MAKELPARAM(x, y)); };
            return std::pair{hit(rect.left + 1, (rect.top + rect.bottom) / 2),
                             hit(rect.right - 2, (rect.top + rect.bottom) / 2)};
        };
        auto expectedGrips = grips(originalFrame);
        auto themeGrips = expectedGrips;
        if (compact) {
            // Record the native height under both styles. A normal style
            // change can legitimately alter the editor and frame height.
            const auto initial = QApplication::style()->objectName();
            QApplication::setStyle(QStyleFactory::create("Fusion"));
            settle();
            GetWindowRect(w, &themed);
            themeGrips = grips(themed);
            QApplication::setStyle(QStyleFactory::create(initial));
            settle();
            RECT baseline{};
            GetWindowRect(w, &baseline);
            if (!verify(EqualRect(&baseline, &originalFrame) && input->height() == input->sizeHint().height() &&
                            panel->minimumHeight() == panel->maximumHeight(),
                        "native fixed-height round trip"))
                return 96;
        }
        panel->checkContent = compact;
        panel->first = -1;
        if (!verify(handle && panel->isVisible() && panel->isFloating() && !panel->titleBarWidget() &&
                        (GetWindowLongPtrW(reinterpret_cast<HWND>(handle), GWL_STYLE) & WS_CAPTION) == WS_CAPTION,
                    "existing native tool in main window layout"))
            return 60;
        RemovePropW(ctx.owner, AutomaticDialogsProperty);
        if (!verify(probe(&ctx) == ERROR_NOT_SUPPORTED, "per-window rules leave visible tool alone"))
            return 61;
        SetPropW(ctx.owner, AutomaticDialogsProperty, ctx.owner);
        if (!verify(probe(&ctx) == ERROR_SUCCESS && !panel->titleBarWidget() && !GetPropW(ctx.window, OwnerProperty),
                    "visible stock panel qualifies for observation only"))
            return 62;
        SetPropW(ctx.window, AdapterProperty, reinterpret_cast<HANDLE>(WidgetsAdapterId));
        if (!verify(AttachFixture(path, owner, host) && IsOriginalTitlePending(ctx.window) &&
                        !GetPropW(ctx.window, InlineProperty),
                    "host subscribed without claiming native title"))
            return 63;
        settle();
        if (liveStock) {
            if (relaxed) {
                RECT fixed{};
                GetWindowRect(w, &fixed);
                if (!verify(panel->valid() && !source->isEnabled() && panel->isVisible() && panel->hides == hides &&
                                !(GetWindowLongW(w, GWL_STYLE) & WS_DLGFRAME) && EqualRect(&fixed, &originalFrame) &&
                                selected(),
                            "fixed body already has the live title"))
                    return 101;
                auto *held = panel->titleBarWidget();
                panelEditor->setMinimumWidth(0);
                settle();
                if (!verify(panel->titleBarWidget() == held, "body relaxation preserves the title"))
                    return 104;
                std::cout << "relaxed range=" << panel->minimumWidth() << "/" << panel->maximumWidth()
                          << " first=" << panel->first << " title=" << !!panel->titleBarWidget() << std::endl;
            }
            auto sample = [&](const char *name) {
                panel->grab();
                RECT rect{};
                GetWindowRect(w, &rect);
                const auto style = GetWindowLongW(w, GWL_STYLE);
                auto *red = panel->key(0);
                auto menuState = GetMenuState(GetSystemMenu(w, FALSE), SC_CLOSE, MF_BYCOMMAND);
                TITLEBARINFO info{sizeof(TITLEBARINFO)};
                const auto accessible = GetTitleBarInfo(w, &info);
                // Measure the rendered hit targets only in the test process.
                auto hit = [w](int x, int y) { return SendMessageW(w, WM_NCHITTEST, 0, MAKELPARAM(x, y)); };
                const auto [left, right] = grips(rect);
                const auto oldClose = hit(rect.right - 18, rect.top + 18);
                auto p = red ? red->mapTo(panel, red->rect().center()) * panel->devicePixelRatioF() : QPoint{};
                POINT screen{p.x(), p.y()};
                ClientToScreen(w, &screen);
                auto client = hit(screen.x, screen.y);
                const bool fits = !compact || (input->height() == input->sizeHint().height() &&
                                               panel->rect().contains(input->geometry()) && panel->titleBarWidget() &&
                                               !panel->titleBarWidget()->geometry().intersects(input->geometry()) &&
                                               panel->height() == panel->minimumHeight() &&
                                               panel->height() == panel->maximumHeight() && limitsIntact());
                std::cout << name << " fits=" << fits << " outer=" << rect.right - rect.left << "x"
                          << rect.bottom - rect.top << " original=" << originalFrame.right - originalFrame.left << "x"
                          << originalFrame.bottom - originalFrame.top << " valid=" << panel->valid()
                          << " first=" << panel->first << " same=" << EqualRect(&rect, &originalFrame)
                          << " hides=" << (panel->hides - hides) << " flags=" << (flags == panel->windowFlags())
                          << " frame=" << std::hex << style << " title=" << info.rgstate[0] << std::dec
                          << " native=" << expectedGrips.first << "/" << expectedGrips.second
                          << " selected=" << selected() << " menu=" << menuState << " hits=" << left << "/" << right
                          << "/" << oldClose << "/" << client << " max=" << panel->maximumWidth() << "x"
                          << panel->maximumHeight() << std::endl;
                if (bounded) {
                    std::cout << "capped width=" << panel->width() << " max=" << panel->maximumWidth()
                              << " body=" << panelEditor->width() << "/" << panelEditor->maximumWidth() << std::endl;
                    if ((independent ? !limitsIntact() : panelEditor->maximumWidth() != 440) ||
                        panelEditor->width() > panelEditor->maximumWidth() ||
                        (locked ? (panelEditor->minimumWidth() != 440 || panelEditor->width() != 440 ||
                                   panel->minimumWidth() != panel->maximumWidth())
                                : panel->minimumWidth() >= panel->maximumWidth()) ||
                        panel->width() > panel->maximumWidth() || !panel->rect().contains(panelEditor->geometry()) ||
                        (panel->titleBarWidget() &&
                         panel->titleBarWidget()->geometry().intersects(panelEditor->geometry())))
                        return false;
                }
                return fits && panel->internalWinId() == handle && panel->isVisible() && panel->isFloating() &&
                       panel->windowFlags() == flags && view->isChecked() && panel->hides == hides && panel->valid() &&
                       panel->first == 1 && panel->widget() == panelEditor && selected() && frameMatches(rect) &&
                       !(style & WS_DLGFRAME) && (style & WS_SYSMENU) && (style & WS_THICKFRAME) && accessible &&
                       (info.rgstate[0] & STATE_SYSTEM_INVISIBLE) && menuState != UINT(-1) &&
                       std::pair{left, right} == expectedGrips && left >= HTSIZEFIRST && left <= HTSIZELAST &&
                       right >= HTSIZEFIRST && right <= HTSIZELAST && oldClose != HTCLOSE && client == HTCLIENT;
            };
            if (!verify(sample("attached"), "visible slot acquired without a hide or frame relocation"))
                return 80;
            if (relaxed) {
                inspect->click();
                menu->trigger();
                if (!verify(business == 2 && custom->titleBarWidget() == inspect && panelEditor->minimumWidth() == 0 &&
                                DetachFixture(owner, host),
                            "menu and custom controls retained on release"))
                    return 102;
                settle();
                RECT restored{};
                GetWindowRect(w, &restored);
                return verify(EqualRect(&restored, &originalFrame) && panel->isVisible() && panel->isFloating() &&
                                  panel->internalWinId() == handle && panel->hides == hides &&
                                  !panel->titleBarWidget() && panel->windowFlags() == flags &&
                                  panel->widget() == panelEditor && selected() && panel->maximumWidth() == 440 &&
                                  panelEditor->width() == 440 && panelEditor->minimumWidth() == 0 &&
                                  panelEditor->maximumWidth() == 440 && panel->minimumWidth() < panel->width() &&
                                  source->isEnabled() && (GetWindowLongW(w, GWL_STYLE) & WS_CAPTION) == WS_CAPTION &&
                                  !GetPropW(ctx.window, OwnerProperty),
                              "release keeps latest body constraints and native frame")
                           ? 0
                           : 103;
            }
            originalFrame = themed;
            expectedGrips = themeGrips;
            auto original = panel->titleBarWidget();
            if (independent) {
                panel->setMaximumWidth(520);
                settle();
                const bool changed = panel->maximumWidth() == 520 && panel->valid();
                panel->setMaximumWidth(440);
                settle();
                if (!verify(changed && limitsIntact() && panel->titleBarWidget() == original && selected(),
                            "host keeps independent horizontal limits"))
                    return 110;
            } else if (bounded && !locked) {
                const auto oldMax = panel->maximumWidth();
                panelEditor->setMaximumWidth(540);
                settle();
                const bool adjusted = panel->maximumWidth() == oldMax + 100 && panel->valid();
                panelEditor->setMaximumWidth(440);
                settle();
                if (!verify(adjusted && panel->maximumWidth() == oldMax && panel->titleBarWidget() == original &&
                                panelEditor->maximumWidth() == 440 && selected(),
                            "body width policy changes propagate through original layout"))
                    return 100;
            }
            panel->setWindowTitle("Renamed panel");
            panel->setLayoutDirection(Qt::RightToLeft);
            QApplication::setStyle(QStyleFactory::create("Fusion"));
            settle();
            if (locked) {
                auto *proxy = qobject_cast<QProxyStyle *>(panel->style());
                if (!verify(proxy &&
                                (!localStyle || (local && inspect->style() == local && local->parent() == &host)) &&
                                proxy->baseStyle()->metaObject() ==
                                    (localStyle ? local.data() : QApplication::style())->metaObject() &&
                                panelEditor->style() == QApplication::style(),
                            "dock and editor keep their respective themes"))
                    return 105;
            }
            if (!verify(sample("theme") && panel->titleBarWidget() == original,
                        "same title, editor and native resizing after theme and mirror"))
                return 81;
            SetWindowLongW(w, GWL_STYLE, GetWindowLongW(w, GWL_STYLE) | WS_CAPTION);
            source->setEnabled(true);
            source->show();
            settle();
            if (!verify(sample("revived"), "native style and original Qt close stay retired"))
                return 82;
            if (localStyle) {
                QPointer<QStyle> previous = local;
                QPointer<QStyle> border = panel->style();
                panel->setStyle(nullptr);
                settle();
                if (!verify(border && panel->style() == border && panel->titleBarWidget() == original &&
                                inspect->style() == previous && sample("inherited"),
                            "clearing a local style keeps the title and shared style"))
                    return 111;
                local = QStyleFactory::create("Fusion");
                if (!local)
                    return 112;
                local->setParent(&host);
                panel->setStyle(local);
                settle();
                if (!verify(border && panel->style() == border && panel->titleBarWidget() == original &&
                                inspect->style() == previous && previous && previous->parent() == &host &&
                                sample("replaced"),
                            "new panel style keeps the same visible title"))
                    return 113;
                inspect->setStyle(local);
            }
            auto native = GetSystemMenu(w, FALSE);
            EnableMenuItem(native, SC_CLOSE, MF_BYCOMMAND | MF_GRAYED);
            auto before = panel->closes;
            panel->key(0)->click();
            if (!verify(panel->closes == before, "disabled system close remains disabled"))
                return 83;
            EnableMenuItem(native, SC_CLOSE, MF_BYCOMMAND | MF_ENABLED);
            panel->key(0)->click();
            inspect->click();
            menu->trigger();
            if (!verify(panel->closes == before + 1 && panel->isVisible() && business == 2 &&
                            custom->titleBarWidget() == inspect,
                        "veto, custom title and ordinary menu preserved"))
                return 84;
            auto *retired = panel->titleBarWidget();
            panel->layout()->removeWidget(retired);
            delete retired;
            if (!verify(!panel->titleBarWidget() && DetachFixture(owner, host),
                        "detach after the host directly deletes the title"))
                return 85;
            settle();
            RECT returned{};
            GetWindowRect(w, &returned);
            auto flagsNow = GetWindowLongW(w, GWL_STYLE);
            const auto mask = WS_CAPTION | WS_SYSMENU | WS_THICKFRAME;
            if (bounded) {
                std::cout << "returned width=" << panel->width() << " max=" << panel->maximumWidth()
                          << " body=" << panelEditor->width() << "/" << panelEditor->maximumWidth()
                          << " same=" << EqualRect(&returned, &originalFrame)
                          << " delta=" << returned.left - originalFrame.left << "/" << returned.top - originalFrame.top
                          << "/" << returned.right - originalFrame.right << "/"
                          << returned.bottom - originalFrame.bottom << " source=" << source->isEnabled()
                          << " selected=" << selected() << std::endl;
            }
            if (!verify(
                    panel->internalWinId() == handle && !panel->titleBarWidget() && panel->hides == hides &&
                        panel->windowFlags() == flags && (flagsNow & mask) == (originalStyle & mask) &&
                        frameMatches(returned) && source->isEnabled() && panel->isVisible() &&
                        (!bounded || (panel->maximumWidth() == 440 && panelEditor->width() == 440 && limitsIntact())) &&
                        (!locked || (panel->testAttribute(Qt::WA_SetStyle) == localStyle &&
                                     panel->style() == (localStyle ? local.data() : QApplication::style()))) &&
                        !GetPropW(ctx.window, OwnerProperty) && selected(),
                    "visible detach restores native frame without a hide or selection change"))
                return 86;
            SetPropW(ctx.window, AdapterProperty, reinterpret_cast<HANDLE>(WidgetsAdapterId));
            if (!AttachFixture(path, owner, host))
                return 87;
            settle();
            if (!verify(sample("reattached"), "same window attaches again"))
                return 88;
            if (locked) {
                QPointer<QStyle> proxy = panel->style();
                const auto sheet = QStringLiteral("QDockWidget { color: #224466; }");
                panel->setStyleSheet(sheet);
                settle();
                if (!verify(panel->styleSheet() == sheet && !panel->titleBarWidget() && source->isEnabled() &&
                                (GetWindowLongW(w, GWL_STYLE) & WS_CAPTION) == WS_CAPTION && selected(),
                            "host stylesheet retains ownership and the native title"))
                    return 106;
                panel->setStyleSheet(QString());
                settle();
                if (!verify(!proxy && panel->valid() && panel->widget() == panelEditor && panel->hides == hides &&
                                panelEditor->width() == 440 && selected(),
                            "style cleanup and in-place reacquisition after sheet removal"))
                    return 107;
            }
            if (!verify(DetachFixture(owner, host) && !panel->titleBarWidget() &&
                            (GetWindowLongW(w, GWL_STYLE) & WS_CAPTION) == WS_CAPTION && panel->hides == hides &&
                            panel->internalWinId() == handle,
                        "ordinary visible release returns the original slot and border"))
                return 93;
            if (localStyle &&
                !verify(local && panel->style() == local && inspect->style() == local && local->parent() == &host,
                        "shared panel style restored after stylesheet"))
                return 109;
            settle();
            SetPropW(ctx.window, AdapterProperty, reinterpret_cast<HANDLE>(WidgetsAdapterId));
            if (compact) {
                if (!AttachFixture(path, owner, host) || !DetachFixture(owner, host))
                    return 98;
                settle();
                RECT quick{};
                GetWindowRect(w, &quick);
                if (!verify(panel->updatesEnabled() && !panel->titleBarWidget() && limitsIntact() &&
                                frameMatches(quick) && source->isEnabled() && selected(),
                            "immediate detach restores updates and original limits"))
                    return 99;
                SetPropW(ctx.window, AdapterProperty, reinterpret_cast<HANDLE>(WidgetsAdapterId));
            }
            if (!AttachFixture(path, owner, host))
                return 94;
            settle();
            if (!verify(panel->valid(), "replacement available after ordinary release"))
                return 95;
            if (compact) {
                RECT again{};
                GetWindowRect(w, &again);
                std::cout << "repeated same=" << EqualRect(&again, &originalFrame)
                          << " policy=" << panel->layout()->sizeConstraint() << " clipped=" << panel->clipped
                          << std::endl;
                if (!verify(!panel->clipped && frameMatches(again) && limitsIntact(),
                            "no clipped frame or accumulated resize across repeated changes"))
                    return 97;
                panel->checkContent = false;
            }
            panel->key(2)->click();
            settle();
            if (!verify(!panel->isFloating() && panel->valid() && floats == 1 && panel->widget() == panelEditor,
                        "original toggle redocks the existing panel"))
                return 89;
            panel->key(2)->click();
            settle();
            if (!verify(panel->isFloating() && panel->valid() && floats == 2 && panel->widget() == panelEditor,
                        "second float uses the ordinary Qt slot"))
                return 90;
            if (!DetachFixture(owner, host))
                return 91;
            settle();
            return verify(panel->isVisible() && !panel->titleBarWidget() && source->isEnabled() && selected() &&
                              !GetPropW(ctx.window, OwnerProperty),
                          "panel returned after dock and float cycle")
                       ? 0
                       : 92;
        }
        if (!verify(panel->internalWinId() == handle && panel->hides == hides && panel->windowFlags() == flags &&
                        view->isChecked() && !panel->titleBarWidget() && source->isEnabled() && panel->isVisible(),
                    "no reframe, hide or original command change at attach"))
            return 64;
        panel->hide();
        panel->show();
        settle();
        if (!verify(panel->internalWinId() == handle && panel->hides == hides + 1 && !panel->titleBarWidget() &&
                        panel->isVisible() && view->isChecked(),
                    "same-turn reshow cancels hidden takeover"))
            return 65;
        // The host's own view command closes the tool, then reopens it later.
        panel->veto = false;
        view->trigger();
        settle();
        if (!verify(panel->isHidden() && !view->isChecked() && panel->isFloating() && panel->titleBarWidget() &&
                        source->isHidden() && !source->isEnabled() && panel->hides == hides + 2,
                    "native tool acquired while explicitly hidden"))
            return 66;
        panel->veto = true;
        panel->first = -1;
        view->trigger();
        panel->grab();
        settle();
        const auto tool = panel->internalWinId();
        const auto style = GetWindowLongPtrW(reinterpret_cast<HWND>(tool), GWL_STYLE);
        if (!verify(panel->first == 1 && panel->valid() && panel->isFloating() && view->isChecked() &&
                        (style & WS_CAPTION) != WS_CAPTION && (style & WS_SYSMENU) && panel->hides == hides + 2 &&
                        panel->widget() == input && input->selectedText() == "Original",
                    "first reopened paint uses left slot, one system menu, original selection"))
            return 67;
        int before = panel->closes;
        panel->key(0)->click();
        inspect->click();
        menu->trigger();
        if (!verify(panel->closes == before + 1 && panel->isVisible() && business == 2 &&
                        custom->titleBarWidget() == inspect,
                    "close veto and unrelated buttons preserved"))
            return 68;
        if (!verify(DetachFixture(owner, host), "detach while visible"))
            return 69;
        settle();
        if (!verify(!panel->titleBarWidget() && panel->internalWinId() == tool && panel->windowFlags() == flags &&
                        panel->hides == hides + 2 && source->isEnabled() && panel->isVisible() &&
                        !GetPropW(ctx.window, OwnerProperty),
                    "visible handback keeps HWND and restores native title"))
            return 70;
        SetPropW(ctx.window, AdapterProperty, reinterpret_cast<HANDLE>(WidgetsAdapterId));
        if (!verify(AttachFixture(path, owner, host) && !panel->titleBarWidget(), "reattach waits again"))
            return 71;
        panel->first = -1;
        panel->setFloating(false);
        panel->grab();
        if (!verify(panel->first == 1 && panel->valid() && !panel->isFloating() && panel->widget() == input,
                    "direct redock acquired before first synchronous paint"))
            return 72;
        panel->key(2)->click();
        settle();
        if (!verify(panel->isFloating() && panel->valid() && floats == 1, "original float command still routed"))
            return 73;
        if (!DetachFixture(owner, host))
            return 74;
        settle();
        SetPropW(ctx.window, AdapterProperty, reinterpret_cast<HANDLE>(WidgetsAdapterId));
        if (!AttachFixture(path, owner, host))
            return 75;
        panel->hide();
        if (!DetachFixture(owner, host))
            return 76;
        settle();
        panel->show();
        settle();
        if (!verify(!panel->titleBarWidget() && panel->windowFlags() == flags && source->isEnabled() &&
                        input->selectedText() == "Original" && !GetPropW(ctx.window, OwnerProperty),
                    "detach cancels pending hidden takeover"))
            return 77;
        panel->setWindowFlag(Qt::WindowStaysOnTopHint);
        panel->show();
        settle();
        if (!verify(probe(&ctx) == ERROR_NOT_SUPPORTED && !panel->titleBarWidget() &&
                        panel->windowFlags().testFlag(Qt::WindowStaysOnTopHint),
                    "extra host flags do not qualify a floating panel"))
            return 78;
        return 0;
    }
    RemovePropW(ctx.owner, AutomaticDialogsProperty);
    if (!verify(probe(&ctx) == ERROR_NOT_SUPPORTED && !panel->titleBarWidget() && source->isEnabled(),
                "per-window policy leaves stock panel alone"))
        return 5;
    SetPropW(ctx.owner, AutomaticDialogsProperty, ctx.owner);
    if (!verify(probe(&ctx) == ERROR_SUCCESS && !panel->titleBarWidget() && source->isEnabled() &&
                    !GetPropW(ctx.window, OwnerProperty),
                "stock panel alone qualifies without probe mutation"))
        return 6;
    if (!SetPropW(ctx.window, AdapterProperty, reinterpret_cast<HANDLE>(WidgetsAdapterId)) ||
        !verify(AttachFixture(path, owner, host) && IsOriginalTitlePending(ctx.window) &&
                    !GetPropW(ctx.window, InlineProperty),
                "stock title subscription keeps native frame"))
        return 7;
    host.show();
    settle();
    if (!verify(panel->first == 1 && panel->valid() && view->isChecked() &&
                    (GetWindowLongPtrW(ctx.window, GWL_STYLE) & WS_CAPTION) == WS_CAPTION,
                "panel first paint uses leftmost slot, original close hidden and disabled"))
        return 8;
    auto *red = panel->key(0);
    auto *toggle = panel->key(2);
    QPointer<QWidget> row = panel->titleBarWidget();
    input->setSelection(0, 8);
    inspect->click();
    menu->trigger();
    red->click();
    if (!verify(panel->closes == 1 && panel->isVisible() && input->selectedText() == "Original" &&
                    custom->titleBarWidget() == inspect && inspect->isEnabled() && business == 2,
                "close veto, custom command, menu and input retained"))
        return 9;
    const auto flags = panel->features();
    const auto hides = panel->hides;
    auto revoked = QObject::connect(red, &QAbstractButton::released, [&] {
        panel->setFeatures(flags & ~QDockWidget::DockWidgetClosable);
        panel->setFeatures(flags);
    });
    red->click();
    QObject::disconnect(revoked);
    panel->setLayoutDirection(Qt::RightToLeft);
    panel->setFeatures(flags | QDockWidget::DockWidgetVerticalTitleBar);
    settle();
    if (!verify(panel->closes == 1 && panel->valid() && red->y() == 0 && panel->key(0) == red && row &&
                    panel->titleBarWidget() == row && panel->hides == hides,
                "revoked press and vertical title in place"))
        return 10;
    panel->setFeatures(flags);
    panel->unsetLayoutDirection();
    settle();
    toggle->click();
    settle();
    if (!verify(floats == 1 && panel->isFloating() && panel->valid() && panel->key(2) == toggle &&
                    !GetPropW(reinterpret_cast<HWND>(panel->winId()), OwnerProperty) &&
                    panel->windowFlags().testFlag(Qt::FramelessWindowHint),
                "original float action without a second owner"))
        return 11;
    toggle->click();
    settle();
    if (!verify(floats == 2 && !panel->isFloating() && panel->valid() && panel->titleBarWidget() == row &&
                    panel->widget() == input && view == panel->toggleViewAction(),
                "original redock action and body"))
        return 12;
    panel->veto = false;
    red->click();
    if (!verify(panel->closes == 2 && panel->isHidden() && !view->isChecked(), "close uses original panel"))
        return 13;
    view->trigger();
    settle();
    if (!verify(panel->valid() && view->isChecked() && panel->key(0) == red, "view menu reopens same title"))
        return 14;
    auto *late = new Panel("New panel", &host);
    late->setWidget(new QWidget);
    host.addDockWidget(Qt::BottomDockWidgetArea, late);
    late->show();
    late->grab();
    if (!verify(late->first == 1 && late->valid(), "new direct panel accepted before synchronous draw"))
        return 15;
    auto *applicationKey = new QPushButton("Details");
    QObject::connect(applicationKey, &QAbstractButton::clicked, [&] { ++business; });
    late->setTitleBarWidget(applicationKey);
    settle();
    applicationKey->click();
    if (!verify(late->titleBarWidget() == applicationKey && business == 3 && late->old()->isEnabled(),
                "replacement business title respected"))
        return 16;
    late->setTitleBarWidget(nullptr);
    settle();
    if (!verify(late->valid(), "cleared title resumes stock slot"))
        return 17;
    // An embedded document can use the outer menu only through the
    // original merged corners. Its commands must never target the panel.
    struct PreviewEditor final : QLineEdit {
        int requests{};
        void closeEvent(QCloseEvent *event) override {
            ++requests;
            event->ignore();
        }
    };
    auto *pages = new QStackedWidget;
    auto *summary = new QLabel("Summary");
    auto *embedded = new QMainWindow;
    auto *previewArea = new QMdiArea;
    QSplitter *split = nullptr;
    QLineEdit *filter = nullptr;
    if (workspace) {
        split = new QSplitter;
        filter = new QLineEdit("Filter");
        filter->setMaximumWidth(70);
        split->addWidget(filter);
        split->addWidget(previewArea);
        embedded->setCentralWidget(split);
    } else
        embedded->setCentralWidget(previewArea);
    pages->addWidget(summary);
    pages->addWidget(embedded);
    auto *previewBody = new PreviewEditor;
    auto *preview = previewArea->addSubWindow(previewBody);
    preview->resize(310, 125);
    preview->show();
    auto *previewMenu = preview->systemMenu();
    const auto previewActions = previewMenu->actions();
    const auto mainActions = host.menuBar()->actions();
    auto previewKey = [&]() -> QAbstractButton * {
        auto *title = preview->layout()->menuBar();
        auto *line = title ? title->layout() : nullptr;
        return line && line->count() == 6 ? qobject_cast<QAbstractButton *>(line->itemAt(0)->widget()) : nullptr;
    };
    auto face = [](QAbstractButton *key, QColor color) {
        if (!key || key->width() != 20)
            return false;
        const auto image = key->grab().toImage();
        return !image.isNull() && image.pixelColor(image.rect().center()) == color;
    };
    late->setWidget(pages);
    pages->show();
    pages->setCurrentWidget(embedded);
    preview->grab();
    if (!verify(previewKey() && previewKey()->isVisible(), "replacement panel body attaches before synchronous draw"))
        return 36;
    settle();
    if (!verify(late->valid() && face(previewKey(), QColor("#ff5f57")) && previewKey()->isVisible() &&
                    previewKey()->isEnabled() && preview->widget() == previewBody && !embedded->menuWidget() &&
                    host.menuBar()->actions() == mainActions,
                "dock stack page uses the embedded document title and no new menu"))
        return 30;
    previewKey()->click();
    if (!verify(previewBody->requests == 1 && !late->closes && preview->isVisible() && late->valid(),
                "preview close veto stays separate from panel close"))
        return 31;
    auto switchPage =
        QObject::connect(previewKey(), &QAbstractButton::released, pages, [=] { pages->setCurrentWidget(summary); });
    previewKey()->click();
    QObject::disconnect(switchPage);
    pages->setCurrentWidget(embedded);
    settle();
    if (!verify(previewBody->requests == 1 && !late->closes && previewKey() && preview->isVisible(),
                "page change cancels the old document press"))
        return 32;
    auto *outer = host.menuBar();
    auto mergedKey = [outer, preview](int i) -> QAbstractButton * {
        auto *row = outer->cornerWidget(Qt::TopLeftCorner);
        auto *line = row ? row->layout() : nullptr;
        auto *group = preview->maximizedButtonsWidget();
        if (!group || !group->isHidden() || group->isEnabled() || outer->cornerWidget(Qt::TopRightCorner) != group ||
            !line || line->count() != 4 || line->itemAt(3)->widget() != preview->maximizedSystemMenuIconWidget())
            return nullptr;
        auto *key = qobject_cast<QAbstractButton *>(line->itemAt(i)->widget());
        return key && key->isVisible() && key->isEnabled() &&
                       outer->childAt(key->mapTo(outer, key->rect().center())) == key
                   ? key
                   : nullptr;
    };
    auto *maximizePreview =
        qobject_cast<QAbstractButton *>(previewKey()->parentWidget()->layout()->itemAt(2)->widget());
    if (!maximizePreview || !maximizePreview->isEnabled())
        return 37;
    maximizePreview->click();
    settle();
    if (!verify(preview->isMaximized() && !previewKey() && mergedKey(0) && mergedKey(0)->x() == 8 &&
                    face(mergedKey(0), QColor("#ff5f57")) && face(mergedKey(1), QColor("#ffbd2e")) &&
                    face(mergedKey(2), QColor("#28c840")) && !embedded->menuWidget() && late->valid() &&
                    outer->actions() == mainActions,
                "embedded document occupies only the original outer menu corners"))
        return 38;
    menu->trigger();
    mergedKey(0)->click();
    settle();
    if (!verify(previewBody->requests == 2 && !late->closes && business == 4 && late->valid() &&
                    preview->isMaximized() && mergedKey(0),
                "merged close veto keeps panel and business menu active"))
        return 39;
    auto switchMergedPage =
        QObject::connect(mergedKey(0), &QAbstractButton::released, pages, [=] { pages->setCurrentWidget(summary); });
    mergedKey(0)->click();
    QObject::disconnect(switchMergedPage);
    settle();
    if (!verify(!preview->isVisible() && previewBody->requests == 2 && !late->closes && outer->actions() == mainActions,
                "switching away cancels merged close before dispatch"))
        return 40;
    pages->setCurrentWidget(embedded);
    settle();
    if (!verify(preview->isVisible() && preview->isMaximized() && mergedKey(2) && late->valid(),
                "embedded page returns with its own merged controls"))
        return 41;
    mergedKey(2)->click();
    settle();
    if (!verify(!preview->isMaximized() && previewKey() && !outer->cornerWidget(Qt::TopLeftCorner) &&
                    !outer->cornerWidget(Qt::TopRightCorner) && preview->systemMenu() == previewMenu &&
                    previewMenu->actions() == previewActions && outer->actions() == mainActions,
                "embedded green restores original document and menu slots"))
        return 42;
    if (workspace && !verify(split->widget(0) == filter && split->widget(1) == previewArea &&
                                 filter->text() == "Filter" && filter->isVisible() && filter->isEnabled(),
                             "embedded splitter retains filter and workspace slots"))
        return 52;
    // The single-line editor keeps its own height in the document layout.
    auto fitsEditor = [](QMdiSubWindow *window, QLineEdit *field) {
        auto available = window->contentsRect();
        const bool fits = available.contains(field->geometry()) && field->width() == available.width() &&
                          field->height() == field->sizeHint().height();
        if (!fits)
            std::cout << "available=" << available.width() << "x" << available.height() << " editor=" << field->width()
                      << "x" << field->height() << " expectedHeight=" << field->sizeHint().height() << std::endl;
        return fits;
    };
    late->key(2)->click();
    settle();
    auto localPreview = [&](bool maximized) {
        auto *red = previewKey();
        return late->isFloating() && late->valid() && preview->window() == late &&
               preview->isMaximized() == maximized && red && red->isVisible() && red->isEnabled() &&
               !preview->maximizedButtonsWidget() && !preview->maximizedSystemMenuIconWidget() &&
               !outer->cornerWidget(Qt::TopLeftCorner) && !outer->cornerWidget(Qt::TopRightCorner) &&
               preview->systemMenu() == previewMenu && previewMenu->actions() == previewActions &&
               preview->widget() == previewBody && fitsEditor(preview, previewBody) && outer->actions() == mainActions;
    };
    if (!verify(localPreview(false), "floating preserves the local preview and leaves both menu corners free"))
        return 43;
    auto localGreen = [&]() -> QAbstractButton * {
        auto *red = previewKey();
        if (!red)
            return nullptr;
        auto *key = qobject_cast<QAbstractButton *>(red->parentWidget()->layout()->itemAt(2)->widget());
        return key && key->isVisible() && key->isEnabled() ? key : nullptr;
    };
    if (!localGreen())
        return 44;
    QPointer<QAbstractButton> previousGreen = localGreen();
    localGreen()->click();
    preview->grab();
    const bool immediate = previewKey() && previewKey()->isVisible();
    settle();
    std::cout << "floating maximize immediateTitle=" << immediate
              << " sameGreen=" << (previousGreen && previousGreen == localGreen()) << std::endl;
    if (!verify(immediate && localPreview(true) && localGreen() &&
                    localGreen()->accessibleName() == previewActions.at(0)->iconText(),
                "floating maximize exposes restore in the original document layout"))
        return 45;
    auto interrupt = QObject::connect(previewKey(), &QAbstractButton::released, late, [=] {
        QEvent blocked(QEvent::WindowBlocked);
        QApplication::sendEvent(late, &blocked);
        QEvent unblocked(QEvent::WindowUnblocked);
        QApplication::sendEvent(late, &unblocked);
    });
    previewKey()->click();
    QObject::disconnect(interrupt);
    if (!verify(previewBody->requests == 2 && !late->closes && localPreview(true),
                "floating owner block cancels a document press"))
        return 46;
    previewKey()->click();
    menu->trigger();
    if (!verify(previewBody->requests == 3 && !late->closes && business == 5 && localPreview(true),
                "floating document close veto leaves panel and business command independent"))
        return 47;
    if (!localGreen())
        return 48;
    localGreen()->click();
    settle();
    if (!verify(localPreview(false) && localGreen() &&
                    localGreen()->accessibleName() == previewActions.at(4)->iconText(),
                "floating green restores the local document and maximize command"))
        return 48;
    late->key(2)->click();
    settle();
    if (!verify(!late->isFloating() && late->valid() && preview->window() == &host && previewKey() &&
                    previewKey()->isVisible() && preview->systemMenu() == previewMenu &&
                    outer->actions() == mainActions,
                "redocking keeps the document in the original frame"))
        return 49;
    pages->removeWidget(embedded);
    settle();
    if (!verify(embedded->parentWidget() == pages && !previewKey() &&
                    !preview->testAttribute(Qt::WA_LayoutOnEntireRect) && previewMenu->actions() == previewActions,
                "removed page returns document even when its QObject parent is unchanged"))
        return 33;
    pages->addWidget(embedded);
    pages->setCurrentWidget(embedded);
    preview->grab();
    if (!verify(previewKey() && previewKey()->isVisible() && late->valid(),
                "reinserted embedded frame reclaims document before synchronous paint"))
        return 34;
    host.removeDockWidget(late);
    settle();
    const bool removed = verify(late->parentWidget() == &host && !late->titleBarWidget() && late->old()->isEnabled() &&
                                    !previewKey() && !preview->testAttribute(Qt::WA_LayoutOnEntireRect),
                                "removed panel returns commands while still a direct child");
    late->first = -1;
    host.addDockWidget(Qt::BottomDockWidgetArea, late);
    late->show();
    late->grab();
    const bool reinserted = verify(late->first == 1 && late->valid() && previewKey() && previewKey()->isVisible(),
                                   "same panel and document reacquired before first draw");
    host.removeDockWidget(late);
    other.addDockWidget(Qt::LeftDockWidgetArea, late);
    other.show();
    late->show();
    settle();
    if (!verify(late->parentWidget() == &other && !late->titleBarWidget() && late->old()->isVisible() &&
                    late->old()->isEnabled() && !GetPropW(reinterpret_cast<HWND>(other.winId()), OwnerProperty),
                "unmanaged host receives original panel controls"))
        return 18;
    if (!verify(!previewKey() && !preview->testAttribute(Qt::WA_LayoutOnEntireRect) &&
                    preview->widget() == previewBody && preview->systemMenu() == previewMenu &&
                    previewMenu->actions() == previewActions && host.menuBar()->actions() == mainActions,
                "unmanaged host receives original document and commands"))
        return 35;
    auto *tool = new Panel("Auxiliary", &host);
    auto *floatingArea = new QMdiArea;
    auto *frameBody = workspace ? nullptr : new QMainWindow;
    if (frameBody)
        frameBody->setCentralWidget(floatingArea);
    QWidget *body = workspace ? static_cast<QWidget *>(floatingArea) : frameBody;
    tool->setWidget(body);
    host.addDockWidget(Qt::BottomDockWidgetArea, tool);
    tool->show();
    settle();
    if (!tool->valid())
        return 21;
    LRESULT nested{};
    auto through = QObject::connect(tool->old("qt_dockwidget_floatbutton"), &QAbstractButton::clicked, [&] {
        nested = SendMessageW(ctx.window, DetachMessage(), reinterpret_cast<WPARAM>(ctx.owner), 0);
    });
    tool->key(2)->click();
    QObject::disconnect(through);
    settle();
    if (!verify(nested == TransitionBusy && tool->isFloating() && tool->valid() &&
                    GetPropW(ctx.window, OwnerProperty) == ctx.owner,
                "nested restore deferred during original float command"))
        return 22;
    auto *editor = new PreviewEditor;
    auto *floatingDoc = floatingArea->addSubWindow(editor);
    auto *floatingMenu = floatingDoc->systemMenu();
    const auto floatingActions = floatingMenu->actions();
    floatingDoc->showMaximized();
    floatingDoc->grab();
    if (!verify(floatingDoc->isMaximized() && floatingDoc->layout()->menuBar() &&
                    floatingDoc->layout()->menuBar()->isVisible() && floatingDoc->window() == tool,
                "new maximized document in floating tool has local controls on synchronous paint"))
        return 50;
    if (workspace) {
        auto *notice = new QLabel("No preview");
        tool->setWidget(notice);
        notice->show();
        settle();
        if (!verify(tool->widget() == notice && floatingArea->parentWidget() == tool &&
                        !floatingDoc->layout()->menuBar() && !floatingDoc->testAttribute(Qt::WA_LayoutOnEntireRect) &&
                        floatingDoc->systemMenu() == floatingMenu && floatingMenu->actions() == floatingActions,
                    "replaced direct body releases document despite retained parent"))
            return 53;
        tool->setWidget(floatingArea);
        floatingArea->show();
        floatingDoc->grab();
        if (!verify(floatingDoc->layout()->menuBar() && floatingDoc->layout()->menuBar()->isVisible() &&
                        floatingDoc->widget() == editor && floatingDoc->isMaximized() && tool->valid(),
                    "reselected floating body reclaims maximized document on first paint"))
            return 54;
        // A dock can put search actions and the workspace in one public
        // layout. Layout membership, not retained parentage, owns the area.
        auto *form = new QWidget;
        tool->setWidget(form);
        form->show();
        settle();
        auto *formLayout = new QVBoxLayout(form);
        auto *search = new QLineEdit("Filter", form);
        formLayout->addWidget(search);
        formLayout->addWidget(floatingArea);
        search->show();
        floatingArea->show();
        floatingDoc->grab();
        if (!verify(tool->valid() && floatingDoc->layout()->menuBar() &&
                        floatingDoc->layout()->menuBar()->isVisible() && search->isVisible() &&
                        formLayout->itemAt(0)->widget() == search && formLayout->itemAt(1)->widget() == floatingArea,
                    "plain panel layout claims late workspace on first draw"))
            return 55;
        formLayout->removeWidget(floatingArea);
        settle();
        if (!verify(floatingArea->parentWidget() == form && !floatingDoc->layout()->menuBar() &&
                        floatingMenu->actions() == floatingActions && tool->valid(),
                    "removing workspace alone releases its document"))
            return 56;
        auto *stack = new QStackedWidget;
        auto *card = new QWidget;
        auto *line = new QHBoxLayout(card);
        line->addWidget(floatingArea);
        stack->addWidget(card);
        tool->setWidget(stack);
        stack->show();
        floatingArea->show();
        floatingDoc->grab();
        if (!verify(floatingDoc->layout()->menuBar() && floatingDoc->layout()->menuBar()->isVisible() &&
                        floatingDoc->widget() == editor && floatingDoc->isMaximized() && tool->valid(),
                    "registered plain stack page reclaims document before paint"))
            return 57;
        tool->setWidget(form);
        formLayout->addWidget(floatingArea);
        form->show();
        floatingArea->show();
        settle();
        body = form;
        if (!verify(search->text() == "Filter" && search->isEnabled() && floatingDoc->layout()->menuBar() &&
                        floatingDoc->layout()->menuBar()->isVisible() && floatingMenu->actions() == floatingActions,
                    "body swap retains search value and document commands"))
            return 58;
    }
    auto *toolClose = tool->old();
    auto *stock = new Panel("Native reference", &other);
    stock->setWidget(new QWidget);
    other.addDockWidget(Qt::RightDockWidgetArea, stock);
    stock->show();
    stock->setFloating(true);
    settle();
    const auto toolHides = tool->hides;
    auto *toolView = tool->toggleViewAction();
    const auto toolId = tool->internalWinId();
    if (!verify(DetachFixture(owner, host), "release registered adapter"))
        return 19;
    settle();
    if (!verify(!row && !panel->titleBarWidget() && panel->old() == source && source->isVisible() &&
                    source->isEnabled() && oldFloat->isVisible() && panel->widget() == input && view->isChecked() &&
                    !GetPropW(ctx.window, OwnerProperty) && !GetPropW(ctx.window, OwnerLeaseProperty) &&
                    !GetPropW(ctx.window, chrome::OriginalTitleProperty),
                "original panel restored and subscription removed"))
        return 20;
    if (!verify(floatingDoc->isMaximized() && !floatingDoc->layout()->menuBar() &&
                    !floatingDoc->testAttribute(Qt::WA_LayoutOnEntireRect) && floatingDoc->widget() == editor &&
                    fitsEditor(floatingDoc, editor) && floatingDoc->systemMenu() == floatingMenu &&
                    floatingMenu->actions() == floatingActions && (!frameBody || !frameBody->menuWidget()) &&
                    outer->actions() == mainActions,
                "floating release restores the maximized document and its original commands"))
        return 51;
    auto handle = reinterpret_cast<HWND>(tool->internalWinId());
    const auto restored = handle ? GetWindowLongPtrW(handle, GWL_STYLE) : 0;
    std::cout << "floating release hides=" << tool->hides - toolHides
              << " sameWindow=" << (toolId == tool->internalWinId()) << " style=" << std::hex << restored << std::dec
              << std::endl;
    if (!verify(tool->isFloating() && tool->isVisible() && tool->widget() == body &&
                    tool->toggleViewAction() == toolView && toolView->isChecked() && !tool->titleBarWidget() &&
                    tool->old() == toolClose && toolClose->isEnabled() && (restored & WS_CAPTION) == WS_CAPTION &&
                    (restored & WS_SYSMENU),
                "floating panel returned with native commands and same content"))
        return 23;
    if (!verify(toolHides == tool->hides && toolId == tool->internalWinId(),
                "floating restore has no intervening hide or native window change"))
        return 24;
    const auto matches = [&] {
        return tool->windowFlags() == stock->windowFlags() &&
               tool->windowHandle()->flags() == stock->windowHandle()->flags() &&
               toolClose->isHidden() == stock->old()->isHidden() &&
               tool->old("qt_dockwidget_floatbutton")->isHidden() ==
                   stock->old("qt_dockwidget_floatbutton")->isHidden();
    };
    std::cout << "flags widget/window restored=" << std::hex << int(tool->windowFlags()) << "/"
              << int(tool->windowHandle()->flags()) << " stock=" << int(stock->windowFlags()) << "/"
              << int(stock->windowHandle()->flags()) << std::dec << std::endl;
    if (!verify(matches(), "restored tool flags and buttons match native reference"))
        return 26;
    tool->setFloating(false);
    settle();
    if (!verify(!tool->isFloating() && tool->isVisible() && toolClose->isVisible() && toolClose->isEnabled() &&
                    tool->widget() == body && toolView->isChecked(),
                "original title works after redocking"))
        return 27;
    tool->old("qt_dockwidget_floatbutton")->click();
    settle();
    if (!verify(tool->isFloating() && matches() && tool->isVisible() && tool->widget() == body,
                "original command floats restored tool again"))
        return 28;
    return removed && reinserted ? 0 : 25;
}

// An embedded main window owns a business menu, not the MDI merge
// target. Compare with Qt's own corners before examining the adapter.
int CheckEmbeddedMenu(const QString &path) {
    using namespace styler;
    struct Editor final : QLineEdit {
        int closes{};
        void closeEvent(QCloseEvent *e) override {
            ++closes;
            e->ignore();
        }
    };
    auto flush = [] {
        QCoreApplication::processEvents();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QCoreApplication::processEvents();
    };
    auto verify = [](bool pass, const char *name) {
        std::cout << (pass ? "PASS " : "FAIL ") << name << std::endl;
        return pass;
    };
    QWidget owner;
    const auto control = reinterpret_cast<HWND>(owner.winId());
    if (!SetPropW(control, HostParentProperty, control) || !SetPropW(control, AutomaticDialogsProperty, control))
        return 2;
    for (bool managed : {false, true}) {
        QMainWindow host;
        host.setCentralWidget(new QWidget);
        auto *panel = new QDockWidget("Preview", &host);
        auto *inner = new QMainWindow;
        auto *inside = inner->menuBar();
        auto *inspect = inside->addAction("Inspect");
        auto *tool = new QPushButton("Details");
        inside->setCornerWidget(tool, Qt::TopRightCorner);
        int commands{}, details{}, outerUses{};
        QObject::connect(inspect, &QAction::triggered, [&] { ++commands; });
        QObject::connect(tool, &QPushButton::clicked, [&] { ++details; });
        auto *area = new QMdiArea;
        inner->setCentralWidget(area);
        panel->setWidget(inner);
        host.addDockWidget(Qt::BottomDockWidgetArea, panel);
        auto *edit = new Editor;
        edit->setText("original input");
        auto *doc = area->addSubWindow(edit);
        auto *system = doc->systemMenu();
        const auto actions = system->actions();
        const auto top = reinterpret_cast<HWND>(host.winId());
        if (managed && (!SetPropW(top, AdapterProperty, reinterpret_cast<HANDLE>(WidgetsAdapterId)) ||
                        !AttachFixture(path, owner, host)))
            return 3;
        host.resize(820, 550);
        host.show();
        doc->show();
        flush();
        edit->setSelection(1, 4);
        auto key = [](QWidget *row, int index) -> QAbstractButton * {
            auto *line = row ? row->layout() : nullptr;
            auto *slot = line && index < line->count() ? line->itemAt(index) : nullptr;
            auto *button = slot ? qobject_cast<QAbstractButton *>(slot->widget()) : nullptr;
            if (!button || !button->isVisible() || !button->isEnabled())
                return nullptr;
            return row->childAt(button->mapTo(row, button->rect().center())) == button ? button : nullptr;
        };
        auto row = [&] { return doc->layout()->menuBar(); };
        auto intact = [&] {
            return doc->widget() == edit && edit->selectedText() == "rigi" && panel->widget() == inner &&
                   inner->menuWidget() == inside && inside->actions().size() == 1 &&
                   inside->actions().front() == inspect && inside->cornerWidget(Qt::TopRightCorner) == tool &&
                   !inside->cornerWidget(Qt::TopLeftCorner) && tool->isVisible() && tool->isEnabled() &&
                   inspect->isEnabled() && doc->systemMenu() == system && system->actions() == actions &&
                   doc->contentsRect().contains(edit->geometry());
        };
        auto local = [&](bool maximized) {
            QStyleOptionTitleBar options;
            options.initFrom(doc);
            options.titleBarFlags = doc->windowFlags();
            options.titleBarState = doc->windowState();
            options.subControls = QStyle::SC_All;
            if (managed) {
                for (auto part : {QStyle::SC_TitleBarCloseButton, QStyle::SC_TitleBarMinButton,
                                  QStyle::SC_TitleBarMaxButton, QStyle::SC_TitleBarNormalButton})
                    if (!doc->style()->subControlRect(QStyle::CC_TitleBar, &options, part, doc).isEmpty())
                        return false;
            }
            auto *red = key(row(), 0);
            return doc->isMaximized() == maximized && doc->contentsMargins().top() > 0 &&
                   !doc->maximizedButtonsWidget() && !doc->maximizedSystemMenuIconWidget() && intact() &&
                   (managed ? red && red->x() == doc->contentsMargins().left() + 8 && key(row(), 1) && key(row(), 2)
                            : !row());
        };
        std::cout << "managed=" << managed << " Qt=" << qVersion() << std::endl;
        if (!verify(!host.menuWidget() && local(false), "original inner menu and ordinary local title"))
            return 4;
        // Docked panes and MDI children can move without moving any HWND.
        auto moveOnRelease = [&](QWidget *part, QAbstractButton *button) {
            if (!button)
                return false;
            bool moved = false;
            auto shift = QObject::connect(button, &QAbstractButton::released, part, [&] {
                const auto home = part->pos();
                part->move(home + QPoint(11, 0));
                moved = part->pos() != home;
                part->move(home);
            });
            button->click();
            QObject::disconnect(shift);
            return moved;
        };
        if (managed) {
            if (!verify(moveOnRelease(doc, key(row(), 0)) && !edit->closes && local(false),
                        "moving only the document cancels close"))
                return 14;
            if (!verify(moveOnRelease(panel, key(panel->titleBarWidget(), 0)) && panel->isVisible() && local(false),
                        "moving only the dock cancels close"))
                return 15;
        }
        struct Paints final : QObject {
            std::function<bool()> ready;
            int count{}, bad{};
            bool eventFilter(QObject *obj, QEvent *e) override {
                if (e->type() == QEvent::Paint && static_cast<QWidget *>(obj)->isMaximized()) {
                    ++count;
                    if (!ready())
                        ++bad;
                }
                return false;
            }
        } paints;
        paints.ready = [&] { return local(true); };
        doc->installEventFilter(&paints);
        const QPointer<QWidget> previous = row();
        if (managed)
            key(row(), 2)->click();
        else
            doc->showMaximized();
        doc->grab();
        const bool immediate = local(true);
        flush();
        std::cout << "top=" << doc->contentsMargins().top() << " local=" << bool(row())
                  << " outer=" << bool(host.menuWidget()) << " merged=" << bool(doc->maximizedButtonsWidget())
                  << " immediate=" << immediate << " intact=" << intact() << " settled=" << local(true)
                  << " sameRow=" << (row() == previous) << " paints=" << paints.count << " bad=" << paints.bad
                  << std::endl;
        doc->removeEventFilter(&paints);
        if (!verify(immediate && !host.menuWidget() && local(true) && paints.count && !paints.bad,
                    "maximized without outer menu keeps a valid local title on every paint"))
            return 5;
        inspect->trigger();
        tool->click();
        if (managed) {
            auto *red = key(row(), 0);
            red->click();
            if (!verify(edit->closes == 1 && local(true), "local close veto leaves both menus intact"))
                return 6;
            auto shift = QObject::connect(red, &QAbstractButton::released, doc, [=] { doc->showNormal(); });
            red->click();
            QObject::disconnect(shift);
            flush();
            if (!verify(edit->closes == 1 && local(false), "restore on release cancels the old close"))
                return 7;
        } else
            doc->showNormal();
        auto *outside = host.menuBar();
        auto *action = outside->addAction("View");
        QObject::connect(action, &QAction::triggered, [&] { ++outerUses; });
        outside->show();
        flush();
        doc->showMaximized();
        flush();
        auto *left = outside->cornerWidget(Qt::TopLeftCorner);
        auto *group = doc->maximizedButtonsWidget();
        auto *icon = doc->maximizedSystemMenuIconWidget();
        if (!verify(intact() && doc->isMaximized() && !row() && group && icon && left &&
                        group == outside->cornerWidget(Qt::TopRightCorner) &&
                        (managed ? left->isAncestorOf(icon) && key(left, 0) && key(left, 2) && group->isHidden() &&
                                       !group->isEnabled()
                                 : left == icon && group->isVisible()),
                    "only the outer menu receives merged controls"))
            return 8;
        if (managed && !verify(moveOnRelease(outside, key(left, 0)) && edit->closes == 1 && intact(),
                               "moving only the merged menu cancels close"))
            return 16;
        inspect->trigger();
        tool->click();
        action->trigger();
        if (managed)
            key(left, 2)->click();
        else
            doc->showNormal();
        flush();
        if (!verify(local(false) && !outside->cornerWidget(Qt::TopLeftCorner) &&
                        !outside->cornerWidget(Qt::TopRightCorner),
                    "outer menu releases its corners"))
            return 9;
        outside->hide();
        doc->setLayoutDirection(Qt::RightToLeft);
        doc->showMaximized();
        flush();
        if (!verify(local(true) && commands == 2 && details == 2 && outerUses == 1,
                    "hidden outer menu preserves mirrored local title and business actions"))
            return 10;
        if (managed) {
            key(row(), 2)->click();
            flush();
            if (!verify(local(false), "green restores without publishing the outer menu"))
                return 11;
            doc->showMaximized();
            flush();
            if (!verify(local(true) && DetachFixture(owner, host), "detach while maximized locally"))
                return 12;
            flush();
            if (!verify(intact() && doc->isMaximized() && !row() && !panel->titleBarWidget() &&
                            !doc->testAttribute(Qt::WA_LayoutOnEntireRect) && doc->style() == QApplication::style() &&
                            !GetPropW(top, OwnerProperty),
                        "stock document and panel restored with inner menu intact"))
                return 13;
        }
    }
    return 0;
}

// Keep the document maximized while its enclosing panel changes surface.
// Compare Qt's own choice of title before checking any managed controls.
int CheckFloatingDocumentSession(const QString &path) {
    using namespace styler;
    QWidget owner;
    auto controller = reinterpret_cast<HWND>(owner.winId());
    if (!SetPropW(controller, HostParentProperty, controller) ||
        !SetPropW(controller, AutomaticDialogsProperty, controller))
        return 2;
    auto settle = [] {
        QCoreApplication::processEvents();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QCoreApplication::processEvents();
    };
    struct Stage {
        bool floating, maximized, merged;
    };
    std::array<Stage, 7> reference{};
    for (bool managed : {false, true}) {
        QMainWindow host;
        host.setCentralWidget(new QWidget);
        auto *bar = host.menuBar();
        auto *business = bar->addAction("Inspect");
        auto *panel = new QDockWidget("Preview", &host);
        auto *inner = new QMainWindow;
        auto *area = new QMdiArea;
        inner->setCentralWidget(area);
        panel->setWidget(inner);
        host.addDockWidget(Qt::BottomDockWidgetArea, panel);
        auto *doc = area->addSubWindow(new QWidget);
        auto *body = doc->widget();
        auto *system = doc->systemMenu();
        const auto original = system->actions();
        auto top = reinterpret_cast<HWND>(host.winId());
        if (managed && (!SetPropW(top, AdapterProperty, reinterpret_cast<HANDLE>(WidgetsAdapterId)) ||
                        !AttachFixture(path, owner, host)))
            return 3;
        host.resize(800, 500);
        host.show();
        doc->show();
        settle();
        bool ok = true;
        for (int i = 0; i < int(reference.size()); ++i) {
            switch (i) {
            case 0:
                doc->showMaximized();
                break;
            case 1:
                panel->setFloating(true);
                break;
            case 2:
                doc->showNormal();
                break;
            case 3:
                doc->showMaximized();
                break;
            case 4:
                panel->setFloating(false);
                break;
            case 5:
                doc->showNormal();
                break;
            case 6:
                doc->showMaximized();
                break;
            }
            settle();
            const auto capture = qEnvironmentVariable("WC_FIXTURE_TRANSFER_DIR");
            if (!capture.isEmpty()) {
                auto *surface = doc->window();
                const auto file = QString("%1/%2-%3.png").arg(capture).arg(managed ? "managed" : "stock").arg(i);
                if (!surface->grab().save(file))
                    return 6;
            }
            auto *group = doc->maximizedButtonsWidget();
            auto *icon = doc->maximizedSystemMenuIconWidget();
            auto *corner = bar->cornerWidget(Qt::TopLeftCorner);
            auto *right = bar->cornerWidget(Qt::TopRightCorner);
            auto *row = doc->layout()->menuBar();
            Stage state{
                panel->isFloating(), doc->isMaximized(),
                bool(group && icon && right == group && corner && (corner == icon || corner->isAncestorOf(icon)))};
            if (!managed)
                reference[i] = state;
            const auto expected = reference[i];
            // In this stock fixture every visible document has either a
            // menu controller or its own painted title. A stale inset alone
            // cannot distinguish them while the panel changes surfaces.
            const bool local = !expected.maximized || expected.floating;
            auto lights = [](QWidget *slot) {
                auto *line = slot ? slot->layout() : nullptr;
                if (!line || line->count() < 3)
                    return false;
                for (int k = 0; k < 3; ++k) {
                    auto *key = qobject_cast<QAbstractButton *>(line->itemAt(k)->widget());
                    if (!key || !key->isVisible() || !key->isEnabled())
                        return false;
                }
                return true;
            };
            bool pass = doc->isVisible() && doc->widget() == body && doc->systemMenu() == system &&
                        system->actions() == original && bar->actions().size() == 1 && bar->actions()[0] == business &&
                        state.floating == expected.floating && state.maximized == expected.maximized &&
                        expected.merged != local && state.merged == expected.merged &&
                        (!managed ||
                         ((doc->contentsMargins().top() > 0) == local && body->geometry() == doc->contentsRect())) &&
                        lights(row) == (managed && local) && lights(corner) == (managed && expected.merged) &&
                        (!state.merged || (group->isHidden() == managed && group->isEnabled() != managed)) &&
                        (state.merged || (!corner && !right));
            std::cout << (pass ? "PASS " : "FAIL ") << "step=" << i << " managed=" << managed
                      << " floating=" << state.floating << " max=" << state.maximized
                      << " top=" << doc->contentsMargins().top() << " merged=" << state.merged
                      << " lights=" << lights(row) << "/" << lights(corner) << " slots=" << bool(corner) << "/"
                      << bool(right) << std::endl;
            ok &= pass;
        }
        if (managed && !DetachFixture(owner, host))
            return 4;
        if (!ok)
            return 5;
    }
    return 0;
}

// Observe only the first actual paint after each host change. Measurements
// belong to this fixture and are never supplied to the layout adapter.
struct CentralPage final : QWidget {
    QWidget *header = new QWidget;
    QLineEdit *editor = new QLineEdit("original input");
    QPushButton *menu = new QPushButton("Menu");
    QPushButton *close = nullptr;
    int clicks = 0;
    bool expected = true, observed = false, valid = false;
    QEventLoop *waiting = nullptr;

    CentralPage() {
        auto *page = new QVBoxLayout(this);
        page->setContentsMargins(0, 0, 0, 0);
        page->addWidget(header);
        page->addStretch();
        header->setObjectName("windowTitleBar");
        auto *row = new QHBoxLayout(header);
        row->setContentsMargins(0, 0, 0, 0);
        row->addWidget(menu);
        row->addWidget(editor, 1);
        for (auto name : {"minimizeButton", "maximizeButton", "closeButton"}) {
            auto *button = new QPushButton(name);
            button->setObjectName(name);
            row->addWidget(button);
            close = button;
        }
        connect(menu, &QPushButton::clicked, this, [this] { ++clicks; });
        header->installEventFilter(this);
    }
    QWidget *Lights() const {
        return header->findChild<QWidget *>("macdowsInjectedLights", Qt::FindDirectChildrenOnly);
    }
    void Expect(bool enabled) {
        expected = enabled;
        observed = valid = false;
    }
    bool eventFilter(QObject *object, QEvent *event) override {
        if (!observed && object == header && event->type() == QEvent::Paint) {
            observed = true;
            auto *lights = Lights();
            valid = expected ? lights && lights->isVisible() && lights->width() > 0 &&
                                   lights->mapTo(window(), QPoint()).x() == window()->contentsRect().left() &&
                                   close->isHidden() && !close->isEnabled()
                             : !lights && close->isVisible() && close->isEnabled();
            if (waiting)
                waiting->quit();
        }
        return false;
    }
    bool FirstPaint(const char *label) {
        if (!observed) {
            QEventLoop loop;
            waiting = &loop;
            header->update();
            QTimer::singleShot(1800, &loop, &QEventLoop::quit);
            loop.exec();
            waiting = nullptr;
        }
        std::cout << label << " paint=" << observed << " valid=" << valid << std::endl;
        return observed && valid;
    }
};

int CheckCentralTitle(const QString &path) {
    QWidget owner;
    QMainWindow window;
    window.setWindowFlags(Qt::Window | Qt::FramelessWindowHint | Qt::WindowSystemMenuHint | Qt::WindowCloseButtonHint |
                          Qt::WindowMinMaxButtonsHint);
    window.resize(840, 420);
    auto *first = new CentralPage;
    window.setCentralWidget(first);
    first->header->setFixedWidth(420);
    if (AttachFixture(path, owner, window) || !first->close->isEnabled())
        return 2;
    first->header->setMaximumWidth(QWIDGETSIZE_MAX);
    first->header->setMinimumWidth(0);
    first->layout()->setAlignment(Qt::AlignHCenter);
    if (AttachFixture(path, owner, window) || !first->close->isEnabled())
        return 11;
    first->layout()->setAlignment(Qt::Alignment{});
    auto *tools = window.addToolBar("Tools");
    if (AttachFixture(path, owner, window) || !first->close->isEnabled())
        return 3;
    window.removeToolBar(tools);
    delete tools;
    if (!AttachFixture(path, owner, window))
        return 4;
    window.show();
    if (!first->FirstPaint("central title"))
        return 5;
    auto original = QPointer(first->Lights());
    first->Expect(true);
    first->editor->setText("preserved");
    first->setLayoutDirection(Qt::RightToLeft);
    first->menu->click();
    if (!first->FirstPaint("mirrored") || !original || first->Lights() != original || first->clicks != 1 ||
        first->editor->text() != "preserved")
        return 6;
    first->Expect(false);
    auto *dock = new QDockWidget("Sidebar", &window);
    window.addDockWidget(Qt::LeftDockWidgetArea, dock);
    dock->show();
    if (!first->FirstPaint("side pane declined"))
        return 7;
    first->Expect(true);
    window.removeDockWidget(dock);
    delete dock;
    if (!first->FirstPaint("whole row recovered"))
        return 8;
    std::unique_ptr<QWidget> previous(window.takeCentralWidget());
    auto *next = new CentralPage;
    window.setCentralWidget(next);
    next->show();
    if (!next->FirstPaint("new central page") || first->Lights() || first->close->isHidden() ||
        !first->close->isEnabled() || first->editor->text() != "preserved")
        return 9;
    if (!DetachFixture(owner, window) || next->Lights() || !next->close->isEnabled() || !next->close->isVisible())
        return 10;
    std::cout << "PASS original menu, input, fixed-width and toolbar rejection, page replacement and detach"
              << std::endl;
    return 0;
}

// Check the framework's dedicated titleBarWidget slot, including the same
// direct child returning from a docked state. Only the fixture observes bounds.
struct DockHeader final : QWidget {
    QPushButton *close = new QPushButton("Hide");
    QPushButton *pin = new QPushButton("Dock");
    QLineEdit *input = new QLineEdit("Tool input");
    int calls{};
    bool painted{}, valid{}, expected{};
    QEventLoop *loop{};
    explicit DockHeader(QDockWidget &dock) {
        auto *box = new QHBoxLayout(this);
        box->setContentsMargins(0, 0, 0, 0);
        box->addWidget(input, 1);
        box->addWidget(pin);
        close->setObjectName("closeButton");
        box->addWidget(close);
        connect(close, &QPushButton::clicked, this, [this, &dock] {
            ++calls;
            dock.close();
        });
        connect(pin, &QPushButton::clicked, this, [&dock] { dock.setFloating(false); });
    }
    QWidget *Lights() const {
        return findChild<QWidget *>("macdowsInjectedLights", Qt::FindDirectChildrenOnly);
    }
    void Expect(bool mounted) {
        painted = valid = false;
        expected = mounted;
    }
    void paintEvent(QPaintEvent *event) override {
        if (!painted) {
            painted = true;
            auto *group = Lights();
            int visible = 0;
            if (group)
                for (auto *button : group->findChildren<QAbstractButton *>(QString(), Qt::FindDirectChildrenOnly))
                    visible += button->isVisible();
            const auto hwnd = reinterpret_cast<HWND>(window()->internalWinId());
            wchar_t cls[128]{}, parentCls[128]{};
            GetClassNameW(hwnd, cls, 128);
            GetClassNameW(GetWindow(hwnd, GW_OWNER), parentCls, 128);
            std::cout << "dock classes=" << QString::fromWCharArray(cls).toStdString() << "/"
                      << QString::fromWCharArray(parentCls).toStdString() << std::endl;
            std::cout << "dock first paint expected=" << expected << " tool=" << (window()->windowType() == Qt::Tool)
                      << " frameless=" << window()->windowFlags().testFlag(Qt::FramelessWindowHint)
                      << " style=" << std::hex << GetWindowLongPtrW(hwnd, GWL_STYLE)
                      << " ex=" << GetWindowLongPtrW(hwnd, GWL_EXSTYLE) << std::dec
                      << " captionLength=" << GetWindowTextLengthW(hwnd) << " lights=" << visible
                      << " slotLeft=" << mapTo(window(), QPoint()).x()
                      << " localLeft=" << (group ? group->mapTo(this, QPoint()).x() : -1) << std::endl;
            valid = input->isEnabled() && pin->isEnabled() &&
                    (expected ? visible == 1 && group->mapTo(this, QPoint()).x() == 0 && group->width() > 0 &&
                                    close->isHidden() && !close->isEnabled()
                              : !group && close->isVisible() && close->isEnabled());
            if (loop)
                loop->quit();
        }
        QWidget::paintEvent(event);
    }
    bool First(const char *operation) {
        if (!painted) {
            QEventLoop wait;
            loop = &wait;
            update();
            QTimer::singleShot(1800, &wait, &QEventLoop::quit);
            wait.exec();
            loop = nullptr;
        }
        std::cout << (painted && valid ? "PASS " : "FAIL ") << operation << std::endl;
        return painted && valid;
    }
};

struct DockWindow final : QMainWindow {
    CentralPage page;
    QDockWidget *dock{};
    DockHeader *bar{};
    QPushButton *bodyButton{};
    const bool nativeMain;
    bool untitled{};
    bool MainIntact() const {
        if (!nativeMain)
            return page.Lights() != nullptr;
        const auto hwnd = reinterpret_cast<HWND>(internalWinId());
        return !page.Lights() && GetPropW(hwnd, styler::OwnerProperty) && QtMainFrameReady(hwnd);
    }
    explicit DockWindow(bool native = false) : nativeMain(native) {
        setWindowTitle("Qt Widgets / floating title");
        if (!nativeMain)
            setWindowFlags(Qt::Window | Qt::FramelessWindowHint | Qt::WindowSystemMenuHint | Qt::WindowCloseButtonHint |
                           Qt::WindowMinMaxButtonsHint);
        // This header leaves CentralPage. Its original paint observer measures
        // against that old window, which is no longer an ancestor in Qt 6.4.
        page.header->removeEventFilter(&page);
        if (!nativeMain)
            setMenuWidget(page.header);
        setCentralWidget(new QWidget);
        resize(860, 470);
        dock = new QDockWidget("Tools", this);
        auto *body = new QWidget;
        body->setObjectName("windowTitleBar");
        bodyButton = new QPushButton("Close document");
        bodyButton->setObjectName("closeButton");
        (new QHBoxLayout(body))->addWidget(bodyButton);
        dock->setWidget(body);
        addDockWidget(Qt::LeftDockWidgetArea, dock);
        bar = new DockHeader(*dock);
        dock->setTitleBarWidget(bar);
    }
    bool nativeEvent(const QByteArray &type, void *event, NativeEventResult *result) override {
        const auto &msg = *static_cast<MSG *>(event);
        if (msg.message != WM_APP + 84)
            return QMainWindow::nativeEvent(type, event, result);
        *result = 0;
        switch (msg.wParam) {
        case 1:
            bar->Expect(true);
            if (dock->isFloating())
                dock->show();
            else
                dock->setFloating(true);
            if (dock->isFloating() && bar->First("float") && MainIntact()) {
                const auto hwnd = reinterpret_cast<HWND>(dock->internalWinId());
                if (untitled) {
                    if (GetWindowTextLengthW(hwnd) != 0)
                        break;
                    auto *lights = bar->Lights();
                    dock->setWindowTitle("Renamed tools");
                    if (!GetWindowTextLengthW(hwnd) || bar->Lights() != lights)
                        break;
                    dock->setWindowTitle(QString());
                    QCoreApplication::processEvents();
                    if (GetWindowTextLengthW(hwnd) || bar->Lights() != lights || !bar->close->isHidden() ||
                        bar->close->isEnabled())
                        break;
                    std::cout << "PASS untitled tool keeps its controls when renamed and cleared" << std::endl;
                }
                *result = dock->internalWinId();
            }
            break;
        case 2:
            bar->Expect(false);
            bar->pin->click();
            *result = !dock->isFloating() && bar->First("dock") && MainIntact();
            if (nativeMain) {
                untitled = true;
                dock->setWindowTitle(QString());
            }
            break;
        case 3:
            if (auto *lights = bar->Lights())
                if (auto *red = lights->findChild<QAbstractButton *>())
                    red->click();
            *result = !dock->isVisible() && bar->calls == 1 && MainIntact();
            break;
        case 4:
            *result = !bar->Lights() && bar->close->isEnabled() && !bar->close->isHidden() && !page.Lights() &&
                      (nativeMain ? QtMainFrameReturned(reinterpret_cast<HWND>(internalWinId()))
                                  : page.close->isEnabled() && page.close->isVisible()) &&
                      bodyButton->isEnabled() && bar->pin->isEnabled();
            break;
        case 5: {
            // A plain tool can have a title-like strip and a document close action.
            // Both must stay untouched even when it shares this dock's owner.
            QWidget auxiliary(this, Qt::Tool | Qt::FramelessWindowHint);
            // No caption text, like the next floating instance of the real dock.
            auxiliary.setWindowTitle(QString());
            auto *actions = new QWidget;
            actions->setObjectName("windowTitleBar");
            auto *button = new QPushButton("Close document");
            button->setObjectName("closeButton");
            (new QHBoxLayout(actions))->addWidget(button);
            (new QVBoxLayout(&auxiliary))->addWidget(actions);
            auxiliary.show();
            QCoreApplication::processEvents();
            const auto hwnd = reinterpret_cast<HWND>(auxiliary.internalWinId());
            std::cout << "plain tool captionLength=" << GetWindowTextLengthW(hwnd) << std::endl;
            *result = !GetWindowTextLengthW(hwnd) && button->isEnabled() && button->isVisible() &&
                      !GetPropW(hwnd, styler::OwnerProperty) &&
                      !actions->findChild<QWidget *>("macdowsInjectedLights") && MainIntact();
            break;
        }
        }
        return true;
    }
};

int CheckDockSlot(const QString &path) {
    using namespace styler;
    QWidget owner;
    DockWindow host;
    auto &page = host.page;
    auto *dock = host.dock;
    auto *bar = host.bar;
    auto *bodyButton = host.bodyButton;
    auto controller = reinterpret_cast<HWND>(owner.winId());
    auto top = reinterpret_cast<HWND>(host.winId());
    if (!SetPropW(controller, HostParentProperty, controller) ||
        !SetPropW(controller, AutomaticDialogsProperty, controller) ||
        !SetPropW(top, AdapterProperty, reinterpret_cast<HANDLE>(WidgetsAdapterId)) ||
        !AttachFixture(path, owner, host))
        return 2;
    std::cout << "attached original parent, Qt " << qVersion() << std::endl;
    host.show();
    if (!bar->First("docked panel unchanged") || !page.Lights())
        return 3;
    bar->Expect(true);
    dock->setFloating(true);
    if (!bar->First("first automatic float") || !bodyButton->isVisible() || !bodyButton->isEnabled())
        return 4;
    if (GetPropW(reinterpret_cast<HWND>(dock->winId()), OwnerProperty) != controller ||
        GetPropW(top, QtOwnedPendingProperty) != controller)
        return 5;
    bar->input->selectAll();
    bar->Expect(true);
    dock->setLayoutDirection(Qt::RightToLeft);
    if (!bar->First("mirrored tool retains input") || bar->input->selectedText() != "Tool input")
        return 6;
    // A held button can receive more pointer moves before the actual
    // release. The framework must not re-arm a revoked close on re-entry.
    QPointer<QAbstractButton> originalRed = bar->Lights()->findChild<QAbstractButton *>();
    if (!originalRed || !originalRed->isVisible())
        return 18;
    auto pointer = [&](QEvent::Type type, bool inside = true) {
        if (!originalRed)
            return;
        const QPoint local = inside ? originalRed->rect().center()
                                    : originalRed->mapFromGlobal(bar->input->mapToGlobal(bar->input->rect().center()));
        QMouseEvent event(type, local, originalRed->mapTo(dock, local), originalRed->mapToGlobal(local),
                          type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                          type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, Qt::NoModifier);
        QCoreApplication::sendEvent(originalRed, &event);
    };
    pointer(QEvent::MouseButtonPress);
    if (!originalRed || !originalRed->isDown())
        return 19;
    pointer(QEvent::MouseMove, false);
    if (!originalRed || originalRed->isDown())
        return 21;
    pointer(QEvent::MouseMove);
    if (!originalRed || !originalRed->isDown())
        return 22;
    std::cout << "ordinary mouse leave and return retained press" << std::endl;
    const auto originalFeatures = dock->features();
    dock->setFeatures(originalFeatures & ~QDockWidget::DockWidgetClosable);
    dock->setFeatures(originalFeatures);
    const bool cancelled = originalRed && !originalRed->isDown();
    pointer(QEvent::MouseMove);
    const bool rearmed = originalRed && originalRed->isDown();
    pointer(QEvent::MouseButtonRelease);
    std::cout << "close revoked cancelled=" << cancelled << " rearmed=" << rearmed << " calls=" << bar->calls
              << " visible=" << dock->isVisible() << std::endl;
    if (!cancelled || rearmed || !originalRed || bar->calls || !dock->isVisible() ||
        bar->input->selectedText() != "Tool input")
        return 20;
    auto features = dock->features();
    bar->Expect(false);
    dock->setFeatures(features & ~QDockWidget::DockWidgetClosable);
    if (!bar->First("non-closable feature restores original controls"))
        return 7;
    bar->Expect(true);
    dock->setFeatures(features);
    if (!bar->First("close capability restored"))
        return 8;
    auto *next = new DockHeader(*dock);
    next->Expect(true);
    dock->setTitleBarWidget(next);
    if (!next->First("replacement title takes effect before paint") || bar->Lights() || !bar->close->isEnabled() ||
        bar->close->isHidden())
        return 9;
    next->Expect(false);
    next->pin->click();
    if (dock->isFloating() || !next->First("original dock command and restored title"))
        return 10;
    next->Expect(true);
    dock->setFloating(true);
    if (!next->First("second automatic float"))
        return 11;
    auto *red = next->Lights()->findChild<QAbstractButton *>();
    if (!red)
        return 12;
    red->click();
    if (next->calls != 1 || dock->isVisible() || !host.isVisible() || !page.Lights())
        return 13;
    next->Expect(true);
    dock->show();
    if (!next->First("reopen after original close action"))
        return 14;
    if (!DetachFixture(owner, *dock) || next->Lights() || !next->close->isEnabled() || next->close->isHidden() ||
        !DetachFixture(owner, host))
        return 15;
    dock->setFeatures(features | QDockWidget::DockWidgetVerticalTitleBar);
    if (AttachFixture(path, owner, *dock) || next->Lights())
        return 16;
    dock->setFeatures(features);
    dock->setTitleBarWidget(nullptr);
    if (AttachFixture(path, owner, *dock) || !bodyButton->isEnabled())
        return 17;
    std::cout << "PASS dock detach, vertical and built-in titles untouched" << std::endl;
    return 0;
}

int CheckFocusHandoff(const QString &path) {
    QWidget owner;
    Browser window;
    window.show();
    QApplication::processEvents();
    auto *close = window.findChild<QPushButton *>("closeButton");
    auto *menu = window.findChild<QPushButton *>("fixtureMenuButton");
    auto *minimize = window.findChild<QPushButton *>("minimizeButton");
    auto *input = window.findChild<QLineEdit *>("addressField");
    if (!close || !menu || !minimize || !input)
        return 2;
    minimize->setFocusPolicy(Qt::NoFocus);
    QWidget::setTabOrder(menu, close);
    QWidget::setTabOrder(close, input);
    const auto nextTab = [](QWidget *widget) -> QWidget * {
        for (auto *next = widget->nextInFocusChain(); next && next != widget; next = next->nextInFocusChain())
            if (next->isVisible() && next->isEnabled() && (next->focusPolicy() & Qt::TabFocus))
                return next;
        return nullptr;
    };
    close->setFocus(Qt::TabFocusReason);
    if (window.focusWidget() != close || nextTab(menu) != close || nextTab(close) != input ||
        !AttachFixture(path, owner, window))
        return 3;
    auto *strip = window.findChild<QWidget *>("macdowsInjectedLights");
    if (!strip || !strip->layout() || strip->layout()->count() != 3)
        return 4;
    auto *red = strip->layout()->itemAt(0)->widget();
    auto *yellow = strip->layout()->itemAt(1)->widget();
    const bool received = window.focusWidget() == red && close->isHidden() && !close->isEnabled();
    const bool policy = yellow->focusPolicy() == Qt::NoFocus && red->focusPolicy() == close->focusPolicy();
    const bool order = nextTab(menu) == red && nextTab(red) == input;
    red->setFocus(Qt::TabFocusReason);
    const bool returned = window.focusWidget() == red && DetachFixture(owner, window) &&
                          window.focusWidget() == close && close->isVisible() && close->isEnabled() &&
                          nextTab(menu) == close && nextTab(close) == input;
    std::cout << "focus to red=" << received << " policy retained=" << policy << " tab order=" << order
              << " restored to original close=" << returned << std::endl;
    input->setFocus();
    input->setSelection(0, 5);
    const auto selection = input->selectedText();
    if (!AttachFixture(path, owner, window))
        return 5;
    const bool editing = window.focusWidget() == input && !selection.isEmpty() && input->selectedText() == selection;
    menu->setFocus();
    const bool kept = DetachFixture(owner, window) && window.focusWidget() == menu;
    std::cout << "input and selection=" << editing << " later menu focus retained=" << kept << std::endl;
    return received && policy && order && returned && editing && kept ? 0 : 1;
}

int CheckMenuSlot(const QString &path) {
    QWidget owner;
    Browser host;
    Browser dialog(&host, Qt::Dialog);
    auto *layout = dialog.layout();
    auto *header = dialog.findChild<QWidget *>("windowTitleBar");
    auto *close = header->findChild<QPushButton *>("closeButton");
    auto *tabs = header->findChild<QTabBar *>();
    auto *input = dialog.findChild<QLineEdit *>("addressField");
    auto *menu = header->findChild<QPushButton *>("fixtureMenuButton");
    layout->removeWidget(header);
    auto *bar = new QMenuBar(&dialog);
    bar->setObjectName("windowTitleBar");
    bar->addAction("Document");
    layout->setMenuBar(bar);
    if (AttachFixture(path, owner, dialog) || !close->isEnabled() || !bar->isEnabled())
        return 2;
    layout->setMenuBar(header);
    delete bar;
    if (!AttachFixture(path, owner, dialog))
        return 3;
    dialog.show();
    auto *group = header->findChild<QWidget *>("macdowsInjectedLights");
    auto count = [&] {
        int visible = 0;
        for (auto *light : group->findChildren<QAbstractButton *>(QString(), Qt::FindDirectChildrenOnly))
            if (light->isVisible())
                ++visible;
        return visible;
    };
    if (dialog.FirstTitlePaint() != 2 || !group || count() != 1 ||
        GetWindow(reinterpret_cast<HWND>(dialog.winId()), GW_OWNER) != reinterpret_cast<HWND>(host.winId()))
        return 4;
    std::cout << "PASS owned menu slot, one close light on first paint" << std::endl;
    const QPointer original(group);
    input->setText("kept");
    int actions = 0;
    QObject::connect(menu, &QPushButton::clicked, [&] { ++actions; });
    tabs->setCurrentIndex(1);
    menu->click();
    dialog.ExpectTitlePaint();
    dialog.setLayoutDirection(Qt::RightToLeft);
    tabs->update();
    if (dialog.FirstTitlePaint() != 2 || !original || count() != 1 || actions != 1 || tabs->currentIndex() != 1 ||
        input->text() != "kept")
        return 5;
    std::cout << "PASS mirrored menu slot, original tab, menu command and input" << std::endl;
    dialog.ExpectTitlePaint();
    auto *optional = new QPushButton("Minimize");
    optional->setObjectName("windowMinimizeButton");
    header->layout()->addWidget(optional);
    tabs->update();
    if (dialog.FirstTitlePaint() != 2 || !original || count() != 2 || !optional->isHidden() || optional->isEnabled())
        return 6;
    dialog.ExpectTitlePaint();
    delete optional;
    tabs->update();
    if (dialog.FirstTitlePaint() != 2 || !original || count() != 1 || !close->isHidden())
        return 7;
    std::cout << "PASS optional slot removed without a stale light" << std::endl;
    // The host keeps the retired title alive while installing a fresh bar.
    header->hide();
    auto *next = new QWidget(&dialog);
    next->setObjectName("windowTitleBar");
    auto *row = new QHBoxLayout(next);
    row->setContentsMargins(0, 0, 0, 0);
    auto *label = new QLabel("Dialog");
    row->addWidget(label, 1);
    auto *replacement = new QPushButton("Close");
    replacement->setObjectName("closeButton");
    row->addWidget(replacement);
    int closeClicks = 0;
    QObject::connect(replacement, &QPushButton::clicked, [&] { ++closeClicks; });
    dialog.ExpectTitlePaint();
    label->installEventFilter(&dialog);
    layout->setMenuBar(next);
    next->show();
    if (dialog.FirstTitlePaint() != 2)
        return 11;
    auto *updated = next->findChild<QWidget *>("macdowsInjectedLights");
    if (original || !close->isEnabled() || !updated || !replacement->isHidden() || replacement->isEnabled() ||
        updated->mapTo(&dialog, QPoint()).x() != dialog.contentsRect().left() || input->text() != "kept")
        return 8;
    auto *red = qobject_cast<QAbstractButton *>(updated->layout()->itemAt(0)->widget());
    if (!red || !red->isVisible())
        return 9;
    red->click();
    if (closeClicks != 1 || !DetachFixture(owner, dialog) || !replacement->isVisible() || !replacement->isEnabled() ||
        next->findChild<QWidget *>("macdowsInjectedLights"))
        return 10;
    std::cout << "PASS first paint of replacement menu slot, new close once and detach" << std::endl;
    return 0;
}

// A skin may reuse both command widgets without changing the layout.
// Exercise activation before the queued refresh and across a held key.
// Simulate a modal system command on a disposable title. Keep the owner
// process alive so only destruction of its HWND can release this adapter.
class OwnerCommandPage final : public Browser, public QAbstractNativeEventFilter {
  public:
    std::unique_ptr<QWidget> owner = std::make_unique<QWidget>();
    HWND target{};
    UINT exited = RegisterWindowMessageW(L"Macdows.WindowStyler.AdapterOwnerExited.v1");
    bool inside{}, retained{};
    int notifications{}, nested{}, timers{};
    std::function<void()> duringCommand;
    bool nativeEventFilter(const QByteArray &, void *event, NativeEventResult *) override {
        auto &msg = *static_cast<MSG *>(event);
        if (msg.hwnd == target) {
            if (msg.message == exited) {
                ++notifications;
                if (inside)
                    ++nested;
            }
            if (inside && msg.message == WM_TIMER)
                ++timers;
        }
        return false;
    }
    bool nativeEvent(const QByteArray &type, void *event, NativeEventResult *result) override {
        auto &msg = *static_cast<MSG *>(event);
        if (msg.message != WM_SYSCOMMAND || msg.wParam != SC_KEYMENU || !owner)
            return Browser::nativeEvent(type, event, result);
        inside = true;
        if (duringCommand)
            duringCommand();
        else
            owner.reset();
        QEventLoop modal;
        QTimer::singleShot(450, &modal, &QEventLoop::quit);
        modal.exec();
        retained = GetPropW(target, styler::OwnerProperty) && GetPropW(target, styler::InlineProperty);
        inside = false;
        *result = 0;
        return true;
    }
};

int CheckOwnerCommand(const QString &path) {
    OwnerCommandPage page;
    page.target = reinterpret_cast<HWND>(page.winId());
    if (!AttachFixture(path, *page.owner, page))
        return 2;
    page.show();
    if (page.FirstTitlePaint() != 2)
        return 3;
    qApp->installNativeEventFilter(&page);
    SendMessageW(page.target, WM_SYSCOMMAND, SC_KEYMENU, 0);
    QEventLoop unwind;
    QTimer::singleShot(220, &unwind, &QEventLoop::quit);
    unwind.exec();
    qApp->removeNativeEventFilter(&page);
    auto *close = page.findChild<QPushButton *>("closeButton");
    const bool restored = !GetPropW(page.target, styler::OwnerProperty) &&
                          !GetPropW(page.target, styler::InlineProperty) && close && close->isVisible() &&
                          close->isEnabled() && !page.findChild<QWidget *>("macdowsInjectedLights");
    std::cout << "owner notifications=" << page.notifications << " nested=" << page.nested
              << " nested window timers=" << page.timers << " retained=" << page.retained << " restored=" << restored
              << std::endl;
    return page.nested == 1 && page.notifications == 2 && !page.timers && page.retained && restored ? 0 : 4;
}

#ifdef STYLER_TEST_SESSION
struct RestoreMessages {
    unsigned sync{}, queued{};
    static LRESULT CALLBACK Observe(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR data) {
        auto &counts = *reinterpret_cast<RestoreMessages *>(data);
        if (m == styler::DetachMessage())
            ++counts.sync;
        if (m == styler::QueuedDetachMessage())
            ++counts.queued;
        return DefSubclassProc(h, m, w, l);
    }
};
// Keep the target inside a modal command while the actual helper exits.
// The GUI must pump messages during cross-process calls from the worker.
int CheckStopCommand(bool manual) {
    using namespace styler;
    OwnerCommandPage page;
    const auto h = page.target = reinterpret_cast<HWND>(page.winId());
    const auto controller = reinterpret_cast<HWND>(page.owner->winId());
    page.show();
    RestoreMessages messages;
    QEventLoop run;
    bool observed{}, stopped{}, busy{}, exited{};
    HANDLE process{};
    HANDLE entered = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!entered)
        return 2;
    page.duringCommand = [&] { SetEvent(entered); };
    std::thread worker([&] {
        auto session = std::make_unique<GuardedSession>(controller);
        process = OpenProcess(SYNCHRONIZE, FALSE, session->HostPid());
        const auto result = session->Apply(h);
        if (result.ok && process) {
            QMetaObject::invokeMethod(
                &page,
                [&] {
                    observed = GetPropW(h, OwnerLeaseProperty) &&
                               SetWindowSubclass(h, RestoreMessages::Observe, 1, DWORD_PTR(&messages));
                    SendMessageW(h, WM_SYSCOMMAND, SC_KEYMENU, 0);
                    stopped = WaitForSingleObject(process, 0) == WAIT_OBJECT_0;
                },
                Qt::QueuedConnection);
            if (WaitForSingleObject(entered, 2000) == WAIT_OBJECT_0)
                busy = (!manual || !session->Restore(h).ok) && session->Owns(h);
        } else
            std::wcerr << result.message << std::endl;
        session.reset();
        exited = process && WaitForSingleObject(process, 3500) == WAIT_OBJECT_0;
        QMetaObject::invokeMethod(&run, &QEventLoop::quit, Qt::QueuedConnection);
    });
    run.exec();
    worker.join();
    CloseHandle(entered);
    if (process)
        CloseHandle(process);
    if (auto *lights = page.findChild<QWidget *>("macdowsInjectedLights")) {
        QEventLoop unwind;
        QObject::connect(lights, &QObject::destroyed, &unwind, &QEventLoop::quit);
        QTimer::singleShot(1000, &unwind, &QEventLoop::quit);
        unwind.exec();
    }
    if (observed)
        RemoveWindowSubclass(h, RestoreMessages::Observe, 1);
    auto *close = page.findChild<QPushButton *>("closeButton");
    const bool restored = !GetPropW(h, OwnerProperty) && !GetPropW(h, OwnerLeaseProperty) && close &&
                          close->isVisible() && close->isEnabled() &&
                          !page.findChild<QWidget *>("macdowsInjectedLights");
    std::cout << "stop in command manual=" << manual << " sync=" << messages.sync << " queued=" << messages.queued
              << " busy=" << busy << " retained=" << page.retained << " stoppedDuringCommand=" << stopped
              << " exited=" << exited << " restored=" << restored << std::endl;
    return observed && busy && page.retained && stopped && exited && restored && messages.sync == 1 &&
                   messages.queued == 1
               ? 0
               : 5;
}

int CheckRestoreCommand(const QString &path) {
    using namespace styler;
    RestoreMessages messages;
    OwnerCommandPage page;
    page.target = reinterpret_cast<HWND>(page.winId());
    const auto h = page.target;
    const auto owner = reinterpret_cast<HWND>(page.owner->winId());
    Session session(owner);
    if (!AttachFixture(path, *page.owner, page))
        return 2;
    const auto old = GetPropW(h, OwnerLeaseProperty);
    if (!DetachFixture(*page.owner, page) || !AttachFixture(path, *page.owner, page))
        return 3;
    const auto lease = GetPropW(h, OwnerLeaseProperty);
    // Same HWND and controller, but an earlier attachment. Neither a stale
    // request nor one from an unrelated owner may tear down the new title.
    if (old && lease) {
        SendMessageW(h, QueuedDetachMessage(), WPARAM(owner), LPARAM(old));
        SendMessageW(h, DetachMessage(), WPARAM(owner), LPARAM(old));
        SendMessageW(h, QueuedDetachMessage(), WPARAM(h), LPARAM(lease));
        SendMessageW(h, QueuedDetachMessage(), WPARAM(owner), 0);
    }
    page.show();
    const bool guarded = lease && old && old != lease && GetPropW(h, OwnerLeaseProperty) == lease;
    if (!session.Owns(h) || page.FirstTitlePaint() != 2 ||
        !SetWindowSubclass(h, RestoreMessages::Observe, 1, DWORD_PTR(&messages)))
        return 4;
    bool pending{};
    ULONGLONG elapsed{};
    page.duringCommand = [&] {
        const auto begin = GetTickCount64();
        const auto result = session.Restore(h);
        elapsed = GetTickCount64() - begin;
        pending = !result.ok && session.Owns(h);
    };
    QEventLoop unwind;
    auto *lights = page.findChild<QWidget *>("macdowsInjectedLights");
    if (!lights)
        return 6;
    QObject::connect(lights, &QObject::destroyed, &unwind, &QEventLoop::quit);
    qApp->installNativeEventFilter(&page);
    SendMessageW(h, WM_SYSCOMMAND, SC_KEYMENU, 0);
    MSG msg{};
    const bool posted = PeekMessageW(&msg, h, page.exited, page.exited, PM_NOREMOVE) != FALSE;
    if (session.Owns(h)) {
        QTimer::singleShot(1000, &unwind, &QEventLoop::quit);
        unwind.exec();
    }
    qApp->removeNativeEventFilter(&page);
    RemoveWindowSubclass(h, RestoreMessages::Observe, 1);
    auto *close = page.findChild<QPushButton *>("closeButton");
    const bool restored = !session.Owns(h) && !GetPropW(h, OwnerLeaseProperty) && !GetPropW(h, InlineProperty) &&
                          close && close->isVisible() && close->isEnabled() &&
                          !page.findChild<QWidget *>("macdowsInjectedLights") && IsWindow(owner);
    std::cout << "manual restore guarded=" << guarded << " sync=" << messages.sync << " posted=" << posted
              << " queued=" << messages.queued << " elapsedMs=" << elapsed << " pending=" << pending
              << " retained=" << page.retained << " resumed=" << page.notifications << " nested=" << page.nested
              << " timers=" << page.timers << " restored=" << restored << std::endl;
    return guarded && messages.sync == 1 && messages.queued == 1 && pending && page.retained &&
                   page.notifications == 1 && !page.nested && !page.timers && restored
               ? 0
               : 5;
}
#endif

int CheckCommandHandoff(const QString &path) {
    QWidget owner;
    CentralPage page;
    page.setWindowFlags(Qt::Window | Qt::FramelessWindowHint | Qt::WindowSystemMenuHint | Qt::WindowCloseButtonHint |
                        Qt::WindowMinMaxButtonsHint);
    page.resize(740, 400);
    if (!AttachFixture(path, owner, page))
        return 2;
    page.editor->setFocus(Qt::OtherFocusReason);
    page.show();
    if (!page.FirstPaint("command handoff"))
        return 3;
    auto *first = page.close;
    auto *second = page.header->findChild<QPushButton *>("minimizeButton");
    const QPointer group(page.Lights());
    const QPointer red(qobject_cast<QAbstractButton *>(group->layout()->itemAt(0)->widget()));
    if (!second || !red)
        return 4;
    int a = 0, b = 0;
    QObject::connect(first, &QPushButton::clicked, [&] { ++a; });
    QObject::connect(second, &QPushButton::clicked, [&] { ++b; });
    page.editor->setSelection(0, 8);
    QObject::connect(page.editor, &QLineEdit::selectionChanged, &page, [&] {
        std::cout << "selection changed at " << page.editor->selectionStart() << " focus=" << page.editor->hasFocus()
                  << std::endl;
    });
    if (page.editor->selectedText() != "original")
        return 11;
    const auto swap = [&](QPushButton *next, QPushButton *previous) {
        page.Expect(true);
        previous->setObjectName("minimizeButton");
        next->setObjectName("closeButton");
        page.close = next;
    };
    swap(second, first);
    red->click();
    const int before = a + b;
    if (!page.FirstPaint("reassigned before dispatch") || !red || page.Lights() != group)
        return 5;
    a = b = 0;
    QKeyEvent press(QEvent::KeyPress, Qt::Key_Space, Qt::NoModifier);
    QApplication::sendEvent(red, &press);
    if (!red->isDown())
        return 6;
    swap(first, second);
    if (!page.FirstPaint("reassigned while pressed") || !red || page.Lights() != group)
        return 7;
    QKeyEvent release(QEvent::KeyRelease, Qt::Key_Space, Qt::NoModifier);
    QApplication::sendEvent(red, &release);
    std::cout << "pending wrong command=" << before << " held wrong command=" << a + b << std::endl;
    if (before || a || b || red->isDown())
        return 8;
    // The host can open a modal child from released(), before clicked().
    // The title, action and final enabled state are unchanged in this case.
    const auto hwnd = reinterpret_cast<HWND>(page.internalWinId());
    bool blocked = false;
    auto popup = QObject::connect(red, &QAbstractButton::released, &page, [&] {
        QWindow dialog;
        dialog.setTransientParent(page.windowHandle());
        dialog.setModality(Qt::WindowModal);
        dialog.show();
        blocked = QGuiApplication::modalWindow() == &dialog && !IsWindowEnabled(hwnd);
        dialog.hide();
    });
    red->click();
    QObject::disconnect(popup);
    std::cout << "modal on release blocked=" << blocked << " stale commands=" << a + b << std::endl;
    if (!blocked || !IsWindowEnabled(hwnd) || a || b || !red || red->isDown())
        return 12;
    red->click();
    page.menu->click();
    std::cout << "fresh=" << a << " other=" << b << " menu=" << page.clicks
              << " input=" << page.editor->text().toStdString()
              << " selection=" << page.editor->selectedText().toStdString()
              << " first hidden/disabled=" << first->isHidden() << '/' << !first->isEnabled()
              << " second hidden/disabled=" << second->isHidden() << '/' << !second->isEnabled() << std::endl;
    if (a != 1 || b || page.clicks != 1 || page.editor->selectedText() != "original" || !first->isHidden() ||
        first->isEnabled() || !second->isHidden() || second->isEnabled())
        return 9;
    if (!DetachFixture(owner, page) || !first->isEnabled() || !second->isEnabled() || first->isHidden() ||
        second->isHidden() || page.Lights())
        return 10;
    std::cout << "PASS fresh close once, retained strip, menu and selection, detach" << std::endl;
    return 0;
}

// The final widget pointers and names may be identical after a skin reset.
// A press that started on the previous command must not survive that reset.
int CheckTransientTitle(const QString &path) {
    QWidget owner;
    CentralPage page;
    page.setWindowFlags(Qt::Window | Qt::FramelessWindowHint | Qt::WindowSystemMenuHint | Qt::WindowCloseButtonHint |
                        Qt::WindowMinMaxButtonsHint);
    page.resize(740, 400);
    if (!AttachFixture(path, owner, page))
        return 2;
    page.show();
    if (!page.FirstPaint("initial"))
        return 3;
    const QPointer group(page.Lights());
    const QPointer red(qobject_cast<QAbstractButton *>(group->layout()->itemAt(0)->widget()));
    auto *row = qobject_cast<QHBoxLayout *>(page.header->layout());
    if (!red || !row)
        return 4;
    int closes = 0;
    QObject::connect(page.close, &QPushButton::clicked, [&] { ++closes; });
    auto key = [&](QEvent::Type type) {
        QKeyEvent event(type, Qt::Key_Space, Qt::NoModifier);
        QApplication::sendEvent(red.data(), &event);
    };
    key(QEvent::KeyPress);
    if (!red->isDown())
        return 5;
    page.close->setObjectName("temporaryAction");
    page.close->setObjectName("closeButton");
    key(QEvent::KeyRelease);
    const int renamed = closes;
    closes = 0;
    key(QEvent::KeyPress);
    if (!red->isDown())
        return 6;
    page.Expect(true);
    page.setLayoutDirection(Qt::RightToLeft);
    red->click();
    const int pending = closes;
    closes = 0;
    if (!page.FirstPaint("mirrored") || !red || page.Lights() != group)
        return 7;
    key(QEvent::KeyPress);
    if (!red->isDown())
        return 8;
    page.Expect(true);
    row->setDirection(QBoxLayout::RightToLeft);
    if (!page.FirstPaint("row reversed") || !red || page.Lights() != group)
        return 9;
    key(QEvent::KeyRelease);
    const int moved = closes;
    closes = 0;
    key(QEvent::KeyPress);
    page.header->setObjectName("temporaryToolbar");
    page.header->setObjectName("windowTitleBar");
    key(QEvent::KeyRelease);
    const int toolbar = closes;
    closes = 0;
    red->click();
    page.menu->click();
    std::cout << "renamed=" << renamed << " pending=" << pending << " moved=" << moved << " toolbar=" << toolbar
              << " fresh=" << closes << " menu=" << page.clicks << std::endl;
    if (renamed || pending || moved || toolbar || closes != 1 || page.clicks != 1 || !page.close->isHidden() ||
        page.close->isEnabled())
        return 10;
    if (!DetachFixture(owner, page) || !page.close->isVisible() || !page.close->isEnabled() || page.Lights())
        return 11;
    std::cout << "PASS transient title, physical edge, fresh command and detach" << std::endl;
    return 0;
}

int CheckCloseStrip(const QString &path) {
    QWidget owner;
    QDialog dialog(&owner, Qt::Dialog | Qt::FramelessWindowHint | Qt::WindowCloseButtonHint | Qt::CustomizeWindowHint);
    dialog.resize(460, 280);
    auto *outer = new QVBoxLayout(&dialog);
    outer->setContentsMargins(0, 0, 0, 0);
    auto *frame = new QFrame;
    outer->addWidget(frame);
    auto *body = new QVBoxLayout(frame);
    body->setContentsMargins(0, 0, 0, 0);
    auto *header = new QWidget;
    header->setObjectName("closeWidget");
    header->setFixedHeight(36);
    auto *strip = new QVBoxLayout(header);
    strip->setContentsMargins(0, 0, 0, 0);
    auto *close = new QPushButton("Close");
    close->setAutoDefault(false);
    strip->addWidget(close, 0, Qt::AlignRight);
    body->addWidget(header);
    auto *editor = new QLineEdit("unchanged");
    body->addWidget(editor);
    auto *apply = new QPushButton("Continue");
    apply->setDefault(true);
    body->addWidget(apply);
    body->addStretch();
    int requests = 0, business = 0;
    QObject::connect(close, &QAbstractButton::clicked, [&] { ++requests; });
    QObject::connect(apply, &QAbstractButton::clicked, [&] { ++business; });
    auto pump = [] {
        for (int n = 0; n < 3; ++n)
            QApplication::processEvents();
    };
    auto lights = [&] { return header->findChild<QWidget *>("macdowsInjectedLights"); };
    auto red = [&]() -> QAbstractButton * {
        auto *group = lights();
        return group ? qobject_cast<QAbstractButton *>(group->layout()->itemAt(0)->widget()) : nullptr;
    };
    auto edge = [&] {
        pump();
        auto *key = red();
        return key && key->isVisible() && key->mapTo(&dialog, QPoint()).x() == 8 &&
               dialog.childAt(key->mapTo(&dialog, key->rect().center())) == key && close->isHidden() &&
               !close->isEnabled() && apply->isDefault() && editor->text() == "unchanged";
    };
    std::cout << "Qt " << qVersion() << std::endl;
    if (AttachFixture(path, owner, dialog) || !close->isEnabled())
        return 2;
    std::cout << "PASS undeclared close area untouched" << std::endl;
    dialog.setProperty("WindowChanger.CloseStrip", header->objectName());
    if (!AttachFixture(path, owner, dialog))
        return 3;
    dialog.show();
    if (!edge())
        return 4;
    std::cout << "PASS first row and body" << std::endl;
    QPointer<QAbstractButton> first = red();
    close->click();
    apply->click();
    if (requests || business != 1)
        return 5;
    red()->click();
    if (requests != 1 || !dialog.isVisible())
        return 6;
    std::cout << "PASS isolated original command and veto" << std::endl;
    // A dialog can be repositioned by its owner between released and clicked.
    // A round trip leaves the layout, focus, and command identity unchanged.
    const auto hwnd = reinterpret_cast<HWND>(dialog.winId());
    RECT home{};
    if (!GetWindowRect(hwnd, &home))
        return 13;
    bool moved = false;
    auto shift = QObject::connect(first.data(), &QAbstractButton::released, &dialog, [&] {
        constexpr UINT flags = SWP_NOZORDER | SWP_NOSIZE | SWP_NOACTIVATE;
        RECT away{};
        moved = SetWindowPos(hwnd, nullptr, home.left + 19, home.top, 0, 0, flags) && GetWindowRect(hwnd, &away) &&
                away.left != home.left && SetWindowPos(hwnd, nullptr, home.left, home.top, 0, 0, flags);
    });
    first->click();
    QObject::disconnect(shift);
    std::cout << "owner move=" << moved << " stale close=" << requests - 1 << std::endl;
    if (!moved || requests != 1 || !edge() || first != red())
        return 14;
    auto restack = QObject::connect(first.data(), &QAbstractButton::released, &dialog, [&] {
        SetWindowPos(hwnd, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    });
    first->click();
    QObject::disconnect(restack);
    if (requests != 2 || !edge())
        return 15;
    std::cout << "PASS fresh close with unchanged placement" << std::endl;
    dialog.setLayoutDirection(Qt::RightToLeft);
    header->setStyleSheet("background: #ddd");
    if (!edge() || first != red())
        return 7;
    std::cout << "PASS mirror and skin" << std::endl;
    auto *extra = new QPushButton("Help");
    strip->addWidget(extra);
    pump();
    if (lights() || !close->isEnabled() || !close->isVisible())
        return 8;
    delete extra;
    if (!edge())
        return 9;
    std::cout << "PASS mixed actions return and recovery" << std::endl;
    dialog.setProperty("WindowChanger.CloseStrip", QVariant{});
    pump();
    if (lights() || !close->isEnabled() || !close->isVisible())
        return 10;
    dialog.setProperty("WindowChanger.CloseStrip", header->objectName());
    if (!edge())
        return 11;
    std::cout << "PASS host withdraw and restore" << std::endl;
    if (!DetachFixture(owner, dialog) || lights() || !close->isEnabled() || !close->isVisible() ||
        strip->count() != 1 || strip->itemAt(0)->alignment() != Qt::AlignRight)
        return 12;
    std::cout << "PASS detach and original alignment" << std::endl;
    return 0;
}

int CheckGridHeader(const QString &path, QWidget *parent = nullptr, int depth = 0) {
    QWidget owner;
    CentralPage window;
    window.setParent(parent, Qt::Window | Qt::FramelessWindowHint | Qt::WindowSystemMenuHint |
                                 Qt::WindowCloseButtonHint | Qt::WindowMinMaxButtonsHint);
    window.resize(820, 380);
    int closes = 0, minimizes = 0, maximizes = 0, restores = 0;
    auto *maximize = window.header->findChild<QPushButton *>("maximizeButton");
    auto *minimize = window.header->findChild<QPushButton *>("minimizeButton");
    auto *restore = new QPushButton("Restore");
    restore->setObjectName("restoreButton");
    QGridLayout *grid = nullptr;
    QHBoxLayout *tools = nullptr, *commands = nullptr;
    auto skin = [&] {
        delete window.header->layout();
        grid = new QGridLayout(window.header);
        grid->setContentsMargins(0, 0, 0, 0);
        grid->setColumnStretch(1, 1);
        tools = new QHBoxLayout;
        tools->addWidget(window.menu);
        commands = new QHBoxLayout;
        for (auto *button : {minimize, maximize, restore, window.close})
            commands->addWidget(button);
        grid->addLayout(commands, 0, 2);
        grid->addWidget(window.editor, 0, 1);
        grid->addLayout(tools, 0, 0);
    };
    skin();
    QObject::connect(minimize, &QPushButton::clicked, &window, [&] { ++minimizes; });
    restore->hide();
    QObject::connect(window.close, &QPushButton::clicked, &window, [&] { ++closes; });
    QObject::connect(maximize, &QPushButton::clicked, &window, [&] {
        ++maximizes;
        window.showMaximized();
        maximize->hide();
        restore->show();
    });
    QObject::connect(restore, &QPushButton::clicked, &window, [&] {
        ++restores;
        window.showNormal();
        restore->hide();
        maximize->show();
    });
    auto *conflict = new QPushButton("Document", window.header);
    grid->addWidget(conflict, 0, 0, 1, 2);
    if (AttachFixture(path, owner, window) || !window.close->isEnabled())
        return 1;
    delete conflict;
    CentralPage native;
    native.setParent(parent, window.windowFlags());
    native.resize(window.size());
    native.Expect(false);
    native.show();
    if (!native.FirstPaint("native baseline"))
        return 13;
    native.editor->setFocus(Qt::OtherFocusReason);
    native.editor->setSelection(0, 8);
    native.menu->click();
    native.Expect(false);
    native.showMaximized();
    if (!native.FirstPaint("native maximize"))
        return 14;
    const auto selection = native.editor->selectedText();
    native.hide();
    if (!AttachFixture(path, owner, window))
        return 2;
    window.show();
    auto verify = [&](const char *stage, QHBoxLayout *edge) {
        if (!window.FirstPaint(stage)) {
            auto *strip = window.Lights();
            std::cout << "strip=" << (strip && strip->isVisible()) << " placed=" << (strip ? edge->indexOf(strip) : -1)
                      << " left=" << (strip ? strip->mapTo(&window, QPoint()).x() : -1) << " menu=" << window.menu->x()
                      << " hidden=" << window.close->isHidden() << " disabled=" << !window.close->isEnabled()
                      << std::endl;
            return false;
        }
        if (edge->indexOf(window.Lights()) < 0 || !window.menu->isVisible() || !window.editor->isVisible() ||
            grid->columnStretch(1) != 1 || grid->count() != 3 ||
            window.header->findChildren<QWidget *>("macdowsInjectedLights").size() != 1)
            return false;
        for (auto *key : {minimize, maximize, restore, window.close})
            if (!key->isHidden() || key->isEnabled())
                return false;
        return true;
    };
    auto click = [&](int i) {
        auto *strip = window.Lights();
        if (strip && strip->layout()->count() == 3)
            if (auto *key = qobject_cast<QAbstractButton *>(strip->layout()->itemAt(i)->widget()))
                if (key->width() == 20)
                    key->click();
    };
    if (!verify("grid first frame", tools))
        return 3;
    QPointer<QWidget> lights(window.Lights());
    QLineEdit reference(window.editor->text());
    window.editor->setFocus(Qt::OtherFocusReason);
    window.editor->setSelection(0, 8);
    window.menu->click();
    click(1);
    window.Expect(true);
    click(2);
    if (!verify("maximize", tools) || !window.isMaximized() || maximizes != 1 || minimizes != 1)
        return 4;
    window.Expect(true);
    std::cout << "maximize native selection=" << selection.size()
              << " header selection=" << window.editor->selectedText().size() << std::endl;
    if (window.editor->selectedText() != selection)
        return 10;
    reference.setSelection(0, 8);
    window.editor->setSelection(0, 8);
    reference.setLayoutDirection(Qt::RightToLeft);
    window.setLayoutDirection(Qt::RightToLeft);
    std::cout << "RTL native selection=" << reference.selectedText().size()
              << " header selection=" << window.editor->selectedText().size() << std::endl;
    if (window.editor->selectedText() != reference.selectedText())
        return 11;
    click(2);
    if (!verify("mirrored restore", commands) || window.isMaximized() || restores != 1)
        return 5;
    window.Expect(true);
    window.editor->setSelection(0, 8);
    grid->setOriginCorner(Qt::TopRightCorner);
    grid->invalidate();
    tools->setDirection(QBoxLayout::RightToLeft);
    window.close->show();
    window.setStyleSheet("QLineEdit { color: navy; }");
    reference.setSelection(0, 8);
    reference.setStyleSheet("QLineEdit { color: navy; }");
    std::cout << "skin native selection=" << reference.selectedText().size()
              << " header selection=" << window.editor->selectedText().size() << std::endl;
    if (window.editor->selectedText() != reference.selectedText())
        return 12;
    if (!verify("reversed grid and skin", tools) || lights != window.Lights())
        return 6;
    window.Expect(true);
    window.editor->setSelection(0, 8);
    skin();
    if (!verify("rebuilt header", commands))
        return 7;
    click(0);
    std::cout << "close=" << closes << " menu=" << window.clicks
              << " selection=" << window.editor->selectedText().toStdString() << std::endl;
    if (closes != 1 || window.clicks != 1 || window.editor->selectedText() != "original")
        return 8;
    if (depth < 2)
        if (int result = CheckGridHeader(path, &window, depth + 1))
            return result;
    if (!DetachFixture(owner, window) || window.Lights() || !window.close->isVisible() || !window.close->isEnabled() ||
        !maximize->isVisible() || !restore->isHidden() || tools->count() != 1 || commands->count() != 4 ||
        grid->count() != 3)
        return 9;
    std::cout << "PASS grid header, original commands and detach depth=" << depth << std::endl;
    return 0;
}

int CheckGridKeys(const QString &path, bool paneMode = false) {
    QWidget owner;
    CentralPage window;
    window.setWindowFlags(Qt::Window | Qt::FramelessWindowHint | Qt::WindowSystemMenuHint | Qt::WindowCloseButtonHint |
                          Qt::WindowMinMaxButtonsHint);
    window.resize(880, 420);
    auto *row = qobject_cast<QBoxLayout *>(window.header->layout());
    auto *actions = new QGridLayout;
    auto *document = new QPushButton("Close tab");
    document->setObjectName("closeButton");
    int tabs = 0, closes = 0, maximizes = 0, restores = 0;
    QObject::connect(document, &QPushButton::clicked, &window, [&] { ++tabs; });
    actions->addWidget(document, 0, 0);
    actions->addWidget(new QPushButton("Pin tab"), 0, 1);
    row->addLayout(actions);
    auto *keys = new QGridLayout;
    QWidget *pane = nullptr;
    QPushButton *help = nullptr;
    int helps = 0;
    if (paneMode) {
        pane = new QWidget(window.header);
        pane->setObjectName("windowControls");
        pane->setLayout(keys);
        row->addWidget(pane);
        help = new QPushButton("Help");
        keys->addWidget(help, 0, 3);
        QObject::connect(help, &QPushButton::clicked, &window, [&] { ++helps; });
    } else
        row->addLayout(keys);
    auto *maximize = window.header->findChild<QPushButton *>("maximizeButton");
    auto *minimize = window.header->findChild<QPushButton *>("minimizeButton");
    auto *restore = new QPushButton("Restore");
    restore->setObjectName("restoreButton");
    for (auto *key : {minimize, maximize, window.close})
        row->removeWidget(key);
    keys->addWidget(window.close, 0, 2);
    keys->addWidget(minimize, 0, 0);
    keys->addWidget(maximize, 0, 1);
    keys->addWidget(restore, 0, 1);
    restore->hide();
    QObject::connect(window.close, &QPushButton::clicked, &window, [&] { ++closes; });
    QObject::connect(maximize, &QPushButton::clicked, &window, [&] {
        ++maximizes;
        window.showMaximized();
        maximize->hide();
        restore->show();
    });
    QObject::connect(restore, &QPushButton::clicked, &window, [&] {
        ++restores;
        window.showNormal();
        restore->hide();
        maximize->show();
    });
    if (!AttachFixture(path, owner, window)) {
        std::cout << "grid keys declined" << std::endl;
        return 1;
    }
    window.show();
    auto verify = [&](const char *stage) {
        if (!window.FirstPaint(stage) || !document->isVisible() || !document->isEnabled())
            return false;
        for (auto *key : {minimize, maximize, restore, window.close})
            if (!key->isHidden() || key->isEnabled())
                return false;
        return true;
    };
    if (!verify("single row grid"))
        return 2;
    QPointer<QWidget> lights(window.Lights());
    auto click = [&](int n) {
        if (lights && lights == window.Lights())
            if (auto *key = qobject_cast<QAbstractButton *>(lights->layout()->itemAt(n)->widget()))
                key->click();
    };
    window.Expect(true);
    click(2);
    if (!verify("maximized") || !window.isMaximized() || maximizes != 1)
        return 3;
    window.Expect(true);
    window.setLayoutDirection(Qt::RightToLeft);
    click(2);
    if (!verify("mirrored restore") || window.isMaximized() || restores != 1)
        return 4;
    if (paneMode) {
        help->click();
        if (helps != 1 || help->parentWidget() != pane || !help->isVisible())
            return 7;
        pane->setEnabled(false);
        click(0);
        pane->setEnabled(true);
        if (closes || window.close->isEnabled())
            return 8;
        pane->hide();
        click(0);
        pane->show();
        if (closes || window.close->isVisible())
            return 9;
        window.Expect(true);
        delete keys;
        auto *box = new QHBoxLayout(pane);
        for (auto *key : {help, minimize, maximize, restore, window.close})
            box->addWidget(key);
        if (!verify("rebuilt horizontal caption pane") || lights != window.Lights())
            return 10;
        window.Expect(true);
        auto *old = window.close;
        box->removeWidget(old);
        window.close = new QPushButton("Replacement");
        window.close->setObjectName("closeButton");
        QObject::connect(window.close, &QPushButton::clicked, &window, [&] { ++closes; });
        box->addWidget(window.close);
        if (!verify("replaced pane close") || lights != window.Lights() || !old->isEnabled())
            return 11;
        delete old;
    } else {
        window.Expect(true);
        for (auto *key : {minimize, maximize, restore, window.close}) {
            keys->removeWidget(key);
            row->addWidget(key);
        }
    }
    if (!paneMode && (!verify("skin moved controls out of grid") || !lights || lights != window.Lights()))
        return 5;
    document->click();
    window.menu->click();
    click(0);
    if (tabs != 1 || closes != 1 || window.clicks != 1 || window.editor->text() != "original input" ||
        !DetachFixture(owner, window) || lights || !window.close->isEnabled() || !window.close->isVisible() ||
        !maximize->isVisible() || !restore->isHidden() || !restore->isEnabled())
        return 6;
    std::cout << "PASS document close, menu, editor, window close and detach" << std::endl;
    return 0;
}

int CheckTitleSlot(const QString &path) {
    QWidget owner;
    CentralPage window;
    window.setWindowFlags(Qt::Window | Qt::FramelessWindowHint | Qt::WindowSystemMenuHint | Qt::WindowCloseButtonHint |
                          Qt::WindowMinMaxButtonsHint);
    window.resize(820, 420);
    delete window.layout();
    auto *grid = new QGridLayout(&window);
    grid->setContentsMargins(0, 0, 0, 0);
    auto *other = new QPushButton("Sidebar");
    int calls = 0;
    QObject::connect(other, &QPushButton::clicked, &window, [&] { ++calls; });
    grid->addWidget(other, 1, 0);
    grid->addWidget(window.header, 0, 1);
    if (AttachFixture(path, owner, window) || !window.close->isEnabled())
        return 1;
    grid->removeWidget(window.header);
    grid->addWidget(window.header, 0, 0, 1, 2);
    grid->setRowStretch(1, 1);
    if (!AttachFixture(path, owner, window))
        return 2;
    window.show();
    if (!window.FirstPaint("full row"))
        return 3;

    // A separate control can share the same grid cells as a spanning title.
    // It stays in the grid when the title's layout direction changes.
    window.Expect(false);
    grid->removeWidget(other);
    grid->addWidget(other, 0, 0, Qt::AlignTop);
    if (!window.FirstPaint("overlapping sidebar")) {
        if (auto *lights = window.Lights()) {
            auto *red = lights->layout()->itemAt(0)->widget();
            auto *hit = window.childAt(red->mapTo(&window, red->rect().center()));
            std::cerr << "red hit goes to sibling=" << (hit == other) << std::endl;
        }
        return 4;
    }
    other->click();
    window.Expect(true);
    grid->removeWidget(other);
    grid->addWidget(other, 1, 0);
    window.setLayoutDirection(Qt::RightToLeft);
    if (!window.FirstPaint("separate mirrored rows"))
        return 5;
    window.Expect(false);
    grid->removeWidget(other);
    grid->removeWidget(window.header);
    grid->setOriginCorner(Qt::BottomRightCorner);
    grid->setRowStretch(1, 0);
    grid->setRowStretch(0, 1);
    grid->addWidget(window.header, 1, 0, 1, 2);
    grid->addWidget(other, 0, 0, -1, 1);
    if (!window.FirstPaint("sibling spans into reversed top row"))
        return 6;
    window.Expect(true);
    grid->removeWidget(other);
    grid->addWidget(other, 0, 0);
    if (!window.FirstPaint("reversed top row recovered"))
        return 7;
    window.menu->click();
    if (calls != 1 || window.clicks != 1 || window.editor->text() != "original input" ||
        !DetachFixture(owner, window) || window.Lights() || !window.close->isEnabled() || !window.close->isVisible())
        return 8;
    std::cout << "PASS partial column declined, sidebar, menu, editor and detach" << std::endl;
    return 0;
}

int CheckFeedback(const QString &path) {
    QWidget owner;
    Browser window;
    auto *header = window.findChild<QWidget *>("windowTitleBar");
    if (!AttachFixture(path, owner, window))
        return 2;
    window.show();
    auto *lights = header->findChild<QWidget *>("macdowsInjectedLights");
    if (window.FirstTitlePaint() != 2 || !lights || !lights->layout() || lights->layout()->count() != 3)
        return 3;
    const char *names[]{"closeButton", "minimizeButton", "maximizeButton"};
    for (int role = 0; role < 3; ++role) {
        auto *key = qobject_cast<QAbstractButton *>(lights->layout()->itemAt(role)->widget());
        auto *old = header->findChild<QPushButton *>(names[role]);
        if (!key || !old || old->isEnabled() || old->isVisible() || !key->isVisible())
            return 4;
        auto send = [&](QEvent::Type type) {
            QEvent event(type);
            QCoreApplication::sendEvent(key, &event);
        };
        auto pointer = [&](QEvent::Type type, bool inside = true) {
            const QPoint pos = inside ? key->rect().center() : QPoint(-2, -2);
            QMouseEvent event(type, pos, key->mapTo(&window, pos), key->mapToGlobal(pos),
                              type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                              type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, Qt::NoModifier);
            QCoreApplication::sendEvent(key, &event);
        };
        int clicks = 0;
        auto counter = QObject::connect(key, &QAbstractButton::clicked, key, [&] { ++clicks; });
        auto capture = [&] { return key->grab().toImage(); };
        send(QEvent::Leave);
        const auto idle = capture();
        send(QEvent::Enter);
        const auto hover = capture();
        int diagonal = 0, horizontal = 0, vertical = 0;
        for (int y = 0; y < idle.height(); ++y)
            for (int x = 0; x < idle.width(); ++x) {
                const auto dx = qAbs(x + .5 - idle.width() / 2.) / idle.devicePixelRatio();
                const auto dy = qAbs(y + .5 - idle.height() / 2.) / idle.devicePixelRatio();
                if (dx * dx + dy * dy > 14 || qGray(idle.pixel(x, y)) - qGray(hover.pixel(x, y)) < 20)
                    continue;
                if (dx > 1.2 && dy > 1.2)
                    ++diagonal;
                if (dx > 2 && dy < 1)
                    ++horizontal;
                if (dy > 2 && dx < 1)
                    ++vertical;
            }
        std::cout << "role=" << role << " diagonal/horizontal/vertical=" << diagonal << "/" << horizontal << "/"
                  << vertical << std::endl;
        if ((role == 0) != (diagonal > 0) || (role != 0) != (horizontal > 0) || (role == 2) != (vertical > 0))
            return 5;
        pointer(QEvent::MouseButtonPress);
        const auto down = capture();
        if (!key->isDown() || down == hover)
            return 6;
        pointer(QEvent::MouseMove, false);
        if (key->isDown() || capture() != idle)
            return 7;
        pointer(QEvent::MouseMove);
        if (!key->isDown() || capture() != down)
            return 8;
        send(QEvent::UngrabMouse);
        if (key->isDown() || capture() != idle)
            return 9;
        pointer(QEvent::MouseMove);
        pointer(QEvent::MouseButtonRelease);
        QObject::disconnect(counter);
        if (clicks || !window.isVisible() || window.isMaximized() || window.isMinimized())
            return 10;
        key->setEnabled(false);
        send(QEvent::Enter);
        const auto disabled = capture();
        if (disabled.pixelColor(disabled.width() / 2, disabled.height() / 2) != QColor("#969696"))
            return 11;
        key->setEnabled(true);
    }
    if (!DetachFixture(owner, window))
        return 12;
    for (const auto *name : names) {
        auto *key = header->findChild<QPushButton *>(name);
        if (!key || !key->isEnabled() || !key->isVisible())
            return 13;
    }
    std::cout << "PASS button pixels, drag, grab loss, disabled and restore" << std::endl;
    return 0;
}

int CheckLeftEdge(const QString &path) {
    QWidget owner;
    {
        Browser cold;
        auto *title = cold.findChild<QWidget *>("windowTitleBar");
        cold.setLayoutDirection(Qt::RightToLeft);
        cold.layout()->setContentsMargins(4, 0, 0, 0);
        cold.layout()->setAlignment(title, Qt::AlignHCenter | Qt::AlignTop);
        title->setFixedWidth(60);
        if (AttachFixture(path, owner, cold) || !title->findChild<QPushButton *>("closeButton")->isEnabled())
            return 3;
        title->setFixedWidth(700);
        if (!AttachFixture(path, owner, cold))
            return 4;
        cold.show();
        if (cold.FirstTitlePaint() != 2 || !DetachFixture(owner, cold) ||
            cold.layout()->itemAt(0)->alignment() != (Qt::AlignHCenter | Qt::AlignTop))
            return 5;
        std::cout << "narrow declined, cold fixed RTL aligned and restored" << std::endl;
    }
    Browser window;
    auto *header = window.findChild<QWidget *>("windowTitleBar");
    auto *row = qobject_cast<QBoxLayout *>(header->layout());
    auto *tabs = header->findChild<QTabBar *>();
    auto *menu = header->findChild<QPushButton *>("fixtureMenuButton");
    // The stylesheet may still be pending. Freeze the polished tab width
    // so a clipped original tab cannot be mistaken for a lamp overlap.
    const int early = tabs->sizeHint().width();
    tabs->ensurePolished();
    menu->ensurePolished();
    tabs->setFixedWidth(tabs->sizeHint().width());
    menu->setFixedWidth(menu->sizeHint().width());
    row->setStretch(0, 0);
    if (!AttachFixture(path, owner, window))
        return 2;
    const QPointer lights(header->findChild<QWidget *>("macdowsInjectedLights"));
    window.show();
    const bool fixed = window.FirstTitlePaint() == 2;
    auto firstPaint = [&] {
        tabs->update();
        return window.FirstTitlePaint() == 2 && lights && lights->width() == lights->sizeHint().width();
    };
    window.ExpectTitlePaint();
    auto *group = new QHBoxLayout;
    row->addLayout(group);
    for (auto name : {"closeButton", "maximizeButton", "minimizeButton"}) {
        auto *button = header->findChild<QPushButton *>(QLatin1String(name));
        row->removeWidget(button);
        group->addWidget(button);
    }
    header->setLayoutDirection(Qt::RightToLeft);
    const bool grouped = firstPaint();
    window.ExpectTitlePaint();
    row->setDirection(QBoxLayout::RightToLeft);
    if (lights)
        row->setAlignment(lights, Qt::AlignCenter);
    const bool mirrored = firstPaint();
    window.ExpectTitlePaint();
    window.layout()->setAlignment(header, Qt::AlignHCenter | Qt::AlignTop);
    row->setAlignment(Qt::AlignHCenter);
    row->invalidate();
    const bool centered = firstPaint();
    window.ExpectTitlePaint();
    window.setContentsMargins(2, 0, 0, 0);
    window.layout()->setContentsMargins(3, 0, 0, 0);
    const bool padded = firstPaint();
    window.ExpectTitlePaint();
    window.setLayoutDirection(Qt::RightToLeft);
    header->setFixedWidth(640);
    window.layout()->setAlignment(header, Qt::AlignRight | Qt::AlignTop);
    const bool capped = firstPaint();
    auto *address = window.findChild<QLineEdit *>("addressField");
    const auto before = address->geometry();
    const auto tabWidth = tabs->width();
    const auto needed = tabs->sizeHint().width();
    bool whole = tabWidth >= needed;
    for (int i = 0; i < tabs->count(); ++i)
        whole &= tabs->rect().contains(tabs->tabRect(i));
    std::cout << "tab early=" << early << ", active=" << tabWidth << ", needed=" << needed << ", whole=" << whole
              << std::endl;
    // Capture only this fixture's own original row, never desktop content.
    const auto preview = qEnvironmentVariable("STYLER_TITLE_PREVIEW");
    if (!preview.isEmpty()) {
        const auto image = window.grab(QRect(0, 0, window.width(), header->height())).toImage();
        if (image.isNull() || !image.save(preview + QStringLiteral("/inline-rtl.png")))
            return 6;
        std::cout << "title raster=" << image.width() << "x" << image.height()
                  << " scale=" << image.devicePixelRatio() << std::endl;
    }
    bool centers = lights && lights->layout()->count() == 3;
    for (int i = 0; centers && i < 3; ++i) {
        auto *key = lights->layout()->itemAt(i)->widget();
        centers = key && key->isVisible() && key->mapTo(&window, QPoint(key->width() / 2, 0)).x() == 18 + 20 * i;
    }
    tabs->setCurrentIndex(1);
    const bool others = tabs->currentIndex() == 1 && menu->isVisible() && menu->isEnabled() &&
                        SendMessageW(reinterpret_cast<HWND>(window.winId()), WM_APP + 69, 0, 0) == 1;
    const bool detached = DetachFixture(owner, window) && !lights && group->count() == 3;
    bool restored = detached && row->alignment() == Qt::AlignHCenter &&
                    window.layout()->itemAt(0)->alignment() == (Qt::AlignRight | Qt::AlignTop) &&
                    address->geometry() == before && header->width() == 640 && whole &&
                    tabs->width() == tabWidth && tabs->sizeHint().width() == needed;
    std::cout << "released tab width=" << tabs->width() << ", needed=" << tabs->sizeHint().width() << std::endl;
    for (int i = 0; i < group->count(); ++i) {
        auto *button = group->itemAt(i)->widget();
        restored &= button && button->isVisible() && button->isEnabled();
    }
    std::cout << "fixed=" << fixed << ", grouped RTL=" << grouped << ", mirrored=" << mirrored
              << ", centered row=" << centered << ", padded=" << padded << ", capped=" << capped
              << ", window centers=" << centers << ", menu and tabs=" << others << ", restored=" << restored
              << std::endl;
    return fixed && grouped && mirrored && centered && padded && capped && centers && others && restored ? 0 : 1;
}

int CheckCaptionRefresh(const QString &path) {
    QWidget owner;
    Browser window;
    if (!AttachFixture(path, owner, window))
        return 2;
    window.show();
    const bool initial = window.FirstTitlePaint() == 2;
    auto *header = window.findChild<QWidget *>("windowTitleBar");
    auto *close = header->findChild<QPushButton *>("closeButton");
    auto *tabs = header->findChild<QTabBar *>();
    auto restored = [&] {
        return !header->findChild<QWidget *>("macdowsInjectedLights") && close->isVisible() && close->isEnabled();
    };
    auto paint = [&] {
        tabs->update();
        return window.FirstTitlePaint() == 2;
    };

    // Let layout requests from the previous operation settle. A page can
    // then reuse the row as a toolbar without changing its layout.
    auto settle = [] { QCoreApplication::processEvents(QEventLoop::AllEvents, 50); };
    settle();
    // Rebuild the private layout in a release callback, then destroy just
    // the green widget. The existing tab row and original command must survive.
    auto *strip = header->findChild<QWidget *>("macdowsInjectedLights");
    if (!strip || !strip->layout() || strip->layout()->count() != 3)
        return 3;
    auto *group = strip->layout();
    QPointer<QAbstractButton> green = qobject_cast<QAbstractButton *>(group->itemAt(2)->widget());
    QPointer<QWidget> red = group->itemAt(0)->widget();
    if (!green || !red)
        return 4;
    tabs->setCurrentIndex(1);
    auto edge = QObject::connect(green, &QAbstractButton::released, &window, [group] {
        while (group->count())
            delete group->takeAt(0);
    });
    window.ExpectTitlePaint();
    green->click();
    QObject::disconnect(edge);
    settle();
    if (!paint() || window.isMaximized() || !green || !red || group->count() != 3 ||
        group->itemAt(0)->widget() != red || group->itemAt(2)->widget() != green)
        return 5;
    window.ExpectTitlePaint();
    delete green.data();
    window.setLayoutDirection(Qt::RightToLeft);
    settle();
    if (!paint() || !red || group->count() != 3 || group->itemAt(0)->widget() != red)
        return 6;
    green = qobject_cast<QAbstractButton *>(group->itemAt(2)->widget());
    if (!green || !green->isVisible())
        return 7;
    green->click();
    settle();
    if (!window.isMaximized() || !green)
        return 8;
    green->click();
    window.setLayoutDirection(Qt::LeftToRight);
    settle();
    if (window.isMaximized() || tabs->currentIndex() != 1)
        return 9;
    std::cout << "Qt lights: cleared, cancelled, replaced in RTL, zoom restored, tab retained" << std::endl;
    header->setObjectName("pageTools");
    settle();
    const bool toolbar = restored();
    window.ExpectTitlePaint();
    header->setObjectName("windowTitleBar");
    const bool back = paint();

    // A theme rebuild may publish the final button role in a later event.
    settle();
    close->setObjectName("pendingRole");
    settle();
    const bool incomplete = restored();
    window.ExpectTitlePaint();
    close->setObjectName("closeButton");
    const bool ready = paint();
    const bool menu = SendMessageW(reinterpret_cast<HWND>(window.winId()), WM_APP + 69, 0, 0) == 1;
    const bool detached = DetachFixture(owner, window) && restored();
    header->setObjectName("pageTools");
    header->setObjectName("windowTitleBar");
    QCoreApplication::processEvents();
    const bool independent = restored();
    std::cout << "Qt role refresh initial=" << initial << ", toolbar=" << toolbar << ", title again=" << back
              << ", incomplete=" << incomplete << ", role ready=" << ready << ", menu=" << menu
              << ", detached=" << detached << ", independent=" << independent << std::endl;
    return initial && toolbar && back && incomplete && ready && menu && detached && independent ? 0 : 1;
}

int CheckSplitCaption(const QString &path) {
    QWidget owner;
    SplitCaptionBrowser window;
    if (!AttachFixture(path, owner, window))
        return 2;
    window.show();
    const bool initial = window.CheckPaint();
    const QPointer lights(window.header->findChild<QWidget *>("macdowsInjectedLights"));
    const QPointer green(lights ? qobject_cast<QAbstractButton *>(lights->layout()->itemAt(2)->widget()) : nullptr);
    if (!green || !green->isVisible())
        return 3;
    window.ExpectTitlePaint();
    green->click();
    const bool maximized = window.CheckPaint() && window.isMaximized() && green && green->isVisible() &&
                           window.maximizes == 1 && !window.restores;
    const bool menu = SendMessageW(reinterpret_cast<HWND>(window.winId()), WM_APP + 69, 0, 0) == 1;
    window.restore->setEnabled(false);
    if (green)
        green->click();
    const bool blocked = window.isMaximized() && !window.restores && window.maximizes == 1;
    window.restore->setEnabled(true);
    window.ExpectTitlePaint();
    if (green)
        green->click();
    const bool normal = window.CheckPaint() && !window.isMaximized() && green && green->isVisible() &&
                        window.maximizes == 1 && window.restores == 1;
    window.ExpectTitlePaint();
    window.showMaximized();
    const bool external = window.CheckPaint() && green && green->isVisible();
    const bool detached = DetachFixture(owner, window) && !lights && window.maximize->isHidden() &&
                          window.maximize->isEnabled() && window.restore->isVisible() && window.restore->isEnabled();
    std::cout << "Split Qt caption initial=" << initial << ", maximized=" << maximized << ", menu=" << menu
              << ", disabled restore blocked=" << blocked << ", normal=" << normal << ", external maximize=" << external
              << ", maximize calls=" << window.maximizes << ", restore calls=" << window.restores
              << ", detached=" << detached << std::endl;
    return initial && maximized && menu && blocked && normal && external && detached ? 0 : 1;
}

template <class Policy> class FixturePolicy {
  public:
    explicit FixturePolicy(const std::wstring &name) {
        mapping_ = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(Policy), name.c_str());
        if (mapping_ && GetLastError() != ERROR_ALREADY_EXISTS) {
            if (void *view = MapViewOfFile(mapping_, FILE_MAP_WRITE, 0, 0, sizeof(Policy)))
                policy = new (view) Policy{};
        }
    }
    FixturePolicy(const FixturePolicy &) = delete;
    FixturePolicy &operator=(const FixturePolicy &) = delete;
    ~FixturePolicy() {
        if (policy)
            UnmapViewOfFile(policy);
        if (mapping_)
            CloseHandle(mapping_);
    }
    Policy *policy{};

  private:
    HANDLE mapping_{};
};

bool CheckThreadShowRequest(HWND owner, const QString &hookPath) {
    using namespace styler;
    std::unique_ptr<std::remove_pointer_t<HMODULE>, decltype(&FreeLibrary)> style(
        LoadLibraryExW(hookPath.toStdWString().c_str(), nullptr,
                       LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS),
        FreeLibrary);
    const auto callback = style ? reinterpret_cast<HOOKPROC>(GetProcAddress(style.get(), "MacdowsStyleHook")) : nullptr;
    Browser window;
    const auto hwnd = reinterpret_cast<HWND>(window.winId());
    if (!callback || IsWindowVisible(hwnd) ||
        !SetPropW(hwnd, AdapterProperty, reinterpret_cast<HANDLE>(Adapter::Automatic)) ||
        !SetPropW(hwnd, InitialAppearanceProperty,
                  reinterpret_cast<HANDLE>((DefaultAppearance + 1) | BeforeShowFlag)) ||
        !SetPropW(hwnd, RequestProperty, owner)) {
        std::cerr << "Could not publish the hidden thread fixture request" << std::endl;
        return false;
    }
    std::unique_ptr<std::remove_pointer_t<HHOOK>, decltype(&UnhookWindowsHookEx)> hook(
        SetWindowsHookExW(WH_CALLWNDPROC, callback, nullptr, GetCurrentThreadId()), UnhookWindowsHookEx);
    if (!hook) {
        std::cerr << "Could not install the fixture thread hook: " << GetLastError() << std::endl;
        return false;
    }

    // The original show runs before the controller can send its private apply message.
    window.show();
    const bool prepared = GetPropW(hwnd, OwnerProperty) == owner &&
                          GetPropW(hwnd, AdapterProperty) == reinterpret_cast<HANDLE>(WidgetsAdapterId) &&
                          GetPropW(hwnd, AttachTimingProperty) == reinterpret_cast<HANDLE>(1);
    SendMessageW(hwnd, ApplyMessage(), reinterpret_cast<WPARAM>(owner), Version);
    const bool acknowledged = GetPropW(hwnd, ResultProperty) == reinterpret_cast<HANDLE>(ERROR_SUCCESS + 1);
    hook.reset();
    RemovePropW(hwnd, RequestProperty);
    RemovePropW(hwnd, InitialAppearanceProperty);
    RemovePropW(hwnd, ResultProperty);

    const auto paint = window.FirstTitlePaint();
    const bool detached = SendMessageW(hwnd, DetachMessage(), reinterpret_cast<WPARAM>(owner), 0) == Acknowledged &&
                          !GetPropW(hwnd, OwnerProperty);
    std::cout << "Thread request at the native show: prepared=" << prepared << ", first paint=" << paint
              << ", late apply acknowledged=" << acknowledged << ", detached=" << detached << std::endl;
    // A request published while hidden reaches Qt after show(), then another
    // one reaches the same window after it has already painted. Only the first
    // one is eligible. No sleep or message pumping between show() and apply.
    Browser late;
    const auto lateHwnd = reinterpret_cast<HWND>(late.winId());
    const auto publish = [&] {
        return SetPropW(lateHwnd, AdapterProperty, reinterpret_cast<HANDLE>(Adapter::Automatic)) &&
               SetPropW(lateHwnd, InitialAppearanceProperty,
                        reinterpret_cast<HANDLE>((DefaultAppearance + 1) | BeforeShowFlag)) &&
               SetPropW(lateHwnd, RequestProperty, owner);
    };
    const auto apply = [&] {
        hook.reset(SetWindowsHookExW(WH_CALLWNDPROC, callback, nullptr, GetCurrentThreadId()));
        if (hook)
            SendMessageW(lateHwnd, ApplyMessage(), reinterpret_cast<WPARAM>(owner), Version);
        hook.reset();
        RemovePropW(lateHwnd, RequestProperty);
        RemovePropW(lateHwnd, InitialAppearanceProperty);
        return reinterpret_cast<UINT_PTR>(RemovePropW(lateHwnd, ResultProperty));
    };
    if (!publish())
        return false;
    late.show();
    const bool between = IsWindowVisible(lateHwnd) && !GetPropW(lateHwnd, SamplePaintStateProperty);
    const auto traceSurface = [&](const char *phase) {
        const auto *surface = late.windowHandle();
        const auto *store = late.backingStore();
        std::cout << phase << " surface=" << (surface ? int(surface->surfaceType()) : -1)
                  << " exposed=" << (surface && surface->isExposed()) << " store=" << (store != nullptr)
                  << " matched=" << (store && store->window() == surface)
                  << " empty=" << (store && store->size().isEmpty())
                  << " painting=" << late.testAttribute(Qt::WA_WState_InPaintEvent)
                  << " onscreen=" << late.testAttribute(Qt::WA_PaintOnScreen) << std::endl;
    };
    traceSurface("Before");
    const auto response = apply();
    const bool ready = response == ERROR_SUCCESS + 1 && GetPropW(lateHwnd, OwnerProperty) == owner &&
                       GetPropW(lateHwnd, AttachTimingProperty) == reinterpret_cast<HANDLE>(PreparedBeforeFirstPaint);
    const auto first = late.FirstTitlePaint();
    traceSurface("After");
    const bool released =
        ready && SendMessageW(lateHwnd, DetachMessage(), reinterpret_cast<WPARAM>(owner), 0) == Acknowledged;
    const bool rejected = released && first && publish() && apply() == ERROR_CANCELLED + 1 &&
                          !GetPropW(lateHwnd, OwnerProperty) &&
                          late.findChild<QPushButton *>("closeButton")->isVisible();
    RemovePropW(lateHwnd, AdapterProperty);
    std::cout << "Late title request: response=" << response << ", between show and paint=" << between
              << ", prepared=" << ready << ", first paint=" << first << ", detached=" << released
              << ", after paint rejected=" << rejected << std::endl;
    return prepared && paint == 2 && acknowledged && detached && between && ready && first == 2 && rejected;
}

int CheckStartupTitle(const QString &bridgePath, const QString &hookPath) {
    using namespace styler;
    using namespace styler::startup_bridge;
    std::unique_ptr<std::remove_pointer_t<HMODULE>, decltype(&FreeLibrary)> bridge(
        LoadLibraryExW(bridgePath.toStdWString().c_str(), nullptr,
                       LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS),
        FreeLibrary);
    const auto dispatch =
        bridge ? reinterpret_cast<WINEVENTPROC>(GetProcAddress(bridge.get(), "MacdowsStartupBridge")) : nullptr;
    if (!dispatch) {
        std::cerr << "Startup bridge unavailable: " << GetLastError() << '\n';
        return 2;
    }

    WNDCLASSW cls{};
    cls.hInstance = GetModuleHandleW(nullptr);
    cls.lpfnWndProc = DefWindowProcW;
    cls.lpszClassName = styler::HostClass;
    if (!RegisterClassW(&cls))
        return 3;
    std::unique_ptr<std::remove_pointer_t<HWND>, decltype(&DestroyWindow)> owner(
        CreateWindowW(cls.lpszClassName, L"Qt title first-paint fixture", 0, 0, 0, 0, 0, nullptr, nullptr,
                      cls.hInstance, nullptr),
        DestroyWindow);
    const DWORD fixturePid = GetCurrentProcessId();
    const auto key = reinterpret_cast<HWINEVENTHOOK>(static_cast<UINT_PTR>(fixturePid) + 0x70000);
    FixturePolicy<Policy> bridgePolicy(PolicyName(key));
    FixturePolicy<StartupPolicy> stylePolicy(StartupPolicyName(key));
    const auto implementation = hookPath.toStdWString();
    if (!owner || !bridgePolicy.policy || !stylePolicy.policy ||
        implementation.size() >= std::size(bridgePolicy.policy->implementation))
        return 4;
    bridgePolicy.policy->owner = stylePolicy.policy->owner = owner.get();
    bridgePolicy.policy->targetPid = stylePolicy.policy->targetPid = fixturePid;
    std::copy(implementation.begin(), implementation.end(), bridgePolicy.policy->implementation);
    const auto rule = settings::EncodeRules({settings::WindowRule{}});
    stylePolicy.policy->ruleLength = static_cast<DWORD>(rule.size());
    std::copy(rule.begin(), rule.end(), stylePolicy.policy->rules);
    for (auto event : StartupEvents)
        if (!SetPropW(owner.get(), StartupHookProperty(event), key))
            return 5;

    // Exercise the production bridge on this fixture's GUI thread.
    LocalThreadRoute route(dispatch, key);
    if (!route.Ready()) {
        std::cerr << "Fixture thread route unavailable: " << route.Error() << '\n';
        return 6;
    }
    Browser window;
    window.show();
    Browser owned(&window);
    owned.setWindowTitle("Qt Widgets / owned window");
    const auto ownedHwnd = reinterpret_cast<HWND>(owned.winId());
    const auto ownedStyle = GetWindowLongPtrW(ownedHwnd, GWL_STYLE);
    const auto ownedExStyle = GetWindowLongPtrW(ownedHwnd, GWL_EXSTYLE);
    owned.show();
    const auto hwnd = reinterpret_cast<HWND>(window.winId());
    const auto firstPaint = window.FirstTitlePaint();
    const auto timing = reinterpret_cast<UINT_PTR>(GetPropW(hwnd, AttachTimingProperty));
    const auto adapter = reinterpret_cast<UINT_PTR>(GetPropW(hwnd, AdapterProperty));
    const bool synchronous = GetPropW(hwnd, SynchronousStartupProperty) == owner.get();

    const bool ownedFirstPaint =
        owned.FirstTitlePaint() == 2 && GetPropW(ownedHwnd, SynchronousStartupProperty) == owner.get();
    auto *ownedLights = owned.findChild<QWidget *>("macdowsInjectedLights");
    const bool closeOnly = (ownedStyle & (WS_MINIMIZEBOX | WS_MAXIMIZEBOX)) == 0 && ownedLights &&
                           ownedLights->layout()->itemAt(0)->widget()->isVisible() &&
                           ownedLights->layout()->itemAt(1)->widget()->isHidden() &&
                           ownedLights->layout()->itemAt(2)->widget()->isHidden();
    const bool ownershipPreserved =
        GetWindow(ownedHwnd, GW_OWNER) == hwnd &&
        (GetWindowLongPtrW(ownedHwnd, GWL_STYLE) & ~WS_VISIBLE) == (ownedStyle & ~WS_VISIBLE) &&
        GetWindowLongPtrW(ownedHwnd, GWL_EXSTYLE) == ownedExStyle;
    const bool ownedDetached =
        SendMessageW(ownedHwnd, DetachMessage(), reinterpret_cast<WPARAM>(owner.get()), 0) == Acknowledged &&
        !GetPropW(ownedHwnd, OwnerProperty) && GetPropW(hwnd, OwnerProperty) == owner.get();
    owned.close();
    auto *header = window.findChild<QWidget *>("windowTitleBar", Qt::FindDirectChildrenOnly);
    auto *formerClose = header->findChild<QPushButton *>("closeButton");
    auto *newClose = header->findChild<QPushButton *>("fixtureMenuButton");
    const QPointer lights(header->findChild<QWidget *>("macdowsInjectedLights", Qt::FindDirectChildrenOnly));
    // A style refresh can hide and remove the whole row's children, then put
    // back only the ones the app created. No caption may disappear in between.
    if (lights) {
        lights->hide();
        header->layout()->removeWidget(lights);
        QCoreApplication::sendPostedEvents(header, QEvent::LayoutRequest);
    }
    const bool rowRecovered = lights && lights->isVisible() && header->layout()->indexOf(lights) == 0 &&
                              formerClose->isHidden() && !formerClose->isEnabled() && newClose->isVisible() &&
                              newClose->isEnabled();
    // Change only command identities. No child, visibility or layout event is
    // raised by the fixture, so the adapter must observe the renamed control.
    formerClose->setObjectName("fixtureMenuButton");
    newClose->setObjectName("closeButton");
    QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
    const bool swapped = lights && lights.data() == header->findChild<QWidget *>("macdowsInjectedLights") &&
                         formerClose->isVisible() && formerClose->isEnabled() && newClose->isHidden() &&
                         !newClose->isEnabled();
    auto *closeLight = lights ? qobject_cast<QAbstractButton *>(lights->layout()->itemAt(0)->widget()) : nullptr;
    const bool lightReused = closeLight && closeLight->isVisible();
    newClose->hide();
    const bool hiddenByApp = closeLight && closeLight->isHidden() && newClose->isHidden();
    newClose->show();
    const bool shownByApp = closeLight && closeLight->isVisible() && newClose->isHidden() && !newClose->isEnabled();
    newClose->hide();
    const bool detached = SendMessageW(hwnd, DetachMessage(), reinterpret_cast<WPARAM>(owner.get()), 0) == Acknowledged;
    const bool originalHidePreserved = newClose->isHidden() && newClose->isEnabled();
    newClose->show();
    const bool replacementRestored = newClose->isVisible() && newClose->isEnabled();
    const bool metadataCleared = !GetPropW(hwnd, OwnerProperty) && !GetPropW(hwnd, AdapterProperty) &&
                                 !GetPropW(hwnd, AttachTimingProperty) && !GetPropW(hwnd, SynchronousStartupProperty);
    std::cout << "First title paint state=" << firstPaint << ", attach timing=" << timing << ", adapter=" << adapter
              << ", synchronous=" << synchronous << ", close-only owned window=" << closeOnly
              << ", owned first paint=" << ownedFirstPaint << ", owned style and owner preserved=" << ownershipPreserved
              << ", owned detach independent=" << ownedDetached << ", in-place button swap=" << swapped
              << ", row recovered=" << rowRecovered << ", light reused=" << lightReused
              << ", app hide reflected=" << hiddenByApp << ", app show reflected=" << shownByApp
              << ", app hide preserved after detach=" << originalHidePreserved << ", detached=" << detached
              << ", restored replacement=" << replacementRestored << ", lease cleared=" << metadataCleared << std::endl;
    for (auto event : StartupEvents)
        RemovePropW(owner.get(), StartupHookProperty(event));
    const bool threadShow = CheckThreadShowRequest(owner.get(), hookPath);
    return firstPaint == 2 && timing == 1 && adapter == WidgetsAdapterId && synchronous && closeOnly &&
                   ownedFirstPaint && ownershipPreserved && ownedDetached && swapped && detached && rowRecovered &&
                   lightReused && hiddenByApp && shownByApp && originalHidePreserved && replacementRestored &&
                   metadataCleared && threadShow
               ? 0
               : 1;
}
} // namespace
int main(int argc, char **argv) {
    QApplication app(argc, argv);
    const auto arguments = app.arguments();
    if (arguments.size() == 4 && arguments[1] == "--startup-title")
        return CheckStartupTitle(arguments[2], arguments[3]);
    if (arguments.size() == 2 && (arguments[1] == "--desktop-nested" || arguments[1] == "--desktop-empty" ||
                                  arguments[1] == "--desktop-late-center" || arguments[1] == "--desktop-start-grid"))
        return CheckNestedDesktop(arguments[1] == "--desktop-empty", arguments[1] == "--desktop-late-center",
                                  arguments[1] == "--desktop-start-grid");
    if (arguments.size() == 3 &&
        (arguments[1] == "--empty-tabs" || arguments[1] == "--empty-stack" || arguments[1] == "--empty-split" ||
         arguments[1] == "--late-center" || arguments[1] == "--start-custom" || arguments[1] == "--start-late-custom" ||
         arguments[1] == "--start-grid" || arguments[1] == "--start-stack" || arguments[1] == "--start-group" ||
         arguments[1] == "--start-frame" || arguments[1] == "--start-late-group" ||
         arguments[1] == "--start-late-frame" || arguments[1] == "--start-late-grid" ||
         arguments[1] == "--start-late-tabs" || arguments[1] == "--start-late-stack" ||
         arguments[1] == "--start-late-split" || arguments[1] == "--start-late-scroll" ||
         arguments[1] == "--start-late-toolbox" || arguments[1] == "--start-scroll" ||
         arguments[1] == "--start-toolbox" || arguments[1] == "--start-tabs" || arguments[1] == "--start-split" ||
         arguments[1] == "--home-tab"))
        return CheckMdiSession(arguments[2], false, arguments[1]);
    if (arguments.size() == 3 && arguments[1] == "--embedded-menu")
        return CheckEmbeddedMenu(arguments[2]);
    if (arguments.size() == 3 && arguments[1] == "--floating-document-session")
        return CheckFloatingDocumentSession(arguments[2]);
    if (arguments.size() == 3 && arguments[1] == "--capped-stock")
        return CheckStockSession(arguments[2], true, true, true, DockWidth::Capped);
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
    if (arguments.size() == 3 && (arguments[1] == "--panel-stock" || arguments[1] == "--panel-editor"))
        return CheckStockSession(arguments[2], true, true, arguments[1] == "--panel-stock", DockWidth::Panel);
#endif
    if (arguments.size() == 3 && (arguments[1] == "--styled-stock" || arguments[1] == "--styled-editor"))
        return CheckStockSession(arguments[2], true, true, arguments[1] == "--styled-stock", DockWidth::Styled);
    if (arguments.size() == 3 && arguments[1] == "--locked-stock")
        return CheckStockSession(arguments[2], true, true, true, DockWidth::Locked);
    if (arguments.size() == 3 && arguments[1] == "--locked-editor")
        return CheckStockSession(arguments[2], true, true, false, DockWidth::Locked);
    if (arguments.size() == 3 && arguments[1] == "--relaxed-editor")
        return CheckStockSession(arguments[2], true, true, false, DockWidth::Relaxed);
    if (arguments.size() == 3 && arguments[1] == "--capped-editor")
        return CheckStockSession(arguments[2], true, true, false, DockWidth::Capped);
    if (arguments.size() == 3 && arguments[1] == "--compact-stock")
        return CheckStockSession(arguments[2], true, true, true);
    if (arguments.size() == 3 && arguments[1] == "--live-stock")
        return CheckStockSession(arguments[2], true, true);
    if (arguments.size() == 3 && arguments[1] == "--visible-stock")
        return CheckStockSession(arguments[2], true);
    if (arguments.size() == 3 && arguments[1] == "--dock-workspace")
        return CheckStockSession(arguments[2], false, false, false, DockWidth::Default, true);
    if (arguments.size() == 3 && arguments[1] == "--stock-session")
        return CheckStockSession(arguments[2]);
    if (arguments.size() == 3 && arguments[1] == "--nested-session")
        return CheckMdiSession(arguments[2], true);
    if (arguments.size() == 3 && arguments[1] == "--mdi-session")
        return CheckMdiSession(arguments[2]);
    if (arguments.size() == 3 && arguments[1] == "--central-title")
        return CheckCentralTitle(arguments[2]);
    if (arguments.size() == 3 && arguments[1] == "--dock-slot")
        return CheckDockSlot(arguments[2]);
    if (arguments.size() == 3 && arguments[1] == "--focus-handoff")
        return CheckFocusHandoff(arguments[2]);
    if (arguments.size() == 3 && arguments[1] == "--menu-slot")
        return CheckMenuSlot(arguments[2]);
    if (arguments.size() == 3 && arguments[1] == "--transient-title")
        return CheckTransientTitle(arguments[2]);
#ifdef STYLER_TEST_SESSION
    if (arguments.size() == 2 && arguments[1] == "--stop-in-command")
        return CheckStopCommand(true);
    if (arguments.size() == 2 && arguments[1] == "--stop-only-in-command")
        return CheckStopCommand(false);
    if (arguments.size() == 3 && arguments[1] == "--restore-in-command")
        return CheckRestoreCommand(arguments[2]);
#endif
    if (arguments.size() == 3 && arguments[1] == "--owner-in-command")
        return CheckOwnerCommand(arguments[2]);
    if (arguments.size() == 3 && arguments[1] == "--command-handoff")
        return CheckCommandHandoff(arguments[2]);
    if (arguments.size() == 3 && arguments[1] == "--close-strip")
        return CheckCloseStrip(arguments[2]);
    if (arguments.size() == 3 && arguments[1] == "--caption-pane")
        return CheckGridKeys(arguments[2], true);
    if (arguments.size() == 3 && arguments[1] == "--grid-header")
        return CheckGridHeader(arguments[2]);
    if (arguments.size() == 3 && arguments[1] == "--grid-keys")
        return CheckGridKeys(arguments[2]);
    if (arguments.size() == 3 && arguments[1] == "--title-slot")
        return CheckTitleSlot(arguments[2]);
    if (arguments.size() == 3 && arguments[1] == "--feedback")
        return CheckFeedback(arguments[2]);
    if (arguments.size() == 3 && arguments[1] == "--left-edge")
        return CheckLeftEdge(arguments[2]);
    if (arguments.size() == 3 && arguments[1] == "--refresh-caption")
        return CheckCaptionRefresh(arguments[2]);
    if (arguments.size() == 3 && arguments[1] == "--split-caption")
        return CheckSplitCaption(arguments[2]);
    if (arguments.size() == 2 && (arguments[1] == "--controller-dock" || arguments[1] == "--controller-native-dock")) {
        if (arguments[1] == "--controller-native-dock") {
            // Qt falls back to the application's name for a blank window title.
            QCoreApplication::setApplicationName(QStringLiteral(""));
            QGuiApplication::setApplicationDisplayName(QStringLiteral(""));
        }
        DockWindow host(arguments[1] == "--controller-native-dock");
        host.show();
        return app.exec();
    }
    Browser widgets;
    widgets.move(80, 100);
    widgets.show();
    SetPropW(reinterpret_cast<HWND>(widgets.winId()), styler::SampleProperty, reinterpret_cast<HANDLE>(1));
    return app.exec();
}
