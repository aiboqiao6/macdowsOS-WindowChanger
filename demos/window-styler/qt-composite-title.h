#pragma once
#include "qt-title-light.h"
#include <QBoxLayout>
#include <QMenuBar>
#include <QToolBar>
#include <QThread>
#include <array>
#include <utility>

namespace macdows {
// For a host whose caption actions are represented by composite widgets
// (e.g. an image and text), with no QAbstractButton or dynamic Qt runtime.
// The host supplies the actual window actions, never inferred from glyphs.
class QtCompositeTitle final : public QObject {
  public:
    struct Part {
        QPointer<QWidget> view;
        QPointer<QAction> command;
    };
    struct Row {
        QPointer<QBoxLayout> layout;
        Part close, minimize, zoom;
    };

  private:
    struct Batch {
        QPointer<QWidget> scope;
        explicit Batch(QWidget *w) : scope(w && w->updatesEnabled() ? w : nullptr) {
            if (scope)
                scope->setUpdatesEnabled(false);
        }
        ~Batch() {
            if (scope)
                scope->setUpdatesEnabled(true);
        }
    };
    QPointer<QWidget> scope, group;
    QPointer<QBoxLayout> row;
    QPointer<QLayout> stack;
    struct Alignment {
        Qt::Alignment saved{}, applied{};
        bool active{};
        void adjust(QLayout *layout, QLayoutItem *item, bool restore, Qt::Alignment desired = {}) {
            const auto flags = item->alignment();
            const auto horizontal = flags & Qt::AlignHorizontal_Mask;
            if (!active || horizontal != applied)
                saved = horizontal;
            if (restore)
                desired = saved;
            active = !restore;
            applied = desired;
            if (desired != horizontal) {
                item->setAlignment((flags & ~Qt::AlignHorizontal_Mask) | desired);
                layout->invalidate();
            }
        }
    } stackAlignment, rowAlignment;

    // The row can be centered twice, first in its header and then
    // by a vertical stack. Retain the host's latest vertical alignment.
    void alignHeader(bool restore) {
        auto *header = row ? row->parentWidget() : nullptr;
        auto *outer = header ? header->parentWidget() : nullptr;
        auto *parent = outer ? qobject_cast<QBoxLayout *>(outer->layout()) : nullptr;
        if (parent && parent->direction() != QBoxLayout::TopToBottom &&
            parent->direction() != QBoxLayout::BottomToTop)
            parent = nullptr;
        if (stack != parent) {
            stack = parent;
            stackAlignment = {};
        }
        const int index = stack ? stack->indexOf(header) : -1;
        if (index >= 0) {
            // Clearing the centering flag alone lets Qt place a capped
            // header at the logical start in right-to-left windows.
            Qt::Alignment edge{};
            if (header->maximumWidth() < QWIDGETSIZE_MAX || header->sizePolicy().horizontalPolicy() == QSizePolicy::Fixed)
                edge = Qt::AlignAbsolute | Qt::AlignLeft;
            stackAlignment.adjust(stack, stack->itemAt(index), restore, edge);
        }
        if (row)
            rowAlignment.adjust(row, row, restore);
        if (index >= 0)
            stack->activate();
        if (restore) {
            stack.clear();
            stackAlignment = rowAlignment = {};
        }
    }
    std::array<Part, 3> parts{};
    std::array<QPointer<QAction>, 3> standard{};
    bool windowReady() const {
        return scope && scope->isWindow() && scope->windowFlags().testFlag(Qt::FramelessWindowHint) &&
               (scope->windowType() == Qt::Window || scope->windowType() == Qt::Dialog);
    }
    Part windowPart(QWidget *view, size_t i) {
        if (!view)
            return {};
        auto &command = standard[i];
        if (!command) {
            command = new QAction(this);
            connect(command, &QAction::triggered, this, [this, i] {
                if (!windowReady() || changing || !group || parts[i].command != standard[i] || !scope->isVisible() ||
                    !scope->isEnabled() || scope->isFullScreen() || scope->isMinimized())
                    return;
                if (i == 0)
                    scope->close(); // The host retains closeEvent, including veto.
                else if (i == 1)
                    scope->showMinimized();
                else if (scope->isMaximized())
                    scope->showNormal();
                else
                    scope->showMaximized();
            });
        }
        const auto name = view->accessibleName();
        const auto fallback = i == 0 ? tr("Close") : i == 1 ? tr("Minimize") : tr("Maximize or restore");
        command->setIconText(name.isEmpty() ? fallback : name);
        command->setToolTip(view->toolTip().isEmpty() ? command->iconText() : view->toolTip());
        return {view, command};
    }
    // Keep the host's explicit state separate from inherited disablement.
    // Only the original widget is retired. Its QAction remains executable.
    std::array<bool, 3> wasDisabled{};
    std::array<QPointer<QtTitleLight>, 3> lights{};
    bool changing{}, retiring{};

