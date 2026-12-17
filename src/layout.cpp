// SPDX-FileCopyrightText: 2026 PacmanicS
// SPDX-License-Identifier: GPL-3.0-or-later

#include "layout.h"
QPoint Monitor::translate(QPoint p) const {
    auto scale = [](int x, int w, int n) {
        return qRound(double(qBound(0, x, w - 1)) * (n - 1) / qMax(1, w - 1));
    };
    p -= area.topLeft();
    return native.topLeft() + QPoint(scale(p.x(), area.width(), native.width()),
                                     scale(p.y(), area.height(), native.height()));
}
QList<Monitor> monitors(const Json &state) {
    QList<Monitor> out;
    auto peers = state["peers"].toObject();
    peers["local"] = state;
    int right = 0;
    QList<QRect> occupied;
    auto add = [&](QString id) {
        auto peer = peers[id].toObject();
        int origin = right;
        int i = 0;
        for (auto value : peer["screens"].toArray()) {
            auto s = value.toObject();
            QString key = id + "/" + s["name"].toString() + "/" + QString::number(i++);
            auto pos = state["layout"].toObject()[key].toArray();
            QRect raw(s["x"].toInt(), s["y"].toInt(), s["w"].toInt(), s["h"].toInt());
            QRect r(origin + raw.x(), raw.y(), raw.width(), raw.height());
            if (pos.size() == 4 && id != "local")
                r = QRect(pos[0].toInt(), pos[1].toInt(), pos[2].toInt(), pos[3].toInt());
            if (id != "local" && !fits(r, occupied))
                r.moveLeft(right);
            occupied.append(r);
            right = qMax(right, r.right() + 1);
            out.append({id, key, s["name"].toString(), raw, r,
                        id == "local" || peer["ready"].toBool() ||
                            (state["waylandHost"].toBool() && peer["eligible"].toBool())});
        }
    };
    add("local");
    for (auto id : peers.keys())
        if (id != "local" && !state["client"].toBool())
            add(id);
    return out;
}
int neighbor(const QList<Monitor> &screens, int from, QPoint p, QPoint d, int margin) {
    auto a = screens[from].area;
    for (int i = 0; i < screens.size(); ++i) {
        if (i == from || !screens[i].online)
            continue;
        auto b = screens[i].area;
        auto within = [margin](int x, int start, int end) {
            return x >= start + margin && x <= end - margin;
        };
        if (((d.x() > 0 && p.x() == a.right() && b.left() == p.x() + 1) ||
             (d.x() < 0 && p.x() == a.left() && b.right() == p.x() - 1)) &&
            within(p.y(), qMax(a.top(), b.top()), qMin(a.bottom(), b.bottom())))
            return i;
        if (((d.y() > 0 && p.y() == a.bottom() && b.top() == p.y() + 1) ||
             (d.y() < 0 && p.y() == a.top() && b.bottom() == p.y() - 1)) &&
            within(p.x(), qMax(a.left(), b.left()), qMin(a.right(), b.right())))
            return i;
    }
    return -1;
}

bool fits(QRect proposed, const QList<QRect> &others) {
    return std::none_of(others.cbegin(), others.cend(),
                        [&](QRect other) { return proposed.intersects(other); });
}

QPoint snapDisplay(QRect proposed, QPoint previous, const QList<QRect> &others, int radius) {
    const auto origin = proposed.topLeft();
    QPoint best = fits(proposed, others) ? origin : previous;
    int distance = INT_MAX;
    for (const auto &other : others) {
        // Only snap edges with a shared span. Prefer aligning nearby corners
        // when this does not put the moving display inside a third display.
        for (bool vertical : {false, true}) {
            auto orient = [vertical](QRect r) {
                return vertical ? QRect(r.y(), r.x(), r.height(), r.width()) : r;
            };
            const auto a = orient(proposed);
            const auto b = orient(other);
            if (a.bottom() < b.top() || a.top() > b.bottom())
                continue;
            for (int x : {b.left() - a.width(), b.right() + 1}) {
                int gap = qAbs(a.x() - x);
                if (gap >= distance || (gap > radius && !a.intersects(b)))
                    continue;
                int aligned = b.top();
                int bottom = b.bottom() - a.height() + 1;
                if (qAbs(bottom - a.y()) < qAbs(aligned - a.y()))
                    aligned = bottom;
                for (int y : {aligned, a.y()}) {
                    if (qAbs(y - a.y()) > radius)
                        continue;
                    QPoint candidate = vertical ? QPoint(y, x) : QPoint(x, y);
                    if (fits(QRect(candidate, proposed.size()), others)) {
                        best = candidate;
                        distance = gap;
                        break;
                    }
                }
            }
        }
    }
    return best;
}
