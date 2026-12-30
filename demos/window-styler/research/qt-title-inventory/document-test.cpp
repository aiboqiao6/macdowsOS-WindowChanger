#include "../../qt-mdi-document.h"
#include <QCloseEvent>
#include <QPushButton>
#include <QDialog>
#include <QTabBar>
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
static int sheetReturn() {
    QMainWindow host;
    auto *area = new QMdiArea;
    host.setCentralWidget(area);
    host.resize(700, 480);
    host.show();
    const QString sheet = "QMdiSubWindow { color: #345678; }";
    int failures{};
    for (int mode = 0; mode < 8; ++mode) {
        auto *body = new Body;
        auto *doc = area->addSubWindow(body);
        doc->resize(390, 275);
        auto *original = QStyleFactory::create("Fusion");
        auto *replacement = QStyleFactory::create("Windows");
        REQUIRE(original && replacement);
        original->setParent(doc);
        replacement->setParent(doc);
        doc->show();
        flush();
        macdows::MdiMenuOrigins origins;
        REQUIRE(origins.rememberExisting(doc));
        QWidget *scope = doc;
        if (mode == 5)
            scope = area->viewport();
        if (mode == 6)
            scope = area;
        if (mode == 7)
            scope = &host;
        if (mode >= 4)
            scope->setStyleSheet(sheet);
        else if (mode)
            doc->setStyle(original);
        auto *menu = doc->systemMenu();
        const auto actions = menu->actions();
        QPointer<QStyle> frame;
        {
            macdows::MdiDocument title(doc, &origins);
            flush();
            REQUIRE(title.attached());
            auto *row = doc->layout()->menuBar();
            if (mode < 4)
                frame = doc->style();
            else
                frame = doc->findChild<QProxyStyle *>(QString(), Qt::FindDirectChildrenOnly);
            REQUIRE(frame && row);
            scope->setStyleSheet(sheet);
            flush();
            REQUIRE(title.attached() && row == doc->layout()->menuBar() && scope->styleSheet() == sheet);
            if (mode == 2)
                doc->setStyle(replacement);
            if (mode == 3)
                doc->setStyle(nullptr);
            flush();
            if (mode == 2) {
                REQUIRE(!title.attached() && !doc->layout()->menuBar() && scope->styleSheet() == sheet);
            } else if (mode == 3) {
                REQUIRE(!frame && title.attached() && doc->layout()->menuBar() && scope->styleSheet() == sheet);
                frame = doc->findChild<QProxyStyle *>(QString(), Qt::FindDirectChildrenOnly);
                REQUIRE(frame);
            } else {
                REQUIRE(title.attached() && row == doc->layout()->menuBar());
            }
        }
        flush();
        REQUIRE(scope->styleSheet() == sheet && doc->systemMenu() == menu && menu->actions() == actions);
        const bool activeCopy = !frame.isNull();
        scope->setStyleSheet({});
        flush();
        const bool local = mode == 1 || mode == 2;
        auto *expected = local ? (mode == 1 ? original : replacement) : QApplication::style();
        const bool restored = doc->style() == expected && doc->testAttribute(Qt::WA_SetStyle) == local;
        std::printf("sheet mode=%d retained=%d alive=%d restored=%d local=%d style=%s\n", mode, int(activeCopy),
                    int(bool(frame)), int(restored), int(doc->testAttribute(Qt::WA_SetStyle)),
                    doc->style()->metaObject()->className());
        if (!restored || frame || activeCopy)
            ++failures;
        REQUIRE(!body->closes && body->geometry() == doc->contentsRect() && doc->systemMenu() == menu &&
                menu->actions() == actions && !doc->layout()->menuBar());
        delete doc;
    }
    REQUIRE(failures == 0);
    return 0;
}

