#include "adapter-api.h"
#include "adapter-owner-watch.h"
#include "qt-title-leases.h"
#include "startup-window-role.h"
#include <commctrl.h>
#include "native-frame-link.h"
#include <QGuiApplication>
#include <QKeyEvent>
#include <QPointer>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QMetaMethod>
#include <QtQml/private/qqmlbinding_p.h>
#include <QtQuick/private/qquickaccessibleattached_p.h>
#include <QtQml/private/qqmlproperty_p.h>
#include <QQuickItem>
#include <QQuickWindow>
#include <QQuickView>
#include <QtQuick/private/qquickanchors_p_p.h>
#include <QtQuick/private/qquickitem_p.h>
#include <QtQuick/private/qquickloader_p.h>
#include <algorithm>
#include <QThread>
#include <array>

namespace {
constexpr UINT_PTR SubclassId = 0x4D435151;
constexpr std::array Names{"closeButton", "minimizeButton", "maximizeButton"};

QQuickWindow *QuickWindow(HWND hwnd) {
    auto *app = qobject_cast<QGuiApplication *>(QCoreApplication::instance());
    if (!app || app->thread() != QThread::currentThread())
        return nullptr;
    for (auto *window : app->topLevelWindows()) {
        auto *quick = qobject_cast<QQuickWindow *>(window);
        if (quick && quick->handle() && quick->winId() == reinterpret_cast<WId>(hwnd))
            return quick;
    }
    return nullptr;
}

struct Title {
    QQuickItem *row{}, *group{};
    std::array<QQuickItem *, 3> buttons{};
    QQuickItem *column{};          // Tool popup with an existing close-only Row.
    QQuickItem *drag{}, *loader{}; // Anchored title with a mixed trailing Row.
    QQuickItem *popupHeader{};     // The surviving slot of a temporarily removed Row.
    QQuickItem *logo{}, *label{};  // Separate Row and logo input bindings.
    QQuickItem *directHost{};      // Direct Column with an auxiliary command between min and max.
};

// Trust parent edges and a live full-width binding, never place a strip
// relative to the geometry of another item. A centred or sibling-anchored
// page is not a window title even if it contains a suitably named row.
bool FullTitleSlot(QQuickItem *item) {
    auto *parent = item->parentItem();
    auto *state = QQuickItemPrivate::get(item);
    if (!parent || state->x.hasBinding() || state->y.hasBinding())
        return false;
    const auto *anchors = state->_anchors;
    if (anchors) {
        if (anchors->centerIn())
            return false;
        if (anchors->fill())
            return anchors->fill() == parent;
        const auto used = anchors->usedAnchors();
        if (used & (QQuickAnchors::HCenterAnchor | QQuickAnchors::VCenterAnchor | QQuickAnchors::BaselineAnchor |
                    QQuickAnchors::BottomAnchor))
            return false;
        if (used.testFlag(QQuickAnchors::TopAnchor) &&
            anchors->top() != QQuickAnchorLine(parent, QQuickAnchors::TopAnchor))
            return false;
        if (used.testFlag(QQuickAnchors::LeftAnchor) &&
            anchors->left() != QQuickAnchorLine(parent, QQuickAnchors::LeftAnchor))
            return false;
        if (used.testFlag(QQuickAnchors::RightAnchor))
            return used.testFlag(QQuickAnchors::LeftAnchor) &&
                   anchors->right() == QQuickAnchorLine(parent, QQuickAnchors::RightAnchor);
    }
    return state->width.hasBinding() && item->width() == parent->width();
}

// Scale and rotation about the centre can move a full-width RowLayout
// without changing its anchors, width or nominal origin.
bool PlainRowSlot(QQuickItem *item) {
    return item->scale() == 1 && !item->rotation() && QQuickItemPrivate::get(item)->transforms.isEmpty();
}

// A popup can have a theme-provided border and symmetric title padding.
// Unequal fill margins can turn the same Row into an inset toolbar.
bool PopupSlot(QQuickItem *item) {
    if (!PlainRowSlot(item) || !FullTitleSlot(item))
        return false;
    auto *anchors = QQuickItemPrivate::get(item)->_anchors;
    if (anchors && (anchors->fill() || anchors->usedAnchors().testFlag(QQuickAnchors::LeftAnchor)))
        return anchors->leftMargin() == anchors->rightMargin() && anchors->leftMargin() >= 0;
    return item->position().isNull();
}

bool WindowSlot(QQuickWindow *window, QQuickItem *row) {
    // Literal translations have no binding. Reject an offset row without
    // using any of its coordinates to place the lights.
    if (!PlainRowSlot(row) || !FullTitleSlot(row) || !row->position().isNull())
        return false;
    auto *page = row->parentItem();
    if (page == window->contentItem())
        return true;
    if (!PlainRowSlot(page) || !page->position().isNull() || page->width() != window->contentItem()->width())
        return false;
    auto *view = qobject_cast<QQuickView *>(window);
    return (view && view->rootObject() == page) || FullTitleSlot(page);
}

bool InteractivePopup(QQuickWindow *window) {
    if (!window || !window->handle() || window->type() != Qt::Tool ||
        !window->flags().testFlag(Qt::FramelessWindowHint) ||
        (window->flags() & (Qt::WindowTransparentForInput | Qt::WindowDoesNotAcceptFocus)))
        return false;
    const auto hwnd = reinterpret_cast<HWND>(window->winId());
    return styler::HasQuickToolStyles(GetWindowLongPtrW(hwnd, GWL_STYLE), GetWindowLongPtrW(hwnd, GWL_EXSTYLE));
}

// Tool popups can expose a single signal-based close indicator instead of
// an Action group. Resolve IDs in the owning component, never by screen area.
Title PopupTitle(QQuickWindow *window, QQuickItem *placeholder, QQuickItem *lights, Title *partial) {
    if (!InteractivePopup(window))
        return {};
    auto *root = window->contentItem();
    Title result;
    for (auto *column : root->childItems()) {
        if (!column->inherits("QQuickColumn"))
            continue;
        auto *context = qmlContext(column);
        if (!context || context->objectForName("column") != column)
            continue;
        auto lookup = [context](const char *id) {
            return qobject_cast<QQuickItem *>(context->objectForName(QString::fromLatin1(id)));
        };
        auto *header = lookup("titleBarItem");
        auto *row = lookup("row");
        auto *content = lookup("titleBarContent");
        auto *close = lookup("closeIndicator");
        auto *drag = context->objectForName("dragHandler");
        if (!header || header->parentItem() != column)
            continue;
        // During a skin change the header can outlive its entire Row.
        // Observe that exact slot even while the Row is outside the scene.
        if (partial && !result.row) {
            partial->column = column;
            partial->popupHeader = header;
            partial->row = nullptr;
        }
        if (!row || row->parentItem() != header || !row->inherits("QQuickRow") || !qmlContext(row))
            continue;
        if (partial && !result.row)
            partial->row = row;
        if (result.row || column->childItems().value(0) != header || !PopupSlot(column) || !PopupSlot(header) ||
            !PopupSlot(row) || !drag || !drag->inherits("QQuickDragHandler") || drag->parent() != header || !content ||
            !close || close->metaObject()->indexOfSignal("clicked()") < 0 ||
            !QQuickItemPrivate::get(content)->width.hasBinding() || row->property("spacing").toReal() != 0)
            return {};
        auto children = row->childItems();
        children.removeOne(lights);
        if (placeholder && placeholder->parentItem() == row && placeholder->childItems() == QList<QQuickItem *>{close})
            children.replace(children.indexOf(placeholder), close);
        if (children != QList<QQuickItem *>{content, close})
            return {};
        result.row = row;
        result.column = column;
        result.group = result.buttons[0] = close;
    }
    return result;
}

// A Loader can switch between full and compact title components. Only
// follow full-window wrappers and the first row of its loaded Column.
// Never search through pages, menus, tab delegates or an arbitrary subtree.
using Edge = QQuickAnchors;
using Line = QQuickAnchorLine;
Edge *Edges(QQuickItem *item) {
    return QQuickItemPrivate::get(item)->anchors();
}

bool TitleWrapper(QQuickItem *item) {
    auto *a = QQuickItemPrivate::get(item)->_anchors;
    return a && a->fill() == item->parentItem() && a->leftMargin() == a->rightMargin() &&
           a->topMargin() == a->bottomMargin() && a->leftMargin() == a->topMargin() && !a->centerIn() &&
           PlainRowSlot(item);
}

Title ColumnTitle(QQuickItem *host, QQuickItem *column, bool direct, QQuickItem *holder, QQuickItem *lights,
                  Title *partial) {
    if (!column || !column->inherits("QQuickColumn") || column->parentItem() != host)
        return {};
    auto *header = column->childItems().value(0);
    if (!header || !qmlContext(header))
        return {};
    auto *context = qmlContext(header);
    auto lookup = [context](const char *name) {
        return qobject_cast<QQuickItem *>(context->objectForName(QString::fromLatin1(name)));
    };
    auto *actions = lookup("windowButtons");
    if (!actions || actions->parentItem() != header || !actions->inherits("QQuickRow"))
        return {};
    const bool active = holder && holder->parentItem() == actions;
    auto children = header->childItems();
    if (active)
        children.removeOne(lights);
    if (children.size() != 3 || children.back() != actions || !TitleWrapper(children.front()))
        return {};
    auto *drag = children.at(1);
    // A spacer or a content panel cannot establish window ownership.
    if (drag->metaObject()->indexOfProperty("rectId") < 0 || !drag->childItems().isEmpty())
        return {};
    Title title{header,  actions, {lookup("closeButton"), lookup("minButton"), lookup("maxButton")},
                nullptr, drag,    direct ? nullptr : host};
    if (direct) {
        if (lookup("windowTitleBar") != header || !lookup("helpButton") || !lookup("fullScreenButton"))
            return {};
        title.directHost = host;
    }
    if (partial)
        *partial = title;
    // Keep the candidate subscribed when the direct drag role is
    // temporarily reassigned. Loader components use their own role IDs.
    if (direct && drag->property("rectId").toInt() != 1)
        return {};
    if (!PlainRowSlot(host) || !PlainRowSlot(column) || !PlainRowSlot(header) || !PlainRowSlot(actions) ||
        !PlainRowSlot(drag) || !FullTitleSlot(host) || !host->position().isNull() || column->width() != host->width() ||
        (direct && (!FullTitleSlot(column) || column->childItems().size() != 1)) || !column->position().isNull() ||
        !FullTitleSlot(header) || !header->position().isNull() || column->property("topPadding").toReal() ||
        column->property("leftPadding").toReal() || !header->isVisible() || !actions->isVisible() ||
        !actions->isEnabled() || !drag->isVisible() || !drag->isEnabled() || actions->property("spacing").toReal() ||
        QQuickItemPrivate::get(drag)->isMirrored() != QQuickItemPrivate::get(actions)->isMirrored())
        return {};
    auto *a = Edges(actions);
    auto *d = Edges(drag);
    if (a->fill() || d->fill() || a->centerIn() || d->centerIn() || a->usedAnchors() != Edge::RightAnchor ||
        d->usedAnchors() != (Edge::LeftAnchor | Edge::RightAnchor) || d->right() != Line(actions, Edge::LeftAnchor) ||
        a->rightMargin() || d->leftMargin() || d->rightMargin() ||
        (d->left() != Line(header, Edge::LeftAnchor) && !(active && d->left() == Line(lights, Edge::RightAnchor))) ||
        (a->right() != Line(header, Edge::RightAnchor) && !(active && a->right() == Line(lights, Edge::LeftAnchor))))
        return {};
    auto buttons = actions->childItems();
    if (active) {
        if (!lights || lights->parentItem() != header || buttons.isEmpty() || holder->childItems().size() != 3)
            return {};
        if (direct) {
            if (buttons.size() != 3 || buttons.at(1) != holder)
                return {};
            buttons[1] = holder->childItems().at(0);
            buttons.append(holder->childItems().mid(1));
        } else {
            if (buttons.back() != holder)
                return {};
            buttons.removeLast();
            buttons.append(holder->childItems());
        }
    }
    if (buttons.size() < 3 || buttons.size() > 12)
        return {};
    for (auto *button : buttons)
        if (!button->inherits("QQuickAbstractButton"))
            return {};
    if (direct) {
        // The application's fullscreen toggle is independent of maximize.
        // Retain both auxiliary buttons in their own Row and focus chain.
        if (buttons.size() != 5 || buttons.at(0) != lookup("helpButton") || buttons.at(2) != lookup("fullScreenButton"))
            return {};
        for (auto *button : buttons) {
            auto *meta = button->metaObject();
            if (meta->indexOfSignal("keyLeftPressed()") < 0 || meta->indexOfSignal("keyRightPressed()") < 0 ||
                meta->indexOfSignal("keyDownPressed()") < 0)
                return {};
        }
        buttons.removeAt(2);
    }
    auto index = buttons.size() - 3;
    for (int role : {1, 2, 0}) {
        auto *button = title.buttons[role];
        if (!button || button != buttons.at(index++) || button->property("action").value<QObject *>() ||
            button->property("checkable").toBool())
            return {};
    }
    return title;
}

// A visible window may still be incubating its first title. A loading
// page/body is not enough: require an explicit title role and full slot.
// No access to sourceComponent (which can cause lazy creation).
bool TitleLoaderRole(QQuickItem *item) {
    auto *context = qmlContext(item);
    if (!context)
        return false;
    for (auto name : {"topBar", "titleBar", "windowTitleBar", "PART_TitleBar"})
        if (context->objectForName(QString::fromLatin1(name)) == item)
            return true;
    return false;
}

bool LoadingTitle(QQuickItem *item) {
    return item->property("status").toInt() == QQuickLoader::Loading && item->property("asynchronous").toBool() &&
           item->property("active").toBool() && !item->property("item").value<QObject *>() && item->isVisible() &&
           item->isEnabled() && FullTitleSlot(item) && item->position().isNull() && PlainRowSlot(item) &&
           TitleLoaderRole(item);
}

Title AnchoredTitle(QQuickWindow *window, QQuickItem *holder, QQuickItem *lights, Title *partial) {
    Title result;
    QList<QQuickItem *> parents{window->contentItem()};
    for (int depth = 0; depth <= 2 && !parents.isEmpty(); ++depth) {
        QList<QQuickItem *> next;
        for (auto *parent : parents) {
            for (auto *item : parent->childItems()) {
                if (item->inherits("QQuickLoader")) {
                    auto *column = qobject_cast<QQuickItem *>(item->property("item").value<QObject *>());
                    auto title = ColumnTitle(item, column, false, holder, lights, partial);
                    if (!title.row) {
                        if (!LoadingTitle(item))
                            continue;
                        title.loader = item;
                    }
                    if (result.loader || result.row)
                        return {};
                    result = title;
                    continue;
                }
                // A top slot with a backing surface, a direct title Column and
                // a lower separator. Never follow an overlay, page or popup.
                const auto parts = item->childItems();
                if (parts.size() == 3 && parts.at(1)->inherits("QQuickColumn") &&
                    parts.back()->inherits("QQuickRectangle") && FullTitleSlot(parts.front()) &&
                    QQuickItemPrivate::get(parts.back())->_anchors &&
                    Edges(parts.back())->bottom() == Line(parts.front(), Edge::BottomAnchor)) {
                    auto title = ColumnTitle(item, parts.at(1), true, holder, lights, partial);
                    if (title.row) {
                        if (result.loader || result.row)
                            return {};
                        result = title;
                        continue;
                    }
                }
                if (depth < 2 && TitleWrapper(item)) {
                    if (next.size() == 8)
                        return {};
                    next.append(item);
                }
            }
        }
        parents = next;
    }
    if (partial && result.row)
        *partial = result;
    return result;
}

// Restoring a custom maximized window can leave only Qt::Window in
// QWindow::flags(). Require proof that there is no separate system frame.
// Neither rectangle supplies a position or size to the title layout.
bool ClientOwnsFrame(QQuickWindow *window) {
    if (window->flags() & (Qt::WindowTransparentForInput | Qt::WindowDoesNotAcceptFocus))
        return false;
    WINDOWINFO info{sizeof(info)};
    return GetWindowInfo(reinterpret_cast<HWND>(window->winId()), &info) && !(info.dwStyle & WS_CHILD) &&
           !(info.dwExStyle & (WS_EX_TRANSPARENT | WS_EX_NOACTIVATE)) && !IsRectEmpty(&info.rcClient) &&
           EqualRect(&info.rcClient, &info.rcWindow);
}

// The window owns three QML hit bindings. Identify their source items,
// never read or replace a rectangle. A constant or copied exclusion cannot
// follow a moved Row and must not be claimed.
struct RegionSources {
    QList<QQuickItem *> horizontal, vertical;
    QObject *dpi{};
    bool Tracks(QQuickItem *item) const {
        return item && horizontal.contains(item) && vertical.contains(item);
    }
};

QQuickItem *BoundRegion(QQuickWindow *window, const char *property, RegionSources &sources) {
    if (window->metaObject()->indexOfProperty(property) < 0)
        return nullptr;
    auto *binding = QQmlPropertyPrivate::binding(QQmlProperty(window, QString::fromLatin1(property)));
    if (!binding || binding->kind() != QQmlAbstractBinding::QmlBinding)
        return nullptr;
    QQuickItem *width{}, *height{};
    for (const auto &input : static_cast<QQmlBinding *>(binding)->dependencies()) {
        if (input.name() == "dpi")
            sources.dpi = input.object();
        auto *source = qobject_cast<QQuickItem *>(input.object());
        if (!source || source->window() != window)
            continue;
        if (input.name() == "x")
            sources.horizontal.append(source);
        if (input.name() == "y")
            sources.vertical.append(source);
        if (input.name() == "width")
            width = source;
        if (input.name() == "height")
            height = source;
    }
    return width == height && sources.Tracks(width) ? width : nullptr;
}

Title ExcludedRow(QQuickWindow *window, QQuickItem *holder, QQuickItem *lights, Title *partial) {
    RegionSources buttons, caption, brand;
    auto *group = BoundRegion(window, "captionButtonRect", buttons);
    if (!group || !group->inherits("QQuickRow"))
        return {};
    auto *row = BoundRegion(window, "captionRect", caption);
    auto *logo = BoundRegion(window, "captionLogoRect", brand);
    if (!row || !logo || row != group->parentItem() || row != logo->parentItem())
        return {};
    auto *context = qmlContext(row);
    if (!context || !context->isValid())
        return {};
    auto lookup = [context](const char *name) {
        return qobject_cast<QQuickItem *>(context->objectForName(QString::fromLatin1(name)));
    };
    auto *label = lookup("titleTextRect");
    if (lookup("titleBar") != row || lookup("captionButtonRow") != group || lookup("logoButton") != logo || !label ||
        label->parentItem() != row || !row->parentItem())
        return {};
    Title title{row, group, {lookup("closeButton"), lookup("minButton"), lookup("maxButton")}};
    title.logo = logo;
    title.label = label;
    if (partial)
        *partial = title;
    auto *visual = row->parentItem();
    auto *panel = visual->parentItem();
    if (!panel || !visual->position().isNull() || !PlainRowSlot(visual) || !PlainRowSlot(panel) ||
        !panel->position().isNull() || visual->width() != panel->width())
        return {};
    if (panel->parentItem() != window->contentItem()) {
        // A clipped content alias can add one level below a DPI-scaled
        // surface. Only accept a full-width visual with the same DPI and
        // origins as all three native input bindings. Qt owns the transform.
        auto *root = panel->parentItem();
        if (!root || root->parentItem() != window->contentItem() || !FullTitleSlot(visual) ||
            (!holder && visual->opacity() != 1) || visual->height() < row->height() ||
            root->transformOrigin() != QQuickItem::TopLeft || root->rotation() ||
            !QQuickItemPrivate::get(root)->transforms.isEmpty() || root->scale() <= 0 ||
            root->scale() != root->property("dpi").toReal())
            return {};
        for (auto *source : {&buttons, &caption, &brand})
            if (!source->Tracks(panel) || !source->Tracks(root) || (source->dpi != root && source->dpi != window))
                return {};
        // A maximized surface can reserve a symmetric frame. Validate
        // coverage only. The strip is always ordered inside the original Row.
        // On a state transition the DPI binding can follow either the old
        // content size (Qt 6.4) or the new window size (Qt 6.11). Only an
        // already mounted Row may bridge those two event deliveries.
        const bool resizing =
            holder && holder->parentItem() == group && window->contentItem()->size() != QSizeF(window->size());
        const qreal margin =
            window->visibility() == QWindow::Maximized || resizing ? root->property("windowMargin").toReal() : 0;
        const qreal span = root->width() * root->scale() + 2 * margin;
        if (margin < 0 || root->x() != margin || root->y() != margin ||
            (!qFuzzyCompare(span, qreal(window->width())) &&
             !(resizing && qFuzzyCompare(span, window->contentItem()->width()))))
            return {};
    } else if (panel->width() != window->contentItem()->width())
        return {};
    if (!FullTitleSlot(row) || !row->position().isNull() || !PlainRowSlot(row) || !PlainRowSlot(group) ||
        !PlainRowSlot(logo) || !row->isVisible() || !row->isEnabled() || !group->isVisible() || !group->isEnabled() ||
        row->width() != visual->width() || !(row->height() > 0) || group->height() != row->height() ||
        window->visibility() == QWindow::FullScreen)
        return {};
    const bool active = holder && holder->parentItem() == group;
    auto *a = Edges(group);
    auto *icon = Edges(logo);
    auto *text = Edges(label);
    const Line left(row, Edge::LeftAnchor), after(group, Edge::RightAnchor);
    const bool centered = icon->horizontalCenter() == Line(row, Edge::HCenterAnchor);
    if (a->fill() || a->centerIn() || a->leftMargin() || a->rightMargin() ||
        a->verticalCenter() != Line(row, Edge::VCenterAnchor) ||
        !((a->usedAnchors() == (Edge::RightAnchor | Edge::VCenterAnchor) &&
           a->right() == Line(row, Edge::RightAnchor)) ||
          (active && a->usedAnchors() == (Edge::LeftAnchor | Edge::VCenterAnchor) && a->left() == left)) ||
        group->property("spacing").toReal() || group->property("leftPadding").toReal() ||
        group->property("rightPadding").toReal() || group->property("layoutDirection").toInt() != Qt::LeftToRight ||
        QQuickItemPrivate::get(group)->isMirrored() != QQuickItemPrivate::get(logo)->isMirrored() ||
        (!centered && (icon->left() != left && !(active && icon->left() == after))) ||
        (!centered && text->left() != Line(logo, Edge::RightAnchor)) ||
        (centered && ((text->left() != left && !(active && text->left() == after)) ||
                      text->right() != Line(logo, Edge::LeftAnchor))))
        return {};
    auto children = group->childItems();
    if (active) {
        if (!lights || lights->parentItem() != group || children.removeAll(lights) != 1 || children.size() != 4 ||
            children.back() != holder || holder->childItems().size() != 3)
            return {};
        children.removeLast();
        children.append(holder->childItems());
    }
    const QList<QQuickItem *> expected{lookup("oemIconImage"), lookup("helpButton"), lookup("feedbackButton"),
                                       title.buttons[1],       title.buttons[2],     title.buttons[0]};
    if (children != expected)
        return {};
    for (auto *item : children)
        if (!item || item->metaObject()->indexOfSignal("buttonClicked()") < 0)
            return {};
    // Reserve enough room for the host's original command cells and logo,
    // on both sides of a centred logo. No position is derived from this.
    qreal width = 0;
    for (auto *item : children)
        if (QQuickItemPrivate::get(item)->explicitVisible)
            width += title.buttons[0] == item || title.buttons[1] == item || title.buttons[2] == item ? row->height()
                                                                                                      : item->width();
    const int roles = std::count_if(title.buttons.begin(), title.buttons.end(), [](auto *item) {
        return item && QQuickItemPrivate::get(item)->explicitVisible;
    });
    const qreal leadingWidth = width + (20 - row->height()) * roles + 8;
    if (row->width() < logo->width() + std::max(width, leadingWidth) * (centered ? 2 : 1))
        return {};
    return title;
}

// Stay in the window's content root or its immediate page. Never descend
// into tabs, delegates or embedded documents looking for an arbitrary button.
Title Find(QQuickWindow *window, QQuickItem *placeholder = nullptr, Title *partial = nullptr,
           QQuickItem *lights = nullptr) {
    Title result;
    if (!window || !window->handle())
        return {};
    if (window->type() == Qt::Window && window->metaObject()->indexOfProperty("captionButtonRect") >= 0 &&
        ClientOwnsFrame(window)) {
        auto bound = ExcludedRow(window, placeholder, lights, partial);
        if (bound.row || (partial && partial->logo))
            return bound;
    }
    if (!window->flags().testFlag(Qt::FramelessWindowHint)) {
        if (window->type() != Qt::Window || !ClientOwnsFrame(window))
            return {};
        // A skin can restore a client-owned frame without restoring the Qt
        // hint. Require an explicit title Loader and a completed command row
        // with a non-client drag item before claiming this additional case.
        Title slot;
        const auto title = AnchoredTitle(window, placeholder, lights, &slot);
        const bool namedLoader = slot.loader && TitleLoaderRole(slot.loader);
        if (partial && (slot.directHost || namedLoader))
            *partial = slot;
        return title.directHost || (namedLoader && title.drag && title.loader == slot.loader) ? title : Title{};
    }
    if (window->type() == Qt::Tool) {
        // A palette's RowLayout may belong to its content. When a tool loses
        // its input role, never fall back to a different title on the same surface.
        return PopupTitle(window, placeholder, lights, partial);
    }
    if (window->type() == Qt::ToolTip || window->type() == Qt::Popup || window->type() == Qt::SplashScreen)
        return {};
    auto *root = window->contentItem();
    auto candidates = root->childItems();
    for (auto *page : root->childItems())
        candidates.append(page->childItems());
    for (auto *item : candidates) {
        if (item->objectName() != "windowTitleBar" && item->objectName() != "PART_TitleBar")
            continue;
        if (result.row || !item->inherits("QQuickRowLayout") || !qmlContext(item))
            return {};
        result.row = item;
    }
    if (!result.row) {
        const auto title = AnchoredTitle(window, placeholder, lights, partial);
        // A native skin can add a real caption without updating the Qt hint.
        return (title.directHost || title.loader) && !ClientOwnsFrame(window) ? Title{} : title;
    }
    if (partial)
        partial->row = result.row;
    if (!WindowSlot(window, result.row))
        return {};
    for (auto *item : result.row->childItems()) {
        if (item == placeholder && item->childItems().size() == 1)
            item = item->childItems().front();
        if (item->objectName() != "windowControls" && item->objectName() != "PART_CaptionButtons")
            continue;
        if (result.group || (!item->inherits("QQuickRow") && !item->inherits("QQuickRowLayout")))
            return {};
        result.group = item;
    }
    if (partial)
        partial->group = result.group;
    if (!result.group || result.group->childItems().size() > static_cast<qsizetype>(Names.size()))
        return {};
    std::array<QObject *, Names.size()> actions{};
    for (auto *button : result.group->childItems()) {
        const auto it = std::find(Names.begin(), Names.end(), button->objectName());
        auto *action = button->property("action").value<QObject *>();
        if (it == Names.end() || !button->inherits("QQuickAbstractButton") || !action ||
            !action->inherits("QQuickAction") || action->property("checkable").toBool())
            return {};
        const auto role = it - Names.begin();
        if (result.buttons[role] || std::find(actions.begin(), actions.end(), action) != actions.end())
            return {};
        result.buttons[role] = button;
        actions[role] = action;
    }
    return result.buttons[0] ? result : Title{};
}

// Both QML templates use the same non-interactive face. Keep the
// button itself responsible for pointer grabs and command dispatch.
constexpr auto QuickFace = R"QML(Rectangle {
    id: disk
    anchors.centerIn: parent
    implicitWidth: Math.min(12, parent.width, parent.height)
    implicitHeight: implicitWidth
    radius: width / 2
    readonly property bool live: lamp.enabled && lamp.visible && lamp.feedbackValid
    readonly property bool held: live && lamp.down
    readonly property bool marked: live && (lamp.pressed ? held : lamp.hovered)
    readonly property color baseTint: lamp.Window.active ? lamp.tint : "#b5b5b5"
    color: !lamp.enabled ? "#969696" : held ? Qt.darker(baseTint, 1.3) : baseTint
    Item {
        anchors.centerIn: parent
        visible: disk.marked
        rotation: lamp.role === 0 ? 45 : 0
        scale: disk.width / 12
        Rectangle {
            anchors.centerIn: parent
            width: 7; height: 1.35; radius: 0.675
            color: "#4c3f31"
        }
        Rectangle {
            anchors.centerIn: parent
            visible: lamp.role !== 1
            width: 1.35; height: 7; radius: 0.675
            color: "#4c3f31"
        }
    }
})QML";

