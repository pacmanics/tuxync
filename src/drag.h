// SPDX-FileCopyrightText: 2026 PacmanicS
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include <QtWidgets>

QPoint desktopPoint(QPoint native);

// The source file manager retains its X11 grab until the user drops or cancels.
class DragTarget final : public QWidget {
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;
    void paintEvent(QPaintEvent *) override;

  public:
    DragTarget();
    std::function<void(QStringList)> dropped;
    void begin(QPoint center);
};
