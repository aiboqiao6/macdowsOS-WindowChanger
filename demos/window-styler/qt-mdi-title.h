#pragma once

// Host integration for the standard Qt Widgets maximized MDI system menu.
// Construct on the GUI thread, one per area, after installing its menu bar.
#include "qt-title-light.h"
#include "qt-mdi-commands.h"
#include <QApplication>
#include <QEvent>
#include <QHBoxLayout>
#include <QHash>
#include <QMainWindow>
#include <QMdiArea>
#include <QMdiSubWindow>
#include <QMenu>
#include <QMouseEvent>
#include <QMenuBar>
#include <QPainter>
#include <QPointer>
#include <QScopedValueRollback>
#include <QStyle>
#include <QProxyStyle>
#include <QStyleFactory>
#include <array>

namespace macdows {
// Record the menu while Qt builds the subwindow, before its layout exists.
// Waiting for Show loses provenance if the host has already called
// setSystemMenu(). The startup plugin sees the construction events.
// Header users can retain a separately verified set across detach/attach.
class MdiMenuOrigins : public QtTitleUpdates {
    struct Entry {
        QPointer<QMenu> menu;
        std::array<QPointer<QAction>, 8> actions{};
    };
    QHash<QMdiSubWindow *, Entry> originals;
    void remember(QMdiSubWindow *doc, const Entry &entry) {
        originals.insert(doc, entry);
        connect(doc, &QObject::destroyed, this, [this, doc] { originals.remove(doc); });
    }

  public:
    void actionAdded(QObject *object) {
        auto *menu = qobject_cast<QMenu *>(object);
        auto *doc = menu ? qobject_cast<QMdiSubWindow *>(menu->parent()) : nullptr;
        if (!doc || doc->layout() || originals.contains(doc))
            return;
        const auto items = menu->actions();
        if (items.size() != 8)
            return;
        Entry entry;
        entry.menu = menu;
        for (int i = 0; i < 8; ++i)
            entry.actions[i] = items[i];
        remember(doc, entry);
    }
    bool rememberExisting(QMdiSubWindow *doc);
    bool transferred(QMdiSubWindow *doc, QMenu *menu, MdiTitleCommands &roles) const;
    bool lookup(QMdiSubWindow *doc, QMenu *menu, std::array<QPointer<QAction>, 8> &items) const {
        const auto it = originals.constFind(doc);
        if (it == originals.constEnd() || it->menu != menu)
            return false;
        items = it->actions;
        return true;
    }
};

class MdiTitle final : public QObject {
    friend class MdiDocument;
    friend class MdiMenuOrigins;
    using Light = QtTitleLight;
    static QStyle *copyStyle(const QStyle *style) {
        // Qt 5 registers the factory key in objectName. Both paths verify
        // the clone's meta-object before assigning it to a proxy.
#if QT_VERSION < QT_VERSION_CHECK(6, 1, 0)
        return QStyleFactory::create(style->objectName());
#else
        return QStyleFactory::create(style->name());
#endif
    }
    // Qt 5 forwards even DeferredDelete to the base style. Dispatch that
    // event on the actual receiver so retiring a private proxy releases
    // the whole copy. Never change disposal of styles owned by the host.
    class OwnedStyle : public QProxyStyle {
      public:
        explicit OwnedStyle(QStyle *base) : QProxyStyle(base) {}