// The buttons reuse the original Actions, including their enabled bindings.
constexpr auto Strip = R"QML(
import QtQuick
import QtQuick.Layouts
import QtQuick.Templates as T
Row {
    id: strip
    objectName: "macdowsTitleLights"
    required property Item row
    required property Item closeButton
    required property Item minimizeButton
    required property Item maximizeButton
    property bool directClick: false
    property bool signalButtons: false
    property bool fullRowHeight: false
    property int visibleRoles: 0
    property int enabledRoles: 0
    visible: visibleRoles !== 0
    required property QtObject guard
    readonly property bool reversed: directClick ? false : row ? (row.layoutDirection === Qt.RightToLeft) !== row.LayoutMirroring.enabled : false
    LayoutMirroring.enabled: false
    LayoutMirroring.childrenInherit: true
    Layout.alignment: Qt.AlignAbsolute | Qt.AlignLeft | Qt.AlignVCenter
    // Keep the ordinary strip's original 20 DIP of whitespace. Split
    // it around the keys so that the first center is 18 DIP from the edge.
    leftPadding: 8
    rightPadding: signalButtons ? 0 : 12
    component Light: T.Button {
        id: lamp
        required property int role
        required property color tint
        hoverEnabled: true
        readonly property bool feedbackValid: !awaitingClick || (!obsoletePress && !!strip.guard &&
            pressedLayout === strip.guard.pressRevisions[role])
        required property Item original
        readonly property bool offered: !!original && !!(strip.visibleRoles & (1 << role))
        visible: offered
        readonly property var command: original && !strip.directClick ? original.action : null
        enabled: offered && !!(strip.enabledRoles & (1 << role)) && (strip.directClick || (!!command && command.enabled))
        // The direct Column can extend into the native resize frame on
        // maximized startup. Use a full title-row cell, including on resize.
        implicitWidth: 20
        implicitHeight: strip.fullRowHeight && strip.row ? strip.row.height : 24
        readonly property string hint: strip.directClick && original && typeof original.tooltip === "string"
                                       ? original.tooltip : ""
        // Icon buttons can format their public accessibility label separately
        // from their private id, text and tooltip. Follow the live binding.
        readonly property string publicName: strip.directClick && original ? original.Accessible.name : ""
        readonly property string publicDescription: strip.directClick && original ? original.Accessible.description : ""
        Accessible.name: !original ? "" : publicName || (strip.directClick && typeof original.accessibleName === "string"
                         && original.accessibleName ? original.accessibleName : original.text || hint)
        Accessible.description: publicDescription || hint
        // Qt 6.4 advertises Press for a template button but does not
        // synthesize clicked(). Use the same guarded path as pointer input.
        // A synthesized click must not consume an outstanding pointer
        // gesture, even inside a released handler or while the HWND is blocked.
        Accessible.onPressAction: if (lamp.enabled && lamp.visible && !lamp.awaitingClick && !lamp.pressed) lamp.clicked()
        // The mixed Row's original FocusScope handles Return on key down.
        // A template Button normally handles only Space on Windows.
        Keys.onReturnPressed: function(event) {
            event.accepted = strip.signalButtons
            if (event.accepted && !event.isAutoRepeat && lamp.activeFocus && lamp.enabled &&
                lamp.visible && !lamp.awaitingClick && !lamp.pressed) lamp.clicked()
        }
        background: Item {
            /*face*/
        }
        // A valid row can retain the same lamp across command changes.
        // Remember a change even if the old action returns before release.
        // Track through released(), which precedes clicked().
        property bool awaitingClick: false
        property bool obsoletePress: false
        property double pressedLayout: -1
        onPressed: {
            awaitingClick = true
            obsoletePress = false
            pressedLayout = strip.guard ? strip.guard.pressRevision(role) : -1
        }
        onOriginalChanged: if (awaitingClick) obsoletePress = true
        onCommandChanged: if (awaitingClick) obsoletePress = true
        onEnabledChanged: if (awaitingClick && !enabled) obsoletePress = true
        onCanceled: { awaitingClick = false; obsoletePress = false }
        onClicked: {
            const moved = awaitingClick && (!strip.guard || pressedLayout !== strip.guard.pressRevision(role))
            awaitingClick = false
            if (moved || obsoletePress) { obsoletePress = false; return }
            if (!strip.guard || !strip.guard.stripPermitted(strip, role)) return
            if (strip.signalButtons) original.buttonClicked()
            else if (strip.directClick) original.clicked()
            else if (command && command.enabled) command.trigger(original)
        }
    }
    Light { role: 0; original: strip.closeButton; tint: "#ff5f57" }
    Light { role: 1; original: strip.minimizeButton; tint: "#ffbd2e" }
    Light { role: 2; original: strip.maximizeButton; tint: "#28c840" }
}
)QML";

