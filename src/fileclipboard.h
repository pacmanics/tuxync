// SPDX-FileCopyrightText: 2026 PacmanicS
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include <QtGui>

// A batch owns one private directory. Only verified, locally constructed paths
// from this directory can become clipboard entries.
class FileClipboard {
    std::unique_ptr<QTemporaryDir> staging;
    QStringList roots;
    QSet<QString> rootNames;
    QString owner, tree;
    qint64 expected = 0;
    bool changed = false;

  public:
    static bool trustedManager(const QString &process);
    static bool containsFiles(const QMimeData *data);
    static QStringList selection(const QMimeData *data);
    bool begin(const QString &peer, const QDir &destination, qint64 count,
               const QString &folder = {});
    QString directory() const { return staging->path(); }
    bool manualFolder() const { return !tree.isEmpty(); }
    void clipboardChanged() { changed = true; }
    bool active() const { return bool(staging); }
    bool belongsTo(const QString &peer) const { return staging && owner == peer; }
    void reset();
    bool commit(const QString &file, bool &published, QList<QUrl> *drop = nullptr);
};
