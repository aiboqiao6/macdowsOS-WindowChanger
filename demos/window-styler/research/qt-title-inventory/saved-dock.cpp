// Only for generated help collections on the project's inactive desktop.
// The seed process requests a float. Later instances never restoreState(),
// set flags, create or position a panel. The application restores its own UI.
#include "../../startup-hook.h"
#include "../../adapter-api.h"
#include "main-frame-check.h"
#include <commctrl.h>
#include <QAbstractButton>
#include <QAction>
#include <QApplication>
#include <QDockWidget>
#include <QDir>
#include <QFile>
#include <QGenericPlugin>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLayout>
#include <QMainWindow>
#include <QPointer>
#include <QSettings>
#include <QTimer>
#include <QToolButton>
#include <QWinEventNotifier>

namespace {
struct SavedDock final : QObject {
    const QString mode=qEnvironmentVariable("WC_SAVED_DOCK");
    const QString target=qEnvironmentVariable("WC_SAVED_PANEL");
    const QDir root{qEnvironmentVariable("WC_DOCK_CHECK")};
    QFile log{root.filePath("trace.jsonl")};
    QPointer<QMainWindow> main;
    QPointer<QDockWidget> panel;
    QPointer<QWidget> body, firstRow;
    QPointer<QAction> action;
    HANDLE controller{};
    unsigned paints{}, oldPaints{}, badPaints{}, shows{}, hides{}, rowChanges{}, childPaints{}, ncPaints{};
    HWND observed{};
    bool nativeAtShow{}, firstVisible{};
    unsigned visibleShows{}, visibleNonclient{}, missingRows{};
    void visibleFrame(bool caption) {
        auto *row=panel ? panel->titleBarWidget() : nullptr;
        if(!firstVisible) { firstVisible=true; firstRow=row; }
        if(mode=="stock" ? row!=nullptr : row==nullptr) ++missingRows;
        if(row!=firstRow) ++rowChanges;
        if(caption) nativeAtShow=true;
    }
    static LRESULT CALLBACK notice(HWND w,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR ref) {
        auto *s=reinterpret_cast<SavedDock *>(ref);
        if(msg==WM_NCDESTROY) {
            if(!s->closing && !s->releasing) s->record("destroy");
            if(s->observed==w) s->observed=nullptr;
            RemoveWindowSubclass(w,notice,id);
        } else if(!s->closing && !s->releasing) {
            const char *kind=nullptr;
            if(msg==WM_SHOWWINDOW && wp) kind="wm-show";
            if((msg==WM_WINDOWPOSCHANGING || msg==WM_WINDOWPOSCHANGED) &&
               (reinterpret_cast<WINDOWPOS *>(lp)->flags & SWP_SHOWWINDOW))
                kind=msg==WM_WINDOWPOSCHANGING ? "before-visible" : "visible";
            if(msg==WM_STYLECHANGED && int(wp)==GWL_STYLE) {
                auto *style=reinterpret_cast<STYLESTRUCT *>(lp);
                if((style->styleOld^style->styleNew)&WS_CAPTION) kind="caption-change";
            }
            if(msg==WM_NCPAINT) { ++s->ncPaints; kind="nonclient-paint"; }
            if(msg==WM_PAINT && !s->paints && !s->childPaints) kind="wm-paint";
            if(kind) {
                const bool visible=IsWindowVisible(w);
                const bool caption=(GetWindowLongW(w,GWL_STYLE)&WS_CAPTION)==WS_CAPTION;
                if(visible && (msg==WM_NCPAINT || msg==WM_WINDOWPOSCHANGED || msg==WM_PAINT)) {
                    if(msg==WM_WINDOWPOSCHANGED) ++s->visibleShows;
                    if(msg==WM_NCPAINT) ++s->visibleNonclient;
                    s->visibleFrame(caption);
                }
                auto *frame=s->panel ? s->panel->parentWidget() : nullptr;
                HWND hwnd=frame ? reinterpret_cast<HWND>(frame->internalWinId()) : nullptr;
                if(msg==WM_WINDOWPOSCHANGING && s->panel) {
                    auto *main=qobject_cast<QMainWindow *>(frame);
                    auto *d=s->panel.data();
                    auto *request=GetPropW(w,styler::RequestProperty);
                    s->record("membership",{{"area",main?int(main->dockWidgetArea(d)):-1},
                        {"sameRequest",bool(request && request==GetPropW(hwnd,styler::RequestProperty))},
                        {"samePending",bool(request && request==GetPropW(hwnd,styler::PendingShowProperty) &&
                            request==GetPropW(w,styler::PendingShowProperty))},
                        {"toolFound",QWidget::find(WId(w))==d},{"ownerFound",main && QWidget::find(WId(hwnd))==main},
                        {"features",int(d->features())},{"qtVisible",d->isVisible()},{"enabled",d->isEnabled()},
                        {"updates",d->updatesEnabled()},{"parentContent",bool(main && main->centralWidget())},
                        {"buttons",int(QGuiApplication::mouseButtons())},{"capture",bool(GetCapture())},
                        {"maximumWidth",d->maximumWidth()},{"maximumHeight",d->maximumHeight()},
                        {"bodyPolicy",d->widget()?int(d->widget()->sizePolicy().verticalPolicy()):-1}});
                }
                s->record(kind,{{"visible",visible},{"native",caption},{"row",bool(s->panel && s->panel->titleBarWidget())},
                        {"mainHwnd",bool(hwnd)},{"managed",bool(hwnd && GetPropW(hwnd,styler::OwnerProperty))}});
            }
        }
        return DefSubclassProc(w,msg,wp,lp);
    }
    bool releasing{}, reopened{}, closing{};

