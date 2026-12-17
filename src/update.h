// SPDX-FileCopyrightText: 2026 PacmanicS
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include <QtCore>

namespace Update {
bool authorized(const QJsonObject &state, const QString &peer, const QString &version);
int apply(QString source, QString peer, QString version);
QString check(QString target, QString id);
struct Release {
    QString version;
    QUrl url;
    QByteArray digest;
    qint64 size = 0;
};
Release release(const QJsonObject &metadata);
bool newer(QString candidate, QString running);
bool busy(const QJsonObject &state);
QString install(QString source, QString target, QString id, QString version);
bool takeOver(const QString &id, const QString &version);
} // namespace Update