      protected:
        bool event(QEvent *event) override {
            if (event->type() == QEvent::DeferredDelete)
                return QObject::event(event);
            return QProxyStyle::event(event);
        }
    };
    // In an RTL menu the physical left corner is the controller itself.
    // QMdiSubWindow uses that object's identity for title propagation and
    // restoration. Keep it as the layout host, retire its painted controls.
    class ControllerStyle final : public OwnedStyle {
      public:
        QPointer<QWidget> content;
        ControllerStyle(QStyle *base, QWidget *lights) : OwnedStyle(base), content(lights) {}
        QSize sizeFromContents(ContentsType type, const QStyleOption *o, const QSize &s,
                               const QWidget *w = nullptr) const override {
            if (type == CT_MdiControls && content)
                return content->sizeHint();
            return QProxyStyle::sizeFromContents(type, o, s, w);
        }
        void drawComplexControl(ComplexControl c, const QStyleOptionComplex *o, QPainter *p,
                                const QWidget *w = nullptr) const override {
            if (c == CC_MdiControls && content)
                return;
            QProxyStyle::drawComplexControl(c, o, p, w);
        }
        QRect subControlRect(ComplexControl c, const QStyleOptionComplex *o, SubControl sc,
                             const QWidget *w = nullptr) const override {
            if (c == CC_MdiControls && content)
                return {};
            return QProxyStyle::subControlRect(c, o, sc, w);
        }
        SubControl hitTestComplexControl(ComplexControl c, const QStyleOptionComplex *o, const QPoint &p,
                                         const QWidget *w = nullptr) const override {
            if (c == CC_MdiControls && content)
                return SC_None;
            return QProxyStyle::hitTestComplexControl(c, o, p, w);
        }
    };
    QPointer<ControllerStyle> mirrorStyle;
    QPointer<QHBoxLayout> mirrorLayout;
    QPointer<QMdiArea> area;
    QPointer<QMenuBar> bar;
    QPointer<QMdiSubWindow> doc;
    QPointer<QWidget> icon, controls, row;
    QPointer<QMenu> system, observedMenu;
    QMetaObject::Connection menuDestroyed;
    // Keep the initial menu for every document, including inactive ones.
    // A replacement may use identical icons for unrelated application actions.
    QHash<QMdiSubWindow *, QPointer<QMenu>> initialMenus;
    std::array<QPointer<QAction>, 3> actions{};
    std::array<QPointer<Light>, 3> lights{};
    bool changing{}, pending{}, returning{};
    static constexpr auto left = Qt::TopLeftCorner;
    static constexpr auto right = Qt::TopRightCorner;

    // Qt creates the original command objects in its constructor, before
    // the host can insert menu items. Display order alone is not identity.
    // Keep the verified objects even across a temporary removal, so that
    // an application action with a matching icon cannot take their place.
    class SystemCommands {
        QPointer<MdiMenuOrigins> origins;
        const bool tracked;
        bool declared{}, moved{};
        QPointer<QMdiSubWindow> document;
        QPointer<QMenu> source;
        std::array<QPointer<QAction>, 8> originals{};

