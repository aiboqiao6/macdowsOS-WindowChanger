#pragma once
#include <QObject>
#include <QVariantMap>
#include <QAbstractNativeEventFilter>
#include "frontend-protocol.h"
class QtBridge : public QObject, public QAbstractNativeEventFilter {
    Q_OBJECT
    Q_PROPERTY(QVariantMap state READ state NOTIFY stateChanged)
  public:
    explicit QtBridge(HWND controller);
    ~QtBridge() override;
    QVariantMap state() const {
        return state_;
    }
    void attach(HWND window);
    bool nativeEventFilter(const QByteArray &, void *, qintptr *) override;
    Q_INVOKABLE void command(const QString &name, const QString &window = {});
    Q_INVOKABLE bool updateRule(int index, bool inject, int theme, int backdrop, int corner);
    Q_INVOKABLE bool addRule(int kind, const QString &pattern);
    Q_INVOKABLE bool removeRule(int index);
  signals:
    void stateChanged();
    void operationFailed(const QString &text);

  private:
    bool save(const QVariantList &rules);
    void error(const QString &text, bool modal = false);
    HWND controller_{}, window_{};
    QVariantMap state_;
};
