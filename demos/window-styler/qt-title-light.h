#pragma once
#include <QAbstractButton>
#include <QAction>
#include <QApplication>
#include <QWindow>
#include <QLayout>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <array>

namespace macdows {
class QtTitleUpdates : public QObject {
    unsigned depth{};

  protected:
    virtual void settled() {}

  public:
    // A controller may request restoration from inside the host's style or
    // menu callbacks. Finish the outermost mutation before returning the row.
    class Update {
        QPointer<QtTitleUpdates> owner;

      public:
        explicit Update(QtTitleUpdates *o) : owner(o) {
            if (owner)
                ++owner->depth;
        }
        Update(const Update &) = delete;
        ~Update() {
            if (owner && !--owner->depth)
                owner->settled();
        }
    };
    bool updating() const {
        return depth != 0;
    }
};

// QAbstractButton tracks a drag, but does not paint our custom face.
// Keep hover local to this button, including moves during a mouse grab.
class QtTitleFeedback {
    bool inside{};

  public:
    void clear(QAbstractButton *key) {
        if (inside) {
            inside = false;
            key->update();
        }
    }
    bool observe(QAbstractButton *key, QEvent *e) {
        const auto type = e->type();
        if (type == QEvent::ActivationChange)
            key->update();
        if (type == QEvent::WindowDeactivate || type == QEvent::WindowBlocked || type == QEvent::Hide ||
            type == QEvent::UngrabMouse || type == QEvent::FocusOut ||
            (type == QEvent::EnabledChange && !key->isEnabled())) {
            clear(key);
            return false;
        }
        if (type == QEvent::Enter || type == QEvent::Leave || type == QEvent::MouseMove) {
            const bool over = type == QEvent::Enter ||
                              (type == QEvent::MouseMove && key->rect().contains(static_cast<QMouseEvent *>(e)->pos()));
            if (inside != over) {
                inside = over;
                key->update();
            }
        }
        return true;
    }
    bool hovered() const { return inside; }
};

class QtTitleLight final : public QAbstractButton {
    QColor color;
    bool held{}, retired{}, armed{};
    QtTitleFeedback feedback;
    bool event(QEvent *e) override {
        const auto t = e->type();
        if (!feedback.observe(this, e))
            cancelPress();
        if (t == QEvent::MouseButtonPress || t == QEvent::MouseButtonDblClick || t == QEvent::MouseButtonRelease) {
            if (static_cast<QMouseEvent *>(e)->button() == Qt::LeftButton) {
                held = t != QEvent::MouseButtonRelease;
                retired = false;
            }
        } else if (t == QEvent::MouseMove && retired && held) {
            e->accept();
            return true;
        }
        return QAbstractButton::event(e);
    }

  public:
    static constexpr int Slot = 20;
    static constexpr int Leading = 8;
    // Count existing physical padding once, including nested layouts.
    static int leadingInset(const QWidget *header, const QLayout *row, const QLayout *edge = nullptr) {
        const int used = header->contentsMargins().left() + row->contentsMargins().left() +
                         (edge && edge != row ? edge->contentsMargins().left() : 0);
        return qMax(0, Leading - used);
    }
    static constexpr std::array<const char *, 3> Tints{"#ff5f57", "#ffbd2e", "#28c840"};
    static void paintFace(QAbstractButton *key, QColor tint, bool available, bool hovered) {
        const bool enabled = available && key->isEnabled();
        const bool down = enabled && key->isDown();
        const qreal radius = qMin(6., qMin(key->width(), key->height()) / 2.);
        if (radius <= 0)
            return;
        QPainter painter(key);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.translate(QRectF(key->rect()).center());
        painter.scale(radius / 6., radius / 6.);
        painter.setPen(Qt::NoPen);
        const auto base = key->isActiveWindow() ? tint : QColor("#b5b5b5");
        painter.setBrush(!enabled ? QColor("#969696") : down ? base.darker(130) : base);
        painter.drawEllipse(QPointF(), 6., 6.);
        if (!enabled || (!hovered && !down))
            return;
        painter.setPen(QPen(QColor("#4c3f31"), 1.35, Qt::SolidLine, Qt::RoundCap));
        if (tint == QColor(Tints[0]))
            painter.rotate(45);
        painter.drawLine(QPointF(-3., 0.), QPointF(3., 0.));
        if (tint != QColor(Tints[1]))
            painter.drawLine(QPointF(0., -3.), QPointF(0., 3.));
    }
    QtTitleLight(QWidget *parent, QColor tint, QAction *command) : QtTitleLight(parent, tint, command->iconText()) {}
    QtTitleLight(QWidget *parent, QColor tint, const QString &name) : QAbstractButton(parent), color(tint) {
        connect(this, &QAbstractButton::pressed, this, [this] { armed = !retired; });
        setFocusPolicy(Qt::NoFocus);
        setAccessibleName(name);
        setToolTip(name);
        setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
        setMouseTracking(true);
        setFixedWidth(Slot);
    }
    // Popups own input. A modal blocks windows outside its own branch,
    // and a window-modal dialog only blocks its owner's window family.
    // Consult other open modals only for unrelated window-modal branches.
    static bool inputAllowed(const QWidget *source) {
        if (!source || QApplication::activePopupWidget())
            return false;
        auto *modal = QGuiApplication::modalWindow();
        if (!modal)
            return true;
        auto *target = source->window()->windowHandle();
        if (!target)
            return false;
        auto belongs = [target](QWindow *w) { return w == target || w->isAncestorOf(target); };
        if (belongs(modal))
            return true;
        auto family = [](QWindow *w) {
            while (auto *owner = w->parent(QWindow::IncludeTransients))
                w = owner;
            return w;
        };
        auto blocks = [&](QWindow *w) {
            return w->modality() == Qt::ApplicationModal ||
                   (w->modality() == Qt::WindowModal && family(w) == family(target));
        };
        if (blocks(modal))
            return false;
        const auto windows = QGuiApplication::topLevelWindows();
        for (auto *other : windows)
            if (other != modal && other->isVisible() && other->isModal() && !belongs(other) && blocks(other))
                return false;
        return true;
    }
    bool takePress() {
        const bool valid = armed;
        armed = false;
        return valid;
    }
    void cancelPress() {
        feedback.clear(this);
        armed = false;
        retired = held;
        if (isDown())
            setDown(false);
    }
    QSize sizeHint() const override {
        return {Slot, 16}; // Keep compact menu and dock heights.
    }
    void paintEvent(QPaintEvent *) override {
        paintFace(this, color, isEnabled(), feedback.hovered() && !retired);
    }
};
} // namespace macdows
