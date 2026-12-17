// SPDX-FileCopyrightText: 2026 PacmanicS
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include "app.h"
#include "clipboardstream.h"
#include "desktopdrop.h"
#include "fileclipboard.h"
#include "transferplan.h"
struct Sharing : QObject {
    using Job = TransferJob;
    bool sending() const { return source.isOpen() || (waiting && current.directory); }
    void finishEntry(Link *link, bool ok);
    Service &service;
    FileClipboard batch;
    DesktopDrop desktop;
    QPoint dropPoint{-1, -1};
    QString dropPeer;
    bool installRequested = false;
    bool receivingTree = false, receivingPaste = false, receivingAuto = false;
    qint64 pasteSerial = 0;
    void cancelAutomatic(QString id);
    bool canPaste(QString id) const;
    void cancelPaste(QString id);
    QQueue<Job> queue;
    Job current;
    Job runningImage;
    QFile source;
    QTemporaryFile *dest = nullptr;
    bool writing = false;
    void writeBlock(Link *link, QByteArray bytes);
    QCryptographicHash outgoing{QCryptographicHash::Sha256}, incoming{QCryptographicHash::Sha256};
    QString target, sender, status;
    qint64 remaining = 0, incomingSize = 0, incomingOffset = 0, incomingTotal = 0;
    qint64 incomingQueued = 0;
    QElapsedTimer receiving;
    QTimer updates;
    QElapsedTimer elapsed;
    bool waiting = false, offered = false, finishing = false;
    int generation = 0;
    QHash<QString, int> peerGeneration;
    ~Sharing() { delete dest; }
    ClipboardStream clipboard;
    Sharing(Service &s);
    void copy();
    void rememberSelection(const QMimeData *data);
    void cross(const QString &id);
    void forgetSelection();
    bool directFiles(const QString &id) const;
    bool automatic(const QString &id) const;
    QStringList pendingFiles;
    QSet<QString> eligible;
    QTimer selectionExpiry;
    QElapsedTimer selectionAge;
    Json progress() const;
    void enqueue(QString id, QStringList paths, bool paste, bool autoCopy = false,
                 QPoint drop = {-1, -1}, bool includeHidden = false);
    void cancel(QString id = {});
    void pump();
    bool receive(Link *l, Json m);
};
