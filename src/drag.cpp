// SPDX-FileCopyrightText: 2026 PacmanicS
// SPDX-License-Identifier: GPL-3.0-or-later

#include "drag.h"
#include "fileclipboard.h"

QPoint desktopPoint(QPoint native) {
    for (auto screen : QGuiApplication::screens()) {
        auto rect = screen->geometry();
        const auto scale = screen->devicePixelRatio();
        if (QRect(rect.topLeft(), rect.size() * scale).contains(native))
            return rect.topLeft() + (native - rect.topLeft()) / scale;
    }
    return native;
}

DragTarget::DragTarget()
    : QWidget(nullptr, Qt::Tool | Qt::FramelessWindowHint | Qt::X11BypassWindowManagerHint |
                           Qt::WindowDoesNotAcceptFocus) {
    setAcceptDrops(true);
    setAttribute(Qt::WA_ShowWithoutActivating);
    setAttribute(Qt::WA_TranslucentBackground);
    resize(400, 180);
}
void DragTarget::begin(QPoint center) {
    move(desktopPoint(center) - rect().center());
    show();
    raise();
    QGuiApplication::sync();
}
void DragTarget::paintEvent(QPaintEvent *) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QColor("#57e0c3"));
    painter.setBrush(QColor("#102337"));
    painter.drawRoundedRect(rect().adjusted(30, 12, -30, -12), 12, 12);
    painter.drawText(rect().adjusted(0, 20, 0, 0), Qt::AlignHCenter | Qt::AlignTop,
                     "Dragging to the other computer");
    painter.setPen(Qt::white);
    painter.drawText(rect().adjusted(0, 0, 0, -22), Qt::AlignHCenter | Qt::AlignBottom,
                     "Release to copy   ·   Esc to cancel");
}
void DragTarget::dragEnterEvent(QDragEnterEvent *event) {
    if (event->possibleActions().testFlag(Qt::CopyAction) &&
        FileClipboard::containsFiles(event->mimeData())) {
        event->setDropAction(Qt::CopyAction);
        event->accept();
    }
}
void DragTarget::dropEvent(QDropEvent *event) {
    auto paths = FileClipboard::selection(event->mimeData());
    if (paths.empty() || !event->possibleActions().testFlag(Qt::CopyAction))
        return;
    event->setDropAction(Qt::CopyAction);
    event->accept();
    if (dropped)
        dropped(paths);
}
