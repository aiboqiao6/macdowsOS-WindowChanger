// Test-only observer for native Qt Quick windows on a private desktop.
#include "../../startup-hook.h"
#include "../../adapter-api.h"
#include "main-frame-check.h"
#include <QGuiApplication>
#include <QDir>
#include <QFile>
#include <QGenericPlugin>
#include <QVariant>
#include <QPointer>
#include <QSettings>
#include <QTimer>
#include <QEvent>
#include <QWindow>
#include <string_view>

namespace {
class QuickFrame final : public QObject {
    QPointer<QWindow> surface;
    QFile log;
    HWND frame{};

    void record(const QString &name, bool ok) {
        log.write((name + (ok ? "=1\n" : "=0\n")).toUtf8());
        log.flush();
    }
    bool eventFilter(QObject *object, QEvent *event) override {
        if (frame || event->type() != QEvent::Expose) return false;
        auto *w = qobject_cast<QWindow *>(object);
        if (!w || w->type() != Qt::Window || !w->inherits("QQuickWindow") || !w->isExposed()) return false;
        surface = w;
        frame = reinterpret_cast<HWND>(w->winId());
        log.write(QByteArray("type=") + w->metaObject()->className() + " flags=" +
                  QByteArray::number(quint32(w->flags()),16) + "\n");
        record("firstExpose", QtMainFrameReady(frame));
        return false;
    }
    void command(HWND target, UINT id) {
        SendMessageW(target, WM_ENTERMENULOOP, 0, 0);
        SendMessageW(target, WM_MENUSELECT, MAKEWPARAM(id, MF_MOUSESELECT), LPARAM(GetMenu(target)));
        SendMessageW(target, WM_MENUSELECT, MAKEWPARAM(0, 0xffff), 0);
        SendMessageW(target, WM_EXITMENULOOP, 0, 0);
        SendMessageW(target, WM_COMMAND, id, 0);
    }
    void panel(int round) {
        if (!surface) return;
        auto *button = surface->findChild<QObject *>("openPanel");
        if (!button || !QMetaObject::invokeMethod(button, "click")) { record("button", false); return; }
        QTimer::singleShot(180, this, [this, round] {
            if (!surface) return;
            auto *child = surface->findChild<QWindow *>("ownedPanel");
            HWND h = child && child->isExposed() ? reinterpret_cast<HWND>(child->winId()) : nullptr;
            bool ready = h && GetWindow(h, GW_OWNER) == frame && QtMainFrameReady(h) &&
                         surface->property("actions").toInt() == round;
            record("panel" + QString::number(round), ready);
            if (!ready) return;
            command(h, 0xefa0);
            QTimer::singleShot(180, this, [this, round, h] {
                record("close" + QString::number(round), surface && !IsWindowVisible(h) &&
                       surface->property("closes").toInt() == round && QtMainFrameReady(frame));
                if (round == 1) panel(2);
            });
        });
    }
    void exercise() {
        if (!surface || !frame) { record("window", false); return; }
        record("early", quintptr(GetPropW(frame, styler::AttachTimingProperty)) == 1 &&
                        quintptr(GetPropW(frame, styler::AdapterProperty)) == 257);
        if (!QtMainFrameReady(frame)) { record("initial",false); return; }
        if (surface->objectName() == "QuickFrameFixture") { panel(1); return; }
        SendMessageW(frame, WM_THEMECHANGED, 0, 0);
        record("theme", QtMainFrameReady(frame));
        command(frame, 0xefa2);
        QTimer::singleShot(180, this, [this] {
            record("maximized", surface && IsZoomed(frame) && QtMainFrameReady(frame));
            if (!surface || !IsZoomed(frame)) return;
            command(frame, 0xefa2);
            QTimer::singleShot(180, this, [this] {
                record("restored", surface && !IsZoomed(frame) && QtMainFrameReady(frame));
                if (!surface) return;
                surface->showFullScreen();
                QTimer::singleShot(180, this, [this] {
                    record("fullscreen", surface && surface->visibility() == QWindow::FullScreen && !GetMenu(frame));
                    if (!surface) return;
                    surface->showNormal();
                    QTimer::singleShot(180, this, [this] {
                        record("normal", surface && QtMainFrameReady(frame));
                    });
                });
            });
        });
    }
public:
    explicit QuickFrame(const QDir &dir) : log(dir.filePath("quickframe.log")) {
        if (!log.open(QIODevice::WriteOnly | QIODevice::NewOnly)) return;
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, dir.absolutePath());
        QSettings::setDefaultFormat(QSettings::IniFormat);
        qApp->installEventFilter(this);
        QTimer::singleShot(700, this, &QuickFrame::exercise);
    }
};
}
class QuickFrameFactory final : public QGenericPlugin {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID QGenericPluginFactoryInterface_iid FILE "survey.json")
public:
    QObject *create(const QString &key, const QString &) override {
        const QDir dir(qEnvironmentVariable("WC_QUICK_FRAME_CHECK"));
        wchar_t desktop[144]{};
        if (key.compare("WindowChangerTitleSurvey", Qt::CaseInsensitive) ||
            !GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()), UOI_NAME, desktop, sizeof desktop, nullptr) ||
            !std::wstring_view(desktop).starts_with(styler::StartupTestDesktopPrefix) ||
            !dir.isAbsolute() || !dir.exists("quickframe.test")) return nullptr;
        return new QuickFrame(dir);
    }
};
#include "quickframe.moc"