// Retain the existing title content width binding to closeIndicator.width.
constexpr auto PopupLight = R"QML(
import QtQuick
import QtQuick.Templates as T
T.Button {
    id: lamp
    readonly property int role: 0
    readonly property color tint: "#ff5f57"
    hoverEnabled: true
    readonly property bool feedbackValid: pressedLayout < 0 || (!!guard && pressedLayout === guard.pressRevisions[0])
    objectName: "macdowsTitleLights"
    required property Item row
    required property Item closeButton
    required property QtObject guard
    property int visibleRoles: 0
    property int enabledRoles: 0
    visible: !!source && !!visibleRoles
    enabled: !!source && !!enabledRoles
    readonly property Item source: closeButton
    readonly property bool reversed: row ? row.effectiveLayoutDirection === Qt.RightToLeft : false
    width: source ? source.width : 0
    height: row ? row.height : 0
    Accessible.name: source && source.toolTip ? source.toolTip : qsTr("Close")
    // Keep the pointer revision until its own click or cancellation.
    Accessible.onPressAction: if (lamp.enabled && lamp.visible && lamp.pressedLayout < 0 && !lamp.pressed) lamp.clicked()
    // Keep the host's reserved click area and content-width binding.
    // Only the leading 20 DIP slot owns the face, even on a tall popup.
    background: Item {
        LayoutMirroring.enabled: false
        Item {
            anchors.left: parent.left
            anchors.leftMargin: Math.min(8, Math.max(0, parent.width - 20))
            width: Math.min(20, parent.width)
            height: parent.height
            /*face*/
        }
    }
    // A same-turn style change can restore this exact row between
    // pressed and clicked, including inside a released handler.
    property double pressedLayout: -1
    onPressed: pressedLayout = guard ? guard.pressRevision(0) : -1
    onCanceled: pressedLayout = -1
    onClicked: {
        const before = pressedLayout
        pressedLayout = -1
        if (source && guard && (before < 0 || before === guard.pressRevision(0))
                && guard.popupPermitted(lamp)) source.clicked()
    }
}
)QML";

