// SPDX-FileCopyrightText: 2026 PacmanicS
// SPDX-License-Identifier: GPL-3.0-or-later

#include "help.h"

HelpDialog::HelpDialog(QWidget *parent) : QDialog(parent) {
    setWindowTitle("Tuxync Help");
    resize(QSize(810, 560).boundedTo(parent->screen()->availableSize() - QSize(30, 60)));
    auto layout = new QVBoxLayout(this);
    layout->setContentsMargins(18, 18, 18, 18);
    layout->setSpacing(14);
    search.setPlaceholderText("Search help by topic or keyword");
    search.setAccessibleName("Search help");
    search.setClearButtonEnabled(true);
    layout->addWidget(&search);
    auto body = new QHBoxLayout;
    topics.setUniformItemSizes(true);
    topics.setMinimumWidth(172);
    topics.setAccessibleName("Help topics");
    body->addWidget(&topics);
    article.document()->setDocumentMargin(18);
    article.setOpenExternalLinks(false);
    article.setOpenLinks(false);
    body->addWidget(&article, 1);
    layout->addLayout(body, 1);
    auto buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);
    QFile file(":/docs/guide.txt");
    if (file.open(QIODevice::ReadOnly)) {
        const auto text = QString::fromUtf8(file.readAll());
        for (auto section : text.split(QRegularExpression("(?m)^# "), Qt::SkipEmptyParts)) {
            auto item = new QListWidgetItem(section.section('\n', 0, 0), &topics);
            item->setSizeHint(QSize(140, qMax(38, topics.fontMetrics().height() + 16)));
            item->setData(Qt::UserRole, section.section('\n', 1));
            topics.setMinimumWidth(qMax(topics.minimumWidth(),
                                        topics.fontMetrics().horizontalAdvance(item->text()) + 44));
        }
    }
    topics.setFixedWidth(topics.minimumWidth());
    connect(&topics, &QListWidget::currentItemChanged, this, [this] { renderArticle(); });
    connect(&search, &QLineEdit::textChanged, this, &HelpDialog::filter);
    filter({});
}

void HelpDialog::renderArticle() {
    auto item = topics.currentItem();
    if (!item) {
        article.setPlainText("No matching topics. Try a shorter search.");
        return;
    }
    article.setMarkdown(item->data(Qt::UserRole + 1).toString());
    article.verticalScrollBar()->setValue(0);
}

static QString searchable(QString text) {
    return text.replace('-', ' ').remove('*').simplified().toCaseFolded();
}

void HelpDialog::filter(const QString &query) {
    const QSignalBlocker blocker(topics);
    auto terms = searchable(query).split(' ', Qt::SkipEmptyParts);
    QListWidgetItem *first = nullptr;
    auto current = topics.currentItem();
    static const QRegularExpression heading("(?m)^## ");
    for (int i = 0; i < topics.count(); ++i) {
        auto item = topics.item(i);
        QStringList results;
        const auto sections =
            item->data(Qt::UserRole).toString().split(heading, Qt::SkipEmptyParts);
        for (const auto &section : sections) {
            const auto text = searchable(item->text() + " " + section);
            if (std::all_of(terms.cbegin(), terms.cend(),
                            [&](const QString &term) { return text.contains(term); }))
                results.append("## " + section);
        }
        item->setHidden(results.isEmpty());
        item->setData(Qt::UserRole + 1, results.join("\n"));
        if (!results.empty() && !first)
            first = item;
    }
    topics.setCurrentItem(current && !current->isHidden() ? current : first);
    renderArticle();
}
void HelpDialog::showTopic(const QString &topic) {
    search.clear();
    auto matches = topics.findItems(topic, Qt::MatchExactly);
    topics.setCurrentRow(matches.isEmpty() ? 0 : topics.row(matches.first()));
    article.verticalScrollBar()->setValue(0);
    show();
    raise();
    activateWindow();
    search.setFocus();
}
