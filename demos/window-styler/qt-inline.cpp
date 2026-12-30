#include "adapter-owner-watch.h"
#include "win32-awt-menu.h"
#include "qt-title-leases.h"
#include "qt-mdi-session.h"
#include "adapter-api.h"
#include <commctrl.h>
#include "native-composed-frame.h"
#include "native-frame-link.h"
#include <QAbstractButton>
#include <QBoxLayout>
#include <QBackingStore>
#include <QCoreApplication>
#include <QEvent>
#include <QGridLayout>
#include <QDockWidget>
#include <QToolBar>
#include <QMainWindow>
#include <QDialog>
#include <QMouseEvent>
#include <QMenuBar>
#include <QMetaMethod>
#include <QPushButton>
#include <QToolButton>
#include <QList>
#include <QPainter>
#include <QPointer>
#include <QThread>
#include <QTabWidget>
#include <QVariant>
#include <QWidget>
#include <QWindow>
#include <algorithm>
#include <array>
#include <functional>

namespace {
constexpr UINT_PTR SubclassId = 0x4D414351;
constexpr UINT_PTR InlineKind = 1;
constexpr UINT_PTR WidgetsAdapterId =
    QT_VERSION < QT_VERSION_CHECK(6, 0, 0) ? styler::Qt5WidgetsAdapter : styler::Qt6WidgetsAdapter;
constexpr auto TitleRowName = "windowTitleBar";
constexpr auto CloseStrip = "WindowChanger.CloseStrip";
#ifdef STYLER_QT_HOST_PLUGIN
constexpr auto OptOut = "WindowChanger.OriginalTitle";
#endif
constexpr std::array Commands{SC_CLOSE, SC_MINIMIZE, SC_MAXIMIZE};
enum CaptionSlot : size_t {
    CloseSlot,
    MinimizeSlot,
    MaximizeSlot,
    RestoreSlot,
    SlotCount
};

struct TitleRow {
    QWidget *header{};
    QLayout *layout{};
    std::array<QWidget *, SlotCount> buttons{};
    bool hoverClose{};
    // The three unnamed buttons form a set. Their layout order never
    // identifies a command. Only the title's own signals supply roles.
    bool requestGroup{};
    bool clientTitle{};
    QWidget *captionGroup{};
};

constexpr std::array RequestNames{"closeRequested()", "minimizeRequested()", "maxRestoreRequested()"};

struct RequestSignals : QObject {
    static bool Connected(const QObject *sender, const QMetaMethod &signal) {
        // QObject exposes the query to subclasses. Use the actual sender,
        // without downcasting an application object or adding a connection.
        const auto query = &RequestSignals::isSignalConnected;
        return (sender->*query)(signal);
    }
    static QMetaMethod Method(QWidget *header, size_t role) {
        const auto *meta = header->metaObject();
        const int index = meta->indexOfSignal(RequestNames[role]);
        if (index < meta->methodOffset())
            return {};
        const auto signal = meta->method(index);
        if (signal.access() != QMetaMethod::Public || signal.returnType() != QMetaType::Void ||
            !Connected(header, signal))
            return {};
        return signal;
    }
    static bool Candidate(QWidget *widget) {
        const auto *meta = widget->metaObject();
        return meta->methodCount() - meta->methodOffset() == int(RequestNames.size()) &&
               QByteArray(meta->className()).endsWith("TitleBar");
    }
    static bool Header(QWidget *widget) {
        if (!Candidate(widget) || widget->signalsBlocked())
            return false;
        for (size_t role = 0; role < RequestNames.size(); ++role)
            if (!Method(widget, role).isValid())
                return false;
        return true;
    }
    static QByteArray ButtonType(QWidget *header) {
        QByteArray type(header->metaObject()->className());
        type.chop(8); // TitleBar
        if (type.isEmpty() || type.endsWith("::"))
            return {};
        return type + "CaptionButton";
    }
    static bool Read(TitleRow &row) {
        auto *header = row.header;
        const auto type = ButtonType(header);
        if (type.isEmpty())
            return false;
        const QMetaObject *family{};
        int first = -1;
        size_t count{};
        for (auto *child : header->children()) {
            if (!child->isWidgetType())
                continue;
            if (type != child->metaObject()->className()) {
                // Only our own strip can coexist with the three manually
                // managed children. Never overlay a business control.
                if (row.clientTitle && (!row.layout || row.layout->indexOf(static_cast<QWidget *>(child)) < 0))
                    return false;
                continue;
            }
            auto *button = qobject_cast<QAbstractButton *>(child);
            if (!button || count == RequestNames.size() || (family && family != button->metaObject()) ||
                button->isWindow() || button->isCheckable() || button->autoRepeat() || button->group() ||
                button->signalsBlocked() || !Connected(button, QMetaMethod::fromSignal(&QAbstractButton::clicked)) ||
                !button->shortcut().isEmpty() || button->focusPolicy() != Qt::NoFocus ||
                !button->objectName().isEmpty() || button->testAttribute(Qt::WA_ForceDisabled) ||
                (button->isHidden() && button->testAttribute(Qt::WA_WState_ExplicitShowHide)))
                return false;
            if (auto *push = qobject_cast<QPushButton *>(button); push && (push->menu() || push->isDefault()))
                return false;
            if (auto *tool = qobject_cast<QToolButton *>(button); tool && (tool->menu() || tool->defaultAction()))
                return false;
            if (row.clientTitle) {
                row.buttons[count++] = button;
                family = button->metaObject();
                continue;
            }
            const int index = row.layout->indexOf(button);
            if (index < 0)
                return false;
            if (first < 0 || first > index)
                first = index;
            family = button->metaObject();
            ++count;
        }
        if (count != RequestNames.size())
            return false;
        // In the layout-free case raise()/lower() can reorder QObject
        // children without changing any role. Compare a stable set only.
        if (row.clientTitle)
            std::sort(row.buttons.begin(), row.buttons.begin() + count, std::less<QWidget *>{});
        for (size_t n = 0; !row.clientTitle && n < count; ++n) {
            auto *item = row.layout->itemAt(first + int(n));
            if (!item || !item->widget() || item->widget()->metaObject() != family)
                return false;
            // QObject child order also changes on raise/lower. Keep a
            // stable snapshot of the layout, independent of stacking.
            row.buttons[n] = qobject_cast<QAbstractButton *>(item->widget());
            if (!row.buttons[n] || row.buttons[n]->parentWidget() != header)
                return false;
        }
        row.requestGroup = true;
        return true;
    }
};

bool Horizontal(const QBoxLayout *layout) {
    return layout->direction() == QBoxLayout::LeftToRight || layout->direction() == QBoxLayout::RightToLeft;
}

CaptionSlot NamedSlot(const QWidget *button) {
    const auto &name = button->objectName();
    return name == "closeButton" || name == "windowCloseButton"         ? CloseSlot
           : name == "minimizeButton" || name == "windowMinimizeButton" ? MinimizeSlot
           : name == "maximizeButton" || name == "windowMaximizeButton" ? MaximizeSlot
           : name == "restoreButton" || name == "windowRestoreButton"   ? RestoreSlot
                                                                        : SlotCount;
}

// A sibling grid can own a document's close action. Only a complete,
// dedicated caption group contributes roles. Maximize and restore may
// share one cell, so neither insertion order nor cell position is a role.
bool ReadCaptionGrid(QGridLayout *grid, TitleRow &row) {
    if (grid->rowCount() != 1 || grid->menuBar() || grid->count() < 3 || grid->count() > 4)
        return true;
    std::array<QAbstractButton *, SlotCount> keys{};
    for (int i = 0; i < grid->count(); ++i) {
        auto *button = qobject_cast<QAbstractButton *>(grid->itemAt(i)->widget());
        if (!button || button->parentWidget() != row.header || button->isCheckable() || button->isWindow())
            return true;
        if (auto *push = qobject_cast<QPushButton *>(button); push && (push->menu() || push->isDefault()))
            return true;
        if (auto *tool = qobject_cast<QToolButton *>(button); tool && (tool->menu() || tool->defaultAction()))
            return true;
        const auto slot = NamedSlot(button);
        if (slot == SlotCount || keys[slot])
            return true;
        keys[slot] = button;
    }
    if (!keys[CloseSlot] || !keys[MinimizeSlot] || !keys[MaximizeSlot])
        return true;
    for (size_t i = 0; i < keys.size(); ++i) {
        if (!keys[i])
            continue;
        if (row.buttons[i])
            return false;
        row.buttons[i] = keys[i];
    }
    return true;
}

// A named child pane may own the window controls alongside help/pin
// actions. Read only direct layout items; a nested page owns its own Close.
// Never move the pane: the full-width header supplies the leading slot.
bool ReadCaptionPane(QWidget *pane, TitleRow &row) {
    if (row.captionGroup || pane->parentWidget() != row.header || pane->isWindow() ||
        qobject_cast<QAbstractButton *>(pane) || qobject_cast<QToolBar *>(pane) || qobject_cast<QMenuBar *>(pane))
        return false;
    auto *layout = pane->layout();
    auto *box = qobject_cast<QBoxLayout *>(layout);
    auto *grid = qobject_cast<QGridLayout *>(layout);
    if (!layout || !layout->isEnabled() || layout->menuBar() ||
        (!(box && Horizontal(box)) && !(grid && grid->rowCount() == 1)))
        return false;
    for (int i = 0; i < layout->count(); ++i) {
        auto *item = layout->itemAt(i);
        if (item->spacerItem())
            continue;
        auto *widget = item->widget();
        if (!widget || widget->isWindow() || widget->parentWidget() != pane)
            return false;
        auto *key = qobject_cast<QAbstractButton *>(widget);
        if (!key)
            continue;
        const auto slot = NamedSlot(key);
        if (slot == SlotCount)
            continue;
        if (row.buttons[slot] || key->isCheckable() || key->sizePolicy().retainSizeWhenHidden())
            return false;
        if (auto *push = qobject_cast<QPushButton *>(key); push && (push->menu() || push->isDefault()))
            return false;
        if (auto *tool = qobject_cast<QToolButton *>(key); tool && (tool->menu() || tool->defaultAction()))
            return false;
        row.buttons[slot] = key;
    }
    row.captionGroup = pane;
    return row.buttons[CloseSlot] && row.buttons[CloseSlot]->parentWidget() == pane;
}

// Composite caption widgets can expose a real clicked() signal without
// deriving from QAbstractButton. Only accept an unambiguous window role on
// the title row itself. A text label, glyph or accessible name is not a role.
QMetaMethod CompositeClick(QWidget *view) {
    if (!view || view->isWindow() || view->signalsBlocked() || view->sizePolicy().retainSizeWhenHidden() ||
        !view->objectName().startsWith("window") || NamedSlot(view) == SlotCount ||
        view->property("checkable").toBool() || !view->actions().isEmpty())
        return {};
    const auto *meta = view->metaObject();
    const int index = meta->indexOfSignal("clicked()");
    if (index < QWidget::staticMetaObject.methodCount() || meta->indexOfSignal("clicked(bool)") >= 0)
        return {};
    const auto signal = meta->method(index);
    if (signal.access() != QMetaMethod::Public || signal.returnType() != QMetaType::Void ||
        !RequestSignals::Connected(view, signal))
        return {};
    return signal;
}

bool ReadTitleItems(QLayout *layout, TitleRow &row) {
    for (int i = 0; i < layout->count(); ++i) {
        auto *item = layout->itemAt(i);
        if (auto *nested = qobject_cast<QBoxLayout *>(item->layout())) {
            // Sublayouts share the title widget. Never search inside arbitrary
            // widgets (menus, toolbars, and embedded pages own their actions).
            if (Horizontal(nested) && !ReadTitleItems(nested, row))
                return false;
            continue;
        }
        if (auto *grid = qobject_cast<QGridLayout *>(item->layout())) {
            if (!ReadCaptionGrid(grid, row))
                return false;
            continue;
        }
        if (auto *pane = item->widget();
            pane && pane->objectName() == "windowControls" && row.header->objectName() == TitleRowName) {
            if (!ReadCaptionPane(pane, row))
                return false;
            continue;
        }
        auto *view = item->widget();
        if (!view)
            continue;
        const auto index = NamedSlot(view);
        if (index == SlotCount)
            continue;
        if (auto *button = qobject_cast<QAbstractButton *>(view)) {
            if (button->isCheckable())
                return false;
        } else if (row.header->objectName() != TitleRowName || layout != row.layout ||
                   !qobject_cast<QBoxLayout *>(layout) || view->parentWidget() != row.header ||
                   !CompositeClick(view).isValid()) {
            return false;
        }
        if (row.buttons[index])
            return false;
        row.buttons[index] = view;
    }
    return true;
}

// Some dock titles publish their roles through Qt's localized accessibility
// metadata only. A translated "Close" by itself also occurs in document bars.
// Require the complete dock-specific pair, in the dock's own horizontal row.
bool ReadDockActions(TitleRow &row) {
    QAbstractButton *close{}, *detach{};
    for (int i = 0; i < row.layout->count(); ++i) {
        auto *button = qobject_cast<QAbstractButton *>(row.layout->itemAt(i)->widget());
        if (!button || button->parentWidget() != row.header)
            continue;
        const auto name = button->accessibleName();
        if (name == QDockWidget::tr("Close") &&
            button->accessibleDescription() == QDockWidget::tr("Closes the dock widget")) {
            if (close || button->isCheckable())
                return false;
            close = button;
        } else if (name == QDockWidget::tr("Float") &&
                   button->accessibleDescription() == QDockWidget::tr("Undocks and re-attaches the dock widget")) {
            if (detach)
                return false;
            detach = button;
        }
    }
    if (!close)
        return true;
    if (row.buttons[CloseSlot])
        return row.buttons[CloseSlot] == close;
    if (!detach || !close->objectName().isEmpty() || !detach->objectName().isEmpty() || row.buttons[MinimizeSlot] ||
        row.buttons[MaximizeSlot] || row.buttons[RestoreSlot])
        return false;
    row.buttons[CloseSlot] = close;
    // In this template the original pair is normally shown only on hover.
    // The dock feature controls availability, not the pointer location.
    row.hoverClose = true;
    return true;
}

// Structural slots only. A named panel in the center of a horizontal
// workspace or a partial grid column cannot own the window's left edge.
bool IsTitleSlot(QWidget *root, QWidget *header) {
    QLayout *parent = root->layout();
    if (auto *dock = qobject_cast<QDockWidget *>(root))
        return dock->isFloating() && dock->titleBarWidget() == header &&
               dock->features().testFlag(QDockWidget::DockWidgetClosable) &&
               !dock->features().testFlag(QDockWidget::DockWidgetVerticalTitleBar);
    if (auto *main = qobject_cast<QMainWindow *>(root))
        return main->menuWidget() == header;
    // QLayout keeps its top menu widget outside the ordinary item list.
    // A dedicated title in this slot takes precedence over old page rows.
    if (auto *bar = parent->menuBar())
        return bar == header;
    const int index = parent->indexOf(header);
    if (index < 0)
        return false;
    if (auto *box = qobject_cast<QBoxLayout *>(parent)) {
        if (Horizontal(box))
            return box->count() == 1;
        return index == (box->direction() == QBoxLayout::BottomToTop ? box->count() - 1 : 0);
    }
    if (auto *grid = qobject_cast<QGridLayout *>(parent)) {
        int row, column, rows, columns;
        grid->getItemPosition(index, &row, &column, &rows, &columns);
        const bool reversed =
            grid->originCorner() == Qt::BottomLeftCorner || grid->originCorner() == Qt::BottomRightCorner;
        if (column != 0 || columns != grid->columnCount() || (reversed ? row + rows != grid->rowCount() : row != 0))
            return false;
        // Qt permits overlapping cells. A full-width item can still sit
        // under a sidebar or a nested layout spanning in from the body.
        // Check structural spans, including hidden siblings before Show.
        for (int i = 0; i < grid->count(); ++i) {
            if (i == index || grid->itemAt(i)->spacerItem())
                continue;
            int start, col, span, width;
            grid->getItemPosition(i, &start, &col, &span, &width);
            if (start < row + rows && row < start + span)
                return false;
        }
        return true;
    }
    return false;
}

// A frameless QMainWindow can put its title in the central widget's
// first layout row. Never descend into page stacks, dock panes or toolbars.
QWidget *TitleScope(QWidget *root) {
    if (qobject_cast<QDialog *>(root) && !root->property(CloseStrip).toString().isEmpty()) {
        // Designer dialogs often have one outer frame around the title and body.
        auto *layout = qobject_cast<QVBoxLayout *>(root->layout());
        if (layout && layout->count() == 1 && !layout->menuBar() && layout->isEnabled() &&
            !(layout->alignment() & Qt::AlignHorizontal_Mask) &&
            !(layout->itemAt(0)->alignment() & Qt::AlignHorizontal_Mask)) {
            auto *frame = qobject_cast<QFrame *>(layout->itemAt(0)->widget());
            if (frame && frame->metaObject() == &QFrame::staticMetaObject && !frame->isWindow())
                return frame;
        }
    }
    auto *main = qobject_cast<QMainWindow *>(root);
    if (!main || main->menuWidget())
        return root;
    return main->centralWidget();
}

bool StretchesHorizontally(QWidget *item) {
    const auto policy = item->sizePolicy().horizontalPolicy();
    return item->maximumWidth() == QWIDGETSIZE_MAX && policy != QSizePolicy::Fixed && policy != QSizePolicy::Maximum;
}

bool WholeCentralArea(QWidget *root, QWidget *scope) {
    if (root == scope)
        return true;
    if (qobject_cast<QDialog *>(root))
        return scope->parentWidget() == root && StretchesHorizontally(scope);
    auto *main = qobject_cast<QMainWindow *>(root);
    if (!main || scope->parentWidget() != main || !StretchesHorizontally(scope))
        return false;
    // One pass over this window's own children. A right-hand dock also
    // makes the central widget only a partial row, even in a mirrored UI.
    for (auto *child : main->children()) {
        if (auto *bar = qobject_cast<QToolBar *>(child)) {
            const auto area = main->toolBarArea(bar);
            if (area != Qt::NoToolBarArea && area != Qt::BottomToolBarArea)
                return false;
        } else if (auto *panel = qobject_cast<QDockWidget *>(child)) {
            const auto area = main->dockWidgetArea(panel);
            if (area != Qt::NoDockWidgetArea && area != Qt::BottomDockWidgetArea)
                return false;
        }
    }
    return true;
}

// Some QWidget windows keep the system command capabilities but give
// the entire frame to their client. Only accept a dedicated first row
// with exactly three connected caption controls and no competing layout.
// No button position, label, process name or child order selects a role.
TitleRow ClientTitle(QWidget *root, HWND window, QBoxLayout *owned, QWidget *strip) {
    constexpr auto hints =
        Qt::WindowTitleHint | Qt::WindowSystemMenuHint | Qt::WindowMinMaxButtonsHint | Qt::WindowCloseButtonHint;
    auto *column = qobject_cast<QVBoxLayout *>(root->layout());
    if (!column || !column->isEnabled() || column->count() != 2 || column->direction() != QBoxLayout::TopToBottom ||
        column->menuBar() || column->contentsMargins() != QMargins{} || root->contentsMargins() != QMargins{} ||
        column->alignment() || column->itemAt(0)->alignment() || root->windowType() != Qt::Window ||
        (root->windowFlags() & hints) != hints || qobject_cast<QMainWindow *>(root) || root->isFullScreen() ||
        GetMenu(window))
        return {};
    auto *header = column->itemAt(0)->widget();
    auto *body = column->itemAt(1)->widget();
    if (!header || !body || header->parentWidget() != root || body->parentWidget() != root || header->isWindow() ||
        body->isWindow() || header->internalWinId() || !RequestSignals::Candidate(header) ||
        !StretchesHorizontally(header) || header->minimumHeight() != header->maximumHeight() ||
        header->contentsRect().isEmpty() || header->contentsMargins() != QMargins{} ||
        header->testAttribute(Qt::WA_TransparentForMouseEvents))
        return {};
    const TitleRow incomplete{header};
    if (!RequestSignals::Header(header) || header->layout() != owned ||
        (owned && (!strip || !owned->isEnabled() || owned->count() != 1 || owned->indexOf(strip) != 0 ||
                   owned->contentsMargins() != QMargins{} || !Horizontal(owned))))
        return incomplete;
    WINDOWINFO info{sizeof(info)};
    constexpr DWORD required = WS_BORDER | WS_THICKFRAME | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX;
    if (!GetWindowInfo(window, &info) || (info.dwStyle & (required | WS_CHILD)) != required ||
        // Both transient and persistent WS_POPUP occur on top-level
        // Qt::Window frames. Exclude owned popups and tool palettes.
        ((info.dwStyle & WS_POPUP) && GetWindow(window, GW_OWNER)) ||
        (info.dwExStyle & (WS_EX_CONTEXTHELP | WS_EX_LAYOUTRTL | WS_EX_TOOLWINDOW)) ||
        (!owned && (!(info.dwStyle & WS_DLGFRAME) || (info.dwStyle & WS_MINIMIZE) || IsRectEmpty(&info.rcWindow))))
        return incomplete;
    if (!owned && !EqualRect(&info.rcClient, &info.rcWindow)) {
        // A maximized client title can leave the invisible resize border
        // outside the work area. A native caption still consumes client
        // space. Compare OS rectangles only, never position the row here.
        MONITORINFO monitor{sizeof(monitor)};
        if (!(info.dwStyle & WS_MAXIMIZE) ||
            !GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONULL), &monitor) ||
            !EqualRect(&info.rcClient, &monitor.rcWork))
            return incomplete;
    }
    TitleRow result{header, owned};
    result.clientTitle = true;
    return RequestSignals::Read(result) ? result : incomplete;
}

