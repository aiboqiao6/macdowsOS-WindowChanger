#include "adapter-api.h"
#include "startup-window-role.h"
#include <QGuiApplication>
#include <QAbstractNativeEventFilter>
#include <QMouseEvent>
#include <QKeyEvent>
#include <QAccessible>
#include <QLibrary>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQmlContext>
#include <QQmlProperty>
#include <QDir>
#include <QFileInfo>
#include <QTimer>
#include <memory>
#include <algorithm>
#include <QQuickItem>
#include <QQuickView>
#include <QPointer>
#include <QDebug>

#define CHECK(test)                                                                                                    \
    do {                                                                                                               \
        if (!(test)) {                                                                                                 \
            qCritical() << "failed at" << __LINE__ << #test;                                                           \
            return 1;                                                                                                  \
        }                                                                                                              \
    } while (false)

// Qt 6.4 has clicked() but does not yet expose click() to QML.
static bool Click(QQuickItem *button) {
    if (!button)
        return false;
#if QT_VERSION < QT_VERSION_CHECK(6, 8, 0)
    return QMetaObject::invokeMethod(button, "clicked");
#else
    return QMetaObject::invokeMethod(button, "click");
#endif
}

static bool AccessiblePress(QQuickItem *item) {
    auto *accessible = QAccessible::queryAccessibleInterface(item);
    auto *actions = accessible ? accessible->actionInterface() : nullptr;
    if (!actions || !actions->actionNames().contains(QAccessibleActionInterface::pressAction()))
        return false;
    actions->doAction(QAccessibleActionInterface::pressAction());
    QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
    return true;
}

// Keep Qt's IDs across changes in the accessible tree, never stale pointers.
static QAccessible::Id CacheAction(QQuickItem *button) {
    auto *peer = QAccessible::queryAccessibleInterface(button);
    return peer && peer->actionInterface() ? QAccessible::uniqueId(peer) : 0;
}

static void PressCached(QAccessible::Id id) {
    auto *peer = QAccessible::accessibleInterface(id);
    if (peer && peer->isValid() && peer->actionInterface())
        peer->actionInterface()->doAction(QAccessibleActionInterface::pressAction());
    QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
}

static int CheckExcludedRow(const QString &library, const QString &directory) {
    QWindow owner;
    QQmlEngine engine;
    QQmlComponent component(&engine, QUrl::fromLocalFile(QDir(directory).absoluteFilePath("Fixture.qml")));
    if (component.isError())
        qWarning() << component.errors();
    const bool firstShow = qApp->arguments().contains("--exclusion-first");
    std::unique_ptr<QObject> fixture(
        firstShow ? component.createWithInitialProperties({{QStringLiteral("visible"), false}}) : component.create());
    auto *w = qobject_cast<QQuickWindow *>(fixture.get());
    CHECK(w);
    auto item = [w](const char *id) {
        return qobject_cast<QQuickItem *>(qmlContext(w)->objectForName(QString::fromLatin1(id)));
    };
    auto *group = item("captionButtonRow"), *logo = item("logoButton"), *label = item("titleTextRect");
    auto *editor = item("editor"), *header = item("titleBar");
    CHECK(group && logo && label && editor && header);
    auto settle = [&] {
        for (int pass = 0; pass < 4; ++pass) {
            QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
            group->ensurePolished();
        }
    };
    QLibrary plugin(library);
    auto probe = reinterpret_cast<styler::AdapterProbeV1>(plugin.resolve("MacdowsTitleLayoutProbeV1"));
    auto attach = reinterpret_cast<styler::AdapterAttachV1>(plugin.resolve("MacdowsTitleLayoutAttachV1"));
    CHECK(probe && attach);
    styler::AdapterContextV1 ctx;
    ctx.window = reinterpret_cast<HWND>(w->winId());
    ctx.owner = reinterpret_cast<HWND>(owner.winId());
    ctx.adapterId = 257;
    settle();
    const auto keys = group->childItems();
    CHECK(keys.size() == 6 && group->x() > 0 && logo->x() == 0);
    const bool inputControls = keys[5]->isFocusScope();
    auto sendKey = [&](int key) {
        QKeyEvent down(QEvent::KeyPress, key, Qt::NoModifier);
        QKeyEvent up(QEvent::KeyRelease, key, Qt::NoModifier);
        QCoreApplication::sendEvent(w, &down);
        QCoreApplication::sendEvent(w, &up);
        settle();
        return w->property("calls").toString();
    };
    if (inputControls && !firstShow) {
        keys[5]->forceActiveFocus(Qt::TabFocusReason);
        CHECK(w->activeFocusItem() == keys[5] && sendKey(Qt::Key_Return) == "close,");
        CHECK(w->setProperty("calls", ""));
    }
    // A screen reader may have looked up a button before the first mount.
    QList<QAccessible::Id> cached;
    for (int i = 3; i < 6; ++i) {
        cached.append(CacheAction(keys[i]));
        CHECK(cached.back());
    }
    auto pressCached = [&] {
        for (auto id : cached)
            PressCached(id);
        return w->property("calls").toString();
    };
    CHECK(probe(&ctx) == ERROR_SUCCESS);
    CHECK(attach(&ctx) == ERROR_SUCCESS);
    settle();
    QPointer<QQuickItem> strip = group->childItems().value(0);
    auto valid = [&] {
        if (!strip || strip->objectName() != "macdowsTitleLights" || strip->parentItem() != group || strip->x() != 0 ||
            group->x() != 0 || strip->childItems().size() != 3)
            return false;
        for (int i = 0; i < 3; ++i) {
            if (keys[i]->parentItem() != group || !keys[i]->isEnabled() || keys[i + 3]->isEnabled() ||
                keys[i + 3]->isVisible() || strip->childItems()[i]->width() != 20 ||
                strip->childItems()[i]->x() != 8 + i * 20)
                return false;
        }
        auto rect = [w](const char *key) { return w->property(key).toRectF(); };
        auto scene = [](QQuickItem *item) { return item->mapRectToScene(item->boundingRect()); };
        return rect("captionButtonRect") == scene(group) && rect("captionLogoRect") == scene(logo) &&
               rect("captionRect") == scene(header) && scene(strip).left() == scene(header).left();
    };
    CHECK(valid() && logo->x() == group->width());
    if (firstShow) {
        CHECK(!w->isVisible() && inputControls);
        QEventLoop frame;
        bool ready = false;
        int exposed = 0;
        for (int i = 3; i < 6; ++i) {
            QObject::connect(keys[i], &QQuickItem::visibleChanged, &frame, [&, i] {
                if (keys[i]->isVisible())
                    ++exposed;
            });
            QObject::connect(keys[i], &QQuickItem::enabledChanged, &frame, [&, i] {
                if (keys[i]->isEnabled())
                    ++exposed;
            });
        }
        QObject::connect(
            w, &QQuickWindow::beforeSynchronizing, &frame,
            [&] {
                ready = valid() && strip->isVisible() && strip->isEnabled();
                QMetaObject::invokeMethod(&frame, "quit", Qt::QueuedConnection);
            },
            static_cast<Qt::ConnectionType>(Qt::DirectConnection | Qt::SingleShotConnection));
        QTimer::singleShot(4000, &frame, &QEventLoop::quit);
        w->show();
        frame.exec();
        qInfo() << "Six-button first sync ready" << ready << "original control exposures" << exposed;
        CHECK(ready && !exposed);
        CHECK(SendMessageW(ctx.window, styler::DetachMessage(), reinterpret_cast<WPARAM>(ctx.owner), 0) ==
              styler::Acknowledged);
        settle();
        CHECK(group->childItems() == keys && keys[5]->isVisible() && keys[5]->isEnabled());
        return 0;
    }
    if (qApp->arguments().contains("--exclusion-pointer")) {
        CHECK(inputControls);
        // Deliver through the scene, without invoking button signals. Test
        // points come from the final layout and must pass the host masks.
        auto click = [&](QQuickItem *target, const char *mask, const char *expected) {
            const auto point = target->mapToScene(target->boundingRect().center());
            if (!w->property(mask).toRectF().contains(point) || !w->property("captionRect").toRectF().contains(point))
                return false;
            for (bool down : {true, false}) {
                QMouseEvent event(down ? QEvent::MouseButtonPress : QEvent::MouseButtonRelease, point, point,
                                  w->mapToGlobal(point.toPoint()), Qt::LeftButton, down ? Qt::LeftButton : Qt::NoButton,
                                  Qt::NoModifier);
                QCoreApplication::sendEvent(w, &event);
                settle();
            }
            const auto calls = w->property("calls").toString();
            if (calls != expected)
                qWarning() << "expected" << expected << "got" << calls << point;
            return calls == expected && w->setProperty("calls", "");
        };
        for (bool mirror : {false, true}) {
            CHECK(w->setProperty("mirror", mirror) && w->setProperty("dpi", mirror ? 1.5 : 1.0));
            settle();
            CHECK(valid());
            const auto lamps = strip->childItems();
            CHECK(click(lamps[0], "captionButtonRect", "close,"));
            CHECK(click(lamps[1], "captionButtonRect", "minimize,"));
            CHECK(click(lamps[2], "captionButtonRect", "toggle,"));
            CHECK(click(keys[0], "captionButtonRect", "oemLogoUrl,"));
            CHECK(click(keys[1], "captionButtonRect", "helpUrl,"));
            CHECK(click(keys[2], "captionButtonRect", "feedbackUrl,"));
            CHECK(click(logo, "captionLogoRect", "logoUrl,"));
            const auto middle = header->mapToScene(header->boundingRect().center());
            CHECK(w->property("captionRect").toRectF().contains(middle) &&
                  !w->property("captionButtonRect").toRectF().contains(middle) &&
                  !w->property("captionLogoRect").toRectF().contains(middle));
            qInfo() << "Seven scene clicks and free drag area passed, mirrored" << mirror;
        }
        CHECK(SendMessageW(ctx.window, styler::DetachMessage(), reinterpret_cast<WPARAM>(ctx.owner), 0) ==
              styler::Acknowledged);
        QCoreApplication::processEvents();
        settle();
        CHECK(group->childItems() == keys);
        CHECK(click(keys[5], "captionButtonRect", "close,"));
        return 0;
    }
    if (inputControls) {
        CHECK(w->activeFocusItem() == strip->childItems().front());
        const auto fromReturn = sendKey(Qt::Key_Return);
        qInfo() << "Focused close after transfer, Return" << fromReturn;
        QKeyEvent repeat(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier, QString(), true);
        QCoreApplication::sendEvent(w, &repeat);
        CHECK(fromReturn == "close," && w->property("calls").toString() == fromReturn);
        CHECK(sendKey(Qt::Key_Space) == "close,close,");
        CHECK(QMetaObject::invokeMethod(strip->childItems().front(), "pressed"));
        CHECK(sendKey(Qt::Key_Return) == "close,close,");
        CHECK(QMetaObject::invokeMethod(strip->childItems().front(), "canceled"));
        CHECK(w->setProperty("calls", ""));
        keys[1]->forceActiveFocus(Qt::TabFocusReason);
        CHECK(w->activeFocusItem() == keys[1] && sendKey(Qt::Key_Space) == "helpUrl,");
        keys[2]->forceActiveFocus(Qt::BacktabFocusReason);
        CHECK(w->activeFocusItem() == keys[2] && sendKey(Qt::Key_Return) == "helpUrl,feedbackUrl,");
        CHECK(w->setProperty("calls", ""));
        qInfo() << "Original FocusScope actions kept Space and Return; retired close lost focus";
    }
    if (inputControls) {
        // A launcher can disappear without destroying its QML scene. A
        // cached Press is a new action, with no preceding pointer gesture.
        QList<QAccessible::Id> lampIds;
        for (auto *lamp : strip->childItems()) {
            lampIds.append(CacheAction(lamp));
            CHECK(lampIds.back());
        }
        // An opacity animation can hide the entire row without changing
        // effective visibility, keyboard focus or the native window.
        auto *red = strip->childItems().front();
        for (auto *layer : {group, header, header->parentItem(), header->parentItem()->parentItem()}) {
            CHECK(layer->opacity() == 1 && QMetaObject::invokeMethod(red, "pressed"));
            layer->setOpacity(0);
            CHECK(red->isVisible() && red->isEnabled());
            PressCached(lampIds[1]);
            layer->setOpacity(1);
            CHECK(QMetaObject::invokeMethod(red, "clicked"));
            settle();
            const auto calls = w->property("calls").toString();
            qInfo() << "Invisible or stale actions after title fade" << calls;
            CHECK(calls.isEmpty() && valid() && strip->childItems().front() == red);
            PressCached(lampIds[0]);
            CHECK(w->property("calls").toString() == "close," && w->setProperty("calls", ""));
        }
        w->hide();
        settle();
        CHECK(!IsWindowVisible(ctx.window));
        for (auto id : lampIds)
            PressCached(id);
        qInfo() << "Cached lamp calls while hidden" << w->property("calls").toString();
        CHECK(w->property("calls").toString().isEmpty());
        w->show();
        QCoreApplication::processEvents();
        settle();
        CHECK(valid() && IsWindowVisible(ctx.window));
        for (auto id : lampIds)
            PressCached(id);
        qInfo() << "Same lamp calls after show" << w->property("calls").toString();
        CHECK(w->property("calls").toString() == "close,minimize,toggle,");
        CHECK(w->setProperty("calls", ""));
    }
    const auto suppressed = pressCached();
    qInfo() << "Cached original actions during takeover" << suppressed;
    CHECK(suppressed.isEmpty());
    auto *shell = qmlContext(w)->objectForName(QStringLiteral("shell"));
    CHECK(shell);
    const auto lamps = strip->childItems();
    // These are host configuration bindings. Do not overwrite the buttons'
    // own visible properties to simulate a refresh.
    CHECK(QMetaObject::invokeMethod(lamps.front(), "pressed"));
    CHECK(shell->setProperty("helpUrl", "") && shell->setProperty("oemLogo", "") &&
          shell->setProperty("feedbackUrl", ""));
    settle();
    CHECK(valid() && !keys[0]->isVisible() && !keys[1]->isVisible() && !keys[2]->isVisible() &&
          group->width() == strip->width() && logo->x() == group->width());
    CHECK(QMetaObject::invokeMethod(lamps.front(), "clicked") && pressCached().isEmpty());
    CHECK(shell->setProperty("helpUrl", "test"));
    settle();
    CHECK(valid() && !keys[0]->isVisible() && keys[1]->isVisible() && !keys[2]->isVisible() &&
          group->width() == strip->width() + keys[1]->width() && AccessiblePress(keys[1]));
    CHECK(shell->setProperty("oemLogo", "brand") && shell->setProperty("feedbackUrl", "test"));
    settle();
    CHECK(valid() && keys[0]->isVisible() && keys[2]->isVisible());
    CHECK(AccessiblePress(keys[0]) && AccessiblePress(keys[2]) && AccessiblePress(logo));
    for (auto *lamp : lamps)
        CHECK(AccessiblePress(lamp));
    const auto accepted = w->property("calls").toString();
    qInfo() << "Optional actions after hide and restore, accessible lamps" << accepted;
    CHECK(accepted == "helpUrl,oemLogoUrl,feedbackUrl,logoUrl,close,minimize,toggle,");
    CHECK(w->setProperty("calls", ""));
    auto *dpiRoot = item("dpiRoot");
    auto *panel = item("roundedPanel");
    if (dpiRoot && panel && header->parentItem() != panel) {
        CHECK(header->parentItem()->clip() && header->parentItem()->parentItem() == panel);
        for (auto dpi : {1.25, 1.5, 2.0, 1.0}) {
            CHECK(w->setProperty("dpi", dpi));
            settle();
            CHECK(valid() && dpiRoot->scale() == dpi && logo->x() == group->width());
        }
        auto *visual = header->parentItem();
        auto *mounted = strip.data();
        for (auto opacity : {0.5, 0.0, 0.5, 1.0}) {
            visual->setOpacity(opacity);
            settle();
            CHECK(valid() && strip == mounted && !keys[5]->isEnabled() && !keys[5]->isVisible());
        }
        qInfo() << "Clip fade retained the strip and retired controls";
        settle();
        strip = group->childItems().value(0);
        CHECK(valid());
        dpiRoot->setRotation(5);
        settle();
        CHECK(group->childItems() == keys && keys[5]->isVisible());
        dpiRoot->setRotation(0);
        settle();
        strip = group->childItems().value(0);
        CHECK(valid());
        CHECK(panel->setProperty("shadowMargin", 10));
        settle();
        CHECK(group->childItems() == keys && keys[5]->isVisible());
        CHECK(panel->setProperty("shadowMargin", 0));
        settle();
        strip = group->childItems().value(0);
        CHECK(valid());
        CHECK(w->setProperty("dpi", 1.5));
        settle();
        CHECK(valid());
        w->showMaximized();
        QCoreApplication::processEvents();
        settle();
        qInfo() << "scaled maximized" << w->visibility() << "margin" << dpiRoot->property("windowMargin")
                << "left aligned and native regions current" << valid();
        CHECK(w->visibility() == QWindow::Maximized && dpiRoot->property("windowMargin").toInt() > 0 && valid());
        w->showNormal();
        QCoreApplication::processEvents();
        settle();
        qInfo() << "scaled restored" << w->visibility() << dpiRoot->position() << w->size() << w->contentItem()->width()
                << header->width() << "same lights" << (strip && strip == group->childItems().value(0))
                << "native regions current" << valid() << group->childItems().size() << "layout" << group->position()
                << w->property("captionButtonRect") << group->mapRectToScene(group->boundingRect());
        CHECK(w->visibility() == QWindow::Windowed && dpiRoot->position().isNull() && valid());
        qInfo() << "Scaled alias: 1.25/1.5/2/1, masked visual, rotation, inset, maximize and recovery passed";
    }
    CHECK(editor->setProperty("text", "input preserved"));
    for (auto *lamp : strip->childItems())
        CHECK(Click(lamp));
    for (int i = 0; i < 3; ++i)
        CHECK(QMetaObject::invokeMethod(keys[i], "buttonClicked"));
    CHECK(w->property("calls").toString() == "close,minimize,toggle,oemLogoUrl,helpUrl,feedbackUrl,");
    w->setProperty("feedbackUrl", "");
    w->setProperty("iconCenter", true);
    settle();
    CHECK(valid() && !keys[2]->isVisible() && label->x() >= group->width() && logo->x() > label->x());
    w->setProperty("mirror", true);
    settle();
    CHECK(valid());
    w->setProperty("iconCenter", false);
    w->setProperty("feedbackUrl", "feedback");
    settle();
    CHECK(label->x() >= group->width() && logo->width() == 80);
    CHECK(valid() && keys[2]->isVisible() && logo->x() + logo->width() == header->width());
    w->setProperty("mirror", false);
    settle();
    CHECK(valid() && logo->x() == group->width());
    CHECK(label->x() >= logo->x() + logo->width());
    // A layout change must not let the old strip execute another action.
    group->setProperty("spacing", 3);
    CHECK(Click(strip->childItems().front()));
    CHECK(w->property("calls").toString().endsWith("feedbackUrl,"));
    settle();
    CHECK(group->childItems() == keys && keys[5]->isEnabled());
    group->setProperty("spacing", 0);
    settle();
    strip = group->childItems().value(0);
    CHECK(valid());
    w->setWidth(180);
    QCoreApplication::processEvents();
    settle();
    CHECK(group->childItems() == keys && keys[5]->isVisible() && keys[5]->isEnabled());
    w->setWidth(900);
    QCoreApplication::processEvents();
    settle();
    strip = group->childItems().value(0);
    CHECK(valid() && editor->property("text").toString() == "input preserved");
    if (inputControls)
        strip->childItems()[1]->forceActiveFocus(Qt::TabFocusReason);
    CHECK(SendMessageW(ctx.window, styler::DetachMessage(), reinterpret_cast<WPARAM>(ctx.owner), 0) ==
          styler::Acknowledged);
    settle();
    CHECK(group->childItems() == keys && group->x() + group->width() == header->width() && !logo->x());
    CHECK(w->setProperty("calls", ""));
    const auto restored = pressCached();
    qInfo() << "Cached original actions after detach" << restored;
    CHECK(restored == "minimize,toggle,close,");
    if (inputControls) {
        CHECK(w->activeFocusItem() == keys[3]);
        CHECK(w->activeFocusItem() == keys[3] && sendKey(Qt::Key_Space) == "minimize,toggle,close,minimize,");
        qInfo() << "Original keyboard minimize restored";
    }
    w->setProperty("iconCenter", true);
    settle();
    CHECK(logo->x() * 2 + logo->width() == header->width() && label->x() < logo->x());
    // A fixed copy of a region cannot follow a relocated command Row.
    CHECK(QQmlProperty::write(w, "captionButtonRect", QRectF(1, 1, 30, 20)));
    CHECK(probe(&ctx) != ERROR_SUCCESS && group->childItems() == keys);
    qInfo() << "Qt Quick bound Row, commands, hit bindings, mirror, resize, style and detach passed";
    return 0;
}

