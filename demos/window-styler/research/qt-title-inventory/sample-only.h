#pragma once
#include <windows.h>
#include <shellapi.h>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcessEnvironment>
#include <QRegularExpression>

// Separate from the private-desktop survey key. Only the launcher may
// provide the generated sample, on this new process's stdin after the ack.
inline bool sampleOnlyEnvironment(const QString &path) {
    if (GetFileType(GetStdHandle(STD_INPUT_HANDLE))!=FILE_TYPE_PIPE ||
        GetFileType(GetStdHandle(STD_OUTPUT_HANDLE))!=FILE_TYPE_PIPE) return false;
    int count{};
    auto argv=CommandLineToArgvW(GetCommandLineW(),&count);
    if (!argv) return false;
    const bool stock=count==4;
    const bool command=(stock || (count==6 && !wcscmp(argv[1],L"-plugin") && !wcscmp(argv[2],L"WindowChangerTitle"))) &&
        !wcscmp(argv[count-3],L"-plugin") && !wcscmp(argv[count-2],L"WindowChangerSampleFrames") &&
        !wcscmp(argv[count-1],L"--stdio");
    LocalFree(argv);
    if (!command) return false;
    auto env=QProcessEnvironment::systemEnvironment();
    for (const auto *key:{"INTERACTIVE_SAMPLE","VIEWER","EXERCISE_VIEWER","TITLE_PLUGIN","VIEWER_STREAM",
                          "TITLE_FRAMES_ONLY","VIEWER_BAR"}) {
        const auto name=QStringLiteral("WC_SURVEY_")+key;
        const bool off=name.endsWith("_BAR") || (stock && name.endsWith("_TITLE_PLUGIN"));
        if (env.value(name)!=(off ? "0" : "1")) return false;
        env.remove(name);
    }
    const auto host=env.value("WC_SURVEY_SAMPLE_HOST");
    if (host.isEmpty() || QFileInfo(host)!=QFileInfo(QCoreApplication::applicationFilePath())) return false;
    env.remove("WC_SURVEY_SAMPLE_HOST");
    env.remove("WC_SURVEY_FILE");
    for (const auto &key:env.keys()) if (key.startsWith("WC_SURVEY_",Qt::CaseInsensitive)) return false;
    const auto cwd=QDir::current();
    auto parent=cwd;
    if (cwd.dirName()!="profile" || !parent.cdUp() ||
        !QRegularExpression("^viewer-[0-9]{8}-[0-9]{12}$").match(parent.dirName()).hasMatch() ||
        QDir::fromNativeSeparators(path)!=parent.filePath("windows.json") || QFileInfo::exists(path)) return false;
    for (const auto *key:{"HOME","USERPROFILE","TEMP","TMP"})
        if (QDir::fromNativeSeparators(env.value(key))!=cwd.absolutePath()) return false;
    if (QDir::fromNativeSeparators(env.value("APPDATA"))!=cwd.filePath("AppData/Roaming") ||
        QDir::fromNativeSeparators(env.value("LOCALAPPDATA"))!=cwd.filePath("AppData/Local")) return false;
    QFile sample(cwd.filePath("WindowChangerSample.png"));
    return sample.open(QIODevice::ReadOnly) && sample.size()<1024 &&
        QCryptographicHash::hash(sample.readAll(),QCryptographicHash::Sha256).toHex()==
        "6bb8b3d5c3f85676b0b0d9788679cad9c3d1b7eb01f096a88514f4e796528dd1";
}