// A full-width grid can keep navigation, an expanding editor and caption
// actions in separate cells. Use the existing outermost horizontal group.
// Never search the editor or a document widget for window commands.
QBoxLayout *GridEdge(QGridLayout *grid, QWidget *header) {
    if (!grid || !grid->isEnabled() || grid->menuBar() || grid->rowCount() != 1 || grid->columnCount() < 2)
        return nullptr;
    const auto origin = grid->originCorner();
    const bool reversed = origin == Qt::TopRightCorner || origin == Qt::BottomRightCorner;
    const int edge = reversed != header->isRightToLeft() ? grid->columnCount() - 1 : 0;
    QBoxLayout *box = nullptr;
    for (int i = 0; i < grid->count(); ++i) {
        int r, col, rows, span;
        grid->getItemPosition(i, &r, &col, &rows, &span);
        if (edge < col || edge >= col + span)
            continue;
        auto *item = grid->itemAt(i);
        if (box || (item->alignment() & Qt::AlignHorizontal_Mask))
            return nullptr;
        box = qobject_cast<QBoxLayout *>(item->layout());
        if (!box || !Horizontal(box) || !box->isEnabled() || box->menuBar())
            return nullptr;
    }
    return box;
}

QBoxLayout *EdgeBox(QLayout *layout, QWidget *header) {
    if (auto *box = qobject_cast<QBoxLayout *>(layout))
        return box;
    return GridEdge(qobject_cast<QGridLayout *>(layout), header);
}