class State;
void Release(State *s);

class State final : public QObject, private QQuickItemChangeListener {
    Q_OBJECT
    Q_PROPERTY(QVariantList pressRevisions READ pressRevisions NOTIFY revisionChanged)

  signals:
    void revisionChanged();

  private:
    QVariantList pressRevisions() const {
        return {pressRevision(0), pressRevision(1), pressRevision(2)};
    }
    QList<QMetaObject::Connection> watched, commands, flagWatches, pageWatches;
    QPointer<QQuickItem> observedPage;
    QPointer<QQuickItem> row, group, lights, placeholder;
    QPointer<QQuickWindow> surface;
    QPointer<QQuickItem> namedRow, namedGroup, drag, loader, directHost, directSlot;
    // Preserve the title's logical direction-key order. The existing key
    // handlers would move focus to a disabled original in the holder.
    std::array<QPointer<QQuickItem>, 5> navigation{};
    bool eventFilter(QObject *source, QEvent *event) override {
        if (source == surface) {
            // A native setter while hidden may have no effective change signal.
            // Reuse the one-shot pre-polish refresh on re-entry.
            if (lights && (event->type() == QEvent::Show || event->type() == QEvent::WindowActivate))
                Schedule();
            // Suppressed originals may not signal a native enable/disable.
            // Refresh before Qt chooses a target, including the first click
            // after re-enabling. Never move a target under an incoming press.
            const auto type = event->type();
            if (lights && !changing && !destroyed && !commandsDirty &&
                (type == QEvent::MouseButtonPress || type == QEvent::MouseButtonRelease || type == QEvent::TouchBegin ||
                 type == QEvent::TouchEnd || type == QEvent::KeyPress || type == QEvent::KeyRelease)) {
                QPointer<QObject> receiver(source);
                styler::QtTitleTransaction<State> guard(this);
                SyncFlags(false, true);
                return !receiver;
            }
            // Resizing from QML need not enter a native sizing loop.
            // Invalidate the press even if the original size returns.
            if (type == QEvent::Resize)
                CancelPresses();
            // Tool windows can be blocked by Qt without receiving WM_ENABLE.
            if (event->type() == QEvent::WindowBlocked || event->type() == QEvent::WindowDeactivate ||
                event->type() == QEvent::Hide)
                CancelPresses();
            return false;
        }
        if (event->type() != QEvent::KeyPress || changing || destroyed || !directHost || !lights)
            return false;
        auto *key = static_cast<QKeyEvent *>(event);
        if (key->modifiers() & ~Qt::KeypadModifier)
            return false;
        auto pos = std::find(navigation.begin(), navigation.end(), source);
        if (pos == navigation.end())
            return false;
        const int index = int(pos - navigation.begin());
        constexpr int roles[] = {-1, 1, -1, 2, 0};
        const int role = roles[index];
        if (key->key() == Qt::Key_Left || key->key() == Qt::Key_Right) {
            const int step = key->key() == Qt::Key_Left ? -1 : 1;
            for (int i = index + step; i >= 0 && i < int(navigation.size()); i += step) {
                auto *next = navigation[i].data();
                if (next && next->isEnabled() && next->isVisible() && next->window() == surface) {
                    next->forceActiveFocus(Qt::TabFocusReason);
                    return true;
                }
            }
            return true;
        }
        if (role < 0 || !stripPermitted(lights, role))
            return false;
        if (key->key() == Qt::Key_Down)
            return QMetaObject::invokeMethod(originals[role], "keyDownPressed");
        if (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) {
            if (!key->isAutoRepeat())
                QMetaObject::invokeMethod(source, "clicked");
            return true;
        }
        return false;
    }
    // Cached accessibility peers can still send Press on ignored items.
    // Only mute the three hidden peers, never their items or the mixed Row.
    std::array<QPointer<QObject>, 3> mutedPeers;
    QList<QMetaObject::Connection> labelWatches;
    static QQmlBinding *LabelBinding(QObject *item, const char *property) {
        auto *binding = QQmlPropertyPrivate::binding(QQmlProperty(item, QString::fromLatin1(property)));
        return binding && binding->kind() == QQmlAbstractBinding::QmlBinding ? static_cast<QQmlBinding *>(binding)
                                                                             : nullptr;
    }
    // Muting the original Accessible object also mutes nameChanged.
    // Follow just the inputs of the host's two live caption bindings.
    void StopLabels() {
        for (const auto &connection : labelWatches)
            disconnect(connection);
        labelWatches.clear();
    }
    void WatchLabels() {
        StopLabels();
        const auto slot = metaObject()->method(metaObject()->indexOfSlot("LabelsChanged()"));
        for (const auto &peer : mutedPeers) {
            if (!peer)
                continue;
            for (auto name : {"name", "description"}) {
                auto *binding = LabelBinding(peer, name);
                if (!binding)
                    continue;
                for (const auto &input : binding->dependencies()) {
                    const auto signal = input.property().notifySignal();
                    if (input.object() && signal.isValid())
                        labelWatches.append(connect(input.object(), signal, this, slot, Qt::UniqueConnection));
                }
            }
        }
    }
    Q_SLOT void LabelsChanged() {
        if (changing || destroyed || !lights)
            return;
        styler::QtTitleTransaction<State> guard(this);
        WatchLabels();
        // An accessibility notification can synchronously retire the title.
        QPointer<QQuickItem> strip = lights;
        for (int role = 0; role < 3; ++role) {
            for (auto name : {"publicName", "publicDescription"}) {
                auto *lamp = strip ? strip->childItems().value(role) : nullptr;
                if (!lamp)
                    return;
                if (auto *binding = LabelBinding(lamp, name))
                    binding->refresh();
            }
        }
    }
    bool anchored{}, awaitingFirst{}, cancelQueued{}, excluded{}, boundWindow{};
    QPointer<QQuickItem> logo, label;
    qreal logoWidth{};
    bool logoOverlap{};
    // A pair of conditional anchors can briefly set both left and centre.
    // Qt stretches a fixed-width icon and keeps that width after the second
    // binding clears. Track only that transition, never a live width binding.
    Q_SLOT void LogoChanged() {
        if (!logo || changing || QQuickItemPrivate::get(logo)->width.hasBinding())
            return;
        const auto used = Edges(logo)->usedAnchors();
        if (used.testFlag(Edge::LeftAnchor) && used.testFlag(Edge::HCenterAnchor)) {
            logoOverlap = true;
        } else if (logoOverlap) {
            logoOverlap = false;
            logo->setWidth(logoWidth);
        } else {
            logoWidth = logo->width();
        }
    }
    // Keep the original Row as the input exclusion. On a mirrored title
    // its logical right is already on the physical left.
    void LinkExcludedRow(bool restore = false) {
        if (!row || !group || group->parentItem() != row)
            return;
        const bool leading = !restore && !QQuickItemPrivate::get(group)->isMirrored();
        const Line left(row, Edge::LeftAnchor), right(row, Edge::RightAnchor);
        const Line after(group, Edge::RightAnchor);
        auto *a = Edges(group);
        if (leading && a->right() == right) {
            a->resetRight();
            a->setLeft(left);
        } else if (!leading && a->left() == left) {
            a->resetLeft();
            a->setRight(right);
        }
        // The original logo switches between the centre and the leading
        // edge. Only redirect whichever binding currently refers to that edge.
        for (auto *item : {logo.data(), label.data()}) {
            if (!item || item->parentItem() != row)
                continue;
            auto *anchors = Edges(item);
            if (anchors->left() == (leading ? left : after))
                anchors->setLeft(leading ? after : left);
        }
        if (label && label->parentItem() == row) {
            auto *text = Edges(label);
            const Line before(group, Edge::LeftAnchor);
            if (!restore && !leading && logo && text->left() == Line(logo, Edge::RightAnchor)) {
                if (!text->usedAnchors().testFlag(Edge::RightAnchor))
                    text->setRight(before);
            } else if (text->right() == before) {
                text->resetRight();
            }
        }
        if (!restore && lights && lights->parentItem() == group) {
            const auto children = group->childItems();
            if (leading && children.front() != lights)
                lights->stackBefore(children.front());
            if (!leading && children.back() != lights)
                lights->stackAfter(children.back());
            lights->ensurePolished();
        }
        if (group)
            group->ensurePolished();
    }

