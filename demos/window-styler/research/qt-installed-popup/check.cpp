// This observer runs only in a separately launched, disposable Qt test profile.
// No window is renamed, reparented or supplied to the title adapter by the test.
#include "../../startup-hook.h"
#include "../../protocol.h"
#include "../qt-title-inventory/main-frame-check.h"
#include <QApplication>
#include <QAccessible>
#include <QAbstractItemModel>
#include <QFile>
#include <QFileInfo>
#include <QGenericPlugin>
#include <QMainWindow>
#include <QPointer>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlExpression>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWidget>
#include <QQuickWindow>
#include <QTextStream>
#include <QTest>
#include <QElapsedTimer>
#include <QStyleHints>
#include <QSignalSpy>
#include <memory>
#include <QTimer>
#include <QWinEventNotifier>
#include <atomic>

namespace {
class ReleaseTransition final : public QObject {
    Q_OBJECT
public:
    QPointer<QQuickItem> row;
    QPointer<QObject> permission;
    bool ran{};
public slots:
    void revokeAndRestore() {
        if (!permission || !permission->property("permit").toBool()) return;
        permission->setProperty("permit", false);
        const bool blocked = permission && !permission->property("permit").toBool();
        if (permission) permission->setProperty("permit", true);
        ran = blocked && permission && permission->property("permit").toBool();
    }
    void reverseTwice() {
        if (!row) return;
        ran = true;
        row->setProperty("layoutDirection", Qt::RightToLeft);
        row->setProperty("layoutDirection", Qt::LeftToRight);
    }
};

class PopupCheck final : public QObject {
    QFile file;
    QTextStream log;
    QPointer<QWidget> main, firstMain, center, menu;
    bool firstReady{};
    bool mainIntact() const {
        auto *frame = qobject_cast<QMainWindow *>(main.data());
        return frame && frame == firstMain && center && frame->centralWidget() == center &&
               frame->menuWidget() == menu && output && panel;
    }
    bool paired() const {
        if (!mainIntact() || !firstReady || !popup || !popup->handle()) return false;
        const auto frame = reinterpret_cast<HWND>(main->internalWinId());
        const auto tool = reinterpret_cast<HWND>(popup->winId());
        return QtMainFrameReady(frame) && GetPropW(frame, styler::OwnerProperty) &&
               GetPropW(frame, styler::OwnerProperty) == GetPropW(tool, styler::OwnerProperty) &&
               GetPropW(frame, styler::OwnerLeaseProperty) && GetPropW(tool, styler::OwnerLeaseProperty) &&
               GetPropW(frame, styler::OwnerLeaseProperty) != GetPropW(tool, styler::OwnerLeaseProperty) &&
               quintptr(GetPropW(tool, styler::AdapterProperty)) == 257;
    }
    QPointer<QObject> panel;
    QPointer<QQuickWindow> popup;
    QPointer<QQuickItem> output, row, close, content;
    std::atomic_int first{0}, swaps{0};
    const bool silentFlags = qEnvironmentVariableIntValue("WC_POPUP_REFRESH") == 12;
    const bool refresh = silentFlags || qEnvironmentVariableIntValue("WC_POPUP_REFRESH") == 1;
    const bool styles = qEnvironmentVariableIntValue("WC_POPUP_REFRESH") == 2;
    const bool reinsert = qEnvironmentVariableIntValue("WC_POPUP_REFRESH") == 3;
    const bool theme = qEnvironmentVariableIntValue("WC_POPUP_REFRESH") == 4;
    const bool windowStates = qEnvironmentVariableIntValue("WC_POPUP_REFRESH") == 7;
    int blockedEvents{}, unblockedEvents{};
    bool eventFilter(QObject *target, QEvent *event) override {
        if (!firstMain && event->type() == QEvent::Paint) {
            auto *frame = qobject_cast<QMainWindow *>(target);
            if (frame && frame->windowType() == Qt::Window && frame->isWindow() && !frame->parentWidget()) {
                firstMain = frame;
                qApp->removeEventFilter(this);
                auto h = reinterpret_cast<HWND>(frame->internalWinId());
                firstReady = QtMainFrameReady(h) && quintptr(GetPropW(h, styler::AttachTimingProperty)) == 1 &&
                    quintptr(GetPropW(h, styler::AdapterProperty)) == styler::Qt6WidgetsAdapter;
                log << "main first paint=" << firstReady << " class=" << frame->metaObject()->className()
                    << " adapter=" << quintptr(GetPropW(h, styler::AdapterProperty))
                    << " style=" << Qt::hex << quint32(GetWindowLongW(h, GWL_STYLE))
                    << " flags=" << quint32(frame->windowFlags()) << Qt::dec << Qt::endl;
            }
        }
        if (target == popup) {
            if (event->type() == QEvent::WindowBlocked) ++blockedEvents;
            if (event->type() == QEvent::WindowUnblocked) ++unblockedEvents;
        }
        return false;
    }
    const bool clearOutput = qEnvironmentVariableIntValue("WC_POPUP_REFRESH") == 9;
    const bool modalChild = qEnvironmentVariableIntValue("WC_POPUP_REFRESH") == 8;
    const bool mixedPress = qEnvironmentVariableIntValue("WC_POPUP_REFRESH") == 10;
    const bool permissionChange = qEnvironmentVariableIntValue("WC_POPUP_REFRESH") == 11;
    const bool fade = qEnvironmentVariableIntValue("WC_POPUP_REFRESH") == 13;
    const bool nativePalette = qEnvironmentVariableIntValue("WC_POPUP_REFRESH") == 14;
    const bool transitions = nativePalette || fade || permissionChange || mixedPress || modalChild || windowStates || qEnvironmentVariableIntValue("WC_POPUP_REFRESH") == 6;
    const bool heldReopen = qEnvironmentVariableIntValue("WC_POPUP_REFRESH") == 5;
    QPointer<QObject> palette, background;
    QPointer<QQuickItem> tabs, clear;
    std::unique_ptr<QObject> preview;
    std::atomic_int syncs{}, invalid{};
    int exposures{};
    qreal originalHeight{}, originalWidth{};
    QColor originalColor;
    QMetaObject::Connection scene;
    Qt::WindowFlags initialFlags;
    HWND initialWindow{};
    HANDLE initialOwner{};
    QPointer<QQuickItem> originalLight;
    bool gesture{};
    HANDLE controller{};
    std::unique_ptr<QSignalSpy> closeEvents;
    qreal titleWidth{};
    // Test input and pixel reads use the final layout. No values are sent
    // to the controller or to the QML component that places the light.
    bool click(QQuickItem *item) {
        if (!item || !item->isVisible() || !item->isEnabled() || item->window() != popup) return false;
        const auto pos = item->mapToScene(item->boundingRect().center()).toPoint();
        QTest::mouseClick(popup.data(), Qt::LeftButton, Qt::NoModifier, pos);
        return true;
    }
    void saveTitle(const QString &name) {
        if (!row || !popup || !popup->isVisible()) return;
        auto frame = popup->grabWindow();
        if (frame.isNull()) { log << name << " no raster readback" << Qt::endl; return; }
        auto *bar = row->parentItem();
        const auto ratio = frame.devicePixelRatio();
        const auto rect = QRectF(bar->mapToScene(QPointF{}) * ratio, bar->size() * ratio).toAlignedRect();
        auto image = frame.copy(rect);
        unsigned red{};
        for (int y = 0; y < image.height(); ++y)
            for (int x = 0; x < image.width(); ++x)
                red += (image.pixel(x, y) & 0xffffffu) == 0xff5f57u;
        log << name << " red pixels=" << red << " saved="
            << image.save(QFileInfo(file).absolutePath() + "/" + name + ".png") << Qt::endl;
    }
    void finish(bool ok) {
        log << (ok ? "PASS" : "FAIL") << Qt::endl;
        if (popup && popup->isVisible()) popup->close();
        if (main && !QApplication::activeModalWidget()) main->close();
        QTimer::singleShot(200, qApp, &QCoreApplication::quit);
    }
    static QQuickItem *named(QQmlContext *context, const char *id) {
        return context ? qobject_cast<QQuickItem *>(context->objectForName(id)) : nullptr;
    }
    QQuickItem *light() const {
        if (row)
            for (auto *item : row->childItems())
                if (item->objectName() == "macdowsTitleLights") return item;
        return nullptr;
    }
    bool ready(bool enabled = true) const {
        auto *lamp = light();
        return lamp && lamp->isVisible() && lamp->isEnabled() == enabled && close && !close->isVisible() && !close->isEnabled() &&
               lamp->x() == 0 && lamp->width() > 0 && lamp->width() == close->width() &&
               content && content->isEnabled() && content->width() > 0;
    }
    bool originalReady() const {
        return !light() && row && close && close->parentItem() == row &&
            close->isVisible() && close->isEnabled() && content && content->width() == titleWidth;
    }
    void watch(bool expectOriginal = false, bool enabled = true) {
        first.store(0);
        connect(popup, &QQuickWindow::beforeSynchronizing, this, [this, expectOriginal, enabled] {
            first.store((expectOriginal ? originalReady() : ready(enabled)) ? 1 : -1);
        }, static_cast<Qt::ConnectionType>(Qt::DirectConnection | Qt::SingleShotConnection));
    }
    void inspect() {
        int views{};
        for (auto *widget : QApplication::allWidgets()) {
            auto *view = qobject_cast<QQuickWidget *>(widget);
            if (!view || !view->rootObject()) continue;
            ++views;
            auto *context = qmlContext(view->rootObject());
            auto *candidate = context ? context->objectForName("popupPanel") : nullptr;
            if (!candidate || !named(context, "outputButton")) continue;
            if (panel) { log << "ambiguous panel" << Qt::endl; return finish(false); }
            panel = candidate;
            output = named(context, "outputButton");
            main = view->window();
            if (auto *frame = qobject_cast<QMainWindow *>(main.data())) {
                center = frame->centralWidget();
                menu = frame->menuWidget();
                log << "main same=" << (main == firstMain) << " menu=" << bool(menu) << " center=" << bool(center)
                    << " ready=" << QtMainFrameReady(reinterpret_cast<HWND>(main->internalWinId())) << Qt::endl;
            }
        }
        log << "quickViews=" << views << " panel=" << bool(panel)
            << " modal=" << bool(QApplication::activeModalWidget()) << Qt::endl;
        auto *dialog = QApplication::activeModalWidget();
        if (dialog && dialog->objectName() == "QQuickWidgetSplashScreen") {
            // A regular close request on the fresh profile. Never choose a
            // telemetry, account, license, or project configuration option.
            log << "splash close accepted=" << dialog->close() << Qt::endl;
            QTimer::singleShot(1200, this, &PopupCheck::openPanel);
            return;
        }
        openPanel();
    }
    void openPanel() {
        if (!panel || !output || QApplication::activeModalWidget()) {
            for (auto *widget : QApplication::topLevelWidgets())
                if (widget->isVisible()) log << "visible " << widget->metaObject()->className() << Qt::endl;
            return finish(false);
        }
        // On cold starts the project can finish loading after the splash.
        // Wait for the real action to become usable, never enable it here.
        if (!output->isEnabled()) {
            log << "waiting for status action" << Qt::endl;
            auto *deadline = new QTimer(this);
            deadline->setSingleShot(true);
            connect(deadline, &QTimer::timeout, this, [this, deadline] {
                deadline->deleteLater();
                log << "project did not enable the status action" << Qt::endl;
                finish(false);
            });
            connect(output, &QQuickItem::enabledChanged, deadline, [this, deadline] {
                if (!deadline->isActive() || !output || !output->isEnabled()) return;
                deadline->stop();
                deadline->deleteLater();
                QTimer::singleShot(0, this, &PopupCheck::openPanel);
            });
            deadline->start(5000);
            return;
        }
        popup = panel->property("window").value<QQuickWindow *>();
        log << "output visible=" << output->isVisible() << " enabled=" << output->isEnabled()
            << " popup=" << bool(popup) << Qt::endl;
        if (!popup || !output->isEnabled() || !output->isVisible() || popup->isVisible()) return finish(false);
        auto *context = qmlContext(popup);
        row = named(context, "row");
        close = named(context, "closeIndicator");
        content = named(context, "titleBarContent");
        log << "row=" << bool(row) << " close=" << bool(close) << " content=" << bool(content)
            << " nativeBefore=" << bool(popup->handle()) << " transient=" << bool(popup->transientParent()) << Qt::endl;
        if (!row || !close || !content) return finish(false);
        auto *handler = context->objectForName("dragHandler");
        if (!handler || handler->parent() != row->parentItem()) return finish(false);
        if (permissionChange) {
            // Test-only policy on the disposable original, before its first show.
            // The adapter sees only the existing item's ordinary enabled binding.
            QQmlComponent policy(context->engine());
            policy.setData(R"QML(
import QtQuick
QtObject {
    id: settings
    required property Item original
    property bool permit: true
    Component.onCompleted: original.enabled = Qt.binding(function() { return settings.permit })
}
)QML", QUrl());
            preview.reset(policy.createWithInitialProperties({{"original", QVariant::fromValue(close.data())}}, context));
            if (!preview) { log << policy.errorString() << Qt::endl; return finish(false); }
        }
        closeEvents = std::make_unique<QSignalSpy>(close.data(), SIGNAL(clicked()));
        if (!closeEvents->isValid()) return finish(false);
        watch();
        if (!QMetaObject::invokeMethod(output, "click", Qt::DirectConnection)) return finish(false);
        QTimer::singleShot(650, this, &PopupCheck::observe);
    }
    void observe() {
        if (!popup || !popup->handle()) { log << "no window" << Qt::endl; return finish(false); }
        auto hwnd = reinterpret_cast<HWND>(popup->winId());
        auto owner = GetWindow(hwnd, GW_OWNER);
        wchar_t cls[128]{}, parent[128]{};
        GetClassNameW(hwnd, cls, 128);
        GetClassNameW(owner, parent, 128);
        log << "classes=" << QString::fromWCharArray(cls) << "/" << QString::fromWCharArray(parent)
            << " titleLength=" << GetWindowTextLengthW(hwnd) << " visible=" << popup->isVisible()
            << " type=" << int(popup->type()) << " style=" << Qt::hex << GetWindowLongPtrW(hwnd, GWL_STYLE)
            << " ex=" << GetWindowLongPtrW(hwnd, GWL_EXSTYLE) << Qt::dec << Qt::endl;
        log << "firstSync=" << first.load() << " ready=" << ready()
            << " adapter=" << quintptr(GetPropW(hwnd, styler::AdapterProperty))
            << " timing=" << quintptr(GetPropW(hwnd, styler::AttachTimingProperty))
            << " originalVisible=" << close->isVisible() << " originalEnabled=" << close->isEnabled() << Qt::endl;
        log << "main and popup separately registered=" << paired() << Qt::endl;
        const bool good = first.load() == 1 && ready() && paired() &&
            quintptr(GetPropW(hwnd, styler::AdapterProperty)) == 257 &&
            quintptr(GetPropW(hwnd, styler::AttachTimingProperty)) == 1;
        if ((!clearOutput && !transitions && !heldReopen && !theme && !refresh && !styles && !reinsert) || !good) saveTitle(good ? "output" : "unmounted");
        if (!good) return finish(false);
        titleWidth = content->width();
        log << "title content=" << titleWidth << " original=" << close->width()
            << " lamp=" << light()->width() << " left=" << light()->x() << Qt::endl;
        if (!panel->property("outputVisible").toBool() || content->childItems().isEmpty()) return finish(false);
        if (transitions) return holdAcrossTransitions();
        if (heldReopen) return holdAcrossReopen();
        if (theme) return previewTheme(hwnd);
        if (reinsert) return reinsertRow(hwnd);
        if (styles) {
            initialWindow = hwnd;
            initialOwner = GetPropW(hwnd, styler::OwnerProperty);
            initialFlags = popup->flags();
            if (!initialOwner) return finish(false);
            changeStyle(0);
            return;
        }
        if (refresh) {
            originalLight = light();
            watch(false, !silentFlags);
            if (silentFlags) {
                if (!moduleLoaded()) return finish(false);
                connect(close, &QQuickItem::enabledChanged, this, [this] { ++exposures; });
                connect(close, &QQuickItem::visibleChanged, this, [this] { ++exposures; });
                // No scene update between changing the original and delivering input.
                QKeyEvent down(QEvent::KeyPress, Qt::Key_Shift, Qt::ShiftModifier);
                QKeyEvent up(QEvent::KeyRelease, Qt::Key_Shift, Qt::NoModifier);
                close->setEnabled(false);
                QCoreApplication::sendEvent(popup.data(), &down);
                const bool disabled = ready(false);
                close->setEnabled(true);
                QCoreApplication::sendEvent(popup.data(), &up);
                log << "silent input disabled=" << disabled << " restored=" << ready()
                    << " close signals=" << closeEvents->count() << " original changes=" << exposures << Qt::endl;
                if (!disabled || !ready() || closeEvents->count() || exposures || originalLight != light())
                    return finish(false);
                close->setEnabled(false);
            }
            row->setProperty("layoutDirection", Qt::RightToLeft);
            QTimer::singleShot(260, this, &PopupCheck::mirrored);
            return;
        }
        auto *toolbar = qmlContext(content->childItems().front());
        auto *issues = named(toolbar, "issuesButton");
        auto *clear = named(toolbar, "clearButton");
        log << "tabs=" << bool(issues) << " additional action=" << bool(clear) << Qt::endl;
        if (clearOutput && !checkEmptyOutput(toolbar, clear)) return finish(false);
        if (!clear || !clear->isEnabled() || !click(issues)) return finish(false);
        QTimer::singleShot(150, this, &PopupCheck::checkIssues);
    }
    bool moduleLoaded() {
        auto module = qEnvironmentVariable("WC_QT_TITLE_MODULE");
        if (module.isEmpty()) return false;
        if (!GetModuleHandleW(module.toStdWString().c_str()))
            module.insert(module.lastIndexOf('-'), QString("-") + qVersion());
        const bool loaded = GetModuleHandleW(module.toStdWString().c_str()) != nullptr;
        log << "adapter module=" << module << " loaded=" << loaded << Qt::endl;
        return loaded;
    }
    bool checkEmptyOutput(QQmlContext *toolbar, QQuickItem *button) {
        // The controller created this disposable settings path and blank project.
        // Refuse the action if this panel has any output. Do not populate a log.
        auto *view = named(toolbar, "outputPanel");
        if (!button || !view || !view->isVisible() || !moduleLoaded() ||
            !panel->property("outputVisible").toBool() || panel->property("issuesVisible").toBool() ||
            panel->property("mcuOutputVisible").toBool()) return false;
        QQmlContext *scope = nullptr;
        for (auto *item : view->findChildren<QQuickItem *>()) {
            auto *ctx = qmlContext(item);
            if (ctx && ctx->objectForName("root") == view && ctx->objectForName("parentListModel")) {
                scope = ctx;
                break;
            }
        }
        QPointer<QAbstractItemModel> model = scope ?
            qobject_cast<QAbstractItemModel *>(scope->objectForName("parentListModel")) : nullptr;
        auto *list = named(scope, "parentList");
        auto empty = [&] {
            return model && model->rowCount() == 0 && list && list->property("count").isValid() &&
                   list->property("count").toInt() == 0 && list->property("model").value<QObject *>() == model;
        };
        log << "output context=" << bool(scope) << " model rows=" << (model ? model->rowCount() : -1)
            << " repeater=" << bool(list) << " empty=" << empty() << Qt::endl;
        if (!empty() || view->property("unreadMessages").toInt() || !ready()) return false;
        QPointer<QQuickItem> lamp = light();
        QSignalSpy clearClicks(button, SIGNAL(clicked()));
        QSignalSpy resets(model, &QAbstractItemModel::modelReset);
        QSignalSpy changed(view, &QQuickItem::visibleChanged);
        QSignalSpy shown(close, &QQuickItem::visibleChanged);
        QSignalSpy enabled(close, &QQuickItem::enabledChanged);
        if (!clearClicks.isValid() || !view->setProperty("unreadMessages", 2) ||
            panel->property("unreadOutput").toInt() != 2 || !empty() || !click(button)) return false;
        const auto unread = panel->property("unreadOutput").toInt();
        log << "clear clicks=" << clearClicks.count() << " resets=" << resets.count()
            << " unread=2->" << unread << " tab changes=" << changed.count()
            << " close signals=" << closeEvents->count() << " original flag changes="
            << shown.count() + enabled.count() << " same lamp=" << (lamp && lamp == light()) << Qt::endl;
        return clearClicks.count() == 1 && !unread && !changed.count() && !closeEvents->count() &&
               !shown.count() && !enabled.count() && empty() && lamp && lamp == light() && ready() &&
               panel->property("outputVisible").toBool() && content->width() == titleWidth;
    }
    void holdAcrossTransitions() {
        // Use the installed panel's real pressed/released path. Changes below
        // finish in one event, before its original title can be drawn again.
        originalLight = light();
        auto *header = row->parentItem();
        auto *toolbar = content->childItems().front();
        auto *ctx = qmlContext(toolbar);
        auto *issues = named(ctx, "issuesButton");
        auto *clearButton = named(ctx, "clearButton");
        if (!header || !issues || !clearButton || !clearButton->isEnabled() || !originalLight ||
            row->property("layoutDirection").toInt() != Qt::LeftToRight) return finish(false);
        QSignalSpy shown(close, &QQuickItem::visibleChanged);
        QSignalSpy enabled(close, &QQuickItem::enabledChanged);
        auto held = [&](const char *phase, auto transition) {
            const auto before = closeEvents->count();
            const auto pos = originalLight->mapToScene(originalLight->boundingRect().center()).toPoint();
            QTest::mousePress(popup.data(), Qt::LeftButton, Qt::NoModifier, pos);
            const bool down = originalLight && originalLight->property("pressed").toBool();
            transition();
            QTest::mouseRelease(popup.data(), Qt::LeftButton, Qt::NoModifier, pos);
            log << phase << " held=" << down << " unintended=" << closeEvents->count()-before
                << " visible=" << (popup && popup->isVisible()) << " same=" << (originalLight && originalLight == light())
                << " original flag changes=" << shown.count() + enabled.count() << Qt::endl;
            return down && closeEvents->count() == before && popup && popup->isVisible() && ready() &&
                originalLight == light() && !shown.count() && !enabled.count() && content->width() == titleWidth;
        };
        watch();
        if (nativePalette) {
            const auto hwnd = reinterpret_cast<HWND>(popup->winId());
            if (!moduleLoaded() || GetWindowThreadProcessId(hwnd, nullptr) != GetCurrentThreadId() ||
                !held("native theme", [&] { SendMessageW(hwnd, WM_THEMECHANGED, 0, 0); }) ||
                !held("native colors", [&] { SendMessageW(hwnd, WM_SYSCOLORCHANGE, 0, 0); }) ||
                !held("high contrast", [&] { SendMessageW(hwnd, WM_SETTINGCHANGE, SPI_SETHIGHCONTRAST, 0); }) ||
                !held("frame metrics", [&] { SendMessageW(hwnd, WM_SETTINGCHANGE, SPI_SETNONCLIENTMETRICS, 0); }) ||
                !held("passive resize", [&] {
                    const auto original = popup->size();
                    popup->resize(original.width() + 40, original.height());
                    log << "popup resized=" << (popup->size() != original) << Qt::endl;
                    popup->resize(original);
                }))
                return finish(false);
        } else if (fade) {
            if (!moduleLoaded() || header->opacity() != 1) return finish(false);
            auto *peer = QAccessible::queryAccessibleInterface(originalLight);
            auto *actions = peer ? peer->actionInterface() : nullptr;
            if (!actions || !actions->actionNames().contains(QAccessibleActionInterface::pressAction()))
                return finish(false);
            // The same live popup must reject both a new accessible action
            // while transparent and a held click spanning the transition.
            QSignalSpy clicks(originalLight, SIGNAL(clicked()));
            header->setOpacity(0);
            actions->doAction(QAccessibleActionInterface::pressAction());
            QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
            header->setOpacity(1);
            log << "transparent clicks=" << clicks.count() << " forwarded=" << closeEvents->count() << Qt::endl;
            if (clicks.count() != 1 || closeEvents->count() || !ready() ||
                !held("header fade", [&] {
                    header->setOpacity(0);
                    header->setOpacity(1);
                })) return finish(false);
        } else if (permissionChange) {
            if (!moduleLoaded() || !preview) return finish(false);
            ReleaseTransition release;
            release.permission = preview.get();
            if (!connect(originalLight, SIGNAL(released()), &release, SLOT(revokeAndRestore())) ||
                !held("released permission", [] {}) || !release.ran) return finish(false);
            log << "release permission restored=1" << Qt::endl;
        } else if (mixedPress) {
            if (!moduleLoaded()) return finish(false);
            const auto hwnd = reinterpret_cast<HWND>(popup->winId());
            if (!IsWindowEnabled(hwnd)) return finish(false);
            auto *iface = QAccessible::queryAccessibleInterface(originalLight);
            auto *actions = iface ? iface->actionInterface() : nullptr;
            if (!actions || !actions->actionNames().contains(QAccessibleActionInterface::pressAction()))
                return finish(false);
            bool blocked{}, recovered{};
            QSignalSpy lampCommands(originalLight.data(), SIGNAL(clicked()));
            if (!lampCommands.isValid()) return finish(false);
            if (!held("native and accessible", [&] {
                EnableWindow(hwnd, FALSE);
                if (!IsWindowEnabled(hwnd)) {
                    actions->doAction(QAccessibleActionInterface::pressAction());
                    QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
                    blocked = !closeEvents->count() && popup && popup->isVisible() && !IsWindowEnabled(hwnd);
                }
                EnableWindow(hwnd, TRUE);
                recovered = IsWindowEnabled(hwnd) && popup && hwnd == reinterpret_cast<HWND>(popup->winId());
                log << "same lamp blocked=" << blocked << " recovered=" << recovered << " accessible clicks="
                    << lampCommands.count() << " still pressed="
                    << bool(originalLight && originalLight->property("pressed").toBool()) << Qt::endl;
            }) || !blocked || !recovered) return finish(false);
        } else if (modalChild) {
            if (!moduleLoaded()) return finish(false);
            const auto hwnd = reinterpret_cast<HWND>(popup->winId());
            popup->installEventFilter(this);
            bool blocked = false;
            auto logPress = [&] {
                quint32 revision{};
                auto *guard = originalLight ? originalLight->property("guard").value<QObject *>() : nullptr;
                if (!guard || !QMetaObject::invokeMethod(guard, "pressRevision", Q_RETURN_ARG(quint32, revision), Q_ARG(int, 0)))
                    return;
                log << "pressedRevision=" << originalLight->property("pressedLayout").toDouble()
                    << " currentRevision=" << revision << " managed=" << bool(GetPropW(hwnd, styler::OwnerProperty))
                    << " sameHandle=" << (popup && hwnd == reinterpret_cast<HWND>(popup->winId())) << Qt::endl;
            };
            if (!held("modal child", [&] {
                logPress();
                QWindow dialog;
                dialog.setTransientParent(popup);
                dialog.setModality(Qt::WindowModal);
                dialog.show();
                const bool modal = QGuiApplication::modalWindow() == &dialog;
                const bool native = !IsWindowEnabled(hwnd);
                blocked = modal && (native || blockedEvents > 0);
                log << "modal=" << modal << " blockedEvents=" << blockedEvents << " nativeDisabled=" << native
                    << " pressed=" << bool(originalLight && originalLight->property("pressed").toBool()) << Qt::endl;
                logPress();
                dialog.hide();
                logPress();
                log << "unblockedEvents=" << unblockedEvents << " enabled=" << bool(IsWindowEnabled(hwnd))
                    << " visible=" << (popup && popup->isVisible()) << " same=" << (light() == originalLight) << Qt::endl;
            })) return finish(false);
            popup->removeEventFilter(this);
            log << "blocked=" << blocked << " enabled again=" << bool(IsWindowEnabled(hwnd)) << Qt::endl;
            if (!blocked || !IsWindowEnabled(hwnd)) return finish(false);
        } else if (windowStates) {
            if (popup->windowState() != Qt::WindowNoState) return finish(false);
            QSignalSpy changed(popup.data(), &QWindow::windowStateChanged);
            const bool kept = held("maximize and restore", [&] {
                popup->setWindowState(Qt::WindowMaximized);
                popup->setWindowState(Qt::WindowNoState);
            });
            log << "state events=" << changed.count() << " sameWidth=" << (content && content->width() == titleWidth)
                << Qt::endl;
            if (!kept || changed.count() < 2 || popup->windowState() != Qt::WindowNoState) return finish(false);
        } else {
            if (!held("mirror", [&] {
                row->setProperty("layoutDirection", Qt::RightToLeft);
                row->setProperty("layoutDirection", Qt::LeftToRight);
            })) return finish(false);
            if (!held("spacing", [&] {
                const auto spacing = row->property("spacing");
                row->setProperty("spacing", 12);
                row->setProperty("spacing", spacing);
            })) return finish(false);
            if (!held("header transform", [&] {
                const auto scale = header->scale();
                header->setScale(0.7);
                header->setScale(scale);
            })) return finish(false);
            ReleaseTransition release;
            release.row = row;
            if (!connect(originalLight, SIGNAL(released()), &release, SLOT(reverseTwice())) ||
                !held("released mirror", [] {}) || !release.ran) return finish(false);
        }
        popup->update();
        QTimer::singleShot(220, this, [this] {
            log << "firstSync=" << first.load() << " stable=" << (ready() && light() == originalLight)
                << (nativePalette ? " native palette" : fade ? " header fade" : permissionChange ? " permission round trip" : mixedPress ? " mixed press" : modalChild ? " modal round trip" : windowStates ? " state round trip" : " release handler ran=1") << Qt::endl;
            if (first.load() != 1 || !ready() || light() != originalLight || closeEvents->count() ||
                !content || content->childItems().isEmpty()) return finish(false);
            auto *ctx = qmlContext(content->childItems().front());
            auto *clearButton = named(ctx, "clearButton");
            if (!clearButton || !clearButton->isEnabled() || !click(named(ctx, "issuesButton"))) return finish(false);
            QTimer::singleShot(150, this, &PopupCheck::checkIssues);
        });
    }
    void holdAcrossReopen() {
        // Close with the existing status-bar action, not the lamp. Deliver
        // the outstanding release only after the next real presentation.
        originalLight = light();
        const auto pos = originalLight->mapToScene(originalLight->boundingRect().center()).toPoint();
        QTest::mousePress(popup.data(), Qt::LeftButton, Qt::NoModifier, pos);
        const bool held = originalLight && originalLight->property("pressed").toBool();
        const bool hidden = held && output && QMetaObject::invokeMethod(output, "click", Qt::DirectConnection) &&
                            popup && !popup->isVisible() && panel && !panel->property("outputVisible").toBool();
        log << "held=" << held << " status action hid panel=" << hidden << " close signals=" << closeEvents->count() << Qt::endl;
        if (!hidden || closeEvents->count()) return finish(false);
        QTimer::singleShot(160, this, [this, pos] {
            if (!popup || popup->isVisible() || !output) return finish(false);
            watch();
            if (!QMetaObject::invokeMethod(output, "click", Qt::DirectConnection)) return finish(false);
            QTimer::singleShot(350, this, [this, pos] {
                if (!popup || !popup->isVisible() || !ready() || !panel || !panel->property("outputVisible").toBool() ||
                    !main || !main->isVisible() || first.load() != 1 || content->width() != titleWidth)
                    return finish(false);
                const bool same = originalLight && light() == originalLight;
                const bool pressed = light()->property("pressed").toBool();
                QTest::mouseRelease(popup.data(), Qt::LeftButton, Qt::NoModifier, pos);
                log << "reopened firstSync=" << first.load() << " same lamp=" << same << " still pressed=" << pressed
                    << " release close signals=" << closeEvents->count() << " visible=" << (popup && popup->isVisible()) << Qt::endl;
                if (closeEvents->count() || !popup || !popup->isVisible() || !ready()) return finish(false);
                if (!click(light())) return finish(false);
                QTimer::singleShot(160, this, &PopupCheck::reopen);
            });
        });
    }
    void previewTheme(HWND hwnd) {
        auto *context = qmlContext(row);
        QQmlExpression values(context, row, "StudioTheme.Values");
        palette = values.evaluate().value<QObject *>();
        background = context->objectForName("background");
        tabs = content->childItems().front();
        clear = named(qmlContext(tabs), "clearButton");
        if (!palette || !background || !clear || !clear->isEnabled()) {
            log << "theme source=" << bool(palette) << " background=" << bool(background)
                << " clear=" << bool(clear) << " " << values.error().toString() << Qt::endl;
            return finish(false);
        }
        // Temporary QML bindings exercise the installed component's own
        // dependency chain. Disabling them restores the original expressions.
        QQmlComponent probe(context->engine());
        probe.setData(R"QML(
import QtQuick
QtObject {
    required property QtObject values
    property bool previewing: false
    property Binding scale: Binding {
        target: values; property: "scaleFactor"; value: 1.5; when: previewing
        restoreMode: Binding.RestoreBindingOrValue
    }
    property Binding tint: Binding {
        target: values; property: "themePopoutBackground"; value: "#314860"; when: previewing
        restoreMode: Binding.RestoreBindingOrValue
    }
}
)QML", QUrl());
        preview.reset(probe.createWithInitialProperties({{"values", QVariant::fromValue(palette.data())}}, context));
        if (!preview) { log << probe.errorString() << Qt::endl; return finish(false); }
        originalLight = light();
        originalHeight = row->height();
        originalWidth = close->width();
        originalColor = background->property("color").value<QColor>();
        initialWindow = hwnd;
        initialOwner = GetPropW(hwnd, styler::OwnerProperty);
        initialFlags = popup->flags();
        if (!initialOwner || !originalColor.isValid()) return finish(false);
        connect(close, &QQuickItem::visibleChanged, this, [this] { if (close && close->isVisible()) ++exposures; });
        connect(close, &QQuickItem::enabledChanged, this, [this] { if (close && close->isEnabled()) ++exposures; });
        scene = connect(popup, &QQuickWindow::beforeSynchronizing, this, [this] {
            ++syncs;
            if (!ready() || originalLight != light() || !tabs || !clear || !clear->isEnabled() ||
                tabs->parentItem() != content || originalLight->height() != row->height() ||
                content->width() + close->width() != row->width()) ++invalid;
        }, Qt::DirectConnection);
        log << "normal row=" << originalHeight << " key=" << originalWidth
            << " background=" << originalColor.name() << Qt::endl;
        changeTheme(true);
    }
    void changeTheme(bool alternate) {
        syncs = invalid = 0;
        watch();
        if (!preview->setProperty("previewing", alternate)) return finish(false);
        popup->update();
        QTimer::singleShot(450, this, [this, alternate] {
            if (!popup || !row || !background || !close || !content || !originalLight) return finish(false);
            const auto color = background->property("color").value<QColor>();
            const bool expected = alternate
                ? color == QColor("#314860") && row->height() > originalHeight && close->width() > originalWidth
                : color == originalColor && row->height() == originalHeight && close->width() == originalWidth &&
                    content->width() == titleWidth;
            const bool same = initialWindow == reinterpret_cast<HWND>(popup->winId()) && initialFlags == popup->flags() &&
                GetPropW(initialWindow, styler::OwnerProperty) == initialOwner && originalLight == light();
            saveTitle(alternate ? "expanded" : "normal");
            log << "alternate=" << alternate << " row=" << row->height() << " lamp=" << originalLight->width()
                << " background=" << color.name() << " first=" << first.load() << " syncs=" << syncs.load()
                << " invalid=" << invalid.load() << " exposed=" << exposures << " close signals=" << closeEvents->count()
                << " same window and light=" << same << " expected=" << expected << Qt::endl;
            if (!expected || !same || first.load() != 1 || !syncs.load() || invalid.load() ||
                exposures || closeEvents->count() || !ready()) return finish(false);
            if (alternate) return changeTheme(false);
            disconnect(scene);
            preview.reset();
            restore();
        });
    }
    void reinsertRow(HWND hwnd) {
        auto *header = row->parentItem();
        QPointer<QQuickItem> previous = light();
        QPointer<QQuickItem> toolbar = content->childItems().front();
        const auto lease = GetPropW(hwnd, styler::OwnerProperty);
        if (!lease || !header || !previous || !toolbar) return finish(false);
        // Force one queued layout pass while the row is off the scene,
        // without presenting an empty frame or replacing the real QML items.
        watch();
        row->setParentItem(nullptr);
        const bool invoked = previous && QMetaObject::invokeMethod(previous, "clicked", Qt::DirectConnection);
        QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
        const bool released = !light() && close && close->parentItem() == row && close->isEnabled();
        const bool staleBlocked = invoked && !closeEvents->count();
        row->setParentItem(header);
        popup->update();
        log << "row withdrawn=" << released << " retired click blocked=" << staleBlocked << Qt::endl;
        if (!released || !staleBlocked) return finish(false);
        QTimer::singleShot(260, this, [this, hwnd, lease, toolbar, previous] {
            const bool same = popup && popup->handle() && reinterpret_cast<HWND>(popup->winId()) == hwnd &&
                GetPropW(hwnd, styler::OwnerProperty) == lease && toolbar && content &&
                toolbar->parentItem() == content && content->width() == titleWidth;
            const bool bound = ready() && light() != previous && row->childItems().front() == light();
            log << "reinsert firstSync=" << first.load() << " mounted=" << bound
                << " same window, owner and toolbar=" << same << " close signals=" << closeEvents->count() << Qt::endl;
            if (!same || !bound || first.load() != 1 || closeEvents->count()) return finish(false);
            saveTitle("reinserted");
            restore();
        });
    }
    void changeStyle(int step) {
        const bool withdraw = !(step % 2);
        const auto flag = step < 2 ? Qt::WindowTransparentForInput : Qt::WindowDoesNotAcceptFocus;
        watch(withdraw);
        popup->setFlags(withdraw ? initialFlags | flag : initialFlags);
        popup->update();
        QTimer::singleShot(250, this, [this, step, withdraw, flag] {
            const bool same = popup && popup->isVisible() && popup->handle() &&
                reinterpret_cast<HWND>(popup->winId()) == initialWindow &&
                GetPropW(initialWindow, styler::OwnerProperty) == initialOwner;
            const bool correct = (withdraw ? originalReady() : ready()) && content->width() == titleWidth;
            log << "style step=" << step << " firstSync=" << first.load() << " same owner and window=" << same
                << " original=" << originalReady() << " mounted=" << ready()
                << " close signals=" << closeEvents->count() << Qt::endl;
            if (!same || !correct || first.load() != 1 || closeEvents->count() ||
                popup->flags().testFlag(flag) != withdraw || !panel || !panel->property("outputVisible").toBool())
                return finish(false);
            if (step == 3) restore();
            else changeStyle(step + 1);
        });
    }
    void mirrored() {
        log << "mirror firstSync=" << first.load() << " left=" << (light() ? light()->x() : -1)
            << " same light=" << (originalLight && originalLight == light()) << Qt::endl;
        if (silentFlags) log << "silent mirror disabled=" << ready(false) << " original changes=" << exposures << Qt::endl;
        if (first.load() != 1 || !ready(!silentFlags) || light() != originalLight ||
            row->childItems().back() != light() || content->width() != titleWidth) return finish(false);
        saveTitle("mirrored");
        watch();
        if (silentFlags) close->setEnabled(true);
        row->setProperty("layoutDirection", Qt::LeftToRight);
        QTimer::singleShot(300, this, &PopupCheck::drag);
    }
    void drag() {
        if (silentFlags) {
            log << "silent return firstSync=" << first.load() << " enabled=" << ready()
                << " original changes=" << exposures << Qt::endl;
            if (exposures) return finish(false);
        }
        if (first.load() != 1 || !ready() || light() != originalLight || row->childItems().front() != light() ||
            !panel || panel->property("__movedManually").toBool()) return finish(false);
        auto *handler = qmlContext(popup)->objectForName("dragHandler");
        if (!handler || handler->parent() != row->parentItem()) return finish(false);
        // Send a Qt test touch sequence to the existing title content. The
        // host sets __movedManually only after its own DragHandler activates.
        auto *device = QTest::createTouchDevice();
        auto events = QTest::touchEvent(popup.data(), device, false);
        const auto origin = content->mapToScene(content->boundingRect().center()).toPoint();
        const QPoint step(QGuiApplication::styleHints()->startDragDistance() + 1, 0);
        events.press(0, origin).commit();
        events.move(0, origin + step).commit();
        events.move(0, origin + step * 2).commit();
        gesture = panel && panel->property("__movedManually").toBool();
        events.release(0, origin + step * 2).commit();
        log << "original drag activated=" << gesture << " close signals=" << closeEvents->count()
            << " panel unchanged=" << (panel && panel->property("outputVisible").toBool()) << Qt::endl;
        if (!ready() || closeEvents->count() || !panel->property("outputVisible").toBool()) return finish(false);
        QTimer::singleShot(400, this, &PopupCheck::idle);
    }
    static qint64 cpu(HANDLE process) {
        FILETIME a{}, b{}, kernel{}, user{};
        if (!GetProcessTimes(process, &a, &b, &kernel, &user)) return -1;
        const auto ticks = [](FILETIME t) { return (qint64(t.dwHighDateTime) << 32) + t.dwLowDateTime; };
        return ticks(kernel) + ticks(user);
    }
    void idle() {
        if (!ready() || !row) return finish(false);
        controller = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE,
                                 qEnvironmentVariableIntValue("WC_DOCK_PID"));
        if (!controller || cpu(controller) < 0) return finish(false);
        connect(popup, &QQuickWindow::frameSwapped, this, [this] { ++swaps; }, Qt::DirectConnection);
        auto changes = std::make_shared<QSignalSpy>(row.data(), &QQuickItem::childrenChanged);
        QElapsedTimer elapsed;
        elapsed.start();
        const auto start = cpu(controller), appStart = cpu(GetCurrentProcess());
        QTimer::singleShot(2000, this, [this, elapsed, start, appStart, changes] {
            log << "idle ms=" << elapsed.elapsed() << " scene swaps=" << swaps.load()
                << " title child changes=" << changes->count()
                << " controllerCpuMs=" << (cpu(controller) - start)/10000.
                << " applicationCpuMs=" << (cpu(GetCurrentProcess()) - appStart)/10000. << Qt::endl;
            if (!ready() || light() != originalLight || !changes->isValid() || changes->count())
                return finish(false);
            restore();
        });
    }
    void checkIssues() {
        if (!ready() || !panel->property("issuesVisible").toBool() || closeEvents->count() ||
            content->width() != titleWidth) return finish(false);
        log << "original tab switched to issues" << Qt::endl;
        if (mixedPress) {
            if (!originalLight || originalLight != light()) return finish(false);
            auto *iface = QAccessible::queryAccessibleInterface(originalLight);
            auto *actions = iface ? iface->actionInterface() : nullptr;
            if (!actions || !actions->actionNames().contains(QAccessibleActionInterface::pressAction()))
                return finish(false);
            actions->doAction(QAccessibleActionInterface::pressAction());
            log << "fresh accessible press" << Qt::endl;
        } else if (!click(light())) return finish(false);
        QTimer::singleShot(150, this, &PopupCheck::reopen);
    }
    void reopen() {
        log << "close signals=" << closeEvents->count() << " visible=" << (popup && popup->isVisible())
            << " main visible=" << (main && main->isVisible()) << Qt::endl;
        if (!popup || popup->isVisible() || closeEvents->count() != 1 || !main || !main->isVisible())
            return finish(false);
        watch();
        if (!output || !QMetaObject::invokeMethod(output, "click", Qt::DirectConnection)) return finish(false);
        QTimer::singleShot(350, this, &PopupCheck::restore);
    }
    void restore() {
        if (!theme && !refresh && !styles && !reinsert) log << "reopen firstSync=" << first.load() << " ready=" << ready() << Qt::endl;
        if (first.load() != 1 || !ready() || !paired() || !panel->property("outputVisible").toBool()) return finish(false);
        if (!controller) controller = OpenProcess(SYNCHRONIZE, FALSE, qEnvironmentVariableIntValue("WC_DOCK_PID"));
        if (!controller) return finish(false);
        auto *ended = new QWinEventNotifier(controller, this);
        connect(ended, &QWinEventNotifier::activated, this, [this, ended] {
            ended->setEnabled(false);
            QTimer::singleShot(150, this, &PopupCheck::restored);
        });
        auto stop = OpenEventW(EVENT_MODIFY_STATE, FALSE, qEnvironmentVariable("WC_DOCK_STOP").toStdWString().c_str());
        if (!stop) return finish(false);
        const bool sent = SetEvent(stop);
        CloseHandle(stop);
        if (!sent) finish(false);
    }
    void restored() {
        const bool original = popup && popup->isVisible() && !light() && close && close->isVisible() &&
            close->isEnabled() && close->parentItem() == row && content && content->width() == titleWidth &&
            !GetPropW(reinterpret_cast<HWND>(popup->winId()), styler::OwnerProperty);
        log << "restored original=" << original << Qt::endl;
        auto frame = main ? reinterpret_cast<HWND>(main->internalWinId()) : nullptr;
        const bool returned = mainIntact() && QtMainFrameReturned(frame) && !GetPropW(frame, styler::OwnerProperty);
        log << "main restored with original contents=" << returned << Qt::endl;
        if (!original || !returned) return finish(false);
        if (theme || styles || reinsert) return finish(!closeEvents->count());
        if (refresh) return finish(gesture && !closeEvents->count());
        saveTitle("restored");
        finish(click(close) && closeEvents->count() == 2 && !popup->isVisible() && main->isVisible());
    }
public:
    ~PopupCheck() override { if (controller) CloseHandle(controller); }
    explicit PopupCheck(const QString &path) : file(path), log(&file) {
        if (!file.open(QFile::WriteOnly | QFile::NewOnly)) return;
        log << "QGenericPlugin Qt " << qVersion() << Qt::endl;
        qApp->installEventFilter(this);
        QTimer::singleShot(6300, this, &PopupCheck::inspect);
    }
};
}
class PopupCheckFactory : public QGenericPlugin {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID QGenericPluginFactoryInterface_iid FILE "check.json")
public:
    QObject *create(const QString &key, const QString &) override {
        wchar_t desktop[128]{};
        if (key.compare("WindowChangerPopupCheck", Qt::CaseInsensitive) ||
            !GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()), UOI_NAME, desktop, sizeof desktop, nullptr) ||
            !std::wstring_view(desktop).starts_with(styler::StartupTestDesktopPrefix)) return nullptr;
        const auto path = qEnvironmentVariable("WC_DOCK_CHECK");
        if (path.isEmpty() || !QFileInfo::exists(path + "/profile") ||
            !QFileInfo::exists(path + "/sample/Blank.qmlproject")) return nullptr;
        return new PopupCheck(path + "/layout.log");
    }
};
#include "check.moc"