TitleRow FindTitleRow(QWidget *root, HWND window, QBoxLayout *owned = nullptr, QWidget *strip = nullptr) {
    if (!root || !root->layout())
        return {};
    if (!(root->windowFlags() & Qt::FramelessWindowHint))
        return ClientTitle(root, window, owned, strip);
    if (owned)
        return {};
    auto *scope = TitleScope(root);
    if (!scope || !scope->layout() || !WholeCentralArea(root, scope))
        return {};
    // This is an explicit host declaration, never inferred from a close
    // glyph. A vertical box is safe only when its sole original item is the
    // window command. Body actions and headings live outside this strip.
    const auto name = root->property(CloseStrip).toString();
    if (!name.isEmpty() && qobject_cast<QDialog *>(root)) {
        const auto headers = scope->findChildren<QWidget *>(name, Qt::FindDirectChildrenOnly);
        if (headers.size() != 1)
            return {};
        auto *header = headers.front();
        const TitleRow pending{header};
        auto *layout = qobject_cast<QVBoxLayout *>(header->layout());
        if (!layout || !layout->isEnabled() || header->isWindow() || !StretchesHorizontally(header) ||
            !IsTitleSlot(scope, header) || scope->layout()->menuBar() || layout->menuBar() ||
            (scope->layout()->alignment() & Qt::AlignHorizontal_Mask) ||
            (GetWindowLongPtrW(window, GWL_STYLE) & (WS_MAXIMIZEBOX | WS_MINIMIZEBOX)))
            return pending;
        QAbstractButton *close = nullptr;
        for (int i = 0; i < layout->count(); ++i) {
            auto *item = layout->itemAt(i)->widget();
            if (strip && item == strip)
                continue;
            if (close || !(close = qobject_cast<QAbstractButton *>(item)))
                return pending;
        }
        if (!close || close->parentWidget() != header || close->isCheckable() ||
            close->sizePolicy().retainSizeWhenHidden() || close->signalsBlocked() ||
            !RequestSignals::Connected(close, QMetaMethod::fromSignal(&QAbstractButton::clicked)))
            return pending;
        if (auto *push = qobject_cast<QPushButton *>(close); push && (push->menu() || push->isDefault()))
            return pending;
        if (auto *tool = qobject_cast<QToolButton *>(close); tool && (tool->menu() || tool->defaultAction()))
            return pending;
        TitleRow row{header, layout};
        row.buttons[CloseSlot] = close;
        return row;
    }
    // A floating dock has an explicit framework title slot. Its body and
    // the built-in dock buttons never participate in title detection.
    auto *dock = qobject_cast<QDockWidget *>(root);
    auto *header = dock ? dock->titleBarWidget() : scope->layout()->menuBar();
    if (!header && dock)
        return {};
    if (root->windowType() == Qt::Tool) {
        // Ordinary tool palettes may have a matching "closeButton" in a
        // document strip. The docking host may itself be a nested QMainWindow.
        auto *parent = dock ? dock->parentWidget() : nullptr;
        auto *owner = parent ? parent->window() : nullptr;
        if (!owner || !owner->internalWinId() ||
            reinterpret_cast<HWND>(owner->internalWinId()) != GetWindow(window, GW_OWNER))
            return {};
    }
    if (!header) {
        const auto headers = scope->findChildren<QWidget *>(TitleRowName, Qt::FindDirectChildrenOnly);
        if (headers.size() > 1)
            return {};
        if (!headers.isEmpty())
            header = headers.front();
        else {
            for (auto *child : scope->children()) {
                auto *widget = qobject_cast<QWidget *>(child);
                if (!widget || widget->isWindow() || !RequestSignals::Candidate(widget) || !IsTitleSlot(scope, widget))
                    continue;
                if (header)
                    return {};
                header = widget;
            }
        }
    }
    if (!header || header->parentWidget() != scope || header->isWindow() || qobject_cast<QMenuBar *>(header) ||
        qobject_cast<QToolBar *>(header))
        return {};
    // A named row may still be publishing its children. Only a non-null
    // layout authorizes changes. Retain the header for role notifications.
    const TitleRow incomplete{header};
    auto *layout = header->layout();
    auto *box = qobject_cast<QBoxLayout *>(layout);
    // Only a direct, dedicated title slot can own a capped row. A
    // fixed-width central page or a menu can belong to a partial pane.
    auto *stack = qobject_cast<QBoxLayout *>(scope->layout());
    const bool cappedTitle = scope == root && stack && !Horizontal(stack) && stack->indexOf(header) >= 0 &&
                             header->objectName() == TitleRowName && box && Horizontal(box) &&
                             header->minimumWidth() == header->maximumWidth() &&
                             header->contentsRect().width() >=
                                 layout->minimumSize().width() +
                                     (strip && box->indexOf(strip) >= 0
                                          ? 0
                                          : 3 * macdows::QtTitleLight::Slot + 24 + qMax(0, box->spacing()));
    if (!layout || !IsTitleSlot(scope, header) || (!StretchesHorizontally(header) && !cappedTitle) ||
        (box ? !Horizontal(box) : (dock || header->objectName() != TitleRowName || !EdgeBox(layout, header))) ||
        (scope->layout()->alignment() & Qt::AlignHorizontal_Mask))
        return incomplete;
    TitleRow row{header, layout};
    if (!ReadTitleItems(layout, row) || (dock && !ReadDockActions(row)))
        return incomplete;
    const auto style = GetWindowLongPtrW(window, GWL_STYLE);
    if (!dock && header->objectName() != TitleRowName) {
        // Individual capabilities are not inferred from the three
        // interchangeable controls. Require the complete window contract.
        if (!(style & WS_MINIMIZEBOX) || !(style & WS_MAXIMIZEBOX) || !RequestSignals::Header(header) ||
            std::any_of(row.buttons.begin(), row.buttons.end(), [](auto *b) { return b != nullptr; }) ||
            !RequestSignals::Read(row))
            return incomplete;
        return row;
    }
    if (!box) {
        for (auto *key : row.buttons) {
            if (!key)
                continue;
            if (key->isWindow() || key->sizePolicy().retainSizeWhenHidden())
                return incomplete;
            if (auto *push = qobject_cast<QPushButton *>(key); push && (push->menu() || push->isDefault()))
                return incomplete;
            if (auto *tool = qobject_cast<QToolButton *>(key); tool && (tool->menu() || tool->defaultAction()))
                return incomplete;
        }
    }
    if (row.captionGroup)
        for (auto *key : row.buttons)
            if (key && key->parentWidget() != row.captionGroup)
                return incomplete;
    if (!row.buttons[CloseSlot] || (!row.buttons[MinimizeSlot] && (style & WS_MINIMIZEBOX)) ||
        (!row.buttons[MaximizeSlot] && ((style & WS_MAXIMIZEBOX) || row.buttons[RestoreSlot])))
        return incomplete;
    return row;
}

bool CommandEnabled(HWND window, int command) {
    if (!IsWindowEnabled(window))
        return false;
    const auto style = GetWindowLongPtrW(window, GWL_STYLE);
    if (command == SC_MINIMIZE)
        return style & WS_MINIMIZEBOX;
    if (command == SC_MAXIMIZE)
        return style & WS_MAXIMIZEBOX;
    const auto menu = GetSystemMenu(window, FALSE);
    const auto flags = menu ? GetMenuState(menu, SC_CLOSE, MF_BYCOMMAND) : UINT(-1);
    return flags == UINT(-1) || !(flags & (MF_GRAYED | MF_DISABLED));
}

int LeftIndex(QBoxLayout *layout, QWidget *parent) {
    if (!Horizontal(layout))
        return 0; // one visible item, aligned with AlignAbsolute
    const bool reversed = (layout->direction() == QBoxLayout::RightToLeft) != parent->isRightToLeft();
    return reversed ? layout->count() : 0;
}

constexpr auto EdgeAlignment = Qt::AlignLeft | Qt::AlignAbsolute;

bool AtEdge(QLayout *layout, QWidget *header, QWidget *lights) {
    if (!header || !layout || !lights || lights->parentWidget() != header || header->layout() != layout)
        return false;
    auto *row = EdgeBox(layout, header);
    if (!row || !row->count())
        return false;
    const int last = LeftIndex(row, header);
    auto *placed = row->itemAt(last ? last - 1 : 0);
    return placed && placed->widget() == lights && placed->alignment() == EdgeAlignment;
}

// A skin can take layout items without removing their widgets. Invalidate
// the gesture immediately, even if the same items return before clicked().
class LightLayout final : public QHBoxLayout {
  public:
    using QHBoxLayout::QHBoxLayout;
    unsigned revision{};
    QLayoutItem *takeAt(int index) override {
        auto *item = QHBoxLayout::takeAt(index);
        if (item) {
            ++revision;
            invalidate();
        }
        return item;
    }
};

class Light final : public QAbstractButton {
  public:
    Light(QWidget *parent, LightLayout *layout, HWND target, int index)
        : QAbstractButton(parent), layout_(layout), target_(target), command_(Commands[index]),
          color_(macdows::QtTitleLight::Tints[index]) {
        setMouseTracking(true);
        setAccessibleName(tr(Names[index]));
        setFixedWidth(macdows::QtTitleLight::Slot);
        setMaximumHeight(sizeHint().height());
        setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Preferred);
        connect(this, &QAbstractButton::pressed, this, [this] {
            pressed_ = Available() ? PressTarget() : nullptr;
            if (!pressed_)
                setDown(false);
            if (layout_)
                pressedRevision_ = layout_->revision;
        });
        connect(this, &QAbstractButton::clicked, this, [this] {
            const auto intended = pressed_;
            pressed_.clear();
            if (!layout_ || layout_->revision != pressedRevision_ || layout_->count() != int(Commands.size()))
                return;
            if (!intended || intended != PressTarget() || !isVisible() || !Available())
                return;
            // Role changes can precede the queued layout event. Recheck the
            // actual title only on activation, never during painting or idle.
            auto *root = window();
            if (!root || reinterpret_cast<HWND>(root->internalWinId()) != target_)
                return;
            const auto title = FindTitleRow(root, target_, clientLayout_, parentWidget());
            if (!AtEdge(title.layout, title.header, parentWidget()))
                return;
            if (requestOwner_) {
                if (!title.requestGroup || title.header != requestOwner_)
                    return;
                for (size_t i = 0; i < group_.size(); ++i) {
                    const auto &key = group_[i];
                    if (!key || key != title.buttons[i] || !key->isHidden() || key->isEnabled())
                        return;
                }
                const auto index = command_ == SC_CLOSE      ? CloseSlot
                                   : command_ == SC_MINIMIZE ? MinimizeSlot
                                                             : MaximizeSlot;
                const auto signal = RequestSignals::Method(title.header, index);
                if (signal.isValid())
                    signal.invoke(title.header, Qt::DirectConnection);
                return;
            }
            if (title.requestGroup)
                return;
            const auto role = command_ == SC_CLOSE                                ? CloseSlot
                              : command_ == SC_MINIMIZE                           ? MinimizeSlot
                              : title.buttons[RestoreSlot] && root->isMaximized() ? RestoreSlot
                                                                                  : MaximizeSlot;
            if (intended && title.buttons[role] == intended && intended->isHidden() && !intended->isEnabled() &&
                (!title.captionGroup || title.captionGroup->isVisible()) && macdows::QtTitleLight::inputAllowed(this)) {
                if (auto *button = qobject_cast<QAbstractButton *>(intended.data()))
                    button->clicked(false);
                else if (const auto signal = CompositeClick(intended); signal.isValid())
                    signal.invoke(intended.data(), Qt::DirectConnection);
            }
        });
    }

    QSize sizeHint() const override { return {macdows::QtTitleLight::Slot, 24}; }
    QSize minimumSizeHint() const override { return {macdows::QtTitleLight::Slot, 0}; }
    void CancelPress() {
        feedback_.clear(this);
        pressed_.clear();
        if (isDown())
            setDown(false);
    }

    void SetGroup(const TitleRow &title) {
        CancelPress();
        requestOwner_ = title.header;
        clientLayout_ = title.clientTitle ? qobject_cast<QBoxLayout *>(title.layout) : nullptr;
        for (size_t n = 0; n < group_.size(); ++n)
            group_[n] = title.buttons[n];
        setFocusPolicy(Qt::NoFocus);
        show();
        update();
    }

    void SetOriginal(QWidget *original, bool hiddenByApplication) {
        if (original_ != original || hiddenByApplication || !original)
            CancelPress();
        if (original && (original_ != original || focusPolicy() != original->focusPolicy())) {
            setFocusPolicy(original->focusPolicy());
            // Preserve the host's tab sequence even though the lights are
            // visually at the opposite end of the row.
            if ((focusPolicy() & Qt::TabFocus) && original->window() == window())
                QWidget::setTabOrder(original, this);
        }
        original_ = original;
        setHidden(!original || hiddenByApplication);
        update();
    }

    void HandOffFocus(QWidget *root, bool restore) {
        if (!root || !original_ || original_->window() != root || window() != root)
            return;
        QWidget *from = restore ? this : original_.data();
        QWidget *to = restore ? original_.data() : this;
        if (root->focusWidget() == from && to->focusPolicy() != Qt::NoFocus && to->isEnabledTo(root) &&
            to->isVisibleTo(root))
            to->setFocus(Qt::OtherFocusReason);
    }

  protected:
    bool event(QEvent *e) override {
        // setDown(false) clears the visual state, but QAbstractButton can
        // emit pressed() again on mouse re-entry without a new mouse press.
        // Keep normal leave/return tracking until CancelPress retires it.
        const auto type = e->type();
        if (!feedback_.observe(this, e))
            CancelPress();
        if (type == QEvent::MouseButtonPress || type == QEvent::MouseButtonDblClick ||
            type == QEvent::MouseButtonRelease) {
            if (static_cast<QMouseEvent *>(e)->button() == Qt::LeftButton)
                pointerHeld_ = type != QEvent::MouseButtonRelease;
        } else if (type == QEvent::MouseMove && pointerHeld_ && !pressed_ &&
                   static_cast<QMouseEvent *>(e)->buttons().testFlag(Qt::LeftButton)) {
            e->accept();
            return true;
        }
        return QAbstractButton::event(e);
    }

    void paintEvent(QPaintEvent *) override {
        const bool hover = feedback_.hovered() && (!pointerHeld_ || pressed_);
        macdows::QtTitleLight::paintFace(this, color_, Available(), hover);
    }

  private:
    static constexpr std::array Names{"Close window", "Minimize window", "Maximize or restore window"};
    QWidget *PressTarget() const {
#ifdef STYLER_QT_HOST_PLUGIN
        // The layout is returned outside the signal stack. Reject new
        // activations immediately, including re-entry before that handoff.
        if (window()->property(OptOut).toBool())
            return nullptr;
#endif
        return requestOwner_ ? requestOwner_.data() : original_.data();
    }
    bool Available() const {
        if (requestOwner_) {
            if (isHidden() || !requestOwner_->isEnabled() || !CommandEnabled(target_, command_))
                return false;
            for (const auto &key : group_)
                if (!key || key->testAttribute(Qt::WA_ForceDisabled))
                    return false;
            return true;
        }
        const auto *button = qobject_cast<QAbstractButton *>(original_.data());
        return !isHidden() && original_ && (button ? !button->isCheckable() : !original_->signalsBlocked()) &&
               !original_->testAttribute(Qt::WA_ForceDisabled) && original_->parentWidget() &&
               original_->parentWidget()->isEnabled() && CommandEnabled(target_, command_);
    }

    macdows::QtTitleFeedback feedback_;
    bool pointerHeld_{};
    QPointer<QWidget> original_;
    QPointer<QWidget> pressed_, requestOwner_;
    QPointer<QBoxLayout> clientLayout_;
    std::array<QPointer<QWidget>, 3> group_{};
    QPointer<LightLayout> layout_;
    unsigned pressedRevision_{};
    HWND target_;
    int command_;
    QColor color_;
};

