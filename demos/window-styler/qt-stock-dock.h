#pragma once

#include "qt-title-light.h"
#include <QApplication>
#include <QDockWidget>
#include <QHBoxLayout>
#include <QLabel>
#include <QMainWindow>
#include <QPointer>
#include <QScopedValueRollback>
#include <QStyle>
#include <QStyleOptionDockWidget>
#include <QToolButton>
#ifdef Q_OS_WIN
#include <QtCore/qt_windows.h>
#endif

namespace macdows {
inline bool childTitleVersion() {
    if (!qstrcmp(qVersion(), QT_VERSION_STR))
        return true;
#if defined(STYLER_QT_HOST_PLUGIN) && !defined(STYLER_QT_LIVE_DOCK) && defined(_MSC_VER) &&                            \
    QT_VERSION == QT_VERSION_CHECK(6, 4, 1)
    // The generic plugin uses the public Qt Widgets ABI only. Never opt
    // a live dock or a private-layout adapter into a different Qt minor.
    return !qstrcmp(qVersion(), "6.8.7");
#elif QT_VERSION == QT_VERSION_CHECK(5, 15, 2)
    // The Widgets registry also ships this tested patch on the 5.15 ABI.
    return !qstrcmp(qVersion(), "5.15.19");
#else
    return false;
#endif
}
} // namespace macdows

#ifdef STYLER_QT_LIVE_DOCK
#include "qt-live-dock.h"
#endif

namespace macdows {
// Install in the stock dock title slot. Only a supported native tool can
// change its visible frame in place. Otherwise wait for a hide or redock.
class StockDockTitle final : public QObject {
    // Keep the toolkit's vertical text painting inside the label slot.
    // Button placement always belongs to the panel's original layout.
    class Caption final : public QLabel {
        QPointer<QDockWidget> panel;
        bool vertical{};

      public:
        Caption(QDockWidget *dock, QWidget *parent) : QLabel(parent), panel(dock) {
            setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
            setTextFormat(Qt::PlainText);
            setAttribute(Qt::WA_TransparentForMouseEvents);
        }
        void orient(bool upright) {
            if (vertical == upright)
                return;
            vertical = upright;
            if (vertical)
                setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Ignored);
            else
                setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
            updateGeometry();
            update();
        }
        QSize sizeHint() const override {
            auto size = QLabel::sizeHint();
            return vertical ? size.transposed() : size;
        }
        QSize minimumSizeHint() const override {
            auto size = QLabel::minimumSizeHint();
            return vertical ? size.transposed() : size;
        }
        void paintEvent(QPaintEvent *event) override {
            if (!vertical || !panel)
                return QLabel::paintEvent(event);
            QStyleOptionDockWidget option;
            option.initFrom(this);
            option.verticalTitleBar = true;
            option.title = text();
            option.movable = panel->features().testFlag(QDockWidget::DockWidgetMovable);
            option.closable = option.floatable = false;
            QPainter painter(this);
            style()->drawControl(QStyle::CE_DockWidgetTitle, &option, &painter, panel);
        }
    };
    QPointer<QDockWidget> dock;
    QPointer<QtTitleUpdates> session;
    // QWidget deletes its layout before clearing guarded widget pointers.
    // No Qt dock title accessor is valid after that point.
    QPointer<QLayout> dockLayout;
    QPointer<QAbstractButton> closeKey, floatKey;
    QPointer<QWidget> row, owner;
    QPointer<Caption> caption;
    QPointer<QBoxLayout> line;
    QPointer<QtTitleLight> red;
    QPointer<QToolButton> toggle;
    bool busy{}, queued{}, retiredClose{}, toggleArmed{};