    void record(const char *event,QJsonObject data={}) {
        data["event"]=QString::fromLatin1(event);
        log.write(QJsonDocument(data).toJson(QJsonDocument::Compact)+'\n');
        log.flush();
    }
    void finish(bool ok,const char *reason) {
        if (closing) return;
        closing=true;
        record("finish",{{"pass",ok},{"reason",reason}});
        QFile summary(root.filePath("layout.log"));
        if (summary.open(QIODevice::NewOnly|QIODevice::WriteOnly)) summary.write(ok?"PASS\n":"FAIL\n");
        QTimer::singleShot(0,qApp,[ok]{QCoreApplication::exit(ok ? 0 : 3);});
    }
    ~SavedDock() override {
        if(observed) RemoveWindowSubclass(observed,notice,UINT_PTR(this));
        if(controller) CloseHandle(controller);
    }
    SavedDock() {
        if (!log.open(QIODevice::NewOnly|QIODevice::WriteOnly)) return;
        QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,qEnvironmentVariable("USERPROFILE"));
        QSettings::setDefaultFormat(QSettings::IniFormat);
        record("start",{{"pid",int(GetCurrentProcessId())},{"qt",qVersion()},{"mode",mode}});
        if(mode!="save") {
            // The cached help collection stores the generated document relative
            // to this exact directory. Keep the original collection untouched.
            const auto profile=root.filePath("profile");
            const auto cache=root.filePath("profile/AppData/Local/WindowChanger/IsolatedDocs");
            if(QDir(profile)!=QDir(qEnvironmentVariable("USERPROFILE")) || !QDir().mkpath(cache) ||
               !QFile::copy(root.filePath("saved.qhc"),QDir(cache).filePath("Local.qhc"))) {
                finish(false,"cache staging");
                return;
            }
            record("cache");
        }
        qApp->installEventFilter(this);
        QTimer::singleShot(1700,this,&SavedDock::inspect);
    }
    static bool lamp(QDockWidget *d) {
        auto *row=d->titleBarWidget();
        auto *line=row ? row->layout() : nullptr;
        if(!line || line->count()!=3 || !row->isVisible()) return false;
        auto *red=qobject_cast<QAbstractButton *>(line->itemAt(0)->widget());
        auto *label=qobject_cast<QLabel *>(line->itemAt(1)->widget());
        auto *tool=qobject_cast<QToolButton *>(line->itemAt(2)->widget());
        auto *close=d->findChild<QAbstractButton *>("qt_dockwidget_closebutton",Qt::FindDirectChildrenOnly);
        auto *oldTool=d->findChild<QAbstractButton *>("qt_dockwidget_floatbutton",Qt::FindDirectChildrenOnly);
        return red && label && tool && red->isVisible() && red->isEnabled() &&
               red->x()==8 && red->geometry().right()<label->x() && label->geometry().right()<tool->x() &&
               tool->isVisible() && tool->isEnabled() && close && close->isHidden() && !close->isEnabled() &&
               oldTool && oldTool->isHidden() &&
               row->childAt(red->mapTo(row,red->rect().center()))==red &&
               row->childAt(tool->mapTo(row,tool->rect().center()))==tool;
    }
    static bool native(QDockWidget *d) {
        auto hwnd=reinterpret_cast<HWND>(d->internalWinId());
        return hwnd && (GetWindowLongPtrW(hwnd,GWL_STYLE)&WS_CAPTION)==WS_CAPTION;
    }
    static bool closeMenu(QDockWidget *d) {
        auto hwnd=reinterpret_cast<HWND>(d->internalWinId());
        auto menu=hwnd ? GetSystemMenu(hwnd,FALSE) : nullptr;
        return menu && GetMenuState(menu,SC_CLOSE,MF_BYCOMMAND)!=UINT(-1);
    }
    bool eventFilter(QObject *obj,QEvent *event) override {
        if(mode=="save" || closing || releasing) return false;
        const auto type=event->type();
        if(type==QEvent::WinIdChange || type==QEvent::Show || type==QEvent::Hide) {
            auto *d=qobject_cast<QDockWidget *>(obj);
            if(d && d->objectName()==target) {
                auto *parent=d->parentWidget();
                auto h=parent ? reinterpret_cast<HWND>(parent->internalWinId()) : nullptr;
                auto w=reinterpret_cast<HWND>(d->internalWinId());
                wchar_t name[80]{};
                if(w) GetClassNameW(w,name,ARRAYSIZE(name));
                record("identity",{{"qtEvent",int(type)},{"hwnd",qint64(w)},{"flags",int(d->windowFlags())},
                    {"class",QString::fromWCharArray(name)},{"style",w?int(GetWindowLongW(w,GWL_STYLE)):0},
                    {"ex",w?int(GetWindowLongW(w,GWL_EXSTYLE)):0},{"owner",bool(w && h && GetWindow(w,GW_OWNER)==h)},
                    {"ownerPending",bool(h && GetPropW(h,styler::PendingShowProperty))},
                    {"toolPending",bool(w && GetPropW(w,styler::PendingShowProperty))},
                    {"frameVisible",bool(h && IsWindowVisible(h))},{"frameQt",bool(parent && parent->isVisible())},
                    {"managed",bool(h && GetPropW(h,styler::OwnerProperty))}});
            }
        }
        if(type!=QEvent::Show && type!=QEvent::Hide && type!=QEvent::Paint) return false;
        if(type==QEvent::Paint && obj->objectName()=="qt_dockwidget_closebutton" &&
           obj->parent() && obj->parent()->objectName()==target) ++oldPaints;
        if(type==QEvent::Paint && panel && obj!=panel) {
            if(auto *item=qobject_cast<QWidget *>(obj); item && item->window()==panel) {
                const bool ok=mode=="stock" ? native(panel) && !panel->titleBarWidget() :
                    !native(panel) && lamp(panel);
                if(!ok) ++badPaints;
                if(++childPaints==1) record("content-paint",{{"ok",ok},{"native",native(panel)},
                    {"title",bool(panel->titleBarWidget())},{"menu",closeMenu(panel)}});
            }
        }
        auto *d=qobject_cast<QDockWidget *>(obj);
        if(!d || d->objectName()!=target) return false;
        if(type==QEvent::Hide) {
            if(shows) ++hides;
            record("hide");
            return false;
        }
        const bool painted=type==QEvent::Paint;
        // The application event filter sees QEvent::Show before Qt dispatches
        // it and before the HWND becomes visible. Track layout identity from
        // the first visible native frame, and panel/body from Qt's first show.
        if(!panel && !shows) { panel=d; body=d->widget(); }
        auto hwnd=reinterpret_cast<HWND>(d->internalWinId());
        if(!observed && hwnd && SetWindowSubclass(hwnd,notice,UINT_PTR(this),DWORD_PTR(this))) observed=hwnd;
        if(panel!=d || body!=d->widget() || (firstVisible && firstRow!=d->titleBarWidget())) ++rowChanges;
        const bool standard=native(d);
        const bool layout=lamp(d);
        const bool menu=painted && closeMenu(d);
        if(painted) {
            ++paints;
            if (!menu || !d->isFloating() || (mode=="stock" ? !standard || d->titleBarWidget() :
                       standard || !layout)) ++badPaints;
        } else ++shows;
        if(!painted || paints<=6)
            record(painted?"paint":"show",{{"floating",d->isFloating()},{"native",standard},
                 {"title",bool(d->titleBarWidget())},{"lamp",layout},{"menu",menu},{"reopened",reopened}});
        return false;
    }
    void inspect() {
        for (auto *widget : QApplication::topLevelWidgets()) {
            auto *frame=qobject_cast<QMainWindow *>(widget);
            if(!frame || !frame->isVisible()) continue;
            if(main) return finish(false,"multiple main windows");
            main=frame;
        }
        if(!main || QApplication::activeModalWidget()) return finish(false,"main window");
        const auto panels=main->findChildren<QDockWidget *>(QString(),Qt::FindDirectChildrenOnly);
        for(auto *d:panels) {
            record("panel",{{"name",d->objectName()},{"visible",d->isVisible()},
                {"floating",d->isFloating()},{"title",bool(d->titleBarWidget())},{"tabbed",main->tabifiedDockWidgets(d).size()}});
            if(mode!="save" || panel || !d->isVisible() || d->isFloating() || d->titleBarWidget() ||
               d->visibleRegion().isEmpty() || !d->widget() || d->objectName().isEmpty() ||
               d->testAttribute(Qt::WA_DeleteOnClose) || !d->features().testFlag(QDockWidget::DockWidgetFloatable) ||
               !d->features().testFlag(QDockWidget::DockWidgetClosable) || !d->toggleViewAction()->isChecked()) continue;
            panel=d;
        }
        if(!panel || panel->parentWidget()!=main || !panel->widget()) return finish(false,"no eligible panel");
        if(mode=="save") {
            panel->setFloating(true);
            QTimer::singleShot(380,this,[this] {
                if(!panel || !main || !panel->isVisible() || !panel->isFloating() || !native(panel) ||
                   panel->titleBarWidget()) return finish(false,"native float");
                record("seed",{{"name",panel->objectName()},{"visible",panel->isVisible()},
                    {"floating",panel->isFloating()},{"native",native(panel)}});
                // Normal main-window close runs the application's save path.
                closing=true;
                const bool accepted=main->close();
                record("saved-close",{{"accepted",accepted}});
                if(!accepted) QCoreApplication::exit(4);
            });
            return;
        }
        record("settled",{{"shows",int(shows)},{"hides",int(hides)},{"paints",int(paints)},
               {"badPaints",int(badPaints)},{"oldPaints",int(oldPaints)},{"changes",int(rowChanges)},{"nativeAtShow",nativeAtShow},
               {"childPaints",int(childPaints)},{"ncPaints",int(ncPaints)},{"visibleShows",int(visibleShows)},
               {"visibleNonclient",int(visibleNonclient)},{"missingRows",int(missingRows)}});
        if(!panel->isFloating() || !panel->isVisible() || panel->widget()!=body || !body || shows!=1 ||
           !observed || !childPaints || badPaints || oldPaints || hides || !closeMenu(panel)) return finish(false,"saved startup");
        if(mode=="stock") return finish(native(panel) && !panel->titleBarWidget() && nativeAtShow &&
            !missingRows && !rowChanges && visibleShows==1 && visibleNonclient,"native comparison");
        controlled();
    }
    void controlled();
    void release();
};
} // namespace

