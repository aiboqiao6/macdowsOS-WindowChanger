#include "../../qt-mdi-title.h"
#include <QCloseEvent>
#include <QPushButton>
#include <QDialog>
#include <QTimer>
#include <QStyleOptionComplex>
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
struct Body : QWidget {
    bool veto = true;
    int closes{};
    void closeEvent(QCloseEvent *e) override {
        ++closes;
        e->setAccepted(!veto);
    }
};
static void flush() {
    QCoreApplication::processEvents();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QCoreApplication::processEvents();
}
int main(int argc, char **argv) {
    QApplication app(argc, argv);
    QMainWindow host;
    auto *area = new QMdiArea;
    host.setCentralWidget(area);
    auto *bar = host.menuBar();
    auto *file = bar->addMenu("&File");
    auto *item = file->addAction("Edit");
    int edits{};
    QObject::connect(item, &QAction::triggered, [&] { ++edits; });
    auto *previous = new QPushButton("Tools", bar);
    auto *extra = new QPushButton("Help", bar);
    bar->setCornerWidget(previous, Qt::TopLeftCorner);
    bar->setCornerWidget(extra, Qt::TopRightCorner);
    auto *body = new Body;
    auto *one = area->addSubWindow(body);
    one->show();
    host.show();
    flush();
    auto corner = [&] { return bar->cornerWidget(Qt::TopLeftCorner); };
    auto light = [&](int index) {
        return qobject_cast<QAbstractButton *>(corner()->layout()->itemAt(index)->widget());
    };
    auto clear = [&] {
        return corner() == previous && previous->isVisible() && bar->cornerWidget(Qt::TopRightCorner) == extra &&
               extra->isVisible();
    };
    {
        macdows::MdiTitle adapter(area, bar);
        REQUIRE(!adapter.attached() && clear());
        one->showMaximized();
        flush();
        REQUIRE(adapter.attached());
        auto *group = one->maximizedButtonsWidget();
        auto *icon = one->maximizedSystemMenuIconWidget();
        REQUIRE(group->isHidden() && !group->isEnabled() && icon->isVisible());
        REQUIRE(corner()->layout()->indexOf(icon) == 3 && light(0)->isVisible() && light(1)->isVisible() &&
                light(2)->isVisible());
        REQUIRE(light(0)->mapTo(bar, QPoint()).x() < icon->mapTo(bar, QPoint()).x() &&
                icon->mapTo(bar, QPoint()).x() + icon->width() <= bar->actionGeometry(file->menuAction()).left());
        item->trigger();
        REQUIRE(edits == 1);
        light(0)->click();
        REQUIRE(body->closes == 1 && adapter.attached());
        auto *cmd = one->systemMenu()->actions().last();
        cmd->setEnabled(false);
        flush();
        REQUIRE(!light(0)->isEnabled());
        cmd->setEnabled(true);
        flush();
        group->setEnabled(true);
        group->show();
        flush();
        REQUIRE(adapter.attached());
        auto send = [](QAbstractButton *target, QEvent::Type t) {
            auto point = target->rect().center();
            QMouseEvent e(t, point, target->mapToGlobal(point), t == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                          t == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, Qt::NoModifier);
            QCoreApplication::sendEvent(target, &e);
        };
        QPointer<QAbstractButton> red = light(0);
        QPointer<QWidget> beforeModal = corner();
        send(red, QEvent::MouseButtonPress);
        REQUIRE(red->isDown());
        QDialog modal(&host);
        modal.setWindowModality(Qt::WindowModal);
        modal.show();
        flush();
        modal.hide();
        flush();
        REQUIRE(adapter.attached() && red && beforeModal == corner() && light(0) == red && !red->isDown());
        send(red, QEvent::MouseMove);
        send(red, QEvent::MouseButtonRelease);
        REQUIRE(body->closes == 1);
        // A hidden modal can leave the document current but inactive until
        // the host receives focus. Keep the row, reject inactive requests.
        if (!area->activeSubWindow()) {
            red->click();
            REQUIRE(body->closes == 1 && group->isHidden() && !group->isEnabled());
            host.activateWindow();
            area->setActiveSubWindow(one);
            flush();
        }
        REQUIRE(area->activeSubWindow() == one && adapter.attached() && red && light(0) == red);
        auto expire = QObject::connect(red, &QAbstractButton::released, [cmd] {
            cmd->setEnabled(false);
            cmd->setEnabled(true);
        });
        red->click();
        QObject::disconnect(expire);
        REQUIRE(body->closes == 1);
        QFont big = bar->font();
        big.setPointSize(14);
        bar->setFont(big);
        bar->setStyleSheet("QMenuBar { background-color: #334455 }");
        flush();
        REQUIRE(adapter.attached() && light(0) == red && bar->childAt(red->mapTo(bar, red->rect().center())) == red);
        REQUIRE(bar->actionAt(bar->actionGeometry(file->menuAction()).center()) == file->menuAction());
        auto *system = one->systemMenu();
        int custom{};
        auto *extraAction = system->addAction(cmd->icon(), cmd->text());
        QObject::connect(extraAction, &QAction::triggered, [&] { ++custom; });
        auto *tool = new QAction("Inspect", &host);
        auto *first = system->actions().first();
        auto stale = QObject::connect(red, &QAbstractButton::released, [&] { system->insertAction(first, tool); });
        red->click();
        QObject::disconnect(stale);
        flush();
        REQUIRE(adapter.attached() && light(0) == red && group->isHidden() && !group->isEnabled());
        REQUIRE(body->closes == 1 && !custom && system->actions().first() == tool &&
                system->actions().last() == extraAction);
        extraAction->trigger();
        REQUIRE(custom == 1 && body->closes == 1);
        system->removeAction(cmd);
        red->click();
        flush();
        REQUIRE(custom == 1 && body->closes == 1 && !adapter.attached() && group->isVisible() && group->isEnabled() &&
                corner() == icon);
        system->insertAction(extraAction, cmd);
        flush();
        REQUIRE(adapter.attached() && group->isHidden() && !group->isEnabled());
        auto *same = light(0);
        system->removeAction(tool);
        system->removeAction(extraAction);
        flush();
        REQUIRE(adapter.attached() && same == light(0));
        bar->setStyleSheet({});
        flush();
        bar->setLayoutDirection(Qt::RightToLeft);
        flush();
        REQUIRE(adapter.attached() && corner() == icon && group->layout() && group->isVisible());
        auto *mirror = group->layout()->itemAt(0)->widget();
        auto *mirrorRed = qobject_cast<QAbstractButton *>(mirror->layout()->itemAt(0)->widget());
        auto point = mirrorRed->mapTo(bar, mirrorRed->rect().center());
        REQUIRE(bar->childAt(point) == mirrorRed && point.x() < bar->actionGeometry(file->menuAction()).left());
        REQUIRE(mirror->width() >= mirror->sizeHint().width() &&
                group->geometry().right() < bar->actionGeometry(file->menuAction()).left());
        QStyleOptionComplex mdi;
        mdi.initFrom(group);
        mdi.subControls = QStyle::SC_MdiCloseButton | QStyle::SC_MdiMinButton | QStyle::SC_MdiNormalButton;
        REQUIRE(group->style()->hitTestComplexControl(QStyle::CC_MdiControls, &mdi, group->rect().center(), group) ==
                QStyle::SC_None);
        auto *minimize = one->systemMenu()->actions().at(3);
        minimize->setVisible(false);
        flush();
        REQUIRE(adapter.attached() && mirror->layout()->itemAt(1)->widget()->isHidden());
        minimize->setVisible(true);
        flush();
        REQUIRE(adapter.attached() && mirror->width() >= mirror->sizeHint().width());
        struct Idle : QObject {
            int work{}, paints{};
            bool eventFilter(QObject *, QEvent *event) override {
                if (event->type() == QEvent::MetaCall || event->type() == QEvent::Timer)
                    ++work;
                if (event->type() == QEvent::Paint)
                    ++paints;
                return false;
            }
        } idle;
        QEventLoop loop;
        adapter.installEventFilter(&idle);
        mirrorRed->installEventFilter(&idle);
        QTimer::singleShot(550, &loop, &QEventLoop::quit);
        loop.exec();
        REQUIRE(!idle.work && !idle.paints);
        mirrorRed->click();
        REQUIRE(body->closes == 2);
        one->showNormal();
        flush();
        REQUIRE(clear() && !group->layout() && !group->testAttribute(Qt::WA_SetStyle));
        one->showMaximized();
        flush();
        REQUIRE(adapter.attached());
        bar->setLayoutDirection(Qt::LeftToRight);
        flush();
        REQUIRE(adapter.attached());
        light(2)->click();
        flush();
        REQUIRE(!one->isMaximized() && !adapter.attached() && clear());
        one->showMaximized();
        flush();
        REQUIRE(adapter.attached());
        light(1)->click();
        flush();
        REQUIRE(one->isMinimized() && clear());
        one->showMaximized();
        flush();
        REQUIRE(adapter.attached());
        QPointer<QAbstractButton> old = light(0);
        old->setDown(true);
        auto *other = new Body;
        auto *two = area->addSubWindow(other);
        two->showMaximized();
        area->setActiveSubWindow(two);
        if (old)
            old->click();
        flush();
        REQUIRE(adapter.attached() && area->activeSubWindow() == two && !other->closes && body->closes == 2);
        REQUIRE(corner()->layout()->indexOf(two->maximizedSystemMenuIconWidget()) == 3);
        other->veto = false;
        light(0)->click();
        flush();
        REQUIRE(area->activeSubWindow() == one && adapter.attached());
        one->showNormal();
        flush();
        REQUIRE(clear());
        one->showMaximized();
        flush();
        REQUIRE(adapter.attached());
    }
    flush();
    REQUIRE(corner() == one->maximizedSystemMenuIconWidget() && one->maximizedButtonsWidget()->isEnabled() &&
            one->maximizedButtonsWidget()->isVisible());
    one->showNormal();
    flush();
    REQUIRE(clear());
    {
        macdows::MdiTitle title(area, bar);
        auto *newDoc = area->addSubWindow(new Body);
        newDoc->showMaximized();
        flush();
        REQUIRE(title.attached());
        delete newDoc;
        flush();
        REQUIRE(title.attached() || clear());
        one->showNormal();
        flush();
        REQUIRE(clear());
    }
    return 0;
}
