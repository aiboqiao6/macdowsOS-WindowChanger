// Test-only Qt generic plugin. Optional panel and MDI changes are restricted
// to a generated document on a private desktop. Only the product code mounts lights.
// The general observer only runs on the project's private desktop.
// The standalone sample build exposes a separate, command-free entry point.
#ifdef SURVEY_SAMPLE_ONLY
#include "sample-only.h"
#endif
#include "../../startup-hook.h"
#include "../../adapter-api.h"
#include "main-frame-check.h"
#include "../../qt-mdi-commands.h"
#include <QAbstractButton>
#include <QMetaMethod>
#include <oleacc.h>
#ifdef SURVEY_VIEWER_STREAM
#include "viewer-stream.h"
#endif
#include <QBoxLayout>
#include <QAbstractEventDispatcher>
#include <QThread>
#include <QSplashScreen>
#include <QApplication>
#include <QDockWidget>
#include <QLabel>
#include <QLineEdit>
#include <QSpinBox>
#include <QPushButton>
#include <QComboBox>
#include <QPlainTextEdit>
#include <QTextEdit>
#include <QToolButton>
#include <QTabBar>
#include <QHash>
#include <QFile>
#include <QGenericPlugin>
#include <QSettings>
#include <QStackedWidget>
#include <QTabWidget>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLayout>
#include <QMainWindow>
#include <QMdiArea>
#include <QMdiSubWindow>
#include <QMenuBar>
#include <QMouseEvent>
#include <QMessageBox>
#include <QDialogButtonBox>
#include <QListWidget>
#include <QEventLoop>
#include <QFileInfo>
#include <QDir>
#include <QMenu>
#include <QStyleOptionTitleBar>
#include <QStyle>
#include <QStyleFactory>
#include <QProxyStyle>
#include <QPointer>
#include <QTabBar>
#include <QTimer>
#include <QElapsedTimer>
#include <QSet>
#include <QToolBar>
#include <QWinEventNotifier>
#include <array>
#include <string_view>

