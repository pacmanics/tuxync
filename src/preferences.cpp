// SPDX-FileCopyrightText: 2026 PacmanicS
// SPDX-License-Identifier: GPL-3.0-or-later

#include "preferences.h"

namespace {
struct Field {
    const char *key;
    const char *label;
    int initial, minimum, maximum;
};
constexpr Field fields[] = {{"escape", "Emergency Return", 12, 1, 12},
                            {"resistance", "Mouse movements to switch", 2, 1, 50},
                            {"margin", "Blocked area at each end", 0, 0, 4096},
                            {"port", "Subsystem TCP port", 0, 1024, 65535},
                            {"discoveryPort", "Discovery UDP port", 0, 1024, 65535}};
} // namespace

QJsonObject Preferences::portable(const QJsonObject &settings) {
    QJsonObject result;
    for (const auto &field : fields)
        result[field.key] = settings.value(field.key).toInt(field.initial);
    return result;
}

QByteArray Preferences::encodeBackup(const QJsonObject &settings) {
    return QJsonDocument(QJsonObject{{"version", 1}, {"preferences", portable(settings)}}).toJson();
}

std::optional<QJsonObject> Preferences::decodeBackup(const QByteArray &bytes) {
    if (bytes.size() > fileLimit)
        return {};
    const auto root = QJsonDocument::fromJson(bytes).object();
    const auto values = root["preferences"].toObject();
    if (root.size() != 2 || root["version"].toInt() != 1 || values.size() != std::ssize(fields))
        return {};
    for (const auto &field : fields) {
        const auto n = values[field.key].toInt(-1);
        if (n != field.initial && (n < field.minimum || n > field.maximum))
            return {};
    }
    return values;
}

QString Preferences::preview(const QJsonObject &settings) {
    QStringList lines;
    for (const auto &field : fields) {
        int n = settings.value(field.key).toInt(field.initial);
        auto value = QString::number(n);
        if (field.minimum == 1024 && n == 0)
            value = "Automatic";
        if (qstrcmp(field.key, "escape") == 0)
            value.prepend('F');
        if (qstrcmp(field.key, "margin") == 0)
            value += " px";
        lines << QString::fromLatin1(field.label) + "   " + value;
    }
    return lines.join('\n');
}
