// SPDX-FileCopyrightText: 2026 PacmanicS
// SPDX-License-Identifier: GPL-3.0-or-later

#include "files.h"
#include "checkbox.h"
#include "fileclipboard.h"

Files::Files() {
    auto layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 4, 0, 0);
    layout->setSpacing(9);
    access.setObjectName("muted");
    access.setWordWrap(true);
    layout->addWidget(&access);
    setAcceptDrops(true);
    dropHint.setObjectName("drop");
    dropHint.setAlignment(Qt::AlignCenter);
    dropHint.setMinimumHeight(58);
    dropHint.setWordWrap(true);
    dropHint.setTextFormat(Qt::PlainText);
    layout->addWidget(&dropHint, 1);
    auto actions = new QHBoxLayout;
    sendFiles.setText("Choose files…");
    sendFiles.setObjectName("primary");
    sendDir.setText("Choose folder…");
    cancel.setText("Cancel transfers");
    actions->addWidget(&sendFiles);
    actions->addWidget(&sendDir);
    actions->addStretch();
    actions->addWidget(&cancel);
    layout->addLayout(actions);
    connect(&sendFiles, &QPushButton::clicked, this, [this] {
        const auto peer = state["peers"].toObject()[selected].toObject();
        if (peer["versionMismatch"].toBool()) {
            if (!peer["canSendUpdate"].toBool() || state["launcher"].toString().isEmpty())
                return;
            sendFiles.setEnabled(false);
            send({{"op", "send"}, {"id", selected}, {"paths", Array{state["launcher"]}}});
            return;
        }
        submit(QFileDialog::getOpenFileNames(this, "Send files"));
    });
    connect(&sendDir, &QPushButton::clicked, this, [this] {
        auto dir = QFileDialog::getExistingDirectory(this, "Send folder");
        if (!dir.isEmpty())
            submit({dir});
    });
    connect(&cancel, &QPushButton::clicked, this, [this] { send({{"op", "cancel"}}); });
    progress.setRange(0, 1000);
    progress.setFixedHeight(8);
    progress.setTextVisible(false);
    layout->addWidget(&progress);
    summary.setWordWrap(true);
    summary.setTextFormat(Qt::PlainText);
    summary.setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(&summary);
    sync({}, {});
}
QHBoxLayout *Files::destinationControls() {
    auto receive = new QHBoxLayout;
    receive->addWidget(new QLabel("Save to"));
    folder.setReadOnly(true);
    receive->addWidget(&folder, 1);
    auto choose = new QPushButton("Change…");
    connect(choose, &QPushButton::clicked, this, [this] {
        auto dir = QFileDialog::getExistingDirectory(this, "Incoming files");
        if (!dir.isEmpty())
            send({{"op", "prefs"}, {"values", Json{{"destination", dir}}}});
    });
    receive->addWidget(choose);
    auto open = new QPushButton("Open folder");
    connect(open, &QPushButton::clicked, this, [this] {
        if (!QDir().mkpath(folder.text()) ||
            !QDesktopServices::openUrl(QUrl::fromLocalFile(folder.text())))
            QMessageBox::warning(this, "Incoming files",
                                 "Could not open the destination directory.");
    });
    receive->addWidget(open);
    return receive;
}
void Files::updateAccess() {
    auto peer = state.value("peers").toObject().value(selected).toObject();
    QString blocked;
    if (selected.isEmpty())
        blocked = "Select a computer to send files.";
    else if (peer["paused"].toBool())
        blocked = "Select Resume to reconnect this computer.";
    else if (!peer["online"].toBool())
        blocked = "This computer is offline.";
    else if (!peer["files"].toBool())
        blocked = "Check Files above to allow transfers with this computer.";
    else if (!state["files"].toBool())
        blocked = "On this computer, enable file transfers in Settings → Sharing.";
    else if (peer.value("remoteFiles").isBool() && !peer.value("remoteFiles").toBool())
        blocked = "On the other computer, enable Files in Devices and file transfers in Settings → "
                  "Sharing.";
    else if (peer.contains("dataConnected") && !peer.value("dataConnected").toBool())
        blocked = "Waiting for the separate file connection…";

    const bool mismatch = peer["versionMismatch"].toBool();
    const bool update = peer["canSendUpdate"].toBool();
    sendFiles.setText(update ? "Send update" : "Choose files…");
    sendDir.setVisible(!mismatch);
    if (mismatch) {
        const auto versions =
            QString("This computer %1 · Other computer %2\n")
                .arg(state["serviceVersion"].toString(), peer["serviceVersion"].toString());
        if (!update)
            blocked = "Install the same version on both computers to resume sharing.";
        else if (state["launcher"].toString().isEmpty())
            blocked = "Start the main system from its AppImage to send an update.";
        const auto destination = peer["name"].toString().left(40);
        const auto details =
            QString(peer["remoteUpdates"].toBool()
                        ? "Send Tuxync %1 to %2. Tuxync restarts there after GitHub verification."
                        : "Send Tuxync %1 to %2. Open the AppImage there to install it.")
                .arg(state["serviceVersion"].toString(), destination);
        dropHint.setText(blocked.isEmpty() ? details : versions + blocked);
        const bool busy = state["updateBusy"].toBool() || !state["job"].toObject().isEmpty();
        sendFiles.setEnabled(update && blocked.isEmpty() && !busy);
        dropHint.setEnabled(blocked.isEmpty());
        access.hide();
        return;
    }
    const bool ready = blocked.isEmpty();
    const bool folders = peer["remoteFolders"].toBool(true);
    sendFiles.setEnabled(ready);
    sendDir.setEnabled(ready && folders);
    sendDir.setToolTip(folders ? QString() : "Update the other computer to send folders.");
    dropHint.setEnabled(ready);
    access.setVisible(ready);
    if (!ready) {
        dropHint.setText(blocked);
        return;
    }
    const auto name = peer["name"].toString().left(40);
    QString hint =
        folders ? "Drop files or folders here to send to %1" : "Drop files here to send to %1";
    if (peer["filePaste"].toBool())
        hint = "Drop files here or press Ctrl+V to send to %1";
    dropHint.setText(hint.arg(name));

    QString info = "Transfers are verified. Existing files are kept.";
    if (peer["autoCopy"].toBool() && state["fileSwitch"].toBool()) {
        if (!peer["input"].toBool())
            info = "For direct sharing, check Keyboard and mouse above.";
        else if (!state["input"].toBool())
            info = "For direct sharing, enable keyboard and mouse in Settings → Sharing on this "
                   "computer.";
        else if (!peer["directDrop"].toBool())
            info = "On the other computer, check input access and Direct file sharing in Devices.";
        else if (!peer["clipboard"].toBool())
            info = "Drag and drop is ready. For file paste, check Clipboard above.";
        else if (!state["clipboard"].toBool())
            info = "Drag and drop is ready. On this computer, enable clipboard sync in Settings → "
                   "Sharing.";
        else if (!peer["remoteAutoCopy"].toBool() || !peer["filePaste"].toBool())
            info = "Drag and drop is ready. Check clipboard sync on the other "
                   "computer.";
        else
            info = "Drag across screens or press Ctrl+C, cross within 30 seconds and paste after "
                   "transfer.";
    }
    access.setText(info);
}
static QString remainingTime(qint64 bytes, qint64 rate) {
    if (bytes <= 0 || rate <= 0)
        return {};
    const auto seconds = 1 + (bytes - 1) / rate;
    if (seconds >= 3600)
        return QString("   ·   %1 h %2 min left").arg(seconds / 3600).arg(seconds / 60 % 60);
    if (seconds >= 60)
        return QString("   ·   %1 min %2 s left").arg(seconds / 60).arg(seconds % 60);
    return QString("   ·   %1 s left").arg(seconds);
}
void Files::sync(const Json &snapshot, QString id) {
    state = snapshot;
    selected = id;
    updateAccess();
    auto dir = snapshot["destination"].toString(QDir::homePath() + "/Downloads/Tuxync");
    if (folder.text() != dir)
        folder.setText(dir);
    auto message = snapshot["transfer"].toString();
    auto job = snapshot["job"].toObject();
    bool busy = !job.isEmpty();
    progress.setVisible(busy);
    if (busy) {
        auto size = job["size"].toInteger(), done = job["done"].toInteger();
        progress.setValue(qBound(0, int(1000. * done / qMax<qint64>(1, size)), 1000));
        auto rate = job["rate"].toInteger();
        auto locale = QLocale::system();
        message = QString("%1 %2   ·   %3 of %4   ·   %5/s   ·   %6 queued")
                      .arg(job["direction"].toString(), job["name"].toString(),
                           locale.formattedDataSize(done), locale.formattedDataSize(size),
                           locale.formattedDataSize(rate))
                      .arg(job["queued"].toInteger());
        message += remainingTime(size - done, rate);
    }
    cancel.setVisible(busy || !snapshot.contains("job"));
    summary.setVisible(!message.isEmpty());
    summary.setText(message);
}
void Files::pasteFiles() {
    if (!isVisible() || !sendFiles.isEnabled())
        return;
    if (!state["peers"].toObject()[selected].toObject()["filePaste"].toBool()) {
        QMessageBox::information(
            this, "Copy files",
            "Enable Clipboard and Files for this device and turn on both features under "
            "Settings → Sharing on both computers.");
        return;
    }
    auto paths = FileClipboard::selection(QGuiApplication::clipboard()->mimeData());
    if (paths.isEmpty()) {
        QMessageBox::information(this, "Copy files",
                                 "Use Copy (Ctrl+C) on local files or folders in your file manager "
                                 "first. Cut is not supported.");
        return;
    }
    submit(paths, true);
}
void Files::submit(QStringList paths, bool fromClipboard) {
    if (paths.isEmpty() || !sendFiles.isEnabled())
        return;
    if (state["peers"].toObject()[selected].toObject()["versionMismatch"].toBool()) {
        QMessageBox::information(this, "Update required",
                                 "Use Send update to send the running AppImage.");
        return;
    }
    if (encode({{"paths", Array::fromStringList(paths)}}).size() > 1000000) {
        QMessageBox::warning(this, "Send files", "Select fewer files or send their parent folder.");
        return;
    }
    const auto id = selected;
    const auto recipient =
        state["peers"].toObject()[id].toObject()["name"].toString() + " · " + id.left(8);
    const bool canPaste = state["peers"].toObject()[id].toObject()["filePaste"].toBool();
    QDialog dialog(this);
    dialog.setWindowTitle("Send files");
    QVBoxLayout layout(&dialog);
    auto label = new QLabel;
    label->setTextFormat(Qt::PlainText);
    label->setWordWrap(true);
    label->setText(QString("Send to %1?").arg(recipient));
    layout.addWidget(label);
    auto list = new QListWidget;
    list->addItems(paths);
    list->setTextElideMode(Qt::ElideNone);
    list->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    list->setMinimumWidth(420);
    list->setMaximumHeight(qBound(55, int(paths.size()) * 30 + 24, 200));
    layout.addWidget(list);
    auto hint =
        new QLabel(canPaste ? "Send and copy also puts the verified files on the other computer’s "
                              "clipboard for Ctrl+V."
                            : "Files will be saved in the receiving computer’s transfer folder.");
    hint->setWordWrap(true);
    hint->setObjectName("muted");
    layout.addWidget(hint);
    CheckBox hidden("Include hidden contents in selected folders");
    hidden.setToolTip("Hidden files can contain credentials. Symbolic links are always skipped.");
    if (std::any_of(paths.cbegin(), paths.cend(),
                    [](const auto &path) { return QFileInfo(path).isDir(); })) {
        layout.addWidget(&hidden);
    }
    QDialogButtonBox buttons(QDialogButtonBox::Cancel);
    auto sendOnly = buttons.addButton("Send", QDialogButtonBox::ActionRole);
    auto copy =
        canPaste ? buttons.addButton("Send and copy", QDialogButtonBox::ActionRole) : nullptr;
    (fromClipboard && copy ? copy : sendOnly)->setObjectName("primary");
    buttons.button(QDialogButtonBox::Cancel)->setDefault(true);
    connect(&buttons, &QDialogButtonBox::clicked, &dialog, [&](QAbstractButton *clicked) {
        if (clicked != sendOnly && clicked != copy) {
            dialog.reject();
            return;
        }
        send({{"op", "send"},
              {"id", id},
              {"paths", Array::fromStringList(paths)},
              {"includeHidden", hidden.isChecked()},
              {"paste", clicked == copy}});
        dialog.accept();
    });
    layout.addWidget(&buttons);
    dialog.exec();
}
void Files::dragEnterEvent(QDragEnterEvent *event) {
    if (!state["peers"].toObject()[selected].toObject()["versionMismatch"].toBool() &&
        event->mimeData()->hasUrls() && sendFiles.isEnabled() &&
        event->possibleActions().testFlag(Qt::CopyAction)) {
        event->setDropAction(Qt::CopyAction);
        event->accept();
    }
}
void Files::dropEvent(QDropEvent *event) {
    auto paths = FileClipboard::selection(event->mimeData());
    if (paths.isEmpty())
        return;
    event->setDropAction(Qt::CopyAction);
    event->accept();
    submit(paths);
}