// Optional integration test, using unmodified local popup QML staged by
// research/qt-quick-popup/prepare.py. No third-party files are distributed.
static bool checkFace(QQuickItem *key, const QColor &expected, bool popup = false) {
    auto *background = key ? key->property("background").value<QQuickItem *>() : nullptr;
    auto *slot = popup && background ? background->childItems().value(0) : background;
    auto *dot = slot ? slot->childItems().value(0) : nullptr;
    const bool active = key && key->window() && key->window()->isActive();
    const auto tint = active || (key && !key->isEnabled()) ? expected : QColor("#b5b5b5");
    qInfo() << "caption active" << active << "expected" << tint << "actual"
            << (dot ? dot->property("color").value<QColor>() : QColor());
    return dot && slot->x() == (popup ? qBound(0., key->width() - 20., 8.) : 0.) &&
           slot->width() == 20 && dot->width() == 12 && dot->height() == 12 &&
           dot->property("radius").toReal() == 6 && dot->property("color").value<QColor>() == tint;
}

static int CheckPopup(const QString &library, const QString &directory) {
    QQmlEngine engine;
    QDir dir(directory);
    engine.addImportPath(dir.absolutePath());
    QQmlComponent component(&engine, QUrl::fromLocalFile(dir.absoluteFilePath("Fixture.qml")));
    if (component.isError())
        qCritical() << component.errors();
    QWindow owner;
    std::unique_ptr<QObject> root(component.create());
    CHECK(root);
    auto *popup = root->property("window").value<QQuickWindow *>();
    CHECK(popup && popup->type() == Qt::Tool);
    const bool roles = qApp->arguments().contains("--popup-style");
    if (!roles)
        popup->setTransientParent(&owner);
    auto *context = qmlContext(popup);
    CHECK(context);
    auto item = [context](const char *name) { return qobject_cast<QQuickItem *>(context->objectForName(name)); };
    auto *row = item("row");
    auto *header = item("titleBarItem");
    auto *content = item("titleBarContent");
    auto *close = item("closeIndicator");
    auto *editor = root->findChild<QQuickItem *>("titleInput");
    auto *drag = context->objectForName("dragHandler");
    CHECK(row && header && content && close && editor && drag);
    auto settle = [&] {
        QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
        row->ensurePolished();
    };
    settle();
    QLibrary plugin(library);
    auto probe = reinterpret_cast<styler::AdapterProbeV1>(plugin.resolve("MacdowsTitleLayoutProbeV1"));
    auto attach = reinterpret_cast<styler::AdapterAttachV1>(plugin.resolve("MacdowsTitleLayoutAttachV1"));
    CHECK(probe && attach);
    styler::AdapterContextV1 ctx;
    ctx.window = reinterpret_cast<HWND>(popup->winId());
    ctx.owner = reinterpret_cast<HWND>(owner.winId());
    ctx.adapterId = 257;
    settle();
    const auto width = content->width();
    qInfo() << "Native title widths before binding" << row->width() << width << close->width();
    CHECK(probe(&ctx) == ERROR_SUCCESS && attach(&ctx) == ERROR_SUCCESS);
    settle();
    auto *light = row->childItems().front();
    CHECK(light->objectName() == "macdowsTitleLights" && light->width() == close->width() && light->width() > 0);
    CHECK(checkFace(light, QColor("#ff5f57"), true));
    qInfo() << "Bound title widths and original state" << row->width() << content->width() << light->width()
            << close->isVisible() << close->isEnabled();
    CHECK(!close->isEnabled() && !close->isVisible() && content->width() == width && width > 0);
    if (roles) {
        popup->show();
        settle();
        CHECK(popup->isVisible() && IsWindowVisible(ctx.window));
        CHECK(!popup->transientParent() && !GetWindow(ctx.window, GW_OWNER));
        const auto original = GetWindowLongPtrW(ctx.window, GWL_EXSTYLE);
        CHECK(editor->setProperty("text", "during style change"));
        auto mounted = [&]() {
            auto *key = row->childItems().value(0);
            return key && key->objectName() == "macdowsTitleLights" && key->x() == 0 && key->isVisible() &&
                   !close->isEnabled() && !close->isVisible() && content->width() == width;
        };
        auto withdrawn = [&]() {
            return row->childItems() == (QList<QQuickItem *>{content, close}) && close->isEnabled() &&
                   close->isVisible() && content->width() == width;
        };
        for (auto flag : {WS_EX_TRANSPARENT, WS_EX_NOACTIVATE}) {
            QPointer<QQuickItem> prior = row->childItems().front();
            SetWindowLongPtrW(ctx.window, GWL_EXSTYLE, original | flag);
            CHECK(GetWindowLongPtrW(ctx.window, GWL_EXSTYLE) & flag);
            settle();
            qInfo() << "style" << Qt::hex << flag << "original restored" << withdrawn();
            CHECK(withdrawn() && probe(&ctx) == ERROR_NOT_SUPPORTED);
            SetWindowLongPtrW(ctx.window, GWL_EXSTYLE, original);
            settle();
            qInfo() << "interactive again" << mounted() << "same controller"
                    << (GetPropW(ctx.window, styler::OwnerProperty) == ctx.owner);
            // Probe takes an unmodified tree. An active title contains a
            // disabled placeholder known only to its existing binding.
            CHECK(mounted() && GetPropW(ctx.window, styler::OwnerProperty) == ctx.owner);
            if (prior)
                QMetaObject::invokeMethod(prior, "clicked");
            CHECK(!root->property("attempts").toInt());
        }
        auto flags = popup->flags();
        popup->setFlags(flags | Qt::WindowDoesNotAcceptFocus);
        settle();
        CHECK(withdrawn() && probe(&ctx) == ERROR_NOT_SUPPORTED);
        popup->setFlags(flags);
        settle();
        CHECK(mounted() && editor->property("text") == "during style change");
        CHECK(Click(row->childItems().front()) && root->property("attempts").toInt() == 1);
        CHECK(SendMessageW(ctx.window, styler::DetachMessage(), reinterpret_cast<WPARAM>(ctx.owner), 0) ==
              styler::Acknowledged);
        settle();
        CHECK(withdrawn());
        qInfo() << "PASS native and Qt window style changes, input, retired light, original command and release";
        return 0;
    }
    bool first = false;
    QEventLoop frame;
    QObject::connect(
        popup, &QQuickWindow::beforeSynchronizing, &frame,
        [&] {
            first = light->isVisible() && light->x() == 0 && !close->isVisible() && !close->isEnabled();
            QMetaObject::invokeMethod(&frame, "quit", Qt::QueuedConnection);
        },
        static_cast<Qt::ConnectionType>(Qt::DirectConnection | Qt::SingleShotConnection));
    QTimer::singleShot(4000, &frame, &QEventLoop::quit);
    popup->show();
    frame.exec();
    CHECK(first && popup->transientParent() == &owner && drag->parent() == header);
    CHECK(editor->isEnabled() && editor->setProperty("text", "edited"));
    row->setProperty("layoutDirection", Qt::RightToLeft);
    settle();
    CHECK(row->childItems().back() == light && light->x() == 0 && content->width() == width);
    close->setEnabled(false);
    CHECK(Click(light) && root->property("attempts").toInt() == 0);
    close->setEnabled(true);
    CHECK(Click(light) && root->property("attempts").toInt() == 1 && popup->isVisible());
    row->setProperty("spacing", 4);
    settle();
    CHECK(close->parentItem() == row && close->isVisible() && close->isEnabled());
    row->setProperty("spacing", 0);
    settle();
    CHECK(!close->isVisible() && !close->isEnabled() && row->childItems().back()->x() == 0);
    CHECK(SendMessageW(ctx.window, styler::DetachMessage(), reinterpret_cast<WPARAM>(ctx.owner), 0) ==
          styler::Acknowledged);
    settle();
    CHECK(row->childItems() == (QList<QQuickItem *>{content, close}) && close->isEnabled() && close->isVisible());
    CHECK(editor->property("text") == "edited" && drag == context->objectForName("dragHandler"));
    qInfo()
        << "Quick popup passed: first sync, width, RTL, original close and veto, input, drag handler, style, restore";
    return 0;
}

