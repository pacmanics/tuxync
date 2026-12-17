// SPDX-FileCopyrightText: 2026 PacmanicS
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include "app.h"
class Editor : public QGraphicsView {
    QGraphicsScene canvas;
    QList<Monitor> screens;
    QList<QGraphicsRectItem *> items;

    QList<QRect> obstacles(const QGraphicsItem *moving) const {
        QList<QRect> result;
        for (auto item : items)
            if (item != moving)
                result << QRect(item->pos().toPoint(), item->rect().size().toSize());
        return result;
    }

    struct DisplayItem : QGraphicsRectItem {
        Monitor monitor;
        QString name;
        DisplayItem(const Monitor &m, QString computer)
            : QGraphicsRectItem(QRectF({}, m.area.size())), monitor(m), name(computer) {}
        Editor *editor = nullptr;
        QVariant itemChange(GraphicsItemChange change, const QVariant &value) override {
            if (change == ItemPositionChange && editor) {
                int radius = qMax(1, qRound(14 / editor->transform().m11()));
                QRect proposed(value.toPoint(), rect().size().toSize());
                return QPointF(
                    snapDisplay(proposed, pos().toPoint(), editor->obstacles(this), radius));
            }
            return QGraphicsRectItem::itemChange(change, value);
        }
        void paint(QPainter *p, const QStyleOptionGraphicsItem *, QWidget *) override {
            const bool local = monitor.owner == "local";
            const QColor accent = !monitor.online ? "#aec0d2" : local ? "#93ccff" : "#80e4ce";
            const QColor fill = !monitor.online ? "#313a45" : local ? "#1c3855" : "#173e40";
            const auto scale = p->worldTransform().m11();
            const auto box = p->worldTransform().mapRect(rect()).adjusted(2, 2, -2, -2);
            p->save();
            p->resetTransform();
            p->setBrush(fill);
            p->setPen(QPen(accent, 1.3));
            p->drawRoundedRect(box, 8, 8);
            p->setClipRect(box);
            auto text = [&](QString label, double y, int size, bool bold = false) {
                auto font = p->font();
                font.setPixelSize(size);
                font.setBold(bold);
                p->setFont(font);
                p->drawText(box.translated(0, y), Qt::AlignCenter,
                            p->fontMetrics().elidedText(label, Qt::ElideRight,
                                                        qMax(1, int(box.width() - 14))));
            };
            const auto unit =
                qBound(.5, qMin(rect().width() * scale / 235, box.height() / 145), 1.25);
            p->setPen(accent);
            text(local ? "MAIN SYSTEM" : "SUBSYSTEM", -38 * unit, 11 * unit, true);
            p->setPen(Qt::white);
            text(name, -10 * unit, 18 * unit, true);
            text(QString("%1   ·   %2 × %3")
                     .arg(monitor.label)
                     .arg(monitor.native.width())
                     .arg(monitor.native.height()),
                 14 * unit, 13 * unit);
            p->setPen(accent);
            text(monitor.online ? "Online" : "Input unavailable", 39 * unit, 12 * unit);
            p->restore();
        }
    };
    void drawBackground(QPainter *p, const QRectF &rect) override {
        QGraphicsView::drawBackground(p, rect);
        p->save();
        p->resetTransform();
        auto ink = palette().text().color();
        ink.setAlpha(32);
        p->setPen(QPen(ink, 1.5));
        for (int x = 12; x < viewport()->width(); x += 22)
            for (int y = 12; y < viewport()->height(); y += 22)
                p->drawPoint(x, y);
        p->restore();
    }

