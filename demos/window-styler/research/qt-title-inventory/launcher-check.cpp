// Exercise the released generic plugin through Qt's normal plugin factory.
#include <QApplication>
#include <QMainWindow>
#include <QMenuBar>
#include <QLayout>
#include <QMdiArea>
#include <QMdiSubWindow>
#include <QDockWidget>
#include <QLabel>
#include <QAbstractButton>
#include <QFile>
#include <QTextStream>
#include <QTimer>
#include <QDialog>
#include <QCloseEvent>
#include <QVBoxLayout>
#include <QPushButton>
#include "main-frame-check.h"
template<class T> class Veto final : public T {
  public:
    using T::T;
    int veto{};
    void closeEvent(QCloseEvent *e) override { ++veto; e->ignore(); }
};
static void choose(HWND frame,UINT command) {
    SendMessageW(frame,WM_ENTERMENULOOP,0,0);
    SendMessageW(frame,WM_MENUSELECT,MAKEWPARAM(command,MF_MOUSESELECT),LPARAM(GetMenu(frame)));
    SendMessageW(frame,WM_MENUSELECT,MAKEWPARAM(0,0xffff),0);
    SendMessageW(frame,WM_EXITMENULOOP,0,0);
    SendMessageW(frame,WM_COMMAND,command,0);
    QCoreApplication::processEvents();
}
int main(int argc,char **argv) {
    QApplication app(argc,argv);
    QFile log(qEnvironmentVariable("WC_LAUNCH_LOG"));
    if (!log.open(QIODevice::WriteOnly|QIODevice::NewOnly)) return 10;
    QTextStream out(&log);
    Veto<QMainWindow> root;
    root.setWindowTitle("Window commands");
    root.menuBar()->addMenu("File");
    auto *area=new QMdiArea;
    root.setCentralWidget(area);
    auto *doc=area->addSubWindow(new QLabel("Body"));
    doc->setWindowTitle("Document");
    auto *dock=new QDockWidget("Panel");
    dock->setWidget(new QLabel("Contents"));
    root.addDockWidget(Qt::LeftDockWidgetArea,dock);
    root.resize(900,600);
    doc->resize(440,230);
    doc->show();
    root.show();
    auto *panel=dock->titleBarWidget();
    auto *row=doc->layout()->menuBar();
    out << "show Qt=" << qVersion() << " dock=" << bool(panel) << " doc=" << bool(row) << Qt::endl;
    HWND frame=reinterpret_cast<HWND>(root.internalWinId());
    out << "main=" << QtMainFrameReady(frame) << " envRestored=" <<
        (qEnvironmentVariable("QT_PLUGIN_PATH")==qEnvironmentVariable("WC_PREV_PATH")) << Qt::endl;
    if (!panel || !row || !QtMainFrameReady(frame)) return 11;
    if (qEnvironmentVariable("QT_PLUGIN_PATH")!=qEnvironmentVariable("WC_PREV_PATH")) return 16;
    if (GetPropW(frame,styler::RequestProperty)) return 17;
    QTimer::singleShot(0,&root,[&]{
        auto keys=row->findChildren<QAbstractButton*>();
        auto buttons=panel->findChildren<QAbstractButton*>();
        out << "document keys=" << keys.size() << " panel keys=" << buttons.size() << Qt::endl;
        if (keys.size()<3 || buttons.isEmpty()) return app.exit(12);
        auto red=qobject_cast<QAbstractButton*>(panel->layout()->itemAt(0)->widget());
        if (!red || red->width()!=20) return app.exit(13);
        red->click();
        if (dock->isVisible() || !doc->isVisible()) return app.exit(14);
        dock->show();
        QEvent change(QEvent::StyleChange);
        QApplication::sendEvent(dock,&change);
        QApplication::sendEvent(doc,&change);
        if (!dock->titleBarWidget() || !doc->layout()->menuBar()) return app.exit(15);
        out << "PASS original dock close, show, style refresh and document retained" << Qt::endl;
        auto *original=root.menuWidget();
        root.setWindowTitle("Window commands changed");
        SendMessageW(frame,WM_THEMECHANGED,0,0);
        choose(frame,0xefa1);
        out << "minimized=" << IsIconic(frame) << Qt::endl;
        if(!IsIconic(frame)) return app.exit(21);
        root.showNormal();
        QCoreApplication::processEvents();
        choose(frame,0xefa2);
        if(!IsZoomed(frame)) return app.exit(22);
        choose(frame,0xefa2);
        if(IsZoomed(frame) || IsIconic(frame)) return app.exit(23);
        choose(frame,0xefa0);
        if(root.veto!=1 || !QtMainFrameReady(frame) || !root.isVisible() || original!=root.menuWidget())
            return app.exit(24);
        out << "PASS main title, minimize, maximize, restore, veto, client menu" << Qt::endl;
        for(auto flags:{Qt::Tool,Qt::Dialog}) {
            Veto<QDialog> child(&root,flags);
            child.resize(360,180);
            child.setWindowTitle("Owned");
            auto *layout=new QVBoxLayout(&child);
            auto *button=new QPushButton("Find",&child);
            layout->addWidget(button);
            int clicks=0;
            QObject::connect(button,&QPushButton::clicked,&child,[&]{ ++clicks; });
            child.show();
            auto h=reinterpret_cast<HWND>(child.internalWinId());
            out << "child=" << int(flags) << " ready=" << QtDialogFrameReady(h) << Qt::endl;
            if(!QtDialogFrameReady(h) || GetWindow(h,GW_OWNER)!=frame) return app.exit(25);
            if (flags==Qt::Tool) {
                if (GetMenuItemCount(GetMenu(h))!=4) return app.exit(29);
                choose(h,0xefa1);
                choose(h,0xefa2);
                if (IsZoomed(h) || IsIconic(h) || child.veto || clicks || !QtDialogFrameReady(h))
                    return app.exit(30);
                out << "PASS tool has inert minimize and maximize slots" << Qt::endl;
            }
            SendMessageW(h,WM_THEMECHANGED,0,0);
            button->click();
            choose(h,0xefa0);
            child.hide();child.show();
            if(child.veto!=1 || root.veto!=1 || clicks!=1 || !QtDialogFrameReady(h)) return app.exit(26);
        }
        root.setProperty("WindowChanger.OriginalTitle",true);
        QCoreApplication::sendPostedEvents(nullptr,QEvent::MetaCall);
        if(!QtMainFrameReturned(frame) || GetPropW(frame,styler::OwnerProperty)) return app.exit(27);
        root.setProperty("WindowChanger.OriginalTitle",false);
        if(!QtMainFrameReady(frame) || !dock->titleBarWidget() || !doc->layout()->menuBar()) return app.exit(28);
        out << "PASS owned tool and dialog, repeated show, commands, opt-out, rebind" << Qt::endl;
        app.exit(0);
    });
    return app.exec();
}
