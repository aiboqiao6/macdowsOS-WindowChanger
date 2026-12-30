#include "window-stream.h"
#include "../../adapter-api.h"
#include <winrt/base.h>
#include <dwmapi.h>
#include <QWindow>
#include <QDialog>
#include <QApplication>
#include <QBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QTimer>
#include <algorithm>
#include <array>
#include <string_view>
#include <cstdio>
#include <functional>
#include <utility>
#include <stdexcept>

namespace {
constexpr uint32_t oldColor=0x9a48bc, hostColor=0x305066;
constexpr std::array<uint32_t,3> lamps{0xff5f57,0xffbd2e,0x28c840};
// Body colors identify the *delivered* phase, independently of callback latency.
constexpr std::array<uint32_t,6> marks{0x253143,0x324653,0x24484e,0x344242,0x423452,0x242c39};
constexpr std::array labels{"initial","theme","mirrored","replaced","normal","detached"};
constexpr int last=int(marks.size())-1;
constexpr UINT delivered=WM_APP+0x52;
// Test z-order only. Do not move, activate or change any other window.
void keepBehindForeground(HWND target) {
    const auto front=GetForegroundWindow();
    if(!front || front==target || !SetWindowPos(target,front,0,0,0,0,
        SWP_NOSIZE|SWP_NOMOVE|SWP_NOACTIVATE|SWP_NOOWNERZORDER))
        throw std::runtime_error("No foreground surface above the test");
}
struct Marker final : QWidget {
    int phase{},paints{};
    std::function<void()> afterPaint;
    void paintEvent(QPaintEvent*) override {
        ++paints;
        if (afterPaint) QTimer::singleShot(0,this,std::exchange(afterPaint,{}));
        QPainter p(this);
        p.fillRect(rect(),QColor::fromRgb(marks[phase]));
        p.setPen(Qt::white);
        p.drawText(rect(),Qt::AlignCenter,QStringLiteral("WindowChanger   /   Qt Widgets"));
    }
};
struct Stock final : QPushButton {
    explicit Stock(const char* name) {
        setObjectName(name);
        setFixedSize(26,24);
    }
    void paintEvent(QPaintEvent*) override {
        QPainter(this).fillRect(rect(),QColor::fromRgb(oldColor));
    }
};
struct Fixture final : QDialog {
    const bool child, beforeShow, firstExpose;
    int titlePaints{};
    bool captureStarted{}, starting{};
    QVBoxLayout *page;
    Marker *body;
    QWidget *title{};
    QPushButton *menu{};
    QWidget *service;
    std::unique_ptr<WindowStream> stream;
    int lastSeen{-1}, errors{}, menuCalls{}, samples{}, oldActions{};
    int64_t lastTimestamp{};
    bool scheduled{}, done{}, baseline{}, opened{}, acknowledged{};
    Fixture(QWidget *parent, QWidget *owner, bool preShow=false, bool early=false)
        : QDialog(parent), child(parent!=nullptr), beforeShow(preShow), firstExpose(early), service(owner) {
        auto flags=(child?Qt::Dialog:Qt::Window)|Qt::FramelessWindowHint|Qt::WindowCloseButtonHint|
            Qt::WindowSystemMenuHint;
        if (!child) flags|=Qt::WindowMinMaxButtonsHint;
        setWindowFlags(flags);
        setAttribute(Qt::WA_ShowWithoutActivating);
        setWindowTitle("WindowChanger Qt frame test");
        // A fixed-size main window has no native maximize capability.
        // The sample does not resize while the stream is open.
        resize(348,100);
        page=new QVBoxLayout(this);
        page->setContentsMargins(0,0,0,0);
        page->setSpacing(0);
        body=new Marker;
        page->addWidget(body,1);
        replaceTitle();
    }
    HWND handle() { return reinterpret_cast<HWND>(winId()); }
    void replaceTitle() {
        delete title;
        title=new QWidget;
        title->setObjectName("windowTitleBar");
        title->setFixedHeight(36);
        auto *row=new QHBoxLayout(title);
        row->setContentsMargins(0,0,0,0);
        row->setSpacing(0);
        row->addWidget(new QLabel(child?"Dialog":"Document"),1);
        menu=new QPushButton("Menu");
        row->addWidget(menu);
        connect(menu,&QPushButton::clicked,this,[this]{++menuCalls;});
        for (const auto name:{"closeButton","minimizeButton","maximizeButton"}) {
            auto *b=new Stock(name);
            connect(b,&QPushButton::clicked,this,[this]{++oldActions;});
            row->addWidget(b);
            if (child) break;
        }
        page->insertWidget(0,title);
    }
    void theme(bool dark) {
        title->setStyleSheet(dark?"QWidget { background: #384056; color: white }":
                                  "QWidget { background: #f3f5f8; color: black }");
    }
    void start(styler::AdapterAttachV1 attach) {
        styler::AdapterContextV1 context;
        context.window=handle();
        context.owner=reinterpret_cast<HWND>(service->winId());
        context.adapterId=styler::Qt6WidgetsAdapter;
        theme(false);
        const auto style=GetWindowLongW(context.window,GWL_STYLE);
        printf("role=%s style=%08lx minimize=%d maximize=%d\n",child?"owned":"main",
               style,!!(style&WS_MINIMIZEBOX),!!(style&WS_MAXIMIZEBOX));
        if (!child && (style&(WS_MINIMIZEBOX|WS_MAXIMIZEBOX))!=(WS_MINIMIZEBOX|WS_MAXIMIZEBOX))
            throw std::runtime_error("Three-button fixture lacks window capabilities");
        auto result=attach(&context);
        if (result) throw std::runtime_error("Cannot attach registered Qt adapter");
        const auto target=handle();
        const auto source=child?reinterpret_cast<HWND>(parentWidget()->winId()):target;
        if (firstExpose) {
            if (child) {
                // Only the empty owner is visible while the frame pool is prepared.
                QEventLoop ready;
                QTimer::singleShot(320,&ready,&QEventLoop::quit);
                ready.exec();
                if (!IsWindowVisible(source) || IsIconic(source) || GetForegroundWindow()==source ||
                    IsWindowVisible(target) || FAILED(DwmFlush()))
                    throw std::runtime_error("No unactivated owner before exposure");
                stream=std::make_unique<WindowStream>(source,[target]{PostMessageW(target,delivered,0,0);});
            }
            title->installEventFilter(this);
            windowHandle()->installEventFilter(this);
            reveal();
            return;
        }
        if (!beforeShow) reveal();
        // Start on the plain parent before the owned dialog is shown. A
        // distinct owner-only frame must arrive before we submit the dialog.
        QEventLoop shown;
        QTimer::singleShot(320,&shown,&QEventLoop::quit);
        shown.exec();
        printf("before capture visible=%d iconic=%d child=%d\n",IsWindowVisible(source),IsIconic(source),child);
        if (FAILED(DwmFlush()) || !IsWindowVisible(source) || IsIconic(source) || GetForegroundWindow()==source)
            throw std::runtime_error("No non-activated capture surface");
        if (beforeShow && (IsWindowVisible(target) || GetWindow(target,GW_OWNER)!=source))
            throw std::runtime_error("Expected hidden dialog with a native owner");
        // The HWND outlives the stream. Messages carry no pixels.
        stream=std::make_unique<WindowStream>(source,child?target:nullptr,[target]{PostMessageW(target,delivered,0,0);});
    }
    bool eventFilter(QObject* watched,QEvent* event) override {
        if (watched==title && event->type()==QEvent::Paint) ++titlePaints;
        if (firstExpose && !done && !captureStarted && !starting && event->type()==QEvent::Expose &&
            watched==windowHandle() && windowHandle()->isExposed()) {
            starting=true;
            const auto target=handle();
            try {
                if (!IsWindowVisible(target) || IsIconic(target) || GetForegroundWindow()==target)
                    throw std::runtime_error("Invalid first exposure");
                if (child) stream->start(target);
                else stream=std::make_unique<WindowStream>(target,nullptr,[target]{PostMessageW(target,delivered,0,0);});
                captureStarted=true;
                printf("first exposure role=%s titlePaints=%d bodyPaints=%d\n",child?"owned":"main",titlePaints,body->paints);
                if (titlePaints || body->paints) finish(false);
            } catch (winrt::hresult_error const& ex) {
                printf("WGC exposure error %08x\n",unsigned(ex.code().value)); finish(false);
            } catch (std::exception const& ex) { puts(ex.what()); finish(false); }
            starting=false;
        }
        return QDialog::eventFilter(watched,event);
    }
    void reveal() {
        if(child) adjustPosition(parentWidget());
        if (beforeShow) {
            // Showing an owned window and committing its backing store are
            // separate events. Keep recording throughout, and only change
            // the owner's marker after Qt has finished painting the dialog.
            body->afterPaint=[this]{
                if (done) return;
                if (!opened || !isVisible() || !windowHandle()->isExposed() ||
                    FAILED(DwmFlush())) return finish(false);
                printf("dialog paint submitted paints=%d before owner marker\n",body->paints);
                auto palette=parentWidget()->palette();
                palette.setColor(QPalette::Window,QColor::fromRgb(0x325268));
                parentWidget()->setPalette(palette);
                parentWidget()->update();
            };
        }
        show();
        const auto target=handle();
        const auto source=child?reinterpret_cast<HWND>(parentWidget()->winId()):target;
        keepBehindForeground(target);
        constexpr auto flags=SWP_NOSIZE|SWP_NOMOVE|SWP_NOACTIVATE|SWP_NOOWNERZORDER;
        if(child && !SetWindowPos(source,target,0,0,0,0,flags))
            throw std::runtime_error("Cannot group fixture surfaces");
        if (GetForegroundWindow()==target || (child && GetWindow(target,GW_OWNER)!=source))
            throw std::runtime_error("Changed activation or ownership");
        if (child) {
            // Keep the owned surfaces consecutive. No other application
            // should intervene in the compositor's secondary-window group.
            int intervening=0,budget=1024;
            HWND next=GetWindow(target,GW_HWNDNEXT);
            while(next && next!=source && --budget>0) {
                if(IsWindowVisible(next)) ++intervening;
                next=GetWindow(next,GW_HWNDNEXT);
            }
            printf("owner below=%d intervening=%d\n",next==source,intervening);
            if(next!=source || intervening) throw std::runtime_error("Missing adjacent capture owner");
            RECT outer{},inner{};
            if(!GetWindowRect(source,&outer) || !GetWindowRect(target,&inner))
                throw std::runtime_error("Missing fixture window bounds");
            printf("owned margins=%ld,%ld,%ld,%ld\n",inner.left-outer.left,inner.top-outer.top,
                   outer.right-inner.right,outer.bottom-inner.bottom);
            if(inner.left<outer.left || inner.top<outer.top || inner.right>outer.right || inner.bottom>outer.bottom)
                throw std::runtime_error("Owned surface clipped by its capture parent");
            printf("owned fully contained in fixture owner, capturing secondary window\n");
        }
        opened=true;
    }
    void observe(const uint32_t *data, int width,int height,int stride,int64_t tick) {
        int counts[3]{}, first[3]{width,width,width}, stock{}, blank{},ack{},dark{},bright{};
        std::array<int,marks.size()> seen{},bodyLeft{};
        bodyLeft.fill(width);
        for(int y=0;y<height;++y) for(int x=0;x<width;++x) {
            const auto rgb=data[y*stride+x]&0xffffff;
            if(rgb==oldColor) ++stock;
            if(rgb==hostColor) ++blank;
            if(rgb==0x325268) ++ack;
            if(rgb==0x384056) ++dark;
            if(rgb==0xf3f5f8) ++bright;
            for(int i=0;i<3;++i) if(rgb==lamps[i]){++counts[i];first[i]=std::min(first[i],x);}
            for(int i=0;i<=last;++i) if(rgb==marks[i]) {++seen[i];bodyLeft[i]=std::min(x,bodyLeft[i]);}
        }
        const auto best=std::max_element(seen.begin(),seen.end());
        int phase=*best>width*height/8?int(best-seen.begin()):-1;
        const int inset=phase<0?-1:first[0]-bodyLeft[phase];
        if(beforeShow && lastSeen<0 && phase<0 && blank>width*height*99/100 &&
           !stock && !counts[0] && !counts[1] && !counts[2]) {
            if(!baseline) {
                if(opened || isVisible()) return finish(false);
                baseline=true;
                printf("owner-only baseline ticks=%lld dialogVisible=0\n",(long long)tick);
                QTimer::singleShot(0,this,[this]{
                    try { reveal(); }
                    catch(const std::exception& ex) { puts(ex.what()); finish(false); }
                });
            }
            return;
        }
        // A complete dialog can precede its owner's second frame. Inspect
        // those pixels too. No owner-only frame is allowed after the marker.
        if (firstExpose && phase<0 && lastSeen<0) {
            int black{},transparent{},other{};
            for(int y=0;y<height;++y) for(int x=0;x<width;++x) {
                const auto pixel=data[y*stride+x];
                if (!(pixel>>24)) ++transparent;
                if (!(pixel&0xffffff)) ++black;
                if (pixel!=(0xff000000u|hostColor)) ++other;
            }
            printf("pre-content role=%s ticks=%lld size=%dx%d owner=%d nonOwner=%d black=%d transparent=%d old=%d\n",
                   child?"owned":"main",(long long)tick,width,height,blank,other,black,transparent,stock);
            // Before any visible content, WGC can deliver an empty surface
            // or the unchanged opaque owner. Keep this in the evidence. A
            // single divergent pixel or any disappearance later still fails.
            const bool empty=!child && black==width*height && transparent==width*height;
            if ((empty || (child && !other)) && tick>=lastTimestamp) {
                lastTimestamp=tick;
                return;
            }
        }
        const bool marked=ack>width*height/3;
        const bool stamp=!beforeShow || marked || (!acknowledged && phase==0 && blank>width*height/3);
        const bool order=opened && stamp && phase>=0 && phase<=body->phase && phase>=lastSeen && phase<=lastSeen+1;
        if (marked && phase==0) acknowledged=true;
        const bool rightShape=child ? !counts[1] && !counts[2] :
            counts[1]>=20 && counts[2]>=20 && first[0]<first[1] && first[1]<first[2];
        // Coordinates are observed in this test only. Qt itself lays out the lights.
        const bool inlineFrame=counts[0]>=20 && inset>=0 && inset<width/16 && rightShape && stock==0;
        const bool detached=stock>60 && !(counts[0]+counts[1]+counts[2]);
        const bool correctTheme=(phase>=1 && phase<=3)?dark>width:bright>width;
        const bool valid=order && correctTheme && (phase==last?detached:inlineFrame) && tick>=lastTimestamp;
        ++samples;
        if(!valid) ++errors;
        printf("role=%s sample=%d ticks=%lld submitted=%d observed=%d redInset=%d colors=%d,%d,%d old=%d theme=%d ownerChanged=%d ok=%d\n",
               child?"owned":"main",samples,(long long)tick,body->phase,phase,inset,
               counts[0],counts[1],counts[2],stock,correctTheme,ack>0,valid);
        lastTimestamp=tick;
        if(order) lastSeen=phase;
        if(!scheduled && (!beforeShow || acknowledged) && lastSeen==body->phase) {
            scheduled=true;
            QTimer::singleShot(100,this,[this]{advance();});
        }
    }
    void advance() {
        if(done) return;
        scheduled=false;
        auto phase=body->phase;
        if (!title || !menu || !menu->isVisible() || !menu->isEnabled() ||
            GetForegroundWindow()==handle()) return finish(false);
        auto *group=title->findChild<QWidget*>("macdowsInjectedLights",Qt::FindDirectChildrenOnly);
        auto *old=title->findChild<QPushButton*>("closeButton");
        for(auto *key:title->findChildren<QPushButton*>()) {
            if(key!=menu && (key->isHidden()!=(phase!=last) || key->isEnabled()!=(phase==last)))
                return finish(false);
        }
        if(!old ||
            (phase!=last && (!group || group->mapTo(this,QPoint()).x()!=0)) ||
            (phase==last && group)) return finish(false);
        menu->click();
        if(menuCalls!=phase+1 || oldActions) return finish(false);
        if(phase==last) {
            old->click();
            return finish(oldActions==1 && errors==0 && (!beforeShow || (baseline && acknowledged)));
        }
        ++body->phase;
        printf("change=%s\n",labels[body->phase]);
        switch(body->phase) {
        case 1: theme(true); break;
        case 2: setLayoutDirection(Qt::RightToLeft); break;
        case 3: replaceTitle(); theme(true); title->show(); break;
        case 4: unsetLayoutDirection(); theme(false); break;
        case last:
            if(SendMessageW(handle(),styler::DetachMessage(),WPARAM(service->winId()),0)!=styler::Acknowledged)
                return finish(false);
            break;
        }
        body->update();
    }
    QEventLoop loop;
    bool pass{};
    void finish(bool ok) {
        if(done) return;
        pass=ok;
        done=true;
        loop.quit();
    }
    bool run(styler::AdapterAttachV1 attach) {
        start(attach);
        QTimer::singleShot(5000,this,[this]{
            printf("timeout visible=%d exposed=%d minimized=%d bodyPaints=%d\n",
                   isVisible(),windowHandle()->isExposed(),isMinimized(),body->paints);
            finish(false);
        });
        if (!done) loop.exec();
        stream.reset();
        printf("%s phases=%d samples=%d invalid=%d menu=%d restoredClicks=%d %s\n",
               child?"owned":"main",lastSeen+1,samples,errors,menuCalls,oldActions,pass?"PASS":"INCONCLUSIVE");
        return pass;
    }
    bool nativeEvent(const QByteArray &type,void *event,qintptr *result) override {
        auto *msg=static_cast<MSG*>(event);
        if (msg->message==WM_SIZE && msg->wParam==SIZE_MINIMIZED && !done) {
            puts("Capture interrupted by minimize");
            finish(false);
        }
        if(msg->message!=delivered) return QDialog::nativeEvent(type,event,result);
        if(stream && !done && (!firstExpose || captureStarted)) try {
            stream->drain([this](auto... args){observe(args...);});
        } catch(const winrt::hresult_error& ex) {
            printf("WGC read error %08x\n",unsigned(ex.code().value)); finish(false);
        } catch(const std::exception& ex) {puts(ex.what()); finish(false);}
        *result=0;return true;
    }
};
}
int main(int argc,char **argv) try {
    setvbuf(stdout,nullptr,_IONBF,0);
    if(argc<2) return 2;
    bool onlyOwned=false, beforeShow=false, firstExpose=false;
    for(int i=2;i<argc;++i) {
        if(std::string_view(argv[i])=="--owned-only") onlyOwned=true;
        else if(std::string_view(argv[i])=="--before-owned") beforeShow=true;
        else if(std::string_view(argv[i])=="--first-expose") firstExpose=true;
        else return 2;
    }
    if(firstExpose && beforeShow) return 2;
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    QApplication app(argc,argv);
    app.setQuitOnLastWindowClosed(false);
    const auto module=LoadLibraryW(app.arguments().at(1).toStdWString().c_str());
    const auto attach=module?reinterpret_cast<styler::AdapterAttachV1>(
        GetProcAddress(module,"MacdowsTitleLayoutAttachV1")):nullptr;
    if(!attach) return 3;
    QWidget service;
    if(!onlyOwned) {
        Fixture main(nullptr,&service,false,firstExpose);
        if(!main.run(attach)) return 4;
    }
    // Qt centers the dialog in this plain, otherwise empty owned-window host.
    QWidget host(nullptr,Qt::Window|Qt::FramelessWindowHint);
    host.setAttribute(Qt::WA_ShowWithoutActivating);
    host.setWindowTitle("WindowChanger dialog test");
    auto palette=host.palette();
    palette.setColor(QPalette::Window,QColor::fromRgb(hostColor));
    host.setPalette(palette);
    host.setAutoFillBackground(true);
    host.resize(500,230);
    host.show();
    keepBehindForeground(reinterpret_cast<HWND>(host.winId()));
    Fixture dialog(&host,&service,beforeShow,firstExpose);
    if(!dialog.run(attach)) return 5;
    puts("PASS Qt title frames (WGC, fixture only)");
    return 0;
} catch(const winrt::hresult_error& ex) {
    printf("WGC error %08x %s\n",unsigned(ex.code().value),winrt::to_string(ex.message()).c_str());
    return 6;
} catch(const std::exception& ex) {puts(ex.what()); return 7;}
