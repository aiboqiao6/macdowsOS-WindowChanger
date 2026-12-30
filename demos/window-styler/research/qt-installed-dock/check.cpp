// Test-only QGenericPlugin, explicitly requested by the isolated launch.
// All observations and commands are confined to that new Qt instance.
#include "../../startup-hook.h"
#include "../../protocol.h"
#include "../qt-title-inventory/main-frame-check.h"
#include <QWinEventNotifier>
#include <QEnterEvent>
#include <QBackingStore>
#include <QImage>
#include <QElapsedTimer>
#include <QAbstractButton>
#include <QApplication>
#include <QBoxLayout>
#include <QDir>
#include <QDockWidget>
#include <QFile>
#include <QGenericPlugin>
#include <QMouseEvent>
#include <QMainWindow>
#include <QPointer>
#include <QSet>
#include <QTest>
#include <QTextStream>
#include <QTimer>
#include <QWindow>

namespace {
class DockCheck final : public QObject {
    QFile report;
    QTextStream log;
    QPointer<QMainWindow> main, firstMain;
    QPointer<QWidget> businessMenu, center;
    bool firstMainReady{};
    bool businessIntact() const {
        return main && businessMenu && businessMenu == main->menuWidget() && center &&
               center == main->centralWidget();
    }
    QPointer<QDockWidget> dock;
    QPointer<QWidget> title;
    QPointer<QAbstractButton> closeButton, floatButton;
    HANDLE controller{};
    unsigned firstPaints{}, closes{}, toggles{};
    bool waiting{}, valid{};
    const bool refresh = qEnvironmentVariableIntValue("WC_DOCK_REFRESH") == 1;
    const bool untitled = qEnvironmentVariableIntValue("WC_DOCK_REFRESH") == 2;
    const bool nativePalette = qEnvironmentVariableIntValue("WC_DOCK_REFRESH") == 9;
    const bool modalChild = qEnvironmentVariableIntValue("WC_DOCK_REFRESH") == 8;
    const bool windowStates = qEnvironmentVariableIntValue("WC_DOCK_REFRESH") == 7;
    const bool frames = windowStates || qEnvironmentVariableIntValue("WC_DOCK_REFRESH") == 3;
    const bool drag = qEnvironmentVariableIntValue("WC_DOCK_REFRESH") == 4;
    const bool heldFeatures = qEnvironmentVariableIntValue("WC_DOCK_REFRESH") == 6;
    const bool focusCheck = qEnvironmentVariableIntValue("WC_DOCK_REFRESH") == 5;
    Qt::FocusPolicy closePolicy{}, floatPolicy{};
    QList<QPointer<QWidget>> beforeTabs;
    QPointer<QWidget> expectedFocus;
    bool rasterPending{};
    unsigned rasters{}, coalesced{}, rasterErrors{};
    bool watchCaption{};
    QString savedTitle;
    QPointer<QWidget> firstGroup;
    QPointer<QAbstractButton> heldRed;
    unsigned badPaints{}, oldPaints{};
    unsigned titlePaints{}, layouts{};
    QDockWidget::DockWidgetFeatures savedFeatures;
    QPalette savedPalette;
    QWidget *group() const {
        return title ? title->findChild<QWidget *>("macdowsInjectedLights", Qt::FindDirectChildrenOnly) : nullptr;
    }
    QAbstractButton *red() const {
        auto *row = group();
        if (!row) return nullptr;
        QAbstractButton *found{};
        for (auto *button : row->findChildren<QAbstractButton *>(Qt::FindDirectChildrenOnly)) {
            if (!button->isVisible()) continue;
            if (found) return nullptr;
            found = button;
        }
        return found;
    }
    bool mounted() const {
        auto *row = group();
        if (!dock || !title || !row || !closeButton || !floatButton || !red() || !main) return false;
        const auto hwnd = reinterpret_cast<HWND>(dock->internalWinId());
        const auto parent = reinterpret_cast<HWND>(main->internalWinId());
        const auto box = qobject_cast<QBoxLayout *>(title->layout());
        const int index = title->isRightToLeft() ? title->layout()->count() - 1 : 0;
        return box && title->layout()->indexOf(row) == index &&
               row->mapTo(title, QPoint()).x() == title->layout()->contentsMargins().left() &&
               red()->mapTo(row, QPoint()).x() == 0 &&
               row->width() > 0 && red()->isEnabled() && !closeButton->isEnabled() && closeButton->isHidden() &&
               floatButton->isEnabled() && GetPropW(hwnd, styler::OwnerProperty) &&
               GetPropW(hwnd, styler::AdapterProperty) == reinterpret_cast<HANDLE>(256) &&
               GetPropW(hwnd, styler::AttachTimingProperty) == reinterpret_cast<HANDLE>(1) &&
               GetWindow(hwnd, GW_OWNER) == parent && businessIntact() &&
               GetPropW(parent, styler::OwnerProperty) == GetPropW(hwnd, styler::OwnerProperty) &&
               GetPropW(parent, styler::OwnerLeaseProperty) && GetPropW(hwnd, styler::OwnerLeaseProperty) &&
               GetPropW(parent, styler::OwnerLeaseProperty) != GetPropW(hwnd, styler::OwnerLeaseProperty) &&
               QtMainFrameReady(parent);
    }
    bool eventFilter(QObject *object, QEvent *e) override {
        if (!firstMain && e->type() == QEvent::Paint) {
            auto *window = qobject_cast<QMainWindow *>(object);
            if (window && window->isWindow() && window->windowType() == Qt::Window && !window->parentWidget()) {
                firstMain = window;
                qApp->removeEventFilter(this);
                auto h = reinterpret_cast<HWND>(window->internalWinId());
                firstMainReady = QtMainFrameReady(h) &&
                    GetPropW(h, styler::AttachTimingProperty) == reinterpret_cast<HANDLE>(1) &&
                    GetPropW(h, styler::AdapterProperty) == reinterpret_cast<HANDLE>(styler::Qt6WidgetsAdapter);
                log << "main first paint class=" << window->metaObject()->className()
                    << " ready=" << firstMainReady << " owned=" << bool(GetPropW(h, styler::OwnerProperty))
                    << " items=" << GetMenuItemCount(GetMenu(h)) << " flags=" << Qt::hex << int(window->windowFlags())
                    << " style=" << GetWindowLongW(h, GWL_STYLE) << " ex=" << GetWindowLongW(h, GWL_EXSTYLE)
                    << Qt::dec << Qt::endl;
            }
        }
        if (object == title && e->type() == QEvent::Paint) {
            ++titlePaints;
            if (watchCaption && dock && dock->isFloating()) {
                if (titlePaints == 1) firstGroup = group();
                // Sample the finished backing store after Qt returns from
                // painting. Count merged notifications instead of inventing frames.
                if (frames && rasterPending) ++coalesced;
                if (frames && !rasterPending) {
                    rasterPending = true;
                    QTimer::singleShot(0, this, [this] {
                        rasterPending = false;
                        if (!pixels(QString("raster-%1").arg(++rasters))) ++rasterErrors;
                    });
                }
                if (!mounted() || !firstGroup || firstGroup != group()) ++badPaints;
            }
        }
        if (watchCaption && object == closeButton && e->type() == QEvent::Paint) ++oldPaints;
        if (object == title && e->type() == QEvent::LayoutRequest) ++layouts;
        if (waiting && object == title && e->type() == QEvent::Paint && dock && dock->isFloating()) {
            waiting = false;
            valid = dock->features().testFlag(QDockWidget::DockWidgetClosable) ? mounted() :
                    !group() && closeButton && closeButton->isHidden() && floatButton && floatButton->isEnabled();
            ++firstPaints;
            auto *row = group();
            log << "title first paint " << firstPaints << " ready=" << valid
                << " slot=" << (row ? title->layout()->indexOf(row) : -1)
                << " left=" << (row ? row->mapTo(title, QPoint()).x() : -1)
                << " redInRow=" << (red() ? red()->mapTo(row, QPoint()).x() : -1)
                << " oldHidden=" << closeButton->isHidden() << " oldEnabled=" << closeButton->isEnabled()
                << " red=" << bool(red()) << Qt::endl;
        }
        return false;
    }
    void hover(bool on) {
        QEnterEvent enter({}, {}, {});
        QEvent leave(QEvent::Leave);
        QCoreApplication::sendEvent(title, on ? static_cast<QEvent *>(&enter) : &leave);
    }
public:
    explicit DockCheck(const QString &out) : report(out), log(&report) {
        if (!report.open(QFile::WriteOnly | QFile::NewOnly)) return;
        log << "QGenericPlugin desktop check Qt=" << qVersion() << Qt::endl;
        qApp->installEventFilter(this);
        QTimer::singleShot(4000, this, &DockCheck::activate);
    }
    ~DockCheck() override { if (controller) CloseHandle(controller); }
    void finish(bool ok) {
        log << (ok ? "PASS" : "FAIL") << Qt::endl;
        if (main) main->close();
        QTimer::singleShot(100, qApp, &QCoreApplication::quit);
    }
    void activate() {
        for (auto *w : QApplication::topLevelWidgets())
            if (w->isVisible() && w->windowType() == Qt::Window && qobject_cast<QMainWindow *>(w)
                && !w->parentWidget()) {
                if (main) { log << "ambiguous main" << Qt::endl; return finish(false); }
                main = static_cast<QMainWindow *>(w);
            }
        if (!main || QApplication::activeModalWidget()) {
            log << "main=" << bool(main) << " modal=" << bool(QApplication::activeModalWidget()) << Qt::endl;
            return finish(false);
        }
        businessMenu = main->menuWidget();
        center = main->centralWidget();
        log << "main same=" << (main == firstMain) << " menu=" << bool(businessMenu)
            << " center=" << bool(center) << " ready="
            << QtMainFrameReady(reinterpret_cast<HWND>(main->internalWinId())) << Qt::endl;
        if (firstMain != main || !firstMainReady || !businessIntact()) return finish(false);
        // Switch an empty settings profile to the Debug perspective only.
        QTest::keyClick(main, Qt::Key_4, Qt::ControlModifier);
        QTimer::singleShot(800, this, &DockCheck::inspect);
    }
    void inspect() {
        QSet<QString> seen;
        for (auto *widget : QApplication::allWidgets()) {
            auto *panel = qobject_cast<QDockWidget *>(widget);
            if (!panel || !panel->parentWidget()) continue;
            auto *bar = panel->titleBarWidget();
            const auto shape = QString("%1 parent=%2 parentWindow=%3 title=%4 visible=%5 titleVisible=%6")
                .arg(panel->metaObject()->className()).arg(panel->parentWidget()->metaObject()->className())
                .arg(panel->parentWidget()->isWindow()).arg(bar ? bar->metaObject()->className() : "-")
                .arg(panel->isVisible()).arg(bar && bar->isVisible());
            if (!seen.contains(shape)) {
                seen.insert(shape);
                log << shape << Qt::endl;
                if (bar && bar->layout()) {
                    log << "layout=" << bar->layout()->metaObject()->className()
                        << " widthPolicy=" << int(bar->sizePolicy().horizontalPolicy())
                        << " margins=" << bar->layout()->contentsMargins().left() << Qt::endl;
                    for (auto *button : bar->findChildren<QAbstractButton *>(Qt::FindDirectChildrenOnly))
                        log << "button=" << button->metaObject()->className() << " id=" << button->objectName()
                            << " role=" << button->accessibleName() << "/" << button->accessibleDescription()
                            << " visible=" << button->isVisible() << " checkable=" << button->isCheckable() << Qt::endl;
                }
            }
            if (dock || !bar || !bar->isVisible() || panel->isFloating() ||
                !panel->features().testFlag(QDockWidget::DockWidgetFloatable) ||
                !panel->features().testFlag(QDockWidget::DockWidgetClosable)) continue;
            QAbstractButton *close{}, *detach{};
            for (auto *button : bar->findChildren<QAbstractButton *>(Qt::FindDirectChildrenOnly)) {
                if (button->accessibleName() == QDockWidget::tr("Close")) close = button;
                if (button->accessibleName() == QDockWidget::tr("Float")) detach = button;
            }
            if (close && detach) {
                dock = panel;
                title = bar;
                closeButton = close;
                floatButton = detach;
            }
        }
        if (!dock) return finish(false);
        if (focusCheck) {
            closePolicy = closeButton->focusPolicy();
            floatPolicy = floatButton->focusPolicy();
        }
        connect(closeButton, &QAbstractButton::clicked, this, [this] { ++closes; });
        connect(floatButton, &QAbstractButton::clicked, this, [this] { ++toggles; });
        title->installEventFilter(this);
        if (frames || drag || heldFeatures || nativePalette || modalChild) {
            savedPalette = title->palette();
            closeButton->installEventFilter(this);
            watchCaption = true;
        }
        if (untitled) {
            savedTitle = dock->windowTitle();
            dock->setWindowTitle(QStringLiteral(""));
            closeButton->installEventFilter(this);
            watchCaption = true;
        }
        waiting = true;
        dock->setFloating(true);
        QTimer::singleShot(300, this, &DockCheck::inspectFloat);
    }
    void inspectFloat() {
        if (!dock || !dock->isFloating() || !dock->titleBarWidget()) return finish(false);
        const auto hwnd = reinterpret_cast<HWND>(dock->internalWinId());
        const auto owner = GetWindow(hwnd, GW_OWNER);
        wchar_t cls[128]{}, ownerCls[128]{};
        GetClassNameW(hwnd, cls, 128);
        GetClassNameW(owner, ownerCls, 128);
        log << "float=" << QString::fromWCharArray(cls) << "/" << QString::fromWCharArray(ownerCls)
            << " mainOwner=" << (owner == reinterpret_cast<HWND>(main->internalWinId()))
            << " frameless=" << dock->windowFlags().testFlag(Qt::FramelessWindowHint)
            << " titleVisible=" << dock->titleBarWidget()->isVisible()
            << " style=" << Qt::hex << GetWindowLongPtrW(hwnd, GWL_STYLE)
            << " ex=" << GetWindowLongPtrW(hwnd, GWL_EXSTYLE) << Qt::dec << Qt::endl;
        if (waiting || !valid || !mounted()) return finish(false);
        if (nativePalette || modalChild || (frames && !windowStates)) {
            auto module = qEnvironmentVariable("WC_QT_TITLE_MODULE");
            if (module.isEmpty()) return finish(false);
            if (!GetModuleHandleW(module.toStdWString().c_str()))
                module.insert(module.lastIndexOf('-'), QString("-") + qVersion());
            const bool loaded = GetModuleHandleW(module.toStdWString().c_str()) != nullptr;
            log << "adapter module=" << module << " loaded=" << loaded << Qt::endl;
            if (!loaded) return finish(false);
        }
        if (modalChild) {
            QPointer<QAbstractButton> lamp = red();
            bool blocked = false;
            auto callback = connect(lamp, &QAbstractButton::released, this, [&] {
                QWindow dialog;
                dialog.setTransientParent(dock->windowHandle());
                dialog.setModality(Qt::WindowModal);
                dialog.show();
                blocked = QGuiApplication::modalWindow() == &dialog && !IsWindowEnabled(hwnd);
                dialog.hide();
            });
            QTest::mouseClick(lamp, Qt::LeftButton);
            disconnect(callback);
            log << "modal on release blocked=" << blocked << " enabled again=" << bool(IsWindowEnabled(hwnd))
                << " stale commands=" << closes + toggles << " same lamp=" << (lamp && lamp == red())
                << " originalPaints=" << oldPaints << " badPaints=" << badPaints << Qt::endl;
            if (!blocked || !IsWindowEnabled(hwnd) || closes || toggles || !mounted() || !lamp ||
                lamp != red() || oldPaints || badPaints) return finish(false);
            watchCaption = false;
        }
        if (nativePalette) {
            if (GetWindowThreadProcessId(hwnd, nullptr) != GetCurrentThreadId()) return finish(false);
            QPointer<QAbstractButton> lamp = red();
            for (UINT message : {WM_THEMECHANGED, WM_SYSCOLORCHANGE}) {
                if (!lamp) return finish(false);
                QTest::mousePress(lamp, Qt::LeftButton);
                if (!lamp || !lamp->isDown()) return finish(false);
                SendMessageW(hwnd, message, 0, 0);
                if (!lamp) return finish(false);
                const bool cancelled = !lamp->isDown();
                QTest::mouseRelease(lamp, Qt::LeftButton);
                log << "native message=" << message << " cancelled=" << cancelled
                    << " stale commands=" << closes + toggles << " same lamp=" << (lamp && lamp == red())
                    << " originalPaints=" << oldPaints << " badPaints=" << badPaints << Qt::endl;
                if (!cancelled || closes || toggles || !mounted() || !lamp ||
                    lamp != red() || oldPaints || badPaints) return finish(false);
            }
            watchCaption = false;
        }
        if (heldFeatures && !checkHeldFeatures()) return finish(false);
        if (focusCheck) return checkFocus();
        if (drag) return dragTitle();
        if (frames) return frameStep(0);
        if (untitled) return captionStep(0);
        if (refresh) {
            if (!pixels("original")) return finish(false);
            savedPalette = title->palette();
            savedFeatures = dock->features();
            waiting = true;
            hover(true);
            dock->setFeatures(savedFeatures & ~QDockWidget::DockWidgetClosable);
            title->update();
            QTimer::singleShot(160, this, &DockCheck::enableClose);
            return;
        }
        hover(true);
        if (!mounted() || !floatButton->isVisible()) return finish(false);
        hover(false);
        if (!mounted() || floatButton->isVisible()) return finish(false);
        log << "hover commands kept separate" << Qt::endl;
        hover(true);
        QTest::mouseClick(floatButton, Qt::LeftButton);
        if (!dock || dock->isFloating() || group() || toggles != 1 || closes || !closeButton->isEnabled())
            return finish(false);
        log << "original float action docked the same panel" << Qt::endl;
        hover(false);
        waiting = true;
        dock->setFloating(true);
        QTimer::singleShot(200, this, &DockCheck::checkClose);
    }
    // The QWindow overload routes test input through Qt's own hit test.
    // Derive the gesture from the installed widget, never move the OS cursor.
    void dragTitle() {
        QPointer<QWindow> window = dock->windowHandle();
        if (!window || !firstGroup || !mounted()) return finish(false);
        const auto origin = dock->frameGeometry().topLeft();
        const auto from = title->mapToGlobal(title->rect().center());
        auto *target = dock->childAt(dock->mapFromGlobal(from));
        log << "drag target=" << (target ? target->metaObject()->className() : "none")
            << " movable=" << dock->features().testFlag(QDockWidget::DockWidgetMovable)
            << " title=" << (target == title || (target && title->isAncestorOf(target))) << Qt::endl;
        if (!target || !(target == title || title->isAncestorOf(target)) ||
            qobject_cast<QAbstractButton *>(target) || group()->isAncestorOf(target)) return finish(false);
        const int threshold = QApplication::startDragDistance();
        const QPoint stride(threshold + title->fontMetrics().height(), 0);
        // Control suppresses docking previews during a free move.
        QTest::mousePress(window, Qt::LeftButton, Qt::ControlModifier, window->mapFromGlobal(from));
        for (int i : {1, 2}) {
            if (!window) return finish(false);
            QTest::mouseEvent(QTest::MouseMove, window, Qt::NoButton, Qt::ControlModifier,
                              window->mapFromGlobal(from + i * stride));
        }
        if (!window) return finish(false);
        QTest::mouseRelease(window, Qt::LeftButton, Qt::ControlModifier, window->mapFromGlobal(from + 2 * stride));
        QTimer::singleShot(250, this, [this, window, origin, threshold] {
            if (!dock || !title || !window) return finish(false);
            auto delta = dock->frameGeometry().topLeft() - origin;
            const bool intact = dock->windowHandle() == window && dock->isFloating() &&
                mounted() && firstGroup && firstGroup == group();
            log << "drag dx=" << delta.x() << " dy=" << delta.y() << " threshold=" << threshold
                << " sameTitle=" << intact << " close=" << closes << " toggle=" << toggles
                << " paints=" << titlePaints << " invalid=" << badPaints << " old=" << oldPaints << Qt::endl;
            watchCaption = false;
            if (!intact || delta.x() <= threshold || !qFuzzyIsNull(double(delta.y())) ||
                closes || toggles || badPaints || oldPaints) return finish(false);
            restore();
        });
    }
    void frameStep(unsigned step) {
        if (waiting || !valid || !mounted() || badPaints || oldPaints) return finish(false);
        if (step) {
            if (!heldRed || red() != heldRed) return finish(false);
            const bool cancelled = !heldRed->isDown();
            QTest::keyRelease(heldRed, Qt::Key_Space);
            log << (windowStates ? "held state switch=" : "held direction switch=") << step << " cancelled=" << cancelled
                << " closes=" << closes << " toggles=" << toggles << Qt::endl;
            if (!cancelled || closes || toggles || !mounted()) return finish(false);
            if (windowStates && (dock->isMaximized() != (step == 1) || !dock->isFloating() ||
                main->isMaximized() || dock->titleBarWidget() != title)) return finish(false);
        }
        if (step == 2) {
            watchCaption = false;
            log << "paints=" << titlePaints << " invalidPaints=" << badPaints
                << " nativeClosePaints=" << oldPaints << " rasters=" << rasters
                << " coalesced=" << coalesced << " errors=" << rasterErrors << Qt::endl;
            if (rasterErrors || rasterPending || rasters < 3 || rasters + coalesced != titlePaints)
                return finish(false);
            log << "evidence=raster-only" << Qt::endl;
            return restore();
        }
        heldRed = red();
        QTest::keyPress(heldRed, Qt::Key_Space);
        if (!heldRed || !heldRed->isDown()) return finish(false);
        // keyPress can cause synchronous paint. Let the queued backing-store
        // read for that paint finish before changing the layout direction.
        QTimer::singleShot(60, this, [this, step] { changePresentation(step); });
    }
    void changePresentation(unsigned step) {
        log << "pressed before switch=" << step << " rasterPending=" << rasterPending
            << " errors=" << rasterErrors << Qt::endl;
        if (rasterPending || rasterErrors || !mounted() || !heldRed || !heldRed->isDown())
            return finish(false);
        waiting = true;
        if (windowStates) {
            if (!step) dock->showMaximized();
            else dock->showNormal();
            log << "maximized=" << dock->isMaximized() << " sameGroup=" << (group() == firstGroup)
                << " invalid=" << badPaints << " old=" << oldPaints << Qt::endl;
        } else if (!step) {
            QPalette changed = savedPalette;
            changed.setColor(QPalette::Window, QColor("#275270"));
            title->setPalette(changed);
            title->setLayoutDirection(Qt::RightToLeft);
            hover(true);
        } else {
            title->unsetLayoutDirection();
            title->setPalette(savedPalette);
            hover(false);
        }
        if (!windowStates) {
            // A skin may request a synchronous draw before Qt delivers
            // its LayoutRequest. Check the actual floating title here.
            const auto before = titlePaints;
            title->repaint();
            log << "immediate mirror=" << title->isRightToLeft() << " paints=" << titlePaints - before
                << " ready=" << mounted() << " sameGroup=" << (group() == firstGroup)
                << " invalid=" << badPaints << " old=" << oldPaints << Qt::endl;
            if (before == titlePaints || !mounted() || group() != firstGroup || badPaints || oldPaints)
                return finish(false);
        }
        QTimer::singleShot(320, this, [this, step] { frameStep(step + 1); });
    }
    // Only this isolated instance changes its caption. Observe every title
    // paint during the transition and sample the completed Qt raster surface.
    void captionStep(int step) {
        if (!dock || !title || waiting || !valid || !mounted()) return finish(false);
        const auto hwnd = reinterpret_cast<HWND>(dock->internalWinId());
        wchar_t native[512]{};
        const int length = GetWindowTextW(hwnd, native, 512);
        const auto caption = QString::fromWCharArray(native, length);
        const bool appName = !caption.isEmpty() && (caption == QGuiApplication::applicationDisplayName() ||
                                                    caption == QCoreApplication::applicationName());
        const auto expected = step == 3 ? savedTitle : step == 1 ? QStringLiteral("Dock test") : QStringLiteral("");
        log << "caption step=" << step << " qtLength=" << dock->windowTitle().size()
            << " nativeLength=" << length << " displayName=" << appName << " paints=" << titlePaints << " invalidPaints=" << badPaints
            << " nativeClosePaints=" << oldPaints << " sameGroup=" << (firstGroup == group()) << Qt::endl;
        if (!IsWindow(hwnd) || dock->windowTitle() != expected || (!step && length && !appName) || (step == 2 && length) ||
            (step == 1 && !caption.contains(expected)) || badPaints || oldPaints || firstGroup != group() ||
            !pixels(QString("caption-%1").arg(step))) return finish(false);
        if (step == 3) {
            watchCaption = false;
            return restore();
        }
        waiting = true;
        if (!step) hover(true);
        if (step == 2) hover(false);
        dock->setWindowTitle(step == 0 ? QStringLiteral("Dock test") : step == 1 ? QStringLiteral("") : savedTitle);
        // Qt can substitute the application's display name when the caption
        // is empty. Independently exercise the empty Win32 title notification.
        if (step == 1 && GetWindowTextLengthW(hwnd) && !SetWindowTextW(hwnd, L"")) return finish(false);
        title->update();
        QTimer::singleShot(180, this, [this, step] { captionStep(step + 1); });
    }
    // Inspect the already painted raster surface, without calling grab() or
    // asking the application to render another frame for the measurement.
    bool pixels(QString label) {
        if (!mounted()) return false;
        auto *store = dock->backingStore();
        auto *device = store ? store->paintDevice() : nullptr;
        if (!device || device->devType() != QInternal::Image) {
            log << "no raster backing store" << Qt::endl;
            return false;
        }
        const auto &image = *static_cast<const QImage *>(device);
        auto rect = [&](QWidget *item) {
            const auto dpr = dock->devicePixelRatioF();
            return QRectF(QPointF(item->mapTo(dock, QPoint())) * dpr, QSizeF(item->size()) * dpr).toAlignedRect();
        };
        const auto area = rect(red()).intersected(image.rect());
        unsigned matches{};
        for (int y = area.top(); y <= area.bottom(); ++y)
            for (int x = area.left(); x <= area.right(); ++x)
                if ((image.pixel(x,y) & 0xffffffu) == 0xff5f57u) ++matches;
        const auto path = QFileInfo(report).absolutePath() + "/" + label + ".png";
        log << label << " raster red=" << matches << " dpiRatio=" << dock->devicePixelRatioF()
            << " titleHeight=" << title->height() << " buttonHeight=" << red()->height() << Qt::endl;
        return matches && image.copy(rect(title)).save(path);
    }
    void enableClose() {
        if (waiting || !valid || !dock || group() || !floatButton->isVisible() || !closeButton->isHidden())
            return finish(false);
        log << "close unavailable; float remains usable" << Qt::endl;
        waiting = true;
        dock->setFeatures(savedFeatures);
        QPalette changed = savedPalette;
        changed.setColor(QPalette::Window, QColor("#275270"));
        title->setPalette(changed);
        title->setLayoutDirection(Qt::RightToLeft);
        title->update();
        QTimer::singleShot(160, this, &DockCheck::resetStyle);
    }
    void resetStyle() {
        if (waiting || !valid || !mounted() || !floatButton->isVisible() || !pixels("mirrored"))
            return finish(false);
        waiting = true;
        title->unsetLayoutDirection();
        title->setPalette(savedPalette);
        hover(false);
        title->update();
        QTimer::singleShot(350, this, &DockCheck::idle);
    }
    static qint64 cpu(HANDLE process) {
        FILETIME a{}, b{}, kernel{}, user{};
        if (!GetProcessTimes(process, &a, &b, &kernel, &user)) return -1;
        const auto ticks = [](FILETIME time) { return (qint64(time.dwHighDateTime) << 32) + time.dwLowDateTime; };
        return ticks(kernel) + ticks(user);
    }
    void idle() {
        if (waiting || !valid || !mounted() || !pixels("restored-style")) return finish(false);
        controller = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE,
                                 qEnvironmentVariableIntValue("WC_DOCK_PID"));
        if (!controller || cpu(controller) < 0) return finish(false);
        QElapsedTimer elapsed;
        elapsed.start();
        const auto paints = titlePaints, requests = layouts;
        const auto processTime = cpu(controller), hostTime = cpu(GetCurrentProcess());
        QTimer::singleShot(2000, this, [this, elapsed, paints, requests, processTime, hostTime] {
            log << "idle ms=" << elapsed.elapsed() << " titlePaints=" << titlePaints-paints
                << " layoutRequests=" << layouts-requests
                << " controllerCpuMs=" << (cpu(controller)-processTime)/10000.
                << " applicationCpuMs=" << (cpu(GetCurrentProcess())-hostTime)/10000. << Qt::endl;
            restore();
        });
    }
    QList<QPointer<QWidget>> tabSequence() const {
        QList<QPointer<QWidget>> sequence;
        // Normalize the substituted close button to its source. Compare the
        // whole visible tab chain, including the existing body and float key.
        auto *replacement = red();
        for (auto *w = dock->nextInFocusChain(); w && w != dock; w = w->nextInFocusChain()) {
            if (w->window() != dock || !w->isVisible() || !w->isEnabled() ||
                !(w->focusPolicy() & Qt::TabFocus) || w->focusProxy()) continue;
            sequence.append(w == replacement ? static_cast<QWidget *>(closeButton.data()) : w);
        }
        return sequence;
    }
    void checkFocus() {
        hover(true);
        if (!mounted() || !floatButton->isVisible()) return finish(false);
        beforeTabs = tabSequence();
        const bool policies = red()->focusPolicy() == closePolicy && floatButton->focusPolicy() == floatPolicy;
        const bool inChain = beforeTabs.contains(closeButton.data());
        log << "focus closePolicy=" << int(closePolicy) << " redPolicy=" << int(red()->focusPolicy())
            << " floatPolicy=" << int(floatPolicy) << " unchanged=" << policies
            << " tabs=" << beforeTabs.size() << " closeInChain=" << inChain << Qt::endl;
        if (!policies || inChain != bool(closePolicy & Qt::TabFocus)) return finish(false);
        if (closePolicy != Qt::NoFocus) {
            red()->setFocus(Qt::TabFocusReason);
            if (dock->focusWidget() != red()) return finish(false);
            expectedFocus = closeButton.data();
        } else {
            // Don't force focus onto a command the host excludes from tabbing.
            if (!beforeTabs.isEmpty()) beforeTabs.front()->setFocus(Qt::TabFocusReason);
            expectedFocus = dock->focusWidget();
            if (expectedFocus == red()) return finish(false);
        }
        restore();
    }
    bool checkHeldFeatures() {
        const auto features = dock->features();
        auto *originalGroup = group();
        if (!originalGroup || !features.testFlag(QDockWidget::DockWidgetClosable)) return false;
        int changes = 0;
        auto toggle = [&] {
            dock->setFeatures(features & ~QDockWidget::DockWidgetClosable);
            if (!dock->features().testFlag(QDockWidget::DockWidgetClosable)) ++changes;
            dock->setFeatures(features);
        };
        for (bool released : {false, true}) {
            QPointer<QAbstractButton> lamp = red();
            if (!lamp) return false;
            QTest::mousePress(lamp, Qt::LeftButton);
            if (!lamp || !lamp->isDown()) return false;
            QMetaObject::Connection callback;
            if (released) callback = connect(lamp, &QAbstractButton::released, this, toggle);
            else toggle();
            if (!lamp) return false;
            if (!released) {
                const auto local = lamp->rect().center();
                QMouseEvent move(QEvent::MouseMove, local, lamp->mapTo(dock, local), lamp->mapToGlobal(local),
                                 Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
                QCoreApplication::sendEvent(lamp, &move);
                log << "move before release rearmed=" << (lamp && lamp->isDown()) << Qt::endl;
                if (!lamp || lamp->isDown()) return false;
            }
            QTest::mouseRelease(lamp, Qt::LeftButton);
            disconnect(callback);
            log << "close disabled and restored " << (released ? "on release" : "while held")
                << " changes=" << changes << " closes=" << closes << " toggles=" << toggles
                << " sameGroup=" << (group() == originalGroup) << " mounted=" << mounted()
                << " originalPaints=" << oldPaints << " badPaints=" << badPaints << Qt::endl;
            if (!lamp || red() != lamp || !mounted() || group() != originalGroup || closes || toggles ||
                changes != (released ? 2 : 1) || oldPaints || badPaints) return false;
        }
        watchCaption = false;
        return true;
    }
    void checkClose() {
        if (waiting || !valid || !mounted()) return finish(false);
        if (heldFeatures) {
            QPointer<QAbstractButton> lamp = red();
            QTest::mousePress(lamp, Qt::LeftButton);
            if (!lamp || !lamp->isDown()) return finish(false);
            const auto features = dock->features();
            dock->setFeatures(features ^ QDockWidget::DockWidgetMovable);
            dock->setFeatures(features);
            if (!lamp || !lamp->isDown() || !mounted()) return finish(false);
            QTest::mouseRelease(lamp, Qt::LeftButton);
            log << "unrelated move capability preserved close=" << closes << Qt::endl;
        } else {
            QTest::mouseClick(red(), Qt::LeftButton);
        }
        if (!dock || dock->isVisible() || closes != 1 || toggles != 1 || !main || !main->isVisible())
            return finish(false);
        log << "red dispatched original close once" << Qt::endl;
        waiting = true;
        dock->show();
        QTimer::singleShot(200, this, &DockCheck::restore);
    }
    void restore() {
        if (waiting || !valid || firstPaints != ((drag || focusCheck) ? 1u : (refresh || untitled) ? 4u : 3u) || !mounted()) return finish(false);
        if (!controller) controller = OpenProcess(SYNCHRONIZE, FALSE, qEnvironmentVariableIntValue("WC_DOCK_PID"));
        if (!controller) return finish(false);
        auto *ended = new QWinEventNotifier(controller, this);
        connect(ended, &QWinEventNotifier::activated, this, [this, ended] {
            ended->setEnabled(false);
            if (!dock || !title || !main || group() || !closeButton || !floatButton ||
                !closeButton->isEnabled() || !floatButton->isEnabled() ||
                GetPropW(reinterpret_cast<HWND>(dock->internalWinId()), styler::OwnerProperty)) return finish(false);
            hover(true);
            const auto frame = reinterpret_cast<HWND>(main->internalWinId());
            const bool returned = QtMainFrameReturned(frame) && !GetPropW(frame, styler::OwnerProperty);
            log << "main restored=" << returned << " preserved menu and center=" << businessIntact() << Qt::endl;
            if (!returned || !businessIntact()) return finish(false);
            const bool shown = closeButton->isVisible() && floatButton->isVisible();
            if (focusCheck) {
                const auto restored = tabSequence();
                const bool order = restored == beforeTabs && !restored.contains(nullptr);
                const bool focused = dock->focusWidget() == expectedFocus;
                log << "restored tabs=" << restored.size() << " sameOrder=" << order
                    << " sameFocus=" << focused << " focusTarget=" << bool(expectedFocus)
                    << " closeFocused=" << (dock->focusWidget() == closeButton)
                    << " closes=" << closes << " toggles=" << toggles << Qt::endl;
                if (!order || !focused || closeButton->focusPolicy() != closePolicy ||
                    floatButton->focusPolicy() != floatPolicy) return finish(false);
            }
            hover(false);
            const bool hidden = !closeButton->isVisible() && !floatButton->isVisible();
            log << "after controller exit: hover shows=" << shown << " leave hides=" << hidden << Qt::endl;
            dock->setFloating(false);
            const unsigned expected = !refresh && !untitled && !frames && !drag && !focusCheck;
            finish(shown && hidden && closes == expected && toggles == expected);
        });
        auto stop = OpenEventW(EVENT_MODIFY_STATE, FALSE, qEnvironmentVariable("WC_DOCK_STOP").toStdWString().c_str());
        if (!stop) return finish(false);
        const bool sent = SetEvent(stop);
        CloseHandle(stop);
        if (!sent) finish(false);
    }
};
}

class DockTestFactory : public QGenericPlugin {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID QGenericPluginFactoryInterface_iid FILE "check.json")
public:
    QObject *create(const QString &key, const QString &) override {
        wchar_t desktop[128]{};
        if (key.compare("WindowChangerDockCheck", Qt::CaseInsensitive) ||
            !GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()), UOI_NAME, desktop, sizeof desktop, nullptr) ||
            !std::wstring_view(desktop).starts_with(styler::StartupTestDesktopPrefix)) return nullptr;
        const auto output = qEnvironmentVariable("WC_DOCK_CHECK");
        if (output.isEmpty() || !QFileInfo::exists(output + "/profile")) return nullptr;
        return new DockCheck(output + "/layout.log");
    }
};
#include "check.moc"