    bool valid(QBoxLayout *layout, const std::array<Part, 3> &next) const {
        auto *header = layout ? layout->parentWidget() : nullptr;
        if (!scope || !header || header->thread() != thread() || header == scope || !scope->isAncestorOf(header) ||
            header->window() != scope->window() || header->layout() != layout || qobject_cast<QMenuBar *>(header) ||
            qobject_cast<QToolBar *>(header) || !layout->isEnabled() || layout->menuBar() ||
            (layout->direction() != QBoxLayout::LeftToRight && layout->direction() != QBoxLayout::RightToLeft))
            return false;
        for (size_t i = 0; i < next.size(); ++i) {
            auto *view = next[i].view.data();
            auto *cmd = next[i].command.data();
            if (i && !view && !cmd)
                continue;
            if (!view || !cmd || view->parentWidget() != header || view->isWindow() || view == group ||
                layout->indexOf(view) < 0 || view->sizePolicy().retainSizeWhenHidden() ||
                (view->isHidden() && !(group && parts[i].view == view)) || cmd->thread() != thread() ||
                cmd->isCheckable() || !cmd->isVisible() || cmd->menu() || cmd->signalsBlocked())
                return false;
            for (size_t j = 0; j < i; ++j)
                if (next[j].view == view || next[j].command == cmd)
                    return false;
        }
        return true;
    }
    void clear() {
        auto old = group;
        group.clear();
        if (old) {
            if (row)
                row->removeWidget(old);
            old->hide();
            if (old)
                old->deleteLater();
        }
        for (auto &key : lights) {
            if (key)
                key->cancelPress();
            key.clear();
        }
        for (size_t i = 0; i < parts.size(); ++i) {
            auto &part = parts[i];
            if (part.view && !wasDisabled[i])
                part.view->setEnabled(true);
            if (part.view && row && part.view->parentWidget() == row->parentWidget() && row->indexOf(part.view) >= 0)
                part.view->show();
            part = {};
        }
        alignHeader(true);
        if (row)
            row->activate();
        row.clear();
    }
    void sync(size_t i) {
        auto &p = parts[i];
        auto *key = lights[i].data();
        if (!key)
            return;
        key->cancelPress();
        const bool enabled = p.view && p.command && !wasDisabled[i] && p.command->isEnabled() &&
                             p.command->isVisible() && !p.command->isCheckable() && !p.command->menu() &&
                             !p.command->signalsBlocked();
        if (p.command) {
            key->setAccessibleName(p.command->iconText());
            key->setToolTip(p.command->toolTip());
        }
        key->setEnabled(enabled);
    }
    void add(size_t i, QHBoxLayout *strip) {
        auto &p = parts[i];
        auto *key = new QtTitleLight(group, QColor(macdows::QtTitleLight::Tints[i]), p.command.data());
        lights[i] = key;
        strip->addWidget(key);
        connect(key, &QAbstractButton::clicked, this, [this, i, key] {
            if (changing || !scope || !group || lights[i] != key || !key->takePress() || !key->isVisible() ||
                !key->isEnabled() || !QtTitleLight::inputAllowed(key))
                return;
            auto &p = parts[i];
            if (!row || group->parentWidget() != row->parentWidget() || row->indexOf(group) < 0 || !p.view ||
                !p.view->isHidden() || p.view->isEnabled() || wasDisabled[i] ||
                p.view->parentWidget() != row->parentWidget() || row->indexOf(p.view) < 0 || !p.command ||
                !p.command->isEnabled() || !p.command->isVisible() || p.command->signalsBlocked() ||
                p.command->isCheckable() || p.command->menu())
                return;
            p.command->trigger(); // May synchronously destroy both the window and this session.
        });
        auto update = [self = QPointer<QtCompositeTitle>(this), i, key] {
            if (self && self->lights[i] == key && !self->changing)
                self->sync(i);
        };
        connect(p.command, &QAction::changed, key, update);
        connect(p.command, &QObject::destroyed, key, [key] {
            key->cancelPress();
            key->setEnabled(false);
        });
        connect(p.view, &QObject::destroyed, key, [key] {
            key->cancelPress();
            key->setEnabled(false);
        });
        sync(i);
    }
    bool apply(const Row &spec) {
        const std::array<Part, 3> next{spec.close, spec.minimize, spec.zoom};
        if (!valid(spec.layout, next))
            return false;
        auto *header = spec.layout->parentWidget();
        bool reuse = group && row == spec.layout && group->parentWidget() == header;
        for (size_t i = 0; i < next.size(); ++i)
            if (parts[i].view != next[i].view || parts[i].command != next[i].command ||
                bool(lights[i]) != bool(next[i].view))
                reuse = false;
        if (!reuse) {
            clear();
            if (!valid(spec.layout, next) || retiring)
                return false;
            row = spec.layout;
            parts = next;
            for (size_t i = 0; i < parts.size(); ++i)
                wasDisabled[i] = parts[i].view && parts[i].view->testAttribute(Qt::WA_ForceDisabled);
            group = new QWidget(header);
            group->setLayoutDirection(Qt::LeftToRight);
            auto *strip = new QHBoxLayout(group);
            strip->setSpacing(0);
            for (size_t i = 0; i < parts.size(); ++i)
                if (parts[i].view)
                    add(i, strip);
            group->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Preferred);
        } else {
            for (size_t i = 0; i < parts.size(); ++i) {
                if (parts[i].view && !parts[i].view->testAttribute(Qt::WA_ForceDisabled))
                    wasDisabled[i] = false;
                sync(i);
            }
        }
        if (!row || !group || !group->layout())
            return false;
        alignHeader(false);
        if (!group || !row || retiring)
            return false;
        const bool directStack = stack && stack->parentWidget() == scope && stack->indexOf(header) >= 0;
        const int outside = directStack ? scope->contentsMargins().left() + stack->contentsMargins().left() : 0;
        const int left = qMax(0, QtTitleLight::leadingInset(header, row) - outside);
        auto *strip = group->layout();
        const QMargins padding(left, 0, 0, 0);
        if (strip->contentsMargins() != padding)
            strip->setContentsMargins(padding);
        group->setFixedWidth(left + strip->count() * QtTitleLight::Slot);
        for (auto &p : parts) {
            if (p.view) {
                p.view->hide();
                if (p.view)
                    p.view->setEnabled(false);
            }
            if (retiring || !row || !group)
                return false;
        }
        const bool reverse = (row->direction() == QBoxLayout::RightToLeft) != header->isRightToLeft();
        const auto index = row->indexOf(group);
        if (index < 0 || index != (reverse ? row->count() - 1 : 0)) {
            if (index >= 0)
                row->removeWidget(group);
            row->insertWidget(reverse ? row->count() : 0, group, 0, Qt::AlignAbsolute | Qt::AlignLeft);
        } else if (row->itemAt(index)->alignment() != (Qt::AlignAbsolute | Qt::AlignLeft))
            row->setAlignment(group, Qt::AlignAbsolute | Qt::AlignLeft);
        group->show();
        if (!row || !group)
            return false;
        row->activate();
        return group && row && !retiring;
    }

