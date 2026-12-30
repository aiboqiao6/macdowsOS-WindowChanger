// Observe the Qt Widgets frame, separate Quick preview and a temporary modeless form.
// This plugin is scoped to the isolated SDK sample and never imports data.
#include "../../startup-hook.h"
#include "main-frame-check.h"
#include <QApplication>
#include <QDialog>
#include <QDir>
#include <QFile>
#include <QGenericPlugin>
#include <QMainWindow>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QTimer>
#include <QWindow>
#include <string_view>

namespace {
class QuickPreview final : public QObject {
    QFile log;
    QPointer<QMainWindow> main;
    QPointer<QWindow> view;
    QPointer<QPlainTextEdit> editor;
    QString initial;
    HWND root{}, preview{};
    int dialogs{}, returned{};

    void record(QByteArray key, bool ok) {
        log.write(key + (ok ? "=1\n" : "=0\n"));
        log.flush();
    }
    static void command(HWND h, UINT id) {
        SendMessageW(h, WM_ENTERMENULOOP, 0, 0);
        SendMessageW(h, WM_MENUSELECT, MAKEWPARAM(id, MF_MOUSESELECT), LPARAM(GetMenu(h)));
        SendMessageW(h, WM_MENUSELECT, MAKEWPARAM(0, 0xffff), 0);
        SendMessageW(h, WM_EXITMENULOOP, 0, 0);
        SendMessageW(h, WM_COMMAND, id, 0);
    }
    bool intact() const {
        return main && editor && editor->toPlainText()==initial && view && view->isVisible() &&
               view->handle() && HWND(view->winId())==preview && !IsChild(root,preview) &&
               !(GetWindowLongW(preview,GWL_STYLE)&WS_CAPTION) &&
               !GetPropW(preview,styler::InlineProperty) && QtMainFrameReady(root);
    }
    void open() {
        if (!main || !intact()) return;
        auto *button=main->findChild<QPushButton *>("importButton");
        if (button && button->isVisible() && button->isEnabled()) button->click();
    }
    bool eventFilter(QObject *object, QEvent *event) override {
        if (event->type()==QEvent::Show) {
            if (auto *w=qobject_cast<QWidget *>(object); w && w->isWindow())
                log.write(QByteArray("shown=")+w->metaObject()->className()+" modal="+
                          QByteArray::number(w->isModal())+"\n");
        }
        if (event->type()!=QEvent::Paint) return false;
        if (!main) {
            auto *w=qobject_cast<QMainWindow *>(object);
            if (!w || !w->isWindow() || !w->internalWinId()) return false;
            main=w;
            root=HWND(w->internalWinId());
            record("mainPaint",QtMainFrameReady(root));
        } else if (auto *d=qobject_cast<QDialog *>(object); d && d->isWindow() &&
                   d->internalWinId() && GetWindow(HWND(d->internalWinId()),GW_OWNER)==root && dialogs==returned && dialogs<2) {
            const auto h=HWND(d->internalWinId());
            const auto index=QByteArray::number(++dialogs);
            record("dialogPaint"+index,QtDialogFrameReady(h) && GetWindow(h,GW_OWNER)==root &&
                   quintptr(GetPropW(h,styler::AdapterProperty))==256);
            connect(d,&QDialog::finished,this,[this,index](int code) {
                ++returned;
                record("rejected"+index,code==QDialog::Rejected);
                QTimer::singleShot(100,this,[this,index] {
                    record("returned"+index,IsWindowEnabled(root) && intact());
                    if (returned==1) open();
                });
            },Qt::SingleShotConnection);
            QTimer::singleShot(300,d,[this,h,index,d] {
                SendMessageW(h,WM_THEMECHANGED,0,0);
                const bool ready=QtDialogFrameReady(h);
                record("dialogTheme"+index,ready && intact() && !d->isModal() && IsWindowEnabled(root));
                if (ready) command(h,0xefa0);
                else d->reject();
            });
        }
        return false;
    }
    void exercise() {
        if (!main) return;
        editor=main->findChild<QPlainTextEdit *>();
        if (editor) initial=editor->toPlainText();
        record("editor",editor!=nullptr);
        for (auto *w : QGuiApplication::allWindows()) {
            log.write(QByteArray("window=")+w->metaObject()->className()+
                      " parent="+(w->parent()?w->parent()->metaObject()->className():"none")+
                      " visible="+QByteArray::number(w->isVisible())+" nativeChild="+
                      QByteArray::number(w->handle() && IsChild(root,HWND(w->winId())))+"\n");
        }
        for (auto *w : QGuiApplication::allWindows())
            if (w->inherits("QQuickView") && w->handle() && !w->parent()) {
                view=w;
                preview=HWND(w->winId());
                break;
            }
        record("mainReady",QtMainFrameReady(root));
        record("viewPresent",view!=nullptr);
        record("viewUnowned",preview && !GetPropW(preview,styler::InlineProperty));
        if (preview) log.write("previewStyle="+QByteArray::number(DWORD(GetWindowLongW(preview,GWL_STYLE)),16)+
                               " flags="+QByteArray::number(int(view->flags()),16)+"\n");
        record("preview",intact());
        if (!intact()) return;
        SendMessageW(root,WM_THEMECHANGED,0,0);
        command(root,0xefa2);
        QTimer::singleShot(200,this,[this] {
            record("maximized",IsZoomed(root) && intact());
            if (IsZoomed(root)) command(root,0xefa2);
            QTimer::singleShot(200,this,[this] {
                record("restored",!IsZoomed(root) && intact());
                open();
            });
        });
    }
public:
    explicit QuickPreview(const QDir &dir) : log(dir.filePath("preview.log")) {
        if (!log.open(QIODevice::WriteOnly|QIODevice::NewOnly)) return;
        qApp->installEventFilter(this);
        QTimer::singleShot(750,this,&QuickPreview::exercise);
    }
};
}
class QuickPreviewFactory final : public QGenericPlugin {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID QGenericPluginFactoryInterface_iid FILE "survey.json")
public:
    QObject *create(const QString &key,const QString &) override {
        const QDir dir(qEnvironmentVariable("WC_PREVIEW_CHECK"));
        wchar_t desktop[144]{};
        if (key.compare("WindowChangerTitleSurvey",Qt::CaseInsensitive) ||
            !GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()),UOI_NAME,desktop,sizeof desktop,nullptr) ||
            !std::wstring_view(desktop).starts_with(styler::StartupTestDesktopPrefix) ||
            !dir.isAbsolute() || QCoreApplication::applicationName().compare("qmleasing",Qt::CaseInsensitive)) return nullptr;
        return new QuickPreview(dir);
    }
};
#include "quick-preview.moc"
