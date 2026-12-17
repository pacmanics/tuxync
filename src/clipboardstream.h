// SPDX-FileCopyrightText: 2026 PacmanicS
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include <QtCore>

struct Link;
struct Service;

// A desktop has one clipboard. A newer selection replaces an incomplete one.
class ClipboardStream {
    struct Transfer {
        QString id;
        QByteArray bytes;
        QJsonArray lengths;
        int offset = 0, total = 0;
        QElapsedTimer activity;
    };
    QHash<QString, Transfer> outgoing;
    Transfer incoming;
    QString sender;
    QByteArray last;
    Service &service;
    void sendPart(Link *link, Transfer &transfer);
    bool part(Link *link, const QJsonObject &message);
    void publish(const QList<QByteArray> &values);

  public:
    explicit ClipboardStream(Service &owner) : service(owner) {}
    QJsonArray formats(const QString &peer) const;
    bool send(const QMimeData *data);
    bool receive(Link *link, const QJsonObject &message);
    void reset(const QString &peer = {});
    void cancelIncoming() {
        incoming = {};
        sender.clear();
    }
    bool active() const { return !sender.isEmpty() || !outgoing.isEmpty(); }
    void expire();
};
