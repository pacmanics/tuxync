// SPDX-FileCopyrightText: 2026 PacmanicS
// SPDX-License-Identifier: GPL-3.0-or-later

#include "about.h"
#include <QtWidgets>

bool showAbout(QWidget *parent) {
    QDialog about(parent);
    about.setWindowTitle("About Tuxync");
    auto body = new QVBoxLayout(&about);
    body->setContentsMargins(24, 22, 24, 18);
    body->setSpacing(16);
    auto header = new QHBoxLayout;
    header->setSpacing(16);
    auto logo = new QLabel;
    logo->setPixmap(qApp->windowIcon().pixmap(68, 68));
    header->addWidget(logo);
    auto title = new QLabel("<span style='font-size:18pt'><b>Tuxync</b></span><br>"
                            "Version " TUXYNC_VERSION);
    header->addWidget(title, 1);
    body->addLayout(header);
    auto description = new QLabel(
        "Tuxync lets you use one keyboard and mouse across Linux computers on your local "
        "network. Move the pointer across a shared screen edge and the keyboard follows.\n\n"
        "It was built for desks with several computers, so you can switch between them "
        "without reaching for another keyboard or moving files on a USB drive. Each computer "
        "keeps its own desktop and applications.");
    description->setWordWrap(true);
    description->setMinimumWidth(qMin(420, parent->screen()->availableSize().width() - 88));
    body->addWidget(description);
    auto details = new QLabel(
        "Copyright © 2026 PacmanicS\n"
        "You may redistribute and modify Tuxync under the GNU General Public License, "
        "version 3 or later. It comes without warranty. Select View license for the full terms.");
    details->setWordWrap(true);
    details->setObjectName("muted");
    body->addWidget(details);
    auto links = new QLabel("<a href='https://pacmanics.com/'>PacmanicS.com</a> &nbsp; · &nbsp; "
                            "<a href='https://www.gnu.org/licenses/gpl-3.0.html'>GNU GPL v3</a>");
    links->setTextInteractionFlags(Qt::TextBrowserInteraction);
    links->setOpenExternalLinks(true);
    body->addWidget(links);
    auto notice = new QLabel("Checking GitHub installs a newer stable AppImage if available. "
                             "Tuxync restarts and keeps your settings and paired devices.");
    notice->setWordWrap(true);
    body->addWidget(notice);
    auto actions = new QDialogButtonBox(QDialogButtonBox::Close);
    auto license = actions->addButton("View license", QDialogButtonBox::ActionRole);
    license->setShortcut(QKeySequence("Alt+L"));
    QObject::connect(license, &QPushButton::clicked, &about, [&] {
        QDialog dialog(&about);
        dialog.setWindowTitle("Tuxync License");
        auto layout = new QVBoxLayout(&dialog);
        auto text = new QTextBrowser;
        QFile file(":/LICENSE");
        if (file.open(QIODevice::ReadOnly))
            text->setPlainText(QString::fromUtf8(file.readAll()));
        else
            text->setPlainText(
                "The license could not be loaded. See the GNU GPL v3 link in About.");
        layout->addWidget(text);
        auto close = new QDialogButtonBox(QDialogButtonBox::Close);
        QObject::connect(close, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        layout->addWidget(close);
        dialog.resize(QSize(680, 520).boundedTo(about.screen()->availableSize() - QSize(40, 80)));
        dialog.exec();
    });
    QObject::connect(actions, &QDialogButtonBox::rejected, &about, &QDialog::reject);
    body->addWidget(actions);
    auto check = actions->addButton("Check for updates", QDialogButtonBox::ActionRole);
    check->setToolTip("Check GitHub and install a newer stable AppImage automatically");
    QObject::connect(check, &QPushButton::clicked, &about, &QDialog::accept);
    return about.exec() == QDialog::Accepted;
}