  public:
    Editor() {
        setScene(&canvas);
        setRenderHint(QPainter::Antialiasing);
        setMinimumHeight(270);
        setBackgroundBrush(palette().alternateBase());
    }
    void load(Json state) {
        canvas.clear();
        items.clear();
        screens = monitors(state);
        for (auto &s : screens) {
            bool local = s.owner == "local";
            auto p = state["peers"].toObject()[s.owner].toObject();
            auto rect =
                new DisplayItem(s, local ? QHostInfo::localHostName() : p["name"].toString());
            canvas.addItem(rect);
            rect->setPos(s.area.topLeft());
            rect->editor = this;
            rect->setFlag(QGraphicsItem::ItemSendsGeometryChanges, !local);
            rect->setFlag(QGraphicsItem::ItemIsMovable, !local);
            rect->setCursor(local ? Qt::ArrowCursor : Qt::OpenHandCursor);
            items << rect;
        }
        canvas.setSceneRect(canvas.itemsBoundingRect().adjusted(-250, -250, 250, 250));
        fitInView(canvas.sceneRect(), Qt::KeepAspectRatio);
    }
    void mouseDoubleClickEvent(QMouseEvent *event) override {
        auto item = itemAt(event->pos());
        if (!item)
            return;
        while (item->parentItem())
            item = item->parentItem();
        for (int i = 0; i < items.size(); ++i) {
            if (items[i] != item || screens[i].owner == "local")
                continue;
            QDialog dialog(this);
            dialog.setWindowTitle("Virtual display bounds");
            QFormLayout form(&dialog);
            QSpinBox x, y, width, height;
            x.setRange(-1000000, 1000000);
            y.setRange(-1000000, 1000000);
            width.setRange(1, 65535);
            height.setRange(1, 65535);
            x.setValue(qRound(item->x()));
            y.setValue(qRound(item->y()));
            width.setValue(screens[i].area.width());
            height.setValue(screens[i].area.height());
            form.addRow("Left", &x);
            form.addRow("Top", &y);
            form.addRow("Width", &width);
            form.addRow("Height", &height);
            QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
            form.addRow(&buttons);
            connect(&buttons, &QDialogButtonBox::accepted, &dialog, [&] {
                if (!fits(QRect(x.value(), y.value(), width.value(), height.value()),
                          obstacles(item))) {
                    QMessageBox::warning(
                        &dialog, "Display bounds",
                        "These bounds overlap another display. Change the position or size.");
                    return;
                }
                dialog.accept();
            });
            connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
            auto key = screens[i].key;
            if (dialog.exec() != QDialog::Accepted || i >= screens.size() || screens[i].key != key)
                return;
            auto size = QSize(width.value(), height.value());
            screens[i].area.setSize(size);
            items[i]->setFlag(QGraphicsItem::ItemSendsGeometryChanges, false);
            items[i]->setPos(x.value(), y.value());
            items[i]->setRect(QRectF({}, size));
            items[i]->setFlag(QGraphicsItem::ItemSendsGeometryChanges, true);
            canvas.setSceneRect(canvas.itemsBoundingRect().adjusted(-250, -250, 250, 250));
            fitInView(canvas.sceneRect(), Qt::KeepAspectRatio);
            return;
        }
    }
    void wheelEvent(QWheelEvent *event) override {
        double factor = event->angleDelta().y() > 0 ? 1.15 : 1 / 1.15;
        if (transform().m11() * factor < 4 && transform().m11() * factor > 0.0001)
            scale(factor, factor);
        event->accept();
    }
    void resizeEvent(QResizeEvent *ev) override {
        QGraphicsView::resizeEvent(ev);
        fitInView(canvas.sceneRect(), Qt::KeepAspectRatio);
    }
    std::optional<Json> layoutData() {
        Json result;
        QList<QRect> placed;
        for (int i = 0; i < items.size(); ++i) {
            auto &s = screens[i];
            QRect r(items[i]->pos().toPoint(), s.area.size());
            if (s.owner != "local") {
                result[s.key] = Array{r.x(), r.y(), r.width(), r.height()};
            }
            for (auto other : placed)
                if (other.intersects(r))
                    return {};
            placed << r;
        }
        return result;
    }
};
