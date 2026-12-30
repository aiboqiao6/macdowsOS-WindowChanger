#include <QApplication>
#include <QDialog>
#include <QMainWindow>
#include <QMouseEvent>
#include <QToolBar>
#include <QStyle>
#include <windows.h>
#include <cstdio>

static void report(QWidget &w) {
    HWND h = reinterpret_cast<HWND>(w.winId());
    char cls[100]{};
    GetClassNameA(h, cls, sizeof cls);
    printf("%s class=%s flags=%x style=%lx ex=%lx owner=%d menu=%d\n",
        w.metaObject()->className(), cls, unsigned(w.windowFlags()),
        GetWindowLongW(h, GWL_STYLE), GetWindowLongW(h, GWL_EXSTYLE),
        !!GetWindow(h,GW_OWNER), !!GetSystemMenu(h,FALSE));
}
int main(int argc, char **argv) {
    QApplication app(argc,argv);
    QMainWindow main;
    main.resize(600,400);
    auto *bar = main.addToolBar("Editing");
    auto *act = bar->addAction("Copy");
    main.show();
    app.processEvents();
    const QPoint start(bar->style()->pixelMetric(QStyle::PM_ToolBarHandleExtent,nullptr,bar)/2,bar->height()/2);
    const auto from = bar->mapToGlobal(start);
    const auto to = main.mapToGlobal(main.rect().center());
    auto mouse = [&](QEvent::Type type, QPoint screen) {
        QMouseEvent e(type,bar->mapFromGlobal(screen),screen,
            type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
            type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(bar,&e);
        app.processEvents();
    };
    mouse(QEvent::MouseButtonPress,from);
    mouse(QEvent::MouseMove,to);
    mouse(QEvent::MouseMove,to+QPoint(0,20));
    mouse(QEvent::MouseButtonRelease,to+QPoint(0,20));
    printf("floating=%d action=%d\n",bar->isFloating(),bar->widgetForAction(act)->isVisible());
    report(*bar);
    QDialog tool(&main,Qt::Tool);
    tool.setWindowTitle("Find");
    tool.show();
    app.processEvents();
    report(tool);
    return !bar->isFloating();
}