// Rebuild the entire popup column, including the QML context that owns
// the original commands. Only the test reads the resulting visual order.
static int CheckPopupSkin(const QString &library) {
    QLibrary plugin(library);
    auto attach = reinterpret_cast<styler::AdapterAttachV1>(plugin.resolve("MacdowsTitleLayoutAttachV1"));
    CHECK(attach);
    QQmlEngine engine;
    QQmlComponent skin(&engine);
    skin.setData(R"QML(
import QtQuick
Column {
    id: column
    anchors.fill: parent
    property int closes: 0
    property bool mirrored: false
    property int leadingInset: 0
    Item {
        id: titleBarItem
        width: parent.width
        height: 36
        DragHandler { id: dragHandler; target: null }
        Row {
            id: row
            anchors.fill: parent
            anchors.leftMargin: column.leadingInset
            layoutDirection: column.mirrored ? Qt.RightToLeft : Qt.LeftToRight
            Item {
                id: titleBarContent
                width: row.width - closeIndicator.width
                height: row.height
                TextInput { id: editor; text: "new theme" }
            }
            Item {
                id: closeIndicator
                property string toolTip: "Close"
                signal clicked()
                onClicked: ++column.closes
                width: 24
                height: row.height
            }
        }
    }
    Item { objectName: "closeButton"; width: 30; height: 30 }
}
)QML",
                 QUrl());
    if (skin.isError())
        qCritical() << skin.errors();
    CHECK(skin.isReady());
    QWindow owner;
    QQuickWindow popup;
    popup.setFlags(Qt::Tool | Qt::FramelessWindowHint);
    popup.resize(420, 140);
    styler::AdapterContextV1 ctx;
    ctx.window = reinterpret_cast<HWND>(popup.winId());
    ctx.owner = reinterpret_cast<HWND>(owner.winId());
    ctx.adapterId = 257;
    auto make = [&](bool rtl) {
        return std::unique_ptr<QQuickItem>(qobject_cast<QQuickItem *>(skin.createWithInitialProperties(
            {{"parent", QVariant::fromValue(popup.contentItem())}, {"mirrored", rtl}})));
    };
    auto column = make(false);
    CHECK(column && column->parentItem() == popup.contentItem());
    auto named = [&](const char *id) {
        return qobject_cast<QQuickItem *>(qmlContext(column.get())->objectForName(id));
    };
    auto first = [&](bool rtl, bool original = false) {
        auto *row = named("row");
        auto *close = named("closeIndicator");
        auto *body = column->findChild<QQuickItem *>("closeButton");
        if (!row || !close || !body)
            return false;
        QEventLoop loop;
        bool valid = false;
        QObject::connect(
            &popup, &QQuickWindow::beforeSynchronizing, &loop,
            [&] {
                const auto items = row->childItems();
                auto *lamp = items.isEmpty() ? nullptr : (rtl ? items.back() : items.front());
                valid = lamp && lamp->objectName() == "macdowsTitleLights" && lamp->x() == 0 &&
                        lamp->width() == close->width() && checkFace(lamp, QColor("#ff5f57"), true) &&
                        lamp->isVisible() && lamp->isEnabled() && !close->isVisible() && !close->isEnabled() &&
                        body->isVisible() && body->isEnabled();
                if (original)
                    valid = items == QList<QQuickItem *>{named("titleBarContent"), close} && close->isVisible() &&
                            close->isEnabled() && body->isVisible() && body->isEnabled();
                QMetaObject::invokeMethod(&loop, "quit", Qt::QueuedConnection);
            },
            static_cast<Qt::ConnectionType>(Qt::DirectConnection | Qt::SingleShotConnection));
        QTimer::singleShot(3000, &loop, &QEventLoop::quit);
        if (!popup.isVisible())
            popup.show();
        popup.update();
        loop.exec();
        qInfo() << "popup first sync, mirrored=" << rtl << "ready=" << valid;
        return valid;
    };
    CHECK(attach(&ctx) == ERROR_SUCCESS && first(false));
    if (qApp->arguments().contains("--popup-edges")) {
        bool ok = true;
        auto change = [&](QQuickItem *target, const char *name, bool rotate) {
            auto *key = named("row")->childItems().front();
            if (rotate)
                target->setRotation(18);
            else
                target->setScale(.6);
            QMetaObject::invokeMethod(key, "clicked");
            const bool released = first(false, true);
            qInfo() << name << "original first sync=" << released
                    << "unwanted close=" << column->property("closes").toInt();
            if (rotate)
                target->setRotation(0);
            else
                target->setScale(1);
            return first(false) && released && !column->property("closes").toInt();
        };
        named("editor")->setProperty("text", "kept");
        ok &= change(column.get(), "popup column", false);
        ok &= change(named("titleBarItem"), "popup header", true);
        ok &= change(named("row"), "popup row", false);
        column->setProperty("leadingInset", 95);
        CHECK(first(false, true));
        column->setProperty("leadingInset", 0);
        CHECK(first(false));
        CHECK(ok && named("editor")->property("text") == "kept");
        CHECK(Click(named("row")->childItems().front()) && column->property("closes").toInt() == 1);
        CHECK(SendMessageW(ctx.window, styler::DetachMessage(), reinterpret_cast<WPARAM>(ctx.owner), 0) ==
              styler::Acknowledged);
        CHECK(first(false, true));
        qInfo() << "PASS popup transformations, pending clicks, first sync, input and detach";
        return 0;
    }
    QPointer<QQuickItem> retired = named("row")->childItems().front();
    QPointer<QQuickItem> oldClose = named("closeIndicator");
    popup.update(); // Queue the frame before changing the visual tree.
    column.reset();
    CHECK(!oldClose);
    column = make(true);
    CHECK(column && named("editor") && named("editor")->setProperty("text", "edited"));
    if (retired)
        QMetaObject::invokeMethod(retired, "clicked");
    CHECK(first(true) && GetPropW(ctx.window, styler::OwnerProperty) == ctx.owner);
    auto *row = named("row");
    auto *close = named("closeIndicator");
    CHECK(column->property("closes").toInt() == 0 && AccessiblePress(row->childItems().back()));
    CHECK(column->property("closes").toInt() == 1);
    CHECK(SendMessageW(ctx.window, styler::DetachMessage(), reinterpret_cast<WPARAM>(ctx.owner), 0) ==
          styler::Acknowledged);
    CHECK(row->childItems() == (QList<QQuickItem *>{named("titleBarContent"), close}));
    CHECK(close->isVisible() && close->isEnabled() && named("editor")->property("text") == "edited");
    qInfo() << "PASS popup column destruction, mirrored replacement, accessible close once, input and restore";
    return 0;
}

static int VisibleCommands(QQuickItem *lights) {
    int mask = 0;
    for (auto *item : lights->childItems()) {
        if (item->isVisible())
            mask |= 1 << item->property("role").toInt();
        else if (item->isEnabled())
            return -1;
    }
    return mask;
}

// Change the original title between released() and clicked(). The press
// stays with the same accessible control throughout the event.
static bool AnchorRelease(QQuickView &view, QQuickItem *root, QQuickItem *strip, QQuickItem *drag, QQuickItem *actions,
                          QQuickItem *close, QQuickItem *help, bool direct) {
    QQmlComponent component(view.engine());
    component.setData(R"QML(
import QtQuick
Connections {
    required property Item lamp
    property Item part
    property string flag
    property int events: 0
    target: lamp
    function onReleased() {
        const current = part[flag]
        part[flag] = flag === "rectId" ? current + 1 : !current
        part[flag] = current
        ++events
    }
}
)QML",
                      QUrl());
    auto *red = strip->childItems().value(0);
    auto *minimize = strip->property("minimizeButton").value<QQuickItem *>();
    if (!red || !close || !drag || !actions || !help || !minimize)
        return false;
    bool exposed = false;
    QObject observer;
    auto check = [&] { exposed |= close->isVisible() || close->isEnabled(); };
    QObject::connect(close, &QQuickItem::visibleChanged, &observer, check);
    QObject::connect(close, &QQuickItem::enabledChanged, &observer, check);
    std::unique_ptr<QObject> hook(component.createWithInitialProperties({{"lamp", QVariant::fromValue(red)}}));
    if (!hook) {
        qWarning() << component.errors();
        return false;
    }
    bool valid = true;
    int events = 0;
    auto run = [&](QQuickItem *item, const char *flag, bool independent = false) {
        hook->setProperty("part", QVariant::fromValue(item));
        hook->setProperty("flag", QString::fromLatin1(flag));
        const auto before = root->property("calls");
        QKeyEvent down(QEvent::KeyPress, Qt::Key_Space, Qt::NoModifier);
        QKeyEvent up(QEvent::KeyRelease, Qt::Key_Space, Qt::NoModifier);
        QCoreApplication::sendEvent(red, &down);
        const bool pressed = red->property("pressed").toBool();
        QCoreApplication::sendEvent(red, &up);
        const auto after = root->property("calls");
        const bool routed = direct ? after.toString() == before.toString() + "MC" : after.toInt() == before.toInt() + 1;
        qInfo() << "released" << ++events << flag << "independent" << independent << "calls" << before << after;
        valid &= pressed && !red->property("pressed").toBool() && hook->property("events").toInt() == events &&
                 (independent ? routed : before == after) && !close->isEnabled() && !close->isVisible();
    };
    run(drag, "enabled");
    run(drag, "visible");
    run(actions, "enabled");
    run(actions, "visible");
    run(close, "checkable");
    run(drag, "rectId");
    run(help, "enabled", true);
    run(minimize, "checkable", true);
    qInfo() << "original exposed during callbacks" << exposed;
    return valid && !exposed;
}