  public:
    // One session per top-level window or embedded tool. Invoke around the
    // host's synchronous build, style change, direction change or rebuild.
    // No application event filter, external observer or geometry is required.
    explicit QtCompositeTitle(QWidget &owner) : scope(&owner) {}
    ~QtCompositeTitle() override {
        Batch batch(scope);
        changing = true;
        clear();
    }
    // Only for host-confirmed standard window commands without actions.
    // Construct the row in commit(), after the host finishes its template.
    Row windowRow(QBoxLayout *layout, QWidget *close, QWidget *minimize = nullptr, QWidget *zoom = nullptr) {
        if (!changing || !windowReady() || !layout || !close || QThread::currentThread() != thread())
            return {};
        return {layout, windowPart(close, 0), windowPart(minimize, 1), windowPart(zoom, 2)};
    }
    template <class Build> bool commit(Build &&build) {
        if (!scope || QThread::currentThread() != scope->thread())
            return false;
        if (changing) {
            // The original style callback must still run. Two nested
            // publications cannot both claim the same controls.
            retiring = true;
            std::forward<Build>(build)();
            return false;
        }
        Batch batch(scope);
        struct Finish {
            QPointer<QtCompositeTitle> owner;
            bool done{};
            ~Finish() {
                if (!owner)
                    return;
                if (!done)
                    owner->clear();
                if (owner)
                    owner->changing = owner->retiring = false;
            }
        } finish{this};
        changing = true;
        for (auto &key : lights)
            if (key)
                key->cancelPress();
        auto spec = std::forward<Build>(build)();
        finish.done = finish.owner && scope && !retiring && apply(spec);
        return finish.done;
    }
    void detach() {
        if (changing) {
            retiring = true;
            return;
        }
        Batch batch(scope);
        changing = true;
        clear();
        changing = retiring = false;
    }
};
} // namespace macdows