    bool live() const {
        return dockLayout && dock && dock->layout() == dockLayout && dockLayout->inherits("QDockWidgetLayout") &&
               dock->inherits("QDockWidget");
    }
    bool feature(QDockWidget::DockWidgetFeature f) const {
        return dock && dock->features().testFlag(f);
    }
    QAbstractButton *original(const char *role) const {
        const auto items = dock->findChildren<QAbstractButton *>(QString::fromLatin1(role), Qt::FindDirectChildrenOnly);
        if (items.size() != 1 || !items.front()->inherits("QDockWidgetTitleButton") ||
            dock->layout()->indexOf(items.front()) < 0)
            return nullptr;
        return items.front();
    }
    bool sameRow() const {
        return live() && row && red && caption && toggle && closeKey && floatKey && dock->titleBarWidget() == row &&
               row->parentWidget() == dock && line && row->layout() == line && red->parentWidget() == row &&
               caption->parentWidget() == row && toggle->parentWidget() == row && closeKey->parentWidget() == dock &&
               floatKey->parentWidget() == dock;
    }
    QBoxLayout::Direction direction() const {
        if (feature(QDockWidget::DockWidgetVerticalTitleBar))
            return QBoxLayout::TopToBottom;
        return row->isRightToLeft() ? QBoxLayout::RightToLeft : QBoxLayout::LeftToRight;
    }
    bool owns() const {
        return sameRow() && line->direction() == direction() && line->indexOf(red) == 0 && line->indexOf(caption) > 0 &&
               line->indexOf(toggle) > 0;
    }
    // An application can extend the published row. Move only our own light
    // and put back missing adapter items without disturbing its controls.
    void repairRow() {
        if (!sameRow() || owns())
            return;
        cancel();
        const auto index = line->indexOf(red);
        if (index > 0)
            line->insertItem(0, line->takeAt(index));
        else if (index < 0)
            line->insertWidget(0, red);
        if (line->indexOf(caption) < 0) {
            const int before = line->indexOf(toggle);
            line->insertWidget(before, caption, 1);
        }
        if (line->indexOf(toggle) < 0)
            line->addWidget(toggle);
        orient();
    }
    void orient() {
        const bool vertical = feature(QDockWidget::DockWidgetVerticalTitleBar);
        const QMargins padding(vertical ? 0 : QtTitleLight::Leading, 0, 0, 0);
        if (line->contentsMargins() != padding)
            line->setContentsMargins(padding);
        if (line->direction() != direction()) {
            line->setDirection(direction());
            row->updateGeometry();
        }
        const auto alignment = vertical ? (Qt::AlignAbsolute | Qt::AlignLeft) : Qt::Alignment{};
        if (auto *item = line->itemAt(0); item && item->widget() == red && item->alignment() != alignment)
            line->setAlignment(red, alignment);
        caption->orient(vertical);
    }
    bool ready(QAbstractButton *button) const {
        return !busy && attached() && button && button->isVisible() && button->isEnabled() &&
               QtTitleLight::inputAllowed(button);
    }
    void watchOwner() {
        QWidget *host = dock->window();
        if (host == dock)
            host = nullptr;
        if (host == owner)
            return;
        if (owner)
            owner->removeEventFilter(this);
        owner = host;
        if (owner)
            owner->installEventFilter(this);
    }
    void cancelToggle() {
        toggleArmed = false;
        if (toggle)
            toggle->setDown(false);
    }
    void cancel() {
        if (red)
            red->cancelPress();
        cancelToggle();
    }
    // Qt removes the native tool's system menu when it hands the title
    // slot to a widget. Keep keyboard commands without adding a caption.
#ifdef Q_OS_WIN
#ifdef STYLER_QT_LIVE_DOCK
    LiveDockCaption liveCaption;
    bool waitingForSize{}, nativeRow{};
#endif
    HWND addedMenu{};
    HWND toolHandle() const {
#ifdef STYLER_QT_LIVE_DOCK
        if (auto w = liveCaption.handle())
            return w;
#endif
        if (!dock || !dock->isFloating() || !dock->windowFlags().testFlag(Qt::FramelessWindowHint) ||
            QGuiApplication::platformName() != QStringLiteral("windows"))
            return nullptr;
        auto hwnd = reinterpret_cast<HWND>(dock->internalWinId());
        return hwnd && GetWindowThreadProcessId(hwnd, nullptr) == GetCurrentThreadId() ? hwnd : nullptr;
    }
#endif
    void syncMenu(bool mounted) {
#ifdef Q_OS_WIN
        const auto window = toolHandle();
        if (window != addedMenu)
            addedMenu = nullptr;
        if (!window)
            return;
        const auto style = GetWindowLongPtrW(window, GWL_STYLE);
        if (!style || (style & WS_CHILD) || (style & WS_CAPTION) == WS_CAPTION)
            return;
        if (mounted && feature(QDockWidget::DockWidgetClosable)) {
            if (!(style & WS_SYSMENU) && SetWindowLongPtrW(window, GWL_STYLE, style | WS_SYSMENU))
                addedMenu = window;
        } else if (addedMenu) {
            addedMenu = nullptr;
            if (style & WS_SYSMENU)
                SetWindowLongPtrW(window, GWL_STYLE, style & ~LONG_PTR(WS_SYSMENU));
        }
#else
        Q_UNUSED(mounted)
#endif
    }
    bool canClose() const {
#ifdef Q_OS_WIN
        if (const auto w = toolHandle()) {
            const auto menu = GetSystemMenu(w, FALSE);
            const auto state = menu ? GetMenuState(menu, SC_CLOSE, MF_BYCOMMAND) : UINT(-1);
            if (state != UINT(-1) && (state & (MF_GRAYED | MF_DISABLED)))
                return false;
        }
#endif
        return feature(QDockWidget::DockWidgetClosable);
    }
    void refresh() {
        if (!row || !dock || !caption || !closeKey || !floatKey || !red || !toggle)
            return;
        orient();
        auto name = dock->windowTitle();
        name.replace("[*]", dock->isWindowModified() ? "*" : "");
        caption->setText(name);
        caption->setLayoutDirection(dock->layoutDirection());
        // Inherit the panel font and palette without creating local style overrides.
        red->setVisible(feature(QDockWidget::DockWidgetClosable));
        red->setAccessibleName(closeKey->accessibleName());
        red->setToolTip(closeKey->toolTip().isEmpty() ? closeKey->accessibleName() : closeKey->toolTip());
        toggle->setVisible(feature(QDockWidget::DockWidgetFloatable));
        toggle->setEnabled(!floatKey->testAttribute(Qt::WA_ForceDisabled));
        toggle->setAccessibleName(floatKey->accessibleName());
        toggle->setAccessibleDescription(floatKey->accessibleDescription());
        toggle->setToolTip(floatKey->toolTip().isEmpty() ? floatKey->accessibleName() : floatKey->toolTip());
        if (toggle->icon().cacheKey() != floatKey->icon().cacheKey())
            toggle->setIcon(floatKey->icon());
    }
    void returnTitleSlot() {
#ifdef STYLER_QT_LIVE_DOCK
        nativeRow = false;
        if (liveCaption.release())
            return;
#endif
        if (!row || !live() || dock->titleBarWidget() != row)
            return;
#ifdef Q_OS_WIN
        // For a visible tool setTitleBarWidget(nullptr) hides and re-shows
        // the entire panel. Remove our own layout item and update the two
        // Qt flag sets in place, leaving the existing platform window alive.
        auto *window = dock->windowHandle();
        if (toolHandle() && dock->isVisible() && window && dockLayout->indexOf(row) >= 0) {
            auto flags = dock->windowFlags();
            flags &= ~Qt::FramelessWindowHint;
            flags |= Qt::CustomizeWindowHint | Qt::WindowTitleHint;
            if (feature(QDockWidget::DockWidgetClosable))
                flags |= Qt::WindowCloseButtonHint | Qt::WindowSystemMenuHint;
            dockLayout->removeWidget(row);
            if (!live() || dock->titleBarWidget())
                return;
            dock->overrideWindowFlags(flags);
            window->setFlags(flags);
            if (live())
                dock->updateGeometry();
            return;
        }
#endif
        dock->setTitleBarWidget(nullptr);
    }
    void release() {
        QtTitleUpdates::Update operation(session);
        QScopedValueRollback<bool> guard(busy, true);
        cancel();
        syncMenu(false);
        if (closeKey) {
            closeKey->removeEventFilter(this);
            if (retiredClose)
                closeKey->setEnabled(true);
        }
        if (owner)
            owner->removeEventFilter(this);
        owner = nullptr;
        retiredClose = false;
        if (floatKey)
            floatKey->removeEventFilter(this);
        if (row)
            row->removeEventFilter(this);
        returnTitleSlot();
        if (row) {
            // Like QDockWidget::setTitleBarWidget, never destroy an
            // outgoing host's controls. Retire our own widgets only.
            const auto children = row->findChildren<QWidget *>(QString(), Qt::FindDirectChildrenOnly);
            bool extended = false;
            for (auto *child : children)
                if (child != red && child != caption && child != toggle)
                    extended = true;
            if (row->parentWidget() == dock)
                row->hide();
            if (!extended && row->parentWidget() == dock)
                row->deleteLater();
            else
                for (auto *child : children) {
                    if (child != red && child != caption && child != toggle)
                        continue;
                    child->hide();
                    child->deleteLater();
                }
        }
        row = nullptr;
        red = nullptr;
        toggle = nullptr;
        caption = nullptr;
        line = nullptr;
        closeKey = floatKey = nullptr;
    }
    void sync() {
        if (busy || !live())
            return;
        QtTitleUpdates::Update operation(session);
        QScopedValueRollback<bool> guard(busy, true);
#ifdef STYLER_QT_LIVE_DOCK
        waitingForSize = false;
        if (!liveCaption.refresh()) {
            release();
            return;
        }
#endif
        repairRow();
        if (owns()) {
            watchOwner();
            if (row->isHidden())
                row->show();
#ifdef STYLER_QT_LIVE_DOCK
            if (nativeRow && dock->isVisible() && dock->isFloating() && nativeToolFlags(dock) &&
                !liveCaption.handle() && !liveCaption.reopen(dock, row, closeKey, floatKey)) {
                release();
                return;
            }
#endif
            refresh();
            if (!closeKey->isHidden())
                closeKey->hide();
            if (closeKey->isEnabled())
                closeKey->setEnabled(false);
            if (!floatKey->isHidden())
                floatKey->hide();
            syncMenu(true);
            return;
        }
        if (row || retiredClose)
            release();
        if (!live() || dock->titleBarWidget() || !dock->layout() || !feature(QDockWidget::DockWidgetClosable))
            return;
        auto *host = qobject_cast<QMainWindow *>(dock->parentWidget());
        if (!host || !inLayout(host, dock))
            return;
        const bool floating = dock->isFloating();
        const bool inPlace = floating && dock->isVisible();
        if (floating) {
            if (!nativeToolFlags(dock))
                return;
#ifdef STYLER_QT_LIVE_DOCK
            if (inPlace && !LiveDockCaption::eligible(dock)) {
                waitingForSize = !LiveDockCaption::acceptsSize(dock);
                return;
            }
#else
            if (inPlace)
                return;
#endif
            if (!inPlace && !dock->isHidden())
                return;
        }
        auto *originalClose = original("qt_dockwidget_closebutton");
        auto *originalFloat = original("qt_dockwidget_floatbutton");
        if (!originalClose || !originalFloat || originalClose->testAttribute(Qt::WA_ForceDisabled) ||
            originalClose->isHidden() != floating ||
            originalFloat->isHidden() != (floating || !feature(QDockWidget::DockWidgetFloatable)))
            return;

        closeKey = originalClose;
        floatKey = originalFloat;
#ifdef STYLER_QT_LIVE_DOCK
        auto *fixed = inPlace && LiveDockCaption::singleLine(dock) ? new CompactDockRow(dock) : nullptr;
        row = fixed ? fixed : new QWidget(dock);
#else
        row = new QWidget(dock);
#endif
        row->setLayoutDirection(Qt::LeftToRight);
        line = new QHBoxLayout(row);
        line->setContentsMargins(0, 0, 0, 0);
        line->setSpacing(0);
        red = new QtTitleLight(row, QColor(QtTitleLight::Tints[0]), closeKey->accessibleName());
        line->addWidget(red);
        caption = new Caption(dock, row);
        line->addWidget(caption, 1);
        toggle = new QToolButton(row);
        toggle->setAutoRaise(true);
        toggle->setFocusPolicy(Qt::NoFocus);
        line->addWidget(toggle);
        connect(red, &QAbstractButton::clicked, this, [this, key = red] {
            if (key && key == red && key->takePress() && ready(key) && canClose()) {
                QtTitleUpdates::Update operation(session);
                dock->close();
            }
        });
        connect(toggle, &QAbstractButton::pressed, this, [this, key = toggle] {
            if (key && key == toggle)
                toggleArmed = ready(key);
        });
        connect(toggle, &QAbstractButton::clicked, this, [this, key = toggle] {
            if (!key || key != toggle || !toggleArmed)
                return;
            toggleArmed = false;
            if (ready(key) && floatKey->isEnabled() && feature(QDockWidget::DockWidgetFloatable)) {
                QtTitleUpdates::Update operation(session);
                floatKey->click();
            }
        });
        refresh();
        // Qt hides its title buttons as part of accepting this slot. The
        // float button remains the command target for the visible tool.
#ifdef STYLER_QT_LIVE_DOCK
        if (inPlace) {
            if (fixed)
                toggle->setMaximumHeight(toggle->iconSize().height());
            if (!liveCaption.mount(dock, row, closeKey, floatKey, fixed)) {
                release();
                return;
            }
            nativeRow = true;
        } else
#endif
            dock->setTitleBarWidget(row);
        if (!owns() || row->isHidden() || !closeKey->isHidden() || !floatKey->isHidden() ||
            (floating && !inPlace &&
             (!dock->isHidden() || !dock->isFloating() || !dock->windowFlags().testFlag(Qt::FramelessWindowHint)))) {
            release();
            return;
        }
        watchOwner();
        retiredClose = true;
        closeKey->setEnabled(false);
        closeKey->installEventFilter(this);
        floatKey->installEventFilter(this);
        row->installEventFilter(this);
        syncMenu(true);
    }
    void schedule() {
        if (queued || busy || !dock)
            return;
        queued = true;
        QMetaObject::invokeMethod(
            this,
            [this] {
                queued = false;
                sync();
            },
            Qt::QueuedConnection);
    }
    bool eventFilter(QObject *object, QEvent *event) override {
        // A release handler can change state and restore it before clicked().
        // The top-level is the host while docked and the panel while floating.
        const auto type = event->type();
        if ((type == QEvent::WindowStateChange && (object == owner || object == dock)) ||
            ((type == QEvent::Move || type == QEvent::Resize) &&
             (object == owner || object == dock || object == row))) {
            cancel();
            return false;
        }
        if (busy)
            return false;
        if (object == owner) {
            if (type == QEvent::WindowBlocked || type == QEvent::WindowDeactivate || type == QEvent::Hide)
                cancel();
            return false;
        }
        if (!live())
            return false;
        if (object == closeKey || object == floatKey) {
            if (type == QEvent::EnabledChange || type == QEvent::Show || type == QEvent::ShowToParent) {
                // Reapplying the host's button policy retires only the matching gesture.
                if (object == floatKey)
                    cancelToggle();
                else if (red)
                    red->cancelPress();
                if (sameRow())
                    sync();
                else
                    schedule();
            }
            return false;
        }
        if (type == QEvent::Hide || type == QEvent::ParentAboutToChange || type == QEvent::WindowBlocked ||
            type == QEvent::WindowDeactivate || type == QEvent::EnabledChange || type == QEvent::StyleChange)
            cancel();
        // Style engines remove temporary helper objects while polishing.
        // Only loss of an actual title component warrants a rebuild.
        if (type == QEvent::ChildRemoved) {
            // During child destruction Qt may have cleared a layout slot
            // without finishing the layout's own destructor. Recheck later.
            if (retiredClose && static_cast<QChildEvent *>(event)->child()->isWidgetType())
                schedule();
            return false;
        }
        if (object == row) {
#ifdef STYLER_QT_LIVE_DOCK
            // Explicitly styled panels do not receive the application style
            // change. The title still inherits it and can notify the owner.
            if (type == QEvent::StyleChange && nativeRow)
                schedule();
#endif
            if (type == QEvent::ChildAdded && static_cast<QChildEvent *>(event)->child()->isWidgetType())
                cancel();
            if ((type == QEvent::LayoutRequest || type == QEvent::LayoutDirectionChange) && sameRow() && !owns()) {
                // Reconcile before QWidget activates the new layout for painting.
                sync();
            } else if (type == QEvent::Hide || type == QEvent::ParentChange)
                schedule();
            return false;
        }
        switch (type) {
        case QEvent::HideToParent:
            // Let Qt finish closing/reparenting first. A same-turn reshow,
            // transferred tool or new custom title must keep its original slot.
            if (!retiredClose && dock->isFloating() && dock->isHidden() && !dock->titleBarWidget())
                schedule();
            break;
        case QEvent::WinIdChange:
            if (retiredClose && owns())
                syncMenu(true);
            break;
        case QEvent::Show:
        case QEvent::LayoutDirectionChange:
        case QEvent::WindowTitleChange:
        case QEvent::ModifiedChange:
            sync();
            break;
        case QEvent::LayoutRequest:
            // Qt posts this request after finishing setTitleBarWidget.
            // On a docked panel, reclaim an emptied slot before the original
            // title buttons are laid out and painted.
            if (!retiredClose && !dock->titleBarWidget() && !dock->isFloating())
                sync();
#ifdef STYLER_QT_LIVE_DOCK
            // The event filter runs before Qt propagates new body limits to
            // the dock. Recheck only a deferred native slot after activation.
            else if (waitingForSize && dock->isVisible() && dock->isFloating() && !dock->titleBarWidget())
                schedule();
#endif
            else if (retiredClose && (!owns() || row->isHidden()))
                schedule();
            break;
        case QEvent::StyleChange:
        case QEvent::FontChange:
        case QEvent::LanguageChange:
        case QEvent::ParentChange:
            schedule();
            break;
        default:
            break;
        }
        return false;
    }