void SavedDock::controlled() {
    using namespace styler;
    auto frame=reinterpret_cast<HWND>(main->internalWinId());
    auto owner=static_cast<HWND>(GetPropW(frame,OwnerProperty));
    auto parent=owner ? static_cast<HWND>(GetPropW(owner,HostParentProperty)) : nullptr;
    DWORD pid{};
    if(parent) GetWindowThreadProcessId(parent,&pid);
    const auto module=qEnvironmentVariable("WC_TEST_WIDGET_MODULE");
    const bool managed=parent && GetPropW(parent,AutomaticDialogsProperty)==parent &&
        pid && pid==DWORD(qEnvironmentVariableIntValue("WC_DOCK_PID")) && !module.isEmpty() &&
        GetModuleHandleW(module.toStdWString().c_str()) && !GetModuleHandleW(L"WindowChangerMdi.dll") &&
        QtMainFrameReady(frame);
    record("controller",{{"managed",managed},{"module",module},{"pid",int(pid)}});
    if(!managed || !lamp(panel) || !(controller=OpenProcess(SYNCHRONIZE,FALSE,pid)))
        return finish(false,"controller ownership");
    action=panel->toggleViewAction();
    if(!action || !action->isChecked()) return finish(false,"view action");
    auto *red=qobject_cast<QAbstractButton *>(panel->titleBarWidget()->layout()->itemAt(0)->widget());
    red->click();
    QTimer::singleShot(200,this,[this] {
        if(!action || !panel || !main || !main->isVisible() || panel->isVisible() ||
           action->isChecked() || hides!=1) return finish(false,"close panel");
        reopened=true;
        action->trigger();
        QTimer::singleShot(350,this,[this] {
            bool ok=panel && body && panel->widget()==body && panel->isFloating() && lamp(panel) &&
                action && action->isChecked() && action==panel->toggleViewAction() &&
                !native(panel) && closeMenu(panel) && shows==2 && hides==1 && !badPaints && !oldPaints;
            record("reopened",{{"ok",ok},{"shows",int(shows)},{"hides",int(hides)},{"paints",int(paints)},
                       {"oldPaints",int(oldPaints)},{"changes",int(rowChanges)},{"nativeAtShow",nativeAtShow},
                       {"missingRows",int(missingRows)},{"visibleShows",int(visibleShows)},{"visibleNonclient",int(visibleNonclient)}});
            if(!ok) return finish(false,"original view action");
            release();
        });
    });
}
void SavedDock::release() {
    releasing=true;
    auto *ended=new QWinEventNotifier(controller,this);
    connect(ended,&QWinEventNotifier::activated,this,[this,ended] {
        ended->setEnabled(false);
        QTimer::singleShot(180,this,[this] {
            using namespace styler;
            auto frame=main ? reinterpret_cast<HWND>(main->internalWinId()) : nullptr;
            const bool restored=QtMainFrameReturned(frame) && !GetPropW(frame,OwnerProperty) && !GetPropW(frame,AdapterProperty) &&
                panel && panel->isVisible() && panel->isFloating() && !panel->titleBarWidget() && native(panel) &&
                closeMenu(panel) && body && panel->widget()==body && action && action->isChecked();
            record("released",{{"native",bool(panel && native(panel))},{"restored",restored}});
            finish(restored && !nativeAtShow && !rowChanges && !missingRows && visibleShows==2 &&
                   visibleNonclient && paints && childPaints,"controller exit and first frames");
        });
    });
    auto stop=OpenEventW(EVENT_MODIFY_STATE,FALSE,qEnvironmentVariable("WC_DOCK_STOP").toStdWString().c_str());
    const bool sent=stop && SetEvent(stop);
    if(stop) CloseHandle(stop);
    if(!sent) finish(false,"controller stop");
}

class SavedDockFactory final : public QGenericPlugin {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID QGenericPluginFactoryInterface_iid FILE "survey.json")
public:
    QObject *create(const QString &key,const QString &) override {
        const auto mode=qEnvironmentVariable("WC_SAVED_DOCK");
        wchar_t desktop[144]{};
        const QDir root(qEnvironmentVariable("WC_DOCK_CHECK"));
        if(key.compare("WindowChangerTitleSurvey",Qt::CaseInsensitive) ||
           !GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()),UOI_NAME,desktop,sizeof desktop,nullptr) ||
           !std::wstring_view(desktop).starts_with(styler::StartupTestDesktopPrefix) ||
           !root.isAbsolute() || !root.exists("Local.qhc") || !root.exists("Local.qch") ||
           !root.exists("saved-dock.fixture") || (mode!="save" && mode!="stock" && mode!="managed") ||
           (mode!="save" && qEnvironmentVariableIsEmpty("WC_SAVED_PANEL"))) return nullptr;
        return new SavedDock;
    }
};
#include "saved-dock.moc"
