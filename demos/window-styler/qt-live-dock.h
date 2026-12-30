#pragma once

// Only built with WidgetsPrivate. The public setter hides a visible
// tool even when the platform window can
// keep its native resize border and system menu in place.
#include <QtWidgets/private/qdockwidget_p.h>
#include <QtWidgets/private/qmainwindowlayout_p.h>
#include <commctrl.h>
#include <QTimer>
#include <QProxyStyle>
#include <QStyleFactory>
#include <typeinfo>
#include "qt-title-leases.h"
#include "native-dwm-caption.h"

namespace macdows {
// A single-line tool has the same minimum and maximum height. Restoring
// those limits before Qt receives the nonclient size change makes Windows
// grow the outer frame a second time. Let the original layout consume the
// returned space as a size hint. It still places every widget itself.
class CompactDockRow final : public QWidget {
    QPointer<QDockWidget> panel;
    int allowance{};
    QSize hint(QSize natural) const {
        if (!allowance || !panel || !panel->isFloating() || parentWidget() != panel ||
            panel->windowFlags().testFlag(Qt::FramelessWindowHint) ||
            panel->features().testFlag(QDockWidget::DockWidgetVerticalTitleBar))
            return natural;
        const int border = panel->style()->pixelMetric(QStyle::PM_DockWidgetFrameWidth, nullptr, panel);
        natural.setHeight(qMax(natural.height(), allowance - 2 * border));
        return natural;
    }

  public:
    explicit CompactDockRow(QDockWidget *dock) : QWidget(dock), panel(dock) {}
    QSize sizeHint() const override {
        return hint(QWidget::sizeHint());
    }
    QSize minimumSizeHint() const override {
        return hint(QWidget::minimumSizeHint());
    }
    void receivedSpace(int increase) {
        allowance = increase;
        updateGeometry();
    }
};

// Short-lived per-transition filter. In particular, the adapter may already
// have returned its slot when the host receives the restoring resize.
class DockSizeHandoff final : public QObject {
    QPointer<QDockWidget> panel;
    QPointer<CompactDockRow> row;
    QPointer<QLayout> slot;
    const int before;
    const bool holdPaint;
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
    const bool managedWidth;
#endif
    void finish() {
        if (!panel)
            return;
        auto dock = panel;
        panel = nullptr;
        dock->removeEventFilter(this);
        deleteLater();
        const auto resume = holdPaint;
        restoreLimits(dock);
        if (resume && dock && !dock->updatesEnabled())
            dock->setUpdatesEnabled(true);
    }
    void restoreLimits(QDockWidget *dock) {
        if (!slot || dock->layout() != slot)
            return;
        if (row && dock->titleBarWidget() == row && dock->isFloating())
            row->receivedSpace(dock->height() - before);
        if (!slot)
            return;
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
        // Preserve a new host constraint on either axis during the transition.
        if (managedWidth && slot->horizontalSizeConstraint() == QLayout::SetNoConstraint)
            slot->setHorizontalSizeConstraint(QLayout::SetMinAndMaxSize);
        if (slot && slot->verticalSizeConstraint() == QLayout::SetNoConstraint)
            slot->setVerticalSizeConstraint(QLayout::SetMinAndMaxSize);
#else
        if (slot->sizeConstraint() == QLayout::SetNoConstraint)
            slot->setSizeConstraint(QLayout::SetMinAndMaxSize);
#endif
    }
    bool eventFilter(QObject *object, QEvent *event) override {
        if (panel && object == panel &&
            ((event->type() == QEvent::Resize && panel->height() != before) || event->type() == QEvent::Hide ||
             event->type() == QEvent::ParentAboutToChange))
            finish();
        return false;
    }