      public:
        explicit SystemCommands(MdiMenuOrigins *registry) : origins(registry), tracked(registry != nullptr) {}
        enum Role {
            Restore,
            Move,
            Size,
            Minimize,
            Maximize,
            Top,
            Separator,
            Close
        };
        MdiMenuOrigins *registry() const {
            return origins;
        }
        bool custom() const {
            return declared || moved;
        }
        bool canFollow(QMdiSubWindow *w) const {
            return tracked || w->property(MdiTitleCommands::property).isValid();
        }
        QAction *operator[](Role role) const {
            return originals[role];
        }
        bool present(QMenu *menu) const {
            if (!menu || source != menu)
                return false;
            auto *owner = qobject_cast<QMdiSubWindow *>(menu->parent());
            if (!owner || owner != document || owner->systemMenu() != menu)
                return false;
            const auto value = owner->property(MdiTitleCommands::property);
            if (custom() || value.isValid()) {
                MdiTitleCommands roles;
                const bool valid = value.isValid() ? declared && MdiTitleCommands::read(value, menu, roles)
                                                   : moved && origins && origins->transferred(owner, menu, roles);
                return valid && originals[Close] == roles.close && originals[Minimize] == roles.minimize &&
                       originals[Maximize] == roles.maximize && originals[Restore] == roles.restore;
            }
            const auto displayed = menu->actions();
            for (int role = 0; role < int(originals.size()); ++role) {
                auto *item = originals[role].data();
                if (!item || item->parent() != menu || item->isSeparator() != (role == Separator) ||
                    item->isCheckable() != (role == Top) || item->menu() || !displayed.contains(item))
                    return false;
            }
            return true;
        }
        bool bind(QMdiSubWindow *w) {
            auto *menu = w->systemMenu();
            if (!menu || menu->parent() != w)
                return false;
            if (document == w && source == menu && present(menu))
                return true;
            const auto value = w->property(MdiTitleCommands::property);
            // An untracked late integration may never re-identify a removed
            // stock action by looking at the next set of menu icons.
            if (!tracked && !custom() && document == w && source == menu && !value.isValid())
                return false;
            document = w;
            source = nullptr;
            declared = moved = false;
            originals = {};
            if (value.isValid() || tracked) {
                MdiTitleCommands roles;
                if (value.isValid()) {
                    if (!MdiTitleCommands::read(value, menu, roles))
                        return false;
                    declared = true;
                } else {
                    if (!origins)
                        return false;
                    if (origins->lookup(w, menu, originals)) {
                        source = menu;
                        return present(menu);
                    }
                    if (!origins->transferred(w, menu, roles))
                        return false;
                    moved = true;
                }
                source = menu;
                originals[Close] = roles.close;
                originals[Minimize] = roles.minimize;
                originals[Maximize] = roles.maximize;
                originals[Restore] = roles.restore;
                return true;
            }
            // Late header-only integration can check the stock construction
            // order and icons, but cannot identify reskinned commands.
            const auto &children = w->children();
            const auto index = children.indexOf(menu);
            if (index < 0 || index >= children.indexOf(w->layout()))
                return false;
            std::array<QAction *, 8> candidates{};
            int count = 0;
            for (auto *child : menu->children()) {
                auto *action = qobject_cast<QAction *>(child);
                if (!action || action == menu->menuAction())
                    continue;
                candidates[count++] = action;
                if (count == int(candidates.size()))
                    break;
            }
            if (count != int(candidates.size()))
                return false;
            auto matches = [&](Role role, QStyle::StandardPixmap id) {
                auto expected = w->style()->standardIcon(id, nullptr, w).pixmap(16);
                return !expected.isNull() && candidates[role]->icon().pixmap(16).toImage() == expected.toImage();
            };
            if (!matches(Close, QStyle::SP_TitleBarCloseButton) || !matches(Minimize, QStyle::SP_TitleBarMinButton) ||
                !matches(Restore, QStyle::SP_TitleBarNormalButton) || !matches(Maximize, QStyle::SP_TitleBarMaxButton))
                return false;
            source = menu;
            for (int i = 0; i < count; ++i)
                originals[i] = candidates[i];
            return present(menu);
        }
    };
    SystemCommands commands;
    // A modal dialog can briefly clear the active document during
    // reactivation. Keep only an existing row for the same current document.
    // New bindings and command dispatch still require the active document.
    QMdiSubWindow *layoutDocument() const {
        if (!area)
            return nullptr;
        auto *active = area->activeSubWindow();
        if (!active && row && doc && area->currentSubWindow() == doc)
            return doc;
        return active;
    }
    bool current(bool detaching = false) const {
        if (!area || !bar || !doc || !row || !controls || !icon || !system ||
            bar->isRightToLeft() != bool(mirrorLayout) || layoutDocument() != doc || !doc->isMaximized() ||
            doc->isHidden() || doc->mdiArea() != area || area->viewMode() != QMdiArea::SubWindowView ||
            doc->systemMenu() != system || doc->maximizedButtonsWidget() != controls ||
            doc->maximizedSystemMenuIconWidget() != icon || (!detaching && bar->cornerWidget(right) != controls) ||
            controls->parentWidget() != bar || bar->window() != area->window() || row->isHidden())
            return false;
        if (mirrorLayout) {
            if (!mirrorStyle || controls->style() != mirrorStyle || controls->layout() != mirrorLayout ||
                mirrorLayout->indexOf(row) != 0 || row->parentWidget() != controls || bar->cornerWidget(left) != icon ||
                icon->parentWidget() != bar)
                return false;
        } else if (bar->cornerWidget(left) != row || icon->parentWidget() != row || row->parentWidget() != bar) {
            return false;
        }
        for (int i = 0; i < 3; ++i)
            if (bool(lights[i]) != bool(actions[i]))
                return false;
        return commands.present(system) && actions[0] == commands[SystemCommands::Close] &&
               actions[1] == commands[SystemCommands::Minimize] && actions[2] == commands[SystemCommands::Restore];
    }
    void cancel() {
        for (auto &light : lights)
            if (light)
                light->cancelPress();
    }
    void updateCommands() {
        for (int i = 0; i < 3; ++i) {
            if (!lights[i] || !actions[i])
                continue;
            // Restore may also be offered to a minimized-only document.
            // The maximized controller only has the green role with Maximize.
            const auto flags = doc->windowFlags();
            lights[i]->setVisible(actions[i]->isVisible() && (i != 2 || flags.testFlag(Qt::WindowMaximizeButtonHint)) &&
                                  (!commands.custom() || i != 1 || flags.testFlag(Qt::WindowMinimizeButtonHint)));
            lights[i]->setEnabled(actions[i]->isEnabled() && doc && doc->isEnabled());
        }
    }
    // An active document may publish its menu before inserting the
    // commands. Keep only that menu observed while the title is handed back.
    void watchSystem(QMenu *menu) {
        if (observedMenu == menu)
            return;
        if (observedMenu)
            observedMenu->removeEventFilter(this);
        disconnect(menuDestroyed);
        observedMenu = menu;
        if (!menu)
            return;
        menu->installEventFilter(this);
        menuDestroyed = connect(menu, &QObject::destroyed, this, [this] {
            cancel();
            schedule();
        });
    }
    // Qt removes the right corner first, then expects its own system
    // label in the left slot. During same-document reactivation it puts
    // both back synchronously. Keep the row and the disabled controller.
    void returnLabel() {
        if (icon && icon->parentWidget() == row && bar) {
            icon->setParent(bar);
            if (bar->cornerWidget(left) == row) {
                bar->setCornerWidget(icon, left);
                icon->show();
            }
        }
    }
    void release() {
        MdiMenuOrigins::Update operation(commands.registry());
        QScopedValueRollback<bool> guard(changing, true);
        returning = false;
        cancel();
        if (controls)
            controls->removeEventFilter(this);
        if (row) {
            row->removeEventFilter(this);
            row->hide();
            returnLabel();
            if (bar && bar->cornerWidget(left) == row)
                bar->setCornerWidget(nullptr, left);
            row->deleteLater();
        }
        if (mirrorLayout || mirrorStyle) {
            delete mirrorLayout.data();
            if (mirrorStyle) {
                mirrorStyle->content = nullptr;
                if (controls && controls->style() == mirrorStyle) {
                    controls->setStyle(nullptr);
                    mirrorStyle->deleteLater();
                }
                mirrorStyle = nullptr;
            }
            if (bar && controls && bar->cornerWidget(right) == controls && controls->parentWidget() == bar)
                bar->setCornerWidget(controls, right);
        } else if (controls) {
            controls->setEnabled(true);
            if (bar && bar->cornerWidget(right) == controls && controls->parentWidget() == bar)
                controls->show();
        }
        row = icon = controls = nullptr;
        doc = nullptr;
        system = nullptr;
        lights = {};
        actions = {};
    }
    void sync() {
        if (changing)
            return;
        MdiMenuOrigins::Update operation(commands.registry());
        QScopedValueRollback<bool> guard(changing, true);
        auto *active = layoutDocument();
        if (returning) {
            returning = false;
            if (active && active == doc && bar && controls && row && icon && !mirrorLayout &&
                bar->cornerWidget(right) == controls && controls->parentWidget() == bar &&
                bar->cornerWidget(left) == icon && icon->parentWidget() == bar && row->parentWidget() == bar &&
                row->layout()) {
                bar->setCornerWidget(row, left);
                row->layout()->addWidget(icon);
                icon->show();
                row->show();
            }
        }
        watchSystem(active && active->isMaximized() ? active->systemMenu() : nullptr);
        // A replacement menu can keep the exact same command objects.
        // Preserve their controls when Qt also kept the same menu corners.
        if (row && doc && doc == active && system != observedMenu && commands.canFollow(doc) && commands.bind(doc)) {
            cancel();
            system = observedMenu;
        }
        if (current()) {
            const auto oldSize = mirrorLayout ? row->sizeHint() : QSize();
            updateCommands();
            if (mirrorLayout && oldSize != row->sizeHint())
                bar->setCornerWidget(controls, right);
            if (!mirrorLayout) {
                controls->setEnabled(false);
                controls->hide();
            }
            return;
        }
        if (row || controls)
            release();
        if (!area || !bar || !bar->isVisible() || area->viewMode() != QMdiArea::SubWindowView)
            return;
        auto *w = area->activeSubWindow();
        auto *host = qobject_cast<QMainWindow *>(area->window());
        if (!w || !host || host->menuWidget() != bar || !w->isMaximized() || !w->isVisible())
            return;
        auto *a = w->maximizedSystemMenuIconWidget();
        auto *b = w->maximizedButtonsWidget();
        if (!a || !b || a != bar->cornerWidget(left) || b != bar->cornerWidget(right) || !a->isVisible() ||
            !b->isVisible() || !b->isEnabled() ||
            (initialMenus.value(w) != w->systemMenu() && !commands.canFollow(w)) || !commands.bind(w))
            return;
        QStyle *base = nullptr;
        if (bar->isRightToLeft()) {
            if (b->layout() || b->testAttribute(Qt::WA_SetStyle) || b->style() != QApplication::style())
                return;
            base = copyStyle(b->style());
            if (!base || base->metaObject() != b->style()->metaObject()) {
                delete base;
                return;
            }
        }
        icon = a;
        controls = b;
        doc = w;
        system = w->systemMenu();
        actions = {commands[SystemCommands::Close], commands[SystemCommands::Minimize],
                   commands[SystemCommands::Restore]};
        row = new QWidget(base ? b : bar.data());
        row->setLayoutDirection(Qt::LeftToRight);
        auto *box = new QHBoxLayout(row);
        box->setContentsMargins(Light::Leading, 0, 0, 0);
        box->setSpacing(0);
        for (int i = 0; i < 3; ++i) {
            if (!actions[i])
                continue;
            auto *light = new Light(row, QColor(macdows::QtTitleLight::Tints[i]), actions[i]);
            lights[i] = light;
            box->addWidget(light);
            connect(light, &QAbstractButton::clicked, this, [this, light, i] {
                if (!light->takePress() || changing || lights[i] != light || !attached() ||
                    area->activeSubWindow() != doc || !light->isVisible() || !light->isEnabled() || !doc->isVisible() ||
                    !doc->isEnabled() || !Light::inputAllowed(light) || !actions[i]->isVisible() ||
                    !actions[i]->isEnabled())
                    return;
                actions[i]->trigger();
            });
        }
        updateCommands();
        if (base) {
            mirrorLayout = new QHBoxLayout(controls);
            mirrorLayout->setContentsMargins(0, 0, 0, 0);
            mirrorLayout->setSpacing(0);
            mirrorLayout->setSizeConstraint(QLayout::SetNoConstraint);
            mirrorLayout->addWidget(row);
            row->show();
            mirrorStyle = new ControllerStyle(base, row);
            mirrorStyle->setParent(controls);
            controls->setStyle(mirrorStyle);
            bar->setCornerWidget(controls, right);
            mirrorLayout->activate();
        } else {
            bar->setCornerWidget(row, left);
            box->addWidget(icon);
            icon->show();
            row->show();
        }
        if (!current() || !row->isVisible()) {
            release();
            return;
        }
        if (!mirrorLayout) {
            controls->setEnabled(false);
            controls->hide();
        }
        controls->installEventFilter(this);
        row->installEventFilter(this);
    }
    void schedule() {
        if (pending || changing)
            return;
        pending = true;
        QMetaObject::invokeMethod(
            this,
            [this] {
                pending = false;
                sync();
            },
            Qt::QueuedConnection);
    }
    void watch(QMdiSubWindow *w) {
        if (!w)
            return;
        connect(w, &QMdiSubWindow::windowStateChanged, this, &MdiTitle::sync, Qt::UniqueConnection);
        connect(w, &QMdiSubWindow::aboutToActivate, this, &MdiTitle::beforeSwitch, Qt::UniqueConnection);
        w->installEventFilter(this);
        if (initialMenus.contains(w))
            return;
        auto *menu = w->systemMenu();
        initialMenus.insert(w, menu);
        connect(w, &QObject::destroyed, this, [this, w] { initialMenus.remove(w); });
    }
    void beforeSwitch() {
        if (!changing && row && sender() != doc)
            release();
        schedule();
    }
    bool eventFilter(QObject *obj, QEvent *e) override {
        const auto t = e->type();
        if ((obj == bar || obj == row) && (t == QEvent::Move || t == QEvent::Resize)) {
            cancel();
            return false;
        }
        if (changing)
            return false;
        // Qt removes the right controller before looking up the previous
        // left corner. Hand the original label back before that lookup.
        if (MdiTitleCommands::changed(e)) {
            if (obj == doc || (area && obj == area->activeSubWindow())) {
                cancel();
                schedule();
            }
        } else if (obj == controls && t == QEvent::ParentAboutToChange) {
            if (area && !area->activeSubWindow() && current(true)) {
                MdiMenuOrigins::Update operation(commands.registry());
                QScopedValueRollback<bool> guard(changing, true);
                cancel();
                returning = true;
                returnLabel();
            } else {
                release();
            }
            schedule();
        } else if (obj == controls && returning && t == QEvent::ParentChange && controls->parentWidget() == bar) {
            sync();
        } else if (obj == controls && (t == QEvent::Show || t == QEvent::EnabledChange)) {
            sync();
        } else if ((t == QEvent::ActionChanged || t == QEvent::ActionRemoved || t == QEvent::ActionAdded) &&
                   obj == observedMenu) {
            cancel();
            schedule();
        } else if (obj == bar && t == QEvent::LayoutDirectionChange) {
            sync();
        } else if (t == QEvent::WindowDeactivate || t == QEvent::WindowBlocked || t == QEvent::Hide ||
                   t == QEvent::StyleChange || t == QEvent::EnabledChange || t == QEvent::Show ||
                   t == QEvent::ParentChange || t == QEvent::WindowStateChange) {
            cancel();
            schedule();
        } else if (obj == bar && (t == QEvent::ChildAdded || t == QEvent::ChildRemoved)) {
            schedule();
        }
        return false;
    }