// A Loader can unload its title between frames. Keep unrelated commands in the
// existing Row and use an ordinary Item to model the host drag surface.
static int CheckAnchored(const QString &library) {
    const bool initial = qApp->arguments().contains("--first-loader");
    const bool startup = qApp->arguments().contains("--startup");
    QWindow owner;
    QQuickView view;
    view.setFlags(Qt::Window | Qt::FramelessWindowHint | Qt::WindowMinMaxButtonsHint | Qt::WindowCloseButtonHint);
    view.setTitle("Qt Quick asynchronous title");
    if (!startup)
        view.setTransientParent(&owner);
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    QQmlComponent component(view.engine());
    component.setData(R"QML(
import QtQuick
import QtQuick.Controls.Basic
Item {
    id: root
    anchors.fill: parent
    property bool mirror: false
    property bool active: true
    property bool asyncLoad: false
    property bool available: true
    property bool offered: true
    property bool partial: false
    property int calls: 0
    LayoutMirroring.enabled: mirror
    LayoutMirroring.childrenInherit: true
    Item {
        anchors.fill: parent
        Loader {
            id: topBar
            objectName: "loader"
            width: root.partial ? parent.width / 2 : parent.width
            active: root.active
            asynchronous: root.asyncLoad
            sourceComponent: Column {
                width: parent.width
                Item {
                    objectName: "header"
                    width: parent.width
                    height: 42
                    Rectangle { anchors.fill: parent }
                    Item {
                        objectName: "drag"
                        property int rectId: 1
                        height: parent.height
                        anchors.left: parent.left
                        anchors.right: windowButtons.left
                    }
                    Row {
                        id: windowButtons
                        objectName: "actions"
                        height: parent.height
                        anchors.right: parent.right
                        Button { objectName: "help"; height: parent.height; text: "Help"; onClicked: root.calls += 1000 }
                        Button { id: minButton; objectName: "min"; height: parent.height; text: "Min"; onClicked: root.calls += 10 }
                        Button { id: maxButton; objectName: "max"; height: parent.height; text: "Max"; visible: root.offered; onClicked: root.calls += 100 }
                        Button { id: closeButton; objectName: "close"; height: parent.height; text: "Close"; enabled: root.available; onClicked: root.calls++ }
                    }
                }
                Item { width: parent.width; height: 36 }
            }
        }
        TextInput { objectName: "editor"; text: "Keep"; anchors.bottom: parent.bottom }
    }
}
)QML",
                      QUrl());
    if (component.isError())
        qCritical() << component.errors();
    auto *root = qobject_cast<QQuickItem *>(
        component.createWithInitialProperties({{"active", !initial}, {"asyncLoad", initial}}));
    CHECK(root);
    view.setContent(QUrl(), &component, root);
    view.resize(800, 480);
    auto find = [&](const QString &name) {
        auto tree = [&](auto &self, QQuickItem *parent) -> QQuickItem * {
            if (parent->objectName() == name)
                return parent;
            for (auto *child : parent->childItems())
                if (auto *result = self(self, child))
                    return result;
            return nullptr;
        };
        return tree(tree, root);
    };
    auto settle = [&] {
        QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
        for (auto name : {"macdowsTitleLights", "actions"})
            if (auto *item = find(name))
                item->ensurePolished();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
    };
    settle();
    auto *loader = find("loader");
    auto *editor = find("editor");
    CHECK(loader && editor);
    if (initial && startup)
        root->setProperty("active", true);
    styler::AdapterContextV1 ctx;
    ctx.window = reinterpret_cast<HWND>(view.winId());
    ctx.adapterId = 257;
    QLibrary plugin(library);
    if (!startup) {
        ctx.owner = reinterpret_cast<HWND>(owner.winId());
        auto probe = reinterpret_cast<styler::AdapterProbeV1>(plugin.resolve("MacdowsTitleLayoutProbeV1"));
        auto attach = reinterpret_cast<styler::AdapterAttachV1>(plugin.resolve("MacdowsTitleLayoutAttachV1"));
        CHECK(probe && attach);
        if (initial) {
            CHECK(!find("header") && probe(&ctx) == ERROR_NOT_SUPPORTED);
            root->setProperty("partial", true);
            root->setProperty("active", true);
            CHECK(!find("header") && probe(&ctx) == ERROR_NOT_SUPPORTED);
            root->setProperty("partial", false);
            CHECK(probe(&ctx) == ERROR_SUCCESS && !GetPropW(ctx.window, styler::OwnerProperty));
            CHECK(attach(&ctx) == ERROR_SUCCESS && styler::IsOriginalTitlePending(ctx.window));
            CHECK(!GetPropW(ctx.window, styler::InlineProperty) && !find("macdowsTitleLights"));
            CHECK(SendMessageW(ctx.window, styler::DetachMessage(), reinterpret_cast<WPARAM>(ctx.owner), 0) ==
                  styler::Acknowledged);
            CHECK(!styler::IsOriginalTitlePending(ctx.window) && !GetPropW(ctx.window, styler::OwnerProperty));
            CHECK(attach(&ctx) == ERROR_SUCCESS);
            root->setProperty("active", false);
            settle();
            CHECK(!styler::IsOriginalTitlePending(ctx.window) && !GetPropW(ctx.window, styler::OwnerProperty));
            root->setProperty("active", true);
            CHECK(attach(&ctx) == ERROR_SUCCESS);
            root->setProperty("partial", true);
            loader->setProperty("asynchronous", false);
            settle();
            CHECK(find("close") && find("close")->isVisible() && find("close")->isEnabled() &&
                  !find("macdowsTitleLights") && !GetPropW(ctx.window, styler::OwnerProperty));
            root->setProperty("active", false);
            root->setProperty("partial", false);
            loader->setProperty("asynchronous", true);
            root->setProperty("active", true);
            CHECK(!find("header"));
        } else {
            CHECK(find("close") && find("header"));
            root->setProperty("partial", true);
            settle();
            CHECK(probe(&ctx) == ERROR_NOT_SUPPORTED && find("close")->isVisible());
            root->setProperty("partial", false);
            settle();
        }
        CHECK(probe(&ctx) == ERROR_SUCCESS);
        CHECK(attach(&ctx) == ERROR_SUCCESS);
    }
    auto valid = [&] {
        auto *lights = find("macdowsTitleLights"), *drag = find("drag"), *actions = find("actions");
        if (!lights || !drag || !actions || !find("help") || !find("close"))
            return false;
        if (lights->mapToScene({0, 0}).x() != 0 || lights->width() <= 0 || lights->childItems().isEmpty() ||
            lights->childItems().front()->mapToScene({10, 0}).x() != 18 || !find("help")->isEnabled() ||
            find("help")->parentItem() != actions || drag->width() <= 0)
            return false;
        for (auto name : {"min", "max", "close"})
            if (!find(name) || find(name)->isVisible() || find(name)->isEnabled())
                return false;
        if (root->property("mirror").toBool())
            return actions->x() == lights->width() && drag->x() == actions->x() + actions->width() &&
                   drag->x() + drag->width() == root->width();
        return drag->x() == lights->width() && drag->x() + drag->width() == actions->x() &&
               actions->x() + actions->width() == root->width();
    };
    auto frame = [&](auto change, bool loading = false, bool original = false) {
        QEventLoop loop;
        bool pass = false, seen = false;
        auto connection = QObject::connect(
            &view, &QQuickWindow::beforeSynchronizing, &loop,
            [&] {
                if (seen || (loading && !find("header")))
                    return;
                seen = true;
                pass = valid();
                if (original)
                    pass = !find("macdowsTitleLights") && find("close") && find("close")->isEnabled() &&
                           find("close")->isVisible() && find("help") && find("help")->isEnabled();
                if (!pass && !original) {
                    for (auto name : {"header", "drag", "actions", "macdowsTitleLights", "close", "help"}) {
                        auto *item = find(name);
                        qWarning() << name << item << (item && item->isVisible()) << (item && item->isEnabled());
                    }
                    qWarning() << root << view.contentItem();
                }
                QMetaObject::invokeMethod(&loop, "quit", Qt::QueuedConnection);
            },
            Qt::DirectConnection);
        QTimer::singleShot(4000, &loop, &QEventLoop::quit);
        change();
        view.update();
        loop.exec();
        QObject::disconnect(connection);
        return pass;
    };
    if (startup) {
        bool seen = false;
        const bool waiting = !find("header");
        auto firstSync = QObject::connect(
            &view, &QQuickWindow::beforeSynchronizing, &view,
            [&] {
                if (seen || !find("header"))
                    return;
                seen = true;
                const bool ready = waiting && valid() && !styler::IsOriginalTitlePending(ctx.window) &&
                                   GetPropW(ctx.window, styler::InlineProperty) == reinterpret_cast<HANDLE>(2);
                SetPropW(ctx.window, styler::SamplePaintStateProperty,
                         reinterpret_cast<HANDLE>(UINT_PTR(ready ? 2 : 3)));
            },
            Qt::DirectConnection);
        view.show();
        const int result = qApp->exec();
        QObject::disconnect(firstSync);
        return result;
    }
    CHECK(frame([&] { view.show(); }, initial));
    if (qApp->arguments().contains("--loader-input")) {
        auto *strip = find("macdowsTitleLights");
        auto *drag = find("drag");
        auto *actions = find("actions");
        auto *close = find("close");
        auto *help = find("help");
        CHECK(AnchorRelease(view, root, strip, drag, actions, close, help, false));
        CHECK(frame([] {}) && find("macdowsTitleLights") == strip);
        CHECK(frame([&] { drag->setEnabled(false); }, false, true));
        CHECK(frame([&] { drag->setEnabled(true); }));
        CHECK(Click(find("macdowsTitleLights")->childItems().front()) && root->property("calls").toInt() == 3);
        CHECK(Click(help) && root->property("calls").toInt() == 1003 && editor->property("text") == "Keep");
        CHECK(SendMessageW(ctx.window, styler::DetachMessage(), reinterpret_cast<WPARAM>(ctx.owner), 0) ==
              styler::Acknowledged);
        CHECK(close->parentItem() == actions && close->isVisible() && close->isEnabled() &&
              !find("macdowsTitleLights"));
        qInfo() << "PASS loader interruptions, first sync when drag disabled and restored, help, editor and detach";
        return 0;
    }
    if (qApp->arguments().contains("--loader-edges")) {
        editor->setProperty("text", "kept");
        bool ok = true;
        for (auto *item : {root, loader->parentItem(), loader, find("header")->parentItem(), find("header")}) {
            const auto prior = root->property("calls").toInt();
            const bool released = frame(
                [&] {
                    auto *old = find("macdowsTitleLights");
                    item->setScale(.55);
                    if (old)
                        QMetaObject::invokeMethod(old->childItems().front(), "clicked");
                },
                false, true);
            const bool returned = frame([&] { item->setScale(1); });
            qInfo() << item->metaObject()->className() << item->objectName() << "original first sync=" << released
                    << "recovered=" << returned << "unwanted calls=" << root->property("calls").toInt() - prior;
            ok &= released && returned && root->property("calls").toInt() == prior;
        }
        CHECK(ok && editor->property("text") == "kept" && Click(find("help")) && root->property("calls") == 1000);
        CHECK(Click(find("macdowsTitleLights")->childItems().front()) && root->property("calls") == 1001);
        CHECK(SendMessageW(ctx.window, styler::DetachMessage(), reinterpret_cast<WPARAM>(ctx.owner), 0) ==
              styler::Acknowledged);
        CHECK(!find("macdowsTitleLights") && find("close")->isVisible() && find("close")->isEnabled());
        qInfo() << "PASS loader transformations, pending clicks, first sync, help, editor and detach";
        return 0;
    }
    if (initial) {
        CHECK(!styler::IsOriginalTitlePending(ctx.window) && GetPropW(ctx.window, styler::InlineProperty) &&
              GetPropW(ctx.window, styler::OwnerProperty) == ctx.owner);
        CHECK(Click(find("help")) && Click(find("macdowsTitleLights")->childItems().front()));
        CHECK(root->property("calls") == 1001);
        CHECK(SendMessageW(ctx.window, styler::DetachMessage(), reinterpret_cast<WPARAM>(ctx.owner), 0) ==
              styler::Acknowledged);
        CHECK(!find("macdowsTitleLights") && find("close")->isVisible() && find("close")->isEnabled());
        qInfo() << "Initial Loader passed: idle and partial rejected, no premature inline, cancel, invalid completion, "
                   "first title sync, help, close, detach";
        return 0;
    }
    auto *lights = find("macdowsTitleLights");
    CHECK(VisibleCommands(lights) == 7 && editor->setProperty("text", "edited"));
    CHECK(Click(find("help")));
    for (auto *key : lights->childItems())
        CHECK(Click(key));
    CHECK(root->property("calls") == 1111);
    root->setProperty("available", false);
    root->setProperty("offered", false);
    settle();
    CHECK(!lights->childItems().front()->isEnabled() && VisibleCommands(lights) == 3);
    CHECK(Click(lights->childItems().front()) && root->property("calls") == 1111);
    root->setProperty("available", true);
    root->setProperty("offered", true);
    CHECK(frame([&] { root->setProperty("mirror", true); }));
    CHECK(frame([&] { view.resize(640, 420); }));
    CHECK(frame([&] { root->setProperty("mirror", false); }));
    root->setProperty("partial", true);
    settle();
    CHECK(!find("macdowsTitleLights") && find("close")->isEnabled() && find("close")->isVisible());
    root->setProperty("partial", false);
    settle();
    CHECK(valid());
    find("actions")->setProperty("spacing", 5);
    settle();
    CHECK(!find("macdowsTitleLights") && find("close")->isVisible());
    find("actions")->setProperty("spacing", 0);
    settle();
    CHECK(valid());
    root->setProperty("active", false);
    settle();
    CHECK(!find("header") && !find("macdowsTitleLights"));
    root->setProperty("asyncLoad", true);
    CHECK(frame([&] { root->setProperty("active", true); }, true));
    CHECK(find("editor") == editor && editor->property("text") == "edited");
    CHECK(SendMessageW(ctx.window, styler::DetachMessage(), reinterpret_cast<WPARAM>(ctx.owner), 0) ==
          styler::Acknowledged);
    settle();
    CHECK(!find("macdowsTitleLights") && find("drag")->x() == 0 && find("drag")->width() == find("actions")->x());
    CHECK(find("actions")->childItems() ==
          (QList<QQuickItem *>{find("help"), find("min"), find("max"), find("close")}));
    CHECK(find("close")->isVisible() && find("close")->isEnabled() && Click(find("close")) &&
          root->property("calls") == 1112);
    qInfo() << "Anchored title passed: first sync, drag, help, commands, bindings, mirror, resize, partial, async "
               "reload first sync, input, restore";
    return 0;
}

// Optional local resource check. prepare-loaded.py keeps the reviewed Item
// and substitutes inert host services, including the native drag provider.
static int CheckLoadedFile(const QString &library, const QString &file) {
    QWindow owner;
    QQuickView view;
    view.setFlags(Qt::Window | Qt::FramelessWindowHint | Qt::WindowMinMaxButtonsHint | Qt::WindowCloseButtonHint);
    const bool startup = qApp->arguments().contains("--loaded-startup");
    if (!startup)
        view.setTransientParent(&owner);
    view.setTitle("Qt Quick external title");
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.setSource(QUrl::fromLocalFile(file));
    view.resize(840, 440);
    CHECK(view.status() == QQuickView::Ready);
    auto *loader = view.rootObject()->findChild<QQuickItem *>("loader");
    CHECK(loader);
    if (startup) {
        const auto hwnd = reinterpret_cast<HWND>(view.winId());
        CHECK(!loader->property("item").value<QObject *>());
        bool seen = false;
        auto sync = QObject::connect(
            &view, &QQuickWindow::beforeSynchronizing, &view,
            [&] {
                if (seen)
                    return;
                auto *column = qobject_cast<QQuickItem *>(loader->property("item").value<QObject *>());
                if (!column)
                    return;
                seen = true;
                auto *header = column->childItems().value(0);
                const auto children = header ? header->childItems() : QList<QQuickItem *>{};
                auto *strip = children.value(3);
                auto *row = children.value(2);
                auto *drag = children.value(1);
                bool ok = strip && strip->objectName() == "macdowsTitleLights" && strip->mapToScene({0, 0}).x() == 0 &&
                          strip->width() > 0 && VisibleCommands(strip) == 7 && drag->x() == strip->width() &&
                          drag->width() > 0 && drag->x() + drag->width() == row->x() && row->childItems().size() == 3 &&
                          !styler::IsOriginalTitlePending(hwnd) &&
                          GetPropW(hwnd, styler::InlineProperty) == reinterpret_cast<HANDLE>(2);
                if (ok) {
                    auto items = row->childItems();
                    auto commands = items.back()->childItems();
                    ok = items[0]->isVisible() && items[0]->isEnabled() && items[1]->isVisible() &&
                         items[1]->isEnabled() && commands.size() == 3;
                    for (auto *command : commands)
                        ok &= !command->isVisible() && !command->isEnabled();
                }
                SetPropW(hwnd, styler::SamplePaintStateProperty, reinterpret_cast<HANDLE>(UINT_PTR(ok ? 2 : 3)));
            },
            Qt::DirectConnection);
        view.show();
        const int result = qApp->exec();
        QObject::disconnect(sync);
        return result;
    }
    auto *column = qobject_cast<QQuickItem *>(loader->property("item").value<QObject *>());
    CHECK(column && !column->childItems().isEmpty());
    auto *header = column->childItems().front();
    auto byId = [&](const char *id) { return qobject_cast<QQuickItem *>(qmlContext(header)->objectForName(id)); };
    auto *actions = byId("windowButtons");
    auto *help = byId("helpButton");
    auto *tool = byId("bugButton");
    CHECK(actions && help && tool && actions->childItems().size() == 5);
    auto before = actions->childItems();
    auto *drag = header->childItems().at(1);
    QLibrary plugin(library);
    auto attach = reinterpret_cast<styler::AdapterAttachV1>(plugin.resolve("MacdowsTitleLayoutAttachV1"));
    styler::AdapterContextV1 ctx;
    ctx.window = reinterpret_cast<HWND>(view.winId());
    ctx.owner = reinterpret_cast<HWND>(owner.winId());
    ctx.adapterId = 257;
    if (qApp->arguments().contains("--loaded-switch")) {
        CHECK(attach && attach(&ctx) == ERROR_SUCCESS);
        auto current = [&] { return qobject_cast<QQuickItem *>(loader->property("item").value<QObject *>()); };
        // Inspect the very first scene sync containing the replacement title.
        auto frame = [&](bool mounted, QString source = {}) {
            bool passed = false, seen = false;
            QEventLoop wait;
            auto sync = QObject::connect(
                &view, &QQuickWindow::beforeSynchronizing, &wait,
                [&] {
                    auto *next = current();
                    if (!next || seen)
                        return;
                    seen = true;
                    auto *title = next->childItems().value(0);
                    const auto parts = title ? title->childItems() : QList<QQuickItem *>{};
                    auto *dragArea = parts.value(1);
                    auto *row = parts.value(2);
                    auto *strip = parts.value(3);
                    passed = row && dragArea && dragArea->width() > 0 && dragArea->x() + dragArea->width() == row->x();
                    if (passed && mounted) {
                        auto *holder = row->childItems().value(2);
                        passed = strip && strip->objectName() == "macdowsTitleLights" && VisibleCommands(strip) == 7 &&
                                 strip->mapToScene({0, 0}).x() == 0 && strip->width() > 0 &&
                                 dragArea->x() == strip->width() && holder && holder->childItems().size() == 3;
                        if (passed)
                            for (auto *button : holder->childItems())
                                passed &= !button->isEnabled() && !button->isVisible();
                    } else if (passed) {
                        passed = !strip && !dragArea->x() && row->childItems().size() == 5;
                        for (auto *button : row->childItems())
                            passed &= button->isEnabled() && button->isVisible();
                    }
                    QMetaObject::invokeMethod(&wait, "quit", Qt::QueuedConnection);
                },
                Qt::DirectConnection);
            if (!source.isEmpty()) {
                loader->setProperty("asynchronous", true);
                loader->setProperty("source", QUrl::fromLocalFile(QFileInfo(file).dir().absoluteFilePath(source)));
            }
            QTimer::singleShot(4000, &wait, &QEventLoop::quit);
            if (!view.isVisible())
                view.show();
            view.update();
            wait.exec();
            QObject::disconnect(sync);
            return passed;
        };
        CHECK(frame(true));
        CHECK(Click(header->childItems().back()->childItems().front()) && column->property("calls") == 1);
        CHECK(frame(true, "Simple.qml"));
        auto *simple = current();
        auto *top = simple->childItems().front();
        auto *row = top->childItems().at(2);
        auto *strip = top->childItems().back();
        CHECK(Click(row->childItems()[0]) && Click(row->childItems()[1]));
        for (auto *key : strip->childItems())
            CHECK(Click(key));
        CHECK(Click(strip->childItems().back()) && simple->property("calls") == 11312);
        qInfo() << "PASS normal to simple first sync, original close routes, help, report, minimize, zoom and restore";
        const auto style = GetWindowLongPtrW(ctx.window, GWL_STYLE);
        auto systemFrame = [&](bool on) {
            SetWindowLongPtrW(ctx.window, GWL_STYLE, on ? style | WS_CAPTION | WS_THICKFRAME : style);
            if (!SetWindowPos(ctx.window, nullptr, 0, 0, 0, 0,
                              SWP_FRAMECHANGED | SWP_NOSIZE | SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE |
                                  SWP_NOOWNERZORDER))
                return false;
            WINDOWINFO info{sizeof(info)};
            return GetWindowInfo(ctx.window, &info) && bool(EqualRect(&info.rcClient, &info.rcWindow)) != on;
        };
        QPointer<QQuickItem> oldRed = strip->childItems().front();
        if (!systemFrame(true)) {
            // Some Qt builds keep handling WM_NCCALCSIZE while frameless.
            // Remove that hint too, and still require a real non-client area.
            view.setFlag(Qt::FramelessWindowHint, false);
            CHECK(reinterpret_cast<HWND>(view.winId()) == ctx.window && systemFrame(true));
        }
        CHECK(oldRed && QMetaObject::invokeMethod(oldRed, "clicked"));
        const bool rejected = simple->property("calls") == 11312;
        const bool released = frame(false);
        qInfo() << "System caption: stale close rejected" << rejected << "original controls restored" << released;
        CHECK(rejected && released);
        // Recreating a client-owned frame need not restore the Qt hint.
        view.setFlag(Qt::FramelessWindowHint, false);
        CHECK(!view.flags().testFlag(Qt::FramelessWindowHint) && reinterpret_cast<HWND>(view.winId()) == ctx.window);
        CHECK(systemFrame(false) && frame(true));
        CHECK(frame(true, "Title.qml"));
        auto *regular = current();
        auto *last = regular->childItems().front();
        CHECK(Click(last->childItems().back()->childItems().front()) && regular->property("calls") == 1);
        CHECK(SendMessageW(ctx.window, styler::DetachMessage(), reinterpret_cast<WPARAM>(ctx.owner), 0) ==
              styler::Acknowledged);
        CHECK(frame(false));
        qInfo() << "PASS client frame return, asynchronous normal title, close and detach";
        return 0;
    }
    if (qApp->arguments().contains("--loaded-focus")) {
        view.show();
        view.requestActivate();
        QCoreApplication::processEvents();
        auto *close = byId("closeButton");
        auto *zoom = byId("maxButton");
        CHECK(close && zoom && attach);
        close->forceActiveFocus();
        qInfo() << "Original close focus" << close->hasFocus() << close->hasActiveFocus();
        CHECK(close->hasFocus());
        CHECK(attach(&ctx) == ERROR_SUCCESS);
        auto *strip = header->childItems().back();
        CHECK(strip->objectName() == "macdowsTitleLights" && strip->childItems().size() == 3);
        auto *red = strip->childItems().first();
        auto *green = strip->childItems().last();
        const bool transferred = red->hasFocus() && !close->hasFocus();
        green->forceActiveFocus();
        CHECK(green->hasFocus());
        CHECK(SendMessageW(ctx.window, styler::DetachMessage(), reinterpret_cast<WPARAM>(ctx.owner), 0) ==
              styler::Acknowledged);
        const bool handedBack = zoom->hasFocus() && zoom->isEnabled() && zoom->isVisible();
        qInfo() << "Loader focus close to red, green to original maximize:" << transferred << handedBack;
        CHECK(transferred && handedBack);
        help->forceActiveFocus();
        CHECK(attach(&ctx) == ERROR_SUCCESS && help->hasFocus());
        CHECK(SendMessageW(ctx.window, styler::DetachMessage(), reinterpret_cast<WPARAM>(ctx.owner), 0) ==
              styler::Acknowledged);
        CHECK(help->hasFocus() && !column->property("calls").toInt());
        qInfo() << "PASS Loader help keeps keyboard focus and no command fired";
        return 0;
    }
    ctx.adapterId = 257;
    const auto cachedClose = CacheAction(before.back());
    CHECK(cachedClose && attach && attach(&ctx) == ERROR_SUCCESS);
    auto *lights = header->childItems().back();
    CHECK(lights->objectName() == "macdowsTitleLights" && lights->childItems().size() == 3);
    bool first = false;
    QEventLoop loop;
    QObject::connect(
        &view, &QQuickWindow::beforeSynchronizing, &loop,
        [&] {
            first = lights->mapToScene({0, 0}).x() == 0 && lights->width() > 0 && drag->x() == lights->width() &&
                    drag->width() > 0 && drag->x() + drag->width() == actions->x() && help->isVisible() &&
                    tool->isVisible() && help->isEnabled() && tool->isEnabled();
            for (auto *button : before.mid(2))
                first &= !button->isEnabled() && !button->isVisible();
            QMetaObject::invokeMethod(&loop, "quit", Qt::QueuedConnection);
        },
        static_cast<Qt::ConnectionType>(Qt::DirectConnection | Qt::SingleShotConnection));
    QTimer::singleShot(4000, &loop, &QEventLoop::quit);
    view.show();
    loop.exec();
    CHECK(first);
    PressCached(cachedClose);
    qInfo() << "Loader cached close during takeover" << column->property("calls");
    CHECK(column->property("calls") == 0 && AccessiblePress(help) && Click(tool));
    for (auto *button : lights->childItems())
        CHECK(Click(button));
    CHECK(column->property("calls") == 11111);
    auto *zoom = QAccessible::queryAccessibleInterface(lights->childItems().back());
    CHECK(zoom && zoom->text(QAccessible::Name) == before[3]->property("tooltip").toString());
    CHECK(Click(lights->childItems().back()) && column->property("calls") == 11311);
    column->setProperty("wizard", true);
    actions->ensurePolished();
    CHECK(!help->isVisible() && !tool->isVisible() && actions->width() == 0 &&
          drag->x() + drag->width() == header->width() && VisibleCommands(lights) == 7);
    column->setProperty("wizard", false);
    actions->ensurePolished();
    CHECK(help->isVisible() && tool->isVisible() && drag->x() + drag->width() == actions->x());
    auto *mode = column->property("shellx").value<QObject *>();
    CHECK(mode && mode->setProperty("isSidebar", true));
    QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
    CHECK(!header->isVisible() && !before.back()->isVisible());
    bool resumed = false;
    QEventLoop restore;
    QObject::connect(
        &view, &QQuickWindow::beforeSynchronizing, &restore,
        [&] {
            auto *strip = header->childItems().back();
            resumed = header->isVisible() && strip->objectName() == "macdowsTitleLights" && strip->isVisible() &&
                      strip->width() > 0 && strip->mapToScene({0, 0}).x() == 0 && !before.back()->isEnabled() &&
                      !before.back()->isVisible() && help->isEnabled();
            QMetaObject::invokeMethod(&restore, "quit", Qt::QueuedConnection);
        },
        static_cast<Qt::ConnectionType>(Qt::DirectConnection | Qt::SingleShotConnection));
    QTimer::singleShot(4000, &restore, &QEventLoop::quit);
    mode->setProperty("isSidebar", false);
    view.update();
    restore.exec();
    CHECK(resumed);
    CHECK(SendMessageW(ctx.window, styler::DetachMessage(), reinterpret_cast<WPARAM>(ctx.owner), 0) ==
          styler::Acknowledged);
    actions->ensurePolished();
    CHECK(actions->childItems() == before && drag->x() == 0 && drag->width() == actions->x());
    for (auto *button : before)
        CHECK(button->isVisible() && button->isEnabled());
    PressCached(cachedClose);
    CHECK(column->property("calls") == 11312);
    qInfo() << "Local Item passed: first sync, help and tool, minimize, maximize/restore, accessible name, close "
               "signal, wizard, sidebar return first sync, original order and cached close restored";
    return 0;
}