    const bool toolSurface;

    // Keep the original draggable surface between the two rows. In a
    // mirrored layout the action row itself starts on the physical left.
    void LinkEdges() {
        if (!drag || !row || !group || !lights)
            return;
        const bool mirror = QQuickItemPrivate::get(group)->isMirrored();
        const Line leading = mirror ? Line(row, Edge::LeftAnchor) : Line(lights, Edge::RightAnchor);
        const Line trailing = mirror ? Line(lights, Edge::LeftAnchor) : Line(row, Edge::RightAnchor);
        if (Edges(drag)->left() != leading)
            Edges(drag)->setLeft(leading);
        if (Edges(group)->right() != trailing)
            Edges(group)->setRight(trailing);
    }
    // A direct Column can cache its non-client region before the Row
    // has polished its children. Let the original item publish the result.
    // It owns the native rectangle and the mapping to its window.
    void PublishDirectCaption(bool settleRow) {
        if (!directHost || !drag || !group || !row || destroyed || !surface || drag->parentItem() != row ||
            group->parentItem() != row || drag->window() != surface || !drag->isVisible() ||
            drag->property("rectId").toInt() != 1 || drag->metaObject()->indexOfMethod("updateCaptionRect()") < 0)
            return;
        if (settleRow)
            group->ensurePolished();
        if (drag && row && surface && !destroyed && drag->parentItem() == row && drag->window() == surface &&
            drag->isVisible() && drag->property("rectId").toInt() == 1 && qmlContext(drag) &&
            qmlContext(drag)->isValid())
            QMetaObject::invokeMethod(drag, "updateCaptionRect", Qt::DirectConnection);
    }
    void DragGeometryChanged() {
        if (changing || destroyed || !directHost)
            return;
        const styler::QtTitleTransaction<State> guard(this);
        PublishDirectCaption(false);
    }
    void RestoreEdges() {
        if (!lights || !row)
            return;
        if (drag && drag->parentItem() == row && Edges(drag)->left() == Line(lights, Edge::RightAnchor))
            Edges(drag)->setLeft(Line(row, Edge::LeftAnchor));
        if (group && group->parentItem() == row && Edges(group)->right() == Line(lights, Edge::LeftAnchor))
            Edges(group)->setRight(Line(row, Edge::RightAnchor));
    }
    std::array<QPointer<QQuickItem>, 3> originals;
    quint32 layoutRevision_{};
    std::array<quint32, 3> permissionRevision{};
    bool pending{}, commandsDirty{}, flagsPending{};
    QMetaObject::Connection beforePolish;

    // stackBefore/stackAfter change sibling order without childrenChanged.
    // Subscribe only to this strip and only on the exact registered Qt build.
    void itemSiblingOrderChanged(QQuickItem *) override {
        TitleChanged();
    }
    void Observe(QQuickItem *item) {
        watched.append(connect(item, &QQuickItem::childrenChanged, this, &State::Schedule));
    }
    // Qt keeps visible/enabled and accessibility actions during a fade.
    // Invalidate gestures crossing either edge of complete transparency,
    // without relayout or exposing the suppressed controls during animation.
    void ObserveFade(QQuickItem *item, QList<QMetaObject::Connection> &connections) {
        connections.append(
            connect(item, &QQuickItem::opacityChanged, this, [this, item, hidden = item->opacity() == 0]() mutable {
                if (hidden == (item->opacity() == 0))
                    return;
                hidden = !hidden;
                if (lights && (item == lights || item->isAncestorOf(lights)))
                    CancelPresses();
            }));
    }
    void ObserveSlot(QQuickItem *item) {
        ObserveSlot(item, watched);
    }
    void ObserveSlot(QQuickItem *item, QList<QMetaObject::Connection> &connections) {
        ObserveFade(item, connections);
        connections.append(connect(item, &QQuickItem::scaleChanged, this, &State::TitleChanged));
        connections.append(connect(item, &QQuickItem::rotationChanged, this, &State::TitleChanged));
        connections.append(connect(item, &QQuickItem::xChanged, this, &State::Schedule));
        connections.append(connect(item, &QQuickItem::yChanged, this, &State::Schedule));
        connections.append(connect(item, &QQuickItem::widthChanged, this, &State::Schedule));
        connections.append(connect(item, &QQuickItem::parentChanged, this, &State::TitleChanged));
        auto *a = QQuickItemPrivate::get(item)->anchors();
        // MinGW's imported QQuickAnchors member pointers can fail Qt's
        // signal lookup across the DLL boundary. Use the meta-object names.
        // A change of anchors need not produce a geometry change.
        for (auto signal : {SIGNAL(fillChanged()), SIGNAL(centerInChanged()), SIGNAL(leftChanged()),
                            SIGNAL(rightChanged()), SIGNAL(topChanged()), SIGNAL(bottomChanged()),
                            SIGNAL(horizontalCenterChanged()), SIGNAL(verticalCenterChanged()),
                            SIGNAL(leftMarginChanged()), SIGNAL(rightMarginChanged()), SIGNAL(baselineChanged())})
            connections.append(connect(a, signal, this, SLOT(TitleChanged())));
    }
    // A live title can move between pages without changing its commands.
    // Replace only the parent subscriptions, keeping the holder in place.
    void ObservePage(QQuickItem *page) {
        if (observedPage == page && (page || pageWatches.isEmpty()))
            return;
        for (auto connection : pageWatches)
            disconnect(connection);
        pageWatches.clear();
        observedPage = page;
        if (page && page != surface->contentItem()) {
            ObserveSlot(page, pageWatches);
        }
    }
    static bool allowed(QQuickItem *item) {
        auto *state = QQuickItemPrivate::get(item);
        return state->explicitVisible && state->explicitEnable;
    }
    void StopFlags() {
        for (auto connection : flagWatches)
            disconnect(connection);
        flagWatches.clear();
    }
    // An invisible and disabled parent masks changes to the item's own
    // flags. Observe the existing QML binding's inputs, without replacing
    // or evaluating the expression. Conditional inputs may change each time.
    void ObserveFlags(QQuickItem *item) {
        const auto slot = metaObject()->method(metaObject()->indexOfSlot("FlagsChanged()"));
        for (auto name : {"visible", "enabled"}) {
            auto *binding = QQmlPropertyPrivate::binding(QQmlProperty(item, QString::fromLatin1(name)));
            if (!binding || binding->kind() != QQmlAbstractBinding::QmlBinding)
                continue;
            const auto inputs = static_cast<QQmlBinding *>(binding)->dependencies();
            for (const auto &input : inputs) {
                auto *sender = input.object();
                if (!sender)
                    continue;
                const auto signal = input.property().notifySignal();
                if (signal.isValid())
                    flagWatches.append(connect(sender, signal, this, slot, Qt::UniqueConnection));
            }
        }
    }
    void SyncFlags(bool watchInputs = true, bool duringInput = false) {
        if (watchInputs)
            StopFlags();
        if (!lights || !group)
            return;
        if (watchInputs)
            ObserveFlags(group);
        int visible = 0, enabled = 0;
        const auto *parent = QQuickItemPrivate::get(group);
        for (size_t i = 0; i < originals.size(); ++i) {
            auto *button = originals[i].data();
            if (!button)
                continue;
            if (watchInputs && button != group) {
                ObserveFlags(button);
                if (auto *action = button->property("action").value<QObject *>())
                    flagWatches.append(connect(action, SIGNAL(enabledChanged(bool)), this, SLOT(FlagsChanged())));
            }
            const auto *state = QQuickItemPrivate::get(button);
            if (parent->explicitVisible && state->explicitVisible) {
                visible |= 1 << i;
                if (parent->explicitEnable && state->explicitEnable)
                    enabled |= 1 << i;
            }
        }
        if (lights->property("visibleRoles").toInt() != visible) {
            if (duringInput)
                FlagsChanged(); // defer layout until after dispatch
            else
                lights->setProperty("visibleRoles", visible);
        }
        if (lights && lights->property("enabledRoles").toInt() != enabled)
            lights->setProperty("enabledRoles", enabled);
    }
    void StopCommands() {
        for (auto connection : commands)
            disconnect(connection);
        commands.clear();
        commandsDirty = false;
    }
    // Action replacements may span multiple event deliveries. Keep listening
    // to the candidate after a temporary mismatch without polling the window.
    void ObserveCommands(QQuickItem *controls) {
        StopCommands();
        commands.append(connect(controls, &QQuickItem::childrenChanged, this, &State::CommandsChanged));
        const auto children = controls->childItems();
        if (children.size() > static_cast<qsizetype>(Names.size()))
            return;
        for (auto *button : children) {
            if (!button->inherits("QQuickAbstractButton"))
                continue;
            commands.append(connect(button, &QObject::objectNameChanged, this, &State::CommandsChanged));
            commands.append(connect(button, SIGNAL(actionChanged()), this, SLOT(CommandsChanged())));
            if (auto *action = button->property("action").value<QObject *>();
                action && action->inherits("QQuickAction")) {
                commands.append(connect(action, SIGNAL(checkableChanged(bool)), this, SLOT(CommandsChanged())));
                commands.append(connect(action, &QObject::destroyed, this, &State::CommandsChanged));
            }
        }
    }
    void Clear() {
        ObservePage(nullptr);
        StopFlags();
        StopCommands();
        for (auto connection : watched)
            disconnect(connection);
        watched.clear();
        QPointer<QQuickItem> restoreFocus;
        for (auto &item : navigation) {
            if (item)
                item->removeEventFilter(this);
        }
        if (anchored && lights) {
            const auto lamps = lights->childItems();
            for (int i = 0; i < int(originals.size()); ++i)
                if (lamps.value(i) && lamps.at(i)->hasActiveFocus())
                    restoreFocus = originals[i];
        }
        if (anchored) {
            StopLabels();
            for (auto &peer : mutedPeers) {
                if (peer)
                    peer->blockSignals(false);
                peer = nullptr;
            }
            if (excluded)
                LinkExcludedRow(true);
            else
                RestoreEdges();
        }
        if (placeholder) {
            if (anchored && group) {
                auto *after = navigation[2].data();
                for (auto *button : placeholder->childItems()) {
                    button->setParentItem(group);
                    if (button != originals[1] && after && after->parentItem() == group) {
                        button->stackAfter(after);
                        after = button;
                    } else if (placeholder->parentItem() == group) {
                        button->stackBefore(placeholder);
                    }
                }
            } else if (row && group && group->parentItem() == placeholder) {
                group->setParentItem(row);
                if (placeholder->parentItem() == row)
                    group->stackBefore(placeholder);
            }
            placeholder->setParentItem(nullptr);
            delete placeholder;
        }
        if (lights) {
            QQuickItemPrivate::get(lights)->removeItemChangeListener(this, QQuickItemPrivate::SiblingOrder);
            lights->setParentItem(nullptr);
            lights->setParent(nullptr);
            lights->deleteLater();
        }
        if (directHost)
            PublishDirectCaption(true);
        if (excluded && group)
            group->ensurePolished();
        excluded = false;
        logo = label = nullptr;
        navigation = {};
        directHost = nullptr;
        if (restoreFocus && restoreFocus->isVisible() && restoreFocus->isEnabled())
            restoreFocus->forceActiveFocus();
        lights = row = group = drag = nullptr;
        anchored = false;
        originals = {};
    }
  private slots:
    void FlagsChanged() {
        if (destroyed)
            return;
        // Read the original flags before coalescing visual updates. In a
        // released handler the host can revoke and restore a role in one turn.
        // The disabled holder masks the original item's effective signals.
        if (group && !allowed(group)) {
            CancelPresses();
        } else {
            for (size_t i = 0; i < originals.size(); ++i)
                if (originals[i] && !allowed(originals[i])) {
                    ++permissionRevision[i];
                    emit revisionChanged();
                }
        }
        if (flagsPending)
            return;
        flagsPending = true;
        QMetaObject::invokeMethod(
            this,
            [this] {
                flagsPending = false;
                if (destroyed || changing || commandsDirty || !lights || !group)
                    return;
                styler::QtTitleTransaction<State> guard(this);
                SyncFlags();
            },
            Qt::QueuedConnection);
    }
    void AnchoredCommandChanged() {
        // Action/checkable can switch twice inside released(). Retire just
        // the affected command even if the next frame sees the same button.
        auto *source = sender();
        for (size_t role = 0; role < originals.size(); ++role)
            if (source && source == originals[role].data()) {
                ++permissionRevision[role];
                emit revisionChanged();
            }
        Schedule();
    }
    void CommandsChanged() {
        commandsDirty = true;
        Schedule();
    }
    // Invalidate before coalescing layout work. Neither a second change
    // in the same event nor a return to the old title revives a press.
    void TitleChanged() {
        CancelPresses();
        Schedule();
    }
    void Align() {
        if (anchored || !lights || !row || lights->parentItem() != row)
            return;
        const auto children = row->childItems();
        const bool reversed = lights->property("reversed").toBool();
        if (reversed && children.back() != lights) {
            CancelPresses();
            lights->stackAfter(children.back());
        } else if (!reversed && children.front() != lights) {
            CancelPresses();
            lights->stackBefore(children.front());
        }
    }
    void CheckFirstLoad() {
        if (!awaitingFirst || cancelQueued)
            return;
        // statusChanged(Ready) can precede loaded(). Retire mismatches only
        // after that signal stack unwinds, without waiting for a timer.
        cancelQueued = true;
        QMetaObject::invokeMethod(
            qApp,
            [self = QPointer<State>(this)] {
                if (!self || self->destroyed || !self->awaitingFirst)
                    return;
                self->cancelQueued = false;
                if (self->changing || (self->loader && LoadingTitle(self->loader)))
                    return;
                Release(self);
            },
            Qt::QueuedConnection);
    }
    void LoaderReady() {
        // Loader::loaded is emitted after component completion. A queued
        // itemChanged may arrive after the new title's first scene sync.
        if (destroyed || changing)
            return;
        if (!awaitingFirst) {
            Refresh();
            return;
        }
        if (loader && sender() == loader && IsWindow(owner) && !watch.ReleaseRequested() &&
            WaitForSingleObject(process, 0) == WAIT_TIMEOUT && GetPropW(window, styler::OwnerProperty) == owner &&
            Refresh(loader) && !destroyed && SetPropW(window, styler::InlineProperty, reinterpret_cast<HANDLE>(2))) {
            awaitingFirst = false;
            RemovePropW(window, styler::chrome::OriginalTitleProperty);
        } else if (!destroyed) {
            CheckFirstLoad();
        }
    }
    void Schedule() {
        if (changing || pending || destroyed)
            return;
        pending = true;
        // The window can already have a render request queued before the
        // title changes pages or style. Whichever GUI event arrives first
        // consumes the change, including for hidden windows with no frame.
        if (surface)
            beforePolish = connect(surface, &QQuickWindow::afterAnimating, this, &State::FlushPending);
        QMetaObject::invokeMethod(this, &State::FlushPending, Qt::QueuedConnection);
    }
    void FlushPending() {
        if (!pending)
            return;
        pending = false;
        if (beforePolish)
            disconnect(beforePolish);
        if (!destroyed)
            Refresh();
    }

