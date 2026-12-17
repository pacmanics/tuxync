// SPDX-FileCopyrightText: 2026 PacmanicS
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include "app.h"

class Files : public QWidget {
    QString selected;
    QLabel access, summary, dropHint;
    QLineEdit folder;
    QProgressBar progress;
    QPushButton sendFiles, sendDir, cancel;
    Json state;
    void updateAccess();
    void submit(QStringList paths, bool fromClipboard = false);
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;

  public:
    std::function<void(Json)> send;
    Files();
    void pasteFiles();
    void sync(const Json &snapshot, QString id);
    QHBoxLayout *destinationControls();
};
