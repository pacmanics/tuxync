// SPDX-FileCopyrightText: 2026 PacmanicS
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include <QtWidgets>

class HelpDialog final : public QDialog {
    QLineEdit search;
    QListWidget topics;
    QTextBrowser article;

    void renderArticle();
    void filter(const QString &query);

  public:
    explicit HelpDialog(QWidget *parent);
    void showTopic(const QString &topic);
};
