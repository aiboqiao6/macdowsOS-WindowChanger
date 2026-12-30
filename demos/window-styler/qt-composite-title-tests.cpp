#include "qt-composite-title.h"
#include <QLabel>
#include <QCloseEvent>
#include <QLineEdit>
#include <QPushButton>
#include <QDir>
#include <QPixmap>
#include <cstdio>
#include <memory>
#include <stdexcept>

using Title = macdows::QtCompositeTitle;
using Light = macdows::QtTitleLight;
#define CHECK(x)                                                                                                       \
    do {                                                                                                               \
        if (!(x)) {                                                                                                    \
            std::fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #x);                                                  \
            return false;                                                                                              \
        }                                                                                                              \
    } while (0)

struct Surface final : QWidget {
    QVBoxLayout *stack = new QVBoxLayout(this);
    QLineEdit *edit = new QLineEdit(QStringLiteral("Original document"), this);
    QAction closeAction{QStringLiteral("Close"), this}, minAction{QStringLiteral("Minimize"), this},
        zoomAction{QStringLiteral("Maximize or restore"), this};
    QPointer<QWidget> header;
    QHBoxLayout *row{};
    QWidget *closeView{}, *minView{}, *zoomView{};
    QPushButton *menu{};
    int closes{}, minimizes{}, zooms{}, menus{}, frames{};
    bool painting{}, firstBad{}, veto{};
    void closeEvent(QCloseEvent *event) override {
        if (veto) {
            ++closes;
            event->ignore();
        } else
            QWidget::closeEvent(event);
    }
    Title session{*this};

