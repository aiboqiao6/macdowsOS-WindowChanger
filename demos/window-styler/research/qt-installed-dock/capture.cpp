// Installed Qt Widgets check. The host loads this test-only generic plugin
// at launch with an empty profile. No desktop hooks or external HWNDs.
#include "../composition-check/window-stream.h"
#include "../../adapter-api.h"
#include <winrt/base.h>
#include <dwmapi.h>
#include <QAbstractButton>
#include <QApplication>
#include <QBackingStore>
#include <QBoxLayout>
#include <QDir>
#include <QEnterEvent>
#include <QFile>
#include <QGenericPlugin>
#include <QImage>
#include <QMainWindow>
#include <QDockWidget>
#include <QPointer>
#include <QTest>
#include <QTimer>
#include <QWinEventNotifier>
#include <QWindow>
#include <array>
#include <algorithm>

namespace {
constexpr int stock = 4;
constexpr std::array names{"floating","hover","theme-rtl","restored-ltr","detached"};
constexpr unsigned lamp = 0xff5f57;
struct Signature {
    QImage pixels;
    unsigned red{};
    int first{-1};
    explicit Signature(QImage image = {}) : pixels(std::move(image)) {
        for (int y = 0; y < pixels.height(); ++y) {
            auto *line = reinterpret_cast<const uint32_t *>(pixels.constScanLine(y));
            for (int x = 0; x < pixels.width(); ++x)
                if ((line[x] & 0xffffff) == lamp) {
                    if (first < 0 || first > x) first = x;
                    ++red;
                }
        }
    }
    // Compare the whole strip, including both former controls, not just a
    // sample at the lamp. Ignore alpha and small compositor rounding.
    int differences(const Signature &other) const {
        if (pixels.isNull() || pixels.size() != other.pixels.size()) return -1;
        int changed{};
        for (int y = 0; y < pixels.height(); ++y) {
            auto *a = reinterpret_cast<const uint32_t *>(pixels.constScanLine(y));
            auto *b = reinterpret_cast<const uint32_t *>(other.pixels.constScanLine(y));
            for (int x = 0; x < pixels.width(); ++x)
                if (std::abs(qRed(a[x])-qRed(b[x])) > 12 || std::abs(qGreen(a[x])-qGreen(b[x])) > 12 ||
                    std::abs(qBlue(a[x])-qBlue(b[x])) > 12) ++changed;
        }
        return changed;
    }
};

struct Signal {
    HANDLE event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    ~Signal() { if (event) CloseHandle(event); }
};
// Application filters see a request BEFORE the adapter's widget filter.
// This earlier-installed widget filter runs AFTER it (Qt uses LIFO order).
struct AfterAdapter final : QObject {
    QPointer<QAbstractButton> button;
    unsigned requests{}, escaped{};
    bool monitor{};
    bool eventFilter(QObject *object, QEvent *event) override {
        if (monitor && button && button==object &&
            (event->type()==QEvent::Show || event->type()==QEvent::EnabledChange)) {
            ++requests;
            if (!button->isHidden() || button->isEnabled()) ++escaped;
        }
        return false;
    }
};
// The installed host may explicitly request activation when changing
// perspectives. Only deny activation on this disposable fixture's UI thread.
LRESULT CALLBACK preventActivation(int code, WPARAM w, LPARAM l) {
    if (code == HCBT_ACTIVATE) return 1;
    return CallNextHookEx(nullptr,code,w,l);
}
struct DockCapture final : QObject {
    HHOOK activationGuard{};
    bool opening{};
    QImage dockedSurface, ownerDocked, ownerBefore, ownerAtPaint;
    QRect ownerBand;
    int ownerFrames{};
    const bool firstExpose = qEnvironmentVariableIntValue("WC_CAPTURE_EXPOSE") == 1;
    QFile file;
    QTextStream log;
    QPointer<QMainWindow> main;
    QPointer<QDockWidget> dock;
    QPointer<QWidget> title, originalGroup;
    QPointer<QAbstractButton> close, undock;
    QPalette saved;
    QString caption;
    HWND target{}, owner{};
    std::shared_ptr<Signal> signal = std::make_shared<Signal>();
    std::unique_ptr<WindowStream> stream;
    QWinEventNotifier *notifier{};
    AfterAdapter after;
    bool done{}, attached{}, queued{}, sampling{}, started{}, opened{};
    const bool settled = qEnvironmentVariableIntValue("WC_CAPTURE_SETTLED") == 1;
    unsigned enabledEvents{}, oldClicks{}, otherClicks{};
    int phase{}, seen{-1}, paints{}, badPaints{}, originalPaints{}, delivered{}, invalid{}, oldShows{};
    int64_t previous{};
    std::array<Signature,stock+1> references;
    struct Sample { Signature sig; int64_t timestamp; int sent; };
    QList<Sample> pending;
    styler::AdapterAttachV1 attach{};

