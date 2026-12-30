#include "../../qt-stock-dock.h"
#include <QCloseEvent>
#include <QDialog>
#include <QLineEdit>
#include <QPushButton>
#include <QTimer>
#include <cstdio>

#define REQUIRE(x)                                                                                                     \
    do {                                                                                                               \
        if (!(x)) {                                                                                                    \
            std::fprintf(stderr, "FAIL %d %s\n", __LINE__, #x);                                                        \
            return 1;                                                                                                  \
        }                                                                                                              \
        std::printf("PASS %s\n", #x);                                                                                  \
        std::fflush(stdout);                                                                                           \
    } while (false)
struct Panel : QDockWidget {
    using QDockWidget::QDockWidget;
    bool veto = true;
    int closes{};
    void closeEvent(QCloseEvent *e) override {
        ++closes;
        if (veto)
            e->ignore();
        else
            QDockWidget::closeEvent(e);
    }
};
struct Events : QObject {
    int paints{}, queued{};
    bool eventFilter(QObject *, QEvent *event) override {
        paints += event->type() == QEvent::Paint;
        queued += event->type() == QEvent::MetaCall || event->type() == QEvent::Timer;
        return false;
    }
};
static void flush() {
    QCoreApplication::processEvents();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QCoreApplication::processEvents();
}
int main(int argc, char **argv) {
    QApplication app(argc, argv);
    QMainWindow main;
    main.resize(750, 470);
    main.setCentralWidget(new QWidget);
    auto *dock = new Panel("Properties", &main);
    auto *input = new QLineEdit("Original editor");
    dock->setWidget(input);
    main.addDockWidget(Qt::RightDockWidgetArea, dock);
    auto *close = dock->findChild<QAbstractButton *>("qt_dockwidget_closebutton");
    auto *oldFloat = dock->findChild<QAbstractButton *>("qt_dockwidget_floatbutton");
    auto *view = dock->toggleViewAction();
    main.show();
    flush();
    REQUIRE(close && oldFloat && oldFloat->isVisible() && close->isVisible() && view->isChecked());
    auto flags = dock->features();
    input->setFocus();
    input->setSelection(0, 8);
    int switches{};
    QObject::connect(oldFloat, &QAbstractButton::clicked, [&] { ++switches; });
    Events original;
    close->installEventFilter(&original);
    {
        macdows::StockDockTitle title(dock);
        flush();
        REQUIRE(title.attached() && !original.paints && input->selectedText() == "Original" && input->hasFocus());
        auto *row = dock->titleBarWidget();
        auto *line = row->layout();
        auto *red = qobject_cast<QAbstractButton *>(line->itemAt(0)->widget());
        auto *label = qobject_cast<QLabel *>(line->itemAt(1)->widget());
        auto *toggle = qobject_cast<QToolButton *>(line->itemAt(2)->widget());
        auto left = [&] {
            return red->x() == 8 && red->isVisible() && row->childAt(red->mapTo(row, red->rect().center())) == red &&
                   red->geometry().right() < label->x() && label->geometry().right() < toggle->x() &&
                   toggle->isVisible();
        };
        REQUIRE(red && label && toggle && left() && label->text() == dock->windowTitle());
        close->click();
        REQUIRE(dock->closes == 0);
        red->click();
        REQUIRE(dock->closes == 1 && title.attached() && view->isChecked());
        QDialog modal(&main);
        modal.setWindowModality(Qt::WindowModal);
        auto roundTrip = [&] {
            modal.show();
            flush();
            modal.close();
            flush();
        };
        auto stale = QObject::connect(red, &QAbstractButton::pressed, roundTrip);
        red->click();
        QObject::disconnect(stale);
        REQUIRE(dock->closes == 1 && !red->isDown() && title.attached());
        stale = QObject::connect(toggle, &QAbstractButton::pressed, roundTrip);
        toggle->click();
        QObject::disconnect(stale);
        REQUIRE(switches == 0 && !dock->isFloating() && title.attached());
        dock->setWindowTitle("Changed");
        dock->setLayoutDirection(Qt::RightToLeft);
        dock->setStyleSheet("QDockWidget { color: #305575; }");
        flush();
        REQUIRE(title.attached() && left() && label->text() == "Changed" && !original.paints);
        close->setEnabled(true);
        close->show();
        flush();
        REQUIRE(title.attached() && !original.paints);
        auto lost = QObject::connect(red, &QAbstractButton::pressed, [&] {
            dock->setFeatures(flags & ~QDockWidget::DockWidgetClosable);
            dock->setFeatures(flags);
        });
        red->click();
        QObject::disconnect(lost);
        REQUIRE(dock->closes == 1 && title.attached());
        dock->setFeatures(flags & ~QDockWidget::DockWidgetFloatable);
        REQUIRE(toggle->isHidden() && title.attached());
        dock->setFeatures(flags);
        flush();
        REQUIRE(toggle->isVisible() && left());
        toggle->click();
        flush();
        REQUIRE(dock->isFloating() && switches == 1 && title.attached() && dock->titleBarWidget() == row);
        REQUIRE(dock->windowFlags().testFlag(Qt::FramelessWindowHint) && left());
        toggle->click();
        flush();
        REQUIRE(!dock->isFloating() && switches == 2 && title.attached() && dock->titleBarWidget() == row);
        auto clickLabel = [&] {
            auto p = label->mapTo(row, label->rect().center());
            QMouseEvent dbl(QEvent::MouseButtonDblClick, p, row->mapToGlobal(p), Qt::LeftButton, Qt::LeftButton,
                            Qt::NoModifier);
            QApplication::sendEvent(row, &dbl);
            flush();
        };
        clickLabel();
        REQUIRE(dock->isFloating() && title.attached());
        clickLabel();
        REQUIRE(!dock->isFloating() && title.attached());
        dock->veto = false;
        red->click();
        flush();
        REQUIRE(!view->isChecked() && dock->closes == 2 && !dock->isVisible());
        view->trigger();
        flush();
        REQUIRE(view->isChecked() && dock->isVisible() && title.attached() && left());
        auto *own = new QPushButton("Host", dock);
        dock->setTitleBarWidget(own);
        flush();
        REQUIRE(!title.attached() && own == dock->titleBarWidget() && own->isVisible() && close->isEnabled());
        dock->setTitleBarWidget(nullptr);
        flush();
        REQUIRE(title.attached() && dock->titleBarWidget() != own);
        row = dock->titleBarWidget();
        line = row->layout();
        red = qobject_cast<QAbstractButton *>(line->itemAt(0)->widget());
        label = qobject_cast<QLabel *>(line->itemAt(1)->widget());
        toggle = qobject_cast<QToolButton *>(line->itemAt(2)->widget());
        auto vertical = [&] {
            return title.attached() && dock->titleBarWidget() == row && red->x() == 0 && red->y() == 0 &&
                   row->geometry().right() < input->geometry().left() && red->geometry().bottom() < label->y() &&
                   label->geometry().bottom() < toggle->y() &&
                   row->childAt(red->mapTo(row, red->rect().center())) == red &&
                   row->childAt(toggle->mapTo(row, toggle->rect().center())) == toggle;
        };
        main.activateWindow();
        flush();
        input->setFocus();
        input->setSelection(0, 8);
        REQUIRE(input->hasFocus() && input->selectedText() == "Original");
        auto rotate = QObject::connect(red, &QAbstractButton::pressed,
                                       [&] { dock->setFeatures(flags | QDockWidget::DockWidgetVerticalTitleBar); });
        red->click();
        QObject::disconnect(rotate);
        flush();
        REQUIRE(dock->closes == 2 && vertical() && close->isHidden() && !close->isEnabled());
        REQUIRE(input->hasFocus() && input->selectedText() == "Original");
        // With a one-line fixed-height editor the toolbar can fit only
        // its buttons. Also cover a freely resizable inspector panel.
        input->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        flush();
        REQUIRE(vertical() && label->height() > 0);
        auto painted = label->grab().toImage();
        dock->setWindowTitle("Another caption");
        flush();
        std::printf("vertical=%d dock=%dx%d row=%dx%d label=%dx%d before=%dx%d changed=%d style=%s\n", vertical(),
                    dock->width(), dock->height(), row->width(), row->height(), label->width(), label->height(),
                    painted.width(), painted.height(), painted != label->grab().toImage(),
                    label->style()->metaObject()->className());
        REQUIRE(vertical() && !painted.isNull() && painted.deviceIndependentSize().toSize() == label->size() &&
                painted != label->grab().toImage());
        dock->setLayoutDirection(Qt::LeftToRight);
        flush();
        REQUIRE(vertical() && label->text() == "Another caption");
        toggle->click();
        flush();
        REQUIRE(dock->isFloating() && vertical());
        clickLabel();
        REQUIRE(!dock->isFloating() && vertical());
        dock->setFeatures(flags);
        flush();
        REQUIRE(title.attached() && dock->widget() == input && dock->titleBarWidget() == row && left());
        auto *box = qobject_cast<QBoxLayout *>(line);
        REQUIRE(box);
        int inspections{}, exports{};
        QPointer<QPushButton> inspect = new QPushButton("Inspect", row);
        auto *exportKey = new QPushButton("Export", row);
        QObject::connect(inspect, &QPushButton::clicked, [&] { ++inspections; });
        QObject::connect(exportKey, &QPushButton::clicked, [&] { ++exports; });
        main.activateWindow();
        flush();
        input->setFocus();
        input->selectAll();
        REQUIRE(input->hasFocus() && input->selectedText() == input->text());
        const auto before = dock->closes;
        auto change = QObject::connect(red, &QAbstractButton::released, [&] {
            box->insertWidget(0, inspect);
            box->insertWidget(box->indexOf(toggle), exportKey);
        });
        red->click();
        QObject::disconnect(change);
        flush();
        REQUIRE(dock->closes == before && title.attached() && dock->titleBarWidget() == row && left());
        REQUIRE(inspect && inspect->isVisible() && exportKey->isVisible());
        REQUIRE(box->indexOf(inspect) == 1 && box->indexOf(exportKey) == 3 && box->indexOf(toggle) == 4);
        REQUIRE(input->hasFocus() && input->selectedText() == input->text());
        inspect->click();
        exportKey->click();
        REQUIRE(inspections == 1 && exports == 1 && dock->closes == before);
        row->setLayoutDirection(Qt::RightToLeft);
        box->removeWidget(red);
        flush();
        REQUIRE(title.attached() && left() && inspect->x() > red->geometry().right() && exportKey->x() > inspect->x());
        box->removeWidget(toggle);
        box->removeWidget(label);
        row->setLayoutDirection(Qt::LeftToRight);
        flush();
        REQUIRE(title.attached() && left() && box->indexOf(inspect) < box->indexOf(exportKey) && !close->isEnabled());
        auto *replacement = new QPushButton("New title", dock);
        QPointer<QWidget> oldRow = row;
        dock->setTitleBarWidget(replacement);
        flush();
        REQUIRE(!title.attached() && dock->titleBarWidget() == replacement && oldRow && oldRow->isHidden() && inspect &&
                inspect->parentWidget() == oldRow && box->count() == 2 && box->indexOf(inspect) == 0 &&
                box->indexOf(exportKey) == 1 && close->isEnabled());
        inspect->click();
        REQUIRE(inspections == 2 && exports == 1 && dock->closes == before);
        delete oldRow.data();
        dock->setTitleBarWidget(nullptr);
        flush();
        REQUIRE(title.attached() && !inspect);
        Events idle;
        title.installEventFilter(&idle);
        dock->titleBarWidget()->installEventFilter(&idle);
        QEventLoop loop;
        QTimer::singleShot(100, &loop, [&] {
            std::printf("transition paints=%d work=%d\n", idle.paints, idle.queued);
            idle.paints = idle.queued = 0;
        });
        QTimer::singleShot(650, &loop, &QEventLoop::quit);
        loop.exec();
        std::printf("idle paints=%d work=%d\n", idle.paints, idle.queued);
        std::fflush(stdout);
        REQUIRE(!idle.paints && !idle.queued);
    }
    flush();
    REQUIRE(!dock->titleBarWidget() && close->isVisible() && close->isEnabled() && oldFloat->isVisible());
    dock->setFloating(true);
    flush();
    {
        macdows::StockDockTitle title(dock);
        REQUIRE(!title.attached() && !dock->titleBarWidget());
        dock->setFloating(false);
        flush();
        REQUIRE(title.attached());
        dock->setFloating(true);
        flush();
        REQUIRE(title.attached());
    }
    flush();
    REQUIRE(!dock->titleBarWidget() && dock->isFloating() && close->isEnabled());
    dock->setFloating(false);
    flush();
    macdows::StockDockTitle surviving(dock);
    REQUIRE(surviving.attached());
    delete dock;
    flush();
    REQUIRE(!surviving.attached());
    return 0;
}