    explicit Surface(QWidget *parent = nullptr) : QWidget(parent, Qt::Window | Qt::FramelessWindowHint) {
        resize(480, 175);
        stack->setContentsMargins(0, 0, 0, 0);
        stack->addWidget(edit);
        QObject::connect(&closeAction, &QAction::triggered, this, [this] { ++closes; }); // close veto
        QObject::connect(&minAction, &QAction::triggered, this, [this] {
            ++minimizes;
            showMinimized();
        });
        QObject::connect(&zoomAction, &QAction::triggered, this, [this] {
            ++zooms;
            if (isMaximized())
                showNormal();
            else
                showMaximized();
        });
    }
    QWidget *composite(const QString &glyph) {
        auto *view = new QWidget(header);
        auto *layout = new QHBoxLayout(view);
        layout->setContentsMargins(3, 0, 3, 0);
        layout->addWidget(new QLabel(glyph, view));
        row->addWidget(view);
        return view;
    }
    Title::Row spec() {
        return {row,
                {closeView, &closeAction},
                minView ? Title::Part{minView, &minAction} : Title::Part{},
                zoomView ? Title::Part{zoomView, &zoomAction} : Title::Part{}};
    }
    Title::Row create(int count) {
        delete header.data();
        header = new QWidget(this);
        header->setFixedHeight(34);
        row = new QHBoxLayout(header);
        row->setContentsMargins((count - 1) * 4, 0, 8, 0);
        menu = new QPushButton(QStringLiteral("Menu"), header);
        menu->setFocusPolicy(Qt::NoFocus);
        connect(menu, &QPushButton::clicked, this, [this] { ++menus; });
        row->addWidget(menu);
        row->addWidget(new QLabel(QStringLiteral("Composite title"), header), 1);
        minView = count > 1 ? composite(QStringLiteral("-")) : nullptr;
        zoomView = count > 2 ? composite(QStringLiteral("+")) : nullptr;
        closeView = composite(QStringLiteral("x"));
        stack->insertWidget(0, header);
        if (isVisible())
            header->show();
        return spec();
    }
    Light *light(int i) const {
        if (!header)
            return nullptr;
        for (auto *view : header->findChildren<QWidget *>(QString{}, Qt::FindDirectChildrenOnly)) {
            auto *strip = view->layout();
            if (!strip || view->isHidden() || strip->count() <= i)
                continue;
            if (auto *button = dynamic_cast<Light *>(strip->itemAt(i)->widget()))
                return button;
        }
        return nullptr;
    }
    bool intact() const {
        const int count = zoomView ? 3 : minView ? 2 : 1;
        const auto retired = [](QWidget *v) { return !v || (v->isHidden() && !v->isEnabled()); };
        if (!header || !menu->isVisible() || !retired(closeView) || !retired(minView) || !retired(zoomView))
            return false;
        int n{};
        for (auto *key : header->findChildren<QAbstractButton *>())
            if (dynamic_cast<Light *>(key) && key->isVisible())
                ++n;
        if (n != count)
            return false;
        for (int i = 0; i < count; ++i) {
            auto *key = light(i);
            if (!key || key->width() != 20 || !key->isVisible() || key->mapTo(header, QPoint()).x() != 8 + i * 20 ||
                key->height() < 12)
                return false;
        }
        return true;
    }
    void paintEvent(QPaintEvent *ev) override {
        ++frames;
        if (painting && !intact())
            firstBad = true;
        QWidget::paintEvent(ev);
    }
};
static void flush() {
    QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QApplication::processEvents();
    QApplication::processEvents();
}
static bool verify(Surface *parent, int depth) {
    Surface w(parent);
    int count = depth == 0 ? 3 : depth == 1 ? 2 : 1;
    CHECK(w.session.commit([&] { return w.create(count); }));
    w.painting = true;
    w.show();
    flush();
    CHECK(w.frames && !w.firstBad && w.intact());
    const auto shot = w.header->grab();
    const auto folder = qEnvironmentVariable("STYLER_TITLE_PREVIEW");
    if (!folder.isEmpty())
        CHECK(shot.save(QDir(folder).filePath(QStringLiteral("title-%1.png").arg(count))));
    for (int i = 0; i < count; ++i) {
        auto face = w.light(i)->grab().toImage();
        const QColor expected(Light::Tints[i]);
        CHECK(face.pixelColor(face.width() / 2, face.height() / 2) == expected);
        int diameter = 0;
        for (int x = 0; x < face.width(); ++x)
            if (face.pixelColor(x, face.height() / 2) == expected)
                ++diameter;
        CHECK(qAbs(diameter - 12 * face.devicePixelRatio()) <= 2);
    }
    w.edit->setFocus();
    w.edit->setSelection(0, 8);
    w.menu->click();
    CHECK(w.menus == 1);
    w.light(0)->click();
    CHECK(w.closes == 1 && w.isVisible());
    if (count > 2) {
        w.light(2)->click();
        flush();
        CHECK(w.isMaximized() && w.intact());
        w.light(2)->click();
        flush();
        CHECK(!w.isMaximized() && w.zooms == 2 && w.intact());
    }
    if (count > 1) {
        w.light(1)->click();
        flush();
        CHECK(w.minimizes == 1 && w.isMinimized());
        w.showNormal();
        flush();
        CHECK(w.intact());
    }
    w.closeAction.setEnabled(false);
    CHECK(!w.light(0)->isEnabled());
    w.closeAction.setEnabled(true);
    w.closeAction.setIconText(QStringLiteral("Dismiss"));
    CHECK(w.light(0)->accessibleName() == QStringLiteral("Dismiss"));
    auto *red = w.light(0);
    for (int variant = 0; variant < 4; ++variant) {
        const int before = w.frames;
        CHECK(w.session.commit([&] {
            w.setLayoutDirection(variant & 1 ? Qt::RightToLeft : Qt::LeftToRight);
            w.row->setDirection(variant & 2 ? QBoxLayout::RightToLeft : QBoxLayout::LeftToRight);
            w.row->setContentsMargins((variant % 3) * 4, 0, 8, 0);
            w.closeView->show();
            w.header->setStyleSheet(variant & 1 ? QStringLiteral("background:#ddd") : QString());
            w.repaint();
            return w.spec();
        }));
        flush();
        CHECK(w.frames > before && !w.firstBad && w.intact() && w.light(0) == red);
    }
    w.edit->setFocus();
    w.edit->setSelection(0, 8);
    bool rebuilt{};
    QObject::connect(red, &QAbstractButton::released, &w,
                     [&] { rebuilt = w.session.commit([&] { return w.create(count); }); });
    red->click();
    CHECK(rebuilt && w.closes == 1 && red != w.light(0));
    flush();
    CHECK(w.intact() && !w.firstBad);
    CHECK(w.edit->selectedText() == QStringLiteral("Original"));
    w.light(0)->click();
    CHECK(w.closes == 2);
    if (depth < 2)
        CHECK(verify(&w, depth + 1));
    w.painting = false;
    CHECK(!w.session.commit([&] {
        auto invalid = w.spec();
        invalid.minimize = invalid.close;
        return invalid;
    }));
    CHECK(!w.light(0) && w.closeView->isVisible() && w.closeView->isEnabled() && w.menu->isVisible());
    w.closeView->setEnabled(false);
    CHECK(w.session.commit([&] { return w.spec(); }));
    CHECK(w.intact() && !w.light(0)->isEnabled());
    w.session.detach();
    CHECK(w.closeView->isVisible() && !w.closeView->isEnabled());
    w.closeView->setEnabled(true);
    w.header->setEnabled(false);
    CHECK(w.session.commit([&] { return w.spec(); }));
    w.header->setEnabled(true);
    CHECK(w.light(0)->isEnabled() && w.intact());
    w.session.detach();
    CHECK(w.closeView->isEnabled());
    CHECK(w.session.commit([&] { return w.spec(); }));
    CHECK(!w.session.commit([&] {
        w.session.detach();
        return w.spec();
    }));
    CHECK(w.closeView->isVisible() && !w.light(0));
    bool inner{};
    CHECK(!w.session.commit([&] {
        w.session.commit([&] {
            inner = true;
            return w.spec();
        });
        return w.spec();
    }));
    CHECK(inner && !w.light(0) && w.closeView->isVisible());
    CHECK(w.session.commit([&] { return w.spec(); }));
    try {
        w.session.commit([]() -> Title::Row { throw std::runtime_error("host canceled build"); });
        return false;
    } catch (const std::runtime_error &) {
    }
    CHECK(w.updatesEnabled() && w.closeView->isVisible() && !w.light(0));
    auto session = std::make_unique<Title>(w);
    CHECK(session->commit([&] { return w.spec(); }));
    CHECK(!session->commit([&] {
        session.reset();
        return w.spec();
    }));
    CHECK(w.closeView->isVisible() && !w.light(0));
    w.setUpdatesEnabled(false);
    CHECK(w.session.commit([&] { return w.spec(); }));
    CHECK(!w.updatesEnabled());
    w.session.detach();
    CHECK(!w.updatesEnabled());
    w.setUpdatesEnabled(true);
    flush();
    CHECK(w.closeView->isVisible() && !w.light(0));
    CHECK(w.row->count() == count + 2 && w.edit->text() == QStringLiteral("Original document"));
    std::printf("PASS depth=%d keys=%d paints=%d menu=1 close-veto=2 stale=0 original=1\n", depth, count, w.frames);
    return true;
}
static bool alignedHeaders() {
    for (int variant = 0; variant != 16; ++variant) {
        Surface w;
        w.resize(820, 180);
        w.setLayoutDirection(variant & 1 ? Qt::RightToLeft : Qt::LeftToRight);
        w.stack->setContentsMargins(4, 0, 0, 0);
        const int count = variant & 8 ? 3 : 2;
        w.create(count);
        if (variant & 8) {
            w.header->setFixedWidth(560);
            w.row->setContentsMargins(4, 0, 8, 0);
        }
        w.row->setDirection(variant & 2 ? QBoxLayout::RightToLeft : QBoxLayout::LeftToRight);
        const auto flags = (variant & 4 ? Qt::AlignRight : Qt::AlignHCenter) | Qt::AlignTop;
        w.stack->setAlignment(w.header, flags);
        w.row->setAlignment(flags);
        w.show();
        flush();
        const auto body = w.edit->geometry();
        const auto original = w.header->geometry();
        auto atEdge = [&] {
            for (int i = 0; i < count; ++i) {
                auto *key = w.light(i);
                if (!key || key->mapTo(&w, QPoint(key->width() / 2, 0)).x() != 18 + i * 20)
                    return false;
            }
            return w.edit->geometry() == body && w.closeView->isHidden() && !w.closeView->isEnabled() &&
                   w.minView->isHidden() && !w.minView->isEnabled() && w.menu->isVisible();
        };
        CHECK(w.session.commit([&] { return w.spec(); }));
        flush();
        CHECK(atEdge());
        w.session.detach();
        flush();
        CHECK(w.stack->itemAt(0)->alignment() == flags && w.row->alignment() == flags);
        CHECK(w.header->geometry() == original && w.edit->geometry() == body && !w.light(0));
        CHECK(w.session.commit([&] { return w.spec(); }));
        CHECK(w.session.commit([&] {
            w.stack->setAlignment(w.header, Qt::AlignRight | Qt::AlignBottom);
            w.row->setAlignment(Qt::AlignHCenter | Qt::AlignVCenter);
            return w.spec();
        }));
        flush();
        CHECK(atEdge());
        CHECK(w.row->alignment() == Qt::AlignVCenter);
        CHECK((w.stack->itemAt(0)->alignment() & Qt::AlignVertical_Mask) == Qt::AlignBottom);
        w.session.detach();
        flush();
        CHECK(w.row->alignment() == (Qt::AlignHCenter | Qt::AlignVCenter));
        CHECK(w.stack->itemAt(0)->alignment() == (Qt::AlignRight | Qt::AlignBottom));
        CHECK(w.closeView->isEnabled() && w.closeView->isVisible() && w.minView->isVisible());
        std::printf("PASS alignment=%d window-centers=18,38%s body=stable restored=1\n", variant,
                    count == 3 ? ",58" : "");
    }
    return true;
}
static bool standardActions() {
    Surface w;
    CHECK(w.session.commit([&] {
        w.create(3);
        w.closeView->setAccessibleName(QStringLiteral("Dismiss"));
        return w.session.windowRow(w.row, w.closeView, w.minView, w.zoomView);
    }));
    w.show();
    flush();
    CHECK(w.intact() && w.light(0)->accessibleName() == QStringLiteral("Dismiss"));
    w.light(2)->click();
    flush();
    CHECK(w.isMaximized() && w.intact());
    w.light(2)->click();
    flush();
    CHECK(!w.isMaximized() && w.intact());
    w.light(1)->click();
    flush();
    CHECK(w.isMinimized());
    w.showNormal();
    flush();
    CHECK(w.session.commit([&] {
        w.create(1);
        return w.session.windowRow(w.row, w.closeView);
    }));
    flush();
    CHECK(w.intact() && !w.light(1));
    w.menu->click();
    w.veto = true;
    w.light(0)->click();
    CHECK(w.closes == 1 && w.menus == 1 && w.isVisible());
    w.veto = false;
    w.light(0)->click();
    CHECK(!w.isVisible() && w.closes == 1 && !w.minimizes && !w.zooms);
    w.session.detach();
    CHECK(!w.closeView->isHidden() && w.closeView->isEnabled() && !w.light(0));
    std::puts("PASS QWidget commands, zoom, restore, minimize, close veto, single close and business control");
    return true;
}
int main(int argc, char **argv) {
    QApplication app(argc, argv);
    std::printf("Qt %s\n", qVersion());
    return verify(nullptr, 0) && standardActions() && alignedHeaders() ? 0 : 1;
}
