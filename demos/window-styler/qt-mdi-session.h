#pragma once
#include "qt-mdi-document.h"
#include "qt-stock-dock.h"
#include <QFormLayout>
#include <QGridLayout>
#include <QFrame>
#include <QGroupBox>
#include <QSplitter>
#include <QScrollArea>
#include <QToolBox>
#include <QStackedLayout>
#include <QStackedWidget>
#include <QTabWidget>
#include <functional>
#include <utility>

namespace macdows {
// Follow layout membership, not QObject ancestry alone. A detached widget
// may still be a child of its old page. Never walk another window's chrome,
// a document's contents or a custom scroll area's private viewport.
struct CentralDocuments {
    QList<QPointer<QMdiArea>> areas;
    using Containers = QHash<QWidget *, QPointer<QWidget>>;
    Containers containers;
    bool workspace{};

    static bool standard(QLayout *layout) {
        return qobject_cast<QBoxLayout *>(layout) || qobject_cast<QGridLayout *>(layout) ||
               qobject_cast<QStackedLayout *>(layout) || qobject_cast<QFormLayout *>(layout);
    }
    void visitLayout(QWidget *parent, QLayout *layout) {
        // Public content widgets can use application-defined QLayouts.
        // Follow their registered items only, including owned sublayouts.
        if (!layout || (!standard(layout) && !contentSlot(parent)))
            return;
        for (int i = 0; i < layout->count(); ++i) {
            auto *item = layout->itemAt(i);
            if (!item)
                continue;
            if (auto *nested = item->layout()) {
                if (nested->parent() == layout)
                    visitLayout(parent, nested);
            } else if (auto *child = item->widget()) {
                // Only registered stack pages can acquire a content layout
                // later. Ordinary layout children may be private controls.
                if (qobject_cast<QStackedLayout *>(layout))
                    visitSlot(parent, child);
                else
                    visit(parent, child);
            }
        }
    }
    void visit(QWidget *parent, QWidget *widget) {
        if (!widget || widget->parentWidget() != parent || widget->isWindow())
            return;
        if (auto *area = qobject_cast<QMdiArea *>(widget)) {
            if (area->viewport())
                areas.append(area);
            return;
        }
        // Only the widget returned by the public content slot belongs to a
        // scroll area. In particular, a child of the viewport may be an
        // overlay or an item editor. Never enumerate viewport children.
        if (auto *scroll = qobject_cast<QScrollArea *>(widget)) {
            auto *viewport = scroll->viewport();
            if (!viewport || viewport->parentWidget() != scroll || viewport->isWindow())
                return;
            containers.insert(scroll, scroll);
            containers.insert(viewport, viewport);
            visitSlot(viewport, scroll->widget());
            return;
        }
        if (qobject_cast<QMainWindow *>(widget) || qobject_cast<QDockWidget *>(widget) ||
            qobject_cast<QMdiSubWindow *>(widget) || qobject_cast<QAbstractScrollArea *>(widget))
            return;
        if (auto *tools = qobject_cast<QToolBox *>(widget)) {
            containers.insert(tools, tools);
            for (int i = 0; i < tools->count(); ++i) {
                auto *page = tools->widget(i);
                auto *viewport = page ? page->parentWidget() : nullptr;
                auto *scroll = viewport ? qobject_cast<QScrollArea *>(viewport->parentWidget()) : nullptr;
                if (scroll && scroll->viewport() == viewport && scroll->widget() == page)
                    visit(tools, scroll);
            }
        } else if (auto *tabs = qobject_cast<QTabWidget *>(widget)) {
            containers.insert(tabs, tabs);
            // The pages live in a stack, not in the tab bar's own layout.
            // During the first Show the page is already in the stack, but
            // the tab bar's count can still be zero.
            auto *page = tabs->widget(0);
            auto *stack = page ? qobject_cast<QStackedWidget *>(page->parentWidget()) : nullptr;
            // Before the first page there is no parent link from a page.
            // Watch only a unique empty direct stack. Actual document areas
            // must still belong to tabs->widget(i) once the page is inserted.
            if (!page && !tabs->count()) {
                const auto direct = tabs->findChildren<QStackedWidget *>(QString(), Qt::FindDirectChildrenOnly);
                if (direct.size() == 1 && !direct.first()->count() && !direct.first()->isWindow())
                    stack = direct.first();
            }
            if (stack && stack->parentWidget() == tabs) {
                containers.insert(stack, stack);
                for (int i = 0; i < stack->count(); ++i)
                    visitSlot(stack, tabs->widget(i));
            }
        } else if (auto *split = qobject_cast<QSplitter *>(widget)) {
            containers.insert(split, split);
            for (int i = 0; i < split->count(); ++i)
                visitSlot(split, split->widget(i));
        } else if (standard(widget->layout()) || (contentSlot(widget) && widget->layout())) {
            containers.insert(widget, widget);
            visitLayout(widget, widget->layout());
        }
    }
    // Follow only the public body of a dock or a registered stack page.
    // Embedded frames contribute their central layout, never their own
    // docks, menus, toolbars or other private children.
    // Only plain containers expose their whole layout as application content.
    // QLabel, item views and other QFrame subclasses can have private layouts.
    static bool contentSlot(QObject *object) {
        return object && (object->metaObject() == &QWidget::staticMetaObject ||
                          object->metaObject() == &QFrame::staticMetaObject ||
                          object->metaObject() == &QGroupBox::staticMetaObject);
    }
    // Only a public content slot can wait for a layout. Do not observe
    // arbitrary empty widgets inside a layout or adopt unmanaged children.
    void visitSlot(QWidget *parent, QWidget *widget) {
        if (contentSlot(widget) && !widget->layout() && widget->parentWidget() == parent && !widget->isWindow())
            containers.insert(widget, widget);
        else
            visit(parent, widget);
    }
    // A newly revealed page may get its first layout in the same call
    // stack. Recheck public membership now, before ChildAdded on the page.
    static bool blankPage(QWidget *widget) {
        if (!contentSlot(widget) || widget->layout())
            return false;
        auto *parent = widget->parentWidget();
        if (!parent)
            return false;
        if (auto *stack = qobject_cast<QStackedLayout *>(parent->layout()))
            return stack->indexOf(widget) >= 0;
        if (auto *split = qobject_cast<QSplitter *>(parent))
            return split->indexOf(widget) >= 0;
        auto *scroll = qobject_cast<QScrollArea *>(parent->parentWidget());
        return scroll && scroll->viewport() == parent && scroll->widget() == widget;
    }
    static bool panelBody(QObject *object) {
        return contentSlot(object) || qobject_cast<QMainWindow *>(object) || qobject_cast<QStackedWidget *>(object) ||
               qobject_cast<QMdiArea *>(object) || qobject_cast<QSplitter *>(object) ||
               qobject_cast<QTabWidget *>(object) || qobject_cast<QScrollArea *>(object) ||
               qobject_cast<QToolBox *>(object);
    }
    void visitPanel(QDockWidget *panel) {
        if (!panel)
            return;
        auto *body = panel->widget();
        if (!body || body->parentWidget() != panel || body->isWindow())
            return;
        auto page = [this](QWidget *parent, QWidget *widget) {
            if (!widget || widget->parentWidget() != parent || widget->isWindow())
                return;
            if (auto *frame = qobject_cast<QMainWindow *>(widget)) {
                containers.insert(frame, frame);
                visitSlot(frame, frame->centralWidget());
            } else if (panelBody(widget))
                visitSlot(parent, widget);
        };
        if (auto *stack = qobject_cast<QStackedWidget *>(body)) {
            containers.insert(stack, stack);
            for (int i = 0; i < stack->count(); ++i)
                page(stack, stack->widget(i));
        } else
            page(panel, body);
    }
    explicit CentralDocuments(QMainWindow *frame) {
        auto *center = frame->centralWidget();
        visitSlot(frame, center);
        if (!center || !containers.contains(center))
            return;
        // A stock central layout can gain its first document next to
        // ordinary content. Never infer a workspace from the private
        // layout of an arbitrary control, item view or embedded frame.
        if (auto *tabs = qobject_cast<QTabWidget *>(center)) {
            auto *page = tabs->widget(0);
            workspace = page ? containers.contains(page->parentWidget()) : !tabs->count() && containers.size() == 2;
        } else {
            workspace = contentSlot(center) || qobject_cast<QScrollArea *>(center) ||
                        qobject_cast<QToolBox *>(center) || qobject_cast<QStackedWidget *>(center) ||
                        qobject_cast<QSplitter *>(center);
        }
    }
};

// Central MDI areas and direct dock panels share the owning frame. Avoid
// QApplication: mixed applications can have separately configured frames.
class MainWindowTitles final : public MdiMenuOrigins {
    QPointer<QMainWindow> host;
    struct Region {
        QPointer<QMdiArea> area;
        QPointer<QWidget> viewport;
        QPointer<MdiTitle> maximized;
    };
    QList<Region> regions;
    CentralDocuments::Containers containers;
    QPointer<QWidget> central;
    QPointer<QMenuBar> bar;
    QHash<QMdiSubWindow *, QPointer<MdiDocument>> documents;
    QHash<QDockWidget *, QPointer<StockDockTitle>> panels;
    bool queued{}, deferred{}, closing{}, retireWhenIdle{}, panelsDirty{true}, treeDirty{true};
    std::function<void()> resume;

