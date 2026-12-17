// SPDX-FileCopyrightText: 2026 PacmanicS
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include <QtWidgets>

// Deliver a verified local URI list to the Xdnd window at the release point.
class DesktopDrop : public QObject {
    struct Session;
    std::unique_ptr<Session> session;
    QMenu menu;
    QTimer timeout;
    quint64 generation = 0;
    void finish(QString message);
    void dispatch();

  public:
    explicit DesktopDrop(QObject *parent);
    ~DesktopDrop();
    std::function<void(QString)> report;
    void offer(const QList<QUrl> &urls, QPoint position);
    void cancel();
};
