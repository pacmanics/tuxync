// SPDX-FileCopyrightText: 2026 PacmanicS
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include <QtCore>

struct TransferJob {
    QString peer, path, name;
    qint64 size = 0, done = 0, offset = 0, total = 0;
    quint64 device = 0, inode = 0;
    qint64 modified = 0, nanos = 0;
    bool openSource(QFile &file) const;
    bool unchanged(const QFile &file) const;
    QPoint drop{-1, -1};
    qint64 pasteCount = 0, treeCount = 0;
    bool first = false, autoCopy = false, directory = false;
};

struct TransferPlan {
    QList<TransferJob> jobs;
    QString error;
    static TransferPlan prepare(const QStringList &paths, const QString &peer, bool paste,
                                bool includeHidden, bool supportsFolders);
};