struct SavedButton {
    QPointer<QWidget> button;
    bool hidden{};
    bool explicitVisibility{};
    QMetaObject::Connection nameChanged;
    // QPointer becomes null before the next layout request when a skin
    // deletes an optional command. Distinguish that from an unused slot.
    bool assigned{};
};

// Only a controller that permits local child layouts can open this
// session. Never claim a system caption for an embedded document or dock.
QMainWindow *ChildTitleHost(QWidget *root, const styler::AdapterContextV1 *context,
                            QPointer<QMainWindow> *emptyFrame = nullptr) {
    using namespace styler;
    auto *frame = qobject_cast<QMainWindow *>(root);
    if (!frame || frame->windowType() != Qt::Window || context->adapterId != WidgetsAdapterId ||
        !macdows::childTitleVersion() || GetPropW(context->window, chrome::OriginalTitleProperty) ||
        GetModuleHandleW(L"WindowChangerMdi.dll"))
        return nullptr;
    const auto controller = static_cast<HWND>(GetPropW(context->owner, HostParentProperty));
    if (!controller || GetPropW(controller, AutomaticDialogsProperty) != controller)
        return nullptr;
    // An accepted frameless title can also acquire new child panels later.
    // Its primary row is checked independently by the existing adapter.
    if (frame->windowFlags().testFlag(Qt::FramelessWindowHint))
        return frame;
    const macdows::CentralDocuments documents(frame);
    if (!documents.areas.isEmpty())
        return frame;
    // A blank center alongside a custom dock is not a stock panel title.
    // A real native-frame session can still watch the center for later MDI.
    if (documents.workspace && (emptyFrame || frame->centralWidget()->layout() ||
                                !frame->findChild<QDockWidget *>(QString(), Qt::FindDirectChildrenOnly)))
        return frame;
    // An empty main window can start observing later child layouts once
    // its native frame is actually attached. A child-only probe still
    // requires an existing menu or dock. menuBar() would create a menu.
    if (!frame->centralWidget()) {
        if (emptyFrame)
            *emptyFrame = frame;
        auto *menu = qobject_cast<QMenuBar *>(frame->menuWidget());
        if (menu && menu->parentWidget() == frame && !menu->isWindow() && !menu->isHidden() &&
            !menu->actions().isEmpty())
            return frame;
    }
    // A visible stock tool can redock or be hidden by its view action.
    // Observe its owner without asking Qt to reframe the visible tool.
    const auto panels = frame->findChildren<QDockWidget *>(QString(), Qt::FindDirectChildrenOnly);
    for (auto *panel : panels) {
        if (panel->layout() && panel->layout()->inherits("QDockWidgetLayout") && !panel->titleBarWidget() &&
            panel->features().testFlag(QDockWidget::DockWidgetClosable) &&
            (!panel->isFloating() || macdows::StockDockTitle::nativeToolFlags(panel)) &&
            macdows::StockDockTitle::inLayout(frame, panel))
            return frame;
    }
    return nullptr;
}

struct State;
void Release(State *s);
#ifndef STYLER_QT_HOST_PLUGIN
struct OwnedShows final : QObject {
    State *parentState;
    explicit OwnedShows(State *state) : parentState(state) {}
    bool eventFilter(QObject *watched, QEvent *event) override;
};
#endif

struct State final : QObject {
    styler::QtTitleLease<State> lease;
#ifdef STYLER_QT_HOST_PLUGIN
    bool withdraw{}, withdrawalQueued{};
#else
    OwnedShows ownedShows{this};
#endif
    QPointer<macdows::MainWindowTitles> childTitles;
    bool childOnly{};
    styler::NativeFrameLinkV1 nativeFrame{};
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
    QPointer<QWindow> expandedSurface;
    void RetireExpansion() {
        QPointer<State> alive(this);
        expandedSurface->setFlag(Qt::ExpandedClientAreaHint, false);
        if (!alive || !expandedSurface || expandedSurface->flags().testFlag(Qt::ExpandedClientAreaHint))
            return;
        // A hidden parent makes IsWindowVisible false even if the platform
        // companion still has WS_VISIBLE. Clear that pending first show too.
        const auto caption = FindWindowExW(target, nullptr, L"_q_titlebar", nullptr);
        if (caption && GetWindowThreadProcessId(caption, nullptr) == GetCurrentThreadId() &&
            (GetWindowLongW(caption, GWL_EXSTYLE) & WS_EX_TRANSPARENT) &&
            (GetWindowLongW(caption, GWL_STYLE) & WS_VISIBLE))
            ShowWindow(caption, SW_HIDE);
    }
    void RestoreExpansion() {
        auto *win = expandedSurface.data();
        expandedSurface.clear();
        if (win && root && root->windowHandle() == win && root->internalWinId() == WId(target) &&
            root->windowFlags().testFlag(Qt::ExpandedClientAreaHint))
            win->setFlag(Qt::ExpandedClientAreaHint, true);
    }
#endif
    bool Busy() const {
        return changing || systemCommands || (childTitles && childTitles->updating()) ||
               (nativeFrame.binding && nativeFrame.busy(nativeFrame.binding));
    }
    HWND target{}, owner{};
    HANDLE ownerProcess{};
    styler::AdapterOwnerWatch ownerWatch;
    QPointer<QWidget> root, central, header, lights, captionGroup;
    QPointer<QWindow> surface;
    QPointer<QLayout> row;
    QPointer<QBoxLayout> clientLayout, lightBox;
    QPointer<LightLayout> group;
    ComposedCaptionFrame clientFrame;
    QList<QMetaObject::Connection> roleWatches;
    QList<QPointer<QAbstractButton>> pendingKeys;
    std::array<SavedButton, SlotCount> saved{};
    std::array<QPointer<Light>, Commands.size()> controls{};
    bool queued{}, changing{}, hoverClose{}, requestGroup{};
    QPointer<QLayout> parentLayout;
    struct TitleAlignment {
        Qt::Alignment saved{}, applied{};
        bool active{};
        bool adjust(QLayout *layout, QLayoutItem *item, bool restore, Qt::Alignment desired = {}) {
            const auto flags = item->alignment();
            const auto horizontal = flags & Qt::AlignHorizontal_Mask;
            if (!active || horizontal != applied)
                saved = horizontal;
            if (restore)
                desired = saved;
            active = !restore;
            applied = desired;
            if (horizontal == desired)
                return false;
            item->setAlignment((flags & ~Qt::AlignHorizontal_Mask) | desired);
            layout->invalidate();
            return true;
        }
    } parentAlignment, rowAlignment;
    unsigned systemCommands{};
    void ResumeOwner() {
        if (Busy())
            return;
#ifdef STYLER_QT_HOST_PLUGIN
        // The property may change inside a button signal or a nested
        // layout transaction. Wait for the outer callback to return.
        if (!withdraw || withdrawalQueued)
            return;
        withdrawalQueued = true;
        QMetaObject::invokeMethod(
            this,
            [this] {
                withdrawalQueued = false;
                if (withdraw && !Busy())
                    Release(this);
            },
            Qt::QueuedConnection);
#else
        ownerWatch.Resume();
#endif
    }

    void ObserveRoot() {
        root->installEventFilter(this);
        surface = root->windowHandle();
        if (surface)
            surface->installEventFilter(this);
    }

    void CancelPresses() {
        if (childTitles)
            childTitles->cancelInput();
        for (const auto &light : controls)
            if (light)
                light->CancelPress();
    }

    void RoleChanged() {
        // A skin may clear and then restore the same name before the
        // queued layout check. End the old gesture on the first change.
        CancelPresses();
        ScheduleReconcile();
    }

    void AlignTitle(bool restore) {
        // The header itself (or its box layout) may be centered inside the
        // window. Preserve vertical alignment and restore the latest app flags.
        auto *parent = restore ? parentLayout.data()
                               : (header && header->parentWidget() ? header->parentWidget()->layout() : nullptr);
        if (parent != parentLayout) {
            parentLayout = parent;
            parentAlignment = {};
        }
        bool changed = false;
        const int index = parent && header ? parent->indexOf(header) : -1;
        if (index >= 0) {
            Qt::Alignment edge{};
            if (header->maximumWidth() < QWIDGETSIZE_MAX)
                edge = EdgeAlignment;
            changed = parentAlignment.adjust(parent, parent->itemAt(index), restore, edge);
        }
        if (row)
            changed |= rowAlignment.adjust(row, row, restore);
        // A header request can arrive after the parent has arranged a
        // centered row. Commit both invalidations before Qt paints it.
        if (changed && parent)
            parent->activate();
        // A queued LayoutRequest can reach us after Qt already arranged
        // the old edge. Commit the new nested group before the next paint.
        if (!restore && row && lightBox && row.data() != lightBox.data())
            row->activate();
        if (restore) {
            parentLayout.clear();
            parentAlignment = rowAlignment = {};
        }
    }

