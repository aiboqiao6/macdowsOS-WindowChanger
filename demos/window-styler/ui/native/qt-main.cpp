#include "qt-bridge.h"
#include "protocol.h"
#include <QGuiApplication>
#include <QFont>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickWindow>
#include <QQuickItem>
#include <QQuickStyle>
#include <QSGRendererInterface>
#include <QWinEventNotifier>
#include <QTimer>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QImage>
#include <dwmapi.h>
#include <memory>

namespace {
QQuickItem *FindVisualItem(QQuickItem *item, const QString &objectName) {
    if (item->objectName() == objectName)
        return item;
    for (auto *child : item->childItems())
        if (auto *match = FindVisualItem(child, objectName))
            return match;
    return nullptr;
}
}

int main(int argc, char **argv) {
    QQuickStyle::setStyle(QStringLiteral("Basic"));
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Direct3D11);
    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("WindowChanger"));
    QFont font(QStringLiteral("Microsoft YaHei UI"));
    font.setPixelSize(13);
    app.setFont(font);
    auto arguments = app.arguments();
    auto index = arguments.indexOf("--controller");
    if (index < 0 || index + 1 >= arguments.size())
        return 2;
    auto controller = reinterpret_cast<HWND>(static_cast<quintptr>(arguments[index + 1].toULongLong()));
    if (!IsWindow(controller) || !GetPropW(controller, L"Macdows.WindowChanger.Primary.v3"))
        return 3;
    DWORD pid{};
    GetWindowThreadProcessId(controller, &pid);
    HANDLE process = OpenProcess(SYNCHRONIZE, FALSE, pid);
    if (!process)
        return 4;
    QtBridge backend(controller);
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("Backend"), &backend);
    const bool sharedAlertAvailable = QFile::exists(QStringLiteral(":/files-alert/OperationAlert.qml"));
    engine.rootContext()->setContextProperty(QStringLiteral("SharedFilesAlertAvailable"), sharedAlertAvailable);
    BOOL animationEnabled = TRUE;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animationEnabled, 0);
    engine.rootContext()->setContextProperty(QStringLiteral("SharedFilesAlertMotion"), animationEnabled != FALSE);
    QObject::connect(
        &engine, &QQmlApplicationEngine::objectCreationFailed, &app, [] { QCoreApplication::exit(5); },
        Qt::QueuedConnection);
    engine.load(QUrl(QStringLiteral("qrc:/ui/Main.qml")));
    if (engine.rootObjects().isEmpty()) {
        CloseHandle(process);
        return 5;
    }
    auto window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    if (!window) {
        CloseHandle(process);
        return 6;
    }
    DWORD corner = 2;
    DwmSetWindowAttribute(reinterpret_cast<HWND>(window->winId()), 33, &corner, sizeof(corner));
    backend.attach(reinterpret_cast<HWND>(window->winId()));
    QWinEventNotifier notifier(process);
    QObject::connect(&notifier, &QWinEventNotifier::activated, &app, [&] { app.quit(); });
    int testIndex = arguments.indexOf("--self-test");
    std::unique_ptr<QTimer> test;
    if (testIndex >= 0 && testIndex + 1 < arguments.size()) {
        const auto output = arguments[testIndex + 1];
        QDir().mkpath(output);
        test = std::make_unique<QTimer>();
        auto stage = std::make_shared<int>(0), checks = std::make_shared<int>(0), failures = std::make_shared<int>(0);
        auto ticks = std::make_shared<int>(0);
        QObject::connect(test.get(), &QTimer::timeout, &app, [&, output, stage, checks, failures, ticks, sharedAlertAvailable] {
            auto state = backend.state();
            auto verify = [&](bool ok) {
                ++*checks;
                if (!ok) {
                    ++*failures;
                    QFile log(output + "/failed-checks.txt");
                    if (log.open(QIODevice::Append))
                        log.write(QString("stage %1, check %2\n").arg(*stage).arg(*checks).toUtf8());
                }
            };
            if (++*ticks > 150) {
                app.exit(7);
                return;
            }
            // Self-tests may operate only on explicitly PID-scoped test controllers.
            if (state.value("scope").toString().isEmpty())
                return;
            auto windows = state.value("windows").toList();
            if (windows.isEmpty() || state.value("count").toInt() < 2) {
                backend.command("refresh");
                return;
            }
            if (*stage < 4) {
                window->setProperty("page", *stage % 4);
                ++*stage;
                return;
            }
            if (*stage == 4) {
                // Capture one page per rendered frame, with the same QML scene used in production.
                window->setProperty("page", 0);
                ++*stage;
                return;
            }
            if (*stage >= 5 && *stage <= 8) {
                const QStringList names{"rules", "windows", "settings", "adapters"};
                int page = *stage - 5;
                if (page == 3) {
                    auto *list = window->findChild<QObject *>(QStringLiteral("adapterList"));
                    verify(list && list->property("count").toInt() > 0 &&
                           list->property("count").toInt() == state.value("adapters").toList().size());
                }
                verify(window->grabWindow().save(output + "/" + names[page] + ".png"));
                window->setProperty("page", (page + 1) % names.size());
                ++*stage;
                return;
            }
            if (*stage == 9) {
                auto *add = window->findChild<QObject *>(QStringLiteral("addRuleButton"));
                verify(add && QMetaObject::invokeMethod(add, "clicked"));
                ++*stage;
                return;
            }
            if (*stage == 10) {
                auto *picker = window->findChild<QObject *>(QStringLiteral("ruleWindowPicker"));
                verify(picker && picker->property("opened").toBool());
                verify(window->grabWindow().save(output + "/rule-picker.png"));
                auto *confirm = window->findChild<QObject *>(QStringLiteral("confirmRuleButton"));
                verify(confirm && confirm->property("enabled").toBool() &&
                       QMetaObject::invokeMethod(confirm, "clicked"));
                ++*stage;
                return;
            }
            if (*stage == 11) {
                verify(state.value("rules").toList().size() == 2);
                verify(window->property("currentRule").toInt() == 1);
                auto *theme = FindVisualItem(window->contentItem(), QStringLiteral("themeRuleCombo"));
                verify(theme && theme->property("enabled").toBool() &&
                       QMetaObject::invokeMethod(theme, "activated", Q_ARG(int, 3)));
                ++*stage;
                return;
            }
            if (*stage == 12) {
                const auto rules = state.value("rules").toList();
                verify(rules.size() == 2 && rules[1].toMap().value("theme").toInt() == 3);
                auto target = reinterpret_cast<HWND>(
                    static_cast<quintptr>(windows.first().toMap().value("handle").toString().toULongLong()));
                BOOL dark{};
                verify(SUCCEEDED(DwmGetWindowAttribute(target, 20, &dark, sizeof(dark))) && dark);
                auto *remove = window->findChild<QObject *>(QStringLiteral("removeRuleButton"));
                verify(remove && remove->property("enabled").toBool() &&
                       QMetaObject::invokeMethod(remove, "clicked"));
                ++*stage;
                return;
            }
            if (sharedAlertAvailable && *stage < 16) {
                auto *loader = window->findChild<QObject *>(QStringLiteral("operationAlertLoader"));
                auto *alert = loader ? loader->property("item").value<QObject *>() : nullptr;
                verify(alert != nullptr);
                if (!alert) {
                    *stage = 16;
                    return;
                }
                const QString errorText = QStringLiteral("规则保存未确认，请重试");
                if (*stage == 13) {
                    // A scoped controller rejects a rules update from an unlinked HWND.
                    backend.attach(nullptr);
                    verify(!backend.updateRule(0, true, 0, 0, 2));
                    backend.attach(reinterpret_cast<HWND>(window->winId()));
                    verify(QFile::exists(QStringLiteral(":/files-shaders/dialog-glass.frag.qsb")));
                    ++*stage;
                } else if (*stage == 14 && alert->property("opened").toBool()) {
                    verify(alert->property("message").toString() == errorText);
                    verify(alert->property("modal").toBool() && alert->property("backdropSource").value<QObject *>());
                    verify(QMetaObject::invokeMethod(alert, "reject"));
                    ++*stage;
                } else if (*stage == 15 && !alert->property("visible").toBool()) {
                    ++*stage;
                }
                return;
            }
            verify(state.value("rules").toList().size() == 1);
            QFile report(output + "/qt-ui.json");
            if (report.open(QIODevice::WriteOnly))
                report.write(
                    QJsonDocument(QJsonObject{{"checks", *checks}, {"failures", *failures}, {"qt", qVersion()}})
                        .toJson());
            app.exit(*failures ? 1 : 0);
        });
        test->start(200);
    }
    int result = app.exec();
    notifier.setEnabled(false);
    CloseHandle(process);
    return result;
}
