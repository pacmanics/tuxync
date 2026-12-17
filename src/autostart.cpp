// SPDX-FileCopyrightText: 2026 PacmanicS
// SPDX-License-Identifier: GPL-3.0-or-later

#include "autostart.h"

namespace Autostart {
QString path() {
    return QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) +
           "/autostart/tuxync.desktop";
}

static bool usable(const QString &executable) {
    QFileInfo file(executable);
    return file.isAbsolute() && file.isFile() && file.isExecutable() &&
           !executable.contains('\n') && !executable.contains('\r');
}

static QString command(QString path) {
    path.replace('%', "%%");
    path.replace("\\", "\\\\\\\\");
    for (QChar c : QString("\"$`"))
        path.replace(c, QString("\\\\") + c);
    return "Exec=\"" + path + "\"";
}

void migrate(const QString &executable) {
    // Only replace the exact service-only entry written by the previous GUI.
    QFile file(path());
    if (!usable(executable) || QFileInfo(file).isSymLink() || !file.open(QIODevice::ReadOnly))
        return;
    const auto bytes = file.read(8192);
    if (!file.atEnd() || bytes.count('\n') != 4 ||
        !bytes.startsWith("[Desktop Entry]\nType=Application\nName=Tuxync\nExec=\"/") ||
        !bytes.endsWith("\" --service\n"))
        return;
    file.close();
    setEnabled(executable, true);
}

bool enabled(const QString &executable) {
    QFile file(path());
    if (!usable(executable) || !file.open(QIODevice::ReadOnly))
        return false;
    bool desktop = false, matches = false;
    while (!file.atEnd()) {
        const auto line = QString::fromUtf8(file.readLine()).trimmed();
        if (line.startsWith('['))
            desktop = line == "[Desktop Entry]";
        if (!desktop)
            continue;
        if (line == "Hidden=true" || line == "X-GNOME-Autostart-enabled=false")
            return false;
        if (line.startsWith("Exec="))
            matches = line == command(executable);
    }
    return matches;
}

bool setEnabled(const QString &executable, bool on) {
    const auto target = path();
    if (!on)
        return !QFile::exists(target) || QFile::remove(target);
    if (!usable(executable) || !QDir().mkpath(QFileInfo(target).absolutePath()))
        return false;
    QSaveFile file(target);
    const auto data = ("[Desktop Entry]\nType=Application\nName=Tuxync\n" + command(executable) +
                       "\nTerminal=false\nX-GNOME-Autostart-enabled=true\n")
                          .toUtf8();
    return file.open(QIODevice::WriteOnly) && file.write(data) == data.size() && file.commit() &&
           enabled(executable);
}
} // namespace Autostart