    explicit DockCapture(const QString &output) : file(output), log(&file) {
        if (!file.open(QFile::WriteOnly | QFile::NewOnly)) return;
        log << "installed component Qt=" << qVersion() << " settled=" << settled
            << " firstExpose=" << firstExpose << Qt::endl;
        activationGuard=SetWindowsHookExW(WH_CBT,preventActivation,nullptr,GetCurrentThreadId());
        if (!activationGuard) {
            QTimer::singleShot(0,this,[this] { finish(false,"cannot guard activation"); });
            return;
        }
        connect(qApp,&QCoreApplication::aboutToQuit,this,[this] {
            if (activationGuard) UnhookWindowsHookEx(activationGuard);
            activationGuard=nullptr;
        });
        auto module = LoadLibraryW(qEnvironmentVariable("WC_CAPTURE_DLL").toStdWString().c_str());
        if (module) attach = reinterpret_cast<styler::AdapterAttachV1>(GetProcAddress(module,"MacdowsTitleLayoutAttachV1"));
        qApp->installEventFilter(this);
        QTimer::singleShot(4200, this, &DockCapture::start);
        QTimer::singleShot(15800, this, [this] { finish(false, "timeout"); });
    }
    QWidget *group() const {
        return title ? title->findChild<QWidget *>("macdowsInjectedLights", Qt::FindDirectChildrenOnly) : nullptr;
    }
    bool valid() const {
        if (!dock || !title || !undock || !close || !dock->isFloating() || dock->titleBarWidget() != title ||
            !undock->isEnabled() || GetWindow(target,GW_OWNER) != owner) return false;
        auto *row = group();
        if (!attached) return !row && !GetPropW(target,styler::OwnerProperty) && close->isEnabled();
        if (!row || row != originalGroup || !title->layout() ||
            !close->isHidden() || close->isEnabled() || GetPropW(target,styler::OwnerProperty) != owner) return false;
        const int index = title->isRightToLeft() ? title->layout()->count() - 1 : 0;
        auto *layout = title->layout();
        int keys{};
        for (auto *b : row->findChildren<QAbstractButton *>(Qt::FindDirectChildrenOnly))
            if (b->isVisible() && b->isEnabled() && b->mapTo(row,QPoint()).x() == 0) ++keys;
        return layout->indexOf(row) == index && row->mapTo(title,QPoint()).x() == layout->contentsMargins().left() &&
               keys == 1;
    }
    void finish(bool ok, const char *why) {
        if (done) return;
        done = true;
        qApp->removeEventFilter(this);
        if (notifier) notifier->setEnabled(false);
        stream.reset();
        log << "phase=" << phase << " seen=" << seen << " delivered=" << delivered << " unmatched=" << invalid
            << " ownerFrames=" << ownerFrames << " pending=" << pending.size() << " paints=" << paints << " badPaints=" << badPaints
            << " oldPaints=" << originalPaints << " showRequests=" << oldShows << " enabledEvents=" << enabledEvents
            << " afterFilter=" << after.requests << " escaped=" << after.escaped << " originalClicks=" << oldClicks
            << " otherClicks=" << otherClicks << " reason=" << why << Qt::endl;
        after.monitor=false;
        if (attached && IsWindow(target) && GetPropW(target,styler::OwnerProperty)==owner)
            SendMessageW(target,styler::DetachMessage(),WPARAM(owner),0);
        log << (ok && !badPaints && !originalPaints && !enabledEvents && !after.escaped &&
                after.requests==oldShows && oldClicks==1 && !otherClicks && !invalid && pending.empty() && seen==stock ?
                "PASS delivered installed title frames" : "INCONCLUSIVE") << Qt::endl;
        QTimer::singleShot(0, this, [this] {
            if (main) main->close();
            QTimer::singleShot(100,qApp,&QCoreApplication::quit);
        });
    }
    bool eventFilter(QObject *object, QEvent *e) override {
        if (done) return false;
        if (e->type()==QEvent::Polish || e->type()==QEvent::Show) {
            auto *w = qobject_cast<QWidget *>(object);
            if (w && w->isWindow()) w->setAttribute(Qt::WA_ShowWithoutActivating);
        }
        if (!started) return false;
        if (firstExpose && attached && !opened && !opening && dock &&
            e->type()==QEvent::Expose && object==dock->windowHandle() && dock->windowHandle()->isExposed()) {
            opening=true;
            open();
            opening=false;
        }
        if (object == title && e->type()==QEvent::Paint && dock && dock->isFloating()) {
            if (firstExpose && !paints && opened) ownerAtPaint=ownerPixels();
            ++paints;
            const bool ready = valid();
            if (!ready) ++badPaints;
            if (paints==1) log << "first title paint mounted=" << (ready && attached)
                               << " stream=" << opened << Qt::endl;
            if (!sampling) {
                sampling = true;
                QTimer::singleShot(0, this, [this] { sampling=false; if (!done) sample(); });
            }
        }
        if (object==close && attached) {
            if (e->type()==QEvent::Paint) ++originalPaints;
            if (e->type()==QEvent::Show) {
                ++oldShows;
                log << "close show request phase=" << phase << " enabled=" << close->isEnabled() << Qt::endl;
            }
            if ((e->type()==QEvent::Show || e->type()==QEvent::EnabledChange) && close->isEnabled()) ++enabledEvents;
        }
        return false;
    }
    void start() {
        if (!attach || !signal->event) return finish(false,"unavailable adapter or notifier");
        for (auto *widget : QApplication::topLevelWidgets()) {
            auto *w = qobject_cast<QMainWindow *>(widget);
            if (w && w->isVisible() && w->windowType()==Qt::Window && !w->parentWidget()) {
                if (main) return finish(false,"ambiguous main");
                main = w;
            }
        }
        if (!main || QApplication::activeModalWidget()) return finish(false,"main not ready");
        owner = reinterpret_cast<HWND>(main->internalWinId());
        if (!owner || IsIconic(owner) || GetPropW(owner,styler::OwnerProperty))
            return finish(false,"main unavailable or managed");
        // Only the blank test profile should route the mode shortcut. Keep
        // the main window out of native focus changes during the switch.
        const auto ex=GetWindowLongPtrW(owner,GWL_EXSTYLE);
        SetWindowLongPtrW(owner,GWL_EXSTYLE,ex|WS_EX_NOACTIVATE);
        QPointer<QWidget> previousWindow=QApplication::activeWindow();
        log << "mode switch active=" << (GetForegroundWindow()==owner) << Qt::endl;
        QApplication::setActiveWindow(main);
        QTest::keyClick(main, Qt::Key_4, Qt::ControlModifier);
        if (previousWindow!=main) QApplication::setActiveWindow(previousWindow);
        if (!(ex & WS_EX_NOACTIVATE))
            SetWindowLongPtrW(owner,GWL_EXSTYLE,GetWindowLongPtrW(owner,GWL_EXSTYLE)&~WS_EX_NOACTIVATE);
        QTimer::singleShot(780, this, &DockCapture::floating);
    }
    void floating() {
        if (!main || QApplication::activeModalWidget()) return finish(false,"modal");
        int panels{}, visible{};
        for (auto *w : QApplication::allWidgets()) {
            auto *d=qobject_cast<QDockWidget *>(w);
            if (!d || d->window()!=main) continue;
            ++panels;
            auto *bar = d->titleBarWidget();
            if (bar && bar->isVisible()) ++visible;
            if (!bar || !bar->isVisible() || d->isFloating() || !qobject_cast<QBoxLayout *>(bar->layout()) ||
                !d->features().testFlag(QDockWidget::DockWidgetFloatable) ||
                !d->features().testFlag(QDockWidget::DockWidgetClosable)) continue;
            QAbstractButton *a{}, *b{};
            for (auto *btn : bar->findChildren<QAbstractButton *>(Qt::FindDirectChildrenOnly)) {
                if (btn->accessibleName() == QDockWidget::tr("Close")) a=btn;
                if (btn->accessibleName() == QDockWidget::tr("Float")) b=btn;
            }
            if (!a || !b) continue;
            dock=d; title=bar; close=a; undock=b;
            break;
        }
        log << "panels=" << panels << " visibleTitles=" << visible << " matched=" << bool(dock) << Qt::endl;
        if (!dock) return finish(false,"no compatible toolbar");
        try {
            notifier=new QWinEventNotifier(signal->event,this);
            connect(notifier,&QWinEventNotifier::activated,this,[this] { receive(); });
            stream=std::make_unique<WindowStream>(owner,[ready=signal] { SetEvent(ready->event); });
        } catch (winrt::hresult_error const &ex) {
            log << "prepare hr=" << Qt::hex << unsigned(ex.code().value) << Qt::dec << Qt::endl;
            return finish(false,"prepare WGC");
        } catch (std::exception const& ex) { return finish(false,ex.what()); }
        if (done || !dock || !title || !close || !undock) return finish(false,"retired before float");
        after.button=close;
        close->installEventFilter(&after);
        connect(close,&QAbstractButton::clicked,this,[this]{++oldClicks;});
        connect(undock,&QAbstractButton::clicked,this,[this]{++otherClicks;});
        saved=title->palette();
        caption=dock->windowTitle();
        started=true;
        dock->setAttribute(Qt::WA_ShowWithoutActivating);
        if (firstExpose) {
            // Retain the blank fixture's pre-transition raster only until
            // the tool's final band is known, then keep only that band.
            auto *store=main->backingStore();
            auto *device=store ? store->paintDevice() : nullptr;
            if (device && device->devType()==QInternal::Image)
                dockedSurface=static_cast<const QImage *>(device)->copy();
        }
        dock->setFloating(true);
        target=reinterpret_cast<HWND>(dock->internalWinId());
        if (!target || GetWindow(target,GW_OWNER)!=owner || GetPropW(target,styler::OwnerProperty) || paints)
            return finish(false,"ownership or early paint");
        styler::AdapterContextV1 context;
        context.window=target;
        context.owner=owner;
        context.adapterId=styler::Qt6WidgetsAdapter;
        auto result=attach(&context);
        log << "attach=" << result << " priorPaints=" << paints << " owner=" << (GetWindow(target,GW_OWNER)==owner)
            << " visible=" << IsWindowVisible(target) << " minimized=" << IsIconic(target) << Qt::endl;
        if (result) return finish(false,"attach refused");
        attached=after.monitor=true;
        originalGroup=group();
        if (!originalGroup) return finish(false,"no group");
        // Keep both test surfaces behind other windows, without moving them.
        const auto flags=SWP_NOSIZE|SWP_NOMOVE|SWP_NOACTIVATE|SWP_NOOWNERZORDER;
        if (!SetWindowPos(target,HWND_BOTTOM,0,0,0,0,flags) || !SetWindowPos(owner,target,0,0,0,0,flags))
            return finish(false,"placement");
        if (firstExpose) return;
        if (settled) QTimer::singleShot(300,this,&DockCapture::open);
        else open();
    }
    // Before the first floating-window surface exists, the compositor may
    // still send the owner's pixels. Compare the exact same strip against
    // the owner's own raster. Reject partial paints and all later reversions.
    QRect bandInOwner() const {
        POINT client{}, tool{};
        if (!ClientToScreen(owner,&client) || !ClientToScreen(target,&tool)) return {};
        return titleArea().translated(tool.x-client.x,tool.y-client.y);
    }
    QImage ownerPixels() const {
        if (!main || !dock || !title || ownerBand.isEmpty() || ownerBand!=bandInOwner()) return {};
        auto *store=main->backingStore();
        auto *device=store ? store->paintDevice() : nullptr;
        if (!device || device->devType()!=QInternal::Image) return {};
        const auto &raster=*static_cast<const QImage *>(device);
        if (!raster.rect().contains(ownerBand)) return {};
        return raster.copy(ownerBand).convertToFormat(QImage::Format_RGB32).convertToFormat(QImage::Format_ARGB32);
    }
    void open() {
        if (done || !dock || !main) return;
        try {
            if (GetForegroundWindow()==owner || GetForegroundWindow()==target ||
                !IsWindowVisible(target) || IsIconic(target))
                return finish(false,"unexpected activation or hidden tool");
            if (firstExpose) {
                ownerBand=bandInOwner();
                if (!ownerBand.isEmpty() && dockedSurface.rect().contains(ownerBand))
                    ownerDocked=dockedSurface.copy(ownerBand).convertToFormat(QImage::Format_RGB32).convertToFormat(QImage::Format_ARGB32);
                dockedSurface={};
                ownerBefore=ownerPixels();
            }
            stream->start(target);
            opened=true;
            log << "stream opened paints=" << paints << " activeOwner=" << (GetForegroundWindow()==owner)
                << " activeTool=" << (GetForegroundWindow()==target) << Qt::endl;
            if ((firstExpose && paints) || GetForegroundWindow()==owner || GetForegroundWindow()==target)
                return finish(false,"missed first paint or unexpected activation");
        } catch (winrt::hresult_error const &ex) {
            log << "open hr=" << Qt::hex << unsigned(ex.code().value) << Qt::dec << Qt::endl;
            finish(false,"open WGC");
        } catch (std::exception const& ex) { finish(false,ex.what()); }
    }
    QRect titleArea() const {
        auto ratio = dock->devicePixelRatioF();
        return QRectF(QPointF(title->mapTo(dock,QPoint()))*ratio,QSizeF(title->size())*ratio).toAlignedRect();
    }
    void sample() {
        if (!valid() || (!attached && (!close->isVisible() || !undock->isVisible())))
            return finish(false,"invalid layout");
        auto *store=dock->backingStore();
        auto *device=store ? store->paintDevice() : nullptr;
        if (!device || device->devType()!=QInternal::Image) return finish(false,"no raster");
        const auto &image=*static_cast<const QImage *>(device);
        auto area=titleArea();
        if (!image.rect().contains(area) || area.isEmpty()) return finish(false,"invalid raster area");
        Signature ref(image.copy(area).convertToFormat(QImage::Format_RGB32));
        if ((attached && (ref.red<20 || ref.first<0 || ref.first>=area.width()/5)) || (!attached && ref.red))
            return finish(false,"raster control missing");
        if (references[phase].pixels.isNull()) {
            auto delta=phase ? ref.differences(references[phase-1]) : -1;
            log << "reference " << names[phase] << " red=" << ref.red << " first=" << ref.first
                << " size=" << area.width() << 'x' << area.height() << " changed=" << delta << Qt::endl;
            if (phase && delta<=12) return finish(false,"no distinct phase");
            references[phase]=std::move(ref);
        }
        evaluate();
    }
    void receive() {
        if (done || !stream || !opened) return;
        if (GetForegroundWindow()==owner || GetForegroundWindow()==target)
            return finish(false,"test took foreground");
        try {
            stream->drain([this](const uint32_t *bits,int w,int h,int stride,int64_t tick) {
                if (!dock || !title || pending.size()>=20 || (previous && tick<=previous))
                    throw std::runtime_error("missing window, queued frames or reordered timestamps");
                previous=tick;
                ++delivered;
                RECT rect{};
                const auto source=owner;
                if (FAILED(DwmGetWindowAttribute(source,DWMWA_EXTENDED_FRAME_BOUNDS,&rect,sizeof rect)) ||
                    w!=rect.right-rect.left || h!=rect.bottom-rect.top) {
                    log << "surface " << w << 'x' << h << " frame " << rect.right-rect.left
                        << 'x' << rect.bottom-rect.top << Qt::endl;
                    throw std::runtime_error("unexpected capture bounds");
                }
                POINT origin{};
                if (!ClientToScreen(target,&origin)) throw std::runtime_error("missing client area");
                auto band=titleArea().translated(origin.x-rect.left,origin.y-rect.top);
                if (!QRect(0,0,w,h).contains(band)) throw std::runtime_error("clipped title");
                // Retain only this test instance's title until the corresponding
                // Qt paint completes. No screen image or title text is saved.
                if (firstExpose && !phase && bandInOwner()!=ownerBand)
                    throw std::runtime_error("floating title moved during first exposure");
                QImage image(reinterpret_cast<const uchar *>(bits),w,h,stride*4,QImage::Format_ARGB32);
                pending.append({Signature(image.copy(band)),tick,phase});
            });
        } catch (winrt::hresult_error const& ex) {
            log << "drain hr=" << Qt::hex << unsigned(ex.code().value) << Qt::dec << Qt::endl;
            return finish(false,"WGC drain");
        } catch (std::exception const& ex) { return finish(false,ex.what()); }
        evaluate();
    }
    void evaluate() {
        if (references[phase].pixels.isNull() || sampling) return;
        for (const auto& frame:std::as_const(pending)) {
            int matched=-1, delta=-1;
            for (int i=std::max(0,seen); i<=std::min(frame.sent,seen+1); ++i) {
                int error=references[i].differences(frame.sig);
                if (error<0) continue;
                if (delta<0 || error<delta) delta=error;
                if (error<=12) { matched=i; break; }
            }
            if (matched<0 && firstExpose && seen<0 && !frame.sent && !invalid && !frame.sig.red) {
                const auto &strip=frame.sig.pixels;
                const auto current=ownerPixels();
                const bool docked=!ownerDocked.isNull() && strip==ownerDocked;
                const bool now=!current.isNull() && strip==current;
                const bool before=!ownerBefore.isNull() && strip==ownerBefore;
                const bool painted=!ownerAtPaint.isNull() && strip==ownerAtPaint;
                log << "early ticks=" << frame.timestamp << " ownerBefore=" << before
                    << " ownerAtPaint=" << painted << " ownerDocked=" << docked << " ownerCurrent=" << now
                    << " pixels=" << strip.width()*strip.height() << " opaque=" << strip.convertToFormat(QImage::Format_RGB32).convertToFormat(QImage::Format_ARGB32).operator==(strip)
                    << " diffDocked=" << frame.sig.differences(Signature(ownerDocked))
                    << " diffBefore=" << frame.sig.differences(Signature(ownerBefore))
                    << " diffPaint=" << frame.sig.differences(Signature(ownerAtPaint))
                    << " diffCurrent=" << frame.sig.differences(Signature(current)) << Qt::endl;
                if (docked || before || painted || now) {
                    ++ownerFrames;
                    continue;
                }
            }
            if (matched<0) ++invalid;
            else seen=matched;
            log << "ticks=" << frame.timestamp << " requested=" << frame.sent << " matched=" << matched
                << " red=" << frame.sig.red << " first=" << frame.sig.first << " diff=" << delta << Qt::endl;
        }
        pending.clear();
        if (phase!=seen || queued || done) return;
        queued=true;
        QTimer::singleShot(135,this,[this] {
            if (done) return;
            queued=false;
            if (!valid() || sampling) return finish(false,"unexpected layout or paint");
            if (phase==stock) {
                queued=true;
                receive();
                if (done) return;
                if (!close->isVisible() || !undock->isVisible() || oldClicks || otherClicks ||
                    dock->childAt(close->mapTo(dock,close->rect().center()))!=close)
                    return finish(false,"restored close hit");
                notifier->setEnabled(false);
                stream.reset();
                started=false;
                close->click();
                return finish(dock && !dock->isVisible() && main && main->isVisible(),"complete");
            }
            next();
        });
    }
    void hover(bool over) {
        QEnterEvent enter({}, {}, {});
        QEvent leave(QEvent::Leave);
        QCoreApplication::sendEvent(title, over ? static_cast<QEvent*>(&enter) : &leave);
    }
    void next() {
        ++phase;
        switch (phase) {
        case 1:
            hover(true);
            dock->setWindowTitle(QStringLiteral("Tools"));
            break;
        case 2: {
            auto dark=saved;
            dark.setColor(QPalette::Window,QColor("#275270"));
            title->setPalette(dark);
            title->setLayoutDirection(Qt::RightToLeft);
            dock->setWindowTitle(QStringLiteral("Tools and commands"));
            break;
        }
        case 3:
            title->unsetLayoutDirection();
            title->setPalette(saved);
            dock->setWindowTitle(caption);
            hover(false);
            break;
        case stock:
            attached=after.monitor=false;
            if (SendMessageW(target,styler::DetachMessage(),WPARAM(owner),0)!=styler::Acknowledged)
                return finish(false,"detach rejected");
            hover(true);
            break;
        }
        title->update();
    }
};
} // namespace
class DockCaptureFactory final : public QGenericPlugin {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID QGenericPluginFactoryInterface_iid FILE "capture.json")
public:
    QObject *create(const QString &key, const QString &) override {
        if (key.compare("WindowChangerDockCapture",Qt::CaseInsensitive)) return nullptr;
        auto root=qEnvironmentVariable("WC_CAPTURE_DIR");
        auto profile=QDir::toNativeSeparators(root+"/profile");
        if (root.isEmpty() || !QDir(profile).exists() || !QFileInfo::exists(root+"/launch") ||
            !QString::fromWCharArray(GetCommandLineW()).contains(profile,Qt::CaseInsensitive)) return nullptr;
        return new DockCapture(root+"/capture.log");
    }
};
#include "capture.moc"