// Original direct Column staged from the local resource by prepare-direct.py.
// All window commands and the external help action go to local counters.
static int CheckDirectFile(const QString &library, const QString &file) {
    const bool nativeFrame = qApp->arguments().contains("--direct-frame");
    QWindow owner;
    QQuickView view;
    view.setFlags(Qt::Window | (nativeFrame ? Qt::WindowTitleHint : Qt::FramelessWindowHint) |
                  Qt::WindowMinMaxButtonsHint | Qt::WindowCloseButtonHint);
    view.setTransientParent(&owner);
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.setSource(QUrl::fromLocalFile(file));
    view.resize(840, 440);
    CHECK(view.status() == QQuickView::Ready);
    auto *root = view.rootObject();
    auto *column = root->findChild<QQuickItem *>("directColumn");
    CHECK(column && column->childItems().size() == 1);
    auto *header = column->childItems().front();
    CHECK(header->childItems().size() == 3);
    auto *drag = header->childItems().at(1);
    const bool hasCache = drag->metaObject()->indexOfProperty("published") >= 0;
    const auto currentCaption = [drag] {
        return drag->property("publications").toInt() > 0 &&
               drag->property("published").toRectF() == QRectF(drag->position(), drag->size());
    };
    auto *row = header->childItems().at(2);
    const auto original = row->childItems();
    CHECK(original.size() == 5);
    auto *help = original.at(0);
    auto *full = original.at(2);
    auto calls = [&] { return root->property("calls").toString(); };
    auto key = [](QQuickItem *item, int code) {
        QKeyEvent press(QEvent::KeyPress, code, Qt::NoModifier);
        QKeyEvent release(QEvent::KeyRelease, code, Qt::NoModifier);
        QCoreApplication::sendEvent(item, &press);
        QCoreApplication::sendEvent(item, &release);
    };
    QLibrary plugin(library);
    auto attach = reinterpret_cast<styler::AdapterAttachV1>(plugin.resolve("MacdowsTitleLayoutAttachV1"));
    styler::AdapterContextV1 ctx;
    ctx.window = reinterpret_cast<HWND>(view.winId());
    ctx.owner = reinterpret_cast<HWND>(owner.winId());
    ctx.adapterId = 257;
    const auto cachedClose = CacheAction(original[4]);
    CHECK(cachedClose);
    const auto style = GetWindowLongPtrW(ctx.window, GWL_STYLE);
    auto frameMode = [&](bool system) {
        // Change only the test window's non-client ownership. Windows
        // keeps its size and placement. The QML and Qt flags are identical.
        auto current = GetWindowLongPtrW(ctx.window, GWL_STYLE);
        const auto mask = WS_CAPTION | WS_THICKFRAME;
        SetWindowLongPtrW(ctx.window, GWL_STYLE, (current & ~LONG_PTR(mask)) | (system ? style & mask : 0));
        return SetWindowPos(ctx.window, nullptr, 0, 0, 0, 0,
                            SWP_FRAMECHANGED | SWP_NOSIZE | SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE |
                                SWP_NOOWNERZORDER);
    };
    if (nativeFrame) {
        auto probe = reinterpret_cast<styler::AdapterProbeV1>(plugin.resolve("MacdowsTitleLayoutProbeV1"));
        CHECK(probe && probe(&ctx) == ERROR_NOT_SUPPORTED && row->childItems() == original);
        CHECK(frameMode(false) && probe(&ctx) == ERROR_SUCCESS);
    }
    CHECK(attach && attach(&ctx) == ERROR_SUCCESS);
    auto strip = [&]() -> QQuickItem * {
        for (auto *item : header->childItems())
            if (item->objectName() == "macdowsTitleLights")
                return item;
        return nullptr;
    };
    auto frame = [&](bool active, bool mirror = false) {
        bool passed = false;
        QEventLoop loop;
        QObject::connect(
            &view, &QQuickWindow::beforeSynchronizing, &loop,
            [&] {
                auto *lights = strip();
                if (!active) {
                    passed = !lights && row->childItems() == original;
                } else if (lights && lights->isVisible() && lights->width() > 0) {
                    passed = lights->mapToScene({0, 0}).x() == 0 && VisibleCommands(lights) == 7 && help->isEnabled() &&
                             help->isVisible() && full->isEnabled() && full->isVisible() && help->parentItem() == row &&
                             full->parentItem() == row && row->width() == help->width() + full->width() &&
                             drag->width() > 0 && (!hasCache || currentCaption()) &&
                             (mirror ? (row->x() == lights->width() && drag->x() == row->x() + row->width() &&
                                        drag->x() + drag->width() == header->width())
                                     : (drag->x() == lights->width() && drag->x() + drag->width() == row->x()));
                    for (auto *item : lights->childItems())
                        passed &= item->height() == header->height() && item->width() == 20;
                    for (int i : {1, 3, 4})
                        passed &= !original[i]->isVisible() && !original[i]->isEnabled();
                }
                QMetaObject::invokeMethod(&loop, "quit", Qt::QueuedConnection);
            },
            static_cast<Qt::ConnectionType>(Qt::DirectConnection | Qt::SingleShotConnection));
        QTimer::singleShot(4000, &loop, &QEventLoop::quit);
        if (!view.isVisible())
            view.show();
        view.update();
        loop.exec();
        return passed;
    };
    CHECK(frame(true));
    if (qApp->arguments().contains("--direct-input")) {
        auto *first = strip();
        const bool valid = AnchorRelease(view, root, first, drag, row, original[4], help, true);
        CHECK(frame(true) && strip() == first);
        const auto id = drag->property("rectId");
        const auto published = drag->property("publications");
        CHECK(drag->setProperty("rectId", id.toInt() + 1));
        CHECK(frame(false) && original[4]->isEnabled() && original[4]->isVisible());
        CHECK(!hasCache || drag->property("publications") == published);
        CHECK(drag->setProperty("rectId", id) && frame(true));
        CHECK(valid && calls() == "MCMC" && Click(strip()->childItems().front()) && calls() == "MCMCMC");
        CHECK(Click(help) && Click(full) && calls() == "MCMCMCHF");
        CHECK(SendMessageW(ctx.window, styler::DetachMessage(), reinterpret_cast<WPARAM>(ctx.owner), 0) ==
              styler::Acknowledged);
        CHECK(!strip() && row->childItems() == original && (!hasCache || currentCaption()));
        for (auto *item : original)
            CHECK(item->isVisible() && item->isEnabled());
        qInfo() << "PASS direct interruptions, first sync when role changed and restored, help, full screen and detach";
        return 0;
    }
    const auto originalHeight = header->height();
    header->setHeight(originalHeight * 0.8);
    CHECK(frame(true));
    header->setHeight(originalHeight);
    CHECK(frame(true));
    qInfo() << "PASS direct title height change, three square cells from original header";
    if (nativeFrame) {
        QPointer<QQuickItem> stale = strip()->childItems().front();
        CHECK(frameMode(true) && (!stale || Click(stale)) && calls().isEmpty());
        CHECK(frame(false) && original[4]->isVisible() && original[4]->isEnabled());
        CHECK(frameMode(false) && frame(true));
        qInfo() << "PASS direct frame: native caption excluded, stale click refused, client title restored";
    }
    auto lamps = strip()->childItems();
    CHECK(lamps.size() == 3);
    PressCached(cachedClose);
    qInfo() << "Direct cached close during takeover" << calls();
    CHECK(calls().isEmpty());
    auto originalLabel = [&](int role, int index) {
        auto *peer = QAccessible::queryAccessibleInterface(lamps[role]);
        const auto *source = original[index];
        const auto label = source->property("spokenName");
        const auto name = (label.isValid() ? label : source->property("accessibleName")).toString();
        auto description = source->property("spokenDescription").toString();
        if (description.isEmpty())
            description = source->property("tooltip").toString();
        return peer && !name.isEmpty() && !description.isEmpty() && peer->text(QAccessible::Name) == name &&
               peer->text(QAccessible::Description) == description;
    };
    CHECK(originalLabel(0, 4) && originalLabel(1, 1) && originalLabel(2, 3));
    if (original[4]->property("spokenName").isValid()) {
        const auto before = original[4]->property("spokenName");
        CHECK(before != original[4]->property("accessibleName"));
        CHECK(original[4]->setProperty("spokenName", QStringLiteral("Close this view")) &&
              original[4]->setProperty("spokenDescription", QStringLiteral("Current document")) &&
              originalLabel(0, 4) && calls().isEmpty());
        CHECK(original[4]->setProperty("spokenName", before) &&
              original[4]->setProperty("spokenDescription", QString()) && originalLabel(0, 4));
        qInfo() << "PASS live public name and description independent of button text and private id";
    }
    CHECK(Click(help) && Click(full) && Click(full) && calls() == "HFR");
    help->forceActiveFocus();
    const QList<QQuickItem *> route{help, lamps[1], full, lamps[2], lamps[0]};
    for (int i = 1; i < route.size(); ++i) {
        key(route[i - 1], Qt::Key_Right);
        CHECK(route[i]->hasFocus());
    }
    key(lamps[0], Qt::Key_Down);
    CHECK(calls() == "HFRD");
    for (int i = 4; i > 0; --i) {
        key(route[i], Qt::Key_Left);
        CHECK(route[i - 1]->hasFocus());
    }
    key(help, Qt::Key_Right);
    key(lamps[1], Qt::Key_Return);
    const auto maximizeHint = original[3]->property("tooltip");
    CHECK(Click(lamps[2]) && calls() == "HFRDMX" && originalLabel(2, 3));
    CHECK(original[3]->property("tooltip") != maximizeHint);
    CHECK(AccessiblePress(lamps[2]) && originalLabel(2, 3) && original[3]->property("tooltip") == maximizeHint);
    qInfo() << "PASS direct accessible names and maximize/restore descriptions";
    qInfo() << "Qt accessible green, expected HFRDMXR:" << calls();
    CHECK(calls() == "HFRDMXR" && Click(lamps[0]) && calls() == "HFRDMXRMC");
    help->forceActiveFocus();
    CHECK(root->setProperty("mirror", true) && frame(true, true));
    CHECK(root->setProperty("mirror", false) && frame(true));
    CHECK(root->setProperty("hideTopBar", true) && frame(false));
    CHECK(root->setProperty("hideTopBar", false) && frame(true));
    auto *old = strip()->childItems().front();
    CHECK(root->setProperty("partial", true) && Click(old) && calls() == "HFRDMXRMC");
    CHECK(frame(false) && original[4]->isEnabled() && original[4]->isVisible());
    CHECK(root->setProperty("partial", false) && frame(true));
    auto *slot = column->parentItem();
    auto *separator = slot->childItems().back();
    // Keep the component's parent.width binding valid while it is away.
    QQuickItem parked;
    parked.setWidth(slot->width());
    column->setParentItem(&parked);
    CHECK(frame(false));
    column->setParentItem(slot);
    column->stackBefore(separator);
    CHECK(frame(true));
    CHECK(Click(strip()->childItems().front()) && calls() == "HFRDMXRMCMC");
    CHECK(SendMessageW(ctx.window, styler::DetachMessage(), reinterpret_cast<WPARAM>(ctx.owner), 0) ==
          styler::Acknowledged);
    row->ensurePolished();
    CHECK(!strip() && row->childItems() == original && drag->x() == 0 && drag->width() == row->x());
    if (hasCache) {
        CHECK(currentCaption());
        qInfo() << "PASS direct native drag cache at scene sync, height change, mirror and detach";
    }
    for (auto *item : original)
        CHECK(item->isEnabled() && item->isVisible());
    help->forceActiveFocus();
    key(help, Qt::Key_Right);
    CHECK(original[1]->hasFocus());
    CHECK(Click(full));
    PressCached(cachedClose);
    CHECK(calls() == "HFRDMXRMCMCFMC");
    qInfo() << "PASS direct title: first sync, help, fullscreen, arrows both ways, down, enter,"
               " minimize, maximize, restore, close, mirror, hide, partial, stale rejection, Column return and "
               "original order";
    return 0;
}