    bool PlaceLights() {
        // Fixed-size siblings leave spare space between every item, even
        // before item zero. Let Qt allocate that space to the layout item,
        // but align the actual widget to its physical left so it never
        // expands over the host's draggable area.
        auto *box = EdgeBox(row, header);
        if (!box)
            return false;
        if (!group)
            return false;
        // Layout margins apply to ordinary items, but not to Qt's
        // separate menuBar slot. Do not use stale pre-show widget positions.
        auto *scope = header->parentWidget();
        auto *parent = scope ? scope->layout() : nullptr;
        const int outside = parent && parent->indexOf(header) >= 0
                                ? scope->contentsMargins().left() + parent->contentsMargins().left()
                                : 0;
        const int left = qMax(0, macdows::QtTitleLight::leadingInset(header, row, box) - outside);
        // Redistribute the original 24 DIP allowance without moving tabs.
        const QMargins padding(left, 0, clientLayout ? 0 : 24 - left, 0);
        if (group->contentsMargins() != padding) {
            CancelPresses();
            group->setContentsMargins(padding);
            // Total padding can stay constant while moving from one side
            // to the other. No resize will force the child layout to run.
            group->activate();
            if (!group || !lights || !row || !header || EdgeBox(row, header) != box)
                return false;
        }
        if (lightBox != box) {
            CancelPresses();
            if (lightBox)
                lightBox->removeWidget(lights);
            lightBox = box;
        }
        const int index = box->indexOf(lights);
        const int edge = LeftIndex(box, header);
        if (index < 0 || index != (edge ? edge - 1 : 0)) {
            CancelPresses();
            if (index >= 0)
                box->removeWidget(lights);
            box->insertWidget(LeftIndex(box, header), lights, 0, EdgeAlignment);
        } else if (box->itemAt(index)->alignment() != EdgeAlignment) {
            CancelPresses();
            box->setAlignment(lights, EdgeAlignment);
        }
        return AtEdge(row, header, lights);
    }

    void RestoreButton(const SavedButton &entry) {
        QObject::disconnect(entry.nameChanged);
        const auto button = entry.button;
        if (!button)
            return;
        button->removeEventFilter(this);
        button->setEnabled(!button->testAttribute(Qt::WA_ForceDisabled));
        if (button)
            button->setHidden(entry.hidden);
        if (button)
            button->setAttribute(Qt::WA_WState_ExplicitShowHide, entry.explicitVisibility);
    }

    static void SuppressVisibility(const SavedButton &entry) {
        entry.button->hide();
        // Leave the explicit flag available for the application's next hide
        // request even while the widget is already hidden by the adapter.
        if (entry.button && !entry.hidden)
            entry.button->setAttribute(Qt::WA_WState_ExplicitShowHide, false);
    }

    static void SuppressInput(QWidget *button) {
        // Qt records the app's explicit enabled choice separately from its
        // effective disabled state (including disables inherited from a parent).
        // Leave the explicit flag available for later app writes and restoration.
        const QPointer live(button);
        const bool explicitlyDisabled = button->testAttribute(Qt::WA_ForceDisabled);
        button->setEnabled(false);
        if (live)
            live->setAttribute(Qt::WA_ForceDisabled, explicitlyDisabled);
    }

    void UpdateLight(size_t slot) {
        if (requestGroup) {
            CancelPresses();
            ScheduleReconcile();
            return;
        }
        // A single maximize button owns both actions unless the title row
        // supplies a distinct restore command. Never dispatch the other action
        // when the app hides or disables the current one.
        const auto light = slot == RestoreSlot ? MaximizeSlot : slot;
        const bool restore = light == MaximizeSlot && saved[RestoreSlot].button && root && root->isMaximized();
        const auto &entry = saved[restore ? RestoreSlot : light];
        if (controls[light])
            controls[light]->SetOriginal(entry.button,
                                         (entry.hidden && !(light == CloseSlot && hoverClose)) ||
                                             (captionGroup && captionGroup->isHidden() &&
                                              captionGroup->testAttribute(Qt::WA_WState_ExplicitShowHide)));
    }

    void SuppressButtons(const TitleRow &title) {
        hoverClose = title.hoverClose;
        requestGroup = title.requestGroup;
        const auto previous = saved;
        std::array<bool, SlotCount> added{};
        for (size_t i = 0; i < saved.size(); ++i) {
            auto *button = title.buttons[i];
            auto &entry = saved[i];
            entry = {};
            if (button) {
                const auto retained =
                    std::find_if(previous.begin(), previous.end(),
                                 [button](const SavedButton &prior) { return prior.button == button; });
                if (retained != previous.end()) {
                    entry = *retained;
                } else {
                    const bool explicitVisibility = button->testAttribute(Qt::WA_WState_ExplicitShowHide);
                    const auto nameChanged = connect(button, &QObject::objectNameChanged, this, &State::RoleChanged);
                    entry = {button, explicitVisibility && button->isHidden(), explicitVisibility, nameChanged, true};
                    added[i] = true;
                }
            }
        }
        for (size_t i = 0; i < controls.size(); ++i) {
            if (requestGroup)
                controls[i]->SetGroup(title);
            else
                UpdateLight(i);
        }
        // Hand off while the original still owns focus. Hiding it first
        // would cause Qt to choose an unrelated widget from the tab chain.
        if (lights && lights->isHidden())
            lights->show();
        for (const auto &light : controls)
            if (light)
                light->HandOffFocus(root, false);
        for (size_t i = 0; i < saved.size(); ++i) {
            auto &entry = saved[i];
            if (!added[i] || !entry.button)
                continue;
            SuppressVisibility(entry);
            if (entry.button)
                SuppressInput(entry.button);
            if (entry.button)
                entry.button->installEventFilter(this);
        }
        for (const auto &entry : previous)
            if (std::find(title.buttons.begin(), title.buttons.end(), entry.button.data()) == title.buttons.end())
                RestoreButton(entry);
    }

    void ObserveCentral(QWidget *scope) {
        auto *next = scope == root ? nullptr : scope;
        if (central == next)
            return;
        if (central)
            central->removeEventFilter(this);
        central = next;
        if (central)
            central->installEventFilter(this);
    }

    Light *CreateLight(int i, bool requests) {
        auto *button = new Light(lights, group, target, i);
        // An application can disconnect a request without a layout event.
        if (requests)
            connect(button, &QAbstractButton::clicked, this, &State::ScheduleReconcile);
        return button;
    }

    bool RepairLights() {
        if (!group || !lights || lights->layout() != group)
            return false;
        bool changed = false;
        for (int i = 0; i < int(controls.size()); ++i) {
            auto &button = controls[i];
            if (button && button->parentWidget() != lights)
                return false;
            auto *item = group->itemAt(i);
            if (button && item && item->widget() == button)
                continue;
            if (!changed)
                CancelPresses();
            changed = true;
            const bool missing = !button;
            if (missing)
                button = CreateLight(i, requestGroup);
            else if (group->indexOf(button) >= 0)
                group->removeWidget(button);
            group->insertWidget(i, button, 0, Qt::AlignVCenter);
            if (!missing)
                continue;
            if (requestGroup) {
                const auto title = FindTitleRow(root, target, clientLayout, lights);
                if (!title.requestGroup || title.header != header)
                    return false;
                button->SetGroup(title);
            } else
                UpdateLight(i);
        }
        // The layout request may already have placed the surviving buttons.
        // Commit the new order now, before the pending backing-store paint.
        if (changed)
            group->activate();
        return true;
    }

    void ClearRow() {
        for (const auto &watch : roleWatches)
            QObject::disconnect(watch);
        roleWatches.clear();
        if (captionGroup)
            captionGroup->removeEventFilter(this);
        captionGroup.clear();
        for (const auto &key : pendingKeys)
            if (key)
                key->removeEventFilter(this);
        pendingKeys.clear();
        if (header)
            header->removeEventFilter(this);
        if (parentLayout || rowAlignment.active)
            AlignTitle(true);
        for (const auto &entry : saved)
            RestoreButton(entry);
        for (const auto &light : controls)
            if (light)
                light->HandOffFocus(root, true);
        saved = {};
        hoverClose = requestGroup = false;
        delete lights.data();
        if (clientLayout && header && header->layout() == clientLayout && !clientLayout->count())
            delete clientLayout.data();
        clientLayout.clear();
        if (clientFrame.guardedWindow)
            clientFrame.Restore(target);
        controls = {};
        header.clear();
        lightBox.clear();
        row.clear();
    }

    bool Reconcile() {
        if (changing)
            return !!lights;
        const styler::QtTitleTransaction<State> transaction(this);
        auto *scope = TitleScope(root);
        ObserveCentral(scope);
        auto title = FindTitleRow(root, target, clientLayout, lights);
        if (title.layout && title.layout == row && lights && title.requestGroup == requestGroup &&
            title.captionGroup == captionGroup) {
            if (!RepairLights() || !PlaceLights()) {
                ClearRow();
                return false;
            }
            if (hoverClose != title.hoverClose || !std::equal(saved.begin(), saved.end(), title.buttons.begin(),
                                                              [](const SavedButton &entry, QWidget *button) {
                                                                  return entry.assigned == bool(button) &&
                                                                         entry.button == button;
                                                              }))
                SuppressButtons(title);
            // A title rebuild may hide children before putting back only
            // application-owned widgets. Respect an ancestor's visibility.
            if (lights->isHidden())
                lights->show();
            AlignTitle(false);
            return true;
        }
        // A page may temporarily repurpose the title as a toolbar. Watch
        // only its name until it becomes a title again, leaving input alone.
        const bool returningClient = clientFrame.guardedWindow != nullptr;
        const QPointer<QWidget> candidate = title.header ? title.header : header.data();
        ClearRow();
        // A skin can publish the replacement in the same layout notification.
        // Re-read only after the old row has released the system caption.
        if (returningClient && root && candidate && candidate->parentWidget() == root)
            title = FindTitleRow(root, target);
        if (!scope || !candidate || (title.header && title.header != candidate) || candidate->parentWidget() != scope)
            return false;
        header = candidate;
        roleWatches.append(connect(header, &QObject::objectNameChanged, this, &State::RoleChanged));
        if (!title.header)
            return false;
        header->installEventFilter(this);
        captionGroup = title.captionGroup;
        if (!title.layout && header->objectName() == TitleRowName)
            captionGroup = header->findChild<QWidget *>("windowControls", Qt::FindDirectChildrenOnly);
        if (captionGroup) {
            captionGroup->installEventFilter(this);
            roleWatches.append(connect(captionGroup, &QObject::objectNameChanged, this, &State::RoleChanged));
            if (!title.layout)
                for (auto *key : captionGroup->findChildren<QAbstractButton *>(QString(), Qt::FindDirectChildrenOnly))
                    roleWatches.append(connect(key, &QObject::objectNameChanged, this, &State::ScheduleReconcile));
        }
        if (title.clientTitle && !title.layout) {
            if (header->layout())
                return false;
            auto *layout = new QHBoxLayout;
            layout->setSizeConstraint(QLayout::SetNoConstraint);
            layout->setContentsMargins(0, 0, 0, 0);
            layout->setSpacing(0);
            header->setLayout(layout);
            if (!header || header->layout() != layout)
                return false;
            clientLayout = layout;
            title.layout = layout;
        }
        if (!title.layout) {
            // Changing objectName alone does not invalidate a Qt layout.
            // Drop these temporary observers as soon as the row is complete.
            const auto type = RequestSignals::Candidate(header) ? RequestSignals::ButtonType(header) : QByteArray{};
            for (auto *view : header->findChildren<QWidget *>(QString(), Qt::FindDirectChildrenOnly)) {
                auto *button = qobject_cast<QAbstractButton *>(view);
                if (!button && view->metaObject()->indexOfSignal("clicked()") < 0)
                    continue;
                roleWatches.append(connect(view, &QObject::objectNameChanged, this, &State::ScheduleReconcile));
                if (!button)
                    continue;
                // Enabling a previously returned key need not invalidate
                // the layout. Listen only while this title is incomplete.
                if (!type.isEmpty() && type == button->metaObject()->className()) {
                    pendingKeys.append(button);
                    button->installEventFilter(this);
                }
            }
            return false;
        }
        row = title.layout;
        lights = new QWidget(header);
        lights->setObjectName("macdowsInjectedLights");
        lights->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
        group = new LightLayout(lights);
        lights->setLayoutDirection(Qt::LeftToRight);
        group->setSpacing(0);
        for (int i = 0; i < int(Commands.size()); ++i) {
            controls[i] = CreateLight(i, title.requestGroup);
            group->addWidget(controls[i], 0, Qt::AlignVCenter);
        }
        if (!PlaceLights()) {
            ClearRow();
            return false;
        }
        SuppressButtons(title);
        if (!lights || !row || !header) {
            ClearRow();
            return false;
        }
        if (title.clientTitle) {
            row->activate();
            // Retire the system proxy last. Keep the app's system menu,
            // resize frame and original QWidget / native handle.
            const auto current = root && root->layout() ? ClientTitle(root, target, clientLayout, lights) : TitleRow{};
            if (!current.clientTitle || current.buttons != title.buttons || !AtEdge(row, header, lights) ||
                std::any_of(saved.begin(), saved.end(),
                            [](const SavedButton &item) {
                                return item.assigned &&
                                       (!item.button || !item.button->isHidden() || item.button->isEnabled());
                            }) ||
                !clientFrame.RetireProxy(target)) {
                ClearRow();
                return false;
            }
        }
        lights->installEventFilter(this);
        AlignTitle(false);
        return true;
    }