namespace {
QString klass(const QObject *item) {
    return item ? QString::fromLatin1(item->metaObject()->className()) : QString();
}
bool available(const TITLEBARINFOEX &info,int element) {
    return !(info.rgstate[element] & (STATE_SYSTEM_INVISIBLE|STATE_SYSTEM_OFFSCREEN|STATE_SYSTEM_UNAVAILABLE));
}
struct Survey final : QObject {
    QFile output;
    const bool titlePlugin=qEnvironmentVariableIntValue("WC_SURVEY_TITLE_PLUGIN")==1;
    const bool automatic=qEnvironmentVariableIntValue("WC_SURVEY_CONTROLLER")==1;
#ifdef SURVEY_SAMPLE_ONLY
    // The guarded sample accepts a second, observer-only command line.
    const bool stockFrames=!titlePlugin;
#else
    static constexpr bool stockFrames=false;
#endif
    const bool history=qEnvironmentVariableIntValue("WC_SURVEY_FRAME_HISTORY")==1;
    const bool preview=history && qEnvironmentVariableIntValue("WC_SURVEY_PREVIEW")==1;
    QHash<QObject *,int> previewPaints;
    HANDLE controller{};
    HHOOK activationGuard{};
    // This observer is used only in the disposable, host-driven viewer.
    static LRESULT CALLBACK keepInactive(int code, WPARAM wp, LPARAM lp) {
        if (code == HCBT_ACTIVATE) return 1;
        return CallNextHookEx(nullptr,code,wp,lp);
    }
    ~Survey() override {
        if (activationGuard) UnhookWindowsHookEx(activationGuard);
        if (controller) CloseHandle(controller);
    }
    styler::AdapterProbeV1 probe{};
    QList<QPointer<QWidget>> painted;
    bool scheduled{}, fallbackArmed{};
    QMetaObject::Connection ready;
    explicit Survey(const QString &path) : output(path) {
        if (!output.open(QFile::WriteOnly|QFile::NewOnly)) return;
        if(applicationProxy && QCoreApplication::arguments().contains(QDir::toNativeSeparators(
                QFileInfo(output).absolutePath()+"/profile/WindowChangerBlank.ui"),Qt::CaseInsensitive)) {
            if(auto *skin=QStyleFactory::create("Fusion")) {
                firstStyle=new QProxyStyle(new QProxyStyle(skin));
                QApplication::setStyle(firstStyle);
            }
        }
        if (titleFramesOnly) {
            activationGuard=SetWindowsHookExW(WH_CBT,keepInactive,nullptr,GetCurrentThreadId());
            if (!activationGuard) return;
        }
        if (history) {
            // Keep default Qt settings in the private working directory.
            QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,QDir::currentPath());
            QSettings::setDefaultFormat(QSettings::IniFormat);
        }
        const auto dll=qEnvironmentVariable("WC_SURVEY_ADAPTER");
        auto library=automatic || titlePlugin || dll.isEmpty() ? nullptr : LoadLibraryW(dll.toStdWString().c_str());
        if (library) probe=reinterpret_cast<styler::AdapterProbeV1>(GetProcAddress(library,"MacdowsTitleLayoutProbeV1"));
        // Distinguish early exit from an empty window inventory.
        output.write(QJsonDocument(QJsonObject{{"pid",int(GetCurrentProcessId())},
            {"qt",QString::fromLatin1(qVersion())},{"ready",false}}).toJson());
        output.flush();
        qApp->installEventFilter(this);
#ifdef SURVEY_VIEWER_STREAM
        if (titleFramesOnly && (titlePlugin || stockFrames) && activationGuard) {
            // The interactive launcher withholds the sample until this
            // instance acknowledges its own local activation guard.
            const auto ack=QByteArray("viewer-guard=")+QByteArray::number(uint(GetCurrentProcessId()))+"\n";
            DWORD written{};
            WriteFile(GetStdHandle(STD_OUTPUT_HANDLE),ack.constData(),DWORD(ack.size()),&written,nullptr);
        }
#endif
        // A splash may pump events before QApplication::exec(). A single
        // timed exit at that point is lost. Arm once when the GUI loop can
        // actually return and the startup splash has gone away.
        ready=connect(QAbstractEventDispatcher::instance(),&QAbstractEventDispatcher::aboutToBlock,this,[this] {
            // An application may enter the new-document dialog's nested
            // event loop before the main loop ever becomes idle.
            const auto level=QThread::currentThread()->loopLevel();
            if (scheduled || level<1 || (level>1 && !QApplication::activeModalWidget())) return;
            if (!fallbackArmed) {
                // A background helper may enter its loop without a visible
                // window. Bound that observation without triggering any UI.
                fallbackArmed=true;
                QTimer::singleShot(4600,this,[this]{ if (!scheduled) report(); });
            }
            if (painted.isEmpty()) return;
            bool ordinary{};
            for (auto *w : QApplication::topLevelWidgets()) {
                if (!w->isVisible()) continue;
                if (qobject_cast<QSplashScreen *>(w)) return;
                if ((w->windowType()==Qt::Window || w->windowType()==Qt::Dialog) && painted.contains(w))
                    ordinary=true;
            }
            if (!ordinary) return;
            scheduled=true;
            disconnect(ready);
            if(!(automatic && visibleTool) && qEnvironmentVariableIntValue("WC_SURVEY_IDLE")==1)
                QTimer::singleShot(850,this,&Survey::measureIdle);
            else QTimer::singleShot(550,this,&Survey::report);
        });
    }
    QJsonObject idle;
    QSet<const QObject *> idleSurfaces;
    int idlePaints{}, idleLayouts{};
    static qint64 cpuTime(HANDLE handle, bool thread=false) {
        FILETIME created{},exited{},kernel{},user{};
        if(!handle || !(thread ? GetThreadTimes(handle,&created,&exited,&kernel,&user) :
                                 GetProcessTimes(handle,&created,&exited,&kernel,&user))) return -1;
        auto ticks=[](FILETIME t) { return (qint64(t.dwHighDateTime)<<32)+t.dwLowDateTime; };
        return ticks(kernel)+ticks(user);
    }
    void measureIdle() {
        // Two samples around one quiet interval, before exercising any controls.
        int panels=0,docs=0,rows=0;
        for(auto *w:QApplication::allWidgets()) {
            if(!w->isVisible()) continue;
            QWidget *row{};
            if(auto *panel=qobject_cast<QDockWidget *>(w)) {
                if(!qobject_cast<QMainWindow *>(panel->parentWidget())) continue;
                ++panels;
                row=panel->titleBarWidget();
            } else if(auto *sub=qobject_cast<QMdiSubWindow *>(w)) {
                ++docs;
                if(sub->layout()) row=sub->layout()->menuBar();
            } else continue;
            idleSurfaces.insert(w);
            if(row) { ++rows; idleSurfaces.insert(row); }
        }
        idle["panels"]=panels;
        idle["documents"]=docs;
        idle["rows"]=rows;
        const auto pid=automatic ? DWORD(qEnvironmentVariableIntValue("WC_DOCK_PID")) : 0;
        auto snapshot=[pid] {
            HANDLE process=pid ? OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid) : nullptr;
            auto result=cpuTime(process);
            if(process) CloseHandle(process);
            return result;
        };
        auto app=cpuTime(GetCurrentProcess()),gui=cpuTime(GetCurrentThread(),true),owner=snapshot();
        QElapsedTimer time;
        time.start();
        QTimer::singleShot(3000,Qt::PreciseTimer,this,[this,time,app,gui,owner,snapshot] {
            const auto elapsed=time.elapsed();
            auto delta=[](qint64 start,qint64 end) { return start>=0 && end>=start ? (end-start)/10000.0 : -1.0; };
            idle["elapsedMs"]=double(elapsed);
            idle["processCpuMs"]=delta(app,cpuTime(GetCurrentProcess()));
            idle["guiCpuMs"]=delta(gui,cpuTime(GetCurrentThread(),true));
            if(automatic) idle["controllerCpuMs"]=delta(owner,snapshot());
            idle["paints"]=idlePaints;
            idle["layoutRequests"]=idleLayouts;
            idleSurfaces.clear();
            if(automatic && visibleTool) return finishVisibleTool();
            report();
        });
    }
    QJsonArray changes;
    bool checking{}, originalPaint{}, lightPaint{};
    QList<QAction *> originalMenu;
    const bool observeDocks=qEnvironmentVariableIntValue("WC_SURVEY_DOCK")==1;
    QJsonObject docks;
    bool rotating{};
    int rotationPaints{},rotationHides{},badRotationPaints{};
    QHash<QDockWidget *,bool> firstPanel;
    struct PanelIdentity {
        QPointer<QDockWidget> panel;
        QPointer<QWidget> body;
        QPointer<QAbstractButton> close, toggle;
        QPointer<QAction> view;
        bool returned(QMainWindow *frame) const {
            if(!panel || !frame || panel->parentWidget()!=frame || panel->isFloating() ||
               panel->titleBarWidget() || !body || panel->widget()!=body || !view ||
               panel->toggleViewAction()!=view || !view->isEnabled() || !close || !toggle) return false;
            return panel->findChild<QAbstractButton *>("qt_dockwidget_closebutton",Qt::FindDirectChildrenOnly)==close &&
                panel->findChild<QAbstractButton *>("qt_dockwidget_floatbutton",Qt::FindDirectChildrenOnly)==toggle &&
                close->isEnabled() && !close->isHidden() && (!panel->features().testFlag(QDockWidget::DockWidgetFloatable) ||
                    (toggle->isEnabled() && !toggle->isHidden()));
        }
    };
    const bool visitGroup=automatic && history && qEnvironmentVariableIntValue("WC_SURVEY_PANEL_VISIT")==1;
    struct DockEntry {
        PanelIdentity id;
        QSet<QDockWidget *> peers;
        Qt::DockWidgetArea area;
        bool selected, hidden, checked;
    };
    QList<DockEntry> visits;
    QList<QPair<QPointer<QToolBar>,QList<QAction *>>> bars;
    QHash<QDockWidget *,int> visitPaints;
    int badDockPaints{}, activations{};
    QJsonArray checks;
    QList<PanelIdentity> originals;
    int oldPaints{};
    QPointer<QDockWidget> samplePanel;
    QPointer<QWidget> sampleBody, sampleTitle;
    QPointer<QAbstractButton> sampleRed, sampleToggle;
    QPointer<QAction> sampleView;
    QPointer<QMdiSubWindow> sampleDocument;
    QPointer<QMainWindow> sampleMain;
    Qt::DockWidgetArea sampleArea{};
    // Test-only startup setup. The generated form uses a private desktop
    // and process profile. Never float an already painted panel.
    const bool initialFloat=qEnvironmentVariableIntValue("WC_SURVEY_INITIAL_DOCK")==1;
    const bool initialSkin=qEnvironmentVariableIntValue("WC_SURVEY_DOCK_SKIN")==1;
    QPointer<QToolButton> skinAction;
    int skinPaints{},badSkinPaints{},skinHides{},skinClicks{};
    bool expectingStock{};
    QPointer<QDockWidget> initialPanel;
    QPointer<QMainWindow> initialHost;
    QPointer<QWidget> initialContent,firstTitle;
    Qt::DockWidgetArea initialArea{};
    int firstShows{},firstPaints{},badInitial{},candidatePolish{};
    bool enteredHidden{},started{},requestedVisible{};
    int floatShows{},floatPaints{},dockShows{},dockPaints{},startupHides{};
    bool observedMenu{};
    QJsonArray startupEvents;
    QPointer<QWidget> preparedTitle;
    void startupPanel(QObject *object, QEvent::Type type) {
        if(!started && type==QEvent::Polish) {
            auto *panel=qobject_cast<QDockWidget *>(object);
            if(!panel) return;
            ++candidatePolish;
            auto *host=qobject_cast<QMainWindow *>(panel->parentWidget());
            if(!host || !qobject_cast<QMdiArea *>(host->centralWidget()) || host->isVisible() ||
               panel->titleBarWidget() || panel->isVisible() || panel->isFloating() || !panel->widget() ||
               panel->testAttribute(Qt::WA_DeleteOnClose) || panel->features().testFlag(QDockWidget::DockWidgetVerticalTitleBar) ||
               !panel->features().testFlag(QDockWidget::DockWidgetClosable) ||
               !panel->features().testFlag(QDockWidget::DockWidgetFloatable) ||
               host->dockWidgetArea(panel)==Qt::NoDockWidgetArea) return;
            started=true;
            initialPanel=panel;
            initialHost=host;
            initialContent=panel->widget();
            initialArea=host->dockWidgetArea(panel);
            if(initialSkin) {
                preparedTitle=new QWidget(panel);
                auto *line=new QHBoxLayout(preparedTitle);
                skinAction=new QToolButton(preparedTitle);
                skinAction->setText("Inspect");
                line->addWidget(skinAction);
                connect(skinAction,&QAbstractButton::clicked,this,[this]{++skinClicks;});
                panel->setTitleBarWidget(preparedTitle);
                return;
            }
            panel->hide();
            panel->setFloating(true);
            enteredHidden=initialPanel && initialPanel->isFloating() && initialPanel->isHidden() &&
                !initialPanel->titleBarWidget() && initialPanel->windowFlags().testFlag(Qt::WindowTitleHint);
            return;
        }
        if(!started || !initialPanel) return;
        if(initialSkin) {
            if(object==initialPanel && type==QEvent::Paint && expectingStock) {
                ++skinPaints;
                if(!stockPanel(initialPanel)) ++badSkinPaints;
            }
            if(object==initialPanel && type==QEvent::Hide && !docks.isEmpty()) ++skinHides;
            return;
        }
        if(!firstShows && initialPanel->titleBarWidget() && !preparedTitle)
            preparedTitle=initialPanel->titleBarWidget();
        if(startupEvents.size()<24 &&
           ((object==initialPanel && (type==QEvent::ParentChange || type==QEvent::Hide || type==QEvent::Show)) ||
            (type==QEvent::Show && !firstShows && object->parent()==initialHost))) {
            startupEvents.append(QJsonArray{klass(object),int(type),initialPanel->isFloating(),initialPanel->isHidden(),
                                        bool(initialPanel->titleBarWidget()),bool(initialHost && initialHost->isVisible())});
        }
        // Let the same owner present the prepared tool while exposing its
        // children. Deferring this beyond startup may let a restored layout
        // re-dock the still-hidden tool before its first Show.
        if(!firstShows && !requestedVisible && type==QEvent::Show && object!=initialPanel &&
           initialHost && initialHost->isVisible() && (object->parent()==initialHost || object==initialHost) &&
           initialPanel->isFloating() && initialPanel->isHidden() && initialPanel->titleBarWidget()) {
            requestedVisible=true;
            initialPanel->show();
        }
        if(object!=initialPanel) return;
        if(type==QEvent::Hide && firstShows) ++startupHides;
        if(type!=QEvent::Show && type!=QEvent::Paint) return;
        bool floating=initialPanel->isFloating();
        if(type==QEvent::Show) {
            ++firstShows;
            if(firstShows==1) firstTitle=initialPanel->titleBarWidget();
            if (floating) ++floatShows;
            else ++dockShows;
        } else {
            ++firstPaints;
            if (floating) ++floatPaints;
            else ++dockPaints;
            if(startupEvents.size()<24) startupEvents.append(QJsonArray{klass(object),int(type),floating,
                initialPanel->isHidden(),stockPanel(initialPanel),initialPanel->titleBarWidget()==preparedTitle});
            if(!stockPanel(initialPanel)) ++badInitial;
        }
        if(!firstTitle || initialPanel->titleBarWidget()!=firstTitle || initialContent!=initialPanel->widget())
            ++badInitial;
        if(!floating) {
            // A host may restore its docked layout after presenting a
            // floating tool. Require the first actual floating paint first.
            if(!floatPaints || !startupHides || !initialHost ||
               initialHost->dockWidgetArea(initialPanel)==Qt::NoDockWidgetArea) ++badInitial;
            return;
        }
        auto hwnd=reinterpret_cast<HWND>(initialPanel->internalWinId());
        const auto style=hwnd ? GetWindowLongPtrW(hwnd,GWL_STYLE) : 0;
        if(dockShows || !initialPanel->windowFlags().testFlag(Qt::FramelessWindowHint) ||
           !hwnd || !style || (style&WS_CAPTION)==WS_CAPTION) ++badInitial;
        if(type==QEvent::Paint) {
            auto system=GetSystemMenu(hwnd,FALSE);
            TITLEBARINFO info{sizeof(TITLEBARINFO)};
            if((style&WS_SYSMENU) && system && GetMenuState(system,SC_CLOSE,MF_BYCOMMAND)!=UINT(-1) &&
               GetTitleBarInfo(hwnd,&info) && (info.rgstate[0]&(STATE_SYSTEM_INVISIBLE|STATE_SYSTEM_OFFSCREEN|STATE_SYSTEM_UNAVAILABLE)))
                observedMenu=true;
            else ++badInitial;
        }
    }
    QPointer<QToolButton> panelAction;
    QPointer<QAction> panelCommand;
    int panelClicks{},actionPaints{},badActionPaints{},hiddenOnInsert{};
    bool addingAction{};
    bool stockPanel(QDockWidget *panel) const {
        auto *row=panel->titleBarWidget();
        auto *line=row ? row->layout() : nullptr;
        const int extra=panel==samplePanel && panelCommand ? 1 : 0;
        if (!line || line->count()!=3+extra) return false;
        if(extra && (!panelAction || line->itemAt(1)->widget()!=panelAction || !panelAction->isVisible() ||
             !panelAction->isEnabled() || panelAction->defaultAction()!=panelCommand ||
             row->childAt(panelAction->mapTo(row,panelAction->rect().center()))!=panelAction)) return false;
        auto *close=panel->findChild<QAbstractButton *>("qt_dockwidget_closebutton",Qt::FindDirectChildrenOnly);
        auto *oldFloat=panel->findChild<QAbstractButton *>("qt_dockwidget_floatbutton",Qt::FindDirectChildrenOnly);
        auto *red=qobject_cast<QAbstractButton *>(line->itemAt(0)->widget());
        auto *label=qobject_cast<QLabel *>(line->itemAt(1+extra)->widget());
        auto *tool=qobject_cast<QToolButton *>(line->itemAt(2+extra)->widget());
        return red && label && tool && row->isVisible() && red->isVisible() && red->isEnabled() &&
            close && close->isHidden() && !close->isEnabled() && oldFloat && oldFloat->isHidden() &&
            red->x()==(panel->features().testFlag(QDockWidget::DockWidgetVerticalTitleBar)?0:8) && row->childAt(red->mapTo(row,red->rect().center()))==red &&
            (panel->features().testFlag(QDockWidget::DockWidgetVerticalTitleBar) ?
                panel->widget() && row->geometry().right()<panel->widget()->x() && red->y()==0 &&
                    red->geometry().bottom()<label->y() && (!tool->isVisible() || label->geometry().bottom()<tool->y()) :
                red->geometry().right()<label->x() && (!tool->isVisible() || label->geometry().right()<tool->x()));
    }
    bool samePanel() const {
        return samplePanel && sampleBody && sampleTitle && samplePanel->titleBarWidget()==sampleTitle &&
            samplePanel->widget()==sampleBody && sampleRed && sampleToggle && sampleView &&
            sampleView==samplePanel->toggleViewAction() && stockPanel(samplePanel);
    }
    bool ownsSkin() const {
        return initialPanel && preparedTitle && skinAction && initialPanel->isVisible() &&
            !initialPanel->isFloating() && initialPanel->titleBarWidget()==preparedTitle &&
            preparedTitle->isVisible() && preparedTitle->layout() && preparedTitle->layout()->count()==1 &&
            preparedTitle->layout()->itemAt(0)->widget()==skinAction && skinAction->isVisible() && skinAction->isEnabled();
    }
    void exerciseSkin() {
        docks["panels"]=firstPanel.size();
        docks["hostTitle"]=ownsSkin() && firstPanel.contains(initialPanel) && !firstPanel.value(initialPanel);
        if(!docks["hostTitle"].toBool()) return report();
        skinAction->click();
        expectingStock=true;
        initialPanel->setTitleBarWidget(nullptr);
        QTimer::singleShot(120,this,[this]{
            docks["firstPaints"]=skinPaints;
            docks["firstReturn"]=initialPanel && stockPanel(initialPanel) && skinPaints>0 && !badSkinPaints;
            if(!docks["firstReturn"].toBool()) return report();
            auto *red=qobject_cast<QAbstractButton *>(initialPanel->titleBarWidget()->layout()->itemAt(0)->widget());
            expectingStock=false;
            connect(red,&QAbstractButton::released,this,[this]{
                if(initialPanel && preparedTitle) {
                    initialPanel->setTitleBarWidget(preparedTitle);
                    preparedTitle->show();
                }
            });
            red->click();
            QTimer::singleShot(120,this,[this]{
                docks["cancelled"]=ownsSkin() && !skinHides;
                if(!docks["cancelled"].toBool()) return report();
                skinAction->click();
                docks["hostAction"]=skinClicks==2;
                expectingStock=true;
                initialPanel->setLayoutDirection(Qt::RightToLeft);
                initialPanel->setTitleBarWidget(nullptr);
                QTimer::singleShot(120,this,[this]{
                    docks["secondPaints"]=skinPaints-docks["firstPaints"].toInt();
                    docks["badPaints"]=badSkinPaints;
                    docks["panelHides"]=skinHides;
                    docks["oldPaints"]=oldPaints;
                    docks["secondReturn"]=initialPanel && stockPanel(initialPanel) && initialPanel->isRightToLeft() &&
                        docks["secondPaints"].toInt()>0 && !badSkinPaints && !skinHides;
                    docks["body"]=initialContent && initialPanel && initialHost && initialContent==initialPanel->widget() &&
                        initialHost->dockWidgetArea(initialPanel)==initialArea;
                    docks["originalOff"]=!oldPaints;
                    report();
                });
            });
        });
    }
    QPointer<QDockWidget> tabPeer;
    QByteArray savedPanels;
    int tabExits{},tabReturns{},tabHides{},tabPaints{},tabInvalid{};
    bool checkingTabs{};
    void exercisePanelTabs() {
        const auto peers=sampleMain->tabifiedDockWidgets(samplePanel);
        for(auto *panel:sampleMain->findChildren<QDockWidget *>(QString(),Qt::FindDirectChildrenOnly)) {
            if(panel==samplePanel || !stockPanel(panel) || panel->isFloating() ||
               !panel->toggleViewAction()->isChecked() || !panel->isAreaAllowed(sampleArea)) continue;
            if(!tabPeer || peers.contains(panel)) tabPeer=panel;
            if(peers.contains(panel)) break;
        }
        if(!tabPeer) return report();
        docks["alreadyTabbed"]=peers.contains(tabPeer);
        savedPanels=sampleMain->saveState();
        if(!peers.contains(tabPeer)) sampleMain->tabifyDockWidget(samplePanel,tabPeer);
        samplePanel->raise();
        QTimer::singleShot(220,this,[this]{
            if(!samePanel() || !sampleMain || !tabPeer || sampleTitle->visibleRegion().isEmpty() ||
               !sampleMain->tabifiedDockWidgets(samplePanel).contains(tabPeer)) return finishTabs();
            connect(samplePanel,&QDockWidget::visibilityChanged,this,[this](bool visible){
                if(checkingTabs) visible ? ++tabReturns : ++tabExits;
            });
            checkingTabs=true;
            tabRelease(false);
        });
    }
    void tabRelease(bool toggle) {
        auto *button=toggle ? sampleToggle.data() : sampleRed.data();
        const int before=tabPaints, exits=tabExits, returns=tabReturns;
        auto connection=connect(button,&QAbstractButton::released,this,[this]{
            if(tabPeer) tabPeer->raise();
            if(samplePanel) samplePanel->raise();
        });
        button->click();
        disconnect(connection);
        QTimer::singleShot(160,this,[this,toggle,before,exits,returns]{
            const bool ok=tabExits>exits && tabReturns>returns && !tabHides && !tabInvalid && tabPaints>before &&
                samePanel() && !samplePanel->isFloating() && sampleView->isChecked() &&
                !sampleTitle->visibleRegion().isEmpty() && sampleMain && tabPeer &&
                sampleMain->tabifiedDockWidgets(samplePanel).contains(tabPeer);
            docks[toggle ? "floatCancelled" : "closeCancelled"]=ok;
            if(ok && !toggle) return tabRelease(true);
            finishTabs();
        });
    }
    void finishTabs() {
        checkingTabs=false;
        docks["exits"]=tabExits;
        docks["returns"]=tabReturns;
        docks["hides"]=tabHides;
        docks["paints"]=tabPaints;
        docks["badPaints"]=tabInvalid;
        docks["restoreRequested"]=sampleMain && sampleMain->restoreState(savedPanels);
        QTimer::singleShot(200,this,[this]{
            docks["restored"]=docks["restoreRequested"].toBool() && samePanel() && sampleMain &&
                sampleMain->dockWidgetArea(samplePanel)==sampleArea && tabPeer &&
                sampleMain->tabifiedDockWidgets(samplePanel).contains(tabPeer)==docks["alreadyTabbed"].toBool();
            docks["originalOff"]=!oldPaints;
            docks["document"]=sampleDocument && !sampleDocument->isWindowModified() && sampleDocument->isVisible();
            report();
        });
    }
    const bool dockState=qEnvironmentVariableIntValue("WC_SURVEY_DOCK_STATE")==1;
    QPointer<QWidget> changingWindow;
    int stateChanges{},stateHides{},statePaints{},stateInvalid{},stateTransfers{};
    bool refreshPanelKey(QAbstractButton *key, bool toggle) {
        const auto role=toggle ? "qt_dockwidget_floatbutton" : "qt_dockwidget_closebutton";
        QPointer<QAbstractButton> original=samplePanel->findChild<QAbstractButton *>(role,Qt::FindDirectChildrenOnly);
        if(!original || !original->isHidden() || original->isEnabled()!=toggle) return false;
        bool changed{};
        auto change=connect(key,&QAbstractButton::released,this,[&,toggle]{
            if(!original) return;
            if(toggle) {
                original->setEnabled(false);
                changed=sampleToggle && !sampleToggle->isEnabled();
                if(original) original->setEnabled(true);
            } else {
                original->setEnabled(true);
                if(original && !original->isEnabled()) {
                    original->show();
                    changed=original && original->isHidden() && !original->isEnabled();
                }
            }
        });
        key->click();
        disconnect(change);
        return changed && samePanel() && sampleToggle->isEnabled() && !stateHides && !stateTransfers &&
            original && original->isHidden() && original->isEnabled()==toggle && samplePanel->window()==changingWindow;
    }
    void stateRelease(bool floating, bool toggle) {
        if(!samePanel() || !sampleMain || samplePanel->isFloating()!=floating) return report();
        changingWindow=samplePanel->window();
        if(!changingWindow || (floating ? changingWindow!=samplePanel : changingWindow!=sampleMain) ||
           changingWindow->isMinimized() || changingWindow->isFullScreen()) return report();
        const bool wasMax=changingWindow->isMaximized();
        stateChanges=stateHides=statePaints=stateInvalid=stateTransfers=0;
        auto moved=connect(samplePanel,&QDockWidget::topLevelChanged,this,[this]{++stateTransfers;});
        auto *key=toggle ? sampleToggle.data() : sampleRed.data();
        if(!refreshPanelKey(key,toggle)) {
            disconnect(moved);
            changingWindow=nullptr;
            return report();
        }
        bool switched{};
        auto change=connect(key,&QAbstractButton::released,this,[this,wasMax,&switched]{
            if(wasMax) changingWindow->showNormal();
            else changingWindow->showMaximized();
            switched=changingWindow && changingWindow->isMaximized()!=wasMax;
            if(!changingWindow) return;
            if(wasMax) changingWindow->showMaximized();
            else changingWindow->showNormal();
        });
        key->click();
        disconnect(change);
        if(sampleTitle) sampleTitle->update();
        QTimer::singleShot(150,this,[this,floating,toggle,wasMax,switched,moved]{
            disconnect(moved);
            const bool kept=switched && changingWindow && changingWindow->isMaximized()==wasMax &&
                samePanel() && samplePanel->window()==changingWindow && samplePanel->isFloating()==floating &&
                sampleView->isChecked() && !sampleTitle->visibleRegion().isEmpty() &&
                sampleTitle->layout()->itemAt(0)->widget()==sampleRed &&
                sampleTitle->layout()->itemAt(2)->widget()==sampleToggle;
            changingWindow=nullptr;
            docks[floating ? (toggle ? "toolDock" : "toolClose") : (toggle ? "hostFloat" : "hostClose")]=
                QJsonObject{{"refreshed",true},{"kept",kept},{"changes",stateChanges},{"hidden",stateHides},{"paints",statePaints},
                            {"invalid",stateInvalid},{"transfers",stateTransfers}};
            if(!kept || stateChanges<2 || stateHides || !statePaints || stateInvalid || stateTransfers) return report();
            if(!toggle) return stateRelease(floating,true);
            if(floating) return redockPanel();
            floatPanel(false);
        });
    }
    void exercisePanel() {
        if(initialSkin) return exerciseSkin();
        if(initialFloat) {
            const bool steady=initialPanel && initialPanel->isFloating() && !startupHides && !dockShows;
            const bool restored=initialPanel && !initialPanel->isFloating() && startupHides==1 && dockShows==1 && dockPaints>0;
            docks["hostRedocked"]=restored;
            docks["startup"]=enteredHidden && initialPanel && initialHost && firstTitle && firstTitle==preparedTitle &&
                floatShows==1 && floatPaints>0 && observedMenu && !badInitial && (steady || restored) &&
                initialPanel->titleBarWidget()==firstTitle;
            if(!docks["startup"].toBool()) return report();
        }
        docks["panels"]=firstPanel.size();
        bool good=!firstPanel.isEmpty();
        for(auto it=firstPanel.cbegin();it!=firstPanel.cend();++it) good=good && it.value();
        docks["first"]=good;
        for(auto *w:QApplication::allWidgets()) {
            auto *sub=qobject_cast<QMdiSubWindow *>(w);
            if(!sub || !sub->isVisible()) continue;
            if(sampleDocument || sub->isWindowModified()) return report();
            sampleDocument=sub;
        }
        if(!sampleDocument || QApplication::activeModalWidget()) return report();
        sampleMain=qobject_cast<QMainWindow *>(sampleDocument->window());
        if(!sampleMain) return report();
        if(automatic) {
            for(auto *panel:sampleMain->findChildren<QDockWidget *>(QString(),Qt::FindDirectChildrenOnly)) {
                if(!firstPanel.value(panel)) continue;
                originals.append(PanelIdentity{panel,panel->widget(),
                    panel->findChild<QAbstractButton *>("qt_dockwidget_closebutton",Qt::FindDirectChildrenOnly),
                    panel->findChild<QAbstractButton *>("qt_dockwidget_floatbutton",Qt::FindDirectChildrenOnly),
                    panel->toggleViewAction()});
            }
        }
        const bool alreadyFloating=initialFloat && !docks["hostRedocked"].toBool();
        for(auto *panel:sampleMain->findChildren<QDockWidget *>(QString(),Qt::FindDirectChildrenOnly)) {
            if(initialFloat && (panel!=initialPanel || sampleMain!=initialHost)) continue;
            if(!firstPanel.value(panel) || !stockPanel(panel) || panel->isFloating()!=alreadyFloating ||
                !panel->features().testFlag(QDockWidget::DockWidgetFloatable) || !panel->widget() ||
                panel->testAttribute(Qt::WA_DeleteOnClose) || !panel->toggleViewAction()->isChecked()) continue;
            auto *row=panel->titleBarWidget();
            auto *tool=qobject_cast<QToolButton *>(row->layout()->itemAt(2)->widget());
            if(!tool || !tool->isVisible() || !tool->isEnabled() || row->visibleRegion().isEmpty()) continue;
            samplePanel=panel;
            sampleBody=panel->widget();
            sampleTitle=row;
            sampleToggle=tool;
            sampleRed=qobject_cast<QAbstractButton *>(row->layout()->itemAt(0)->widget());
            sampleView=panel->toggleViewAction();
            sampleArea=alreadyFloating ? initialArea : sampleMain->dockWidgetArea(panel);
            break;
        }
        if(!samePanel()) return report();
        docks["left"]=true;
        if(qEnvironmentVariableIntValue("WC_SURVEY_DOCK_TABS")==1) return exercisePanelTabs();
        if(dockState) return stateRelease(false,false);
        floatPanel(alreadyFloating);
    }
    void floatPanel(bool alreadyFloating) {
        if(!alreadyFloating) sampleToggle->click();
        QTimer::singleShot(150,this,[this]{
            docks["float"]=samePanel() && samplePanel->isFloating() &&
                samplePanel->windowFlags().testFlag(Qt::FramelessWindowHint);
            if(!docks["float"].toBool()) return report();
            auto native=reinterpret_cast<HWND>(samplePanel->internalWinId());
            if (!native || !IsWindowVisible(native)) return report();
            auto flags=GetWindowLongPtrW(native,GWL_STYLE);
            auto system=GetSystemMenu(native,FALSE);
            TITLEBARINFO state{sizeof(TITLEBARINFO)};
            docks["nativeOff"]=(flags&WS_CAPTION)!=WS_CAPTION && GetTitleBarInfo(native,&state) &&
                ((state.rgstate[0]|state.rgstate[5])&(STATE_SYSTEM_INVISIBLE|STATE_SYSTEM_OFFSCREEN|STATE_SYSTEM_UNAVAILABLE))!=0;
            docks["systemMenu"]=(flags&WS_SYSMENU) && system &&
                GetMenuState(system,SC_CLOSE,MF_BYCOMMAND)!=UINT(-1) &&
                GetMenuState(system,SC_SIZE,MF_BYCOMMAND)!=UINT(-1) && GetMenuState(system,SC_MOVE,MF_BYCOMMAND)!=UINT(-1);
            if(dockState) return stateRelease(true,false);
            if(qEnvironmentVariableIntValue("WC_SURVEY_DOCK_ACTION")!=1)return rotatePanel(native);
            auto *line=qobject_cast<QBoxLayout *>(sampleTitle->layout());
            if(!line) return report();
            panelCommand=new QAction("Inspect",this);
            connect(panelCommand,&QAction::triggered,this,[this]{++panelClicks;});
            panelAction=new QToolButton(sampleTitle);
            panelAction->setDefaultAction(panelCommand);
            addingAction=true;
            auto insert=connect(sampleRed,&QAbstractButton::released,this,[this,line]{
                line->insertWidget(0,panelAction);
            });
            sampleRed->click();
            disconnect(insert);
            QTimer::singleShot(130,this,[this,native]{
                addingAction=false;
                docks["insertionPaints"]=actionPaints;
                docks["badInsertionPaints"]=badActionPaints;
                docks["hiddenOnInsert"]=hiddenOnInsert;
                docks["added"]=samePanel() && samplePanel->isFloating() && samplePanel->internalWinId()==WId(native) &&
                    panelAction && panelAction->x()>sampleRed->geometry().right() && !panelClicks &&
                    actionPaints>0 && !hiddenOnInsert && !badActionPaints;
                if(!docks["added"].toBool())return report();
                panelAction->click();
                docks["action"]=panelClicks==1 && samePanel();
                rotatePanel(native);
            });
        });
    }
    void rotatePanel(HWND native) {
        if(qEnvironmentVariableIntValue("WC_SURVEY_VERTICAL")!=1)return redockPanel();
        const auto original=samplePanel->features();
        rotating=true;
        samplePanel->setFeatures(original | QDockWidget::DockWidgetVerticalTitleBar);
        QTimer::singleShot(150,this,[this,original,native]{
            if(!samplePanel) return report();
            docks["vertical"]=samePanel() && samplePanel->isFloating() &&
                samplePanel->features().testFlag(QDockWidget::DockWidgetVerticalTitleBar) &&
                sampleToggle->isVisible() && sampleTitle->childAt(sampleToggle->mapTo(sampleTitle,sampleToggle->rect().center()))==sampleToggle &&
                sampleTitle->layout()->itemAt(panelCommand ? 2 : 1)->widget()->height()>0 && samplePanel->internalWinId()==WId(native);
            const auto verticalPaints=rotationPaints;
            samplePanel->setFeatures(original);
            QTimer::singleShot(150,this,[this,original,native,verticalPaints]{
                rotating=false;
                docks["verticalPaints"]=verticalPaints;
                docks["horizontalPaints"]=rotationPaints-verticalPaints;
                docks["invalidPaints"]=badRotationPaints;
                docks["hiddenWhileRotating"]=rotationHides;
                docks["horizontal"]=samePanel() && samplePanel->isFloating() &&
                    samplePanel->features()==original && samplePanel->internalWinId()==WId(native) &&
                    verticalPaints>0 && rotationPaints>verticalPaints && !badRotationPaints && !rotationHides;
                if(!samePanel()) return report();
                redockPanel();
            });
        });
    }
    void redockPanel() {
        sampleToggle->click();
        QTimer::singleShot(150,this,[this]{
            docks["redock"]=samePanel() && !samplePanel->isFloating() && sampleMain &&
                sampleArea==sampleMain->dockWidgetArea(samplePanel);
            if(!docks["redock"].toBool()) return report();
            sampleRed->click();
            docks["closed"]=samplePanel && samplePanel->isHidden() && sampleView && !sampleView->isChecked();
            if(!docks["closed"].toBool()) return report();
            sampleView->trigger();
            QTimer::singleShot(180,this,[this]{
                docks["reopened"]=samePanel() && sampleView->isChecked();
                if(panelCommand && samePanel() && panelAction) {
                    panelAction->click();
                    docks["actionAfterReopen"]=panelClicks==2 && sampleView->isChecked();
                }
                docks["originalOff"]=oldPaints==0;
                docks["document"]=sampleDocument && !sampleDocument->isWindowModified() && sampleDocument->isVisible();
                report();
            });
        });
    }
    const int docStyle=qEnvironmentVariableIntValue("WC_SURVEY_DOC_STYLE");
    const int proxyDepth=qEnvironmentVariableIntValue("WC_SURVEY_PROXY_STYLE");
    const bool proxyStyle=proxyDepth>0;
    const bool applicationProxy=docStyle && proxyDepth==2 && qEnvironmentVariableIntValue("WC_SURVEY_APP_PROXY")==1;
    const int sheetScope=qEnvironmentVariableIntValue("WC_SURVEY_DOC_SHEET");
    const bool mixedSheet=qEnvironmentVariableIntValue("WC_SURVEY_MIXED_SHEET")==1;
    const bool formSheet=qEnvironmentVariableIntValue("WC_SURVEY_FORM_SHEET")==1;
    const QString sheetRule=mixedSheet
        ? "QLineEdit, QMdiSubWindow QPlainTextEdit, QTextEdit { background-color: #fda; "
          "selection-background-color: #123456; selection-color: #fed; } "
          "QLineEdit { color: #164; } QMdiSubWindow { color: #345678; } "
          "QMdiSubWindow QPlainTextEdit { color: #614295 } QTextEdit { color: #925741; }"
        : formSheet
        ? "QMdiSubWindow { color: rgb(52,86,120); } QComboBox, QMdiSubWindow QAbstractSpinBox { color: rgba(34,85,136,255) } "
          "QPushButton { color: #813456 } QSpinBox:disabled { color: #abc }"
        : "QMdiSubWindow { color: #345678; }";
    QJsonArray styleSizes;
    QJsonArray bodyShape() const {
        if(!document || !document->widget()) return {};
        auto *body=document->widget();
        return {body->width(),body->height(),document->width(),document->height(),document->isWindowModified()};
    }
    QPointer<QMdiSubWindow> styled;
    QPointer<QStyle> firstStyle, nextStyle;
    QPointer<QWidget> firstRow;
    QJsonObject styleResult;
    int stylePaints{},invalidStylePaints{},styleHides{},staleClose{};
    bool switchingStyle{}, styleResultInherited{};
    bool hasStyle(QStyle *style) const {
        auto *proxy=styled ? qobject_cast<QProxyStyle *>(styled->style()) : nullptr;
        if(!style || !proxy || proxy->baseStyle()==style ||
           ((sheetScope==3 || applicationProxy) ? style!=qApp->style() : style->parent()!=styled) ||
           proxy->baseStyle()->metaObject()!=style->metaObject()) return false;
        QStyle *copy=proxy->baseStyle();
        while(auto *source=qobject_cast<QProxyStyle *>(style)) {
            auto *replica=qobject_cast<QProxyStyle *>(copy);
            if(!replica || replica==source) return false;
            style=source->baseStyle();
            copy=replica->baseStyle();
            if(!style || !copy || style==copy || style->parent()!=source || copy->parent()!=replica ||
               style->metaObject()!=copy->metaObject()) return false;
        }
        return true;
    }
    bool secondStyle(bool stock) const {
        if (!styled) return false;
        if (sheetScope==3)
            return qApp->styleSheet()==sheetRule && styled->styleSheet().isEmpty() && styled->mdiArea() &&
                   styled->mdiArea()->styleSheet().isEmpty() &&
                   styled->palette().color(QPalette::WindowText)==QColor("#345678");
        if (sheetScope) {
            auto *scope=sheetScope==2 ? static_cast<QWidget *>(styled->mdiArea()) : styled.data();
            return scope && scope->styleSheet()==sheetRule && (scope==styled || styled->styleSheet().isEmpty()) &&
                   styled->palette().color(QPalette::WindowText)==QColor("#345678");
        }
        return stock ? styled->style()==nextStyle : hasStyle(nextStyle);
    }
    void changeLocalStyle() {
        if(sheetScope==3) {
            styleResult["globalInitiallyEmpty"]=qApp->styleSheet().isEmpty();
            if(qApp->styleSheet().isEmpty()) qApp->setStyleSheet(sheetRule);
            styleResult["globalApplied"]=qApp->styleSheet()==sheetRule;
            return;
        }
        if(sheetScope) {
            auto *scope=sheetScope==2 ? static_cast<QWidget *>(styled->mdiArea()) : styled.data();
            if(scope && scope->styleSheet().isEmpty()) scope->setStyleSheet(sheetRule);
            return;
        }
        if(proxyDepth!=2) {
            styled->setStyle(nextStyle);
            return;
        }
        auto *outer=qobject_cast<QProxyStyle *>(firstStyle.data());
        auto *inner=outer ? qobject_cast<QProxyStyle *>(outer->baseStyle()) : nullptr;
        if(!inner) return;
        auto *skin=nextStyle.data();
        auto *before=inner->baseStyle();
        nextStyle=outer;
        inner->setBaseStyle(skin);
        styleResult["innerChanged"]=(applicationProxy ? qApp->style()==outer : outer->parent()==styled) && inner->parent()==outer &&
            inner->baseStyle()==skin && skin->parent()==inner && before!=skin;
        QEvent changed(QEvent::StyleChange);
        QCoreApplication::sendEvent(styled,&changed);
    }
    void exerciseLocalStyle() {
        auto initial=checkDocument();
        styleResult["localSheet"]=sheetScope==1;
        styleResult["ancestorSheet"]=sheetScope==2;
        styleResult["applicationSheet"]=sheetScope==3;
        styleResult["mixedSheet"]=mixedSheet;
        if(sheetScope==3) styleResult["inheritedAtPolish"]=styleResultInherited;
        styleResult["proxyStyle"]=proxyStyle;
        styleResult["proxyDepth"]=proxyDepth;
        styleResult["applicationProxy"]=applicationProxy;
        if(firstStyle) styleResult["firstClass"]=firstStyle->metaObject()->className();
        styleResult["initial"]=initial;
        const bool stock=docStyle==2;
        styleResult["beforeBody"]=bodyShape();
        styleResult["firstStyle"]=styled==document && firstStyle &&
            (stock ? document->style()==firstStyle : hasStyle(firstStyle));
        auto *row=document->layout() ? document->layout()->menuBar() : nullptr;
        auto *sys=document->systemMenu();
        auto *close=closeCommand(sys);
        if((!stock && (!row || !initial["disabled"].toBool() || !initial["hit"].toBool())) || !close ||
           !styleResult["firstStyle"].toBool() || document->isWindowModified() ||
           QApplication::activeModalWidget() || document->mdiArea()->subWindowList().size()!=1) {
            cycle["documentStyle"]=styleResult;
            return report();
        }
        auto *red=stock ? nullptr : qobject_cast<QAbstractButton *>(row->layout()->itemAt(0)->widget());
        if(!sheetScope) {
            nextStyle=QStyleFactory::create(proxyStyle ? "Windows11" : "Windows");
            if(nextStyle) {
                styleResult["secondClass"]=nextStyle->metaObject()->className();
                nextStyle->setParent(document);
            }
        }
        if((!sheetScope && !nextStyle) || (!stock && !red)) { cycle["documentStyle"]=styleResult; return report(); }
        firstRow=row;
        auto actions=sys->actions();
        auto watch=connect(close,&QAction::triggered,this,[this]{ ++staleClose; });
        switchingStyle=true;
        qApp->installEventFilter(this);
        if(stock) changeLocalStyle();
        else {
            auto change=connect(red,&QAbstractButton::released,this,[this]{ changeLocalStyle(); });
            red->click();
            disconnect(change);
        }
        QTimer::singleShot(150,this,[this,watch,actions,stock] {
            qApp->removeEventFilter(this);
            switchingStyle=false;
            disconnect(watch);
            auto after=checkDocument();
            styleResult["after"]=after;
            styleResult["secondStyle"]=secondStyle(stock);
            if(sheetScope==3 && styled)
                styleResult["windowText"]=styled->palette().color(QPalette::WindowText).name();
            if(formSheet && styled) {
                auto *choice=styled->findChild<QComboBox *>("probeChoice");
                auto *count=styled->findChild<QSpinBox *>("probeCount");
                auto *apply=styled->findChild<QPushButton *>("probeApply");
                styleResult["formControls"]=choice && count && apply && count->value()==42 &&
                    choice->currentText()=="Choice" && apply->text()=="Apply" &&
                    choice->palette().color(QPalette::ButtonText)==QColor("#225588") &&
                    count->palette().color(QPalette::Text)==QColor("#225588") &&
                    apply->palette().color(QPalette::ButtonText)==QColor("#813456");
            }
            if(mixedSheet && styled) {
                auto *line=styled->findChild<QLineEdit *>("probeQLineEdit");
                auto *plain=styled->findChild<QPlainTextEdit *>("probeQPlainTextEdit");
                auto *rich=styled->findChild<QTextEdit *>("probeQTextEdit");
                styleResult["editorText"]=line && plain && rich && line->text()=="keep QLineEdit" &&
                    plain->toPlainText()=="keep QPlainTextEdit" && rich->toPlainText()=="keep QTextEdit";
                QJsonArray colors;
                for(QWidget *field : std::array<QWidget *, 3>{line,plain,rich})
                    colors.append(field ? field->palette().color(QPalette::Text).name() : QString());
                styleResult["editorColors"]=colors;
                bool palettes=true;
                for(QWidget *field : std::array<QWidget *, 3>{line,plain,rich}) {
                    palettes=palettes && field && field->palette().color(QPalette::Base)==QColor("#ffddaa") &&
                        field->palette().color(QPalette::Highlight)==QColor("#123456") &&
                        field->palette().color(QPalette::HighlightedText)==QColor("#ffeedd");
                }
                styleResult["editorPalettes"]=palettes;
            }
            styleResult["afterBody"]=bodyShape();
            styleResult["sizes"]=styleSizes;
            styleResult["paints"]=stylePaints;
            styleResult["invalidPaints"]=invalidStylePaints;
            styleResult["hidden"]=styleHides;
            styleResult["expiredClose"]=staleClose;
            styleResult["sameRow"]=firstRow && document && document->layout()->menuBar()==firstRow;
            styleResult["sameMenu"]=document && document->systemMenu() && document->systemMenu()->actions()==actions;
            if(stock) {
                cycle["documentStyle"]=styleResult;
                cycle["noPlugin"]=!GetModuleHandleW(L"WindowChangerMdi.dll");
            }
            document=nullptr;
            report();
        });
    }
    const bool reskinMenu=qEnvironmentVariableIntValue("WC_SURVEY_MENU_SKIN")==1;
    QPointer<QAction> reskinnedClose;
    const bool movedMenu=qEnvironmentVariableIntValue("WC_SURVEY_CUSTOM_MENU")==2;
    const bool customMenu=movedMenu || qEnvironmentVariableIntValue("WC_SURVEY_CUSTOM_MENU")==1;
    // In the compact menu case only the real close command survives.
    // Require a single layout item for the lights, including in RTL.
    const int lampCount=movedMenu ? 1 : 3;
    bool onlyClose(QLayout *line) const {
        return movedMenu || (line->itemAt(1)->widget()->isHidden() && line->itemAt(2)->widget()->isHidden());
    }
    QPointer<QMdiSubWindow> customDoc;
    QPointer<QMenu> customSystem;
    QPointer<QAction> customClose,lookalike;
    int customBusiness{},customCloses{};
    bool declared{};
    void declareMenu(QObject *object) {
        auto *sub=qobject_cast<QMdiSubWindow *>(object);
        if(!sub || sub->isVisible() || !sub->mdiArea() || sub->mdiArea()->subWindowList().size()!=1 ||
           !sub->systemMenu() || sub->isWindowModified() || !QCoreApplication::arguments().contains(
              QDir::toNativeSeparators(QFileInfo(output).absolutePath()+"/profile/WindowChangerBlank.ui"),
              Qt::CaseInsensitive)) return;
        const auto items=sub->systemMenu()->actions();
        if(items.size()!=8 || !items.at(6)->isSeparator() || !items.last()->shortcuts().contains(
                QKeySequence(Qt::CTRL|Qt::Key_F4))) return;
        // The generated form keeps its actual QAction connections and
        // shortcuts. Only their owning menu and display order are changed.
        customDoc=sub;
        customSystem=new QMenu(sub);
        customClose=items.last();
        lookalike=customSystem->addAction(customClose->icon(),customClose->text());
        connect(lookalike,&QAction::triggered,this,[this]{ ++customBusiness; });
        connect(customClose,&QAction::triggered,this,[this]{ ++customCloses; });
        for(int index : {7,6,0,1,2,3,4,5}) {
            if(movedMenu && index!=7) continue;
            auto *item=items.at(index);
            item->setParent(customSystem);
            customSystem->addAction(item);
        }
        sub->setSystemMenu(customSystem);
        if(!movedMenu)
            declared=macdows::MdiTitleCommands{customClose,items.at(3),items.at(4),items.at(0)}.install(sub);
    }
    // Private-desktop fixture. Use the registered widget adapter only after
    // a stock panel already has a visible native tool window.
    const bool visibleTool=history && qEnvironmentVariableIntValue("WC_SURVEY_VISIBLE_TOOL")==1;
    bool liveTool=visibleTool && qEnvironmentVariableIntValue("WC_SURVEY_LIVE_TOOL")==1;
    bool watchingTool{}, reopenedTool{};
    const bool capTool=automatic && liveTool && qEnvironmentVariableIntValue("WC_SURVEY_CAP_TOOL")==1;
    const bool relaxTool=capTool && qEnvironmentVariableIntValue("WC_SURVEY_RELAX_TOOL")==1;
    const bool lockedTool=capTool && qEnvironmentVariableIntValue("WC_SURVEY_LOCK_TOOL")==1;
    bool relaxQueued{}, relaxed{};
    int originalBodyLimit{}, testBodyLimit{}, originalBodyMinimum{};
    RECT originalLiveFrame{};
    WId liveId{};
    Qt::WindowFlags liveFlags{};
    int nativeToolPaints{};
    bool awaitingTool{};
    bool signalDriver() {
        auto signal=OpenEventW(EVENT_MODIFY_STATE,FALSE,qEnvironmentVariable("WC_DOCK_STOP").toStdWString().c_str());
        if(!signal) return false;
        const bool sent=SetEvent(signal);
        CloseHandle(signal);
        return sent;
    }
    int toolHides{}, toolPaints{}, badToolPaints{}, oldToolPaints{};
    QPointer<QWidget> fixtureOwner, originalCenter;
    styler::AdapterContextV1 toolContext;
    void startVisibleTool() {
        cycle["pass"]=false;
        if((automatic ? !liveTool : !probe) || QApplication::activeModalWidget() || GetModuleHandleW(L"WindowChangerMdi.dll")) return report();
        for(auto *w:QApplication::topLevelWidgets()) {
            auto *frame=qobject_cast<QMainWindow *>(w);
            if(!frame || !frame->isVisible()) continue;
            if(sampleMain) return report();
            sampleMain=frame;
        }
        if(!sampleMain || !sampleMain->isEnabled()) return report();
        menu=qobject_cast<QMenuBar *>(sampleMain->menuWidget());
        originalCenter=sampleMain->centralWidget();
        if(!menu || !originalCenter || menu->actions().isEmpty()) return report();
        originalMenu=menu->actions();
        for(auto *dock:sampleMain->findChildren<QDockWidget *>(QString(),Qt::FindDirectChildrenOnly)) {
            PanelIdentity saved{dock,dock->widget(),
                dock->findChild<QAbstractButton *>("qt_dockwidget_closebutton",Qt::FindDirectChildrenOnly),
                dock->findChild<QAbstractButton *>("qt_dockwidget_floatbutton",Qt::FindDirectChildrenOnly),
                dock->toggleViewAction()};
            if(!saved.returned(sampleMain)) return report();
            originals.append(saved);
            if(!samplePanel && dock->isVisible() && !dock->testAttribute(Qt::WA_DeleteOnClose) &&
               dock->features().testFlag(QDockWidget::DockWidgetFloatable) &&
               !dock->features().testFlag(QDockWidget::DockWidgetVerticalTitleBar) &&
               saved.view->isChecked() && saved.view->isVisible() && saved.view->isCheckable()) {
                samplePanel=dock;
                sampleView=saved.view;
                sampleBody=saved.body;
                sampleArea=sampleMain->dockWidgetArea(dock);
            }
        }
        cycle["panels"]=int(originals.size());
        if(!samplePanel || sampleArea==Qt::NoDockWidgetArea) return report();
        samplePanel->setFloating(true);
        QTimer::singleShot(160,this,&Survey::attachVisibleTool);
    }
    void attachVisibleTool() {
        using namespace styler;
        if(!sampleMain || !samplePanel || !samplePanel->isFloating() || !samplePanel->isVisible() ||
           samplePanel->titleBarWidget() || !sampleView || !sampleView->isChecked()) return report();
        if(capTool && !testBodyLimit) {
            if(!sampleBody || sampleBody!=samplePanel->widget() ||
               sampleBody->width()<=samplePanel->minimumWidth()) return report();
            // Only the test process changes the original content constraint.
            // Start at the existing width, without moving or resizing the frame.
            originalBodyLimit=sampleBody->maximumWidth();
            testBodyLimit=sampleBody->width();
            if(testBodyLimit>=originalBodyLimit) return report();
            cycle["bodyClass"]=klass(sampleBody);
            cycle["originalBodyLimit"]=originalBodyLimit;
            cycle["testBodyLimit"]=testBodyLimit;
            if(relaxTool || lockedTool) {
                originalBodyMinimum=sampleBody->minimumWidth();
                cycle["bodyMinimum"]=originalBodyMinimum;
                if(originalBodyMinimum>=testBodyLimit) return report();
                sampleBody->setFixedWidth(testBodyLimit);
            } else sampleBody->setMaximumWidth(testBodyLimit);
            QTimer::singleShot(120,this,&Survey::attachVisibleTool);
            return;
        }
        if(capTool) {
            cycle["nativeWidth"]=samplePanel->width();
            cycle["nativeMaximum"]=samplePanel->maximumWidth();
            if(samplePanel->maximumWidth()!=testBodyLimit || samplePanel->width()!=testBodyLimit) return report();
        }
        const auto win=samplePanel->internalWinId();
        const auto flags=samplePanel->windowFlags();
        if(!win || (GetWindowLongPtrW(reinterpret_cast<HWND>(win),GWL_STYLE)&WS_CAPTION)!=WS_CAPTION) return report();
        if(automatic) {
            toolContext.window=reinterpret_cast<HWND>(sampleMain->internalWinId());
            cycle["nativePaints"]=nativeToolPaints;
            if(!nativeToolPaints || !toolContext.window || GetPropW(toolContext.window,OwnerProperty) ||
               GetPropW(toolContext.window,AdapterProperty) ||
               !GetWindowRect(reinterpret_cast<HWND>(win),&originalLiveFrame)) return report();
            liveFlags=flags;
            liveId=win;
            watchingTool=awaitingTool=true;
            if(!signalDriver()) return report();
            QTimer::singleShot(8500,this,[this] {
                if(awaitingTool) { cycle["discoveryTimeout"]=true; report(); }
            });
            return;
        }
        auto library=GetModuleHandleW(qEnvironmentVariable("WC_SURVEY_ADAPTER").toStdWString().c_str());
        auto attach=library ? reinterpret_cast<AdapterAttachV1>(GetProcAddress(library,"MacdowsTitleLayoutAttachV1")) : nullptr;
        fixtureOwner=new QWidget;
        auto &ctx=toolContext;
        ctx.window=reinterpret_cast<HWND>(sampleMain->internalWinId());
        ctx.owner=reinterpret_cast<HWND>(fixtureOwner->winId());
        ctx.adapterId=QT_VERSION_MAJOR==6 ? Qt6WidgetsAdapter : Qt5WidgetsAdapter;
        if(!attach || !ctx.window || GetPropW(ctx.window,OwnerProperty) || GetPropW(ctx.window,AdapterProperty) ||
           !SetPropW(ctx.owner,HostParentProperty,ctx.owner) || !SetPropW(ctx.owner,AutomaticDialogsProperty,ctx.owner) ||
           probe(&ctx)!=ERROR_SUCCESS || !SetPropW(ctx.window,AdapterProperty,reinterpret_cast<HANDLE>(ctx.adapterId)))
            return finishVisibleTool();
        watchingTool=true;
        liveId=win;
        GetWindowRect(reinterpret_cast<HWND>(win),&originalLiveFrame);
        cycle["maxHeight"]=samplePanel->maximumHeight();
        cycle["maxWidth"]=samplePanel->maximumWidth();
        reopenedTool=true;
        cycle["attach"]=int(attach(&ctx));
        liveTool=liveTool || (samplePanel && samplePanel->titleBarWidget());
        if(!liveTool) {
            reopenedTool=false;
            toolPaints=badToolPaints=oldToolPaints=0;
        }
        checkVisibleTool(win,flags);
    }
    void relaxVisibleTool() {
        DWORD pid{};
        RECT frame{};
        const auto w=reinterpret_cast<HWND>(liveId);
        const bool adapted = samplePanel && stockPanel(samplePanel) && !(GetWindowLongW(w,GWL_STYLE)&WS_DLGFRAME);
        cycle["attachedWhileFixed"]=adapted;
        cycle["fixedBeforeChange"]=samplePanel && sampleBody && sampleView && sampleView->isChecked() &&
            samplePanel->widget()==sampleBody && samplePanel->isVisible() && samplePanel->isFloating() &&
            !toolHides && samplePanel->internalWinId()==liveId && samplePanel->windowFlags()==liveFlags &&
            samplePanel->minimumWidth()==testBodyLimit &&
            samplePanel->maximumWidth()==testBodyLimit && sampleBody->minimumWidth()==testBodyLimit &&
            sampleBody->maximumWidth()==testBodyLimit && (adapted || (!samplePanel->titleBarWidget() &&
            (GetWindowLongW(w,GWL_STYLE)&WS_CAPTION)==WS_CAPTION)) &&
            GetWindowRect(w,&frame) && EqualRect(&frame,&originalLiveFrame) && managedPanelHost(toolContext.window,pid);
        if(!cycle["fixedBeforeChange"].toBool()) return report();
        // Let the original layout deliver the constraint change without a
        // synthetic repaint, refresh command, title change or visibility cycle.
        relaxed=true;
        sampleBody->setMinimumWidth(originalBodyMinimum);
        // The first managed paint can precede the peer's notification.
        // Lowering a size limit alone need not cause a second paint.
        if (awaitingTool && adapted && toolPaints) {
            awaitingTool=false;
            checkVisibleTool(liveId,liveFlags);
        }
    }
    void checkVisibleTool(WId win,Qt::WindowFlags flags) {
        using namespace styler;
        QTimer::singleShot(140,this,[this,win,flags] {
            if(automatic) {
                DWORD pid{};
                toolContext.owner=static_cast<HWND>(GetPropW(toolContext.window,OwnerProperty));
                if(!managedPanelHost(toolContext.window,pid)) return report();
                controller=OpenProcess(SYNCHRONIZE,FALSE,pid);
                if(!controller) return report();
            }
            if(liveTool) {
                RECT frame{};
                const auto w=reinterpret_cast<HWND>(win);
                TITLEBARINFO state{sizeof(TITLEBARINFO)};
                auto style=GetWindowLongW(w,GWL_STYLE);
                cycle["sameFrame"]=GetWindowRect(w,&frame) && EqualRect(&frame,&originalLiveFrame);
                cycle["nativeRetired"]=!(style&WS_DLGFRAME) && (style&WS_THICKFRAME) && (style&WS_SYSMENU) &&
                    GetTitleBarInfo(w,&state) && (state.rgstate[0]&STATE_SYSTEM_INVISIBLE);
                cycle["live"]=(automatic || cycle["attach"].toInt()==0) && cycle["sameFrame"].toBool() &&
                    cycle["nativeRetired"].toBool() && samplePanel && samplePanel->internalWinId()==win &&
                    samplePanel->windowFlags()==flags && samplePanel->isVisible() && stockPanel(samplePanel) &&
                    sampleView && sampleView->isChecked() && !toolHides && samplePanel->widget()==sampleBody &&
                    (automatic ? QtMainFrameReady(toolContext.window) : IsOriginalTitlePending(toolContext.window)) &&
                    GetPropW(toolContext.window,OwnerProperty)==toolContext.owner;
                if(capTool && sampleBody && samplePanel) {
                    if(relaxTool) cycle["relaxedInPlace"]=relaxed && sampleBody->minimumWidth()==originalBodyMinimum &&
                        samplePanel->minimumWidth()<samplePanel->width();
                    if(lockedTool) cycle["fixedMounted"]=sampleBody->width()==testBodyLimit &&
                        sampleBody->minimumWidth()==testBodyLimit && samplePanel->minimumWidth()==testBodyLimit &&
                        samplePanel->maximumWidth()==testBodyLimit && samplePanel->titleBarWidget() &&
                        !samplePanel->titleBarWidget()->geometry().intersects(sampleBody->geometry());
                    cycle["mountedWidth"]=sampleBody->width();
                    cycle["mountedMaximum"]=samplePanel->maximumWidth();
                    cycle["capKept"]=sampleBody->maximumWidth()==testBodyLimit &&
                        sampleBody->width()<=testBodyLimit && samplePanel->rect().contains(sampleBody->geometry()) &&
                        samplePanel->layout()->sizeConstraint()==QLayout::SetMinAndMaxSize;
                }
                if(automatic) return measureIdle();
                return finishVisibleTool();
            }
            cycle["preserved"]=samplePanel && samplePanel->internalWinId()==win && samplePanel->windowFlags()==flags &&
                samplePanel->isVisible() && !samplePanel->titleBarWidget() && sampleView && sampleView->isChecked() &&
                !toolHides && samplePanel->widget()==sampleBody &&
                (automatic ? QtMainFrameReady(toolContext.window) : IsOriginalTitlePending(toolContext.window)) &&
                GetPropW(toolContext.window,OwnerProperty)==toolContext.owner;
            if(!cycle["preserved"].toBool() || cycle["attach"].toInt()!=0) return finishVisibleTool();
            sampleView->trigger();
            QTimer::singleShot(140,this,[this] {
                cycle["acquiredHidden"]=samplePanel && samplePanel->isHidden() && samplePanel->isFloating() &&
                    samplePanel->titleBarWidget() && sampleView && !sampleView->isChecked() && toolHides==1;
                if(!cycle["acquiredHidden"].toBool()) return finishVisibleTool();
                reopenedTool=true;
                sampleView->trigger();
                QTimer::singleShot(180,this,&Survey::finishVisibleTool);
            });
        });
    }
    void finishVisibleTool() {
        using namespace styler;
        watchingTool=false;
        cycle["paints"]=toolPaints;
        cycle["badPaints"]=badToolPaints;
        cycle["oldPaints"]=oldToolPaints;
        cycle["hides"]=toolHides;
        const auto win=samplePanel ? samplePanel->internalWinId() : WId{};
        const auto flags=GetWindowLongPtrW(reinterpret_cast<HWND>(win),GWL_STYLE);
        cycle[liveTool ? "paintedInPlace" : "reopened"]=reopenedTool && toolPaints>0 && !badToolPaints &&
            !oldToolPaints && toolHides==(liveTool ? 0 : 1) &&
            samplePanel && samplePanel->isFloating() && stockPanel(samplePanel) && samplePanel->widget()==sampleBody &&
            sampleView && sampleView->isChecked() && (flags&WS_CAPTION)!=WS_CAPTION && (flags&WS_SYSMENU);
        if(liveTool) {
            watchingTool=true;
            reopenedTool=false;
        }
        const auto &ctx=toolContext;
        if(automatic) {
            auto *ended=new QWinEventNotifier(controller,this);
            connect(ended,&QWinEventNotifier::activated,this,[this,ended,win] {
                ended->setEnabled(false);
                const auto hwnd=toolContext.window;
                cycle["released"]=IsWindow(hwnd) && !GetPropW(hwnd,styler::OwnerProperty) &&
                    !GetPropW(hwnd,styler::AdapterProperty) && !GetPropW(hwnd,styler::OwnerLeaseProperty) &&
                    !GetPropW(hwnd,styler::chrome::OriginalTitleProperty);
                restoredVisibleTool(win);
            });
            if(!signalDriver()) report();
            return;
        }
        cycle["released"]=GetPropW(ctx.window,OwnerProperty)==ctx.owner &&
            SendMessageW(ctx.window,DetachMessage(),reinterpret_cast<WPARAM>(ctx.owner),0)==Acknowledged &&
            !GetPropW(ctx.window,OwnerProperty) && !GetPropW(ctx.window,AdapterProperty);
        delete fixtureOwner.data();
        restoredVisibleTool(win);
    }
    void restoredVisibleTool(WId win) {
        QTimer::singleShot(140,this,[this,win] {
            watchingTool=false;
            if(liveTool) {
                RECT rect{};
                cycle["restoredInPlace"]=win==liveId && !toolHides &&
                    GetWindowRect(reinterpret_cast<HWND>(win),&rect) && EqualRect(&rect,&originalLiveFrame);
            }
            cycle["originalTool"]=samplePanel && samplePanel->isVisible() && !samplePanel->titleBarWidget() &&
                samplePanel->internalWinId()==win && (GetWindowLongPtrW(reinterpret_cast<HWND>(win),GWL_STYLE)&WS_CAPTION)==WS_CAPTION;
            if(capTool && sampleBody && samplePanel) {
                cycle["returnedWidth"]=sampleBody->width();
                cycle["returnedMaximum"]=samplePanel->maximumWidth();
                cycle["capReturned"]=sampleBody->width()==testBodyLimit && sampleBody->maximumWidth()==testBodyLimit &&
                    samplePanel->maximumWidth()==testBodyLimit && samplePanel->widget()==sampleBody;
                if(relaxTool) cycle["minimumReturned"]=sampleBody->minimumWidth()==originalBodyMinimum &&
                    samplePanel->minimumWidth()<samplePanel->width();
                if(lockedTool) {
                    cycle["fixedReturned"]=sampleBody->minimumWidth()==testBodyLimit &&
                        samplePanel->minimumWidth()==testBodyLimit && samplePanel->style()==QApplication::style() &&
                        !samplePanel->testAttribute(Qt::WA_SetStyle);
                    sampleBody->setMinimumWidth(originalBodyMinimum);
                }
                sampleBody->setMaximumWidth(originalBodyLimit);
            }
            if(samplePanel && samplePanel->isFloating()) samplePanel->setFloating(false);
            QTimer::singleShot(140,this,[this] {
                int restored=0;
                for(const auto &item:originals) if(item.returned(sampleMain)) ++restored;
                cycle["returned"]=restored;
                cycle["menus"]=int(originalMenu.size());
                const bool painted=liveTool ? cycle["live"].toBool() && cycle["paintedInPlace"].toBool() &&
                    cycle["restoredInPlace"].toBool() : cycle["reopened"].toBool();
                cycle["pass"]=painted && cycle["released"].toBool() &&
                    (!relaxTool || (cycle["fixedBeforeChange"].toBool() && cycle["relaxedInPlace"].toBool() &&
                                    cycle["minimumReturned"].toBool())) &&
                    (!lockedTool || (cycle["fixedMounted"].toBool() && cycle["fixedReturned"].toBool())) &&
                    (!capTool || (cycle["capKept"].toBool() && cycle["capReturned"].toBool() &&
                                  sampleBody && sampleBody->maximumWidth()==originalBodyLimit)) &&
                    cycle["originalTool"].toBool() && restored==originals.size() && menu && menu->actions()==originalMenu &&
                    samplePanel && sampleMain && sampleMain->dockWidgetArea(samplePanel)==sampleArea &&
                    sampleMain->centralWidget()==originalCenter && sampleMain->menuWidget()==menu;
                report();
            });
        });
    }
    QJsonArray frameEvents;
    QHash<HWND,bool> firstMain;
    bool eventFilter(QObject *object,QEvent *event) override {
        if (titleFramesOnly && viewerRoot && object==viewerRoot && event->type()==QEvent::WindowActivate)
            viewerActivated=true;
        if(exerciseViewer && event->type()==QEvent::Show && !viewerTried && !event->spontaneous()) {
            auto *w=qobject_cast<QWidget *>(object);
            if(w && w->isWindow() && w->windowType()==Qt::Window && w->layout() && w->layout()->count()==2) {
                auto *part=w->layout()->itemAt(0)->widget();
                if(part && klass(part).endsWith("TitleBar")) {
                    if (titleFramesOnly) w->setAttribute(Qt::WA_ShowWithoutActivating);
                    viewerTried=true;
                    viewerRoot=w;
                    viewerBar=part;
                    viewerBody=w->layout()->itemAt(1)->widget();
                    if(automatic || titlePlugin || stockFrames) {
                        toolContext.window=reinterpret_cast<HWND>(w->internalWinId());
                        viewerInitialStyle=GetWindowLongPtrW(toolContext.window,GWL_STYLE);
                        if(titlePlugin) cycle["observedBeforePlugin"]=!GetPropW(toolContext.window,styler::OwnerProperty) &&
                            (viewerInitialStyle&WS_CAPTION)==WS_CAPTION;
                    }
                    else viewerAttached=takeViewer();
                }
            }
        }
        if(!automatic && !titlePlugin && !stockFrames && viewerRoot && object==viewerRoot && !viewerAttached && !viewerDone && !painted.contains(viewerRoot) &&
           (event->type()==QEvent::ShowToParent || event->type()==QEvent::UpdateRequest) && viewerAttempts.size()<3)
            viewerAttached=takeViewer();
        if(exerciseViewer && viewerBar && object==viewerBar && !viewerDone && !viewerPaints && event->type()==QEvent::Paint) {
            cycle["firstTitle"]=validViewer();
#ifdef SURVEY_VIEWER_STREAM
            if(!viewerStream && qEnvironmentVariableIntValue("WC_SURVEY_VIEWER_STREAM")==1) {
                viewerStream=std::make_unique<ViewerStream>();
                // A hidden or not-yet-composited HWND can be refused by WGC.
                // Observe a subsequent paint separately from the first Qt paint.
                const auto begin=[this] {
                    if(!viewerBar || !viewerRoot || viewerDone) return;
                    cycle["visibleAtStreamStart"]=bool(IsWindowVisible(toolContext.window));
                    cycle["paintsBeforeStream"]=viewerPaints;
                    viewerStream->start(toolContext.window,viewerBar);
                    if (!titleFramesOnly) viewerBar->update();
                };
                // No command, focus, size, theme, or window state changes in this mode.
                if (titleFramesOnly) {
                    begin();
#ifdef SURVEY_SAMPLE_ONLY
                    // One test-only invalidation after startup. No repeated timer,
                    // input, command, style change or application state change.
                    QTimer::singleShot(210,this,[this] {
                        if (!viewerBar || viewerDone || !viewerStream || viewerStream->failed) return;
                        viewerStream->drain();
                        cycle["framesBeforeUpdate"]=viewerStream->frames.size();
                        cycle["paintsBeforeUpdate"]=viewerPaints;
                        viewerBar->update();
                    });
#endif
                } else QTimer::singleShot(120,this,begin);
            }
#endif
            if(automatic || titlePlugin || stockFrames) viewerAttached=true; // Observe without invoking the adapter.
        }
        if(viewerAttached && viewerBar && event->type()==QEvent::Paint) {
            if(object==viewerBar) {
                ++viewerPaints;
                if(!validViewer()) {
                    ++badViewerPaints;
                    if(qEnvironmentVariableIntValue("WC_SURVEY_REFRESH_LIGHTS")==1) {
                        auto detail=cycle["refreshPaintErrors"].toArray();
                        QJsonObject record{{"paint",viewerPaints},{"phase",cycle["refresh"].toObject()}};
                        QJsonArray keys;
                        for(int i=0;i<3;++i) {
                            auto *key=viewerLight(i);
                            if(!key) continue;
                            keys.append(QJsonArray{i,key->isVisible(),key->isEnabled(),key->x(),key->width(),
                                viewerRoot->childAt(key->mapTo(viewerRoot,key->rect().center()))==key});
                        }
                        record["keys"]=keys;
                        detail.append(record);
                        cycle["refreshPaintErrors"]=detail;
                    }
                }
            } else if(object->parent()==viewerBar && qobject_cast<QAbstractButton *>(object))
                ++originalPaints;
        }
        if(relaxTool && awaitingTool && !relaxQueued && event->type()==QEvent::Paint) {
            auto *peer=qobject_cast<QDockWidget *>(object);
            if(peer && peer!=samplePanel && peer->parentWidget()==sampleMain && stockPanel(peer) &&
               GetPropW(toolContext.window,styler::OwnerProperty)) {
                relaxQueued=true;
                QTimer::singleShot(0,this,&Survey::relaxVisibleTool);
            }
        }
        if(automatic && visibleTool && object==samplePanel && event->type()==QEvent::Paint && samplePanel &&
           samplePanel->isFloating()) {
            if(!watchingTool && !liveId && !samplePanel->titleBarWidget()) ++nativeToolPaints;
            if(awaitingTool && relaxTool && !relaxed && stockPanel(samplePanel)) reopenedTool=true;
            if(awaitingTool && (!relaxTool || relaxed) &&
               (samplePanel->titleBarWidget() || GetPropW(toolContext.window,styler::OwnerProperty))) {
                awaitingTool=false;
                reopenedTool=true;
                checkVisibleTool(liveId,liveFlags);
            }
        }
        if(watchingTool && samplePanel) {
            if(object==samplePanel && event->type()==QEvent::Hide) ++toolHides;
            if(reopenedTool && event->type()==QEvent::Paint) {
                if(object==samplePanel) {
                    ++toolPaints;
                    if(!stockPanel(samplePanel)) ++badToolPaints;
                } else if(object->parent()==samplePanel && object->objectName()=="qt_dockwidget_closebutton") ++oldToolPaints;
            }
        }
        if(!idleSurfaces.isEmpty() && idleSurfaces.contains(object)) {
            if(event->type()==QEvent::Paint) ++idlePaints;
            if(event->type()==QEvent::LayoutRequest) ++idleLayouts;
        }
        if((automatic || history) && frameEvents.size()<18 && (event->type()==QEvent::Polish || event->type()==QEvent::Show ||
           event->type()==QEvent::WinIdChange || event->type()==QEvent::Paint || event->type()==QEvent::WindowTitleChange)) {
            auto *frame=qobject_cast<QMainWindow *>(object);
            if(frame && frame->isWindow()) {
                auto hwnd=reinterpret_cast<HWND>(frame->internalWinId());
                wchar_t cls[128]{};
                if(hwnd) GetClassNameW(hwnd,cls,128);
                auto *area=qobject_cast<QMdiArea *>(frame->centralWidget());
                QJsonArray record{int(event->type()),klass(frame),int(frame->windowType()),
                    QString::fromWCharArray(cls),klass(frame->centralWidget()),klass(frame->menuWidget()),
                    bool(area && area->parentWidget()==frame),bool(hwnd && GetPropW(hwnd,styler::RequestProperty)),
                    bool(hwnd && GetPropW(hwnd,styler::OwnerProperty)),bool(GetModuleHandleW(L"WindowChangerMdi.dll"))};
                if(history) {
                    auto *bar=qobject_cast<QMenuBar *>(frame->menuWidget());
                    auto *tabs=qobject_cast<QTabWidget *>(frame->centralWidget());
                    record.append(bar && !bar->isHidden() && bar->parentWidget()==frame ? int(bar->actions().size()) : -1);
                    record.append(tabs ? tabs->count() : -1);
                }
                if (automatic && event->type()==QEvent::Paint && hwnd && !firstMain.contains(hwnd))
                    firstMain.insert(hwnd,QtMainFrameReady(hwnd));
                frameEvents.append(record);
            }
        }
        if(customMenu && !customDoc && event->type()==QEvent::Polish)
            declareMenu(object);
        if(docStyle && !styled && event->type()==QEvent::Polish) {
            auto *sub=qobject_cast<QMdiSubWindow *>(object);
            if(sub && !sub->isVisible() && sub->systemMenu() && !sub->testAttribute(Qt::WA_SetStyle) &&
               QCoreApplication::arguments().contains(QDir::toNativeSeparators(
                   QFileInfo(output).absolutePath()+"/profile/WindowChangerBlank.ui"),Qt::CaseInsensitive)) {
                styled=sub;
                // An explicit widget style can opt out of application changes.
                // Observe the real inherited style for the global rule.
                if(applicationProxy) {
                    if(sub->style()!=firstStyle || firstStyle!=qApp->style()) firstStyle=nullptr;
                } else if(sheetScope==3) {
                    styleResultInherited=sub->style()==qApp->style() && qApp->styleSheet().isEmpty() &&
                        sub->styleSheet().isEmpty() && sub->mdiArea() && sub->mdiArea()->styleSheet().isEmpty();
                    if(styleResultInherited) firstStyle=qApp->style();
                } else {
                    firstStyle=QStyleFactory::create("Fusion");
                    if(firstStyle && proxyStyle) firstStyle=new QProxyStyle(firstStyle);
                    if(firstStyle && proxyDepth==2) firstStyle=new QProxyStyle(firstStyle);
                    if(firstStyle) {
                        firstStyle->setParent(sub);
                        sub->setStyle(firstStyle);
                    }
                }
            }
        }
        if(switchingStyle && document && object==document->widget() && event->type()==QEvent::Resize)
            styleSizes.append(bodyShape());
        if(switchingStyle && (object==styled || object==firstRow)) {
            if(event->type()==QEvent::Hide) ++styleHides;
            if(event->type()==QEvent::Paint) {
                ++stylePaints;
                auto snap=checkDocument();
                if(docStyle==1 && (!snap["disabled"].toBool() || !snap["hit"].toBool() ||
                   !snap["frame"].toBool() || !secondStyle(false))) ++invalidStylePaints;
            }
        }
        if(reskinMenu && !reskinnedClose && event->type()==QEvent::Polish) {
            auto *doc=qobject_cast<QMdiSubWindow *>(object);
            auto *sys=doc && !doc->isVisible() ? doc->systemMenu() : nullptr;
            if(sys && sys->actions().size()==8 && !sys->actions().last()->icon().isNull()) {
                reskinnedClose=sys->actions().last();
                reskinnedClose->setIcon(QIcon());
            }
        }
        if(observeDocks && (initialSkin || (initialFloat && docks.isEmpty()))) startupPanel(object,event->type());
        if(changingWindow) {
            if(object==changingWindow && event->type()==QEvent::WindowStateChange) ++stateChanges;
            if((object==sampleTitle || object==samplePanel) && event->type()==QEvent::Hide) ++stateHides;
            if(object==sampleTitle && event->type()==QEvent::Paint) {
                ++statePaints;
                if(!samePanel()) ++stateInvalid;
            }
        }
        if(checkingTabs && object==sampleTitle) {
            if(event->type()==QEvent::Hide) ++tabHides;
            if(event->type()==QEvent::Paint) {
                ++tabPaints;
                if(!samePanel()) ++tabInvalid;
            }
        }
        if(addingAction && (object==sampleTitle || object==samplePanel)) {
            if(event->type()==QEvent::Hide) ++hiddenOnInsert;
            if(event->type()==QEvent::Paint && object==sampleTitle) {
                ++actionPaints;
                if(!samePanel()) ++badActionPaints;
            }
        }
        if(rotating && (object==sampleTitle || object==samplePanel)) {
            if(event->type()==QEvent::Hide) ++rotationHides;
            if(event->type()==QEvent::Paint && object==sampleTitle) {
                ++rotationPaints;
                if(!samePanel()) ++badRotationPaints;
            }
        }
        if(preview && event->type()==QEvent::Paint && qobject_cast<QMdiSubWindow *>(object)) {
            if(++previewPaints[object]==1 && automatic && object==document)
                cycle["previewFirst"]=inspectPreview();
            if(tracingFloat && object==document &&
               !(transferMax && document->isMaximized() && document->window()==sampleMain)) {
                ++previewFloatPaints;
                auto state=inspectPreview();
                if(!state["pass"].toBool() && !badFloatPaints++) cycle["firstFailedPaint"]=state;
            }
        }
        if((observeDocks || (automatic && history)) && event->type()==QEvent::Paint) {
            if(auto *dock=qobject_cast<QDockWidget *>(object)) {
                if(visitGroup && qobject_cast<QMainWindow *>(dock->parentWidget())) {
                    ++visitPaints[dock];
                    if(!stockPanel(dock)) ++badDockPaints;
                }
                if(dock==hiddenPanel.panel) {
                    ++latePaints;
                    if(!stockPanel(dock)) ++badLatePaints;
                }
                if(!firstPanel.contains(dock) && dock->features().testFlag(QDockWidget::DockWidgetClosable) &&
                   !dock->features().testFlag(QDockWidget::DockWidgetVerticalTitleBar) &&
                   qobject_cast<QMainWindow *>(dock->parentWidget())) firstPanel.insert(dock,stockPanel(dock));
            } else if (object->inherits("QDockWidgetTitleButton") &&
                       object->objectName()=="qt_dockwidget_closebutton") ++oldPaints;
        }
        if (changes.size()<40 && (event->type()==QEvent::Resize || event->type()==QEvent::ModifiedChange ||
            event->type()==QEvent::StyleChange || event->type()==QEvent::Paint)) {
            auto *w=qobject_cast<QWidget *>(object);
            auto *parent=w ? qobject_cast<QMdiSubWindow *>(w->parentWidget()) : nullptr;
            if (w && (qobject_cast<QMdiSubWindow *>(w) || (parent && parent->widget()==w)))
                changes.append(QJsonArray{klass(w),int(event->type()),w->width(),w->height(),w->isWindowModified(),
                    bool(w->layout() && w->layout()->menuBar())});
        }
        if (checking && event->type()==QEvent::Paint && document && menu) {
            if (object==document->maximizedButtonsWidget()) originalPaint=true;
            auto *part=qobject_cast<QAbstractButton *>(object);
            if (part && part->parentWidget()==menu->cornerWidget(Qt::TopLeftCorner)) lightPaint=true;
        }
        if (event->type()==QEvent::Paint) {
            auto *w=qobject_cast<QWidget *>(object);
            if (w && w->isWindow() && !painted.contains(w)) painted.append(w);
        }
        return false;
    }
    // Inspect only a fresh host-driven instance with a generated local image.
    // Window and widget coordinates are assertions, never placement inputs.
    const bool viewer=qEnvironmentVariableIntValue("WC_SURVEY_VIEWER")==1;
    const bool exerciseViewer=viewer && qEnvironmentVariableIntValue("WC_SURVEY_EXERCISE_VIEWER")==1;
    const bool titleFramesOnly=exerciseViewer && qEnvironmentVariableIntValue("WC_SURVEY_TITLE_FRAMES_ONLY")==1;
    bool viewerActivated{};
    QPointer<QWidget> viewerRoot,viewerBar,viewerBody;
    bool viewerTried{},viewerAttached{},viewerDone{};
    int viewerPaints{},badViewerPaints{},originalPaints{};
    LONG_PTR viewerInitialStyle{};
    QJsonArray viewerAttempts;
    bool takeViewer() {
        using namespace styler;
        auto library=GetModuleHandleW(qEnvironmentVariable("WC_SURVEY_ADAPTER").toStdWString().c_str());
        auto attach=library ? reinterpret_cast<AdapterAttachV1>(GetProcAddress(library,"MacdowsTitleLayoutAttachV1")) : nullptr;
        if(!fixtureOwner) fixtureOwner=new QWidget;
        auto &ctx=toolContext;
        ctx.window=reinterpret_cast<HWND>(viewerRoot->internalWinId());
        ctx.owner=reinterpret_cast<HWND>(fixtureOwner->winId());
        ctx.adapterId=QT_VERSION_MAJOR==6 ? Qt6WidgetsAdapter : Qt5WidgetsAdapter;
        if(!attach || !probe || !ctx.window || GetPropW(ctx.window,OwnerProperty) || GetPropW(ctx.window,AdapterProperty))
            return false;
        const auto supported=probe(&ctx);
        if(!viewerDone || !cycle.contains("normal")) {
            viewerInitialStyle=GetWindowLongPtrW(ctx.window,GWL_STYLE);
            WINDOWINFO original{sizeof(original)};
            GetWindowInfo(ctx.window,&original);
            viewerAttempts.append(QJsonObject{{"probe",int(supported)},
                {"style",QString::number(quint32(viewerInitialStyle),16)},
                {"client",bool(EqualRect(&original.rcClient,&original.rcWindow))},
                {"visible",bool(IsWindowVisible(ctx.window))}});
            cycle["attempts"]=viewerAttempts;
        }
        cycle["probe"]=int(supported);
        if(supported!=ERROR_SUCCESS || !SetPropW(ctx.window,AdapterProperty,reinterpret_cast<HANDLE>(ctx.adapterId))) return false;
        const auto result=attach(&ctx);
        cycle["attach"]=int(result);
        return !result && GetPropW(ctx.window,OwnerProperty)==ctx.owner;
    }
    QAbstractButton *viewerLight(int slot) {
        auto *row=viewerBar ? viewerBar->layout() : nullptr;
        auto *strip=row && row->count()==1 ? row->itemAt(0)->widget() : nullptr;
        auto *group=strip ? strip->layout() : nullptr;
        return group && group->count()==3 ? qobject_cast<QAbstractButton *>(group->itemAt(slot)->widget()) : nullptr;
    }
    bool validViewer() {
        if(!viewerRoot || !viewerBody || !viewerBar || !viewerRoot->layout() ||
           viewerRoot->layout()->count()!=2 || viewerRoot->layout()->itemAt(0)->widget()!=viewerBar ||
           viewerRoot->layout()->itemAt(1)->widget()!=viewerBody ||
           reinterpret_cast<HWND>(viewerRoot->internalWinId())!=toolContext.window) return false;
        if (stockFrames) {
            const auto hwnd=toolContext.window;
            const auto keys=viewerBar->findChildren<QAbstractButton *>(QString(),Qt::FindDirectChildrenOnly);
            return hwnd && !probe && !GetModuleHandleW(L"WindowChangerMdi.dll") &&
                !GetPropW(hwnd,styler::OwnerProperty) && !GetPropW(hwnd,styler::AdapterProperty) &&
                !viewerLight(0) && keys.size()==3 &&
                std::all_of(keys.cbegin(),keys.cend(),[](const auto *key) { return key->isVisible() && key->isEnabled(); });
        }
        auto *red=viewerLight(0);
        if(!red || red->mapTo(viewerRoot,QPoint()).x()!=8) return false;
        for(int i=0;i<3;++i) {
            auto *key=viewerLight(i);
            if(!key || !key->isVisible() || !key->isEnabled() ||
               viewerRoot->childAt(key->mapTo(viewerRoot,key->rect().center()))!=key) return false;
        }
        const auto keys=viewerBar->findChildren<QAbstractButton *>(QString(),Qt::FindDirectChildrenOnly);
        if(keys.size()!=3) return false;
        for(auto *key:keys) if(!key->isHidden() || key->isEnabled()) return false;
        return true;
    }
    QJsonObject viewerCheck() {
        auto hwnd=toolContext.window;
        QJsonObject info{{"valid",validViewer()},{"max",bool(IsZoomed(hwnd))},{"min",bool(IsIconic(hwnd))},
            {"style",QString::number(quint32(GetWindowLongPtrW(hwnd,GWL_STYLE)),16)}};
        if(!viewerRoot || !viewerBar) return info;
        auto snapshot=viewerState(viewerRoot,viewerBar);
        for(auto key:{"frameGaps","bar","root","systemHits","barHit"}) info[key]=snapshot[key];
        TITLEBARINFO title{sizeof(title)};
        info["systemTitle"]=bool(GetTitleBarInfo(hwnd,&title) && !(title.rgstate[0]&STATE_SYSTEM_INVISIBLE));
        IAccessible *obj{};
        if(SUCCEEDED(AccessibleObjectFromWindow(hwnd,OBJID_TITLEBAR,IID_IAccessible,reinterpret_cast<void **>(&obj))) && obj) {
            long count{};
            obj->get_accChildCount(&count);
            info["msaaChildren"]=int(count);
            QJsonArray active;
            for(int i:{2,3,5}) {
                VARIANT child{},state{};
                child.vt=VT_I4;
                child.lVal=i;
                if(SUCCEEDED(obj->get_accState(child,&state)) && state.vt==VT_I4 &&
                   !(state.lVal&(STATE_SYSTEM_UNAVAILABLE|STATE_SYSTEM_INVISIBLE|STATE_SYSTEM_OFFSCREEN))) active.append(i);
                VariantClear(&state);
            }
            info["msaaActive"]=active;
            if(!titleFramesOnly && viewerAttached && active.isEmpty() && !cycle.contains("normal")) {
                VARIANT key{};
                key.vt=VT_I4;
                key.lVal=3;
                info["msaaMaxResult"]=int(obj->accDoDefaultAction(key));
            }
            obj->Release();
        }
        return info;
    }
