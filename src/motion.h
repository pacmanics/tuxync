// SPDX-FileCopyrightText: 2026 PacmanicS
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include <QPoint>
#include <QSize>

// Core X11 motion events report absolute positions. A warp takes effect at its
// server request serial, while earlier samples may still be in the event queue.
class MotionTracker {
    QPoint last, anchor;
    unsigned long pending = 0;
    bool entering = false;

  public:
    bool waiting() const { return pending != 0; }
    void warp(unsigned long serial, QPoint center, bool handoff = false) {
        pending = serial;
        anchor = center;
        entering = handoff;
    }
    QPoint sample(unsigned long serial, QPoint point) {
        if (pending && serial >= pending) {
            pending = 0;
            entering = false;
            last = anchor;
        }
        if (entering)
            return {};
        auto delta = point - last;
        last = point;
        return delta;
    }
};

// Match the fraction of the short screen edge traversed on the host. Keep
// fractional motion across samples, including on lower-resolution displays.
class PointerScale {
    double reference = 1;
    double factor = 1;
    QPointF remainder;

  public:
    void start(QSize host, QSize target) {
        reference = qMax(1, qMin(host.width(), host.height()));
        enter(target);
    }
    void enter(QSize target) {
        factor = qMin(target.width(), target.height()) / reference;
        remainder = {};
    }
    QPoint apply(QPoint delta) {
        auto precise = QPointF(delta) * factor + remainder;
        QPoint pixels(delta.x() ? qRound(precise.x()) : 0, delta.y() ? qRound(precise.y()) : 0);
        remainder = precise - pixels;
        return pixels;
    }
    void clipped(QPoint excess) {
        if (excess.x())
            remainder.setX(0);
        if (excess.y())
            remainder.setY(0);
    }
};
