// Isolated observer. The application receives a local generated PPM.
// No title adapter is loaded or invoked by this plugin.
#include "../../startup-hook.h"
#include "../../adapter-api.h"
#include "main-frame-check.h"
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QGenericPlugin>
#include <QKeyEvent>
#include <QPointer>
#include <QSettings>
#include <QTimer>
#include <QWidget>
#include <QWindow>
#include <string_view>

namespace {
class Canvas final : public QObject {
    QPointer<QWidget> widget;
    QFile log;
    HWND frame{};
    bool first{};
    unsigned paints{};
    void record(const QString &name, bool ok) {
        log.write((name + (ok ? "=1\n" : "=0\n")).toUtf8());
        log.flush();
    }
    bool eventFilter(QObject *object, QEvent *event) override {
        if (event->type() != QEvent::Paint) return false;
        auto *w = qobject_cast<QWidget *>(object);
        if (!w || w->windowType() != Qt::Window || !w->isWindow() || !w->internalWinId()) return false;
        if (!paints++) {
            widget = w;
            frame = reinterpret_cast<HWND>(w->internalWinId());
            first = QtMainFrameReady(frame);
            record("firstPaint", first);
        }
        return false;
    }
    void green() {
        SendMessageW(frame, WM_ENTERMENULOOP, 0, 0);
        SendMessageW(frame, WM_MENUSELECT, MAKEWPARAM(0xefa2, MF_MOUSESELECT), LPARAM(GetMenu(frame)));
        SendMessageW(frame, WM_MENUSELECT, MAKEWPARAM(0, 0xffff), 0);
        SendMessageW(frame, WM_EXITMENULOOP, 0, 0);
        SendMessageW(frame, WM_COMMAND, 0xefa2, 0);
    }
    void key(int code) {
        QKeyEvent down(QEvent::KeyPress, code, Qt::NoModifier);
        QKeyEvent up(QEvent::KeyRelease, code, Qt::NoModifier);
        QApplication::sendEvent(widget, &down);
        if (widget) QApplication::sendEvent(widget, &up);
    }
    void exercise() {
        if (!widget || !frame) { record("window", false); return; }
        using namespace styler;
        auto *surface = widget->windowHandle();
        log.write(QByteArray("type=") + widget->metaObject()->className() + " surface=" +
                  QByteArray::number(int(surface->surfaceType())) + " children=" +
                  QByteArray::number(widget->findChildren<QWidget *>(QString(), Qt::FindDirectChildrenOnly).size()) +
                  " flags=" + QByteArray::number(int(widget->windowFlags()),16) + "\n");
        record("raster", !widget->layout() && surface->surfaceType() == QSurface::RasterSurface);
        record("early", quintptr(GetPropW(frame, AttachTimingProperty)) == 1 &&
                        quintptr(GetPropW(frame, AdapterProperty)) == 256);
        record("initial", QtMainFrameReady(frame));
        if (!QtMainFrameReady(frame) || !widget->inherits("QPixelTool")) return;
        // Compare only the client rendered by the test window in memory.
        // Never capture the desktop or store any rendered image.
        const auto original = widget->grab().toImage();
        key(Qt::Key_Plus);
        const auto larger = widget->grab().toImage();
        key(Qt::Key_Minus);
        const auto back = widget->grab().toImage();
        record("canvasZoom", !original.isNull() && original.size() == larger.size() &&
               original != larger && larger != back);
        SendMessageW(frame, WM_THEMECHANGED, 0, 0);
        record("theme", QtMainFrameReady(frame));
        green();
        QTimer::singleShot(300, this, [this] {
            record("maximized", widget && IsZoomed(frame) && QtMainFrameReady(frame));
            if (widget && IsZoomed(frame)) green();
            QTimer::singleShot(300, this, [this] {
                record("restored", widget && !IsZoomed(frame) && paints > 1 && QtMainFrameReady(frame));
            });
        });
    }
public:
    explicit Canvas(const QDir &dir) : log(dir.filePath("canvas.log")) {
        if (!log.open(QIODevice::WriteOnly | QIODevice::NewOnly)) return;
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, dir.absolutePath());
        QSettings::setDefaultFormat(QSettings::IniFormat);
        qApp->installEventFilter(this);
        QTimer::singleShot(700, this, &Canvas::exercise);
    }
};
}
class CanvasFactory final : public QGenericPlugin {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID QGenericPluginFactoryInterface_iid FILE "survey.json")
public:
    QObject *create(const QString &key, const QString &) override {
        const QDir dir(qEnvironmentVariable("WC_CANVAS_CHECK"));
        wchar_t desktop[144]{};
        if (key.compare("WindowChangerTitleSurvey", Qt::CaseInsensitive) ||
            !GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()), UOI_NAME, desktop, sizeof desktop, nullptr) ||
            !std::wstring_view(desktop).starts_with(styler::StartupTestDesktopPrefix) ||
            !dir.isAbsolute() || !dir.exists("preview.ppm") ||
            !QCoreApplication::arguments().contains(dir.filePath("preview.ppm"))) return nullptr;
        return new Canvas(dir);
    }
};
#include "canvas.moc"