    void settled() override {
        if (retireWhenIdle) {
            retireWhenIdle = false;
            deleteLater();
        } else if (!closing) {
            if (deferred) {
                deferred = false;
                schedule();
            }
            if (resume)
                resume();
        }
    }
    bool belongs(QDockWidget *panel) const {
        return host && panel && panel->parentWidget() == host && panel->layout() &&
               StockDockTitle::inLayout(host, panel);
    }
    bool ownsSurface(QMdiArea *area) const {
        if (!host || !area)
            return false;
        auto *surface = area->window();
        if (surface == host)
            return true;
        // Qt keeps a floating dock in its main window's dock layout.
        // Its document is local to that tool, not to any other top-level.
        auto *panel = qobject_cast<QDockWidget *>(surface);
        return panel && panel->isFloating() && panels.contains(panel) && belongs(panel);
    }
    void releasePanel(QDockWidget *panel) {
        auto title = panels.take(panel);
        treeDirty = true;
        // removeDockWidget() only hides the panel. Its next add/show may
        // paint synchronously without another ChildAdded on this host.
        if (closing || !host || panel->parentWidget() != host)
            panel->removeEventFilter(this);
        delete title.data();
    }
    void followPanel(QDockWidget *panel) {
        if (closing || !host || !panel || panel->parentWidget() != host || panels.contains(panel))
            return;
        panel->installEventFilter(this);
        if (!belongs(panel))
            return;
        // Installing the slot can itself send Polish/Show or open another
        // panel. Reserve this instance before entering the framework.
        panels.insert(panel, nullptr);
        treeDirty = true;
        QPointer<QDockWidget> actual(panel);
        auto *title = new StockDockTitle(panel, this);
        if (!actual) {
            panels.remove(panel);
            delete title;
            return;
        }
        title->setParent(this);
        panels[panel] = title;
        connect(panel, &QObject::destroyed, title, [this, panel, title] {
            panels.remove(panel);
            title->deleteLater();
        });
    }
    void reconcilePanels() {
        panelsDirty = false;
        for (auto *panel : panels.keys())
            if (panels.contains(panel) && !belongs(panel))
                releasePanel(panel);
        if (!host || closing)
            return;
        QList<QPointer<QDockWidget>> pending;
        const auto children = host->findChildren<QDockWidget *>(QString(), Qt::FindDirectChildrenOnly);
        for (auto *panel : children)
            if (!panels.contains(panel))
                pending.append(panel);
        for (const auto &panel : std::as_const(pending))
            followPanel(panel);
    }
    void remove(QMdiSubWindow *doc) {
        auto title = documents.take(doc);
        if (!title)
            return;
        doc->removeEventFilter(this);
        delete title.data();
    }
    bool isContainer(QObject *obj) const {
        if (!obj)
            return false;
        if (obj == host)
            return true;
        return obj->isWidgetType() && containers.value(static_cast<QWidget *>(obj)) == obj;
    }
    // Both a layout and a dock may remove a page while retaining its
    // parent. Keep the Show filter so reusing it needs no new ChildAdded.
    bool canReturn(QWidget *widget) const {
        auto *parent = widget->parentWidget();
        return isContainer(parent) || panels.contains(qobject_cast<QDockWidget *>(parent));
    }
    bool isArea(QObject *obj) const {
        for (const auto &region : regions)
            if (region.area == obj)
                return true;
        return false;
    }
    bool isViewport(QObject *obj) const {
        for (const auto &region : regions)
            if (region.viewport == obj)
                return true;
        return false;
    }
    bool belongs(QMdiSubWindow *doc) const {
        if (!doc)
            return false;
        for (const auto &region : regions)
            if (region.area && region.viewport && doc->parentWidget() == region.viewport)
                return doc->mdiArea() == region.area;
        return false;
    }
    void dropRegion(int index) {
        const auto old = regions.takeAt(index);
        if (old.viewport)
            old.viewport->removeEventFilter(this);
        if (old.area && (closing || !canReturn(old.area)))
            old.area->removeEventFilter(this);
        delete old.maximized.data();
    }
    void pruneDocuments() {
        // Returning a style can synchronously close another document.
        for (auto *doc : documents.keys())
            if (documents.contains(doc) && !belongs(doc))
                remove(doc);
    }
    void leaving(QWidget *branch) {
        // Release before an ancestor starts serving another top-level window.
        for (int i = regions.size() - 1; i >= 0; --i) {
            const auto &entry = regions.at(i);
            if (!entry.area || entry.viewport == branch || entry.area == branch || branch->isAncestorOf(entry.area))
                dropRegion(i);
        }
        pruneDocuments();
    }
    void follow(QMdiSubWindow *doc) {
        if (closing || documents.contains(doc) || !belongs(doc))
            return;
        // At this point startup may have finished. Bind only verified stock
        // actions or an explicit declaration, never guesses based on captions.
        rememberExisting(doc);
        documents.insert(doc, nullptr);
        QPointer<QMdiSubWindow> actual(doc);
        auto *title = new MdiDocument(doc, this);
        if (!actual) {
            delete title;
            documents.remove(doc);
            return;
        }
        title->setParent(this);
        documents[doc] = title;
        doc->installEventFilter(this);
        connect(doc, &QObject::destroyed, title, [this, doc, title] {
            documents.remove(doc);
            title->deleteLater();
        });
    }
    void reconcile() {
        if (closing || !host || updating())
            return;
        Update operation(this);
        if (panelsDirty)
            reconcilePanels();
        if (closing || !host)
            return;
        if (treeDirty || central != host->centralWidget()) {
            treeDirty = false;
            central = host->centralWidget();
            CentralDocuments next(host);
            for (auto *panel : panels.keys())
                if (belongs(panel))
                    next.visitPanel(panel);
            const auto previous = std::move(containers);
            containers = next.containers;
            for (const auto &widget : previous)
                if (widget && !isContainer(widget) && !canReturn(widget))
                    widget->removeEventFilter(this);
            for (const auto &widget : next.containers) {
                if (!widget || previous.value(widget))
                    continue;
                widget->installEventFilter(this);
                // A pre-created document area can join a delayed layout
                // without another ChildAdded. Show rechecks membership
                // before the first paint, just as for a newly added area.
                if (!widget->layout() && CentralDocuments::contentSlot(widget)) {
                    const auto staged = widget->findChildren<QMdiArea *>(QString(), Qt::FindDirectChildrenOnly);
                    for (auto *area : staged)
                        if (!area->isWindow() && area->isHidden())
                            area->installEventFilter(this);
                }
            }
            for (int i = regions.size() - 1; i >= 0; --i) {
                const auto &entry = regions.at(i);
                if (!ownsSurface(entry.area) || !next.areas.contains(entry.area) || !entry.viewport ||
                    entry.area->viewport() != entry.viewport)
                    dropRegion(i);
            }
            for (const auto &nextArea : next.areas) {
                if (!host || closing)
                    return;
                if (!ownsSurface(nextArea) || isArea(nextArea) || !nextArea->viewport())
                    continue;
                regions.append(Region{nextArea, nextArea->viewport(), nullptr});
                nextArea->installEventFilter(this);
                nextArea->viewport()->installEventFilter(this);
            }
        }
        pruneDocuments();
        if (!host || closing)
            return;
        QList<QPointer<QMdiSubWindow>> pending;
        for (const auto &entry : std::as_const(regions)) {
            if (!entry.area || !entry.viewport)
                continue;
            const auto children = entry.area->subWindowList();
            for (auto *doc : children)
                if (!documents.contains(doc))
                    pending.append(doc);
        }
        for (const auto &doc : std::as_const(pending))
            follow(doc);
        if (!host || closing)
            return;
        QPointer<QMenuBar> menu = qobject_cast<QMenuBar *>(host->menuWidget());
        const bool changed = bar != menu;
        bar = menu;
        for (auto &entry : regions) {
            const bool localMenu = host && menu && entry.area && entry.area->window() == host;
            if (changed || !localMenu)
                delete entry.maximized.data();
            if (!closing && localMenu && !entry.maximized) {
                // Qt can merge an embedded panel document into the top-level
                // menu. MdiTitle verifies both original corners against the
                // active document before touching either one.
                entry.maximized = new MdiTitle(entry.area, menu, this);
                entry.maximized->setParent(this);
            }
        }
    }
    void schedule() {
        if (queued || closing)
            return;
        queued = true;
        QMetaObject::invokeMethod(
            this,
            [this] {
                queued = false;
                // A modal loop can drain this event during an outer style change.
                if (updating())
                    deferred = true;
                else
                    reconcile();
            },
            Qt::QueuedConnection);
    }
    bool eventFilter(QObject *obj, QEvent *event) override {
        if (closing || !host)
            return false;
        const auto type = event->type();
        switch (type) {
        case QEvent::ChildAdded:
        case QEvent::ChildRemoved:
        case QEvent::ChildPolished:
        case QEvent::Show:
        case QEvent::Hide:
        case QEvent::Polish:
        case QEvent::ParentChange:
        case QEvent::ParentAboutToChange:
        case QEvent::LayoutRequest:
            break;
        default:
            return false;
        }
        if (obj == host && type == QEvent::ChildPolished) {
            auto *panel = qobject_cast<QDockWidget *>(static_cast<QChildEvent *>(event)->child());
            if (panel) {
                Update operation(this);
                followPanel(panel);
            }
            return false;
        }
        if (auto *panel = qobject_cast<QDockWidget *>(obj)) {
            if (type == QEvent::ParentAboutToChange && !updating()) {
                Update operation(this);
                leaving(panel);
                treeDirty = true;
                schedule();
            } else if (type == QEvent::Hide || type == QEvent::ParentChange) {
                if (type == QEvent::ParentChange && panel->parentWidget() != host) {
                    panel->removeEventFilter(this);
                    if (!updating()) {
                        Update operation(this);
                        releasePanel(panel);
                    }
                }
                panelsDirty = treeDirty = true;
                schedule();
            } else if (type == QEvent::Show && !updating() && CentralDocuments::panelBody(panel->widget())) {
                if (!panels.contains(panel))
                    panelsDirty = true;
                treeDirty = true;
                reconcile();
            } else if (type == QEvent::Show || type == QEvent::Polish) {
                Update operation(this);
                followPanel(panel);
                if (treeDirty)
                    schedule();
            } else if (type == QEvent::ChildAdded || type == QEvent::ChildPolished || type == QEvent::ChildRemoved) {
                auto *child = static_cast<QChildEvent *>(event)->child();
                // setWidget() can polish a replacement before it becomes
                // the body. Catch its Show and check actual slot ownership.
                if (CentralDocuments::panelBody(child)) {
                    if (type != QEvent::ChildRemoved)
                        child->installEventFilter(this);
                    treeDirty = true;
                    schedule();
                }
            }
            return false;
        }
        const bool container = isContainer(obj);
        const bool viewport = isViewport(obj);
        const bool area = isArea(obj);
        if (container || area || viewport) {
            if (type == QEvent::ChildAdded || type == QEvent::ChildRemoved) {
                auto *child = static_cast<QChildEvent *>(event)->child();
                if (!child->isWidgetType())
                    return false;
                // A widget may still have the base meta-object. Catch Show
                // even if the host draws it before the next posted event.
                if (type == QEvent::ChildAdded && (container || viewport))
                    child->installEventFilter(this);
                if (obj == host)
                    panelsDirty = true;
                if (!viewport)
                    treeDirty = true;
                schedule();
            } else if (type == QEvent::Hide && panels.contains(qobject_cast<QDockWidget *>(obj->parent()))) {
                // setWidget() hides the old body before committing its replacement.
                treeDirty = true;
                schedule();
            } else if (container && treeDirty && type == QEvent::ChildPolished && qobject_cast<QSplitter *>(obj)) {
                // A splitter may show the page before inserting it into its
                // list. Its new handle is polished after the slot exists.
                auto *child = static_cast<QChildEvent *>(event)->child();
                if (!updating() && qobject_cast<QSplitterHandle *>(child))
                    reconcile();
            } else if (type == QEvent::Show && !updating()) {
                // A floating panel may have opened this session while Qt
                // was still restoring the main layout. Recheck final slots.
                if (obj == host)
                    panelsDirty = true;
                reconcile();
            } else if (obj != host && type == QEvent::ParentAboutToChange) {
                treeDirty = true;
                if (!updating()) {
                    Update operation(this);
                    leaving(static_cast<QWidget *>(obj));
                }
                schedule();
            } else if (type == QEvent::ParentChange) {
                treeDirty = true;
                schedule();
            } else if (container && type == QEvent::LayoutRequest) {
                // QLayout::removeWidget does not change the widget's parent.
                if (obj != host || (host && central != host->centralWidget()))
                    treeDirty = true;
                if (treeDirty || (host && qobject_cast<QMenuBar *>(host->menuWidget()) != bar))
                    schedule();
            }
            return false;
        }
        if (type != QEvent::Show && type != QEvent::ParentChange)
            return false;
        auto *parentPanel = qobject_cast<QDockWidget *>(obj->parent());
        if (obj->parent() && (isContainer(obj->parent()) || (parentPanel && panels.contains(parentPanel)))) {
            if (type == QEvent::Show) {
                if (parentPanel && parentPanel->widget() != obj)
                    return false;
                obj->removeEventFilter(this);
                auto *child = static_cast<QWidget *>(obj);
                if (parentPanel || child == host->centralWidget() || qobject_cast<QMdiArea *>(child) ||
                    qobject_cast<QSplitter *>(child) || qobject_cast<QTabWidget *>(child) ||
                    qobject_cast<QScrollArea *>(child) || qobject_cast<QToolBox *>(child) ||
                    qobject_cast<QMainWindow *>(child) || CentralDocuments::standard(child->layout()) ||
                    (child->layout() && CentralDocuments::contentSlot(child)) || CentralDocuments::blankPage(child)) {
                    treeDirty = true;
                    if (updating())
                        schedule();
                    else
                        reconcile();
                }
            }
            return false;
        }
        if (type == QEvent::ParentChange && obj->parent() && isViewport(obj->parent()))
            return false;
        auto *doc = qobject_cast<QMdiSubWindow *>(obj);
        if (!doc)
            obj->removeEventFilter(this);
        else if (type == QEvent::Show && belongs(doc)) {
            // A different document may be drawn inside a style callback.
            // follow() reserves its entry before entering the framework.
            Update operation(this);
            follow(doc);
        } else if (updating())
            schedule();
        else {
            Update operation(this);
            obj->removeEventFilter(this);
            remove(doc);
        }
        return false;
    }

  public:
    explicit MainWindowTitles(QMainWindow *root, std::function<void()> onSettled)
        : host(root), resume(std::move(onSettled)) {}
    void start() {
        host->installEventFilter(this);
        reconcile();
    }
    void cancelInput() {
        for (const auto &title : std::as_const(panels))
            if (title)
                title->cancelInput();
        for (const auto &entry : std::as_const(regions))
            if (entry.maximized)
                entry.maximized->cancelInput();
        for (const auto &title : std::as_const(documents))
            if (title)
                title->cancelInput();
    }
    void stop() {
        closing = true;
        resume = {};
        if (host)
            host->removeEventFilter(this);
        // Native destruction may run inside a style callback. Keep both
        // the registry and the active adapter alive through that stack.
        if (updating())
            retireWhenIdle = true;
        else
            delete this;
    }
    ~MainWindowTitles() override {
        closing = true;
        while (!panels.isEmpty())
            releasePanel(panels.constBegin().key());
        while (!regions.isEmpty())
            dropRegion(regions.size() - 1);
        while (!documents.isEmpty())
            remove(documents.constBegin().key());
    }
};
} // namespace macdows