    void ScheduleReconcile() {
        if (queued || childOnly)
            return;
        queued = true;
        QMetaObject::invokeMethod(
            this,
            [this] {
                queued = false;
                Reconcile();
            },
            Qt::QueuedConnection);
    }

    bool eventFilter(QObject *watched, QEvent *event) override {
        if (watched == surface) {
            // A transient dialog can block a floating panel only through Qt.
            if (event->type() == QEvent::WindowBlocked || event->type() == QEvent::WindowDeactivate ||
                event->type() == QEvent::Hide)
                CancelPresses();
            return false;
        }
        // A floating tool can maximize without changing its close button,
        // title layout or HWND. Retire the press synchronously, even during
        // a layout transaction or a round trip before the next paint.
        if (root && watched == root && event->type() == QEvent::WindowStateChange) {
            const auto previous = static_cast<QWindowStateChangeEvent *>(event)->oldState();
            const auto presentation = Qt::WindowMinimized | Qt::WindowMaximized | Qt::WindowFullScreen;
            if ((previous ^ root->windowState()) & presentation)
                CancelPresses();
        }
        // The title can move inside its host without any native frame change.
        if ((event->type() == QEvent::Move || event->type() == QEvent::Resize) &&
            (watched == root || watched == header))
            CancelPresses();
        // A skin can hide just the header and show it again inside
        // released(). The top-level HWND never receives WM_SHOWWINDOW.
        if (watched == header && event->type() == QEvent::Hide)
            CancelPresses();
        if (changing)
            return false;
        if (watched == captionGroup) {
            switch (event->type()) {
            case QEvent::Hide:
            case QEvent::HideToParent:
            case QEvent::ShowToParent:
            case QEvent::EnabledChange:
                CancelPresses();
                for (size_t i = 0; i < controls.size(); ++i)
                    UpdateLight(i);
                break;
            case QEvent::ChildAdded:
            case QEvent::ChildRemoved:
            case QEvent::ParentChange:
            case QEvent::StyleChange:
                RoleChanged();
                break;
            case QEvent::LayoutRequest:
                Reconcile();
                break;
            default:
                break;
            }
        } else if (watched == lights) {
            if (event->type() == QEvent::LayoutRequest) {
                const styler::QtTitleTransaction<State> transaction(this);
                if (!RepairLights())
                    ScheduleReconcile();
            } else if (event->type() == QEvent::ChildRemoved ||
                       (event->type() == QEvent::HideToParent && lights->isHidden())) {
                ScheduleReconcile();
            }
        } else if (watched == root || watched == central || watched == header) {
            switch (event->type()) {
            case QEvent::DynamicPropertyChange:
                if (watched == root && static_cast<QDynamicPropertyChangeEvent *>(event)->propertyName() == CloseStrip)
                    RoleChanged();
                break;
            case QEvent::WindowStateChange:
                if (watched == root && !root->windowFlags().testFlag(Qt::FramelessWindowHint))
                    ScheduleReconcile();
                if (watched == root && saved[RestoreSlot].button)
                    UpdateLight(MaximizeSlot);
                break;
            case QEvent::Show:
            case QEvent::LayoutRequest:
                Reconcile();
                break;
            case QEvent::LayoutDirectionChange:
                CancelPresses();
                ScheduleReconcile();
                // Qt has already switched direction. A pending paint can
                // precede both LayoutRequest and the queued role check.
                if (watched == header && row && header->layout() == row && lights && lights->parentWidget() == header &&
                    EdgeBox(row, header)) {
                    const styler::QtTitleTransaction<State> transaction(this);
                    if (PlaceLights() && row)
                        row->activate();
                }
                break;
            case QEvent::ChildAdded:
                if (requestGroup && watched == header)
                    CancelPresses();
#ifndef STYLER_QT_HOST_PLUGIN
                // ChildAdded can run during construction. Defer type and
                // layout checks to the child's first non-spontaneous Show.
                if (watched == root) {
                    auto *child = static_cast<QChildEvent *>(event)->child();
                    if (child->isWidgetType())
                        child->installEventFilter(&ownedShows);
                }
#endif
                [[fallthrough]];
            case QEvent::StyleChange:
            case QEvent::ChildRemoved:
            case QEvent::ParentChange:
                if (event->type() == QEvent::ParentChange || (requestGroup && watched == header))
                    CancelPresses();
                // ChildAdded also fires inside constructors. Inspect once the
                // app finishes publishing the new widgets and layout items.
                ScheduleReconcile();
                break;
            default:
                break;
            }
        } else if (event->type() == QEvent::Show || event->type() == QEvent::ShowToParent ||
                   event->type() == QEvent::HideToParent || event->type() == QEvent::EnabledChange) {
            if (!pendingKeys.isEmpty()) {
                ScheduleReconcile();
                return false;
            }
            for (size_t i = 0; i < saved.size(); ++i) {
                auto &entry = saved[i];
                if (watched != entry.button)
                    continue;
                const styler::QtTitleTransaction<State> transaction(this);
                if (event->type() == QEvent::EnabledChange) {
                    if (entry.button->isEnabled())
                        SuppressInput(entry.button);
                    UpdateLight(i);
                } else if (event->type() == QEvent::HideToParent) {
                    if (entry.button->isHidden() && entry.button->testAttribute(Qt::WA_WState_ExplicitShowHide)) {
                        entry.hidden = true;
                        entry.explicitVisibility = true;
                        UpdateLight(i);
                    }
                } else if (!entry.button->isHidden()) {
                    // ShowToParent also fires when the application's title row is hidden.
                    entry.hidden = false;
                    entry.explicitVisibility = entry.button->testAttribute(Qt::WA_WState_ExplicitShowHide);
                    SuppressVisibility(entry);
                    UpdateLight(i);
                }
                break;
            }
        }

        return false;
    }
};

LRESULT CALLBACK Subclass(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);

State *Live(HWND window) {
    return styler::QtTitleLease<State>::Find(window);
}

void Release(State *s) {
    s->lease.Clear();
    const auto window = s->target;
    s->ownerWatch.Stop();
    RemoveWindowSubclass(window, Subclass, SubclassId);
    s->changing = true;
    if (s->nativeFrame.binding)
        s->nativeFrame.release(s->nativeFrame.binding);
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
    s->RestoreExpansion();
#endif
    if (s->childTitles)
        s->childTitles->stop();
    if (s->childOnly)
        RemovePropW(window, styler::chrome::OriginalTitleProperty);
    if (s->surface)
        s->surface->removeEventFilter(s);
    if (s->root)
        s->root->removeEventFilter(s);
    s->ObserveCentral(nullptr);
    s->ClearRow();
#ifdef STYLER_QT_HOST_PLUGIN
    if (GetPropW(window, styler::OwnerProperty) == window) {
        if (s->childOnly && GetPropW(window, styler::RequestProperty) == window)
            RemovePropW(window, styler::RequestProperty);
        RemovePropW(window, styler::InlineProperty);
        RemovePropW(window, styler::AdapterProperty);
        RemovePropW(window, styler::OwnerProperty);
    }
#else
    RemovePropW(window, styler::QtOwnedPendingProperty);
    RemovePropW(window, styler::InlineProperty);
    RemovePropW(window, styler::OwnerProperty);
    RemovePropW(window, styler::AdapterProperty);
    RemovePropW(window, styler::AttachTimingProperty);
    RemovePropW(window, styler::SynchronousStartupProperty);
    CloseHandle(s->ownerProcess);
#endif
    delete s;
}

LRESULT DispatchWidgets(HWND window, UINT message, WPARAM param, LPARAM data, DWORD_PTR reference) {
    auto *s = reinterpret_cast<State *>(reference);
    if (message == styler::QueryMessage())
        return styler::Acknowledged;
    if (message == styler::DetachMessage()) {
        if (!s->ownerProcess || reinterpret_cast<HWND>(param) != s->owner || !s->ownerWatch.Matches(data))
            return 0;
        if (s->Busy())
            return styler::TransitionBusy;
        Release(s);
        return styler::Acknowledged;
    }
    if (message == styler::DiagnosticMessage()) {
        const auto scale = [window](int n) { return MulDiv(n, GetDpiForWindow(window), 96); };
        switch (static_cast<styler::Metric>(param)) {
        case styler::Metric::AdapterMode:
            return WidgetsAdapterId;
        case styler::Metric::InlineWidth:
            return s->lights ? scale(s->lights->width()) : 0;
        case styler::Metric::InlineHeight:
            return s->lights ? scale(s->lights->height()) : 0;
        case styler::Metric::InlineKind:
            return s->childOnly ? 0 : InlineKind;
        case styler::Metric::InlineOriginalButtonsVisible:
        case styler::Metric::InlineOriginalButtonsEnabled: {
            const bool enabled = static_cast<styler::Metric>(param) == styler::Metric::InlineOriginalButtonsEnabled;
            int count{};
            for (const auto &entry : s->saved)
                count += entry.button && (enabled ? entry.button->isEnabled() : !entry.button->isHidden());
            return count;
        }
        default:
            return 0;
        }
    }
    if (s->ownerWatch.Take(message, param, data)) {
        if (s->ownerWatch.ReleaseRequested() || !IsWindow(s->owner) ||
            WaitForSingleObject(s->ownerProcess, 0) != WAIT_TIMEOUT) {
            if (s->Busy())
                s->ownerWatch.Defer();
            else
                Release(s);
        }
        return 0;
    }
    if (message == WM_NCDESTROY) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
        s->expandedSurface.clear();
#endif
        Release(s);
        return DefSubclassProc(window, message, param, data);
    }
    if (s->clientFrame.guardedWindow && data) {
        if ((message == WM_GETMINMAXINFO && s->clientFrame.DefaultFrame(window)) ||
            (message == WM_STYLECHANGING && int(param) == GWL_STYLE)) {
            // A nested event loop can replace both HWND and state. Check
            // the original QObject and its GUI-thread lease after dispatch.
            const auto attached = [window, state = QPointer<State>(s)] {
                return state && Live(window) == state.data();
            };
            if (message == WM_GETMINMAXINFO)
                return s->clientFrame.AfterLimits(window, param, data, attached);
            return NativeCaptionFrame::AfterStyle(window, param, data, attached,
                                                  [s](STYLESTRUCT &style) { s->clientFrame.GuardRefresh(style); });
        }
    }
    if (message == WM_SYSCOMMAND) {
        ++s->systemCommands;
        const auto result = DefSubclassProc(window, message, param, data);
        if (auto *live = Live(window); live == s && live->systemCommands) {
            --live->systemCommands;
            live->ResumeOwner();
        }
        return result;
    }
    if (styler::QtTitleInputInterrupted(message, param, data))
        s->CancelPresses();
    bool layoutStyleChanged = false;
    if (message == WM_STYLECHANGED && data) {
        const auto &styles = *reinterpret_cast<const STYLESTRUCT *>(data);
        // Qt handles sizing and painting for maximize and minimize. These
        // state bits alone do not change the title layout or command availability.
        const DWORD stateBits = static_cast<int>(param) == GWL_STYLE ? WS_MAXIMIZE | WS_MINIMIZE : 0;
        layoutStyleChanged = ((styles.styleOld ^ styles.styleNew) & ~stateBits) != 0;
        if (layoutStyleChanged && !s->changing)
            s->ScheduleReconcile();
    }
    if (s->lights && (message == WM_ENABLE || layoutStyleChanged || message == WM_INITMENU))
        for (const auto &button : s->controls)
            if (button)
                button->update();
    return DefSubclassProc(window, message, param, data);
}