int main(int argc, char **argv) {
    QGuiApplication app(argc, argv);
    if (app.arguments().size() == 4 &&
        (app.arguments()[2] == "--exclusion-row" || app.arguments()[2] == "--exclusion-pointer" ||
         app.arguments()[2] == "--exclusion-first"))
        return CheckExcludedRow(app.arguments()[1], app.arguments()[3]);
    if (app.arguments().size() == 3 && (app.arguments()[2] == "--popup-skin" || app.arguments()[2] == "--popup-edges"))
        return CheckPopupSkin(app.arguments()[1]);
    if (app.arguments().size() == 3 && app.arguments()[1] == "--loaded-startup")
        return CheckLoadedFile({}, app.arguments()[2]);
    if (app.arguments().size() == 4 &&
        (app.arguments()[2] == "--direct-file" || app.arguments()[2] == "--direct-frame" ||
         app.arguments()[2] == "--direct-input"))
        return CheckDirectFile(app.arguments()[1], app.arguments()[3]);
    if (app.arguments().size() == 4 &&
        (app.arguments()[2] == "--loaded-file" || app.arguments()[2] == "--loaded-switch" ||
         app.arguments()[2] == "--loaded-focus"))
        return CheckLoadedFile(app.arguments()[1], app.arguments()[3]);
    if (app.arguments().contains("--loader-input") || app.arguments().contains("--anchored") ||
        app.arguments().contains("--first-loader") || app.arguments().contains("--loader-edges"))
        return CheckAnchored(app.arguments()[1]);
    if (app.arguments().size() == 4 && (app.arguments()[2] == "--popup" || app.arguments()[2] == "--popup-style"))
        return CheckPopup(app.arguments()[1], app.arguments()[3]);
    QWindow owner;
    QQuickView view;
    const bool palette = app.arguments().contains("--tool-content");
    if (palette) {
        view.setFlags(Qt::Tool | Qt::FramelessWindowHint);
        view.setColor(Qt::transparent);
        // Match the standalone tool class used by accelerated Quick surfaces.
        view.setSurfaceType(QSurface::OpenGLSurface);
    } else {
        view.setFlags(Qt::Window | Qt::FramelessWindowHint | Qt::WindowMinMaxButtonsHint | Qt::WindowCloseButtonHint);
    }
    const bool restoreChange = app.arguments().contains("--restore-change");
    const bool ownerChange = restoreChange || app.arguments().contains("--owner-change");
    if (!palette && !ownerChange && !app.arguments().contains("--startup"))
        view.setTransientParent(&owner);
    QQmlComponent component(view.engine());
    component.setData(R"QML(
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
Item {
    id: root
    width: 800; height: 420
    property bool mirror: false
    property bool partialTitle: false
    property bool centred: false
    property bool available: true
    property bool hostEnabled: true
    property bool hostVisible: true
    property bool showMin: true
    property bool useAlternate: false
    property bool alternateMin: false
    property bool allowMin: true
    property var releaseKey: null
    property string releaseFlag: ""
    property int interruptions: 0
    Connections {
        target: root.releaseKey
        function onReleased() {
            if (!root.releaseFlag) return
            root[root.releaseFlag] = false
            root[root.releaseFlag] = true
            root.interruptions++
        }
    }
    property Action alternate: Action { text: "Restore"; onTriggered: root.command = 3 }
    property int command: -1
    property int menus: 0
    RowLayout {
        objectName: "windowTitleBar"
        width: root.partialTitle ? parent.width / 2 : parent.width
        anchors.horizontalCenter: root.centred ? parent.horizontalCenter : undefined
        height: 40
        LayoutMirroring.enabled: root.mirror
        Button { objectName: "menu"; text: "Menu"; onClicked: root.menus++ }
        TextField { objectName: "editor"; Layout.fillWidth: true; text: "Keep me" }
        Row {
            objectName: "windowControls"
            enabled: root.hostEnabled
            visible: root.hostVisible
            Button {
                objectName: "minimizeButton"
                visible: root.useAlternate ? root.alternateMin : root.showMin
                enabled: root.allowMin
                action: Action { text: "Minimize"; onTriggered: root.command = 1 }
            }
            Button { objectName: "maximizeButton"; action: Action { text: "Maximize"; onTriggered: root.command = 2 } }
            Button { objectName: "closeButton"; action: Action { text: "Close"; enabled: root.available; onTriggered: root.command = 0 } }
        }
    }
}
)QML",
                      QUrl());
    if (component.isError())
        qCritical() << component.errors();
    auto *root = qobject_cast<QQuickItem *>(component.create());
    CHECK(root);
    view.setContent(QUrl(), &component, root);
    auto *row = root->findChild<QQuickItem *>("windowTitleBar");
    auto *group = root->findChild<QQuickItem *>("windowControls");
    auto *menu = root->findChild<QQuickItem *>("menu");
    const bool capabilities = app.arguments().contains("--capabilities");
    auto *minimize = root->findChild<QQuickItem *>("minimizeButton");
    auto *maximize = root->findChild<QQuickItem *>("maximizeButton");
    auto *close = root->findChild<QQuickItem *>("closeButton");
    CHECK(row && group && minimize && maximize && close && menu);
    const bool bound = app.arguments().contains("--bound");
    if (bound) {
        root->setProperty("showMin", false);
        root->setProperty("available", false);
    }
    if (capabilities) {
        minimize->setParentItem(nullptr);
        maximize->setParentItem(nullptr);
    }
    if (app.arguments().contains("--startup")) {
        view.setTitle("Qt Quick original title layout");
        const auto hwnd = reinterpret_cast<HWND>(view.winId());
        // During synchronization the GUI thread is blocked. Record once,
        // after polish, before the first frame reaches the scene graph.
        QObject::connect(
            &view, &QQuickWindow::beforeSynchronizing, &view,
            [=] {
                auto *first = row->childItems().value(0);
                bool ready = first && first->objectName() == "macdowsTitleLights" && first->x() == 0 &&
                             first->width() > 0 &&
                             VisibleCommands(first) == (bound          ? 5
                                                        : capabilities ? 1
                                                                       : 7) &&
                             (!bound || !first->childItems().front()->isEnabled()) && !group->isVisible() &&
                             !group->isEnabled() && menu->isEnabled() && menu->isVisible();
                SetPropW(hwnd, styler::SamplePaintStateProperty, reinterpret_cast<HANDLE>(UINT_PTR(ready ? 2 : 3)));
            },
            static_cast<Qt::ConnectionType>(Qt::DirectConnection | Qt::SingleShotConnection));
        view.show();
        return app.exec();
    }
    QLibrary plugin(app.arguments().at(1));
    auto probe = reinterpret_cast<styler::AdapterProbeV1>(plugin.resolve("MacdowsTitleLayoutProbeV1"));
    auto attach = reinterpret_cast<styler::AdapterAttachV1>(plugin.resolve("MacdowsTitleLayoutAttachV1"));
    if (!probe || !attach)
        qCritical() << plugin.errorString();
    CHECK(probe && attach);
    styler::AdapterContextV1 ctx;
    ctx.window = reinterpret_cast<HWND>(view.winId());
    ctx.owner = reinterpret_cast<HWND>(owner.winId());
    ctx.adapterId = 257;
    if (palette) {
        // An ordinary palette can have the same labels and Actions in its content.
        const auto style = GetWindowLongPtrW(ctx.window, GWL_STYLE);
        const auto ex = GetWindowLongPtrW(ctx.window, GWL_EXSTYLE);
        wchar_t className[80]{};
        GetClassNameW(ctx.window, className, ARRAYSIZE(className));
        qInfo() << QString::fromWCharArray(className) << Qt::hex << style << ex;
        CHECK(styler::IsQtQuickTitleTool(ctx.window, style, ex));
        CHECK(styler::HasLayeredTitleCandidate(ctx.window, style, ex | WS_EX_LAYERED));
        for (auto flag : {WS_EX_NOACTIVATE, WS_EX_TRANSPARENT, WS_EX_APPWINDOW})
            CHECK(!styler::IsQtTitleTool(ctx.window, style, ex | flag));
        for (auto flag : {WS_CHILD, WS_CAPTION, WS_SYSMENU, WS_THICKFRAME})
            CHECK(!styler::IsQtQuickTitleTool(ctx.window, style | flag, ex));
        for (auto name : {L"Qt6103QWindowToolSaveBits", L"Qt6a10QWindowToolSaveBitsOwnDC",
                          L"Qt6103QWindowToolTipSaveBitsOwnDC", L"Qt6103QWindowToolSaveBitsOwnDCExtra"})
            CHECK(styler::Qt6ClassPrefix(name, L"QWindowToolSaveBitsOwnDC").empty());
        const auto before = row->childItems();
        CHECK(probe(&ctx) == ERROR_NOT_SUPPORTED && attach(&ctx) == ERROR_NOT_SUPPORTED);
        CHECK(!GetPropW(ctx.window, styler::OwnerProperty) && row->childItems() == before);
        CHECK(group->isVisible() && group->isEnabled() && close->parentItem() == group);
        CHECK(Click(close) && root->property("command").toInt() == 0);
        CHECK(Click(menu) && root->property("menus").toInt() == 1);
        qInfo() << "PASS tool content and original actions preserved; auxiliary roles excluded";
        return 0;
    }
    if (capabilities) {
        close->setParentItem(nullptr);
        minimize->setParentItem(group);
        CHECK(probe(&ctx) == ERROR_NOT_SUPPORTED && group->isVisible() && group->isEnabled());
        minimize->setParentItem(nullptr);
        close->setParentItem(group);
    }
    root->setProperty("partialTitle", true);
    CHECK(probe(&ctx) == ERROR_NOT_SUPPORTED && group->isVisible() && group->isEnabled());
    root->setProperty("partialTitle", false);
    CHECK(probe(&ctx) == ERROR_SUCCESS);
    CHECK(attach(&ctx) == ERROR_SUCCESS);
    auto settle = [&] {
        QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
        for (auto *item : row->childItems())
            if (item->objectName() == "macdowsTitleLights")
                item->ensurePolished();
        row->ensurePolished();
    };
    settle();
    auto *lights = row->childItems().front();
    CHECK(lights->objectName() == "macdowsTitleLights" && lights->width() > 0 && lights->x() == 0);
    CHECK(!group->isVisible() && !group->isEnabled() && menu->isEnabled());
    CHECK(lights->childItems().size() == 3);
    auto leadingKeys = [](QQuickItem *strip, int mask) {
        if (VisibleCommands(strip) != mask)
            return false;
        int center = 18;
        for (auto *key : strip->childItems()) {
            if (!key->isVisible())
                continue;
            if (key->mapToScene(key->boundingRect().center()).x() != center)
                return false;
            center += 20;
        }
        return true;
    };
    CHECK(leadingKeys(lights, capabilities ? 1 : bound ? 5 : 7));
    if (ownerChange) {
        // The host requests restoration or exits while the adapter is
        // reattaching the original group to the row.
        struct Messages final : QAbstractNativeEventFilter {
            HWND target{};
            const UINT exited = RegisterWindowMessageW(L"Macdows.WindowStyler.AdapterOwnerExited.v1");
            int inside{}, outside{}, timers{};
            bool changing{};
            bool nativeEventFilter(const QByteArray &, void *event, qintptr *) override {
                auto &msg = *static_cast<MSG *>(event);
                if (msg.hwnd == target) {
                    if (msg.message == exited)
                        ++(changing ? inside : outside);
                    if (changing && msg.message == WM_TIMER)
                        ++timers;
                }
                return false;
            }
        } messages;
        messages.target = ctx.window;
        bool entered{}, retained{}, queued{};
        app.installNativeEventFilter(&messages);
        const auto connection = QObject::connect(group, &QQuickItem::parentChanged, &view, [&] {
            if (entered || group->parentItem() != row)
                return;
            entered = messages.changing = true;
            if (restoreChange) {
                const auto lease = GetPropW(ctx.window, styler::OwnerLeaseProperty);
                queued = lease &&
                         SendMessageW(ctx.window, styler::DetachMessage(), WPARAM(ctx.owner), LPARAM(lease)) ==
                             styler::TransitionBusy &&
                         PostMessageW(ctx.window, styler::QueuedDetachMessage(), WPARAM(ctx.owner), LPARAM(lease));
            } else
                owner.destroy();
            QEventLoop nested;
            QTimer::singleShot(360, &nested, &QEventLoop::quit);
            nested.exec();
            retained = GetPropW(ctx.window, styler::OwnerProperty) == ctx.owner;
            messages.changing = false;
        });
        root->setProperty("partialTitle", true);
        settle();
        QEventLoop complete;
        QTimer::singleShot(200, &complete, &QEventLoop::quit);
        complete.exec();
        QObject::disconnect(connection);
        app.removeNativeEventFilter(&messages);
        const auto restoredItems = row->childItems();
        const bool restored = !GetPropW(ctx.window, styler::OwnerProperty) &&
                              !GetPropW(ctx.window, styler::InlineProperty) && group->parentItem() == row &&
                              group->isVisible() && group->isEnabled() && close->isEnabled() &&
                              std::none_of(restoredItems.cbegin(), restoredItems.cend(),
                                           [](QQuickItem *item) { return item->objectName() == "macdowsTitleLights"; });
        qInfo() << "owner during layout" << entered << "notifications" << messages.inside << messages.outside
                << "timers" << messages.timers << "retained" << retained << "restored" << restored;
        CHECK(entered && messages.inside == (restoreChange ? 0 : 1) && messages.outside == 1 && !messages.timers &&
              retained && restored && !GetPropW(ctx.window, styler::OwnerLeaseProperty));
        if (restoreChange)
            CHECK(queued && IsWindow(ctx.owner));
        CHECK(Click(menu) && root->property("menus").toInt() == 1 && root->property("command").toInt() == -1);
        CHECK(Click(close) && root->property("command").toInt() == 0);
        qInfo() << (restoreChange ? "PASS manual restore during layout, original menu and close remain independent"
                                  : "PASS owner loss during layout, original menu and close remain independent");
        return 0;
    }
    auto mouse = [&](QQuickItem *item, bool down) {
        const auto p = item->mapToScene(item->boundingRect().center());
        QMouseEvent e(down ? QEvent::MouseButtonPress : QEvent::MouseButtonRelease, p, p, view.mapToGlobal(p.toPoint()),
                      Qt::LeftButton, down ? Qt::LeftButton : Qt::NoButton, Qt::NoModifier);
        QCoreApplication::sendEvent(&view, &e);
        return item->property("pressed").toBool() == down;
    };
    if (app.arguments().contains("--silent-flags")) {
        auto *red = lights->childItems().at(0);
        auto *yellow = lights->childItems().at(1);
        auto *green = lights->childItems().at(2);
        auto *editor = root->findChild<QQuickItem *>("editor");
        view.setResizeMode(QQuickView::SizeRootObjectToView);
        auto show = [&] {
            view.show();
            QCoreApplication::processEvents();
            settle();
        };
        auto stable = [&] {
            return row->childItems().front() == lights && lights->x() == 0 && !group->isVisible() &&
                   !group->isEnabled() && menu->isEnabled() && editor &&
                   editor->property("text").toString() == "Keep me";
        };
        show();
        view.hide();
        // Native setters on suppressed controls need not emit effective flag changes.
        minimize->setVisible(false);
        maximize->setEnabled(false);
        show();
        qInfo() << "reshow: yellow visible" << yellow->isVisible() << "green enabled" << green->isEnabled();
        CHECK(stable() && !yellow->isVisible() && !green->isEnabled() && red->isEnabled());
        CHECK(checkFace(green, QColor("#969696")) && checkFace(red, QColor("#ff5f57")));
        CHECK(Click(menu) && root->property("menus").toInt() == 1);
        minimize->setVisible(true);
        maximize->setEnabled(true);
        group->setEnabled(false);
        view.resize(view.width() + 40, view.height());
        QCoreApplication::processEvents();
        settle();
        qInfo() << "resize: stable" << stable() << "yellow visible" << yellow->isVisible() << "enabled roles"
                << lights->property("enabledRoles");
        CHECK(stable() && yellow->isVisible() && !yellow->isEnabled() && !red->isEnabled() && !green->isEnabled());
        // No show, resize or queued callback between the setter and input.
        group->setEnabled(true);
        CHECK(mouse(green, true));
        auto *background = green->property("background").value<QQuickItem *>();
        auto *disk = background ? background->childItems().value(0) : nullptr;
        CHECK(disk && disk->property("held").toBool() && disk->property("marked").toBool());
        CHECK(disk->property("color").value<QColor>() == QColor(view.isActive() ? "#28c840" : "#b5b5b5").darker(130));
        auto *mark = disk->childItems().value(0);
        CHECK(mark && mark->isVisible() && mark->rotation() == 0 && mark->childItems().size() == 2 &&
              mark->childItems().at(1)->isVisible());
        CHECK(mouse(green, false) && !disk->property("held").toBool());
        CHECK(stable() && root->property("command").toInt() == 2);
        root->setProperty("command", -1);
        maximize->setEnabled(false);
        CHECK(!mouse(green, true) && mouse(green, false));
        CHECK(!green->isEnabled() && red->isEnabled() && root->property("command").toInt() == -1);
        maximize->setEnabled(true);
        CHECK(mouse(green, true));
        maximize->setEnabled(false);
        CHECK(mouse(green, false) && !green->isEnabled() && root->property("command").toInt() == -1);
        CHECK(!disk->property("marked").toBool() && !mark->isVisible() && checkFace(green, QColor("#969696")));
        maximize->setEnabled(true);

        // Do not slide green under the pointer when yellow disappears.
        minimize->setVisible(false);
        CHECK(!mouse(yellow, true) && yellow->isVisible() && !yellow->isEnabled());
        CHECK(mouse(yellow, false) && root->property("command").toInt() == -1);
        settle();
        CHECK(stable() && !yellow->isVisible() && green->isEnabled());
        minimize->setVisible(true);
        view.resize(view.width() - 40, view.height());
        QCoreApplication::processEvents();
        settle();
        CHECK(stable() && green->isEnabled() && red->isEnabled() && yellow->isEnabled());
        CHECK(Click(green) && root->property("command").toInt() == 2);
        view.hide();
        close->setEnabled(false);
        show();
        CHECK(stable() && !red->isEnabled() && yellow->isEnabled() && green->isEnabled());
        CHECK(SendMessageW(ctx.window, styler::DetachMessage(), reinterpret_cast<WPARAM>(ctx.owner), 0) ==
              styler::Acknowledged);
        CHECK(group->isVisible() && group->isEnabled() && group->parentItem() == row && !close->isEnabled() &&
              minimize->isVisible() && maximize->isEnabled());
        qInfo() << "PASS silent flag writes across reshow, first click, held input, hidden target, resize and detach";
        return 0;
    }
    const bool stateRoundTrip = app.arguments().contains("--held-state");
    const bool modalRoundTrip = app.arguments().contains("--held-modal");
    const bool permissionRoundTrip = app.arguments().contains("--held-permission");
    if (modalRoundTrip || stateRoundTrip || permissionRoundTrip || app.arguments().contains("--held-command")) {
        // Only the fixture uses the final arranged bounds for local input.
        // No desktop cursor or OS input is involved.
        view.show();
        QCoreApplication::processEvents();
        settle();
        auto *green = lights->childItems().at(2);
        auto *red = lights->childItems().at(0);
        auto *editor = root->findChild<QQuickItem *>("editor");
        const auto normal = maximize->property("action");
        auto stable = [&] {
            return lights == row->childItems().front() && lights->x() == 0 && !group->isVisible() &&
                   !group->isEnabled() && editor && editor->property("text").toString() == "Keep me" &&
                   menu->isEnabled();
        };
        if (permissionRoundTrip) {
            auto *yellow = lights->childItems().at(1);
            int count{};
            bool valid = true;
            for (auto flag : {"hostEnabled", "hostVisible", "allowMin", "showMin", "available", "allowMin"}) {
                const bool independent = count == 5;
                auto *key = independent ? green : count == 2 || count == 3 ? yellow : red;
                root->setProperty("command", -1);
                root->setProperty("releaseKey", QVariant::fromValue(key));
                root->setProperty("releaseFlag", QString::fromLatin1(flag));
                CHECK(stable() && mouse(key, true) && mouse(key, false));
                settle();
                const int command = root->property("command").toInt();
                qInfo() << "permission" << flag << "other key" << independent << "command" << command;
                ++count;
                CHECK(root->property("interruptions").toInt() == count && stable() && key->isEnabled() &&
                      key->isVisible());
                valid &= command == (independent ? 2 : -1);
            }
            root->setProperty("releaseFlag", QString());
            root->setProperty("command", -1);
            CHECK(Click(red) && root->property("command").toInt() == 0);
            CHECK(Click(yellow) && root->property("command").toInt() == 1);
            CHECK(Click(menu) && root->property("menus").toInt() == 1 && stable());
            CHECK(SendMessageW(ctx.window, styler::DetachMessage(), reinterpret_cast<WPARAM>(ctx.owner), 0) ==
                  styler::Acknowledged);
            CHECK(group->isVisible() && group->isEnabled() && group->parentItem() == row);
            CHECK(valid);
            qInfo()
                << "PASS permission changes during release, unrelated action, fresh presses, editor, menu and detach";
            return 0;
        }
        if (modalRoundTrip) {
            QWindow dialog;
            dialog.setTransientParent(&view);
            dialog.setModality(Qt::WindowModal);
            CHECK(stable() && IsWindowEnabled(ctx.window) && mouse(red, true));
            dialog.show();
            CHECK(QGuiApplication::modalWindow() == &dialog);
            const bool nativeDisabled = !IsWindowEnabled(ctx.window);
            dialog.hide();
            CHECK(!QGuiApplication::modalWindow() && IsWindowEnabled(ctx.window) && mouse(red, false));
            const int modalRelease = root->property("command").toInt();
            root->setProperty("command", -1);
            dialog.show();
            CHECK(QGuiApplication::modalWindow() == &dialog && AccessiblePress(red));
            const int modalPress = root->property("command").toInt();
            dialog.hide();
            root->setProperty("command", -1);
            CHECK(mouse(green, true));
            EnableWindow(ctx.window, FALSE);
            CHECK(!IsWindowEnabled(ctx.window) && AccessiblePress(red));
            const int disabledPress = root->property("command").toInt();
            root->setProperty("command", -1);
            EnableWindow(ctx.window, TRUE);
            CHECK(IsWindowEnabled(ctx.window) && mouse(green, false));
            const int nativeRelease = root->property("command").toInt();
            qInfo() << "modal nativeDisabled" << nativeDisabled << "stale release" << modalRelease
                    << "blocked accessibility" << modalPress << "native disabled accessibility" << disabledPress
                    << "native stale release" << nativeRelease;
            CHECK(modalRelease == -1 && modalPress == -1 && disabledPress == -1 && nativeRelease == -1);
            // A blocked accessible action on the very same button must
            // not consume the revision of an outstanding mouse gesture.
            CHECK(mouse(red, true));
            EnableWindow(ctx.window, FALSE);
            CHECK(!IsWindowEnabled(ctx.window) && AccessiblePress(red));
            const int mixedPress = root->property("command").toInt();
            EnableWindow(ctx.window, TRUE);
            CHECK(IsWindowEnabled(ctx.window) && mouse(red, false));
            qInfo() << "same light blocked" << mixedPress << "release" << root->property("command").toInt();
            CHECK(mixedPress == -1 && root->property("command").toInt() == -1 && stable());
            CHECK(AccessiblePress(red) && root->property("command").toInt() == 0);
            root->setProperty("command", -1);
            CHECK(mouse(red, true));
            SendMessageW(ctx.window, WM_CANCELMODE, 0, 0);
            CHECK(mouse(red, false) && root->property("command").toInt() == -1);
            auto interrupt = [&](UINT enter, UINT leave, WPARAM resume) {
                if (!mouse(green, true))
                    return false;
                SendMessageW(ctx.window, enter, 0, 0);
                SendMessageW(ctx.window, leave, resume, 0);
                return mouse(green, false) && root->property("command").toInt() == -1;
            };
            CHECK(interrupt(WM_ENTERMENULOOP, WM_EXITMENULOOP, 0));
            CHECK(interrupt(WM_ENTERSIZEMOVE, WM_EXITSIZEMOVE, 0));
            CHECK(interrupt(WM_ACTIVATEAPP, WM_ACTIVATEAPP, TRUE));
            for (const UINT change : {WM_DISPLAYCHANGE, WM_DWMCOMPOSITIONCHANGED, WM_DWMCOLORIZATIONCOLORCHANGED}) {
                CHECK(interrupt(change, WM_NULL, 0) && stable());
                qInfo() << "display interruption cancelled" << change;
            }
            qInfo() << "menu, move and application activation discarded held green";
            const auto home = view.position();
            CHECK(mouse(red, true));
            view.setPosition(home + QPoint(19, 0));
            CHECK(view.position() != home);
            view.setPosition(home);
            CHECK(view.position() == home && mouse(red, false));
            qInfo() << "programmatic move, stale command" << root->property("command").toInt();
            CHECK(root->property("command").toInt() == -1 && stable());
            CHECK(mouse(red, true));
            view.hide();
            view.show();
            CHECK(mouse(red, false) && root->property("command").toInt() == -1);
            settle();
            CHECK(stable() && mouse(red, true) && mouse(red, false) && root->property("command").toInt() == 0);
            CHECK(AccessiblePress(green) && root->property("command").toInt() == 2);
            CHECK(Click(menu) && root->property("menus").toInt() == 1);
            CHECK(SendMessageW(ctx.window, styler::DetachMessage(), reinterpret_cast<WPARAM>(ctx.owner), 0) ==
                  styler::Acknowledged);
            CHECK(group->isVisible() && group->isEnabled() && group->parentItem() == row);
            qInfo() << "PASS modal and native disable, fresh mouse and accessible commands, menu and detach";
            return 0;
        }
        if (stateRoundTrip) {
            int changes = 0;
            const auto changed =
                QObject::connect(&view, &QWindow::windowStateChanged, &view, [&](Qt::WindowState) { ++changes; });
            CHECK(stable() && mouse(red, true));
            view.setWindowState(Qt::WindowMaximized);
            view.setWindowState(Qt::WindowNoState);
            QObject::disconnect(changed);
            CHECK(changes >= 2 && view.windowState() == Qt::WindowNoState);
            CHECK(mouse(red, false));
            qInfo() << "state notifications" << changes << "old close" << root->property("command").toInt();
            CHECK(root->property("command").toInt() == -1);
            settle();
            CHECK(stable() && mouse(red, true) && mouse(red, false) && root->property("command").toInt() == 0);
            CHECK(Click(menu) && root->property("menus").toInt() == 1);
            CHECK(SendMessageW(ctx.window, styler::DetachMessage(), reinterpret_cast<WPARAM>(ctx.owner), 0) ==
                  styler::Acknowledged);
            CHECK(group->isVisible() && group->isEnabled() && group->parentItem() == row);
            qInfo() << "PASS held close retired on window state round trip, current click, menu and release";
            return 0;
        }
        CHECK(stable() && mouse(green, true));
        root->setProperty("mirror", true);
        root->setProperty("mirror", false);
        settle();
        CHECK(stable() && mouse(green, false) && root->property("command").toInt() == -1);
        CHECK(mouse(red, true));
        row->setScale(.75);
        row->setScale(1);
        CHECK(mouse(red, false) && root->property("command").toInt() == -1);
        CHECK(mouse(green, true));
        editor->setProperty("text", "Working");
        editor->setProperty("text", "Keep me");
        settle();
        CHECK(stable() && mouse(green, false) && root->property("command").toInt() == 2);
        root->setProperty("command", -1);
        qInfo() << "title mirror and scale canceled, independent editor retained press";
        CHECK(mouse(green, true));
        CHECK(maximize->setProperty("action", root->property("alternate")));
        settle();
        CHECK(stable() && mouse(green, false));
        qInfo() << "release after Action replacement:" << root->property("command").toInt();
        CHECK(root->property("command").toInt() == -1);
        CHECK(mouse(green, true) && mouse(green, false) && root->property("command").toInt() == 3);
        root->setProperty("command", -1);
        CHECK(mouse(green, true) && maximize->setProperty("action", normal));
        CHECK(maximize->setProperty("action", root->property("alternate")));
        settle();
        CHECK(mouse(green, false) && root->property("command").toInt() == -1);
        CHECK(mouse(red, true));
        close->setObjectName("minimizeButton");
        minimize->setObjectName("closeButton");
        settle();
        CHECK(stable() && mouse(red, false) && root->property("command").toInt() == -1);
        CHECK(mouse(red, true) && mouse(red, false) && root->property("command").toInt() == 1);
        root->setProperty("command", -1);
        CHECK(mouse(green, true));
        minimize->setObjectName("minimizeButton");
        close->setObjectName("closeButton");
        settle();
        CHECK(mouse(green, false) && root->property("command").toInt() == 3);
        CHECK(maximize->setProperty("action", normal));
        settle();
        CHECK(Click(green) && root->property("command").toInt() == 2);
        CHECK(Click(menu) && root->property("menus").toInt() == 1 && stable());
        CHECK(SendMessageW(ctx.window, styler::DetachMessage(), reinterpret_cast<WPARAM>(ctx.owner), 0) ==
              styler::Acknowledged);
        CHECK(group->isVisible() && group->isEnabled() && group->parentItem() == row);
        qInfo() << "PASS held Action, round trip, role exchange, retained green, fresh input, menu, editor and detach";
        return 0;
    }
    if (!app.arguments().contains("--title-page")) {
        // A hidden scene must reject even an otherwise valid synthetic activation.
        CHECK(!view.isVisible() && Click(lights->childItems().front()) && root->property("command").toInt() == -1);
        view.show();
        settle();
        CHECK(view.isVisible() && IsWindowVisible(ctx.window));
    }
    if (app.arguments().contains("--retired-strip")) {
        // Process title notifications without DeferredDelete. A queued signal
        // can still reach the first strip in the turn that replaces it.
        QPointer<QQuickItem> oldRed = lights->childItems().front();
        row->setObjectName("temporaryToolbar");
        CHECK(oldRed && QMetaObject::invokeMethod(oldRed, "clicked"));
        CHECK(root->property("command").toInt() == -1);
        settle();
        CHECK(oldRed && !lights->parentItem() && group->isVisible() && group->isEnabled());
        row->setObjectName("windowTitleBar");
        settle();
        auto *current = row->childItems().front();
        CHECK(current != lights && current->objectName() == "macdowsTitleLights" && !group->isVisible() &&
              !group->isEnabled() && current->x() == 0);
        CHECK(oldRed && QMetaObject::invokeMethod(oldRed, "clicked"));
        qInfo() << "after retired click command=" << root->property("command").toInt();
        CHECK(root->property("command").toInt() == -1);
        CHECK(Click(current->childItems().front()) && root->property("command").toInt() == 0);
        CHECK(Click(menu) && root->property("menus").toInt() == 1);
        CHECK(SendMessageW(ctx.window, styler::DetachMessage(), reinterpret_cast<WPARAM>(ctx.owner), 0) ==
              styler::Acknowledged);
        CHECK(group->isVisible() && group->isEnabled() && group->parentItem() == row);
        qInfo() << "PASS retired strip rejected, current close and menu work, originals restored";
        return 0;
    }
    if (app.arguments().contains("--title-page")) {
        QQmlComponent pageComponent(view.engine());
        pageComponent.setData("import QtQuick\nItem { anchors.fill: parent }", QUrl());
        std::unique_ptr<QQuickItem> page(qobject_cast<QQuickItem *>(pageComponent.create()));
        CHECK(page);
        page->setParentItem(view.contentItem());
        auto frame = [&](bool mounted) {
            QEventLoop loop;
            bool valid = false;
            QObject::connect(
                &view, &QQuickWindow::beforeSynchronizing, &loop,
                [&] {
                    const auto children = row->childItems();
                    auto *strip = children.value(0);
                    const bool active = strip && strip->objectName() == "macdowsTitleLights";
                    valid = mounted == active && group->isVisible() != mounted && group->isEnabled() != mounted &&
                            menu->isEnabled() && menu->isVisible() &&
                            (!mounted || (strip->width() > 0 && !strip->childItems().isEmpty() &&
                                          strip->childItems().front()->mapToScene(QPointF(10, 0)).x() == 18));
                    qInfo() << "first sync expected=" << mounted << "mounted=" << active
                            << "row origin=" << row->mapToScene(QPointF()) << "original visible=" << group->isVisible();
                    QMetaObject::invokeMethod(&loop, "quit", Qt::QueuedConnection);
                },
                static_cast<Qt::ConnectionType>(Qt::DirectConnection | Qt::SingleShotConnection));
            QTimer::singleShot(4000, &loop, &QEventLoop::quit);
            if (!view.isVisible())
                view.show();
            view.update();
            loop.exec();
            return valid;
        };
        CHECK(frame(true));
        int releases = 0;
        QObject monitor;
        QObject::connect(group, &QQuickItem::visibleChanged, &monitor, [&] {
            if (group->isVisible())
                ++releases;
        });
        view.update();
        row->setParentItem(page.get());
        CHECK(frame(true) && row->childItems().front() == lights && !releases);
        view.update();
        page->setScale(0.5);
        CHECK(frame(false));
        view.update();
        page->setScale(1);
        CHECK(frame(true));
        view.update();
        row->setRotation(180);
        CHECK(frame(false));
        view.update();
        row->setRotation(0);
        CHECK(frame(true));
        CHECK(Click(menu) && root->property("menus").toInt() == 1);
        CHECK(Click(row->childItems().front()->childItems().front()) && root->property("command").toInt() == 0);
        CHECK(SendMessageW(ctx.window, styler::DetachMessage(), reinterpret_cast<WPARAM>(ctx.owner), 0) ==
              styler::Acknowledged);
        CHECK(group->isVisible() && group->isEnabled() && group->parentItem() == row &&
              root->findChild<QQuickItem *>("editor")->property("text") == "Keep me");
        row->setParentItem(root);
        qInfo() << "PASS RowLayout page transfer, first sync, scale and rotation, menu, close, editor and detach";
        return 0;
    }
    if (bound) {
        auto *red = lights->childItems().front();
        auto *yellow = lights->childItems().at(1);
        CHECK(!red->isEnabled() && VisibleCommands(lights) == 5);
        int rebound = 0;
        QObject observer;
        QObject::connect(group, &QQuickItem::visibleChanged, &observer, [&] { ++rebound; });
        QObject::connect(group, &QQuickItem::enabledChanged, &observer, [&] { ++rebound; });
        root->setProperty("showMin", true);
        root->setProperty("available", true);
        settle();
        CHECK(VisibleCommands(lights) == 7 && red->isEnabled() && yellow->isEnabled());
        root->setProperty("useAlternate", true);
        settle();
        CHECK(VisibleCommands(lights) == 5);
        root->setProperty("alternateMin", true);
        root->setProperty("allowMin", false);
        settle();
        CHECK(VisibleCommands(lights) == 7 && !yellow->isEnabled() && red->isEnabled());
        CHECK(Click(yellow) && root->property("command").toInt() == -1);
        root->setProperty("allowMin", true);
        root->setProperty("hostEnabled", false);
        settle();
        CHECK(!red->isEnabled() && !yellow->isEnabled() && menu->isEnabled());
        root->setProperty("hostVisible", false);
        root->setProperty("hostEnabled", true);
        settle();
        CHECK(!lights->isVisible() && VisibleCommands(lights) == 0 && !group->isVisible());
        CHECK(Click(menu) && root->property("menus").toInt() == 1);
        root->setProperty("hostVisible", true);
        root->setProperty("mirror", true);
        settle();
        CHECK(!rebound && row->childItems().back() == lights && lights->x() == 0);
        CHECK(VisibleCommands(lights) == 7 && yellow->isEnabled());
        CHECK(Click(yellow) && root->property("command").toInt() == 1);
        root->setProperty("alternateMin", false);
        settle();
        CHECK(SendMessageW(ctx.window, styler::DetachMessage(), reinterpret_cast<WPARAM>(ctx.owner), 0) ==
              styler::Acknowledged);
        CHECK(!minimize->isVisible() && group->isVisible() && group->isEnabled());
        root->setProperty("alternateMin", true);
        CHECK(minimize->isVisible());
        qInfo() << "Quick bindings passed: initial visibility, conditional inputs, enabled, group hide,"
                   " menu, actions, mirror, no original rebound, restore";
        return 0;
    }
    if (capabilities) {
        auto *editor = root->findChild<QQuickItem *>("editor");
        CHECK(editor && editor->setProperty("text", "saved input"));
        CHECK(view.transientParent() == &owner && VisibleCommands(lights) == 1);
        CHECK(Click(lights->childItems().at(0)) && root->property("command").toInt() == 0);
        const auto single = lights->width();
        int restored = 0;
        QObject observer;
        QObject::connect(group, &QQuickItem::visibleChanged, &observer, [&] { ++restored; });
        QObject::connect(group, &QQuickItem::enabledChanged, &observer, [&] { ++restored; });
        minimize->setParentItem(group);
        settle();
        CHECK(row->childItems().front() == lights && leadingKeys(lights, 3) && lights->width() > single);
        CHECK(Click(lights->childItems().at(1)) && root->property("command").toInt() == 1);
        minimize->setParentItem(nullptr);
        maximize->setParentItem(group);
        root->setProperty("mirror", true);
        settle();
        CHECK(row->childItems().back() == lights && leadingKeys(lights, 5) && lights->x() == 0);
        CHECK(Click(lights->childItems().at(2)) && root->property("command").toInt() == 2);
        const auto normal = maximize->property("action");
        CHECK(maximize->setProperty("action", root->property("alternate")));
        settle();
        CHECK(Click(lights->childItems().at(2)) && root->property("command").toInt() == 3);
        minimize->setParentItem(group);
        settle();
        CHECK(row->childItems().back() == lights && leadingKeys(lights, 7) && !restored);
        CHECK(Click(menu) && root->property("menus").toInt() == 1);
        auto *alternate = root->property("alternate").value<QObject *>();
        CHECK(alternate && alternate->setProperty("checkable", true));
        settle();
        CHECK(group->isVisible() && group->isEnabled() && group->parentItem() == row);
        CHECK(alternate->setProperty("checkable", false));
        settle();
        CHECK(!group->isVisible() && !group->isEnabled());
        maximize->setObjectName("closeButton");
        settle();
        CHECK(group->isVisible() && group->isEnabled());
        maximize->setObjectName("maximizeButton");
        settle();
        CHECK(!group->isVisible() && !group->isEnabled());
        CHECK(maximize->setProperty("action", close->property("action")));
        settle();
        CHECK(group->isVisible() && group->isEnabled());
        CHECK(maximize->setProperty("action", normal));
        settle();
        lights = row->childItems().back();
        CHECK(lights->objectName() == "macdowsTitleLights" && VisibleCommands(lights) == 7);
        delete maximize;
        settle();
        CHECK(row->childItems().back() == lights && VisibleCommands(lights) == 3 && lights->x() == 0);
        group->setObjectName("pageActions");
        settle();
        CHECK(group->parentItem() == row && group->isVisible() && group->isEnabled());
        group->setObjectName("PART_CaptionButtons");
        settle();
        CHECK(!group->isVisible() && !group->isEnabled());
        row->setObjectName("pageTools");
        settle();
        CHECK(group->isVisible() && group->isEnabled());
        row->setObjectName("PART_TitleBar");
        settle();
        CHECK(!group->isVisible() && !group->isEnabled());
        row->setX(72);
        settle();
        CHECK(group->parentItem() == row && group->isVisible() && group->isEnabled());
        row->setX(0);
        settle();
        lights = row->childItems().back();
        CHECK(lights->objectName() == "macdowsTitleLights" && VisibleCommands(lights) == 3 && lights->x() == 0);
        CHECK(editor->property("text") == "saved input" && editor->isEnabled() && menu->isEnabled());
        CHECK(SendMessageW(ctx.window, styler::DetachMessage(), reinterpret_cast<WPARAM>(ctx.owner), 0) ==
              styler::Acknowledged);
        CHECK(group->parentItem() == row && group->isVisible() && group->isEnabled());
        CHECK(close->isEnabled() && minimize->isEnabled() && group->childItems().size() == 2);
        qInfo()
            << "Quick owned title passed: close, min/close, max/close, all, live action, mirror, no original rebound,"
               " duplicate roles/actions, checkable, deletion, names, offset, menu, editor, restore";
        return 0;
    }
    for (int index = 0; index < 3; ++index) {
        CHECK(index == 1 ? AccessiblePress(lights->childItems().at(index)) : Click(lights->childItems().at(index)));
        CHECK(root->property("command").toInt() == index);
    }
    root->setProperty("available", false);
    CHECK(!lights->childItems().front()->isEnabled());
    CHECK(Click(menu) && root->property("menus").toInt() == 1);
    root->setProperty("mirror", true);
    settle();
    CHECK(row->childItems().back() == lights && lights->x() == 0 && lights->childItems().front()->x() == 8);
    row->setProperty("layoutDirection", Qt::RightToLeft);
    settle();
    CHECK(row->childItems().front() == lights && lights->x() == 0);
    menu->stackBefore(lights);
    settle();
    CHECK(row->childItems().front() == lights && menu->isEnabled());
    group->setVisible(true);
    group->setEnabled(true);
    settle();
    CHECK(!group->isVisible() && !group->isEnabled());
    QQuickItem extra;
    extra.setParentItem(group);
    settle();
    CHECK(group->isVisible() && group->isEnabled() && row->childItems().size() == 3);
    extra.setParentItem(nullptr);
    settle();
    CHECK(!group->isVisible() && !group->isEnabled() && row->childItems().size() == 4);
    root->setProperty("centred", true);
    settle();
    CHECK(group->isVisible() && group->isEnabled() && row->childItems().size() == 3);
    root->setProperty("centred", false);
    settle();
    CHECK(!group->isVisible() && !group->isEnabled() && row->childItems().size() == 4);
    root->setProperty("hostEnabled", false);
    root->setProperty("command", -1);
    CHECK(Click(row->childItems().front()->childItems().at(1)));
    CHECK(root->property("command").toInt() == -1);
    CHECK(SendMessageW(ctx.window, styler::DetachMessage(), reinterpret_cast<WPARAM>(ctx.owner), 0) ==
          styler::Acknowledged);
    CHECK(group->isVisible() && !group->isEnabled() && row->childItems().size() == 3);
    root->setProperty("hostEnabled", true);
    CHECK(group->isEnabled() && root->findChild<QQuickItem *>("editor")->property("text") == "Keep me");
    QQuickItem unrelated;
    unrelated.setParentItem(group);
    CHECK(probe(&ctx) == ERROR_NOT_SUPPORTED && group->isVisible() && group->isEnabled());
    qInfo() << "Quick RowLayout: owned title, actions, mirror, reorder, restoration and ambiguous group passed";
    return 0;
}
