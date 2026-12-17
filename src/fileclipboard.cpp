// SPDX-FileCopyrightText: 2026 PacmanicS
// SPDX-License-Identifier: GPL-3.0-or-later

#include "fileclipboard.h"
#include <fcntl.h>
#include <stdio.h>
#include <sys/stat.h>

static bool systemFile(const QString &path) {
    struct stat info = {};
    return !stat(QFile::encodeName(path).constData(), &info) && S_ISREG(info.st_mode) &&
           info.st_uid == 0 && !(info.st_mode & (S_IWGRP | S_IWOTH));
}

static QSet<QString> directoryHandlers() {
    QSet<QString> result;
    for (const auto &location :
         QStandardPaths::standardLocations(QStandardPaths::ApplicationsLocation)) {
        const QDir applications(location);
        for (const auto &name : applications.entryList({"*.desktop"}, QDir::Files)) {
            QFile file(applications.filePath(name));
            if (!systemFile(file.fileName()) || !file.open(QIODevice::ReadOnly))
                continue;
            bool main = false, manager = false, directory = false;
            QString command;
            while (!file.atEnd()) {
                auto line = file.readLine().trimmed();
                if (line.startsWith('['))
                    main = line == "[Desktop Entry]";
                if (!main)
                    continue;
                if (line.startsWith("Categories="))
                    manager = line.mid(11).split(';').contains("FileManager");
                if (line.startsWith("MimeType="))
                    directory = line.mid(9).split(';').contains("inode/directory");
                if (line.startsWith("Exec="))
                    command = QString::fromUtf8(line.mid(5)).section(' ', 0, 0);
            }
            // Some GTK file managers register directories without a FileManager category.
            static const QStringList gtkManagers{"nemo", "caja", "nautilus", "pcmanfm"};
            if (!directory || (!manager && !gtkManagers.contains(QFileInfo(command).fileName())))
                continue;
            const auto path = QStandardPaths::findExecutable(command);
            if (systemFile(path))
                result.insert(QFileInfo(path).canonicalFilePath());
        }
    }
    // Desktop icon hosts often have no directory MIME registration.
    for (const auto *name : {"nemo-desktop", "xfdesktop", "plasmashell", "pcmanfm-qt",
                             "dde-desktop", "caja", "pcmanfm"}) {
        const auto path = QStandardPaths::findExecutable(name, {"/usr/bin", "/usr/local/bin"});
        if (systemFile(path))
            result.insert(QFileInfo(path).canonicalFilePath());
    }
    return result;
}

bool FileClipboard::trustedManager(const QString &process) {
    static const auto managers = directoryHandlers();
    const auto exe = QFileInfo(process).canonicalFilePath();
    return !exe.isEmpty() && managers.contains(exe) && systemFile(process);
}

static const QString gnome = "x-special/gnome-copied-files";
static const QString mate = "x-special/mate-copied-files";
static const QString kde = "application/x-kde-cutselection";

bool FileClipboard::containsFiles(const QMimeData *data) {
    return data && (data->hasUrls() || data->hasFormat(gnome) || data->hasFormat(mate));
}

QStringList FileClipboard::selection(const QMimeData *data) {
    if (!containsFiles(data) || data->data(kde).startsWith('1'))
        return {};
    QList<QUrl> urls;
    for (const auto &format : {gnome, mate}) {
        if (!data->hasFormat(format))
            continue;
        auto raw = data->data(format);
        // libfm includes the C string terminator in the selection length.
        if (raw.endsWith('\0'))
            raw.chop(1);
        if (raw.contains('\0'))
            return {};
        auto lines = raw.split('\n');
        if (lines.takeFirst().trimmed() != "copy")
            return {};
        QList<QUrl> selection;
        for (auto line : lines)
            if (!line.trimmed().isEmpty())
                selection << QUrl::fromEncoded(line.trimmed(), QUrl::StrictMode);
        if (selection.isEmpty() || (!urls.empty() && selection != urls))
            return {};
        urls = selection;
    }
    if (urls.isEmpty())
        urls = data->urls();
    QStringList paths;
    for (const auto &url : urls) {
        auto path = url.toLocalFile();
        if (!url.isValid() || !url.isLocalFile() || !url.authority().isEmpty() || url.hasQuery() ||
            url.hasFragment() || !QDir::isAbsolutePath(path) || path.contains(QChar::Null) ||
            QDir::cleanPath(path) == "/")
            return {};
        paths << path;
    }
    return paths;
}

bool FileClipboard::begin(const QString &peer, const QDir &destination, qint64 count,
                          const QString &folder) {
    if (count < 1)
        return false;
    if (folder.startsWith('.') || folder.contains('/') ||
        (staging && (owner != peer || folder != tree)))
        return false;
    if (!staging) {
        staging = std::make_unique<QTemporaryDir>(destination.filePath(".tuxync-copy-XXXXXX"));
        if (!staging->isValid()) {
            reset();
            return false;
        }
        tree = folder;
        owner = peer;
        changed = false;
        expected = count;
    }
    return count == expected;
}

void FileClipboard::reset() {
    staging.reset();
    roots.clear();
    rootNames.clear();
    owner.clear();
    tree.clear();
    expected = 0;
}

bool FileClipboard::commit(const QString &file, bool &published, QList<QUrl> *drop) {
    auto root = QDir(directory()).relativeFilePath(file).section('/', 0, 0);
    if (root.isEmpty() || root.startsWith('.'))
        return false;
    if (!rootNames.contains(root)) {
        rootNames.insert(root);
        roots << root;
    }
    if (--expected)
        return true;
    const auto path = directory();
    if (!tree.isEmpty()) {
        if (roots.size() != 1 || root != tree || !QFileInfo(QDir(path).filePath(root)).isDir())
            return false;
        const auto from = QFile::encodeName(QDir(path).filePath(tree));
        const auto to = QFile::encodeName(QFileInfo(path).dir().filePath(tree));
        if (renameat2(AT_FDCWD, from.constData(), AT_FDCWD, to.constData(), RENAME_NOREPLACE) != 0)
            return false;
        reset();
        return true;
    }
    QDir saved(QFileInfo(path).dir().filePath("Copy-" + path.right(6)));
    if (!QDir().rename(path, saved.path()))
        return false;
    staging->setAutoRemove(false);
    if (drop) {
        for (const auto &name : roots)
            *drop << QUrl::fromLocalFile(saved.absoluteFilePath(name));
    } else if (!changed) {
        auto data = new QMimeData;
        QList<QUrl> urls;
        QByteArray files = "copy";
        for (const auto &name : roots) {
            auto url = QUrl::fromLocalFile(saved.absoluteFilePath(name));
            urls << url;
            files += '\n' + url.toEncoded();
        }
        data->setUrls(urls);
        data->setData(gnome, files);
        data->setData(mate, files);
        data->setData(kde, "0");
        QGuiApplication::clipboard()->setMimeData(data);
        published = true;
    }
    reset();
    return true;
}
