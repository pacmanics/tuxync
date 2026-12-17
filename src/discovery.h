// SPDX-FileCopyrightText: 2026 PacmanicS
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include <QtNetwork>

class Discovery : public QObject {
    QUdpSocket socket;
    quint16 requestedPort = 0;
    quint16 previousPort = 0;
    QHash<QString, qint64> seen;
    QElapsedTimer clock;
    bool subsystem = false;
    int listenPort = 0;
    int replies = 0;
    qint64 replyWindow = 0;

    void receive(QUdpSocket &source);
    QByteArray advertisement() const;

  public:
    bool visible = false;
    QJsonObject found;
    QStringList interfaces;
    QString error;
    Discovery();
    void configure(bool client, int port, bool advertise, quint16 requested, quint16 previous);
    quint16 boundPort() const { return socket.localPort(); }
    void probe();
    QStringList alternatives(const QString &hostname, const QString &savedAddress,
                             int savedPort) const;
};
