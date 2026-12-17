// SPDX-FileCopyrightText: 2026 PacmanicS
// SPDX-License-Identifier: GPL-3.0-or-later

#include "appearance.h"

void Appearance::apply() {
    qApp->setStyle("Fusion");
    QPalette p;
    for (auto role :
         {QPalette::Text, QPalette::WindowText, QPalette::ButtonText, QPalette::ToolTipText}) {
        p.setColor(role, QColor("#e4ecf2"));
        p.setColor(QPalette::Disabled, role, QColor("#8894a3"));
    }
    p.setColor(QPalette::Window, QColor("#191e26"));
    p.setColor(QPalette::Base, QColor("#11161d"));
    p.setColor(QPalette::AlternateBase, QColor("#171e27"));
    p.setColor(QPalette::Button, QColor("#28323e"));
    p.setColor(QPalette::ToolTipBase, QColor("#293341"));
    p.setColor(QPalette::Highlight, QColor("#265b63"));
    p.setColor(QPalette::HighlightedText, QColor("#f2ffff"));
    p.setColor(QPalette::Link, QColor("#74ded1"));
    p.setColor(QPalette::PlaceholderText, QColor("#91a1b3"));
    qApp->setPalette(p);
    qApp->setStyleSheet(R"(
        QTabWidget::pane { border:0; border-top:1px solid #35404e; }
        QTabBar::tab { background:transparent; color:#b5c2d0; padding:11px 14px;
                        border-bottom:2px solid transparent; }
        QTabBar::tab:hover { color:white; background:#202a34; }
        QTabBar::tab:selected { color:#82ebd9; border-bottom:2px solid #61d9c5; }
        QTabBar::tab:disabled {color:#738295;}
        QPushButton, QComboBox, QSpinBox, QLineEdit {
            min-height:24px; padding:3px 9px; border-radius:5px; border:1px solid #414f60;
        }
        QPushButton, QComboBox {background:#293340;}
        QPushButton:hover,QComboBox:hover {background:#354457;}
        QPushButton:pressed {background:#1b222d;}
        QPushButton#primary {background:#6edac6; color:#102826; border:1px solid #78e1d0; font-weight:600;}
        QPushButton#primary:hover {background:#95efdd;}
        QPushButton#danger {color:#ffaaa5;}
        QPushButton:disabled,QPushButton#primary:disabled {background:#212934; color:#8794a2; border-color:#303c49;}
        QLineEdit,QSpinBox {background:#11161d; selection-background-color:#28575e;}
        QLineEdit:focus,QComboBox:focus,QSpinBox:focus,QPushButton:focus{border:1px solid #69cdbf;}
        QLineEdit:disabled,QSpinBox:disabled{background:#1c232d;color:#8392a2;}
        QLineEdit:read-only {color:#b4c3d3;}
        QTreeView,QListWidget,QGraphicsView {border:1px solid #344051; border-radius:6px; outline:0;}
        QTreeView::item{padding:7px;min-height:22px;}
        QListWidget::item{padding:0 9px;}
        QTreeView::item:selected,QListWidget::item:selected{background:#24474f;color:#f0fffc;}
        QTreeView::item:hover:!selected,QListWidget::item:hover:!selected{background:#202a36;}
        QHeaderView::section {background:#232d39;color:#b8c5d5;border:0;padding:7px 10px;}
        QGroupBox {font-weight:600; border:0; margin-top:17px;}
        QGroupBox::title {subcontrol-origin:margin;left:1px;}
        QLabel#muted {color:#aab8ca;}
        QLabel#role {color:#80e4d1;}
        QLabel#drop {border:1px dashed #536878; border-radius:8px; background:#141b23;color:#c3d3e2;}
        QProgressBar {background:#101820;border:0;border-radius:4px;}
        QProgressBar::chunk{background:#6edac6;border-radius:4px;}
        QMenu{background:#191e26;border:1px solid #414f60;padding:5px;}
        QMenu::item{padding:7px 20px 7px 30px;border-radius:4px;}
        QMenu::indicator{width:16px;height:16px;left:6px;}
        QMenu::separator{height:1px;background:#374456;margin:5px 7px;}
        QMenu::item:disabled{color:#8894a3;}
        QMenu::item:selected{background:#285159;}
    )");
}

QIcon Appearance::icon(QString tab) {
    QIcon result;
    for (auto mode : {QIcon::Normal, QIcon::Active, QIcon::Disabled}) {
        QPixmap pix(40, 40);
        pix.fill(Qt::transparent);
        pix.setDevicePixelRatio(2);
        QPainter p(&pix);
        p.setRenderHint(QPainter::Antialiasing);
        const QColor ink(mode == QIcon::Active     ? "#82ebd9"
                         : mode == QIcon::Disabled ? "#738295"
                                                   : "#b9c9dc");
        p.setPen(QPen(ink, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        if (tab == "About") {
            p.drawEllipse(2, 2, 16, 16);
            p.drawPoint(10, 6);
            p.drawLine(9, 9, 10, 9);
            p.drawLine(10, 9, 10, 14);
            p.drawLine(9, 14, 11, 14);
        } else if (tab == "Help") {
            p.drawEllipse(2, 2, 16, 16);
            QPainterPath question;
            question.moveTo(7.5, 8);
            question.cubicTo(7.5, 4.5, 12.5, 4.5, 12.5, 8);
            question.cubicTo(12.5, 10, 10, 10, 10, 12);
            p.drawPath(question);
            p.drawPoint(QPointF(10, 14.5));
        } else if (tab == "Devices") {
            p.drawRoundedRect(1, 3, 13, 10, 1, 1);
            p.drawLine(7, 13, 7, 16);
            p.drawLine(4, 16, 10, 16);
            p.fillRect(12, 7, 7, 11, qApp->palette().window());
            p.drawRoundedRect(12, 7, 6, 10, 1, 1);
            p.drawPoint(15, 15);
        } else if (tab == "Displays") {
            p.drawRoundedRect(1, 4, 18, 12, 2, 2);
            p.drawLine(10, 4, 10, 16);
        } else if (tab == "Sharing") {
            p.drawLine(6, 9, 13, 5);
            p.drawLine(6, 11, 13, 15);
            for (auto point : {QPointF(4, 10), QPointF(15, 4), QPointF(15, 16)})
                p.drawEllipse(point, 2.4, 2.4);
        } else if (tab == "Network") {
            for (int r : {4, 8, 12})
                p.drawArc(10 - r, 16 - r, 2 * r, 2 * r, 45 * 16, 90 * 16);
            p.drawPoint(10, 16);
        } else {
            for (int y : {5, 10, 15}) {
                const int x = y == 10 ? 13 : 7;
                p.drawLine(3, y, x - 2, y);
                p.drawLine(x + 2, y, 17, y);
                p.drawEllipse(QPoint(x, y), 2, 2);
            }
        }
        p.end();
        result.addPixmap(pix, mode);
    }
    return result;
}
