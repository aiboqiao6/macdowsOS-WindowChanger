#include "qt-mdi-document.h"
#include "qt-stock-dock.h"
#include <QGenericPlugin>
#include <QHash>
#include <QDir>
#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <cstdlib>
#include <QLibrary>
#include <QRegularExpression>
#include "native-frame-link.h"

namespace {
// Opt-in Qt generic plugin. The application filter only discovers new
// areas/menu bars. All subsequent title work is local to the affected area.
class MdiHosts final : public QObject {
    macdows::MdiMenuOrigins origins;
    struct Binding {
        QPointer<QMenuBar> menu;
        QPointer<macdows::MdiTitle> title;
    };
    QHash<QMdiArea *, Binding> hosts;
    QHash<QMdiSubWindow *, QPointer<macdows::MdiDocument>> documents;
    void bind(QMdiArea *area) {
        auto *frame = qobject_cast<QMainWindow *>(area->window());
        auto *bar = frame ? qobject_cast<QMenuBar *>(frame->menuWidget()) : nullptr;
        auto it = hosts.find(area);
        if (it != hosts.end()) {
            if (bar && it->menu == bar && it->title)
                return;
            delete it->title.data();
            hosts.erase(it);
        }
        if (!bar)
            return;
        auto *title = new macdows::MdiTitle(area, bar, &origins);
        title->setParent(this);
        hosts.insert(area, {bar, title});
        connect(area, &QObject::destroyed, title, [this, area, title] {
            hosts.remove(area);
            title->deleteLater();
        });
    }
    bool eventFilter(QObject *obj, QEvent *e) override {
        if (e->type() == QEvent::ActionAdded)
            origins.actionAdded(obj);
        if (e->type() != QEvent::Show)
            return false;
        if (auto *doc = qobject_cast<QMdiSubWindow *>(obj)) {
            if (doc->mdiArea() && !documents.contains(doc)) {
                documents.insert(doc, nullptr);
                auto *title = new macdows::MdiDocument(doc, &origins);
                title->setParent(this);
                documents[doc] = title;
                connect(doc, &QObject::destroyed, title, [this, doc, title] {
                    documents.remove(doc);
                    title->deleteLater();
                });
            }
        } else if (auto *area = qobject_cast<QMdiArea *>(obj)) {
            bind(area);
        } else if (auto *menu = qobject_cast<QMenuBar *>(obj)) {
            auto *host = qobject_cast<QMainWindow *>(menu->window());
            if (host && host->menuWidget() == menu)
                for (auto *child : host->findChildren<QMdiArea *>())
                    if (child->window() == host && child->isVisible())
                        bind(child);
        }
        return false;
    }

  public:
    MdiHosts() {
        qApp->installEventFilter(this);
    }
};
// Separate plugin key so an application can choose either layout family.
class DockHosts final : public QObject {
    QHash<QDockWidget *, QPointer<macdows::StockDockTitle>> panels;
    bool eventFilter(QObject *object, QEvent *event) override {
        // Polish precedes the first native show even when a restored dock
        // starts floating. Replacing the slot on a visible tool causes a flash.
        if (event->type() != QEvent::Polish && event->type() != QEvent::Show)
            return false;
        auto *dock = qobject_cast<QDockWidget *>(object);
        // An application-owned title can be removed while the panel stays
        // visible. Keep the local observer, leaving that slot untouched
        // until the dock actually returns to the stock layout.
        if (!dock || panels.contains(dock))
            return false;
        panels.insert(dock, nullptr);
        auto *adapter = new macdows::StockDockTitle(dock);
        adapter->setParent(this);
        panels[dock] = adapter;
        connect(dock, &QObject::destroyed, adapter, [this, dock, adapter] {
            panels.remove(dock);
            adapter->deleteLater();
        });
        return false;
    }

  public:
    DockHosts() {
        qApp->installEventFilter(this);
    }
};
} // namespace
namespace macdows {
QObject *createTitleHosts(styler::OpenNativeFrameV1);
}

// An ordinary -plugin WindowChangerTitle remains standalone. Only the
// verified bundle opts into the matching USER32 adapter in its own root.
static styler::OpenNativeFrameV1 packagedFrame(const QString &spec) {
    const auto match = QRegularExpression(QStringLiteral("^frame-([0-9a-f]{12})-([0-9a-f]{64})$")).match(spec);
    if (!match.hasMatch())
        return nullptr;
    wchar_t path[32768]{};
    HMODULE self{};
    static const wchar_t anchor[] = L"TitleHost";
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            anchor, &self))
        return nullptr;
    const auto size = GetModuleFileNameW(self, path, 32768);
    if (!size || size >= 32768)
        return nullptr;
    auto dir = QFileInfo(QString::fromWCharArray(path, int(size))).absoluteDir();
    if (dir.dirName() != "generic" || !dir.cdUp() || !dir.dirName().startsWith("qt-"))
        return nullptr;
    // Qt has already cached its plugin search paths. Return the launch-only
    // prefix before a compiler, IDE or other host starts a separate process.
    const auto paths = qEnvironmentVariable("QT_PLUGIN_PATH");
    const auto separator = paths.indexOf(';');
    if (!paths.isEmpty() && QDir(paths.left(separator)) == dir) {
        const auto prior = separator < 0 ? QString{} : paths.mid(separator + 1);
        _wputenv_s(L"QT_PLUGIN_PATH", prior.toStdWString().c_str());
    }
    if (!dir.cdUp() || dir.dirName() != "host" || !dir.cdUp())
        return nullptr;
    QFile frame(dir.absoluteFilePath("MacdowsMenuInline-8-" + match.captured(1) + ".dll"));
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!frame.open(QIODevice::ReadOnly) || !hash.addData(&frame) ||
        hash.result().toHex() != match.captured(2).toLatin1())
        return nullptr;
    return reinterpret_cast<styler::OpenNativeFrameV1>(QLibrary::resolve(frame.fileName(), "MacdowsNativeFrameV1"));
}

class MdiFactory final : public QGenericPlugin {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID QGenericPluginFactoryInterface_iid FILE "qt-mdi-plugin.json")
    QPointer<MdiHosts> active;
    QPointer<DockHosts> docks;
    QPointer<QObject> titles;

  public:
    QObject *create(const QString &key, const QString &spec) override {
        if (!qobject_cast<QApplication *>(QCoreApplication::instance()))
            return nullptr;
        if (!titles && !key.compare("WindowChangerTitle", Qt::CaseInsensitive)) {
            titles = macdows::createTitleHosts(packagedFrame(spec));
            return titles;
        }
        if (!macdows::childTitleVersion() ||
            (QT_VERSION < QT_VERSION_CHECK(6, 0, 0) && qstrcmp(qVersion(), QT_VERSION_STR)))
            return nullptr;
        if (!docks && !key.compare("WindowChangerDock", Qt::CaseInsensitive)) {
            docks = new DockHosts;
            return docks;
        }
        if (active || key.compare("WindowChangerMdi", Qt::CaseInsensitive))
            return nullptr;
        active = new MdiHosts;
        return active;
    }
};
#include "qt-mdi-plugin.moc"