  public:
    void cancelInput() {
        cancel();
    }
    MdiTitle(QMdiArea *target, QMenuBar *menu, MdiMenuOrigins *registry = nullptr)
        : area(target), bar(menu), commands(registry) {
        if (!area || !bar)
            return;
        bar->installEventFilter(this);
        area->window()->installEventFilter(this);
        for (auto *w : area->subWindowList())
            watch(w);
        connect(area, &QMdiArea::subWindowActivated, this, [this](QMdiSubWindow *w) {
            if (w != doc)
                cancel();
            watch(w);
            schedule();
        });
        sync();
    }
    ~MdiTitle() override {
        watchSystem(nullptr);
        release();
    }
    bool attached() const {
        return current() && (mirrorLayout ? mirrorStyle->content == row && row->isVisible()
                                          : controls->isHidden() && !controls->isEnabled());
    }
};

// Follow a menu replacement only by the identity of the QActions Qt created
// for this exact document. A missing state command cannot be replaced by a
// lookalike. The new menu must actually own every required action.
inline bool MdiMenuOrigins::transferred(QMdiSubWindow *doc, QMenu *menu, MdiTitleCommands &roles) const {
    const auto it = originals.constFind(doc);
    if (!doc || it == originals.constEnd() || it->menu == menu)
        return false;
    using Commands = MdiTitle::SystemCommands;
    const auto flags = doc->windowFlags();
    const bool minimize = flags.testFlag(Qt::WindowMinimizeButtonHint);
    const bool maximize = flags.testFlag(Qt::WindowMaximizeButtonHint);
    auto action = [&](Commands::Role role) { return it->actions[role].data(); };
    roles = {action(Commands::Close), minimize ? action(Commands::Minimize) : nullptr,
             maximize ? action(Commands::Maximize) : nullptr,
             minimize || maximize ? action(Commands::Restore) : nullptr};
    return roles.valid(menu);
}

// Call once, while the stock menu is still recognizable. A changed menu
// or a replacement QAction must never take the original command's place.
inline bool MdiMenuOrigins::rememberExisting(QMdiSubWindow *doc) {
    if (!doc || originals.contains(doc) || doc->property(MdiTitleCommands::property).isValid())
        return false;
    using Commands = MdiTitle::SystemCommands;
    Commands verified(nullptr);
    if (!verified.bind(doc))
        return false;
    Entry entry;
    entry.menu = doc->systemMenu();
    for (int i = 0; i < int(entry.actions.size()); ++i)
        entry.actions[i] = verified[static_cast<Commands::Role>(i)];
    remember(doc, entry);
    return true;
}
} // namespace macdows