  public:
    HWND window{}, owner{};
    HANDLE process{};
    styler::QtTitleLease<State> lease;
    styler::AdapterOwnerWatch watch;
    bool changing{}, destroyed{};
    void ResumeOwner() {
        if (!destroyed)
            watch.Resume();
    }
    explicit State(QQuickWindow *target) : surface(target), toolSurface(target->type() == Qt::Tool) {
        QQmlEngine::setObjectOwnership(this, QQmlEngine::CppOwnership);
        target->installEventFilter(this);
        // A maximize/restore round trip can finish before QML rearranges
        // anything. Retire held actions even when their identity and slot
        // never change. Only frame-dependent titles need a layout check.
        connect(target, &QWindow::windowStateChanged, this, [this] {
            CancelPresses();
            FrameChanged();
        });
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
        if (toolSurface)
            connect(target, &QWindow::flagsChanged, this, &State::ToolRoleChanged);
#endif
    }
    void ToolRoleChanged() {
        // Qt may already have a render request ahead of queued calls. Rebind
        // on the GUI thread before the flag setter can expose the next frame.
        // The native message and Qt signal often report the same transition.
        if (changing || destroyed || !surface || InteractivePopup(surface) == !lights.isNull())
            return;
        Refresh();
    }
    void CancelPresses() {
        ++layoutRevision_;
        emit revisionChanged();
    }
    void FrameChanged() {
        // The first asynchronous load owns its own completion and cancellation.
        // A frame event must not replace its one-shot loaded() connection.
        if (loader && !awaitingFirst)
            TitleChanged();
        else if (directSlot || boundWindow)
            Schedule();
    }
    void ToolStyleChanged(WPARAM field, const STYLESTRUCT &change) {
        if (!toolSurface) {
            const auto mask = static_cast<int>(field) == GWL_STYLE ? WS_CHILD | WS_CAPTION | WS_THICKFRAME
                                                                   : WS_EX_TRANSPARENT | WS_EX_NOACTIVATE;
            if ((change.styleNew ^ change.styleOld) & mask)
                FrameChanged();
            return;
        }
        const auto mask = static_cast<int>(field) == GWL_STYLE ? styler::QuickToolStyleMask : styler::QuickToolExMask;
        if ((change.styleNew ^ change.styleOld) & mask)
            ToolRoleChanged();
    }
    Q_INVOKABLE quint32 pressRevision(int role) const {
        return layoutRevision_ + (role >= 0 && role < int(permissionRevision.size()) ? permissionRevision[role] : 0);
    }
    Q_INVOKABLE bool popupPermitted(QQuickItem *key) const {
        // An input event can arrive between the old row leaving and the
        // queued refresh. Never send its close signal to a retired title.
        if (!key || key != lights || !permitted(0) || !surface || key->parentItem() != row)
            return false;
        const auto current = PopupTitle(surface, placeholder, lights, nullptr);
        return current.row == row && current.group == group;
    }
    Q_INVOKABLE bool stripPermitted(QQuickItem *strip, int role) const {
        // A queued click may outlive a title replacement until DeferredDelete.
        // A matching command role on the new strip does not validate the old one.
        if (!strip || strip != lights || !surface || strip->window() != surface ||
            strip->parentItem() != (excluded ? group : row) || !permitted(role))
            return false;
        // Anchored input may run from a property handler before Schedule.
        if (!pending && !anchored)
            return true;
        const auto current = Find(surface, placeholder, nullptr, lights);
        return current.row == row && current.group == group && current.buttons[role] == originals[role];
    }
    bool permitted(int role) const {
        // Effective flags are false under the disabled placeholder. Check
        // the host's own flags too, including changes made while suppressed.
        if (changing || destroyed || commandsDirty || !row || !group || !placeholder ||
            (!anchored && group->parentItem() != placeholder) || !row->isEnabled() || !row->isVisible() || role < 0 ||
            role >= static_cast<int>(originals.size()) ||
            // QQuickItems can stay visible in a hidden scene. A cached
            // accessible action has no preceding press for Hide to cancel.
            !surface || !surface->isVisible() || !IsWindowVisible(window) || !IsWindowEnabled(window))
            return false;
        if (!lights || !lights->isVisible() || !lights->isEnabled())
            return false;
        for (auto *item = lights.data(); item; item = item->parentItem())
            if (item->opacity() == 0)
                return false;
        auto *button = originals[role].data();
        if (anchored)
            return button && button->parentItem() == placeholder && placeholder->parentItem() == group &&
                   group->isVisible() && group->isEnabled() && allowed(button);
        return button && (button == group || button->parentItem() == group) && allowed(button) && allowed(group);
    }
    ~State() override {
        changing = true;
        watch.Stop();
        Clear();
        if (process)
            CloseHandle(process);
    }

    LRESULT Metric(styler::Metric metric) const {
        if (changing || !lights || !group || !row || lights->parentItem() != (excluded ? group : row) ||
            !lights->isVisible())
            return 0;
        switch (metric) {
        case styler::Metric::InlineKind:
            return 2;
        case styler::Metric::InlineWidth:
            return static_cast<LRESULT>(lights->width());
        case styler::Metric::InlineHeight:
            return static_cast<LRESULT>(lights->height());
        case styler::Metric::InlineOriginalButtonsVisible:
            return anchored ? placeholder && placeholder->isVisible() : group->isVisible();
        case styler::Metric::InlineOriginalButtonsEnabled:
            return anchored ? placeholder && placeholder->isEnabled() : group->isEnabled();
        default:
            return 0;
        }
    }