  public:
    void cancel() {
        finish();
    }
    static bool managedLimits(QLayout *layout) {
        if (!layout || !layout->isEnabled())
            return false;
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
        return layout->horizontalSizeConstraint() == QLayout::SetMinAndMaxSize &&
               layout->verticalSizeConstraint() == QLayout::SetMinAndMaxSize;
#else
        return layout->sizeConstraint() == QLayout::SetMinAndMaxSize;
#endif
    }
    DockSizeHandoff(QDockWidget *dock, CompactDockRow *header)
        : QObject(dock->layout()), panel(dock), row(header), slot(dock->layout()), before(dock->height()),
          holdPaint(header && dock->updatesEnabled())
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
          ,
          managedWidth(managedLimits(dock->layout()))
#endif
    {
        dock->installEventFilter(this);
        // Keep Qt's previous backing store until both title and body fit.
        // A queued paint can otherwise run before the platform resize.
        if (holdPaint)
            dock->setUpdatesEnabled(false);
        slot->setSizeConstraint(QLayout::SetNoConstraint);
        // Even a coalesced resize or an immediate undo must return the policy.
        QTimer::singleShot(100, this, &DockSizeHandoff::finish);
    }
};

// The OS already supplies the side frame of a live, resizable tool.
// A second Qt frame would enlarge a fixed-width body when the title enters.
class DockFrameStyle final : public QProxyStyle {
  public:
    explicit DockFrameStyle(QStyle *base) : QProxyStyle(base) {}
    QPointer<QStyle> wrapper;
    using QProxyStyle::polish;
    void polish(QWidget *widget) override {
        // Qt may wrap our style when the host applies a sheet at runtime.
        if (widget && widget == parent() && widget->style() != this && widget->style()->inherits("QStyleSheetStyle"))
            wrapper = widget->style();
        QProxyStyle::polish(widget);
    }
    bool event(QEvent *event) override {
        // Do not forward our own deletion to the borrowed style's copy.
        if (event->type() == QEvent::DeferredDelete)
            return QObject::event(event);
        return QProxyStyle::event(event);
    }
    int pixelMetric(PixelMetric metric, const QStyleOption *option, const QWidget *widget) const override {
        if (metric == PM_DockWidgetFrameWidth)
            return 0;
        return QProxyStyle::pixelMetric(metric, option, widget);
    }
};

class LiveDockCaption {
    using Lease = styler::QtTitleLease<LiveDockCaption>;
    Lease lease;
    HWND window{};
    bool compact{}, mounted{};
    styler::DwmCaption border;
    QPointer<DockFrameStyle> frameStyle;
    QPointer<QDockWidget> styled;
    QPointer<QStyle> sourceStyle;
    bool localStyle{};
    void releaseStyle() {
        auto previous = frameStyle;
        auto dock = styled;
        frameStyle = nullptr;
        QPointer<QStyle> restore = localStyle ? sourceStyle.data() : nullptr;
        localStyle = false;
        sourceStyle = nullptr;
        styled = nullptr;
        // A host-supplied style installed in the meantime owns the panel.
        if (previous && dock && dock->inherits("QDockWidget") &&
            (dock->style() == previous || dock->style() == previous->wrapper))
            dock->setStyle(restore.data());
        if (previous && previous->wrapper)
            QObject::connect(previous->wrapper, &QObject::destroyed, previous, &QObject::deleteLater);
        else if (previous)
            previous->deleteLater();
    }
    static bool plainStyle(QDockWidget *dock) {
        return !dock->style()->inherits("QProxyStyle") && !dock->style()->inherits("QStyleSheetStyle") &&
               (dock->testAttribute(Qt::WA_SetStyle) || dock->style() == QApplication::style()) &&
               dock->styleSheet().isEmpty() && qApp->styleSheet().isEmpty();
    }
    static bool lockedWidth(QDockWidget *dock) {
        auto *body = dock->widget();
        return body && body->isVisible() && body->width() == body->minimumWidth() &&
               body->width() == body->maximumWidth() && dock->width() == body->width() &&
               dock->minimumWidth() == dock->width() && dock->maximumWidth() == dock->width() && plainStyle(dock) &&
               DockSizeHandoff::managedLimits(dock->layout());
    }
    bool keepNativeBorder(QDockWidget *dock) {
        // Clone only a factory style. Never transfer ownership of the host's
        // style to QProxyStyle, even when several panels share it.
        const bool install = !frameStyle || dock->style() != frameStyle;
        if (install)
            localStyle = dock->testAttribute(Qt::WA_SetStyle);
        auto *source = localStyle ? dock->style() : QApplication::style();
        if (!source || source->proxy() != source || !qApp->styleSheet().isEmpty())
            return false;
#if QT_VERSION < QT_VERSION_CHECK(6, 1, 0)
        auto *base = QStyleFactory::create(source->objectName());
#else
        auto *base = QStyleFactory::create(source->name());
#endif
        if (!base || typeid(*base) != typeid(*source)) {
            delete base;
            return false;
        }
        sourceStyle = source;
        if (frameStyle) {
            frameStyle->setBaseStyle(base);
        } else {
            styled = dock;
            frameStyle = new DockFrameStyle(base);
            frameStyle->setParent(dock);
        }
        if (install && styled && frameStyle)
            styled->setStyle(frameStyle);
        if (!styled || !frameStyle || styled->style() != frameStyle)
            return false;
        styled->updateGeometry();
        if (styled)
            styled->update();
        return styled && frameStyle && styled->style() == frameStyle;
    }
    QPointer<DockSizeHandoff> entering;
    QPointer<QDockWidget> panel;
    QPointer<QWidget> title;
    QPointer<QDockWidgetLayout> layout;