static int applicationReturn() {
    QMainWindow host;
    auto *area = new QMdiArea;
    host.setCentralWidget(area);
    host.resize(730, 500);
    const QString sheet = "QMdiSubWindow { color: #347; }";
    auto *base = QStyleFactory::create("Fusion");
    REQUIRE(base);
    qApp->setStyle(base);
    qApp->setStyleSheet(sheet);
    auto *wrapper = qApp->style();
    REQUIRE(base->parent() == wrapper);
    auto *body = new Body;
    auto *doc = area->addSubWindow(body);
    doc->resize(410, 285);
    doc->show();
    host.show();
    flush();
    auto *menu = doc->systemMenu();
    const auto actions = menu->actions();
    auto *original = doc->style();
    auto before = body->geometry();
    macdows::MdiMenuOrigins origins;
    REQUIRE(origins.rememberExisting(doc));
    QPointer<QStyle> copy;
    // A second candidate cannot be treated as a unique application style.
    auto *other = QStyleFactory::create("Windows");
    REQUIRE(other);
    other->setParent(wrapper);
    {
        macdows::MdiDocument title(doc, &origins);
        flush();
        REQUIRE(!title.attached() && !doc->layout()->menuBar() && doc->style() == original &&
                body->geometry() == before && !doc->testAttribute(Qt::WA_SetStyle));
    }
    delete other;
    {
        macdows::MdiDocument title(doc, &origins);
        flush();
        copy = doc->findChild<QProxyStyle *>(QString(), Qt::FindDirectChildrenOnly);
        REQUIRE(title.attached() && copy && doc->layout()->menuBar() && doc->style() != original);
        REQUIRE(base->parent() == wrapper && qApp->style() == wrapper && qApp->styleSheet() == sheet);
        REQUIRE(body->geometry() == before && !body->closes && doc->palette().color(QPalette::WindowText) == QColor("#334477"));
    }
    flush();
    REQUIRE(!copy && !doc->layout()->menuBar() && !doc->testAttribute(Qt::WA_SetStyle));
    REQUIRE(qApp->style() == wrapper && base->parent() == wrapper && qApp->styleSheet() == sheet);
    REQUIRE(doc->systemMenu() == menu && menu->actions() == actions && !body->closes && body->geometry() == before);
    qApp->setStyleSheet({});
    flush();
    REQUIRE(qApp->style() == base && doc->style() == base && base->parent() == qApp);
    REQUIRE(menu == doc->systemMenu() && !doc->layout()->menuBar() && body->geometry() == doc->contentsRect());

    // Start unwrapped. The first application-wide color must reach a
    // document already using the adapter, even before queued work runs.
    {
        macdows::MdiDocument title(doc, &origins);
        flush();
        auto *row = doc->layout()->menuBar();
        copy = doc->style();
        REQUIRE(title.attached() && row && copy && copy != base);
        qApp->setStyleSheet(sheet);
        REQUIRE(title.attached() && doc->layout()->menuBar() == row && doc->style() != copy);
        REQUIRE(doc->palette().color(QPalette::WindowText) == QColor("#334477") && body->geometry() == before);
        wrapper = qApp->style();
    }
    flush();
    REQUIRE(!copy && !doc->layout()->menuBar() && !doc->testAttribute(Qt::WA_SetStyle));
    REQUIRE(qApp->style() == wrapper && qApp->styleSheet() == sheet && base->parent() == wrapper);
    REQUIRE(doc->palette().color(QPalette::WindowText) == QColor("#334477") && body->geometry() == before);
    REQUIRE(!body->closes && doc->systemMenu() == menu && menu->actions() == actions);
    qApp->setStyleSheet({});
    flush();
    REQUIRE(doc->style() == base && qApp->style() == base && base->parent() == qApp);
    return 0;
}

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    if (app.arguments().contains("--application-return"))
        return applicationReturn();
    if (app.arguments().contains("--sheet-return"))
        return sheetReturn();
    QMainWindow host;
    auto *area = new QMdiArea;
    host.setCentralWidget(area);
    auto *bar = host.menuBar();
    bar->addMenu("&File");
    auto *body = new Body;
    auto *doc = area->addSubWindow(body);
    auto *sys = doc->systemMenu();
    auto stock = sys->actions();
    auto *extra = new QAction(stock.last()->icon(), "Inspect", sys);
    int custom{};
    QObject::connect(extra, &QAction::triggered, [&] { ++custom; });
    sys->insertAction(stock.first(), extra);
    auto *separator = sys->insertSeparator(stock.last());
    auto *append = sys->addAction("Export");
    auto extended = sys->actions();
    doc->setWindowTitle("Form[*]");
    host.resize(800, 600);
    doc->resize(400, 300);
    doc->move(100, 100);
    doc->show();
    host.show();
    flush();
    auto baseline = body->geometry();
    auto *original = doc->style();
    auto flags = doc->windowFlags();
    auto caption = [&] { return doc->layout()->menuBar(); };
    auto light = [&](int index) {
        return qobject_cast<QAbstractButton *>(caption()->layout()->itemAt(index)->widget());
    };
    {
        macdows::MdiTitle maximized(area, bar);
        macdows::MdiDocument normal(doc);
        flush();
        REQUIRE(normal.attached() && !maximized.attached());
        REQUIRE(body->geometry() == baseline && doc->windowFlags() == flags);
        REQUIRE(caption()->height() == doc->contentsMargins().top() && caption()->width() == doc->width());
        REQUIRE(light(0)->isVisible() && light(1)->isVisible() && light(2)->isVisible());
        REQUIRE(doc->childAt(light(0)->mapTo(doc, light(0)->rect().center())) == light(0));
        auto *label = qobject_cast<QLabel *>(caption()->layout()->itemAt(4)->widget());
        REQUIRE(label && label->text() == "Form");
        doc->setWindowModified(true);
        flush();
        REQUIRE(label->text() == "Form*");
        QStyleOptionTitleBar opt;
        opt.initFrom(doc);
        opt.titleBarFlags = flags;
        REQUIRE(doc->style()->subControlRect(QStyle::CC_TitleBar, &opt, QStyle::SC_TitleBarCloseButton, doc).isEmpty());
        auto *same = light(0);
        auto expired = QObject::connect(same, &QAbstractButton::released, [&] { sys->removeAction(separator); });
        same->click();
        QObject::disconnect(expired);
        flush();
        REQUIRE(normal.attached() && light(0) == same && !body->closes && !custom);
        sys->insertAction(stock.last(), separator);
        extra->trigger();
        flush();
        REQUIRE(light(0) == same && custom == 1 && !body->closes && sys->actions() == extended && append->isEnabled());
        light(0)->click();
        REQUIRE(body->closes == 1 && normal.attached() && custom == 1);
        light(3)->click();
        REQUIRE(doc->systemMenu()->isVisible());
        doc->systemMenu()->hide();
        flush();
        auto point = light(3)->rect().center();
        QMouseEvent doubleClick(QEvent::MouseButtonDblClick, point, light(3)->mapToGlobal(point), Qt::LeftButton,
                                Qt::LeftButton, Qt::NoModifier);
        QCoreApplication::sendEvent(light(3), &doubleClick);
        REQUIRE(body->closes == 2 && normal.attached());
        auto drag = [&](QWidget *target, QPoint start, QPoint delta) {
            auto global = target->mapToGlobal(start);
            bool held = false;
            for (auto t :
                 {QEvent::MouseMove, QEvent::MouseButtonPress, QEvent::MouseMove, QEvent::MouseButtonRelease}) {
                if (t == QEvent::MouseButtonPress || t == QEvent::MouseButtonRelease)
                    held = t == QEvent::MouseButtonPress;
                if (t == QEvent::MouseMove && held)
                    global += delta;
                QMouseEvent event(t, target->mapFromGlobal(global), global,
                                  t == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                                  held ? Qt::LeftButton : Qt::NoButton, Qt::NoModifier);
                QCoreApplication::sendEvent(target, &event);
            }
            flush();
        };
        auto pos = doc->pos();
        drag(caption(), caption()->rect().center(), {22, 18});
        REQUIRE(doc->pos() == pos + QPoint(22, 18));
        auto size = doc->size();
        drag(doc, doc->rect().bottomRight(), {24, 21});
        REQUIRE(doc->size() == size + QSize(24, 21));
        light(2)->click();
        flush();
        REQUIRE(doc->isMaximized() && !caption() && maximized.attached());
        REQUIRE(body->geometry() == doc->contentsRect());
        doc->showNormal();
        flush();
        REQUIRE(normal.attached() && !maximized.attached() && body->geometry() == doc->contentsRect());
        light(1)->click();
        flush();
        REQUIRE(doc->isMinimized() && normal.attached() && light(1)->isEnabled() && body->isHidden());
        light(1)->click();
        flush();
        REQUIRE(normal.attached() && !doc->isMinimized() && body->geometry() == doc->contentsRect());
        // The tab close action belongs to the document tab, not the main
        // window. Observe how the Qt menu corners are handed back.
        area->setTabsClosable(true);
        area->setTabsMovable(true);
        for (bool fromMax : {false, true}) {
            if (fromMax) {
                doc->showMaximized();
                flush();
            }
            REQUIRE(fromMax ? maximized.attached() : normal.attached());
            auto *row = fromMax ? bar->cornerWidget(Qt::TopLeftCorner) : caption();
            QPointer<QAbstractButton> old = qobject_cast<QAbstractButton *>(row->layout()->itemAt(0)->widget());
            REQUIRE(old && old->isEnabled());
            auto closes = body->closes;
            auto stale =
                QObject::connect(old, &QAbstractButton::released, [&] { area->setViewMode(QMdiArea::TabbedView); });
            old->click();
            QObject::disconnect(stale);
            flush();
            auto *tabs = area->findChild<QTabBar *>();
            REQUIRE(tabs && tabs->isVisible() && tabs->count() == 1 && tabs->tabsClosable() && tabs->isMovable());
            REQUIRE(body->closes == closes && !normal.attached() && !maximized.attached() && !caption() &&
                    !doc->maximizedButtonsWidget() && !bar->cornerWidget(Qt::TopLeftCorner) &&
                    !bar->cornerWidget(Qt::TopRightCorner) && body->geometry() == doc->contentsRect());
            auto *tabClose = qobject_cast<QAbstractButton *>(tabs->tabButton(0, QTabBar::RightSide));
            if (!tabClose)
                tabClose = qobject_cast<QAbstractButton *>(tabs->tabButton(0, QTabBar::LeftSide));
            REQUIRE(tabClose && tabClose->isEnabled() && tabClose->isVisible());
            tabClose->click();
            flush();
            REQUIRE(body->closes == closes + 1 && doc->isVisible() && area->activeSubWindow() == doc &&
                    tabs->count() == 1 && sys->actions() == extended && custom == 1);
            area->setViewMode(QMdiArea::SubWindowView);
            flush();
            REQUIRE(normal.attached() && !maximized.attached() && body->geometry() == doc->contentsRect());
        }
    }
    flush();
    REQUIRE(!caption() && doc->style() == original && !doc->testAttribute(Qt::WA_LayoutOnEntireRect));
    REQUIRE(body->geometry() == doc->contentsRect() && doc->windowFlags() == flags);
    auto *roll =
        area->addSubWindow(new Body, Qt::WindowTitleHint | Qt::WindowSystemMenuHint | Qt::WindowShadeButtonHint);
    roll->resize(380, 270);
    roll->show();
    flush();
    auto before = roll->widget()->geometry();
    macdows::MdiMenuOrigins origins;
    REQUIRE(origins.rememberExisting(roll));
    {
        macdows::MdiDocument title(roll);
        flush();
        REQUIRE(title.attached());
        auto toggle = [&] {
            return qobject_cast<QToolButton *>(roll->layout()->menuBar()->layout()->itemAt(5)->widget());
        };
        REQUIRE(toggle()->isVisible() && roll->widget()->geometry() == before);
        toggle()->click();
        flush();
        REQUIRE(roll->isShaded() && title.attached() && roll->widget()->isHidden());
        toggle()->click();
        flush();
        REQUIRE(!roll->isShaded() && title.attached() && roll->widget()->geometry() == before);
        auto *custom = QStyleFactory::create("Fusion");
        custom->setParent(roll);
        QPointer<QWidget> initialRow = roll->layout()->menuBar();
        roll->setStyle(custom);
        flush();
        auto *local = qobject_cast<QProxyStyle *>(roll->style());
        REQUIRE(title.attached() && initialRow == roll->layout()->menuBar() && local && local->baseStyle() != custom &&
                local->baseStyle()->metaObject() == custom->metaObject() && custom->parent() == roll);
        auto *applicationProxy = new QProxyStyle(QStyleFactory::create("Fusion"));
        applicationProxy->setParent(roll);
        roll->setStyle(applicationProxy);
        flush();
        REQUIRE(title.attached() && initialRow == roll->layout()->menuBar() && roll->style() != applicationProxy &&
                applicationProxy->parent() == roll && applicationProxy->baseStyle()->parent() == applicationProxy);
        roll->setStyle(nullptr);
        flush();
        REQUIRE(title.attached() && roll->widget()->geometry() == before);
        auto *other = QStyleFactory::create("Windows");
        if (other) {
            QApplication::setStyle(other);
            flush();
            auto *proxy = qobject_cast<QProxyStyle *>(roll->style());
            REQUIRE(title.attached() && proxy && proxy->baseStyle()->metaObject() == other->metaObject());
            REQUIRE(roll->widget()->geometry() == roll->contentsRect());
        }
    }
    REQUIRE(roll->style() == QApplication::style());
    auto *outer = new QProxyStyle(QStyleFactory::create("Windows"));
    outer->setParent(roll);
    roll->setStyle(outer);
    {
        macdows::MdiDocument title(roll, &origins);
        flush();
        REQUIRE(title.attached() && roll->style() != outer);
    }
    flush();
    REQUIRE(roll->style() == outer && outer->parent() == roll && outer->baseStyle()->parent() == outer &&
            !roll->layout()->menuBar() && roll->widget()->geometry() == roll->contentsRect());
    auto *inner = new QProxyStyle(QStyleFactory::create("Fusion"));
    QPointer<QStyle> nestedFrame;
    outer->setBaseStyle(inner);
    flush();
    {
        macdows::MdiDocument title(roll, &origins);
        flush();
        REQUIRE(title.attached() && roll->style() != outer && inner->parent() == outer);
        nestedFrame = roll->style();
        auto *line = roll->layout()->menuBar();
        inner->setBaseStyle(new QProxyStyle(QStyleFactory::create("Windows")));
        flush();
        REQUIRE(title.attached() && line == roll->layout()->menuBar() && inner->baseStyle()->parent() == inner);
    }
    flush();
    REQUIRE(!nestedFrame);
    REQUIRE(roll->style() == outer && outer->parent() == roll && outer->baseStyle() == inner &&
            inner->parent() == outer && !roll->layout()->menuBar() && roll->widget()->geometry() == roll->contentsRect());
    auto *fusion = QStyleFactory::create("Fusion");
    auto *latest = QStyleFactory::create("Windows");
    REQUIRE(fusion && latest);
    fusion->setParent(roll);
    latest->setParent(roll);
    roll->setStyle(fusion);
    {
        macdows::MdiDocument title(roll, &origins);
        flush();
        REQUIRE(title.attached() && roll->style() != fusion && fusion->parent() == roll);
        auto *beforeStyle = roll->style();
        QPointer<QWidget> beforeRow = roll->layout()->menuBar();
        QApplication::setStyle(QStyleFactory::create("Windows"));
        flush();
        REQUIRE(title.attached() && roll->style() == beforeStyle && roll->layout()->menuBar() == beforeRow &&
                qobject_cast<QProxyStyle *>(roll->style())->baseStyle()->metaObject() == fusion->metaObject());
        roll->setStyle(latest);
        flush();
        REQUIRE(title.attached() && roll->style() != latest && latest->parent() == roll);
    }
    flush();
    REQUIRE(roll->style() == latest && roll->testAttribute(Qt::WA_SetStyle) && !roll->layout()->menuBar() &&
            roll->widget()->geometry() == roll->contentsRect());
    {
        auto *menu = roll->systemMenu();
        auto *close = menu->actions().last();
        auto *replacement = new QAction(close->icon(), close->text(), menu);
        int unsafeCalls = 0;
        QObject::connect(replacement, &QAction::triggered, [&] { ++unsafeCalls; });
        menu->removeAction(close);
        menu->addAction(replacement);
        macdows::MdiDocument title(roll, &origins);
        flush();
        REQUIRE(!title.attached() && !roll->layout()->menuBar() && !origins.rememberExisting(roll));
        menu->addAction(close);
        flush();
        REQUIRE(title.attached() && roll->style() != latest);
        auto *red = qobject_cast<QAbstractButton *>(roll->layout()->menuBar()->layout()->itemAt(0)->widget());
        red->click();
        REQUIRE(!unsafeCalls && static_cast<Body *>(roll->widget())->closes == 1 && title.attached());
        menu->removeAction(replacement);
        delete replacement;
        delete latest;
        flush();
        REQUIRE(title.attached() && roll->widget()->geometry() == roll->contentsRect());
    }
    flush();
    REQUIRE(roll->style() == QApplication::style() && !roll->testAttribute(Qt::WA_SetStyle));
    auto *context =
        area->addSubWindow(new Body, Qt::WindowTitleHint | Qt::WindowSystemMenuHint | Qt::WindowContextHelpButtonHint);
    context->setLayoutDirection(Qt::RightToLeft);
    context->resize(370, 250);
    context->show();
    flush();
    macdows::MdiDocument title(context);
    flush();
    REQUIRE(title.attached());
    auto *line = context->layout()->menuBar()->layout();
    auto *help = qobject_cast<QToolButton *>(line->itemAt(6)->widget());
    REQUIRE(help && help->isVisible() && line->itemAt(0)->widget()->x() < help->x());
    help->click();
    REQUIRE(QWhatsThis::inWhatsThisMode());
    QWhatsThis::leaveWhatsThisMode();
    REQUIRE(title.attached() && context->widget()->geometry() == context->contentsRect());
    return 0;
}