    bool Begin() {
        styler::QtTitleTransaction<State> guard(this);
        Title partial;
        const auto title = Find(surface, nullptr, &partial);
        if (title.row)
            return Apply(title, partial) && !destroyed &&
                   SetPropW(window, styler::InlineProperty, reinterpret_cast<HANDLE>(2));
        if (!title.loader || GetPropW(window, styler::chrome::OriginalTitleProperty))
            return false;
        loader = title.loader;
        watched.append(connect(loader, SIGNAL(loaded()), this, SLOT(LoaderReady())));
        watched.append(connect(loader, SIGNAL(statusChanged()), this, SLOT(CheckFirstLoad())));
        watched.append(connect(loader, &QObject::destroyed, this, &State::CheckFirstLoad));
        if (!watched[0] || !watched[1] || !watched[2])
            return false;
        awaitingFirst = SetPropW(window, styler::chrome::OriginalTitleProperty, reinterpret_cast<HANDLE>(2));
        return awaitingFirst;
    }
    bool AwaitingFirst() const {
        return awaitingFirst;
    }
    bool Refresh(QQuickItem *expected = nullptr) {
        styler::QtTitleTransaction<State> guard(this);
        Title partial;
        const auto title = toolSurface && (!surface || surface->type() != Qt::Tool)
                               ? Title{}
                               : Find(surface, placeholder, &partial, lights);
        if (expected && (!title.row || title.loader != expected))
            return false;
        return Apply(title, partial);
    }
    bool Apply(const Title &title, const Title &partial) {
        if (excluded && title.logo && title.logo == logo && title.label == label && title.row == row &&
            title.group == group && placeholder && !placeholder->isVisible() && !placeholder->isEnabled() &&
            std::equal(originals.begin(), originals.end(), title.buttons.begin())) {
            SyncFlags(false);
            LinkExcludedRow();
            return true;
        }
        if (anchored && lights && placeholder && title.drag && title.drag == drag && title.group == group &&
            title.row == row && title.directHost == directHost && !placeholder->isVisible() &&
            !placeholder->isEnabled()) {
            SyncFlags(false);
            LinkEdges();
            if (directHost)
                PublishDirectCaption(false);
            return true;
        }
        if (!anchored && lights && title.row && title.row == row && title.group == group && placeholder &&
            group->parentItem() == placeholder && !group->isVisible() && !group->isEnabled() &&
            lights->parentItem() == row) {
            if (!title.column)
                ObservePage(row->parentItem());
            // Updating a valid group in place preserves focus and never
            // releases the hidden original buttons during a capability change.
            if (!title.column &&
                (commandsDirty || !std::equal(originals.begin(), originals.end(), title.buttons.begin()))) {
                ObserveCommands(group);
                for (size_t i = 0; i < originals.size(); ++i) {
                    originals[i] = title.buttons[i];
                    lights->setProperty(Names[i], QVariant::fromValue(title.buttons[i]));
                }
                SyncFlags();
            } else {
                // A suppressed item can change its explicit flags without
                // notifying. Reuse layout events without rebuilding watches.
                SyncFlags(false);
            }
            Align();
            return true;
        }
        Clear();
        if (!surface)
            return false;
        auto *root = surface->contentItem();
        Observe(root);
        for (auto *page : root->childItems())
            Observe(page);
        // A skin can repurpose either item without changing its children.
        // Retain just the previous pair while their names no longer match.
        if (partial.loader) {
            loader = partial.loader;
            directSlot = nullptr;
        } else if (partial.directHost) {
            directSlot = partial.directHost;
            loader = nullptr;
        }
        if (loader && loader->window() == surface) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
            watched.append(connect(surface, &QWindow::flagsChanged, this, &State::FrameChanged));
#endif
            watched.append(connect(loader, SIGNAL(itemChanged()), this, SLOT(TitleChanged())));
            watched.append(connect(loader, SIGNAL(loaded()), this, SLOT(LoaderReady())));
            ObserveSlot(loader);
            for (auto *parent = loader->parentItem(); parent && parent != root; parent = parent->parentItem())
                ObserveSlot(parent);
        }
        // A direct title can lose its entire Column for one event delivery.
        // Retain only its previous slot, never search the document's children.
        if (directSlot && directSlot->window() == surface) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
            watched.append(connect(surface, &QWindow::flagsChanged, this, &State::Schedule));
#endif
            ObserveSlot(directSlot);
            Observe(directSlot);
            if (partial.directHost && partial.row)
                Observe(partial.row->parentItem());
            for (auto *parent = directSlot->parentItem(); parent && parent != root; parent = parent->parentItem()) {
                ObserveSlot(parent);
                if (parent->parentItem() != root)
                    Observe(parent);
            }
        }
        if (partial.logo || boundWindow) {
            // Keep the window notifications while the title or its bindings
            // are being rebuilt. Queue at most one check before the next frame.
            const auto slot = metaObject()->method(metaObject()->indexOfSlot("Schedule()"));
            for (auto name : {"captionRect", "captionButtonRect", "captionLogoRect"}) {
                const auto signal = QQmlProperty(surface, QString::fromLatin1(name)).property().notifySignal();
                if (signal.isValid())
                    watched.append(connect(surface, signal, this, slot, Qt::UniqueConnection));
            }
        }
        if (partial.logo) {
            for (auto *item : {partial.group, partial.logo, partial.label})
                ObserveSlot(item);
            for (auto *item : {partial.row, partial.group}) {
                watched.append(connect(item, &QQuickItem::heightChanged, this, &State::TitleChanged));
                watched.append(connect(item, &QQuickItem::visibleChanged, this, &State::TitleChanged));
                watched.append(connect(item, &QQuickItem::enabledChanged, this, &State::TitleChanged));
            }
            for (auto *item : partial.group->childItems()) {
                watched.append(connect(item, &QQuickItem::visibleChanged, this, &State::TitleChanged));
                watched.append(connect(item, &QQuickItem::widthChanged, this, &State::Schedule));
            }
            auto *visual = partial.row->parentItem();
            Observe(visual);
            // A first mount waits for the full clipped surface. An existing
            // strip stays in its Row while the entire surface fades.
            if (!title.row)
                watched.append(connect(visual, &QQuickItem::opacityChanged, this, &State::Schedule));
            watched.append(connect(visual, &QQuickItem::heightChanged, this, &State::Schedule));
            auto *ancestor = visual->parentItem();
            for (int level = 0; level < 2 && ancestor && ancestor != root; ++level, ancestor = ancestor->parentItem()) {
                ObserveSlot(ancestor);
                watched.append(connect(ancestor, &QQuickItem::transformOriginChanged, this, &State::TitleChanged));
            }
            watched.append(connect(partial.group, SIGNAL(spacingChanged()), this, SLOT(TitleChanged())));
            watched.append(
                connect(partial.group, SIGNAL(effectiveLayoutDirectionChanged()), this, SLOT(TitleChanged())));
        }
        if (partial.drag) {
            ObserveSlot(partial.drag);
            ObserveSlot(partial.group);
            for (auto *item : {partial.row, partial.group, partial.drag}) {
                watched.append(connect(item, &QQuickItem::visibleChanged, this, &State::TitleChanged));
                watched.append(connect(item, &QQuickItem::enabledChanged, this, &State::TitleChanged));
            }
            auto *meta = partial.drag->metaObject();
            const auto id = meta->property(meta->indexOfProperty("rectId"));
            if (id.hasNotifySignal())
                watched.append(connect(partial.drag, id.notifySignal(), this,
                                       metaObject()->method(metaObject()->indexOfSlot("TitleChanged()"))));
            Observe(partial.drag);
            watched.append(connect(partial.group, SIGNAL(spacingChanged()), this, SLOT(TitleChanged())));
            for (auto *button : partial.buttons) {
                if (!button || !button->inherits("QQuickAbstractButton"))
                    continue;
                watched.append(connect(button, SIGNAL(actionChanged()), this, SLOT(AnchoredCommandChanged())));
                watched.append(connect(button, SIGNAL(checkableChanged()), this, SLOT(AnchoredCommandChanged())));
            }
            watched.append(
                connect(partial.group, SIGNAL(effectiveLayoutDirectionChanged()), this, SLOT(TitleChanged())));
        }
        if (!partial.column && !partial.drag && !partial.logo) {
            if (partial.row)
                namedRow = partial.row;
            if (partial.group)
                namedGroup = partial.group;
            for (auto *item : {namedRow.data(), namedGroup.data()})
                if (item && item->window() == surface)
                    watched.append(connect(item, &QObject::objectNameChanged, this, &State::Schedule));
        }
        if (partial.column) {
            ObserveSlot(partial.column);
            Observe(partial.popupHeader);
            if (partial.row)
                watched.append(connect(partial.row, SIGNAL(spacingChanged()), this, SLOT(TitleChanged())));
        }
        if (partial.row) {
            ObserveSlot(partial.row);
            if (!partial.column && !partial.drag && !partial.logo) {
                ObservePage(partial.row->parentItem());
            } else if (partial.row->parentItem() != root) {
                ObserveSlot(partial.row->parentItem());
            }
            watched.append(connect(root, &QQuickItem::widthChanged, this, &State::Schedule));
        }
        if (!title.row) {
            // A replacement group can be built over several event deliveries.
            if (partial.row && partial.row->parentItem() != root)
                Observe(partial.row);
            if (partial.drag || partial.logo)
                Observe(partial.group);
            else if (partial.group)
                ObserveCommands(partial.group);
            return false;
        }
        row = title.row;
        group = title.group;
        drag = title.drag;
        logo = title.logo;
        label = title.label;
        excluded = !!logo;
        boundWindow = excluded;
        if (excluded) {
            logoWidth = logo->width();
            logoOverlap = false;
            watched.append(connect(logo, &QQuickItem::widthChanged, this, &State::LogoChanged));
            auto *anchors = Edges(logo);
            watched.append(connect(anchors, SIGNAL(leftChanged()), this, SLOT(LogoChanged())));
            watched.append(connect(anchors, SIGNAL(horizontalCenterChanged()), this, SLOT(LogoChanged())));
        }
        anchored = !!drag || excluded;
        auto *context = qmlContext(row);
        QQmlComponent component(context->engine());
        auto source = QByteArray(title.column ? PopupLight : Strip);
        component.setData(source.replace("/*face*/", QuickFace), QUrl());
        QVariantMap properties{{"row", QVariant::fromValue(row.data())},
                               {"guard", QVariant::fromValue(static_cast<QObject *>(this))}};
        for (size_t i = 0; i < (title.column ? 1 : originals.size()); ++i) {
            originals[i] = title.buttons[i];
            properties.insert(QString::fromLatin1(Names[i]), QVariant::fromValue(title.buttons[i]));
        }
        if (anchored)
            properties.insert("directClick", true);
        if (title.directHost || excluded)
            properties.insert("fullRowHeight", true);
        if (excluded)
            properties.insert("signalButtons", true);
        auto *object = component.createWithInitialProperties(properties, context);
        lights = qobject_cast<QQuickItem *>(object);
        if (!lights || !row || !group) {
            delete object;
            return false;
        }
        QQuickItemPrivate::get(lights)->addItemChangeListener(this, QQuickItemPrivate::SiblingOrder);
        lights->setParent(this);
        SyncFlags(false);
        lights->setParentItem(excluded ? group : row);
        Align();
        // Do not overwrite visible/enabled, even temporarily. An invisible,
        // disabled parent suppresses the entire original group while its own
        // bindings keep evaluating. The placeholder retains its sibling order.
        if (!group || lights->parentItem() != (excluded ? group : row) || group->parentItem() != row) {
            Clear();
            return false;
        }
        ObserveFade(root, watched);
        ObserveFade(lights, watched);
        placeholder = new QQuickItem;
        placeholder->setParent(this);
        placeholder->setVisible(false);
        placeholder->setEnabled(false);
        if (anchored) {
            if (excluded) {
                LinkExcludedRow();
                if (!row || !group || !lights || lights->parentItem() != group || !logo || !label ||
                    !lights->isVisible() || lights->width() <= 0 || lights->height() <= 0) {
                    Clear();
                    return false;
                }
            } else {
                Edges(lights)->setLeft(Line(row, Edge::LeftAnchor));
                Edges(lights)->setVerticalCenter(Line(row, Edge::VCenterAnchor));
                lights->ensurePolished();
                LinkEdges();
                if (!drag || !lights || lights->parentItem() != row ||
                    Edges(lights)->left() != Line(row, Edge::LeftAnchor)) {
                    Clear();
                    return false;
                }
            }
            // Only the three window commands enter the disabled holder.
            // The original mixed Row keeps its help and application actions.
            const auto lamps = lights->childItems();
            if (lamps.size() != 3) {
                Clear();
                return false;
            }
            if (title.directHost) {
                const auto buttons = group->childItems();
                if (buttons.size() != 5) {
                    Clear();
                    return false;
                }
                directHost = title.directHost;
                navigation = {buttons.at(0), lamps.at(1), buttons.at(2), lamps.at(2), lamps.at(0)};
                for (auto &item : navigation)
                    item->installEventFilter(this);
            }
            // Preserve an existing keyboard target on both Loader and direct
            // titles. Never take focus from a retained action or the document.
            for (int i = 0; i < int(originals.size()); ++i) {
                if (!originals[i] || !originals[i]->hasActiveFocus())
                    continue;
                QPointer<QQuickItem> target = lamps.at(i);
                target->forceActiveFocus();
                if (!target || !target->hasActiveFocus() || !group || !lights) {
                    Clear();
                    return false;
                }
                break;
            }
            placeholder->setParentItem(group);
            if (!originals[1]) {
                Clear();
                return false;
            }
            placeholder->stackBefore(originals[1]);
            for (int role : {1, 2, 0}) {
                auto *button = originals[role].data();
                if (!button || button->parentItem() != group) {
                    Clear();
                    return false;
                }
                auto *peer = QQuickAccessibleAttached::attachedProperties(button);
                if (peer && !peer->blockSignals(true))
                    mutedPeers[role] = peer;
                button->setParentItem(placeholder);
                if (!originals[role] || button->parentItem() != placeholder || button->isVisible() ||
                    button->isEnabled()) {
                    Clear();
                    return false;
                }
            }
            WatchLabels();
            if (excluded)
                group->ensurePolished();
            Observe(placeholder);
            Observe(group);
            Observe(row);
            SyncFlags();
            if (directHost && drag) {
                // A Row may finish positioning after the last queued refresh.
                // Only follow the already validated drag item, never the scene.
                for (auto signal : {&QQuickItem::xChanged, &QQuickItem::yChanged, &QQuickItem::widthChanged,
                                    &QQuickItem::heightChanged})
                    watched.append(connect(drag, signal, this, &State::DragGeometryChanged));
                PublishDirectCaption(true);
                if (destroyed || !lights || !drag || !row || !group)
                    return false;
            }
            watched.append(connect(lights, &QQuickItem::parentChanged, this, &State::Schedule));
            return true;
        }
        placeholder->setParentItem(row);
        placeholder->stackBefore(group);
        group->setParentItem(placeholder);
        if (!group || group->parentItem() != placeholder || group->isVisible() || group->isEnabled()) {
            Clear();
            return false;
        }
        Observe(placeholder);
        watched.append(connect(group, &QQuickItem::parentChanged, this, &State::Schedule));
        if (row->parentItem() != root)
            Observe(row);
        if (title.column)
            Observe(group);
        else
            ObserveCommands(group);
        // Bindings that reference parent can change their dependencies here.
        SyncFlags();
        watched.append(connect(lights, SIGNAL(reversedChanged()), this, SLOT(Align())));
        watched.append(connect(lights, &QQuickItem::parentChanged, this, &State::Schedule));
        return true;
    }
};

