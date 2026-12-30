// Read-only inventory of loose QML and Qt resource bundles beside known kits.
// No QML is evaluated and no libraries from the inventoried applications are loaded.
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDirIterator>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QResource>
#include <QSet>
#include <algorithm>
#include <cstdio>

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    if (app.arguments().size() != 2) return 2;
    QFile manifest(app.arguments().at(1));
    if (!manifest.open(QIODevice::ReadOnly)) return 2;
    auto entries = QJsonDocument::fromJson(manifest.readAll()).array();
    if (entries.isEmpty()) return 2;
    QSet<QString> roots;
    for (auto entry : entries) {
        auto bin = QFileInfo(entry.toObject()["file"].toString()).absoluteDir();
        if (!bin.exists()) continue;
        roots.insert(bin.absolutePath());
        if (bin.dirName().compare("bin", Qt::CaseInsensitive) == 0 && bin.cdUp()) {
            for (auto part : {"qml", "share"}) {
                auto folder = bin.filePath(part);
                if (QDir(folder).exists()) roots.insert(folder);
            }
        }
    }
    auto ordered = roots.values();
    std::sort(ordered.begin(), ordered.end());
    QJsonObject groups, counts;
    QJsonArray bundles, errors;
    const QStringList markers{"FramelessWindowHint", "windowTitleBar", "PART_TitleBar",
        "windowControls", "PART_CaptionButtons", "titleBarItem", "titleBarContent",
        "closeIndicator", "DragHandler", "startSystemMove", "minimizeButton",
        "maximizeButton", "closeButton"};
    QList<QRegularExpression> patterns;
    for (const auto &marker : markers)
        patterns.append(QRegularExpression("\\b" + marker + "\\b"));
    const QRegularExpression comments(R"(/\*[\s\S]*?\*/|//[^\r\n]*)");
    int sources = 0;
    QSet<QString> hashes;
    auto inspect = [&](const QString &file, const QString &origin) {
        QFile qml(file);
        if (!qml.open(QIODevice::ReadOnly) || qml.size() > 8 * 1024 * 1024) {
            errors.append(origin);
            return;
        }
        auto data = qml.readAll();
        ++sources;
        auto hash = QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex());
        bool duplicate = hashes.contains(hash);
        hashes.insert(hash);
        if (duplicate && !groups.contains(hash)) return;
        auto group = groups.value(hash).toObject();
        if (!duplicate) {
            auto text = QString::fromUtf8(data).remove(comments);
            QJsonArray hits;
            for (qsizetype i = 0; i < patterns.size(); ++i)
                if (text.contains(patterns.at(i))) hits.append(markers.at(i));
            if (hits.empty()) return;
            group["markers"] = hits;
        }
        auto files = group["files"].toArray();
        files.append(origin);
        group["files"] = files;
        groups[hash] = group;
    };
    for (const auto &root : ordered) {
        QDirIterator iter(root, {"*.qml", "*.rcc"}, QDir::Files | QDir::NoSymLinks, QDirIterator::Subdirectories);
        int count = 0;
        while (iter.hasNext()) {
            const auto path = iter.next();
            if (path.endsWith(".qml", Qt::CaseInsensitive)) {
                inspect(path, path);
                ++count;
                continue;
            }
            const QString mount = "/qtTitleInventory";
            if (!QResource::registerResource(path, mount)) {
                errors.append(path);
                continue;
            }
            QJsonObject types;
            {
                QDirIterator it(":" + mount, QDir::Files, QDirIterator::Subdirectories);
                while (it.hasNext()) {
                    auto resource = it.next();
                    auto type = it.fileInfo().suffix().toLower();
                    types[type] = types.value(type).toInt() + 1;
                    if (type == "qml") inspect(resource, path + "#" + resource.mid(mount.size() + 1));
                }
            }
            if (!QResource::unregisterResource(path, mount)) return 3;
            bundles.append(QJsonObject{{"file", path}, {"types", types}});
        }
        counts[root] = count;
    }
    QJsonObject report{{"loose", counts}, {"bundles", bundles}, {"qml", sources}, {"unique", hashes.size()},
        {"candidates", groups}, {"errors", errors},
        {"scope", "Static token matches in loose and external resource QML. No embedded binary resources or runtime claims."}};
    auto bytes = QJsonDocument(report).toJson();
    return std::fwrite(bytes.constData(), 1, bytes.size(), stdout) == size_t(bytes.size()) ? 0 : 4;
}
