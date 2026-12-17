// SPDX-FileCopyrightText: 2026 PacmanicS
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include <QtCore>
using Json = QJsonObject;
using Array = QJsonArray;
struct Monitor {
    QString owner, key, label;
    QRect native, area;
    bool online;
    bool operator==(const Monitor &) const = default;
    QPoint translate(QPoint virtualPoint) const;
};
QList<Monitor> monitors(const Json &state);
int neighbor(const QList<Monitor> &screens, int from, QPoint position, QPoint delta, int margin);
bool fits(QRect proposed, const QList<QRect> &others);
QPoint snapDisplay(QRect proposed, QPoint previous, const QList<QRect> &others, int radius);