LRESULT CALLBACK Subclass(HWND window, UINT message, WPARAM param, LPARAM data, UINT_PTR, DWORD_PTR reference) {
    auto *s = reinterpret_cast<State *>(reference);
    return s->clientFrame.Route(
        window, message, param, data, [&] { return DispatchWidgets(window, message, param, data, reference); },
        [&] { return Live(window) == s; });
}

QWidget *Root(HWND window) {
    auto *app = QCoreApplication::instance();
    if (!app || app->thread() != QThread::currentThread())
        return nullptr;
    auto *root = QWidget::find(WId(window));
    return root && root->isWindow() ? root : nullptr;
}
} // namespace

#ifndef STYLER_QT_HOST_PLUGIN
extern "C" __declspec(dllexport) DWORD WINAPI MacdowsTitleLayoutProbeV1(const styler::AdapterContextV1 *context) {
    if (!styler::ValidContext(context))
        return ERROR_INVALID_PARAMETER;
    auto *root = Root(context->window);
    const auto title = FindTitleRow(root, context->window);
    if (title.layout || title.clientTitle)
        return ERROR_SUCCESS;
    return root && !root->windowFlags().testFlag(Qt::FramelessWindowHint) && ChildTitleHost(root, context)
               ? ERROR_SUCCESS
               : ERROR_NOT_SUPPORTED;
}

#ifdef STYLER_QT_LIVE_DOCK
// Read-only. A named or merely owned tool is insufficient: require the
// exact native dock and a registered Qt slot on the same pending main frame.
extern "C" __declspec(dllexport) DWORD WINAPI MacdowsTitleLayoutPendingDockV1(const styler::AdapterContextV1 *context) {
    if (!styler::ValidContext(context) || context->adapterId != WidgetsAdapterId)
        return ERROR_INVALID_PARAMETER;
    auto *dock = qobject_cast<QDockWidget *>(Root(context->window));
    auto parent = *context;
    parent.window = GetWindow(context->window, GW_OWNER);
    auto *frame = qobject_cast<QMainWindow *>(Root(parent.window));
    if (!dock || !frame || frame->windowFlags().testFlag(Qt::FramelessWindowHint) || dock->parentWidget() != frame ||
        !macdows::StockDockTitle::inLayout(frame, dock) ||
        !dock->features().testFlag(QDockWidget::DockWidgetClosable) ||
        !macdows::StockDockTitle::nativeToolFlags(dock) || !macdows::LiveDockCaption::eligible(dock) ||
        ChildTitleHost(frame, &parent) != frame)
        return ERROR_NOT_SUPPORTED;
    return ERROR_SUCCESS;
}
#endif

// Windows can report WS_VISIBLE before Qt has exposed or painted the
// widget. A previously painted, minimized or non-raster window is ineligible.
extern "C" __declspec(dllexport) DWORD WINAPI
MacdowsTitleLayoutBeforeFirstPaintV1(const styler::AdapterContextV1 *context) {
    if (!styler::ValidContext(context))
        return ERROR_INVALID_PARAMETER;
    auto *root = Root(context->window);
    if (!root || !root->isVisible() || root->isMinimized() || root->testAttribute(Qt::WA_PaintOnScreen) ||
        root->testAttribute(Qt::WA_WState_InPaintEvent))
        return ERROR_CANCELLED;
    const auto *surface = root->windowHandle();
    const auto *store = root->backingStore();
    if (!surface || surface->isExposed() || !store || store->window() != surface || !store->size().isEmpty())
        return ERROR_CANCELLED;
    const auto type = surface->surfaceType();
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
    // Qt 5's ordinary QWidgetWindow on Windows also uses a raster backing
    // store on RasterGLSurface. A pure OpenGL surface still has no proof.
    if (type == QSurface::RasterGLSurface)
        return ERROR_SUCCESS;
#endif
    return type == QSurface::RasterSurface ? ERROR_SUCCESS : ERROR_CANCELLED;
}

#endif // controller-only probes

// A standalone QWidget may own either a tab form or a single raster
// canvas. In both cases only the system frame is ours to change.
static bool StandaloneWidget(QWidget *root) {
    if (root->parentWidget() || !root->windowHandle() || root->windowHandle()->transientParent() ||
        qobject_cast<QDialog *>(root) || qobject_cast<QDockWidget *>(root) || root->testAttribute(Qt::WA_PaintOnScreen))
        return false;
    if (!root->layout()) {
        // A child widget or embedded native view needs its own layout
        // contract. Independent popup menus do not belong to the canvas.
        auto *surface = root->windowHandle();
        auto type = surface->surfaceType();
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
        if (type == QSurface::RasterGLSurface && root->backingStore() && root->backingStore()->window() == surface)
            type = QSurface::RasterSurface;
#endif
        if (type != QSurface::RasterSurface || !root->mask().isEmpty() ||
            !root->windowFlags().testFlag(Qt::WindowMinMaxButtonsHint))
            return false;
        for (auto *object : root->children())
            if (auto *child = qobject_cast<QWidget *>(object); child && !child->isWindow())
                return false;
        for (auto *object : surface->children())
            if (qobject_cast<QWindow *>(object))
                return false;
        return true;
    }
    // Only a tab directly managed by the form identifies a tabbed body.
    auto *layout = qobject_cast<QVBoxLayout *>(root->layout());
    if (!layout || layout->menuBar() || !layout->isEnabled())
        return false;
    for (int i = 0; i < layout->count(); ++i) {
        auto *item = layout->itemAt(i);
        auto *tabs = item ? qobject_cast<QTabWidget *>(item->widget()) : nullptr;
        if (tabs && tabs->parentWidget() == root && !tabs->isWindow() && !tabs->isHidden())
            return true;
    }
    return false;
}

// A Qt menu bar belongs to the client area. Leave it and the central
// widget untouched. A native HMENU is handled by the native frame host.
static bool NativeFrame(QWidget *root, const styler::AdapterContextV1 *ctx) {
    if (!root || ctx->adapterId != WidgetsAdapterId)
        return false;
    const bool tool = root->windowType() == Qt::Tool;
    const bool dialog = (tool || root->windowType() == Qt::Dialog) && qobject_cast<QDialog *>(root);
    if (tool) {
        // A floating toolbar and an owned dialog share the same HWND class.
        // A tool can be parented to an editor inside a modal dialog. Resolve
        // its nearest Qt window without forcing native handles on the editor.
        auto *parent = root->parentWidget();
        auto *owner = parent ? parent->window() : nullptr;
        if (!dialog || !owner || owner == root || !owner->internalWinId() ||
            !(qobject_cast<QMainWindow *>(owner) || qobject_cast<QDialog *>(owner)) ||
            GetWindow(ctx->window, GW_OWNER) != reinterpret_cast<HWND>(owner->internalWinId()))
            return false;
    }
    if (!dialog) {
        if (root->windowType() != Qt::Window)
            return false;
        if (!qobject_cast<QMainWindow *>(root)) {
            if (GetMenu(ctx->window))
                return false;
            if (const auto owner = GetWindow(ctx->window, GW_OWNER)) {
                // Modeless preview owned by a Qt main window.
                if (root->metaObject() != &QWidget::staticMetaObject ||
                    GetWindowThreadProcessId(owner, nullptr) != GetCurrentThreadId() ||
                    !qobject_cast<QMainWindow *>(Root(owner)))
                    return false;
            } else if (!StandaloneWidget(root))
                return false;
        }
    }
    if (root->isFullScreen() || root->testAttribute(Qt::WA_TranslucentBackground) ||
#ifndef STYLER_QT_HOST_PLUGIN
        GetModuleHandleW(L"WindowChangerMdi.dll") ||
#endif
        GetPropW(ctx->window, styler::chrome::OriginalTitleProperty) || (dialog && GetMenu(ctx->window)))
        return false;
    const auto flags = root->windowFlags();
    if ((flags & Qt::FramelessWindowHint) || !(flags & Qt::WindowTitleHint) || !(flags & Qt::WindowSystemMenuHint) ||
        !(flags & Qt::WindowCloseButtonHint))
        return false;
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
    if (flags & Qt::ExpandedClientAreaHint) {
        // The standard QMainWindow layout already leaves the platform's
        // safe area free. An opted-out layout may own controls in that row.
        auto *win = root->windowHandle();
        if (!qobject_cast<QMainWindow *>(root) || !win || !win->flags().testFlag(Qt::ExpandedClientAreaHint) ||
            !root->testAttribute(Qt::WA_ContentsMarginsRespectsSafeArea) ||
            root->testAttribute(Qt::WA_LayoutOnEntireRect))
            return false;
        // Reject conflicting business commands before changing the platform
        // title. The frame checks again after synchronous Qt callbacks.
        using styler::NativeMenuRow;
        if (const auto menu = GetMenu(ctx->window);
            menu && !NativeMenuRow::Accepts(menu, NativeMenuRow::firstCommand, NativeMenuRow::titleCommand))
            return false;
    }
#elif QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
    if (flags & Qt::ExpandedClientAreaHint)
        return false;
#endif
    const DWORD style = GetWindowLongW(ctx->window, GWL_STYLE);
    const DWORD ex = GetWindowLongW(ctx->window, GWL_EXSTYLE);
    // Keep the real help command separate from the close action. Windows
    // only displays a question mark without minimize/maximize boxes.
    if ((ex & WS_EX_CONTEXTHELP) &&
        (!dialog || !(flags & Qt::WindowContextHelpButtonHint) || (style & (WS_MINIMIZEBOX | WS_MAXIMIZEBOX))))
        return false;
    // QWindowsWindow can use WS_POPUP even for a standard Qt::Window.
    if (tool != bool(ex & WS_EX_TOOLWINDOW) ||
        (tool && ((style & (WS_MINIMIZEBOX | WS_MAXIMIZEBOX)) || (ex & (WS_EX_CONTEXTHELP | WS_EX_APPWINDOW)))))
        return false;
    return (style & (WS_CHILD | WS_CAPTION | WS_SYSMENU)) == (WS_CAPTION | WS_SYSMENU) &&
           !(ex & (WS_EX_NOACTIVATE | WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOREDIRECTIONBITMAP));
}

// Both the packaged Qt plugin and the controller use the same native
// title implementation. Keep the transaction alive across synchronous
// platform callbacks, even when the host destroys its HWND during Show.
static DWORD OpenWidgetsFrame(State *s, const styler::AdapterContextV1 *context, styler::OpenNativeFrameV1 open) {
    const auto window = context->window;
    auto *root = s->root.data();
    s->nativeFrame.host = s;
    s->nativeFrame.resume = [](void *p) { static_cast<State *>(p)->ResumeOwner(); };
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
    if (root->windowFlags().testFlag(Qt::ExpandedClientAreaHint)) {
        // Let the platform plugin retire its own secondary title and
        // release the safe area. QWidget keeps the application's flags.
        s->expandedSurface = root->windowHandle();
        s->RetireExpansion();
        if (Live(window) != s)
            return ERROR_CANCELLED;
        if (!s->expandedSurface || s->expandedSurface->flags().testFlag(Qt::ExpandedClientAreaHint)) {
            Release(s);
            return ERROR_NOT_SUPPORTED;
        }
    }
#endif
    const auto result = open(context, &s->nativeFrame);
    if (Live(window) != s)
        return ERROR_CANCELLED;
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
    if (result != ERROR_SUCCESS) {
        s->RestoreExpansion();
        if (Live(window) != s)
            return ERROR_CANCELLED;
    } else if (s->expandedSurface) {
        // A style reload can copy the widget flags back to QWindow.
        // Remove only the expansion bit before the next paint.
        QObject::connect(s->expandedSurface.data(), &QWindow::flagsChanged, s, [s](Qt::WindowFlags flags) {
            if (!(flags & Qt::ExpandedClientAreaHint) || s->changing || !s->nativeFrame.binding ||
                !s->expandedSurface || !s->root || s->root->windowHandle() != s->expandedSurface ||
                !(s->root->windowFlags() & Qt::ExpandedClientAreaHint))
                return;
            const styler::QtTitleTransaction<State> transaction(s);
            s->RetireExpansion();
        });
    }
#endif
    return result;
}