    bool nativeTool() const {
        return window && panel && layout && panel->inherits("QDockWidget") && panel->layout() == layout &&
               panel->internalWinId() == WId(window) && panel->isFloating() &&
               !panel->windowFlags().testFlag(Qt::FramelessWindowHint);
    }
    bool current() const {
        return title && nativeTool() && panel->titleBarWidget() == title;
    }
    UINT_PTR key() const {
        return reinterpret_cast<UINT_PTR>(this);
    }
    static LRESULT CALLBACK frame(HWND w, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR ref) {
        auto *self = reinterpret_cast<LiveDockCaption *>(ref);
        if (msg == WM_NCDESTROY) {
            if (Lease::Find(w) == self) {
                self->border.Forget(w);
                self->forget();
            }
        } else if (self->mounted && styler::DwmCaption::RefreshMessage(msg)) {
            const auto result = DefSubclassProc(w, msg, wp, lp);
            if (Lease::Find(w) == self && self->mounted && self->current())
                self->border.Refresh(w, true);
            return result;
        } else if (msg == WM_NCHITTEST && (self->compact || self->mounted)) {
            const auto hit = DefSubclassProc(w, msg, wp, lp);
            // Very short native frames can classify the entire side as a
            // corner. Only horizontal sizing exists on a fixed-height tool.
            if (Lease::Find(w) != self || !self->current())
                return hit;
            if (self->mounted && styler::DwmCaption::RetiredHit(w, wp, lp, hit))
                return HTCAPTION;
            if (self->compact && self->panel->minimumHeight() == self->panel->maximumHeight()) {
                if (hit == HTTOPLEFT || hit == HTBOTTOMLEFT)
                    return HTLEFT;
                if (hit == HTTOPRIGHT || hit == HTBOTTOMRIGHT)
                    return HTRIGHT;
            }
            return hit;
        } else if (msg == WM_STYLECHANGING && wp == WPARAM(GWL_STYLE) && lp) {
            auto result = DefSubclassProc(w, msg, wp, lp);
            if (Lease::Find(w) == self && self->current()) {
                auto &next = reinterpret_cast<STYLESTRUCT *>(lp)->styleNew;
                if (!(next & WS_CHILD) && (next & WS_CAPTION) == WS_CAPTION)
                    next &= ~DWORD(self->frameStyle ? WS_DLGFRAME : WS_CAPTION);
            }
            return result;
        }
        LRESULT reply{};
        if (self->mounted && styler::caption_input::RetiredMessage(w, msg, wp, lp, reply))
            return reply;
        return DefSubclassProc(w, msg, wp, lp);
    }
    bool commit(HWND w, bool hide) {
        if (!applyFrame(w, hide))
            return false;
        if (hide) {
            if (Lease::Find(w) != this || !current())
                return false;
            mounted = true;
            border.Update(w, true);
        }
        return true;
    }
    bool applyFrame(HWND w, bool hide) {
        const LONG style = GetWindowLongW(w, GWL_STYLE);
        if (!style || (style & WS_CHILD))
            return false;
        // For host-controlled widths keep the native side border. Removing
        // WS_DLGFRAME alone retires the caption without widening the client.
        const LONG next = hide ? style & ~(frameStyle ? WS_DLGFRAME : WS_CAPTION) : style | WS_CAPTION;
        if (style == next)
            return true;
        if (!SetWindowLongW(w, GWL_STYLE, next))
            return false;
        // Re-evaluate only the original nonclient frame. The dock layout
        // owns all title geometry. Never move, resize or activate the tool.
        return SetWindowPos(w, nullptr, 0, 0, 0, 0,
                            SWP_FRAMECHANGED | SWP_NOSIZE | SWP_NOMOVE | SWP_NOZORDER | SWP_NOOWNERZORDER |
                                SWP_NOACTIVATE) &&
               ((GetWindowLongW(w, GWL_STYLE) & WS_CAPTION) == (next & WS_CAPTION));
    }
    void forget() {
        lease.Clear();
        mounted = false;
        if (window) {
            RemoveWindowSubclass(window, frame, key());
            border.Update(window, false);
        }
        border = {};
        window = nullptr;
        title = nullptr;
        panel = nullptr;
        layout = nullptr;
    }