#ifdef SURVEY_VIEWER_STREAM
    std::unique_ptr<ViewerStream> viewerStream;
#endif
    void controllerViewer() {
        using namespace styler;

        const auto hwnd=toolContext.window;
        auto owner=static_cast<HWND>(GetPropW(hwnd,OwnerProperty));
        auto host=owner ? static_cast<HWND>(GetPropW(owner,HostParentProperty)) : nullptr;
        DWORD pid{};
        if(host) GetWindowThreadProcessId(host,&pid);
        const auto expected=DWORD(qEnvironmentVariableIntValue("WC_DOCK_PID"));
        const auto module=qEnvironmentVariable("WC_TEST_WIDGET_MODULE");
        cycle["loaded"]=!module.isEmpty() && GetModuleHandleW(module.toStdWString().c_str());
        cycle["timing"]=int(quintptr(GetPropW(hwnd,AttachTimingProperty)));
        cycle["owner"]=bool(pid && pid==expected && pid!=GetCurrentProcessId());
        cycle["adapter"]=int(quintptr(GetPropW(hwnd,AdapterProperty)));
        cycle["normal"]=viewerCheck();
        cycle["paints"]=viewerPaints;
        cycle["badPaints"]=badViewerPaints;
        cycle["originalPaints"]=originalPaints;
        viewerAttached=false;
        if(!expected || !(controller=OpenProcess(SYNCHRONIZE,FALSE,expected))) return report();
        auto *ended=new QWinEventNotifier(controller,this);
        connect(ended,&QWinEventNotifier::activated,this,[this,hwnd,ended] {
            ended->setEnabled(false);
            QTimer::singleShot(170,this,[this,hwnd] {
                if(!viewerRoot || !viewerBar || !viewerBody) return report();
                cycle["detached"]=viewerCheck();
                const auto keys=viewerBar->findChildren<QAbstractButton *>(QString(),Qt::FindDirectChildrenOnly);
                bool returned=!viewerBar->layout() && keys.size()==3 && !GetPropW(hwnd,OwnerProperty) &&
                    !GetPropW(hwnd,AdapterProperty) && !GetPropW(hwnd,InlineProperty) &&
                    (GetWindowLongW(hwnd,GWL_STYLE)&WS_CAPTION)==WS_CAPTION;
                for(auto *key:keys) returned &= key->isVisible() && key->isEnabled();
                cycle["returned"]=returned;
                cycle["pass"]=returned && cycle["owner"].toBool() && cycle["loaded"].toBool() &&
                    cycle["firstTitle"].toBool() && cycle["normal"].toObject()["valid"].toBool() &&
                    viewerPaints && !badViewerPaints && !originalPaints;
                report();
            });
        });
        auto stop=OpenEventW(EVENT_MODIFY_STATE,FALSE,qEnvironmentVariable("WC_DOCK_STOP").toStdWString().c_str());
        if(!stop) return report();
        const bool sent=SetEvent(stop);
        CloseHandle(stop);
        if(!sent) report();
    }
    void exerciseViewerTitle() {
#ifdef SURVEY_VIEWER_STREAM
        if(viewerStream) {
            cycle["paintsBeforeReference"]=viewerPaints;
            cycle["composition"]=viewerStream->finish(viewerBar);
        }
#endif
        if (titleFramesOnly) {
            const auto hwnd=toolContext.window;
            cycle["framesOnly"]=true;
            cycle["stockFrames"]=stockFrames;
            cycle["activationGuard"]=activationGuard!=nullptr;
            cycle["activated"]=viewerActivated || (hwnd && GetForegroundWindow()==hwnd);
            cycle["paints"]=viewerPaints;
            cycle["badPaints"]=badViewerPaints;
            cycle["originalPaints"]=originalPaints;
            cycle["localPlugin"]=titlePlugin && !probe && hwnd && GetModuleHandleW(L"WindowChangerMdi.dll") &&
                GetPropW(hwnd,styler::OwnerProperty)==hwnd && !GetPropW(hwnd,styler::OwnerLeaseProperty) &&
                GetPropW(hwnd,styler::AdapterProperty)==reinterpret_cast<HANDLE>(styler::Qt5WidgetsAdapter);
            if (viewerRoot && viewerBar && hwnd) {
                cycle["normal"]=viewerCheck();
                cycle["beforeClose"]=inspect(viewerRoot);
            }
            return report();
        }
        if(automatic) return controllerViewer();
        cycle["beforeFirstPaint"]=viewerAttached;
        if(titlePlugin) {
            using namespace styler;
            auto hwnd=toolContext.window;
            cycle["localPlugin"]=GetModuleHandleW(L"WindowChangerMdi.dll") && hwnd && !probe &&
                GetPropW(hwnd,OwnerProperty)==hwnd && !GetPropW(hwnd,OwnerLeaseProperty) &&
                GetPropW(hwnd,AdapterProperty)==reinterpret_cast<HANDLE>(Qt5WidgetsAdapter);
        } else if(!viewerAttached && viewerRoot && viewerBar) viewerAttached=takeViewer();
        cycle["normal"]=viewerCheck();
        if(!validViewer()) return finishViewer();
        if(qEnvironmentVariableIntValue("WC_SURVEY_VIEWER_BAR")==1)
            cycle["headerImage"]=viewerBar->grab().save(QFileInfo(output).absolutePath()+"/caption.png");
        if(qEnvironmentVariableIntValue("WC_SURVEY_REFRESH_LIGHTS")==1) {
            QPointer<QAbstractButton> green=viewerLight(2),red=viewerLight(0);
            auto *group=green->parentWidget()->layout();
            auto hook=connect(green,&QAbstractButton::released,this,[group]{
                while(group->count()) delete group->takeAt(0);
            });
            green->click();
            disconnect(hook);
            const bool cancelled=viewerRoot && !viewerRoot->isMaximized() && !IsZoomed(toolContext.window);
            QTimer::singleShot(50,this,[this,cancelled,green,red] {
                const bool restored=validViewer() && green && red && green==viewerLight(2) && red==viewerLight(0);
                cycle["refresh"]=QJsonObject{{"cancelled",cancelled},{"restored",restored}};
                if(!restored || !cancelled) return finishViewer();
                delete viewerLight(1);
                QTimer::singleShot(50,this,[this,green,red] {
                    auto result=cycle["refresh"].toObject();
                    result["replaced"]=validViewer() && green && red && green==viewerLight(2) && red==viewerLight(0);
                    cycle["refresh"]=result;
                    continueViewer();
                });
            });
            return;
        }
        continueViewer();
    }
    void continueViewer() {
        QTimer::singleShot(120,this,[this] {
            cycle["staleMaximized"]=bool(IsZoomed(toolContext.window));
            if(!validViewer() || viewerRoot->isMaximized()) return finishViewer();
            if(qEnvironmentVariableIntValue("WC_SURVEY_VIEWER_INTERRUPT")==1) {
                QJsonObject interrupted;
                auto check=[this,&interrupted](const char *name,UINT enter,UINT leave,WPARAM action=0) {
                    if(!validViewer() || viewerRoot->isMaximized()) return;
                    auto *green=viewerLight(2);
                    auto hook=connect(green,&QAbstractButton::released,this,[this,enter,leave,action] {
                        if(enter) {
                            SendMessageW(toolContext.window,enter,action,0);
                            if(leave) SendMessageW(toolContext.window,leave,0,0);
                        } else {
                            viewerBar->hide();
                            if(viewerBar) viewerBar->show();
                        }
                    });
                    green->click();
                    disconnect(hook);
                    interrupted[name]=validViewer() && !viewerRoot->isMaximized() && !IsZoomed(toolContext.window);
                };
                check("menu",WM_ENTERMENULOOP,WM_EXITMENULOOP);
                check("move",WM_ENTERSIZEMOVE,WM_EXITSIZEMOVE);
                check("contrast",WM_SETTINGCHANGE,0,SPI_SETHIGHCONTRAST);
                check("metrics",WM_SETTINGCHANGE,0,SPI_SETNONCLIENTMETRICS);
                check("header",0,0);
                if(validViewer() && !viewerRoot->isMaximized()) {
                    auto *green=viewerLight(2);
                    bool resized=false;
                    auto hook=connect(green,&QAbstractButton::released,this,[this,&resized] {
                        const auto original=viewerRoot->size();
                        viewerRoot->resize(original.width()+48,original.height());
                        resized=viewerRoot && viewerRoot->size()!=original;
                        if(viewerRoot) viewerRoot->resize(original);
                        resized=resized && viewerRoot && viewerRoot->size()==original;
                    });
                    green->click();
                    disconnect(hook);
                    interrupted["resize"]=resized && validViewer() && !viewerRoot->isMaximized() && !IsZoomed(toolContext.window);
                }
                cycle["interrupted"]=interrupted;
                if(!validViewer() || viewerRoot->isMaximized()) return finishViewer();
            }
            viewerLight(2)->click();
            QTimer::singleShot(210,this,[this] {
                cycle["maximized"]=viewerCheck();
                if(!validViewer() || !viewerRoot->isMaximized()) return finishViewer();
                viewerLight(2)->click();
                QTimer::singleShot(200,this,[this] {
                    cycle["restored"]=viewerCheck();
                    if(!validViewer() || viewerRoot->isMaximized()) return finishViewer();
                    viewerLight(1)->click();
                    QTimer::singleShot(160,this,[this] {
                        cycle["minimized"]=viewerRoot && viewerRoot->isMinimized();
                        if(viewerRoot) viewerRoot->showNormal();
                        QTimer::singleShot(200,this,&Survey::finishViewer);
                    });
                });
            });
        });
    }
    void finishViewer() {
        using namespace styler;
        auto &ctx=toolContext;
        cycle["paints"]=viewerPaints;
        cycle["badPaints"]=badViewerPaints;
        cycle["originalPaints"]=originalPaints;
        if(!viewerAttached) return report();
        viewerAttached=false;
        cycle["afterMinimize"]=viewerCheck();
        if(titlePlugin && viewerRoot) viewerRoot->setProperty("WindowChanger.OriginalTitle",true);
        else cycle["released"]=SendMessageW(ctx.window,DetachMessage(),reinterpret_cast<WPARAM>(ctx.owner),0)==Acknowledged &&
            !GetPropW(ctx.window,OwnerProperty) && !GetPropW(ctx.window,AdapterProperty);
        QTimer::singleShot(150,this,[this] {
            if(!viewerRoot || !viewerBar) return report();
            if(titlePlugin) cycle["released"]=!GetPropW(toolContext.window,OwnerProperty) &&
                !GetPropW(toolContext.window,AdapterProperty) && !GetPropW(toolContext.window,InlineProperty);
            cycle["detached"]=viewerCheck();
            constexpr DWORD stable=~DWORD(WS_VISIBLE|WS_MAXIMIZE|WS_MINIMIZE|WS_POPUP);
            bool restored=!viewerBar->layout() && !((GetWindowLongPtrW(toolContext.window,GWL_STYLE)^viewerInitialStyle)&stable);
            const auto buttons=viewerBar->findChildren<QAbstractButton *>(QString(),Qt::FindDirectChildrenOnly);
            for(auto *b:buttons) restored &= b->isEnabled() && b->isVisible();
            cycle["original"]=restored && buttons.size()==3;
            cycle["restoredState"]=viewerState(viewerRoot,viewerBar)["parts"];
            if(!cycle["minimized"].toBool() || !restored) return report();
            if(qEnvironmentVariableIntValue("WC_SURVEY_JOIN_MAXIMIZED")==1) {
                viewerRoot->showMaximized();
                QTimer::singleShot(200,this,[this] {
                    if(!viewerRoot || !viewerBar || !viewerRoot->isMaximized()) return report();
                    cycle["stockMax"]=viewerCheck();
                    if(!takeViewer()) return report();
                    QTimer::singleShot(120,this,[this] {
                        cycle["joinedMax"]=viewerCheck();
                        if(!validViewer()) return report();
                        viewerLight(2)->click();
                        QTimer::singleShot(200,this,[this] {
                            cycle["joinedNormal"]=viewerCheck();
                            closeViewerSample();
                        });
                    });
                });
                return;
            }
            if(titlePlugin) viewerRoot->setProperty("WindowChanger.OriginalTitle",false);
            else if(!takeViewer()) return report();
            closeViewerSample();
        });
    }
    void closeViewerSample() {
        if(!validViewer()) { cycle["reacquired"]=false; return report(); }
        cycle["beforeClose"]=inspect(viewerRoot);
        viewerLight(0)->click();
        QTimer::singleShot(160,this,[this] {
            cycle["closed"]=!viewerRoot || !viewerRoot->isVisible();
            report();
        });
    }
    QJsonObject viewerState(QWidget *root, QWidget *header) {
        auto hwnd=reinterpret_cast<HWND>(root->internalWinId());
        QJsonObject state;
        auto geometry=[](QWidget *w) { return QJsonArray{w->x(),w->y(),w->width(),w->height()}; };
        auto hit=[&](POINT p) { return int(SendMessageW(hwnd,WM_NCHITTEST,0,MAKELPARAM(p.x,p.y))); };
        RECT frame{},client{};
        GetWindowRect(hwnd,&frame);
        GetClientRect(hwnd,&client);
        POINT origin{};
        ClientToScreen(hwnd,&origin);
        state["frameGaps"]=QJsonArray{int(origin.x-frame.left),int(origin.y-frame.top),
            int(frame.right-origin.x-client.right),int(frame.bottom-origin.y-client.bottom)};
        state["root"]=QJsonArray{root->width(),root->height()};
        state["bar"]=geometry(header);
        state["layoutIndex"]=root->layout() ? root->layout()->indexOf(header) : -1;
        state["menuSlot"]=root->layout() && root->layout()->menuBar()==header;
        state["direct"]=header->parentWidget()==root;
        state["nativeStyle"]=QString::number(quint32(GetWindowLongPtrW(hwnd,GWL_STYLE)),16);
        state["layout"]=klass(header->layout());
        state["maximized"]=root->isMaximized();
        state["direction"]=int(header->layoutDirection());
        state["barFocus"]=int(header->focusPolicy());
        state["headerPolicy"]=int(header->sizePolicy().horizontalPolicy());
        state["flags"]=QString::number(quint32(root->windowFlags()),16);
        state["rootMargins"]=QJsonArray{root->layout()->contentsMargins().left(),root->layout()->contentsMargins().top(),
            root->layout()->contentsMargins().right(),root->layout()->contentsMargins().bottom()};
        state["titleMargins"]=QJsonArray{header->contentsMargins().left(),header->contentsMargins().top(),
            header->contentsMargins().right(),header->contentsMargins().bottom()};
        state["heightLimits"]=QJsonArray{header->minimumHeight(),header->maximumHeight()};
        state["nativeHandle"]=bool(header->internalWinId());
        state["topLevelFlags"]=int(root->testAttribute(Qt::WA_TranslucentBackground));
        auto connected=[](QObject *obj,QMetaMethod m) {
            const auto query=&Survey::isSignalConnected;
            return m.isValid() && (obj->*query)(m);
        };
        auto *meta=header->metaObject();
        QJsonArray requests;
        for(auto *name:{"closeRequested()","minimizeRequested()","maxRestoreRequested()"}) {
            const int i=meta->indexOfSignal(name);
            requests.append(i>=meta->methodOffset() && connected(header,meta->method(i)));
        }
        state["connected"]=requests;
        state["methods"]=meta->methodCount()-meta->methodOffset();
        QJsonArray parts, nativeHits, siblings;
        for(auto *w:root->findChildren<QWidget *>(QString(),Qt::FindDirectChildrenOnly)) {
            if(!w->isWindow() && w->isVisible())
                siblings.append(QJsonArray{klass(w),root->layout() ? root->layout()->indexOf(w) : -1,geometry(w)});
        }
        state["siblings"]=siblings;
        const auto scale=root->devicePixelRatioF();
        auto widgetHit=[&](QWidget *w,QPoint local) {
            auto pt=w->mapTo(root,local);
            return hit({origin.x+qRound(pt.x()*scale),origin.y+qRound(pt.y()*scale)});
        };
        state["barHit"]=widgetHit(header,header->rect().center());
        for(auto *w:header->findChildren<QWidget *>(QString(),Qt::FindDirectChildrenOnly)) {
            auto *btn=qobject_cast<QAbstractButton *>(w);
            auto point=w->mapTo(root,w->rect().center());
            QJsonObject part{{"type",klass(w)},{"base",QString::fromLatin1(w->metaObject()->superClass()->className())},
                {"geometry",geometry(w)},{"abstractButton",bool(btn)},{"focus",int(w->focusPolicy())},
                {"enabled",w->isEnabled()},{"visible",w->isVisible()},{"qtHit",root->childAt(point)==w},
                {"nativeHit",widgetHit(w,w->rect().center())},{"unnamed",w->objectName().isEmpty()}};
            if(btn) part["clicked"]=connected(btn,QMetaMethod::fromSignal(&QAbstractButton::clicked));
            parts.append(part);
        }
        state["parts"]=parts;
        TITLEBARINFOEX title{};
        title.cbSize=sizeof(title);
        SendMessageW(hwnd,WM_GETTITLEBARINFOEX,0,reinterpret_cast<LPARAM>(&title));
        for(int i:{2,3,5}) {
            auto rc=title.rgrect[i];
            if(rc.right<=rc.left || rc.bottom<=rc.top) continue;
            POINT pt{(rc.left+rc.right)/2,(rc.top+rc.bottom)/2};
            nativeHits.append(QJsonArray{i,hit(pt),int(pt.x-origin.x),int(pt.y-origin.y)});
        }
        state["systemHits"]=nativeHits;
        return state;
    }
    void viewerLayout() {
        cycle["observed"]=false;
        for(auto *w:QApplication::topLevelWidgets()) {
            if(!w->isVisible() || !w->isWindow() || !w->layout() || !painted.contains(w)) continue;
            for(auto *part:w->findChildren<QWidget *>(QString(),Qt::FindDirectChildrenOnly)) {
                if(!part->isVisible() || !klass(part).endsWith("TitleBar")) continue;
                cycle["normal"]=viewerState(w,part);
                if(qEnvironmentVariableIntValue("WC_SURVEY_VIEWER_BAR")==1)
                    cycle["headerImage"]=part->grab().save(QFileInfo(output).absolutePath()+"/caption.png");
                cycle["observed"]=true;
                auto root=QPointer<QWidget>(w), header=QPointer<QWidget>(part);
                if(w->isMaximized() || w->isMinimized()) return report();
                w->showMaximized();
                QTimer::singleShot(220,this,[this,root,header] {
                    if(!root || !header || !root->isVisible()) return report();
                    cycle["maximized"]=viewerState(root,header);
                    root->showNormal();
                    QTimer::singleShot(200,this,[this,root,header] {
                        if(root && header && root->isVisible()) cycle["restored"]=viewerState(root,header);
                        report();
                    });
                });
                return;
            }
        }
        report();
    }
    QJsonObject inspect(QWidget *w) {
        const auto hwnd=reinterpret_cast<HWND>(w->internalWinId());
        auto *layout=w->layout();
        auto *bar=layout ? layout->menuBar() : nullptr;
        auto *shell=qobject_cast<QMainWindow *>(w);
        auto *central=shell ? shell->centralWidget() : nullptr;
        QJsonObject row{{"window",klass(w)},{"main",bool(shell)},{"painted",painted.contains(w)},
            {"frameLess",w->windowFlags().testFlag(Qt::FramelessWindowHint)},{"layout",klass(layout)},
            {"topSlot",klass(bar)},{"menu",bool(qobject_cast<QMenuBar *>(bar))},
            {"central",klass(central)},{"centralLayout",klass(central ? central->layout() : nullptr)}};
        int docks{},custom{},floating{},tabs{},toolbars{},headers{},menuBars{},mdiAreas{},documents{};
        if (auto *dock=qobject_cast<QDockWidget *>(w)) {
            row["floatingDock"]=dock->isFloating();
            row["dockTitle"]=klass(dock->titleBarWidget());
        }
        QJsonArray buttons, titleComponents, mdiCaptions;
        if (auto *menu=qobject_cast<QMenuBar *>(bar)) {
            row["leftCorner"]=klass(menu->cornerWidget(Qt::TopLeftCorner));
            row["rightCorner"]=klass(menu->cornerWidget(Qt::TopRightCorner));
        }
        for (auto *item:w->findChildren<QWidget *>()) {
            if (item->window()!=w) continue;
            if (auto *panel=qobject_cast<QDockWidget *>(item)) {
                ++docks;
                if (panel->titleBarWidget()) ++custom;
                if (panel->isFloating()) ++floating;
            }
            if (qobject_cast<QMdiArea *>(item)) ++mdiAreas;
            if (auto *doc=qobject_cast<QMdiSubWindow *>(item)) {
                ++documents;
                QJsonArray direct;
                for (auto *part:doc->findChildren<QWidget *>(QString(),Qt::FindDirectChildrenOnly))
                    direct.append(klass(part));
                auto *area=doc->mdiArea();
                auto *box=doc->layout();
                QJsonObject title{{"type",klass(doc)},{"body",klass(doc->widget())},
                    {"layout",klass(box)},{"menu",klass(box ? box->menuBar() : nullptr)},
                    {"direct",direct},{"visible",doc->isVisible()},{"maximized",doc->isMaximized()},
                    {"tabbed",area && area->viewMode()==QMdiArea::TabbedView},
                    {"frameless",doc->windowFlags().testFlag(Qt::FramelessWindowHint)},
                    {"controls",klass(doc->maximizedButtonsWidget())},
                    {"systemIcon",klass(doc->maximizedSystemMenuIconWidget())}};
                if(preview) {
                    QJsonArray ancestors;
                    for(auto *parent=doc->parentWidget();parent;parent=parent->parentWidget()) {
                        ancestors.append(klass(parent));
                        if(parent->isWindow()) break;
                    }
                    title["ancestors"]=ancestors;
                    title["paints"]=previewPaints.value(doc);
                    title["enabled"]=doc->isEnabled();
                    title["hidden"]=doc->isHidden();
                    QJsonArray visibility;
                    for(QWidget *w=doc;w;w=w->parentWidget()) {
                        QJsonObject role{{"type",klass(w)},{"visible",w->isVisible()},{"hidden",w->isHidden()},
                            {"layout",klass(w->layout())},{"enabled",w->isEnabled()}};
                        if(auto *stack=qobject_cast<QStackedWidget *>(w))
                            role["selected"]=klass(stack->currentWidget());
                        if(auto *panel=qobject_cast<QDockWidget *>(w)) {
                            role["actionEnabled"]=panel->toggleViewAction()->isEnabled();
                            role["actionChecked"]=panel->toggleViewAction()->isChecked();
                        }
                        visibility.append(role);
                        if(w->isWindow()) break;
                    }
                    title["visibility"]=visibility;
                    title["titleHint"]=doc->windowFlags().testFlag(Qt::WindowTitleHint);
                    title["systemHint"]=doc->windowFlags().testFlag(Qt::WindowSystemMenuHint);
                    title["closeHint"]=doc->windowFlags().testFlag(Qt::WindowCloseButtonHint);
                    title["minHint"]=doc->windowFlags().testFlag(Qt::WindowMinimizeButtonHint);
                    title["maxHint"]=doc->windowFlags().testFlag(Qt::WindowMaximizeButtonHint);
                }
                mdiCaptions.append(title);
            }
            if (qobject_cast<QTabBar *>(item)) ++tabs;
            if (qobject_cast<QToolBar *>(item)) ++toolbars;
            if (qobject_cast<QMenuBar *>(item)) ++menuBars;
            if (item->objectName()=="windowTitleBar") ++headers;
            // Structural hints only. Never classify window commands by a
            // substring in a widget's class name.
            auto type=klass(item);
            if (type.contains("TitleBar",Qt::CaseInsensitive) || type.contains("Caption",Qt::CaseInsensitive)) {
                QJsonArray children;
                for (auto *part:item->findChildren<QWidget *>(QString(),Qt::FindDirectChildrenOnly))
                    children.append(klass(part));
                titleComponents.append(QJsonObject{{"class",type},{"layout",klass(item->layout())},
                    {"visible",item->isVisible()},{"parent",klass(item->parentWidget())},{"children",children}});
            }
            if (!qobject_cast<QAbstractButton *>(item)) continue;
            // Never record arbitrary object names, window text or document data.
            for (auto role:{"closeButton","windowCloseButton","minimizeButton","windowMinimizeButton",
                            "maximizeButton","windowMaximizeButton","restoreButton","windowRestoreButton"}) {
                if (item->objectName()!=role) continue;
                bool tab=false;
                for (auto *p=item->parentWidget();p && p!=w;p=p->parentWidget())
                    if (qobject_cast<QTabBar *>(p)) tab=true;
                buttons.append(QJsonObject{{"role",QString::fromLatin1(role)},{"parent",klass(item->parentWidget())},
                    {"inTab",tab},{"visible",item->isVisible()}});
            }
        }
        row["docked"]=docks;
        row["customDockTitles"]=custom;
        row["floatingInTree"]=floating;
        row["mdiCaptions"]=mdiCaptions;
        row["mdiAreas"]=mdiAreas;
        row["mdiDocuments"]=documents;
        row["tabs"]=tabs;
        row["toolbars"]=toolbars;
        row["menuBars"]=menuBars;
        row["namedTitleRows"]=headers;
        row["namedButtons"]=buttons;
        row["titleComponents"]=titleComponents;
        if (!w->isVisible()) return row;
        DWORD pid{};
        if (!hwnd || GetWindowThreadProcessId(hwnd,&pid)!=GetCurrentThreadId() || pid!=GetCurrentProcessId()) return row;
        const auto style=GetWindowLongPtrW(hwnd,GWL_STYLE);
        const auto before=GetPropW(hwnd,styler::OwnerProperty);
        TITLEBARINFOEX state{};
        state.cbSize=sizeof(state);
        SendMessageW(hwnd,WM_GETTITLEBARINFOEX,0,reinterpret_cast<LPARAM>(&state));
        const bool hasTitle=state.rcTitleBar.right>state.rcTitleBar.left &&
            state.rcTitleBar.bottom>state.rcTitleBar.top && available(state,0);
        row["owned"]=bool(GetWindow(hwnd,GW_OWNER));
        row["captionStyle"]=(style&WS_CAPTION)==WS_CAPTION;
        row["systemMenu"]=bool(style&WS_SYSMENU);
        row["nativeTitle"]=hasTitle;
        auto command=[&](int i) {
            auto r=state.rgrect[i];
            return hasTitle && available(state,i) && r.right>r.left && r.bottom>r.top;
        };
        row["nativeMinimize"]=command(2);
        row["nativeMaximize"]=command(3);
        row["nativeClose"]=command(5);
        if (probe && !before) {
            styler::AdapterContextV1 context;
            context.owner=context.window=hwnd;
            context.adapterId=QT_VERSION_MAJOR==6 ? styler::Qt6WidgetsAdapter : styler::Qt5WidgetsAdapter;
            row["probe"]=int(probe(&context));
            row["unchanged"]=GetPropW(hwnd,styler::OwnerProperty)==before && GetWindowLongPtrW(hwnd,GWL_STYLE)==style;
        }
        return row;
    }
    QJsonObject cycle;
    QPointer<QMdiSubWindow> document;
    QPointer<QMenuBar> menu;
    // Optional fixture extensions run only on the generated blank document.
    const bool extendMenu=qEnvironmentVariableIntValue("WC_SURVEY_EXTEND_MENU")==1;
    QPointer<QMdiSubWindow> preparedDocument;
    QPointer<QMenu> preparedSystem;
    QPointer<QWidget> preparedBody,preparedRow;
    QPointer<QAction> originalClose,inspectAction,extraAction;
    QList<QAction *> extendedOrder;
    int requestedActions{};
    QJsonObject extension, tabTrace;
    const bool tabBaseline=qEnvironmentVariableIntValue("WC_SURVEY_TAB_BASELINE")==1;
    void recordTabState(const QString &step) {
        if(!document || !document->widget() || !document->mdiArea())return;
        auto *body=document->widget();
        tabTrace[step]=QJsonObject{{"width",body->width()},{"height",body->height()},
            {"modified",document->isWindowModified()},{"contentModified",body->isWindowModified()},
            {"tabbed",document->mdiArea()->viewMode()==QMdiArea::TabbedView},
            {"maximized",document->isMaximized()}};
    }
    bool sameSystem() const {
        return preparedDocument && preparedBody && preparedDocument->widget()==preparedBody && preparedSystem &&
            preparedSystem==preparedDocument->systemMenu() && originalClose && extraAction && inspectAction &&
            preparedSystem->actions()==extendedOrder && inspectAction->isEnabled() && extraAction->isEnabled();
    }
    QAction *closeCommand(QMenu *system) const {
        if(!system) return nullptr;
        if(customMenu)
            return (movedMenu ? !declared && system->actions().size()==2 : declared) &&
                   document==customDoc && system==customSystem && customClose && lookalike &&
                   system->actions().value(0)==lookalike && system->actions().value(1)==customClose ?
                   customClose.data() : nullptr;
        if(reskinMenu && (!reskinnedClose || !reskinnedClose->icon().isNull() ||
                          system->actions().size()!=8 || system->actions().last()!=reskinnedClose)) return nullptr;
        if(extendMenu) return sameSystem() && system==preparedSystem ? originalClose.data() : nullptr;
        return system->actions().size()==8 ? system->actions().last() : nullptr;
    }
    void extendSystem() {
        auto *sys=document->systemMenu();
        if(!sys || sys->actions().size()!=8 || !document->layout() ||
           bool(document->layout()->menuBar())==tabBaseline ||
           !document->widget() || document->isWindowModified() || QApplication::activeModalWidget() ||
           !QCoreApplication::arguments().contains(QDir::toNativeSeparators(QFileInfo(output).absolutePath()+"/profile/WindowChangerBlank.ui"),Qt::CaseInsensitive)) {
            cycle["extensionGuard"]=false;
            return report();
        }
        recordTabState("initial");
        preparedDocument=document;
        preparedBody=document->widget();
        preparedRow=document->layout()->menuBar();
        preparedSystem=sys;
        const auto stock=sys->actions();
        originalClose=stock.last();
        inspectAction=new QAction(originalClose->icon(),"Inspect",sys);
        connect(inspectAction,&QAction::triggered,this,[this]{++requestedActions;});
        sys->insertAction(stock.first(),inspectAction);
        sys->insertSeparator(originalClose);
        extraAction=sys->addAction("Export");
        connect(extraAction,&QAction::triggered,this,[this]{++requestedActions;});
        // Keep the original QAction, but place it ahead of Restore.
        sys->insertAction(stock.first(),originalClose);
        extendedOrder=sys->actions();
        extension["reordered"]=extendedOrder.indexOf(originalClose)==1 &&
            extendedOrder.indexOf(stock.first())==2 && extendedOrder.first()==inspectAction;
        QTimer::singleShot(100,this,[this]{
            extension["preserved"]=sameSystem() && document && document->layout() &&
                document->layout()->menuBar()==preparedRow && (tabBaseline || (preparedRow &&
                checkDocument()["hit"].toBool() && checkDocument()["disabled"].toBool()));
            if(!extension["preserved"].toBool()) { cycle["extension"]=extension; return report(); }
            inspectAction->trigger();
            extension["custom"]=requestedActions==1 && sameSystem() && !document->isWindowModified();
            auto *area=document->mdiArea();
            if(!area || area->viewMode()!=QMdiArea::SubWindowView) { cycle["extension"]=extension; return report(); }
            const bool closable=area->tabsClosable();
            recordTabState("extended");
            area->setTabsClosable(true);
            area->setViewMode(QMdiArea::TabbedView);
            QTimer::singleShot(120,this,[this,closable]{
                auto *area=document ? document->mdiArea() : nullptr;
                auto *tabs=area ? area->findChild<QTabBar *>() : nullptr;
                auto *key=tabs ? tabs->tabButton(0,QTabBar::RightSide) : nullptr;
                if(tabs && !key)key=tabs->tabButton(0,QTabBar::LeftSide);
                extension["tabs"]=tabs && tabs->isVisible() && tabs->count()==1 && key && key->isVisible() &&
                    key->isEnabled() && area->activeSubWindow()==document && !document->layout()->menuBar() &&
                    !document->maximizedButtonsWidget() && menu && !menu->cornerWidget(Qt::TopLeftCorner) &&
                    !menu->cornerWidget(Qt::TopRightCorner) && sameSystem();
                if(!area){ cycle["extension"]=extension;return report(); }
                recordTabState("tabbed");
                area->setViewMode(QMdiArea::SubWindowView);
                area->setTabsClosable(closable);
                QTimer::singleShot(120,this,[this]{
                    recordTabState("restored");
                    extension["back"]=sameSystem() && !document->isMaximized() &&
                        (tabBaseline ? !document->layout()->menuBar() :
                         checkDocument()["hit"].toBool() && checkDocument()["disabled"].toBool());
                    if(tabBaseline) {
                        cycle["extension"]=extension;
                        cycle["noPlugin"]=GetModuleHandleW(L"WindowChangerMdi.dll")==nullptr;
                        return report();
                    }
                    document=nullptr;
                    report();
                });
            });
        });
    }
    QJsonObject describeMdi() const {
        if (!document || !menu) return {};
        auto *icon=document->maximizedSystemMenuIconWidget();
        auto *buttons=document->maximizedButtonsWidget();
        auto *left=menu->cornerWidget(Qt::TopLeftCorner);
        auto *right=menu->cornerWidget(Qt::TopRightCorner);
        QJsonArray commands;
        auto *system=document->systemMenu();
        if (system && document->isMaximized()) {
            for (auto *item:system->actions()) {
                QJsonArray icons;
                for (auto role:{QStyle::SP_TitleBarCloseButton,QStyle::SP_TitleBarMinButton,
                                QStyle::SP_TitleBarNormalButton,QStyle::SP_TitleBarMaxButton}) {
                    auto sample=document->style()->standardIcon(role,nullptr,document);
                    if (!item->icon().isNull() && sample.pixmap(16).toImage()==item->icon().pixmap(16).toImage())
                        icons.append(int(role));
                }
                commands.append(QJsonObject{{"parent",klass(item->parent())},{"enabled",item->isEnabled()},
                    {"visible",item->isVisible()},{"separator",item->isSeparator()},{"icons",icons},
                    {"shortcut",item->shortcut().toString(QKeySequence::PortableText)}});
            }
        }
        return {{"commands",commands},{"maximized",document->isMaximized()},{"visible",document->isVisible()},
            {"iconLeft",icon && icon==left},{"buttonsRight",buttons && buttons==right},
            {"left",klass(left)},{"right",klass(right)},{"actions",int(menu->actions().size())},
            {"iconVisible",icon && icon->isVisible()},{"buttonsVisible",buttons && buttons->isVisible()},
            {"buttonsEnabled",buttons && buttons->isEnabled()},
            {"close",document->windowFlags().testFlag(Qt::WindowCloseButtonHint)},
            {"minimize",document->windowFlags().testFlag(Qt::WindowMinimizeButtonHint)},
            {"maximize",document->windowFlags().testFlag(Qt::WindowMaximizeButtonHint)},
            {"system",document->windowFlags().testFlag(Qt::WindowSystemMenuHint)}};
    }
    QJsonObject checkDocument() {
        auto *row=document && document->layout() ? document->layout()->menuBar() : nullptr;
        auto *line=row ? row->layout() : nullptr;
        if (!line || line->count()!=lampCount+3 || !document->widget())
            return {{"shape",false},{"style",document ? klass(document->style()) : QString()},
                    {"flags",document ? int(document->windowFlags()) : 0},
                    {"explicitStyle",document && document->testAttribute(Qt::WA_SetStyle)}};
        auto *red=qobject_cast<QAbstractButton *>(line->itemAt(0)->widget());
        auto *icon=qobject_cast<QAbstractButton *>(line->itemAt(lampCount)->widget());
        if (!red || !icon) return {{"roles",false}};
        auto rp=red->mapTo(document,red->rect().center());
        auto ip=icon->mapTo(document,icon->rect().center());
        QStyleOptionTitleBar opt;
        opt.initFrom(document);
        opt.titleBarFlags=document->windowFlags();
        auto *style=document->style();
        return {{"shade",line->itemAt(lampCount+2)->widget()->isVisible()},
            {"left",rp.x()<ip.x() && row->width()==document->width() && row->geometry().left()==0},
            {"hit",document->childAt(rp)==red && document->childAt(ip)==icon},
            {"role",red->isVisible() && red->isEnabled() && (preview || onlyClose(line)) && icon->isVisible() && icon->isEnabled()},
            {"frame",row->height()==document->contentsMargins().top() &&
                document->widget()->geometry()==document->contentsRect()},
            {"disabled",style->subControlRect(QStyle::CC_TitleBar,&opt,QStyle::SC_TitleBarCloseButton,document).isEmpty()
                && style->hitTestComplexControl(QStyle::CC_TitleBar,&opt,rp,document)==QStyle::SC_None}};
    }
    QJsonObject checkMdi() {
        if (!menu || !document) return {};
        auto *box=menu->cornerWidget(Qt::TopLeftCorner);
        auto *group=document->maximizedButtonsWidget();
        auto *icon=document->maximizedSystemMenuIconWidget();
        auto *line=box ? box->layout() : nullptr;
        auto *red=line && line->count()==lampCount+1 ? qobject_cast<QAbstractButton *>(line->itemAt(0)->widget()) : nullptr;
        auto *sys=document->systemMenu();
        auto *close=closeCommand(sys);
        if (!red || !group || !icon || !close || originalMenu.isEmpty())
            return {{"shape",false}};
        const auto point=red->mapTo(menu,red->rect().center());
        const auto iconPoint=icon->mapTo(menu,icon->rect().center());
        return {{"corner",box->parentWidget()==menu && line->itemAt(lampCount)->widget()==icon},
                {"left",point.x()<iconPoint.x() && iconPoint.x()<menu->actionGeometry(originalMenu.first()).left()},
                {"hit",menu->childAt(point)==red && menu->childAt(iconPoint)==icon},
                {"originalOff",group->isHidden() && !group->isEnabled() && menu->cornerWidget(Qt::TopRightCorner)==group},
                {"menu",originalMenu==menu->actions() && icon->isEnabled() && icon->isVisible()},
                {"closeOnly",red->isVisible() && red->isEnabled() && close->isEnabled() &&
                    close->shortcuts().contains(QKeySequence(Qt::CTRL|Qt::Key_F4)) &&
                    onlyClose(line)},
                {"paint",lightPaint && !originalPaint}};
    }
    QJsonObject checkMirror() {
        if (!document || !menu || originalMenu.isEmpty()) return {};
        auto *group=document->maximizedButtonsWidget();
        auto *icon=document->maximizedSystemMenuIconWidget();
        auto *slot=group ? group->layout() : nullptr;
        auto *row=slot && slot->count()==1 ? slot->itemAt(0)->widget() : nullptr;
        auto *box=row ? row->layout() : nullptr;
        auto *red=box && box->count()==lampCount ? qobject_cast<QAbstractButton *>(box->itemAt(0)->widget()) : nullptr;
        if (!red || !icon) return {{"shape",false}};
        QStyleOptionComplex opt;
        opt.initFrom(group);
        opt.subControls=QStyle::SC_MdiCloseButton;
        auto point=red->mapTo(menu,red->rect().center());
        auto ip=icon->mapTo(menu,icon->rect().center());
        bool beforeMenus=true;
        for (auto *item:originalMenu) {
            auto rect=menu->actionGeometry(item);
            if (!rect.isEmpty() && rect.left()<=group->geometry().right()) beforeMenus=false;
        }
        return {{"left",menu->isRightToLeft() && beforeMenus && point.x()<ip.x() && row->width()>=row->sizeHint().width()},
            {"originalOff",group->style()->subControlRect(QStyle::CC_MdiControls,&opt,QStyle::SC_MdiCloseButton,group).isEmpty() &&
                group->style()->hitTestComplexControl(QStyle::CC_MdiControls,&opt,group->rect().center(),group)==QStyle::SC_None},
            {"identity",menu->cornerWidget(Qt::TopRightCorner)==group && menu->cornerWidget(Qt::TopLeftCorner)==icon},
            {"menu",menu->actions()==originalMenu && menu->childAt(ip)==icon},
            {"red",menu->childAt(point)==red && red->isEnabled() && red->isVisible()}};
    }
    void exerciseShade() {
        auto toggle=[this]() -> QAbstractButton * {
            auto *row=document && document->layout() ? document->layout()->menuBar() : nullptr;
            auto *line=row ? row->layout() : nullptr;
            if (!line || line->count()!=lampCount+3) return nullptr;
            return qobject_cast<QAbstractButton *>(line->itemAt(lampCount+2)->widget());
        };
        if (!document || !document->widget() || !toggle() || !toggle()->isVisible() ||
            !document->windowFlags().testFlag(Qt::WindowShadeButtonHint)) return;
        auto body=document->widget()->geometry();
        toggle()->click();
        cycle["shaded"]=document && document->isShaded() && document->widget()->isHidden() &&
            toggle() && toggle()->isVisible();
        if (cycle["shaded"].toBool()) toggle()->click();
        cycle["unshaded"]=document && !document->isShaded() && document->widget()->isVisible() &&
            document->widget()->geometry()==body;
    }
    // Only used with the freshly generated form. React to the application's
    // own confirmation box, including nested exec(), without waiting on a
    // fixed delay or accepting a save/discard command.
    struct Confirmations final : QObject {
        QPointer<QMdiSubWindow> document;
        QPointer<QWidget> owner, original, row;
        QJsonArray trace;
        void record(const char *event) {
            if(trace.size()>=36) return;
            auto *area=document ? document->mdiArea() : nullptr;
            auto *active=area ? area->activeSubWindow() : nullptr;
            auto *host=qobject_cast<QMainWindow *>(owner.data());
            auto *bar=host ? qobject_cast<QMenuBar *>(host->menuWidget()) : nullptr;
            trace.append(QJsonObject{{"left",bar && bar->cornerWidget(Qt::TopLeftCorner)==row},
                {"right",bar && bar->cornerWidget(Qt::TopRightCorner)==original},{"event",event},{"active",active ? (active==document ? "same" : "other") : "none"},
                {"current",area && document && area->currentSubWindow()==document},
                {"max",document && document->isMaximized()},{"modal",bool(QApplication::activeModalWidget())},
                {"row",row && row->isVisible()},{"enabled",original && original->isEnabled()},
                {"visible",original && original->isVisible()}});
        }
        QPointer<QAbstractButton> red;
        int shows{}, cancelled{}, blocked{}, unblocked{}, oldPaints{}, commands{}, attempts{};
        int showRequests{}, enables{}, rowHides{};
        bool exerciseBlocked{}, valid{true};
        Confirmations(QMdiSubWindow *doc,QAbstractButton *button,QAction *close)
            : document(doc), owner(doc->window()), original(doc->maximizedButtonsWidget()),
              row(button->parentWidget()), red(button) {
            connect(doc->mdiArea(),&QMdiArea::subWindowActivated,this,[this]{record("activation");});
            record("popup");
            connect(close,&QAction::triggered,this,[this]{ ++commands; });
            qApp->installEventFilter(this);
        }
        bool eventFilter(QObject *obj,QEvent *e) override {
            if(obj==owner && e->type()==QEvent::WindowBlocked) { ++blocked; record("blocked"); }
            if(obj==owner && e->type()==QEvent::WindowUnblocked) { ++unblocked; record("unblocked"); }
            if(obj==original && e->type()==QEvent::ParentAboutToChange) record("detach");
            if(obj==original && e->type()==QEvent::ParentChange) record("parent");
            if(obj==original && e->type()==QEvent::Paint) record("originalPaint");
            if(obj==original && e->type()==QEvent::Show) record("originalShow");
            if(obj==original && e->type()==QEvent::EnabledChange) record("enabled");
            if(obj==row && e->type()==QEvent::Hide) record("rowHide");
            if(obj==original && e->type()==QEvent::Paint) ++oldPaints;
            if(obj==original && e->type()==QEvent::Show) ++showRequests;
            if(obj==original && (e->type()==QEvent::EnabledChange || e->type()==QEvent::Show) &&
               original->isEnabled()) ++enables;
            if(obj==row && e->type()==QEvent::Hide) ++rowHides;
            if(e->type()!=QEvent::Show) return false;
            auto *box=qobject_cast<QMessageBox *>(obj);
            if(!box || !box->isWindow() || !box->button(QMessageBox::Cancel)) return false;
            ++shows;
            QTimer::singleShot(0,this,[this,prompt=QPointer<QMessageBox>(box)] {
                if(!prompt || QApplication::activeModalWidget()!=prompt) { valid=false; return; }
                record("prompt");
                QPointer<QAbstractButton> cancel=prompt->button(QMessageBox::Cancel);
                valid=valid && prompt->button(QMessageBox::Save) && prompt->button(QMessageBox::Discard) &&
                    cancel && cancel->isEnabled() && original && original->isHidden() && !original->isEnabled() &&
                    red && red->isVisible() && red->isEnabled();
                if(exerciseBlocked && valid && !attempts) {
                    ++attempts;
                    red->click();
                    valid=valid && prompt && QApplication::activeModalWidget()==prompt;
                }
                if(cancel && prompt && QApplication::activeModalWidget()==prompt) {
                    ++cancelled;
                    cancel->click();
                }
            });
            return false;
        }
    };
    void exerciseConfirmations(QAbstractButton *red,QMenu *sys,QAction *close) {
        QPointer<QWidget> body=document->widget();
        QPointer<QWidget> row=red->parentWidget();
        QPointer<QMenu> system=sys;
        QPointer<QAction> action=close;
        Confirmations check(document,red,close);
        auto stable=[&] {
            if(!body || !document || !row || !system || !menu || !action || !check.red ||
               document->widget()!=body || document->systemMenu()!=system || closeCommand(system)!=action ||
               menu->cornerWidget(Qt::TopLeftCorner)!=row || check.red->parentWidget()!=row ||
               !document->isMaximized() || !document->isWindowModified() || QApplication::activeModalWidget())
                return false;
            auto title=checkMdi();
            return title["originalOff"].toBool() && title["hit"].toBool() &&
                   title["left"].toBool() && title["menu"].toBool() && title["closeOnly"].toBool();
        };
        // With the original popup owning input, a programmatic click must
        // not close the document or dismiss the popup.
        red->click();
        const bool popup=!check.commands && !check.shows && system && QApplication::activePopupWidget()==system;
        if(system) system->hide();
        if(popup && stable()) {
            // The original action runs inside the release callback. Returning
            // from its modal loop must not let the interrupted click run too.
            auto call=connect(red,&QAbstractButton::released,&check,[action]{ if(action) action->trigger(); });
            red->click();
            disconnect(call);
        }
        check.record("afterRelease");
        const bool expired=check.commands==1 && check.shows==1 && check.cancelled==1 && stable();
        if(expired) {
            check.exerciseBlocked=true;
            check.red->click();
        }
        auto checks=cycle["checks"].toObject();
        checks["popupBlocked"]=popup;
        checks["expiredRelease"]=expired;
        checks["modalBlocked"]=check.valid && check.attempts==1 && check.shows==2 && check.commands==2;
        checks["closeCommand"]=expired && check.commands==2;
        checks["veto"]=check.cancelled==2 && stable();
        checks["modalReturn"]=check.blocked==2 && check.unblocked==2 && !check.oldPaints &&
            !check.enables && !check.rowHides;
        cycle["checks"]=checks;
        cycle["modalTrace"]=check.trace;
        cycle["confirmations"]=QJsonObject{{"shown",check.shows},{"cancelled",check.cancelled},
            {"blocked",check.blocked},{"unblocked",check.unblocked},{"commands",check.commands},
            {"attemptsDuringModal",check.attempts},{"originalPaints",check.oldPaints},
            {"originalShowRequests",check.showRequests},{"originalEnabled",check.enables},{"rowHides",check.rowHides},
            {"valid",check.valid}};
    }
    void exerciseDocument() {
        auto checks=cycle["checks"].toObject();
        auto *box=menu ? menu->cornerWidget(Qt::TopLeftCorner) : nullptr;
        auto *line=box ? box->layout() : nullptr;
        auto *red=line && line->count()==lampCount+1 ? qobject_cast<QAbstractButton *>(line->itemAt(0)->widget()) : nullptr;
        QPointer<QWidget> icon=document ? document->maximizedSystemMenuIconWidget() : nullptr;
        QPointer<QMenu> sys=document ? document->systemMenu() : nullptr;
        if (!document || !document->isMaximized() || !icon || !sys || !red ||
            !checks["closeOnly"].toBool() || !checks["hit"].toBool() ||
            !document->widget() || !QCoreApplication::arguments().contains(QDir::toNativeSeparators(QFileInfo(output).absolutePath()+"/profile/WindowChangerBlank.ui"),Qt::CaseInsensitive) ||
            !document->mdiArea() || document->mdiArea()->subWindowList().size()!=1 || QApplication::activeModalWidget()) {
            cycle["guard"]=QJsonObject{{"modified",document && document->isWindowModified()},
                {"bodyModified",document && document->widget() && document->widget()->isWindowModified()},
                {"docs",document && document->mdiArea() ? int(document->mdiArea()->subWindowList().size()) : -1},
                {"red",bool(red)},{"system",bool(sys)},{"icon",bool(icon)}};
            checks["safeSample"]=false;
            cycle["checks"]=checks;
            report();
            return;
        }
        // Send only widget-local Qt events. Never move the system cursor.
        QPointer<QAbstractButton> button=red;
        for (auto type:{QEvent::MouseButtonPress,QEvent::MouseButtonRelease}) {
            if (!icon) break;
            auto point=icon->rect().center();
            QMouseEvent e(type,point,icon->mapToGlobal(point),Qt::LeftButton,
                          type==QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton,Qt::NoModifier);
            QCoreApplication::sendEvent(icon,&e);
        }
        checks["popup"]=sys && sys->isVisible() && QApplication::activePopupWidget()==sys;
        if(qEnvironmentVariableIntValue("WC_SURVEY_CONFIRMATIONS")==1) {
            checks["safeSample"]=checks["popup"].toBool() && button && document && document->isWindowModified() &&
                sys && closeCommand(sys);
            cycle["checks"]=checks;
            if(checks["safeSample"].toBool()) exerciseConfirmations(button,sys,closeCommand(sys));
            else if(sys) sys->hide();
            return report();
        }
        if (sys) sys->hide();
        cycle["checks"]=checks;
        if(customMenu && checks["popup"].toBool() && closeCommand(sys) && lookalike->isEnabled())
            lookalike->trigger();
        if(extendMenu && sameSystem()) {
            extraAction->trigger();
            extension["popup"]=checks["popup"].toBool() && requestedActions==2 && sameSystem();
        }
        if (button && document && closeCommand(sys) && checks["popup"].toBool()) {
            // The designer marks a resized blank form dirty. Exercise its
            // close veto, never accept a save or discard prompt.
            QTimer::singleShot(80,this,[this] {
                auto *box=qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
                if (box && box->button(QMessageBox::Cancel)) {
                    cycle["cancelled"]=true;
                    box->button(QMessageBox::Cancel)->click();
                }
            });
            connect(closeCommand(sys),&QAction::triggered,this,[this]{ cycle["triggered"]=true; });
            button->click();
        }
        QTimer::singleShot(150,this,[this]{
            auto checks=cycle["checks"].toObject();
            checks["closeCommand"]=cycle["triggered"].toBool();
            if(customMenu) {
                cycle["customMenu"]=QJsonObject{{"declared",declared},{"business",customBusiness},{"close",customCloses}};
                checks["distinctActions"]=(movedMenu ? !declared : declared) && customBusiness==1 && customCloses==1;
                if(movedMenu)
                    cycle["movedMenu"]=QJsonObject{{"items",customSystem ? int(customSystem->actions().size()) : -1},
                        {"actionsRegistered",customDoc && customDoc->property("_macdows_mdi_commands_v1").isValid()},
                        {"lights",lampCount}};
            }
            if(extendMenu){
                extension["independent"]=requestedActions==2 && cycle["triggered"].toBool() && sameSystem();
                cycle["extension"]=extension;
            }
            if (cycle["cancelled"].toBool()) {
                checks["veto"]=document && document->isVisible() && document->isMaximized() &&
                    !QApplication::activeModalWidget() && checkMdi()["originalOff"].toBool() && checkMdi()["hit"].toBool();
            } else {
                checks["closed"]=!document || !document->isVisible();
                checks["handback"]=menu && menu->isVisible() && menu->actions()==originalMenu &&
                    !menu->cornerWidget(Qt::TopLeftCorner) && !menu->cornerWidget(Qt::TopRightCorner);
            }
            cycle["checks"]=checks;
            report();
        });
    }
    QJsonObject mainGeometry() const {
        auto *area=document ? document->mdiArea() : nullptr;
        auto *frame=area ? area->window() : nullptr;
        if (!frame || !frame->internalWinId() || !area->viewport()) return {};
        const auto hwnd=reinterpret_cast<HWND>(frame->internalWinId());
        MONITORINFO monitor{sizeof(monitor)};
        RECT outer{},client{};
        if(!GetMonitorInfoW(MonitorFromWindow(hwnd,MONITOR_DEFAULTTONEAREST),&monitor) ||
           !GetWindowRect(hwnd,&outer) || !GetClientRect(hwnd,&client)) return {};
        POINT origin{};
        ClientToScreen(hwnd,&origin);
        auto rect=[](const RECT &r) { return QJsonArray{int(r.left),int(r.top),int(r.right),int(r.bottom)}; };
        return {{"outer",rect(outer)},{"work",rect(monitor.rcWork)},{"client",rect(client)},
                {"origin",QJsonArray{int(origin.x),int(origin.y)}},{"height",frame->height()},
                {"viewport",QJsonArray{area->viewport()->width(),area->viewport()->height()}},
                {"dpi",int(GetDpiForWindow(hwnd))},{"maximized",bool(IsZoomed(hwnd))}};
    }
    QJsonObject documentState() const {
        auto *body=document ? document->widget() : nullptr;
        if(!body || !document->systemMenu()) return {};
        const auto rect=body->geometry();
        return {{"size",QJsonArray{document->width(),document->height()}},
                {"body",QJsonArray{rect.x(),rect.y(),rect.width(),rect.height()}},
                {"flags",int(document->windowFlags())},{"maximized",document->isMaximized()},
                {"documentModified",document->isWindowModified()},{"bodyModified",body->isWindowModified()},
                {"commands",int(document->systemMenu()->actions().size())}};
    }
    // The private Designer session has one generated blank document.
    // Open its built-in New Form command, then cancel without creating a form.
    QJsonObject checkPreview(QMainWindow *frame) {
        struct Watch final : QObject {
            QPointer<QWidget> preview;
            HWND main{};
            QEventLoop loop;
            QJsonObject result;
            void activate(HWND h, int step) {
                if(!preview || !preview->isVisible() || !QtFrameReady(h,{0xefa0,0xefa2,0xefa3}) ||
                   (GetWindowLongW(h,GWL_EXSTYLE)&WS_EX_LAYOUTRTL)) {
                    loop.quit();
                    return;
                }
                if(step==1) result["maximized"]=bool(IsZoomed(h));
                if(step==2) result["restored"]=!IsZoomed(h);
                SetActiveWindow(h);
                if(step<2) PostMessageW(h,WM_KEYDOWN,VK_RIGHT,0);
                PostMessageW(h,WM_KEYDOWN,VK_RETURN,0);
                SendMessageW(h,WM_SYSCOMMAND,SC_KEYMENU,0);
                if(step==2) {
                    result["red"]=true;
                    QTimer::singleShot(160,&loop,&QEventLoop::quit);
                } else QTimer::singleShot(160,this,[this,h,step]{activate(h,step+1);});
            }
            bool eventFilter(QObject *obj, QEvent *event) override {
                if(event->type()!=QEvent::Paint || !result.isEmpty()) return false;
                auto *w=qobject_cast<QWidget *>(obj);
                if(!w || !w->isWindow() || (w->windowType()!=Qt::Window && w->windowType()!=Qt::Dialog)) return false;
                auto h=reinterpret_cast<HWND>(w->internalWinId());
                if(!h || h==main) return false;
                preview=w;
                using namespace styler;
                const auto owned=GetWindow(h,GW_OWNER);
                result={{"type",klass(w)},{"flags",int(w->windowFlags())},{"style",int(GetWindowLongW(h,GWL_STYLE))},
                    {"ex",int(GetWindowLongW(h,GWL_EXSTYLE))},{"dialog",bool(qobject_cast<QDialog *>(w))},
                    {"items",GetMenuItemCount(GetMenu(h))},{"owner",owned==main},{"independent",!owned},
                    {"attached",GetPropW(h,OwnerProperty)==GetPropW(main,OwnerProperty)},
                    {"first",QtFrameReady(h,{0xefa0,0xefa2,0xefa3})},{"parentEnabled",bool(IsWindowEnabled(main))}};
                QTimer::singleShot(0,this,[this,h]{activate(h,0);});
                return false;
            }
        } watch;
        QAction *preview=nullptr;
        const QKeySequence key(QStringLiteral("Ctrl+R"));
        for(auto *section:menu->actions()) {
            if(!section->menu()) continue;
            for(auto *a:section->menu()->actions()) {
                if(!a->isEnabled() || !a->shortcuts().contains(key)) continue;
                if(preview && preview!=a) return {};
                preview=a;
            }
        }
        if(!preview) return {};
        watch.main=reinterpret_cast<HWND>(frame->internalWinId());
        qApp->installEventFilter(&watch);
        QTimer::singleShot(2500,&watch.loop,&QEventLoop::quit);
        QTimer::singleShot(0,&watch,[preview]{preview->trigger();});
        watch.loop.exec();
        qApp->removeEventFilter(&watch);
        watch.result["returned"]=(!watch.preview || !watch.preview->isVisible()) &&
            IsWindowEnabled(watch.main) && QtMainFrameReady(watch.main) && document &&
            document->mdiArea() && document->mdiArea()->subWindowList().size()==1 && !document->isWindowModified();
        if(watch.preview && watch.preview->isVisible()) watch.preview->close();
        return watch.result;
    }
    // Exercise the real second modal loop on the private desktop. Never accept settings.
    static QJsonObject checkProfile(QDialog *parent, HWND main) {
        auto *tabs=parent->findChild<QTabWidget *>();
        auto *list=parent->findChild<QListWidget *>();
        const int pages=tabs ? tabs->count() : list ? list->count() : 0;
        const int original=tabs ? tabs->currentIndex() : list ? list->currentRow() : -1;
        auto select=[&](int i) {
            if(tabs) tabs->setCurrentIndex(i);
            else if(list) list->setCurrentRow(i);
        };
        QPointer<QAbstractButton> add;
        for(int i=0;i<pages && !add;++i) {
            select(i);
            for(auto *b:parent->findChildren<QAbstractButton *>()) {
                if(!b->isVisible() || !b->isEnabled()) continue;
                if(b->toolTip()!=QStringLiteral("Add a profile") &&
                   b->toolTip()!=QStringLiteral("添加配置文件")) continue;
                for(auto *p=b->parentWidget();p && p!=parent;p=p->parentWidget())
                    if(klass(p).endsWith("::EmbeddedOptionsControl")) add=b;
            }
        }
        QJsonObject checks{{"pages",pages},{"add",bool(add)}};
        struct Profile final : QObject {
            HWND main{}, owner{};
            bool red{};
            QJsonObject result;
            bool eventFilter(QObject *object,QEvent *event) override {
                if(event->type()!=QEvent::Paint || !result.isEmpty()) return false;
                auto *d=qobject_cast<QDialog *>(object);
                if(!d || QApplication::activeModalWidget()!=d || !klass(d).endsWith("::DeviceProfileDialog")) return false;
                auto h=reinterpret_cast<HWND>(d->internalWinId());
                auto bar=GetMenu(h);
                result={{"type",klass(d)},{"first",QtDialogFrameReady(h)},{"items",GetMenuItemCount(bar)},
                    {"owner",GetWindow(h,GW_OWNER)==owner && GetPropW(h,styler::OwnerProperty)==GetPropW(main,styler::OwnerProperty)},
                    {"blocked",!IsWindowEnabled(owner) && !IsWindowEnabled(main)}};
                connect(d,&QDialog::rejected,this,[this]{result["rejected"]=true;});
                QTimer::singleShot(0,this,[this,dialog=QPointer<QDialog>(d),h,bar] {
                    if(!dialog || dialog!=QApplication::activeModalWidget()) return;
                    auto *box=dialog->findChild<QDialogButtonBox *>();
                    auto *cancel=box ? box->button(QDialogButtonBox::Cancel) : nullptr;
                    result["cancel"]=cancel && cancel->isVisible() && cancel->isEnabled();
                    for(auto *edit:dialog->findChildren<QLineEdit *>()) {
                        if(!edit->isVisible() || !edit->isEnabled() || edit->isReadOnly() || edit->text().isEmpty()) continue;
                        edit->selectAll();
                        auto text=edit->selectedText();
                        SendMessageW(h,WM_THEMECHANGED,0,0);
                        result["selection"]=!text.isEmpty() && text==edit->selectedText();
                        break;
                    }
                    result["sameRow"]=bar && GetMenu(h)==bar && QtDialogFrameReady(h);
                    if(red && result["sameRow"].toBool() && IsWindowEnabled(h)) {
                        result["action"]="red";
                        SetActiveWindow(h);
                        PostMessageW(h,WM_KEYDOWN,VK_RETURN,0);
                        SendMessageW(h,WM_SYSCOMMAND,SC_KEYMENU,0);
                        return;
                    }
                    if(!red && result["cancel"].toBool()) {
                        result["action"]="cancel";
                        cancel->click();
                    } else dialog->reject();
                });
                return false;
            }
        };
        for(bool red:{true,false}) {
            if(!add || !add->isEnabled() || !add->isVisible()) break;
            Profile observer;
            observer.main=main;
            observer.owner=reinterpret_cast<HWND>(parent->internalWinId());
            observer.red=red;
            auto row=GetMenu(observer.owner);
            qApp->installEventFilter(&observer);
            add->click();
            qApp->removeEventFilter(&observer);
            observer.result["returned"]=QApplication::activeModalWidget()==parent && IsWindowEnabled(observer.owner) &&
                !IsWindowEnabled(main) && row==GetMenu(observer.owner) && QtDialogFrameReady(observer.owner);
            checks[red ? "red" : "cancel"]=observer.result;
            if(!observer.result["returned"].toBool() || !observer.result["rejected"].toBool()) break;
        }
        if(original>=0) select(original);
        return checks;
    }
    QJsonObject checkNewDialog(QMainWindow *frame, bool preferences=false, bool red=false) {
        struct Observe final : QObject {
            QPointer<QDialog> dialog;
            QJsonObject result;
            bool preferences{}, red{};
            HWND main{};
            bool eventFilter(QObject *object,QEvent *event) override {
                if(event->type()!=QEvent::Paint || !result.isEmpty()) return false;
                auto *d=qobject_cast<QDialog *>(object);
                if(!d || d!=QApplication::activeModalWidget()) return false;
                dialog=d;
                const auto h=reinterpret_cast<HWND>(d->internalWinId());
                using namespace styler;
                result={{"type",d->metaObject()->className()},{"flags",int(d->windowFlags())},
                    {"style",int(GetWindowLongW(h,GWL_STYLE))},{"ex",int(GetWindowLongW(h,GWL_EXSTYLE))},
                    {"items",GetMenuItemCount(GetMenu(h))},{"first",QtDialogFrameReady(h)},
                    {"owner",GetWindow(h,GW_OWNER)==main && GetPropW(h,OwnerProperty)==GetPropW(main,OwnerProperty)},
                    {"parentBlocked",!IsWindowEnabled(main)}};
                QTimer::singleShot(0,this,[this] {
                    if(!dialog || dialog!=QApplication::activeModalWidget()) return;
                    auto *buttons=dialog->findChild<QDialogButtonBox *>();
                    QAbstractButton *cancel=nullptr;
                    // Designer can label this Close or Cancel, and may add
                    // a custom button. Use its declared reject role.
                    if(buttons) for(auto *button:buttons->buttons()) {
                        if(buttons->buttonRole(button)!=QDialogButtonBox::RejectRole) continue;
                        cancel=button;
                        break;
                    }
                    result["buttons"]=buttons ? int(buttons->buttons().size()) : 0;
                    result["cancel"]=cancel && cancel->isVisible() && cancel->isEnabled();
                    if(preferences) {
                        const auto hwnd=reinterpret_cast<HWND>(dialog->internalWinId());
                        auto row=GetMenu(hwnd);
                        auto *pages=dialog->findChild<QTabWidget *>();
                        auto *list=dialog->findChild<QListWidget *>();
                        auto *stack=dialog->findChild<QStackedWidget *>();
                        bool changed=false;
                        if(pages && pages->isVisible() && pages->count()>1) {
                            int first=pages->currentIndex();
                            pages->setCurrentIndex(first==0 ? 1 : 0);
                            changed=pages->currentIndex()!=first && pages->currentWidget()->isVisible();
                            pages->setCurrentIndex(first);
                            changed=changed && pages->currentIndex()==first;
                        } else if(list && stack && list->count()>1 && list->isVisible()) {
                            int first=list->currentRow(), before=stack->currentIndex();
                            list->setCurrentRow(first==0 ? 1 : 0);
                            changed=stack->currentIndex()!=before && stack->currentWidget()->isVisible();
                            list->setCurrentRow(first);
                            changed=changed && stack->currentIndex()==before;
                        }
                        result["pages"]=changed;
                        if(qEnvironmentVariableIntValue("WC_SURVEY_PROFILE")==1)
                            result["profile"]=Survey::checkProfile(dialog,main);
                        result["sameRow"]=row && row==GetMenu(hwnd) && QtDialogFrameReady(hwnd);
                        if(red && result["sameRow"].toBool() && dialog->isEnabled()) {
                            QObject::connect(dialog.data(),&QDialog::rejected,this,[this]{result["rejected"]=true;});
                            // Enter the native menu on this isolated dialog only.
                            SetActiveWindow(hwnd);
                            PostMessageW(hwnd,WM_KEYDOWN,VK_RETURN,0);
                            SendMessageW(hwnd,WM_SYSCOMMAND,SC_KEYMENU,0);
                            return;
                        }
                    }
                    if(result["cancel"].toBool()) cancel->click();
                    else dialog->reject();
                });
                return false;
            }
        } observe;
        QAction *create=nullptr;
        for(auto *section:menu->actions()) {
            if(!section->menu()) continue;
            for(auto *item:section->menu()->actions()) {
                if(!item->isEnabled()) continue;
                if(preferences) {
                    const auto text=item->text().remove('&').remove('.').remove(QChar(0x2026)).trimmed();
                    if(item->menuRole()!=QAction::PreferencesRole && text!="Preferences" &&
                       text!=QStringLiteral("首选项") && text!=QStringLiteral("偏好设置")) continue;
                } else if(!item->shortcuts().contains(QKeySequence(QKeySequence::New))) continue;
                if(create && create!=item) return {};
                create=item;
            }
        }
        if(!create) return {};
        observe.preferences=preferences;
        observe.red=red;
        observe.main=reinterpret_cast<HWND>(frame->internalWinId());
        qApp->installEventFilter(&observe);
        create->trigger();
        qApp->removeEventFilter(&observe);
        observe.result["returned"]=!QApplication::activeModalWidget() && IsWindowEnabled(observe.main) &&
            QtMainFrameReady(observe.main) && document && document->mdiArea() &&
            document->mdiArea()->subWindowList().size()==1 && !document->isWindowModified();
        return observe.result;
    }
    // No product library is loaded by this observer. The desktop controller
    // must discover the frame and release it again before the test ends.
    void controllerCheck(QMainWindow *frame) {
        using namespace styler;
        const auto hwnd=reinterpret_cast<HWND>(frame->internalWinId());
        auto owner=static_cast<HWND>(GetPropW(hwnd,OwnerProperty));
        auto parent=static_cast<HWND>(GetPropW(owner,HostParentProperty));
        DWORD pid{};
        GetWindowThreadProcessId(parent,&pid);
        const auto module=qEnvironmentVariable("WC_TEST_WIDGET_MODULE");
        const bool loaded=!module.isEmpty() && GetModuleHandleW(module.toStdWString().c_str());
        cycle["module"]=module;
        cycle["loaded"]=loaded;
        cycle["owner"]=bool(pid && pid==DWORD(qEnvironmentVariableIntValue("WC_DOCK_PID")));
        cycle["timing"]=int(quintptr(GetPropW(hwnd,AttachTimingProperty)));
        cycle["nativeFrame"]=QtMainFrameReady(hwnd);
        cycle["mainStyle"]=int(GetWindowLongW(hwnd,GWL_STYLE));
        cycle["mainItems"]=GetMenuItemCount(GetMenu(hwnd));
        cycle["mainFirst"]=firstMain.value(hwnd,false);
        cycle["mainFlags"]=int(frame->windowFlags());
        cycle["mainEx"]=int(GetWindowLongW(hwnd,GWL_EXSTYLE));
        cycle["mainPending"]=IsOriginalTitlePending(hwnd);
        cycle["mainAdapter"]=int(quintptr(GetPropW(hwnd,InlineProperty)));
        cycle["genericAbsent"]=!GetModuleHandleW(L"WindowChangerMdi.dll");
        cycle["startup"]=changes;
        cycle["normal"]=checkDocument();
        cycle["initialState"]=documentState();
        cycle["frameEvents"]=frameEvents;
        cycle["approved"]=bool(GetPropW(parent,AutomaticDialogsProperty)==parent && parent);
        cycle["first"]=false;
        for(const auto &value:changes) {
            const auto change=value.toArray();
            if(change.at(0)=="QMdiSubWindow" && change.at(1).toInt()==QEvent::Paint) {
                cycle["first"]=change.at(5).toBool();
                break;
            }
        }
        auto all=[](const QJsonObject &data,int count) {
            if(data.size()!=count) return false;
            for(auto it=data.begin();it!=data.end();++it) if(!it.value().toBool()) return false;
            return true;
        };
        auto *sys=document->systemMenu();
        const auto sample=QFileInfo(output).absolutePath()+"/WindowChangerBlank.ui";
        if(!QFileInfo::exists(sample) || !QCoreApplication::arguments().contains(QDir::toNativeSeparators(sample),Qt::CaseInsensitive) ||
           !sys || !document->widget() || document->isWindowModified() || document->widget()->isWindowModified() ||
           document->mdiArea()->subWindowList().size()!=1 || QApplication::activeModalWidget() ||
           !cycle["owner"].toBool() || !cycle["approved"].toBool() || !cycle["nativeFrame"].toBool() ||
           !cycle["genericAbsent"].toBool() || !cycle["first"].toBool() ||
           !loaded || !all(cycle["normal"].toObject(),6)) return report();
        controller=OpenProcess(SYNCHRONIZE,FALSE,pid);
        if(!controller) return report();
        const auto actions=sys->actions();
        originalMenu=menu->actions();
        const bool scopedColors=qEnvironmentVariableIntValue("WC_SURVEY_SCOPED_SHEET")==1;
        const bool pageColors=qEnvironmentVariableIntValue("WC_SURVEY_PAGE_SHEET")==1;
        if(scopedColors || pageColors) {
            auto *area=document->mdiArea();
            QPointer<QWidget> row=document->layout()->menuBar();
            const auto saved=area->styleSheet();
            auto sample=[&](const QString &sheet) {
                area->setStyleSheet(sheet);
                document->repaint();
                return row && document->layout()->menuBar()==row && all(checkDocument(),6) &&
                       sys==document->systemMenu() && actions==sys->actions() && originalMenu==menu->actions();
            };
            if(scopedColors) {
                QPointer<QLineEdit> field=document->findChild<QLineEdit *>("scopeEntry");
                if(!field || field->text()!="kept") return report();
                const auto before=field->palette().color(QPalette::Text);
                const QColor color("#2657ac");
                cycle["scopedColor"]=sample(saved+" /* document fields */ QMdiSubWindow QWidget > "
                                            "QLineEdit#scopeEntry { color: #2657ac }") && field &&
                    before!=color && field->palette().color(QPalette::Text)==color && field->text()=="kept";
                cycle["scopedRestore"]=sample(saved) && field && field->palette().color(QPalette::Text)==before &&
                    field->text()=="kept";
                if(!cycle["scopedColor"].toBool() || !cycle["scopedRestore"].toBool()) return report();
            }
            if(pageColors) {
                cycle["pageColors"]=sample(saved+" QTabWidget, QTabBar::tab:selected { color: #135 } "
                                                "QHeaderView::section:hover { background-color: #cef }");
                cycle["pageRestore"]=sample(saved);
                if(!cycle["pageColors"].toBool() || !cycle["pageRestore"].toBool()) return report();
            }
        }
        if(qEnvironmentVariableIntValue("WC_SURVEY_DIALOG")==1)
            cycle["dialog"]=checkNewDialog(frame);
        if(qEnvironmentVariableIntValue("WC_SURVEY_PROFILE")==1)
            cycle["settings"]=checkNewDialog(frame,true,false);
        if(qEnvironmentVariableIntValue("WC_SURVEY_PREVIEW")==1)
            cycle["preview"]=checkPreview(frame);
        if(qEnvironmentVariableIntValue("WC_SURVEY_PREFERENCES")==1) {
            auto first=checkNewDialog(frame,true,true);
            QJsonObject both{{"red",first}};
            if(first.value("returned").toBool() && first.value("rejected").toBool())
                both["reopen"]=checkNewDialog(frame,true,false);
            cycle["preferences"]=both;
        }
        checking=true;
        qApp->installEventFilter(this);
        document->showMaximized();
        QTimer::singleShot(180,this,[this,hwnd,actions,all] {
            checking=false;
            qApp->removeEventFilter(this);
            cycle["maximized"]=checkMdi();
            cycle["maximizedState"]=documentState();
            cycle["geometry"]=mainGeometry();
            cycle["mainWithDocument"]=QtMainFrameReady(hwnd) && menu && menu->actions()==originalMenu;
            if(!cycle["mainWithDocument"].toBool() || !all(cycle["maximized"].toObject(),7)) return report();
            auto *ended=new QWinEventNotifier(controller,this);
            connect(ended,&QWinEventNotifier::activated,this,[this,hwnd,actions,ended] {
                ended->setEnabled(false);
                QTimer::singleShot(120,this,[this,hwnd,actions] {
                    auto *controls=document ? document->maximizedButtonsWidget() : nullptr;
                    cycle["returned"]=controls && menu && controls->isVisible() && controls->isEnabled() &&
                        controls==menu->cornerWidget(Qt::TopRightCorner) &&
                        document->maximizedSystemMenuIconWidget()==menu->cornerWidget(Qt::TopLeftCorner) &&
                        menu->actions()==originalMenu && !GetPropW(hwnd,OwnerProperty) &&
                        !GetPropW(hwnd,OwnerLeaseProperty) && !GetPropW(hwnd,AdapterProperty) &&
                        QtMainFrameReturned(hwnd);
                    if(!cycle["returned"].toBool()) return report();
                    document->showNormal();
                    QTimer::singleShot(120,this,[this,actions] {
                        cycle["restoredState"]=documentState();
                        QFile reference(qEnvironmentVariable("WC_MDI_REFERENCE"));
                        if(!reference.open(QFile::ReadOnly)) return report();
                        const auto stock=QJsonDocument::fromJson(reference.readAll()).object()["cycle"].toObject();
                        // A different nonclient row height changes the available
                        // viewport, never the document's own margins or commands.
                        const auto original=stock["geometry"].toObject(), current=cycle["geometry"].toObject();
                        auto maximized=[](const QJsonObject &sample) {
                            auto state=sample["maximizedState"].toObject();
                            auto view=sample["geometry"].toObject()["viewport"].toArray();
                            if(view.size()!=2 || view!=state["size"].toArray() ||
                               QJsonArray{0,0,view.at(0),view.at(1)}!=state["body"].toArray()) return QJsonObject{};
                            state.remove("size");
                            state.remove("body");
                            return state;
                        };
                        const auto before=maximized(stock), now=maximized(cycle);
                        const auto delta=[](const QJsonObject &geometry) {
                            const auto r=geometry["client"].toArray(), origin=geometry["origin"].toArray();
                            return r.size()==4 && origin.size()==2 ? origin.at(1).toInt()+r.at(3).toInt() : -1;
                        };
                        bool matched=!before.isEmpty() && before==now && !original.isEmpty() &&
                            original["work"]==current["work"] && original["outer"]==current["outer"] &&
                            original["dpi"]==current["dpi"] && original["maximized"]==current["maximized"] &&
                            delta(original)>=0 && delta(original)==delta(current) &&
                            original["viewport"].toArray().at(0)==current["viewport"].toArray().at(0) &&
                            qAbs(original["height"].toInt()-current["height"].toInt())<=4;
                        for(const auto *phase:{"initialState","restoredState"})
                            matched=matched && !stock[phase].toObject().isEmpty() && stock[phase]==cycle[phase];
                        cycle["matchesStock"]=matched;
                        cycle["restoredLayout"]=document && document->layout() && document->widget() &&
                            !document->isMaximized() && !document->layout()->menuBar() &&
                            !document->testAttribute(Qt::WA_LayoutOnEntireRect) &&
                            document->widget()->geometry()==document->contentsRect() &&
                            document->systemMenu() && document->systemMenu()->actions()==actions;
                        if(observeDocks) {
                            int returned=0;
                            for(const auto &item:originals) if(item.returned(sampleMain)) ++returned;
                            docks["returned"]=returned;
                            bool ok=returned>0 && returned==firstPanel.size() && returned==originals.size();
                            for(const auto *key:{"first","left","float","nativeOff","systemMenu","vertical",
                                    "horizontal","redock","closed","reopened","originalOff","document"})
                                ok=ok && docks[key].toBool();
                            cycle["panels"]=ok;
                        }
                        cycle["pass"]=matched && cycle["restoredLayout"].toBool() &&
                            (!observeDocks || cycle["panels"].toBool());
                        report();
                    });
                });
            });
            auto stop=OpenEventW(EVENT_MODIFY_STATE,FALSE,qEnvironmentVariable("WC_DOCK_STOP").toStdWString().c_str());
            if(!stop) return report();
            const bool sent=SetEvent(stop);
            CloseHandle(stop);
            if(!sent) report();
        });
    }
    // The default check is passive. The separate late-show case operates
    // only the standard view action of one previously unpainted dock.
    const bool latePanel=qEnvironmentVariableIntValue("WC_SURVEY_LATE_PANEL")==1;
    PanelIdentity hiddenPanel;
    int latePaints{}, badLatePaints{};
    QPointer<QWidget> previewBody;
    QPointer<QMenu> previewMenu;
    QList<QAction *> previewCommands;
    QJsonObject inspectPreview() {
        auto state=checkDocument();
        auto *row=document && document->layout() ? document->layout()->menuBar() : nullptr;
        auto *line=row ? row->layout() : nullptr;
        if(!line || line->count()!=6) return state;
        // The original MDI resize border remains outside the layout.
        bool keys=true;
        QJsonArray inputs;
        state["layoutLeft"]=line->contentsRect().left();
        state["border"]=document->contentsMargins().left();
        for(int i=0;i<3;++i) {
            auto *key=qobject_cast<QAbstractButton *>(line->itemAt(i)->widget());
            if(!key) return state;
            const bool hit=row->childAt(key->mapTo(row,key->rect().center()))==key;
            inputs.append(QJsonArray{key->x(),key->isVisible(),key->isEnabled(),hit});
            if(!hit || !key->isEnabled() || !key->isVisible()) keys=false;
            if(!i && (key->x()!=line->contentsRect().left() || key->x()!=document->contentsMargins().left()+8))
                keys=false;
        }
        state["inputs"]=inputs;
        state["threeKeys"]=keys;
        state["unchanged"]=document && previewBody && document->widget()==previewBody &&
            previewMenu && document->systemMenu()==previewMenu && previewMenu->actions()==previewCommands &&
            !document->isWindowModified();
        state["pass"]=keys && state["role"].toBool() && state["unchanged"].toBool() && state["left"].toBool() &&
            state["disabled"].toBool() && state["frame"].toBool() && state["hit"].toBool();
        return state;
    }
    bool managedPanelHost(HWND hwnd,DWORD &pid) {
        using namespace styler;
        auto owner=static_cast<HWND>(GetPropW(hwnd,OwnerProperty));
        auto parent=static_cast<HWND>(GetPropW(owner,HostParentProperty));
        GetWindowThreadProcessId(parent,&pid);
        auto module=qEnvironmentVariable("WC_TEST_WIDGET_MODULE");
        bool managed=parent && GetPropW(parent,AutomaticDialogsProperty)==parent &&
            pid && pid==DWORD(qEnvironmentVariableIntValue("WC_DOCK_PID")) &&
            !module.isEmpty() && GetModuleHandleW(module.toStdWString().c_str()) &&
            !GetModuleHandleW(L"WindowChangerMdi.dll") && QtMainFrameReady(hwnd);
        cycle["managed"]=managed;
        cycle["module"]=module;
        return managed;
    }
    QSet<QDockWidget *> peersOf(QDockWidget *dock) const {
        const auto others=sampleMain->tabifiedDockWidgets(dock);
        return {others.cbegin(),others.cend()};
    }
    bool sameDockGroup(bool released) const {
        if(!sampleMain || QApplication::activeModalWidget() ||
           sampleMain->findChildren<QToolBar *>().size()!=bars.size()) return false;
        for(const auto &bar:bars)
            if(!bar.first || bar.first->actions()!=bar.second) return false;
        for(const auto &entry:visits) {
            const auto &id=entry.id;
            auto *dock=id.panel.data();
            if(!dock || !id.view || !id.body || dock->parentWidget()!=sampleMain ||
               dock->toggleViewAction()!=id.view || dock->widget()!=id.body ||
               dock->isHidden()!=entry.hidden || id.view->isChecked()!=entry.checked ||
               dock->visibleRegion().isEmpty()==entry.selected ||
               sampleMain->dockWidgetArea(dock)!=entry.area || peersOf(dock)!=entry.peers ||
               (released && !id.returned(sampleMain))) return false;
        }
        return true;
    }
    void visitDock(HWND hwnd,DWORD pid,QPointer<QWidget> content,int index) {
        if(!sampleMain || QApplication::activeModalWidget()) return report();
        if(index==visits.size()) {
            for(const auto &entry:visits) {
                if(!entry.id.panel || !entry.id.view) return report();
                if(entry.hidden && !entry.id.panel->isHidden()) entry.id.view->trigger();
            }
            for(const auto &entry:visits)
                if(entry.selected && entry.id.panel && entry.id.panel->visibleRegion().isEmpty())
                    entry.id.panel->raise();
            QTimer::singleShot(180,this,[this,hwnd,pid,content] {
                qApp->removeEventFilter(this);
                if(!sampleMain) return report();
                bool restored=sameDockGroup(false);
                bool ok=restored && activations>=2 && !badDockPaints && !bars.isEmpty();
                for(const auto &item:checks) ok=ok && item.toObject()["pass"].toBool();
                cycle["visit"]=QJsonObject{{"total",int(visits.size())},{"checks",checks},
                    {"tabActivations",activations},{"badPaints",badDockPaints},{"toolbars",int(bars.size())},
                    {"originalSelection",restored},{"pass",ok}};
                finishPanels(hwnd,pid,content);
            });
            return;
        }
        const auto &entry=visits.at(index);
        auto *dock=entry.id.panel.data();
        if(!dock || !entry.id.view) return report();
        const int before=visitPaints.value(dock);
        if(entry.hidden) entry.id.view->trigger();
        if(entry.id.panel && !entry.selected) entry.id.panel->raise();
        QTimer::singleShot(160,this,[this,hwnd,pid,content,index,before] {
            const auto &item=visits.at(index);
            auto *d=item.id.panel.data();
            if(!d || !sampleMain) return report();
            const int paints=visitPaints.value(d);
            const bool shown=!d->visibleRegion().isEmpty();
            const bool ok=shown && firstPanel.value(d) && stockPanel(d) && paints>0 &&
                (item.selected || paints>before) && item.id.view && item.id.view->isEnabled() &&
                d->toggleViewAction()==item.id.view && d->widget()==item.id.body &&
                sampleMain->dockWidgetArea(d)==item.area;
            checks.append(QJsonObject{{"selected",item.selected},{"hidden",item.hidden},
                {"peers",int(item.peers.size())},{"shown",shown},{"first",firstPanel.value(d)},
                {"paints",paints},{"newPaints",paints-before},{"pass",ok}});
            visitDock(hwnd,pid,content,index+1);
        });
    }
    void startDockVisit(HWND hwnd,DWORD pid,QPointer<QWidget> content) {
        const auto panels=sampleMain->findChildren<QDockWidget *>(QString(),Qt::FindDirectChildrenOnly);
        for(auto *dock:panels) {
            PanelIdentity id{dock,dock->widget(),
                dock->findChild<QAbstractButton *>("qt_dockwidget_closebutton",Qt::FindDirectChildrenOnly),
                dock->findChild<QAbstractButton *>("qt_dockwidget_floatbutton",Qt::FindDirectChildrenOnly),
                dock->toggleViewAction()};
            if(!id.body || !id.close || !id.toggle || !id.view || dock->isFloating()) return report();
            DockEntry entry{id,peersOf(dock),sampleMain->dockWidgetArea(dock),
                !dock->visibleRegion().isEmpty(),dock->isHidden(),id.view->isChecked()};
            if(entry.selected) visits.prepend(entry);
            else visits.append(entry);
        }
        for(auto *bar:sampleMain->findChildren<QToolBar *>()) bars.append({bar,bar->actions()});
        connect(sampleMain,&QMainWindow::tabifiedDockWidgetActivated,this,[this](QDockWidget *) { ++activations; });
        qApp->installEventFilter(this);
        visitDock(hwnd,pid,content,0);
    }
    void panelStartup() {
        using namespace styler;
        cycle["pass"]=false;
        for(auto *window:QApplication::topLevelWidgets()) {
            auto *frame=qobject_cast<QMainWindow *>(window);
            if(!frame || !frame->isVisible()) continue;
            if(sampleMain) return report();
            sampleMain=frame;
        }
        if(!sampleMain || QApplication::activeModalWidget()) return report();
        auto hwnd=reinterpret_cast<HWND>(sampleMain->internalWinId());
        DWORD pid{};
        const bool managed=managedPanelHost(hwnd,pid);
        menu=qobject_cast<QMenuBar *>(sampleMain->menuWidget());
        if(!menu || !managed) return report();
        originalMenu=menu->actions();
        QPointer<QWidget> content=sampleMain->centralWidget();
        if(visitGroup) return startDockVisit(hwnd,pid,content);
        if(!latePanel) return finishPanels(hwnd,pid,content);
        const auto panels=sampleMain->findChildren<QDockWidget *>(QString(),Qt::FindDirectChildrenOnly);
        for(auto *panel:panels) {
            if(!panel->isHidden()) continue;
            if(hiddenPanel.panel || firstPanel.contains(panel) || panel->isFloating() ||
               !panel->features().testFlag(QDockWidget::DockWidgetClosable) ||
               panel->features().testFlag(QDockWidget::DockWidgetVerticalTitleBar)) return report();
            hiddenPanel={panel,panel->widget(),
                panel->findChild<QAbstractButton *>("qt_dockwidget_closebutton",Qt::FindDirectChildrenOnly),
                panel->findChild<QAbstractButton *>("qt_dockwidget_floatbutton",Qt::FindDirectChildrenOnly),
                panel->toggleViewAction()};
        }
        auto *view=hiddenPanel.view.data();
        cycle["firstBeforeShow"]=int(firstPanel.size());
        cycle["unpainted"]=bool(hiddenPanel.panel);
        cycle["viewAvailable"]=view && view->isCheckable() && !view->isChecked() && view->isEnabled() && view->isVisible();
        if(!cycle["viewAvailable"].toBool() || !hiddenPanel.body || !hiddenPanel.close || !hiddenPanel.toggle ||
           firstPanel.size()+1!=panels.size() || !sampleMain->isEnabled()) return report();
        if(preview) {
            const auto docs=hiddenPanel.panel->findChildren<QMdiSubWindow *>();
            if(docs.size()!=1 || !docs.first()->widget() || !docs.first()->systemMenu() ||
               docs.first()->isVisible() || previewPaints.contains(docs.first())) return report();
            document=docs.first();
            previewBody=document->widget();
            previewMenu=document->systemMenu();
            previewCommands=previewMenu->actions();
        }
        qApp->installEventFilter(this);
        view->trigger();
        QTimer::singleShot(220,this,[this,hwnd,pid,content] {
            qApp->removeEventFilter(this);
            auto *panel=hiddenPanel.panel.data();
            if(preview) cycle["previewShown"]=inspectPreview();
            cycle["latePaints"]=latePaints;
            cycle["badLatePaints"]=badLatePaints;
            cycle["revealed"]=sampleMain && panel && panel->parentWidget()==sampleMain && panel->isVisible() &&
                !panel->isFloating() && panel->widget()==hiddenPanel.body && hiddenPanel.view &&
                hiddenPanel.view->isChecked() && panel->toggleViewAction()==hiddenPanel.view &&
                firstPanel.value(panel) && stockPanel(panel) && latePaints>0 && !badLatePaints;
            if(!sampleMain || !IsWindow(hwnd) || QApplication::activeModalWidget()) return report();
            if(previewFloat && cycle["previewShown"].toObject()["pass"].toBool() && cycle["revealed"].toBool())
                return floatPreview(hwnd,pid,content,0);
            if(previewMax && cycle["previewShown"].toObject()["pass"].toBool() && cycle["revealed"].toBool())
                return maximizePreview(hwnd,pid,content,false);
            finishPanels(hwnd,pid,content);
        });
    }
    const bool transferMax=preview && qEnvironmentVariableIntValue("WC_SURVEY_PREVIEW_TRANSFER")==1;
    bool tracingFloat{};
    int previewFloatPaints{}, badFloatPaints{};
    void floatPreview(HWND hwnd,DWORD pid,QPointer<QWidget> content,int step) {
        auto *panel=hiddenPanel.panel.data();
        auto finish=[this,hwnd,pid,content](bool ok) {
            tracingFloat=checking=false;
            qApp->removeEventFilter(this);
            cycle["floatPass"]=ok && previewFloatPaints && !badFloatPaints && !badLatePaints;
            cycle["floatPaints"]=previewFloatPaints;
            cycle["badFloatPaints"]=badFloatPaints;
            cycle["latePaints"]=latePaints;
            cycle["badLatePaints"]=badLatePaints;
            finishPanels(hwnd,pid,content);
        };
        if(!panel || !document || !menu || !sampleMain || QApplication::activeModalWidget()) return finish(false);
        if(step==0) {
            tracingFloat=true;
            qApp->installEventFilter(this);
        } else {
            const char *names[]={"floating","floatingMax","floatingAgain","redocked"};
            const char *transfers[]={"dockedMax","floatingMax","redockedMax","redocked"};
            const bool merged=transferMax && (step==1 || step==3);
            auto state=floatState(panel);
            const auto title=merged ? previewMerged() : inspectPreview();
            state["title"]=title;
            state["panel"]=stockPanel(panel) && hiddenPanel.view && hiddenPanel.view->isChecked() &&
                panel->widget()==hiddenPanel.body && panel->toggleViewAction()==hiddenPanel.view;
            const bool local=state["mainMenu"].toBool() && !document->maximizedButtonsWidget() &&
                !document->maximizedSystemMenuIconWidget();
            state["pass"]=title["pass"].toBool() && state["panel"].toBool() && state["samePanel"].toBool() &&
                (merged || local) && menu->actions()==originalMenu && document->isMaximized()==(merged || step==2) &&
                panel->isFloating()==(transferMax ? step==2 : step!=4) && state["fills"].toBool() && !originalPaint;
            cycle[(transferMax ? transfers : names)[step-1]]=state;
            if(!state["pass"].toBool() || step==4) return finish(step==4 && state["pass"].toBool());
        }
        auto *row=panel->titleBarWidget();
        auto *line=row ? row->layout() : nullptr;
        const bool toggle=transferMax ? (step==1 || step==2) : (step==0 || step==3);
        auto *button=toggle ? (line && line->count()==3 ?
            qobject_cast<QToolButton *>(line->itemAt(2)->widget()) : nullptr) : previewGreen(transferMax && step==3);
        checking=transferMax;
        lightPaint=originalPaint=false;
        if(!button || !button->isVisible() || !button->isEnabled()) return finish(false);
        button->click();
        QTimer::singleShot(160,this,[this,hwnd,pid,content,step] { floatPreview(hwnd,pid,content,step+1); });
    }
    QPointer<QWidget> savedPreviewGroup, savedPreviewIcon;
    QAbstractButton *previewGreen(bool maximized) const {
        if(!document || !document->layout() || !menu) return nullptr;
        auto *row=maximized ? menu->cornerWidget(Qt::TopLeftCorner) : document->layout()->menuBar();
        auto *line=row ? row->layout() : nullptr;
        return line && line->count()==(maximized ? 4 : 6) ?
            qobject_cast<QAbstractButton *>(line->itemAt(2)->widget()) : nullptr;
    }
    QJsonObject previewMerged() {
        auto state=checkMdi();
        state.remove("closeOnly"); // this fixture has all three commands
        if(!document || !menu || !previewGreen(true)) return state;
        auto *row=menu->cornerWidget(Qt::TopLeftCorner);
        bool keys=row && document->isMaximized() && !document->layout()->menuBar();
        for(int i=0;keys && i<3;++i) {
            auto *key=qobject_cast<QAbstractButton *>(row->layout()->itemAt(i)->widget());
            keys=key && key->isEnabled() && key->isVisible() && (i || key->x()==8) &&
                menu->childAt(key->mapTo(menu,key->rect().center()))==key;
        }
        state["keys"]=keys;
        state["panel"]=hiddenPanel.panel && stockPanel(hiddenPanel.panel) && hiddenPanel.view &&
            hiddenPanel.view->isChecked() && hiddenPanel.panel->widget()==hiddenPanel.body;
        state["body"]=previewBody && previewBody==document->widget() && previewMenu &&
            document->systemMenu()==previewMenu && previewMenu->actions()==previewCommands &&
            !document->isWindowModified();
        bool pass=true;
        for(const char *name:{"corner","left","hit","originalOff","menu","paint","keys","panel","body"})
            pass=pass && state[name].toBool();
        state["pass"]=pass;
        return state;
    }
    void maximizePreview(HWND hwnd,DWORD pid,QPointer<QWidget> content,bool leaving) {
        auto *green=previewGreen(false);
        if(!green || !green->isEnabled() || !green->isVisible()) return finishPanels(hwnd,pid,content);
        originalPaint=lightPaint=false;
        checking=true;
        qApp->installEventFilter(this);
        green->click();
        QTimer::singleShot(160,this,[this,hwnd,pid,content,leaving] {
            checking=false;
            qApp->removeEventFilter(this);
            const auto merged=previewMerged();
            cycle[leaving ? "previewAtExit" : "previewMerged"]=merged;
            cycle[leaving ? "exitState" : "mergedState"]=previewState();
            if(!document || !merged["pass"].toBool()) return finishPanels(hwnd,pid,content);
            if(leaving) {
                savedPreviewGroup=document->maximizedButtonsWidget();
                savedPreviewIcon=document->maximizedSystemMenuIconWidget();
                return finishPanels(hwnd,pid,content);
            }
            previewGreen(true)->click();
            QTimer::singleShot(160,this,[this,hwnd,pid,content] {
                const auto normal=inspectPreview();
                cycle["previewAgain"]=normal;
                if(!normal["pass"].toBool() || !menu || menu->actions()!=originalMenu ||
                   menu->cornerWidget(Qt::TopLeftCorner) || menu->cornerWidget(Qt::TopRightCorner))
                    return finishPanels(hwnd,pid,content);
                maximizePreview(hwnd,pid,content,true);
            });
        });
    }
    void finishPanels(HWND hwnd,DWORD pid,QPointer<QWidget> content) {
        using namespace styler;
        cycle["oldPaints"]=oldPaints;
        cycle["firstPaintCount"]=int(firstPanel.size());
        int visible=0, first=0, current=0;
        auto panels=sampleMain->findChildren<QDockWidget *>(QString(),Qt::FindDirectChildrenOnly);
        for(auto *panel:panels) {
            if(!panel->isVisible()) continue;
            ++visible;
            if(firstPanel.value(panel)) ++first;
            if(stockPanel(panel)) ++current;
            originals.append(PanelIdentity{panel,panel->widget(),
                panel->findChild<QAbstractButton *>("qt_dockwidget_closebutton",Qt::FindDirectChildrenOnly),
                panel->findChild<QAbstractButton *>("qt_dockwidget_floatbutton",Qt::FindDirectChildrenOnly),
                panel->toggleViewAction()});
        }
        cycle["panels"]=int(panels.size());
        cycle["visible"]=visible;
        cycle["firstWithLights"]=first;
        cycle["currentWithLights"]=current;
        controller=OpenProcess(SYNCHRONIZE,FALSE,pid);
        if(!controller) return report();
        auto *ended=new QWinEventNotifier(controller,this);
        connect(ended,&QWinEventNotifier::activated,this,[this,hwnd,ended,content,visible,first,current] {
            ended->setEnabled(false);
            if(previewMax && document) {
                cycle["previewReleasedState"]=previewState();
                cycle["cornersRestored"]=menu && savedPreviewGroup && savedPreviewIcon &&
                    menu->cornerWidget(Qt::TopRightCorner)==savedPreviewGroup &&
                    menu->cornerWidget(Qt::TopLeftCorner)==savedPreviewIcon &&
                    savedPreviewGroup->isEnabled() && savedPreviewGroup->isVisible() &&
                    savedPreviewIcon->isVisible() && document->isMaximized();
                document->showNormal();
            }
            QTimer::singleShot(150,this,[this,hwnd,content,visible,first,current] {
                if(previewMax) cycle["previewFinalState"]=previewState();
                int returned=0;
                for(const auto &item:originals) if(item.returned(sampleMain)) ++returned;
                cycle["returned"]=returned;
                cycle["unchanged"]=sampleMain && content && sampleMain->centralWidget()==content &&
                    menu && sampleMain->menuWidget()==menu && !originalMenu.isEmpty() && menu->actions()==originalMenu;
                cycle["released"]=IsWindow(hwnd) && !GetPropW(hwnd,OwnerProperty) &&
                    !GetPropW(hwnd,OwnerLeaseProperty) && !GetPropW(hwnd,AdapterProperty) &&
                    QtMainFrameReturned(hwnd);
                if(preview) {
                    cycle["previewRestored"]=document && document->isVisible() && previewBody &&
                        document->widget()==previewBody && document->layout() && !document->layout()->menuBar() &&
                        !document->testAttribute(Qt::WA_LayoutOnEntireRect) &&
                        document->widget()->geometry()==document->contentsRect() && previewMenu &&
                        document->systemMenu()==previewMenu && previewMenu->actions()==previewCommands;
                }
                if(latePanel && hiddenPanel.returned(sampleMain) && hiddenPanel.view->isChecked()) {
                    hiddenPanel.view->trigger();
                    cycle["hiddenAgain"]=hiddenPanel.panel && hiddenPanel.panel->isHidden() &&
                        hiddenPanel.view && !hiddenPanel.view->isChecked() && hiddenPanel.returned(sampleMain);
                }
                if(visitGroup) {
                    auto visit=cycle["visit"].toObject();
                    visit["returned"]=sameDockGroup(true);
                    cycle["visit"]=visit;
                }
                cycle["pass"]=(!visitGroup || (cycle["visit"].toObject()["pass"].toBool() &&
                    cycle["visit"].toObject()["returned"].toBool())) && visible>0 && visible==first && first==current && current==returned &&
                    !oldPaints && cycle["unchanged"].toBool() && cycle["released"].toBool() &&
                    (!previewFloat || cycle["floatPass"].toBool()) &&
                    (!previewMax || (cycle["previewMerged"].toObject()["pass"].toBool() &&
                        cycle["previewAgain"].toObject()["pass"].toBool() &&
                        cycle["previewAtExit"].toObject()["pass"].toBool() && cycle["cornersRestored"].toBool())) &&
                    (!preview || (cycle["previewFirst"].toObject()["pass"].toBool() &&
                        cycle["previewShown"].toObject()["pass"].toBool() && cycle["previewRestored"].toBool())) &&
                    (!latePanel || (cycle["revealed"].toBool() && cycle["hiddenAgain"].toBool() &&
                        visible==cycle["panels"].toInt()));
                report();
            });
        });
        if(!signalDriver()) report();
    }
    // Inspect only the generated form. Use the original panel view action.
    // Do not force a subwindow to show or choose a page on the host's behalf.
    QJsonObject previewAction;
    const bool previewMax=preview && qEnvironmentVariableIntValue("WC_SURVEY_PREVIEW_MAX")==1;
    const bool previewFloat=preview && qEnvironmentVariableIntValue("WC_SURVEY_PREVIEW_FLOAT")==1;
    QJsonObject previewState() {
        if(!document || !document->mdiArea()) return {};
        auto *area=document->mdiArea();
        auto *inner=qobject_cast<QMainWindow *>(area->parentWidget());
        auto *outer=qobject_cast<QMainWindow *>(area->window());
        auto *buttons=document->maximizedButtonsWidget();
        auto *icon=document->maximizedSystemMenuIconWidget();
        auto describe=[buttons,icon](QMainWindow *frame) {
            auto *bar=frame ? qobject_cast<QMenuBar *>(frame->menuWidget()) : nullptr;
            auto *left=bar ? bar->cornerWidget(Qt::TopLeftCorner) : nullptr;
            auto *right=bar ? bar->cornerWidget(Qt::TopRightCorner) : nullptr;
            return QJsonObject{{"bar",klass(bar)},{"left",klass(left)},{"right",klass(right)},
                {"visible",bar && bar->isVisible()},{"actions",bar ? int(bar->actions().size()) : 0},
                {"icon",icon && left==icon},{"buttons",buttons && right==buttons}};
        };
        return {{"inner",describe(inner)},{"outer",describe(outer)},{"embedded",inner && outer && inner!=outer &&
            inner->centralWidget()==area && !inner->isWindow()},{"maximized",document->isMaximized()},
            {"visible",document->isVisible()},{"active",area->activeSubWindow()==document},
            {"current",area->currentSubWindow()==document},{"group",klass(buttons)},
            {"groupVisible",buttons && buttons->isVisible()},{"groupEnabled",buttons && buttons->isEnabled()},
            {"iconVisible",icon && icon->isVisible()},{"topMargin",document->contentsMargins().top()},
            {"ownRow",document->layout() && document->layout()->menuBar()},
            {"unmodified",!document->isWindowModified()},{"body",klass(document->widget())}};
    }
    QJsonObject floatState(QDockWidget *panel) {
        auto state=previewState();
        if(!panel || !document || !document->widget()) return state;
        auto *main=qobject_cast<QMainWindow *>(panel->parentWidget());
        auto *mainBar=main ? qobject_cast<QMenuBar *>(main->menuWidget()) : nullptr;
        state["floating"]=panel->isFloating();
        state["frame"]=klass(document->window());
        state["samePanel"]=panel->isAncestorOf(document) && panel->isVisible() &&
            main && main->dockWidgetArea(panel)!=Qt::NoDockWidgetArea &&
            (panel->isFloating() ? document->window()==panel : document->window()==main);
        state["mainMenu"]=mainBar && !mainBar->cornerWidget(Qt::TopLeftCorner) &&
            !mainBar->cornerWidget(Qt::TopRightCorner) && !mainBar->actions().isEmpty();
        state["fills"]=document->widget()->geometry()==document->contentsRect();
        return state;
    }
    void stockPreviewFloat(QPointer<QDockWidget> panel) {
        previewAction["normal"]=floatState(panel);
        if(!panel || !document || !document->isVisible() || document->isMaximized() ||
           !panel->features().testFlag(QDockWidget::DockWidgetFloatable) ||
           !document->windowFlags().testFlag(Qt::WindowMaximizeButtonHint)) return report();
        auto *toggle=panel->findChild<QAbstractButton *>("qt_dockwidget_floatbutton",Qt::FindDirectChildrenOnly);
        if(!toggle || !toggle->isEnabled() || !toggle->isVisible()) return report();
        toggle->click();
        QTimer::singleShot(160,this,[this,panel] {
            previewAction["floating"]=floatState(panel);
            if(!panel || !panel->isFloating() || !document || !document->isVisible()) return report();
            document->showMaximized();
            QTimer::singleShot(160,this,[this,panel] {
                previewAction["floatingMax"]=floatState(panel);
                if(!document) return report();
                document->showNormal();
                QTimer::singleShot(160,this,[this,panel] {
                    previewAction["floatingAgain"]=floatState(panel);
                    if(!panel) return report();
                    panel->setFloating(false);
                    QTimer::singleShot(160,this,[this,panel] {
                        previewAction["redocked"]=floatState(panel);
                        report();
                    });
                });
            });
        });
    }
    void showPreviewPanel() {
        previewAction["attempted"]=false;
        QPointer<QMdiSubWindow> doc;
        for(auto *w:QApplication::allWidgets()) {
            if(auto *sub=qobject_cast<QMdiSubWindow *>(w);sub && sub->widget()) {
                if(doc) return report();
                doc=sub;
            }
        }
        if(!doc || !doc->mdiArea() || QApplication::activeModalWidget()) return report();
        for(auto *w=doc->parentWidget();w;w=w->parentWidget()) {
            if(auto *panel=qobject_cast<QDockWidget *>(w)) {
                auto *action=panel->toggleViewAction();
                previewAction["panelHidden"]=panel->isHidden();
                previewAction["documentHidden"]=doc->isHidden();
                previewAction["documentVisibleToPanel"]=doc->isVisibleTo(panel);
                if(panel->isFloating() || !panel->isHidden() || !action || !action->isEnabled() ||
                   !action->isVisible() || action->isChecked() || !action->isCheckable()) return report();
                previewAction["attempted"]=true;
                document=doc;
                action->trigger();
                if(previewFloat) return QTimer::singleShot(200,this,[this,p=QPointer<QDockWidget>(panel)] {
                    stockPreviewFloat(p);
                });
                if(!previewMax) return QTimer::singleShot(200,this,&Survey::report);
                return QTimer::singleShot(200,this,[this] {
                    previewAction["normal"]=previewState();
                    if(!document || !document->isVisible() || document->isMaximized() ||
                       !document->windowFlags().testFlag(Qt::WindowMaximizeButtonHint)) return report();
                    document->showMaximized();
                    QTimer::singleShot(160,this,[this] {
                        previewAction["maximized"]=previewState();
                        if(!document) return report();
                        document->showNormal();
                        QTimer::singleShot(160,this,[this] {
                            previewAction["restored"]=previewState();
                            report();
                        });
                    });
                });
            }
            if(w->isWindow()) break;
        }
        report();
    }
    void report() {
        if(exerciseViewer && !viewerDone) {
            viewerDone=true;
            return exerciseViewerTitle();
        }
        if(viewer && cycle.isEmpty()) return viewerLayout();
        if(visibleTool && cycle.isEmpty()) return startVisibleTool();
        if(preview && previewAction.isEmpty() && qEnvironmentVariableIntValue("WC_SURVEY_PREVIEW_PANEL")==1)
            return showPreviewPanel();
        if(automatic && history && cycle.isEmpty()) {
            qApp->removeEventFilter(this);
            return panelStartup();
        }
        if(observeDocks && docks.isEmpty()) return exercisePanel();
        qApp->removeEventFilter(this);
        if (qEnvironmentVariableIntValue("WC_SURVEY_MDI")==1 && cycle.isEmpty()) {
            const auto docs=qApp->allWidgets();
            for (auto *w:docs) {
                auto *sub=qobject_cast<QMdiSubWindow *>(w);
                if (!sub || !sub->isVisible()) continue;
                if (document || sub->isMaximized() || sub->isMinimized()) { document=nullptr; break; }
                document=sub;
            }
            if (document && document->mdiArea() && document->mdiArea()->activeSubWindow()==document) {
                auto *frame=qobject_cast<QMainWindow *>(document->window());
                if (frame) menu=qobject_cast<QMenuBar *>(frame->menuWidget());
                if (menu) {
                    if(automatic) return controllerCheck(frame);
                    if((extendMenu || tabBaseline) && !preparedDocument && extension.isEmpty()) return extendSystem();
                    if(docStyle && styleResult.isEmpty()) return exerciseLocalStyle();
                    if(docStyle) cycle["documentStyle"]=styleResult;
                    if(reskinMenu) cycle["earlyIconRemoved"]=reskinnedClose && closeCommand(document->systemMenu())==reskinnedClose;
                    cycle["startup"]=changes;
                    cycle["before"]=describeMdi();
                    cycle["initialState"]=documentState();
                    cycle["modifiedBefore"]=document->isWindowModified();
                    if(extendMenu)cycle["extension"]=extension;
                    checking=qEnvironmentVariableIntValue("WC_SURVEY_CHECK")==1;
                    if (checking) {
                        cycle["normal"]=checkDocument();
                        if (qEnvironmentVariableIntValue("WC_SURVEY_DOCUMENT")==1) exerciseShade();
                        originalMenu=menu->actions();
                        qApp->installEventFilter(this);
                    }
                    document->showMaximized();
                    QTimer::singleShot(120,this,[this]{
                        cycle["during"]=describeMdi();
                        cycle["maximizedState"]=documentState();
                        cycle["geometry"]=mainGeometry();
                        cycle["modifiedMax"]=document && document->isWindowModified();
                        if (checking) {
                            cycle["checks"]=checkMdi();
                            checking=false;
                            qApp->removeEventFilter(this);
                        }
                        if (document) document->showNormal();
                        QTimer::singleShot(120,this,[this]{
                            auto after=describeMdi();
                            cycle["after"]=after;
                            cycle["restoredState"]=documentState();
                            cycle["restored"]=cycle["during"].toObject()["maximized"].toBool() &&
                                after==cycle["before"].toObject();
                            if (document && cycle["restored"].toBool() && cycle.contains("checks")) {
                                cycle["normalAgain"]=checkDocument();
                                document->showMaximized();
                                if (qEnvironmentVariableIntValue("WC_SURVEY_MIRROR")==1 && menu) {
                                    menu->setLayoutDirection(Qt::RightToLeft);
                                    QTimer::singleShot(120,this,[this]{
                                        cycle["mirror"]=checkMirror();
                                        if (menu) menu->unsetLayoutDirection();
                                        QTimer::singleShot(120,this,&Survey::exerciseDocument);
                                    });
                                } else QTimer::singleShot(120,this,&Survey::exerciseDocument);
                            } else report();
                        });
                    });
                    return;
                }
            }
        }
        QJsonArray windows, hidden;
        for (auto *w : QApplication::topLevelWidgets()) {
            if (w->windowType()==Qt::ToolTip || w->windowType()==Qt::Popup) continue;
            if (w->isVisible()) windows.append(inspect(w));
            else hidden.append(inspect(w));
        }
        QJsonObject result{{"qt",QString::fromLatin1(qVersion())},{"pid",int(GetCurrentProcessId())},
                           {"loopLevel",QThread::currentThread()->loopLevel()},{"hidden",hidden},
                           {"adapterProbe",bool(probe)},{"windows",windows}};
        if(observeDocks || titleFramesOnly || qEnvironmentVariableIntValue("WC_SURVEY_CHECK")) {
            const auto module=GetModuleHandleW(L"WindowChangerMdi.dll");
            wchar_t loaded[32768]{};
            if (module && GetModuleFileNameW(module,loaded,32768))
                result["hostPlugin"]=QString::fromWCharArray(loaded);
        }
        if(extendMenu || tabBaseline)cycle["tabTrace"]=tabTrace;
        if(!idle.isEmpty()) result["idle"]=idle;
        result["cycle"]=cycle;
        if(history) result["frameEvents"]=frameEvents;
        if(preview) result["previewPanel"]=previewAction;
        if(observeDocks) result["dock"]=docks;
        if(initialFloat) result["initial"]=QJsonObject{{"polished",candidatePolish},{"started",started},
             {"events",startupEvents},{"requestedVisible",requestedVisible},{"sameTitle",firstTitle && firstTitle==preparedTitle},
             {"floatShows",floatShows},{"floatPaints",floatPaints},{"dockShows",dockShows},{"dockPaints",dockPaints},
             {"systemMenu",observedMenu},{"hides",startupHides},{"hiddenNativeBefore",enteredHidden},{"shows",firstShows},{"paints",firstPaints},{"failures",badInitial}};
        result["modal"]=klass(QApplication::activeModalWidget());
        result["ready"]=true;
        output.resize(0);
        output.seek(0);
        output.write(QJsonDocument(result).toJson());
        output.close();
        if(automatic) {
            QFile summary(QFileInfo(output).absolutePath()+"/layout.log");
            if(summary.open(QFile::WriteOnly|QFile::NewOnly)) {
                summary.write(QJsonDocument(cycle).toJson(QJsonDocument::Compact));
                summary.write(cycle["pass"].toBool() ? "\nPASS\n" : "\nFAIL\n");
            }
        }
        QTimer::singleShot(0,qApp,[]{ QCoreApplication::exit(0); });
    }
};
}
class InventoryFactory final : public QGenericPlugin {
    Q_OBJECT
#ifdef SURVEY_SAMPLE_ONLY
    Q_PLUGIN_METADATA(IID QGenericPluginFactoryInterface_iid FILE "sample-only.json")
#else
    Q_PLUGIN_METADATA(IID QGenericPluginFactoryInterface_iid FILE "survey.json")
#endif
public:
    QObject *create(const QString &key,const QString &) override {
        wchar_t desktop[128]{};
        auto path=qEnvironmentVariable("WC_SURVEY_FILE");
#ifdef SURVEY_SAMPLE_ONLY
        if (key.compare("WindowChangerSampleFrames",Qt::CaseInsensitive) ||
            !GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()),UOI_NAME,desktop,sizeof desktop,nullptr) ||
            _wcsicmp(desktop,L"Default") || !sampleOnlyEnvironment(path)) return nullptr;
#else
        if (key.compare("WindowChangerTitleSurvey",Qt::CaseInsensitive) || path.isEmpty() ||
            !GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()),UOI_NAME,desktop,sizeof desktop,nullptr) ||
            !std::wstring_view(desktop).starts_with(styler::StartupTestDesktopPrefix)) return nullptr;
#endif
        return new Survey(path);
    }
};
#include "survey.moc"