#ifndef STYLER_QT_HOST_PLUGIN
static DWORD AttachWidgets(const styler::AdapterContextV1 *context, styler::OpenNativeFrameV1 open) {
    if (!styler::ValidContext(context))
        return ERROR_INVALID_PARAMETER;
    const auto window = context->window;
    if (auto *state = Live(window))
        return state->owner == context->owner ? ERROR_SUCCESS : ERROR_ALREADY_EXISTS;
    auto *root = Root(window);
    if (!root)
        return ERROR_NOT_SUPPORTED;
    DWORD pid{};
    GetWindowThreadProcessId(context->owner, &pid);
    const auto process = OpenProcess(SYNCHRONIZE, FALSE, pid);
    if (!process)
        return GetLastError();
    const bool native = open && NativeFrame(root, context);
    QPointer<QMainWindow> emptyFrame;
    auto *children = ChildTitleHost(root, context, native ? &emptyFrame : nullptr);
    auto *s = new State;
    s->childOnly = native || (children && !root->windowFlags().testFlag(Qt::FramelessWindowHint));
    s->lease.Link(window, s);
    s->target = window;
    s->owner = context->owner;
    s->root = root;
    s->ownerProcess = process;
    if (!SetWindowSubclass(window, Subclass, SubclassId, reinterpret_cast<DWORD_PTR>(s)) ||
        !s->ownerWatch.Start(window, process, context->owner) ||
        !SetPropW(window, styler::OwnerProperty, context->owner) ||
        !SetPropW(window, s->childOnly ? styler::chrome::OriginalTitleProperty : styler::InlineProperty,
                  reinterpret_cast<HANDLE>(s->childOnly ? 2 : InlineKind))) {
        const auto error = GetLastError();
        Release(s);
        return error ? error : ERROR_NOT_SUPPORTED;
    }
    if (!s->childOnly && !s->Reconcile()) {
        Release(s);
        return ERROR_NOT_SUPPORTED;
    }
    // Native and frameless main windows both own floating docks. Register
    // before either native success return, while the root is still available.
    for (auto *child : root->findChildren<QWidget *>(QString(), Qt::FindDirectChildrenOnly))
        if ((child->isWindow() && !child->isVisible()) || qobject_cast<QDockWidget *>(child))
            child->installEventFilter(&s->ownedShows);
    if (native) {
        const styler::QtTitleTransaction<State> transaction(s);
        const auto result = OpenWidgetsFrame(s, context, open);
        if (Live(window) != s)
            return result == ERROR_NOT_SUPPORTED ? result : ERROR_CANCELLED;
        if (result != ERROR_SUCCESS && !children) {
            Release(s);
            return result;
        }
        if (!children)
            children = emptyFrame.data();
        if (!children)
            return ERROR_SUCCESS;
    }
    if (children) {
        s->childTitles = new macdows::MainWindowTitles(children, [s] { s->ResumeOwner(); });
        s->childTitles->start();
        if (Live(window) != s)
            return ERROR_CANCELLED;
        if (s->childOnly)
            return ERROR_SUCCESS;
    }
    s->ObserveRoot();
    if (auto *dock = qobject_cast<QDockWidget *>(root)) {
        // featuresChanged can revoke and restore the title in a single
        // signal stack, even inside released() before clicked(). Retire
        // that gesture immediately and still coalesce the layout work.
        QObject::connect(dock, &QDockWidget::featuresChanged, s, [s](QDockWidget::DockWidgetFeatures features) {
            if (!features.testFlag(QDockWidget::DockWidgetClosable) ||
                features.testFlag(QDockWidget::DockWidgetVerticalTitleBar))
                s->CancelPresses();
            s->ScheduleReconcile();
        });
        QObject::connect(dock, &QDockWidget::topLevelChanged, s, &State::RoleChanged);
    }
    if (s->row)
        s->row->activate();
    return ERROR_SUCCESS;
}

extern "C" __declspec(dllexport) DWORD WINAPI MacdowsTitleLayoutAttachV1(const styler::AdapterContextV1 *ctx) {
    return AttachWidgets(ctx, nullptr);
}

extern "C" __declspec(dllexport) DWORD WINAPI MacdowsTitleLayoutWithFrameV1(const styler::AdapterContextV1 *ctx,
                                                                            styler::OpenNativeFrameV1 open) {
    if (open)
        return AttachWidgets(ctx, open);
    if (!styler::ValidContext(ctx))
        return ERROR_INVALID_PARAMETER;
    if (NativeFrame(Root(ctx->window), ctx))
        return ERROR_SUCCESS;
    return MacdowsTitleLayoutProbeV1(ctx);
}

namespace {
bool OwnedShows::eventFilter(QObject *watched, QEvent *event) {
    if (event->type() != QEvent::Show || event->spontaneous())
        return false;
    auto *child = qobject_cast<QWidget *>(watched);
    auto *dock = qobject_cast<QDockWidget *>(watched);
    auto *s = parentState;
    // Docking can destroy the native tool window. Watch this one dock's
    // normal Show events across later floats while it remains a direct child.
    if (!dock || dock->parentWidget() != s->root)
        watched->removeEventFilter(this);
    if (!child || !child->isWindow() || child->parentWidget() != s->root || s->changing ||
        (dock ? !dock->isFloating() || !dock->titleBarWidget()
              : child->windowType() != Qt::Window && child->windowType() != Qt::Dialog))
        return false;

    using namespace styler;
    const auto window = reinterpret_cast<HWND>(child->internalWinId());
    const auto controller = static_cast<HWND>(GetPropW(s->owner, HostParentProperty));
    const auto adapter = GetPropW(s->target, AdapterProperty);
    if (!window || !controller || GetPropW(controller, AutomaticDialogsProperty) != controller ||
        GetPropW(s->target, OwnerProperty) != s->owner || adapter != reinterpret_cast<HANDLE>(WidgetsAdapterId) ||
        GetWindow(window, GW_OWNER) != s->target || IsWindowVisible(window) || IsIconic(window) ||
        GetWindowThreadProcessId(window, nullptr) != GetCurrentThreadId() ||
        (GetWindowLongPtrW(window, GWL_EXSTYLE) & (WS_EX_NOACTIVATE | (dock ? 0 : WS_EX_TOOLWINDOW))) ||
        GetPropW(window, OwnerProperty) || GetPropW(window, RequestProperty) || GetPropW(window, AdapterProperty))
        return false;

    AdapterContextV1 context;
    context.window = window;
    context.owner = s->owner;
    context.adapterId = WidgetsAdapterId;
    if (MacdowsTitleLayoutProbeV1(&context) != ERROR_SUCCESS || !SetPropW(window, AdapterProperty, adapter))
        return false;
    const styler::QtTitleTransaction<State> transaction(s);
    if (MacdowsTitleLayoutAttachV1(&context) != ERROR_SUCCESS) {
        RemovePropW(window, AdapterProperty);
        return false;
    }
    // The host collects siblings on its next count or restore request. No
    // cross-process wait on the GUI thread, even for a nested modal loop.
    if (GetPropW(controller, AutomaticDialogsProperty) != controller ||
        !SetPropW(window, AttachTimingProperty, reinterpret_cast<HANDLE>(1)) ||
        !SetPropW(s->target, QtOwnedPendingProperty, s->owner)) {
        if (auto *state = Live(window))
            Release(state);
    }
    return false;
}
} // namespace

#else
#include <QApplication>
namespace {
class TitleHosts final : public QObject {
    styler::OpenNativeFrameV1 open{};
    void startFrame(QWidget *root, HWND window) {
        using namespace styler;
        AdapterContextV1 ctx;
        ctx.owner = ctx.window = window;
        ctx.adapterId = WidgetsAdapterId;
        if (!open || !NativeFrame(root, &ctx))
            return;
        auto *state = new State;
        QPointer<State> alive(state);
        state->lease.Link(window, state);
        state->target = state->owner = window;
        state->root = root;
        state->childOnly = true;
        // This is a self-owned GUI-thread transaction. The two child plugins
        // keep their own layouts and never register a second controller.
        if (!SetWindowSubclass(window, Subclass, SubclassId, reinterpret_cast<DWORD_PTR>(state)) ||
            !SetPropW(window, OwnerProperty, window) ||
            !SetPropW(window, AdapterProperty, reinterpret_cast<HANDLE>(WidgetsAdapterId)) ||
            !SetPropW(window, chrome::OriginalTitleProperty, reinterpret_cast<HANDLE>(2)) ||
            !SetPropW(window, RequestProperty, window)) {
            Release(state);
            return;
        }
        const QtTitleTransaction<State> transaction(state);
        const auto result = OpenWidgetsFrame(state, &ctx, open);
        if (GetPropW(window, RequestProperty) == window && GetPropW(window, OwnerProperty) == window)
            RemovePropW(window, RequestProperty);
        if (!alive || Live(window) != state)
            return;
        if (result != ERROR_SUCCESS) {
            Release(state);
            return;
        }
        RemovePropW(window, chrome::OriginalTitleProperty);
    }

    bool eventFilter(QObject *object, QEvent *event) override {
        const bool show = event->type() == QEvent::Show && !event->spontaneous();
        if (!show && (event->type() != QEvent::DynamicPropertyChange ||
                      static_cast<QDynamicPropertyChangeEvent *>(event)->propertyName() != OptOut))
            return false;
        auto *root = qobject_cast<QWidget *>(object);
        if (!root || !root->isWindow())
            return false;
        const auto hwnd = reinterpret_cast<HWND>(root->internalWinId());
        if (!hwnd || Root(hwnd) != root)
            return false;
        if (auto *s = Live(hwnd)) {
            if (!show) {
                s->withdraw = root->property(OptOut).toBool();
                if (s->withdraw) {
                    s->CancelPresses();
                    s->ResumeOwner();
                }
            }
            return false;
        }
        // Show precedes native visibility. A visible window can only be
        // taken back by an explicit property change from the host.
        using namespace styler;
        const bool ownedTool = open && root->windowType() == Qt::Tool && qobject_cast<QDialog *>(root);
        if (root->property(OptOut).toBool() ||
            (!ownedTool && root->windowType() != Qt::Window && root->windowType() != Qt::Dialog) ||
            (show ? !!IsWindowVisible(hwnd) : !root->isVisible()) || IsIconic(hwnd) ||
            (GetWindowLongPtrW(hwnd, GWL_EXSTYLE) &
             (ownedTool ? WS_EX_NOACTIVATE : WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE)) ||
            GetPropW(hwnd, OwnerProperty) || GetPropW(hwnd, OwnerLeaseProperty) || GetPropW(hwnd, RequestProperty) ||
            GetPropW(hwnd, InlineProperty) || GetPropW(hwnd, AdapterProperty) || GetPropW(hwnd, PendingShowProperty) ||
            GetPropW(hwnd, chrome::OriginalTitleProperty) || GetPropW(hwnd, SynchronousStartupProperty))
            return false;
        const auto title = ownedTool ? TitleRow{} : FindTitleRow(root, hwnd);
        if (!title.layout && !title.clientTitle) {
            startFrame(root, hwnd);
            return false;
        }

        auto *s = new State;
        QPointer<State> alive(s);
        s->lease.Link(hwnd, s);
        s->target = s->owner = hwnd;
        s->root = root;
        if (!SetWindowSubclass(hwnd, Subclass, SubclassId, reinterpret_cast<DWORD_PTR>(s)) ||
            !SetPropW(hwnd, OwnerProperty, hwnd) ||
            !SetPropW(hwnd, AdapterProperty, reinterpret_cast<HANDLE>(WidgetsAdapterId)) ||
            !SetPropW(hwnd, InlineProperty, reinterpret_cast<HANDLE>(InlineKind)) || !s->Reconcile()) {
            if (alive)
                Release(s);
            return false;
        }
        if (!alive || !s->root)
            return false;
        s->ObserveRoot();
        if (s->row)
            s->row->activate();
        return false;
    }

  public:
    explicit TitleHosts(styler::OpenNativeFrameV1 factory) : open(factory) {
        qApp->installEventFilter(this);
    }
};
} // namespace

namespace macdows {
QObject *createTitleHosts(styler::OpenNativeFrameV1 opener) {
    return macdows::childTitleVersion() ? new TitleHosts(opener) : nullptr;
}
} // namespace macdows
#endif