  public:
    ~LiveDockCaption() {
        forget();
        releaseStyle();
    }
    HWND handle() const {
        return current() ? window : nullptr;
    }
    // Qt 6.10 allows the host to constrain the width independently while
    // QDockWidgetLayout continues to manage the editor's height.
    static bool panelWidthLimit(QDockWidget *dock) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
        auto *slot = dock->layout();
        auto *body = dock->widget();
        return slot && slot->isEnabled() && body && body->isVisible() &&
               slot->horizontalSizeConstraint() == QLayout::SetNoConstraint &&
               slot->verticalSizeConstraint() == QLayout::SetMinAndMaxSize &&
               dock->minimumWidth() >= qMax(body->minimumSizeHint().width(), body->minimumWidth()) &&
               dock->minimumWidth() < dock->width() && dock->width() <= dock->maximumWidth() &&
               dock->maximumWidth() < QLAYOUTSIZE_MAX && dock->maximumWidth() < body->maximumWidth() &&
               (body->sizePolicy().horizontalPolicy() & QSizePolicy::GrowFlag) &&
               (body->sizePolicy().horizontalPolicy() & QSizePolicy::ShrinkFlag);
#else
        Q_UNUSED(dock);
        return false;
#endif
    }
    static bool singleLine(QDockWidget *dock) {
        auto *body = dock->widget();
        return body && body->isVisible() && body->sizePolicy().verticalPolicy() == QSizePolicy::Fixed &&
               (DockSizeHandoff::managedLimits(dock->layout()) || panelWidthLimit(dock)) &&
               dock->height() == dock->minimumHeight() && dock->height() == dock->maximumHeight() &&
               dock->height() == body->sizeHint().height() && body->height() == dock->height() &&
               !dock->features().testFlag(QDockWidget::DockWidgetVerticalTitleBar);
    }
    static bool expandableWidth(QDockWidget *dock) {
        if (dock->maximumWidth() >= QLAYOUTSIZE_MAX)
            return true;
        if (panelWidthLimit(dock))
            return plainStyle(dock);
        // Only the original layout can translate a content width limit
        // into a new outer limit once the native decoration changes.
        // Fixed bodies instead keep the native border and their own width.
        auto *body = dock->widget();
        return body && DockSizeHandoff::managedLimits(dock->layout()) && dock->minimumWidth() < dock->width() &&
               dock->width() <= dock->maximumWidth() && body->maximumWidth() == dock->maximumWidth() &&
               body->minimumWidth() < body->width() &&
               (body->sizePolicy().horizontalPolicy() & QSizePolicy::GrowFlag) &&
               (body->sizePolicy().horizontalPolicy() & QSizePolicy::ShrinkFlag);
    }
    static bool acceptsSize(QDockWidget *dock) {
        auto *body = dock->widget();
        return body && (expandableWidth(dock) || lockedWidth(dock)) &&
               ((dock->maximumHeight() >= QLAYOUTSIZE_MAX &&
                 body->sizePolicy().verticalPolicy() != QSizePolicy::Fixed) ||
                singleLine(dock));
    }
    // During QMainWindow::restoreState Qt shows a saved floating panel
    // before appending its new layout item. Verify the very same widget in
    // Qt's previous tree, never just its name or QObject parent. Only read
    // this private structure with an exact match to the compiled toolkit.
    static bool restoringSlot(QMainWindow *owner, QDockWidget *dock) {
        if (owner->isVisible() || !dock->isFloating() || !dock->isVisible() || dock->parentWidget() != owner ||
            qstrcmp(qVersion(), QT_VERSION_STR) || !owner->layout() || !owner->layout()->inherits("QMainWindowLayout"))
            return false;
        const auto w = reinterpret_cast<HWND>(dock->internalWinId());
        const auto host = reinterpret_cast<HWND>(owner->internalWinId());
        if (!host || !w || GetWindow(w, GW_OWNER) != host || IsWindowVisible(w) || IsWindowVisible(host))
            return false;
        const auto &state = static_cast<const QMainWindowLayout *>(owner->layout())->savedState;
        if (state.mainWindow != owner || state.dockAreaLayout.mainWindow != owner)
            return false;
        const auto contains = [dock](const auto &self, const QDockAreaLayoutInfo &info) -> bool {
            for (const auto &item : info.item_list) {
                if (item.widgetItem && item.widgetItem->widget() == dock)
                    return true;
                if (item.subinfo && self(self, *item.subinfo))
                    return true;
            }
            return false;
        };
        for (const auto &area : state.dockAreaLayout.docks)
            if (contains(contains, area))
                return true;
        return false;
    }
    static bool nativeFrame(QDockWidget *dock) {
        auto w = reinterpret_cast<HWND>(dock->internalWinId());
        constexpr DWORD required = WS_CAPTION | WS_SYSMENU | WS_THICKFRAME;
        constexpr DWORD reject = WS_CHILD | WS_MINIMIZEBOX | WS_MAXIMIZEBOX;
        if (!w || GetWindowThreadProcessId(w, nullptr) != GetCurrentThreadId() ||
            (GetWindowLongW(w, GWL_STYLE) & (required | reject)) != required ||
            !(GetWindowLongW(w, GWL_EXSTYLE) & WS_EX_TOOLWINDOW))
            return false;
        if (IsWindowVisible(w))
            return true;
        // QWidget::show has run but the native show has not committed yet.
        // Only accept a real owned surface, never an unrelated hidden HWND.
        auto *owner = qobject_cast<QMainWindow *>(dock->parentWidget());
        return dock->isVisible() && owner && owner->internalWinId() &&
               GetWindow(w, GW_OWNER) == reinterpret_cast<HWND>(owner->internalWinId()) &&
               (owner->dockWidgetArea(dock) != Qt::NoDockWidgetArea || restoringSlot(owner, dock));
    }
    static bool eligible(QDockWidget *dock) {
        if (!dock || !dock->isVisible() || !dock->isFloating() || dock->isMinimized() || dock->isMaximized() ||
            dock->isFullScreen() || !dock->widget() || dock->titleBarWidget() || !dock->isEnabled() ||
            !dock->updatesEnabled() || !dock->windowHandle() || !childTitleVersion() ||
            QGuiApplication::platformName() != QStringLiteral("windows") ||
            QGuiApplication::mouseButtons() != Qt::NoButton || GetCapture() || !acceptsSize(dock))
            return false;
        auto *roles = qobject_cast<QDockWidgetLayout *>(dock->layout());
        return roles && roles->nativeWindowDeco() && nativeFrame(dock);
    }
    bool bind(QDockWidget *dock, QWidget *row, QAbstractButton *close, QAbstractButton *toggle, bool existing) {
        auto *original = qobject_cast<QDockWidgetLayout *>(dock->layout());
        if (window || !original || original->widgetForRole(QDockWidgetLayout::TitleBar) != (existing ? row : nullptr) ||
            original->widgetForRole(QDockWidgetLayout::CloseButton) != close ||
            original->widgetForRole(QDockWidgetLayout::FloatButton) != toggle ||
            original->widgetForRole(QDockWidgetLayout::Content) != dock->widget())
            return false;
        window = reinterpret_cast<HWND>(dock->internalWinId());
        lease.Link(window, this);
        panel = dock;
        layout = original;
        title = row;
        if (!SetWindowSubclass(window, frame, key(), key())) {
            forget();
            return false;
        }
        return true;
    }
    // Closing a floating QWidget can destroy only its HWND. A later
    // toggleViewAction reuses the same layout, controls and body.
    bool reopen(QDockWidget *dock, QWidget *row, QAbstractButton *close, QAbstractButton *toggle) {
        if (!nativeFrame(dock) || !bind(dock, row, close, toggle, true))
            return false;
        return current() && !layout->nativeWindowDeco() && commit(window, true) && current();
    }
    bool mount(QDockWidget *dock, QWidget *row, QAbstractButton *close, QAbstractButton *toggle,
               CompactDockRow *fixed) {
        if (!eligible(dock) || (fixed != nullptr) != singleLine(dock) || !bind(dock, row, close, toggle, false))
            return false;
        compact = fixed != nullptr;
        if ((lockedWidth(dock) || panelWidthLimit(dock)) &&
            (row->minimumSizeHint().width() > dock->minimumWidth() || !keepNativeBorder(dock) || !nativeTool()))
            return false;
        if (compact)
            entering = new DockSizeHandoff(dock, fixed);
        layout->setWidgetForRole(QDockWidgetLayout::TitleBar, row);
        if (!current())
            return false;
        title->show();
        if (!current() || !title->isVisible() || layout->nativeWindowDeco() || !commit(window, true) || !current())
            return false;
        layout->invalidate();
        panel->updateGeometry();
        return current();
    }
    bool refresh() {
        if (window && !current())
            release();
        if (styled && !styled->isFloating())
            releaseStyle();
        if (!styled)
            return true;
        if (!frameStyle)
            return false;
        // setStyle() on a live panel replaces the proxy. Rebase it on the
        // new host choice without returning the caption or recreating the row.
        if (styled->style() != frameStyle)
            return plainStyle(styled) && keepNativeBorder(styled);
        if (localStyle)
            return !sourceStyle.isNull();
        return sourceStyle == QApplication::style() || keepNativeBorder(styled);
    }
    bool release() {
        if (!window) {
            releaseStyle();
            return false;
        }
        const bool ours = current();
        auto pending = entering;
        entering = nullptr;
        // The host may remove or delete our row before the next layout
        // event. An empty native slot must regain its nonclient caption.
        // A new host title or a redocked tool now owns its own decoration.
        if (!ours && (!nativeTool() || panel->titleBarWidget())) {
            forget();
            releaseStyle();
            if (pending)
                pending->cancel();
            return false;
        }
        const auto old = window;
        const auto owner = panel;
        const auto slot = layout;
        const auto row = title;
        forget();
        // At a width ceiling the restored native client can lose a logical
        // pixel. Enforcing the smaller width before the native resize also
        // reapplies the still-expanded height, growing the outer frame.
        if ((compact || owner->maximumWidth() < QLAYOUTSIZE_MAX) &&
            (DockSizeHandoff::managedLimits(slot) || panelWidthLimit(owner)))
            new DockSizeHandoff(owner, nullptr);
        if (ours)
            slot->removeWidget(row);
        releaseStyle();
        if (owner && owner->internalWinId() == WId(old) && owner->isFloating() &&
            !owner->windowFlags().testFlag(Qt::FramelessWindowHint) && slot && owner->layout() == slot &&
            !owner->titleBarWidget()) {
            commit(old, false);
            if (owner)
                owner->updateGeometry();
        }
        // A same-turn undo can coalesce the two platform resizes.
        if (pending)
            pending->cancel();
        return true;
    }
};
} // namespace macdows
