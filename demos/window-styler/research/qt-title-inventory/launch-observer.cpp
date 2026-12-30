// Test-only generic plugin for a generated form and an empty settings profile.
// Observe the host in its normal event loop without sending input to the desktop.
#include <QApplication>
#include <QGenericPlugin>
#include <QMainWindow>
#include <QDockWidget>
#include <QMdiSubWindow>
#include <QAbstractButton>
#include <QLayout>
#include <QSettings>
#include <QFile>
#include <QDir>
#include <QImage>
#include <QTimer>
#include <QTextStream>
#include <QtCore/qt_windows.h>
#include <string_view>
#include "main-frame-check.h"

class LaunchObserver final : public QObject {
    QFile file;
    QTextStream out;
    QSet<QWidget*> first, nativeReady;
    static HWND handle(QWidget *w) { return reinterpret_cast<HWND>(w->internalWinId()); }

    static int slotsIn(QWidget *row) {
        if (!row || !row->layout()) return 0;
        int count=0;
        for(int i=0;i<row->layout()->count();++i) {
            auto *key=qobject_cast<QAbstractButton *>(row->layout()->itemAt(i)->widget());
            if(!key || key->minimumWidth()!=20 || key->maximumWidth()!=20) break;
            ++count;
        }
        return count;
    }
    static QWidget *title(QWidget *w) {
        if(auto *dock=qobject_cast<QDockWidget *>(w)) return dock->titleBarWidget();
        if(qobject_cast<QMdiSubWindow *>(w) && w->layout()) return w->layout()->menuBar();
        return nullptr;
    }
    bool eventFilter(QObject *obj,QEvent *event) override {
        if(event->type()!=QEvent::Paint) return false;
        auto *w=qobject_cast<QWidget *>(obj);
        if(!w || first.contains(w)) return false;
        if(qobject_cast<QDockWidget *>(w) || qobject_cast<QMdiSubWindow *>(w) ||
           (w->isWindow() && qobject_cast<QMainWindow *>(w))) {
            first.insert(w);
            connect(w,&QObject::destroyed,this,[this,w]{first.remove(w); nativeReady.remove(w);});
            if(w->isWindow() && qobject_cast<QMainWindow *>(w) && QtMainFrameReady(handle(w)))
                nativeReady.insert(w);
            out << "paint " << w->metaObject()->className() << " row=" << slotsIn(title(w))
                << " groups=" << w->findChildren<QWidget *>("macdowsInjectedLights").size() << Qt::endl;
        }
        return false;
    }
    void report() {
        qApp->removeEventFilter(this);
        int docks=0,docs=0,roots=0,framed=0;
        for(auto *w:QApplication::allWidgets()) {
            if(!w->isVisible()) continue;
            if(qobject_cast<QMainWindow *>(w) && w->isWindow()) {
                ++roots;
                HWND h=handle(w);
                const bool ready=QtMainFrameReady(h);
                if(ready && nativeReady.contains(w)) ++framed;
                out << "frame first=" << nativeReady.contains(w) << " settled=" << ready
                    << " menu=" << GetMenuItemCount(GetMenu(h)) << " style=" << QString::number(DWORD(GetWindowLongW(h,GWL_STYLE)),16)
                    << " id=" << quintptr(GetPropW(h,styler::InlineProperty)) << Qt::endl;
                out << "main " << w->metaObject()->className() << " native=" << !(w->windowFlags() & Qt::FramelessWindowHint)
                    << " groups=" << w->findChildren<QWidget *>("macdowsInjectedLights").size() << Qt::endl;
            }
            auto *row=title(w);
            const int n=slotsIn(row);
            if(!n || !row->isVisible()) continue;
            auto *red=row->layout()->itemAt(0)->widget();
            QImage im=red->grab().toImage();
            const QColor color=im.isNull()?QColor():im.pixelColor(im.rect().center());
            out << "visible " << w->metaObject()->className() << " keys=" << n
                << " red=" << color.name() << " firstPaint=" << first.contains(w) << Qt::endl;
            if(color!=QColor("#ff5f57")) continue;
            if(qobject_cast<QDockWidget *>(w)) ++docks;
            else if(n==3) ++docs;
        }
        out << "roots=" << roots << " framed=" << framed << " docks=" << docks << " documents=" << docs << Qt::endl;
        file.close();
        QCoreApplication::exit(roots && roots==framed ? 0 : 43);
    }
public:
    explicit LaunchObserver(const QString &dir):file(dir+"/observer.log"),out(&file) {
        if(!file.open(QIODevice::NewOnly|QIODevice::WriteOnly)) return;
        QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,dir);
        QSettings::setDefaultFormat(QSettings::IniFormat);
        out << "qt=" << qVersion() << " plugin=" << !!GetModuleHandleW(L"WindowChangerMdi.dll") << Qt::endl;
        qApp->installEventFilter(this);
        QTimer::singleShot(4500,this,&LaunchObserver::report);
    }
};
class LaunchFactory final : public QGenericPlugin {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID QGenericPluginFactoryInterface_iid FILE "launch-observer.json")
public:
    QObject *create(const QString &key,const QString &) override {
        wchar_t name[256]{};
        auto dir=qEnvironmentVariable("WC_OBSERVER_PROFILE");
        if(key.compare("WindowChangerLaunchCheck",Qt::CaseInsensitive) ||
           !GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()),UOI_NAME,name,sizeof(name),nullptr) ||
           std::wstring_view(name).find(L"WindowChanger-StartupTest-")!=0 ||
           !QDir::isAbsolutePath(dir) || !QFile::exists(dir+"/launch-test.flag")) return nullptr;
        return new LaunchObserver(dir);
    }
};
#include "launch-observer.moc"
