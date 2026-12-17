// SPDX-FileCopyrightText: 2026 PacmanicS
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include <QtDBus>

struct Input;
class PortalSession : public QObject {
    Q_OBJECT
    QString requestPath;
    using Response = std::function<void(QVariantMap)>;
    Response pending;
  private slots:
    void response(uint code, QVariantMap results);
    void sessionClosed();

  protected:
    Input &input;
    const QString portal = "org.freedesktop.portal.Desktop";
    const QString path = "/org/freedesktop/portal/desktop";
    const QString iface;
    QDBusConnection bus = QDBusConnection::sessionBus();
    QDBusObjectPath session;
    QTimer timeout;
    QSocketNotifier *notifier = nullptr;
    bool closed = false;
    PortalSession(Input &owner, QString name);
    QString begin();
    void call(QString method, QVariantList args, std::function<void(QVariant)> done);
    void request(QString method, QVariantList args, Response done, int optionsIndex = 1);
    void fail(QString reason);
    void closeSession();

  public:
    ~PortalSession() override;
    bool ready = false;
    void stop();
};
