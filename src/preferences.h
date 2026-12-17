// SPDX-FileCopyrightText: 2026 PacmanicS
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include <QtCore>
#include <optional>

namespace Preferences {
constexpr int fileLimit = 4096;
QJsonObject portable(const QJsonObject &settings);
QByteArray encodeBackup(const QJsonObject &settings);
std::optional<QJsonObject> decodeBackup(const QByteArray &bytes);
QString preview(const QJsonObject &settings);
} // namespace Preferences
