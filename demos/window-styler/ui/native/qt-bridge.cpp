#include "qt-bridge.h"
#include "window-rules.h"
#include <QCoreApplication>
#include <QJsonDocument>
#include <QJsonObject>
QtBridge::QtBridge(HWND controller) : controller_(controller) {
    QVariantMap global{{"kind", 0}, {"pattern", ""}, {"inject", true}, {"theme", 0}, {"backdrop", 0}, {"corner", 2}};
    state_ = {{"rules", QVariantList{global}},
              {"windows", QVariantList{}},
              {"count", 0},
              {"automatic", false},
              {"startup", false},
              {"status", QStringLiteral("正在连接后台控制器…")}};
    QCoreApplication::instance()->installNativeEventFilter(this);
}
QtBridge::~QtBridge() {
    PostMessageW(controller_, styler::frontend::Message(), styler::frontend::Unlink, reinterpret_cast<LPARAM>(window_));
    QCoreApplication::instance()->removeNativeEventFilter(this);
}
void QtBridge::attach(HWND window) {
    window_ = window;
    PostMessageW(controller_, styler::frontend::Message(), styler::frontend::Link, reinterpret_cast<LPARAM>(window_));
}
bool QtBridge::nativeEventFilter(const QByteArray &, void *message, qintptr *result) {
    auto msg = static_cast<MSG *>(message);
    if (msg->hwnd != window_ || msg->message != WM_COPYDATA || reinterpret_cast<HWND>(msg->wParam) != controller_)
        return false;
    auto data = reinterpret_cast<const COPYDATASTRUCT *>(msg->lParam);
    if (!data || data->dwData != styler::frontend::SnapshotTag || !data->lpData || data->cbData < sizeof(wchar_t) ||
        data->cbData > 4 * 1024 * 1024 || data->cbData % sizeof(wchar_t))
        return false;
    auto json = QString::fromWCharArray(static_cast<const wchar_t *>(data->lpData),
                                        static_cast<int>(data->cbData / sizeof(wchar_t) - 1));
    QJsonParseError parse{};
    auto document = QJsonDocument::fromJson(json.toUtf8(), &parse);
    if (parse.error != QJsonParseError::NoError || !document.isObject()) {
        *result = 0;
        return true;
    }
    state_ = document.object().toVariantMap();
    emit stateChanged();
    *result = 1;
    return true;
}
void QtBridge::error(const QString &text, bool modal) {
    state_["status"] = text;
    emit stateChanged();
    if (modal) emit operationFailed(text);
}
void QtBridge::command(const QString &name, const QString &window) {
    using namespace styler::frontend;
    WPARAM command = name == "refresh"      ? Refresh
                     : name == "automatic"  ? Automatic
                     : name == "startup"    ? Startup
                     : name == "apply"      ? Apply
                     : name == "restore"    ? Restore
                     : name == "restoreAll" ? RestoreAll
                     : name == "exit"       ? Exit
                                            : Snapshot;
    LPARAM argument =
        command == Automatic ? !state_.value("automatic").toBool() : static_cast<LPARAM>(window.toULongLong());
    if (!PostMessageW(controller_, Message(), command, argument))
        error(QStringLiteral("后台控制器连接已断开"), true);
}
bool QtBridge::save(const QVariantList &values) {
    std::vector<styler::settings::WindowRule> rules;
    for (const auto &value : values) {
        auto map = value.toMap();
        rules.push_back({map.value("kind").toUInt(),
                         map.value("pattern").toString().toStdWString(),
                         map.value("inject").toBool(),
                         {map.value("theme").toUInt(), map.value("backdrop").toUInt(), map.value("corner").toUInt()}});
    }
    if (!styler::settings::ValidRules(rules)) {
        error(QStringLiteral("规则无效或数量超过限制"));
        return false;
    }
    auto text = styler::settings::EncodeRules(rules);
    COPYDATASTRUCT data{styler::frontend::RulesTag, static_cast<DWORD>((text.size() + 1) * sizeof(wchar_t)),
                        text.data()};
    DWORD_PTR result{};
    if (!SendMessageTimeoutW(controller_, WM_COPYDATA, reinterpret_cast<WPARAM>(window_),
                             reinterpret_cast<LPARAM>(&data), SMTO_ABORTIFHUNG, 1500, &result) ||
        !result) {
        error(QStringLiteral("规则保存未确认，请重试"), true);
        return false;
    }
    return true;
}
bool QtBridge::updateRule(int index, bool inject, int theme, int backdrop, int corner) {
    auto rules = state_.value("rules").toList();
    if (index < 0 || index >= rules.size())
        return false;
    auto map = rules[index].toMap();
    map["inject"] = inject;
    map["theme"] = theme;
    map["backdrop"] = backdrop;
    map["corner"] = corner;
    rules[index] = map;
    return save(rules);
}
bool QtBridge::addRule(int kind, const QString &pattern) {
    auto text = pattern.trimmed();
    if ((kind != 1 && kind != 2) || text.isEmpty()) {
        error(QStringLiteral("请输入进程文件名或窗口类"));
        return false;
    }
    auto rules = state_.value("rules").toList();
    for (const auto &value : rules) {
        auto map = value.toMap();
        if (map.value("kind").toInt() == kind &&
            map.value("pattern").toString().compare(text, Qt::CaseInsensitive) == 0) {
            error(QStringLiteral("该规则已存在"));
            return false;
        }
    }
    rules.append(
        QVariantMap{{"kind", kind}, {"pattern", text}, {"inject", true}, {"theme", 0}, {"backdrop", 0}, {"corner", 0}});
    return save(rules);
}
bool QtBridge::removeRule(int index) {
    auto rules = state_.value("rules").toList();
    if (index <= 0 || index >= rules.size())
        return false;
    rules.removeAt(index);
    return save(rules);
}
