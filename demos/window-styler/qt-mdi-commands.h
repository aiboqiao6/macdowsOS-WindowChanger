#pragma once

// Optional host contract for QMdiSubWindow::setSystemMenu(). No command is
// inferred from an action label, shortcut, icon or position in a custom menu.
#include <QAction>
#include <QDynamicPropertyChangeEvent>
#include <QMdiSubWindow>
#include <QMenu>
#include <QPointer>
#include <QVariant>
#include <array>

namespace macdows {
struct MdiTitleCommands {
    // Omit unavailable window roles. Either state change also needs a
    // restore command so the document can always get back to normal.
    QPointer<QAction> close, minimize, maximize, restore;

    // Call on the GUI thread after setting the document's system menu.
    // Carry guarded references through Qt, including across a generic plugin
    // boundary. Destroying a menu or command invalidates the declaration.
    bool install(QMdiSubWindow *doc) const {
        auto *menu = doc ? doc->systemMenu() : nullptr;
        if (!valid(menu) || menu->parent() != doc)
            return false;
        QVariantList values;
        for (QObject *item : std::array<QObject *, 5>{menu, close, minimize, maximize, restore})
            // An omitted role must remain distinct from a destroyed action.
            values.append(item ? QVariant::fromValue(Guard(item)) : QVariant());
        QPointer<QMdiSubWindow> target(doc);
        doc->setProperty(property, values);
        MdiTitleCommands current;
        return target && target->systemMenu() == menu && read(target->property(property), menu, current) &&
               current.close == close && current.minimize == minimize && current.maximize == maximize &&
               current.restore == restore;
    }
    static void clear(QMdiSubWindow *doc) {
        if (doc)
            doc->setProperty(property, QVariant());
    }

  private:
    friend class MdiTitle;
    friend class MdiDocument;
    friend class MdiMenuOrigins;
    using Guard = QPointer<QObject>;
    static constexpr const char *property = "_macdows_mdi_commands_v1";
    static bool changed(QEvent *event) {
        return event->type() == QEvent::DynamicPropertyChange &&
               static_cast<QDynamicPropertyChangeEvent *>(event)->propertyName() == property;
    }
    bool valid(QMenu *menu) const {
        const auto *doc = menu ? qobject_cast<QMdiSubWindow *>(menu->parent()) : nullptr;
        if (!doc || doc->systemMenu() != menu || !close ||
            (doc->windowFlags().testFlag(Qt::WindowMinimizeButtonHint) && !minimize) ||
            (doc->windowFlags().testFlag(Qt::WindowMaximizeButtonHint) && !maximize) ||
            bool(restore) != bool(minimize || maximize))
            return false;
        const auto items = menu->actions();
        const std::array<QAction *, 4> roles{close, minimize, maximize, restore};
        for (std::size_t i = 0; i < roles.size(); ++i) {
            auto *item = roles[i];
            if (!item)
                continue;
            if (item->parent() != menu || !items.contains(item) || item->isSeparator() || item->isCheckable() ||
                item->menu())
                return false;
            for (std::size_t j = 0; j < i; ++j)
                if (item == roles[j])
                    return false;
        }
        return true;
    }
    static bool read(const QVariant &value, QMenu *menu, MdiTitleCommands &out) {
        const auto values = value.toList();
        if (values.size() != 5)
            return false;
        auto get = [&](int index) -> QObject * {
            const auto &v = values.at(index);
            return v.userType() == qMetaTypeId<Guard>() ? v.value<Guard>().data() : nullptr;
        };
        if (!menu || get(0) != menu)
            return false;
        std::array<QAction *, 4> actions{};
        for (int i = 0; i < 4; ++i) {
            if (!values.at(i + 1).isValid())
                continue;
            actions[i] = qobject_cast<QAction *>(get(i + 1));
            if (!actions[i])
                return false;
        }
        out = {actions[0], actions[1], actions[2], actions[3]};
        return out.valid(menu);
    }
};
} // namespace macdows