  public:
    static bool inLayout(QMainWindow *host, QDockWidget *panel) {
        if (host->dockWidgetArea(panel) != Qt::NoDockWidgetArea)
            return true;
#ifdef STYLER_QT_LIVE_DOCK
        return LiveDockCaption::restoringSlot(host, panel);
#else
        return false;
#endif
    }
    static bool nativeToolFlags(const QDockWidget *panel) {
        constexpr auto nativeTool =
            Qt::Tool | Qt::CustomizeWindowHint | Qt::WindowTitleHint | Qt::WindowCloseButtonHint;
        // On Windows Qt can normalize CloseButtonHint to include the system menu.
        const auto flags = panel->windowFlags();
        return flags == nativeTool || flags == (nativeTool | Qt::WindowSystemMenuHint);
    }
    void cancelInput() {
        cancel();
    }
    explicit StockDockTitle(QDockWidget *panel, QtTitleUpdates *updates = nullptr) : dock(panel), session(updates) {
        if (!dock)
            return;
        dockLayout = dock->layout();
        if (!live())
            return;
        dock->installEventFilter(this);
        // Tabified docks can leave the foreground without a QWidget hide.
        // A release callback may even switch away and back before clicked().
        connect(dock, &QDockWidget::visibilityChanged, this, [this](bool visible) {
            if (!visible)
                cancel();
        });
        connect(dock, &QDockWidget::featuresChanged, this, [this] {
            cancel();
            sync();
        });
        connect(dock, &QDockWidget::topLevelChanged, this, [this] {
            cancel();
            sync();
        });
        sync();
    }
    ~StockDockTitle() override {
        if (live()) {
            dock->removeEventFilter(this);
            release();
        }
    }
    bool attached() const {
        return owns() && retiredClose && !row->isHidden() && closeKey->isHidden() && !closeKey->isEnabled() &&
               floatKey->isHidden();
    }
};
} // namespace macdows