LRESULT CALLBACK Subclass(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
void Release(State *s) {
    s->lease.Clear();
    if (s->AwaitingFirst())
        RemovePropW(s->window, styler::chrome::OriginalTitleProperty);
    RemoveWindowSubclass(s->window, Subclass, SubclassId);
    for (auto name : {styler::OwnerProperty, styler::AdapterProperty, styler::InlineProperty,
                      styler::AttachTimingProperty, styler::SynchronousStartupProperty})
        RemovePropW(s->window, name);
    delete s;
}
LRESULT CALLBACK Subclass(HWND h, UINT message, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR ref) {
    auto *s = reinterpret_cast<State *>(ref);
    // QWindow can defer or merge Resize events across two synchronous
    // size changes. Retire the press before returning to the caller.
    if (message == WM_SIZE || styler::QtTitleInputInterrupted(message, w, l))
        s->CancelPresses();
    if (message == WM_STYLECHANGED && l)
        s->ToolStyleChanged(w, *reinterpret_cast<const STYLESTRUCT *>(l));
    if (message == WM_WINDOWPOSCHANGED && l && (reinterpret_cast<const WINDOWPOS *>(l)->flags & SWP_FRAMECHANGED))
        s->FrameChanged();
    if (message == styler::QueryMessage())
        return s->changing ? styler::TransitionBusy : styler::Acknowledged;
    if (message == styler::DiagnosticMessage())
        return s->Metric(static_cast<styler::Metric>(w));
    if (message == styler::DetachMessage()) {
        if (reinterpret_cast<HWND>(w) != s->owner || !s->watch.Matches(l))
            return 0;
        if (s->changing)
            return styler::TransitionBusy;
        Release(s);
        return styler::Acknowledged;
    }
    if (s->watch.Take(message, w, l)) {
        if (s->watch.ReleaseRequested() || !IsWindow(s->owner) || WaitForSingleObject(s->process, 0) == WAIT_OBJECT_0) {
            if (s->changing)
                s->watch.Defer();
            else
                Release(s);
        }
        return 0;
    }
    if (message == WM_NCDESTROY) {
        s->destroyed = true;
        if (s->changing) {
            s->lease.Clear();
            RemoveWindowSubclass(h, Subclass, SubclassId);
            s->deleteLater();
        } else {
            Release(s);
        }
    }
    return DefSubclassProc(h, message, w, l);
}
} // namespace

extern "C" __declspec(dllexport) DWORD WINAPI MacdowsTitleLayoutProbeV1(const styler::AdapterContextV1 *c) {
    if (!styler::ValidContext(c))
        return ERROR_NOT_SUPPORTED;
    const auto title = Find(QuickWindow(c->window));
    return title.row || title.loader ? ERROR_SUCCESS : ERROR_NOT_SUPPORTED;
}
extern "C" __declspec(dllexport) DWORD WINAPI MacdowsTitleLayoutAttachV1(const styler::AdapterContextV1 *c) {
    if (!styler::ValidContext(c))
        return ERROR_INVALID_PARAMETER;
    auto *window = QuickWindow(c->window);
    if (!window || styler::QtTitleLease<State>::Find(c->window))
        return ERROR_NOT_SUPPORTED;
    auto *s = new State(window);
    s->lease.Link(c->window, s);
    s->window = c->window;
    s->owner = c->owner;
    DWORD pid{};
    GetWindowThreadProcessId(c->owner, &pid);
    s->process = OpenProcess(SYNCHRONIZE, FALSE, pid);
    if (!s->process || !s->watch.Start(c->window, s->process, c->owner) ||
        !SetWindowSubclass(c->window, Subclass, SubclassId, reinterpret_cast<DWORD_PTR>(s)) || !s->Begin() ||
        s->destroyed || !SetPropW(c->window, styler::OwnerProperty, c->owner)) {
        Release(s);
        return ERROR_NOT_SUPPORTED;
    }
    return ERROR_SUCCESS;
}

extern "C" __declspec(dllexport) DWORD WINAPI MacdowsTitleLayoutWithFrameV1(const styler::AdapterContextV1 *c,
                                                                            styler::OpenNativeFrameV1 open) {
    if (!styler::ValidContext(c) || c->adapterId != 257)
        return ERROR_INVALID_PARAMETER;
    // A skin can keep WS_CAPTION while removing the nonclient area.
    // Prefer its QML row, including a pending Loader.
    const auto result = MacdowsTitleLayoutProbeV1(c);
    if (result == ERROR_SUCCESS)
        return open ? MacdowsTitleLayoutAttachV1(c) : result;
    auto *window = QuickWindow(c->window);
    if (!window || !window->contentItem() || window->visibility() == QWindow::FullScreen || !window->mask().isEmpty() ||
        GetMenu(c->window) || ClientOwnsFrame(window) ||
        (!IsWindowVisible(c->window) && GetPropW(c->window, styler::PendingShowProperty) != c->owner))
        return ERROR_NOT_SUPPORTED;
    // Only an actual QQuickWindow may delegate its native caption. A mixed
    // QApplication also contains QWidgetWindow handles and popup surfaces.
    const auto type = window->type();
    const bool dialog = type == Qt::Dialog || type == Qt::Sheet;
    const bool tool = type == Qt::Tool;
    if (type != Qt::Window && !dialog && !tool)
        return ERROR_NOT_SUPPORTED;
    if (auto *parent = window->transientParent(); parent && (dialog || tool)) {
        // A transient parent may be a QWidgetWindow. Never create its HWND.
        if (!parent->handle() || GetWindow(c->window, GW_OWNER) != reinterpret_cast<HWND>(parent->winId()))
            return ERROR_NOT_SUPPORTED;
    }
    const auto flags = window->flags();
    // The Windows plugin can supply WS_SYSMENU for a close button even
    // without an explicit WindowSystemMenuHint. Verify the HWND below.
    constexpr auto required = Qt::WindowTitleHint | Qt::WindowCloseButtonHint;
    // An uncustomized QML ApplicationWindow supplies just Qt::Window.
    // Its native style below carries the actual system command rights.
    if ((flags != Qt::WindowFlags(type) && (flags & required) != required) ||
        (flags & (Qt::FramelessWindowHint | Qt::WindowTransparentForInput | Qt::WindowDoesNotAcceptFocus)))
        return ERROR_NOT_SUPPORTED;
#if QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
    if (flags & (Qt::ExpandedClientAreaHint | Qt::NoTitleBarBackgroundHint))
        return ERROR_NOT_SUPPORTED;
#endif
    const DWORD style = GetWindowLongW(c->window, GWL_STYLE);
    const DWORD ex = GetWindowLongW(c->window, GWL_EXSTYLE);
    if ((style & (WS_CHILD | WS_CAPTION | WS_SYSMENU)) != (WS_CAPTION | WS_SYSMENU) ||
        (ex & (WS_EX_LAYERED | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT | WS_EX_NOREDIRECTIONBITMAP)) ||
        bool(ex & WS_EX_TOOLWINDOW) != tool || (tool && (ex & WS_EX_APPWINDOW)) ||
        ((ex & WS_EX_CONTEXTHELP) && (!dialog || (style & (WS_MINIMIZEBOX | WS_MAXIMIZEBOX)))))
        return ERROR_NOT_SUPPORTED;
    return open ? open(c, nullptr) : ERROR_SUCCESS;
}

#include "qt-quick-inline.moc"
