// SPDX-FileCopyrightText: 2026 PacmanicS
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include <QtWidgets>

// Keep Qt's checkbox semantics and keyboard handling. Draw the mark at the
// display's device scale so its visibility never depends on an icon plugin.
class CheckBox final : public QCheckBox {
    int side() const { return qMax(21, fontMetrics().height() + 2); }
    QRect content() const {
        return QStyle::alignedRect(layoutDirection(), Qt::AlignLeft | Qt::AlignVCenter,
                                   sizeHint().boundedTo(size()), rect());
    }
    bool hitButton(const QPoint &p) const override { return content().contains(p); }
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const auto bounds = content();
        const int n = side();
        const QRect square =
            QStyle::alignedRect(layoutDirection(), Qt::AlignLeft | Qt::AlignVCenter, QSize(n, n),
                                bounds.adjusted(3, 0, -3, 0));
        bool dark = palette().window().color().lightness() < 128;
        QColor ink = dark ? QColor("#85efda") : QColor("#006954");
        QColor border = underMouse() ? ink : dark ? QColor("#aabbd0") : QColor("#465564");
        QColor fill = isChecked() ? ink : palette().base().color();
        if (!isEnabled()) {
            border = palette().color(QPalette::Disabled, QPalette::WindowText);
            fill = isChecked() ? border : palette().window().color();
        }
        p.setPen(QPen(isChecked() ? fill : border, 2));
        p.setBrush(fill);
        p.drawRoundedRect(square.adjusted(1, 1, -1, -1), 4, 4);
        if (isChecked()) {
            p.save();
            p.translate(square.topLeft());
            p.scale(n / 22., n / 22.);
            p.setPen(QPen(fill.lightness() > 120 ? QColor("#071b20") : Qt::white, 3, Qt::SolidLine,
                          Qt::RoundCap, Qt::RoundJoin));
            p.drawPolyline(QPolygonF{{5, 11}, {9, 15}, {17, 6}});
            p.restore();
        }
        p.setPen(palette().windowText().color());
        p.drawText(QStyle::visualRect(layoutDirection(), bounds, bounds.adjusted(n + 12, 0, -3, 0)),
                   Qt::AlignVCenter | Qt::AlignLeading, text());
        if (hasFocus()) {
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(ink, 1, Qt::DashLine));
            p.drawRoundedRect(bounds.adjusted(0, 0, -1, -1), 4, 4);
        }
    }

  public:
    using QCheckBox::QCheckBox;
    QSize sizeHint() const override {
        return {side() + 16 + fontMetrics().horizontalAdvance(text()), side() + 10};
    }
    QSize minimumSizeHint() const override { return sizeHint(); }
};
