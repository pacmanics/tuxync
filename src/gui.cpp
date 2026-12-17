// SPDX-FileCopyrightText: 2026 PacmanicS
// SPDX-License-Identifier: GPL-3.0-or-later

#include "about.h"
#include "appearance.h"
#include "autostart.h"
#include "checkbox.h"
#include "editor.h"
#include "files.h"
#include "firewall.h"
#include "help.h"
#include "preferences.h"
#include "update.h"
// A detached service needs its own AppImage mount after the frontend exits.
static QString launcher() {
    return qEnvironmentVariable("TUXYNC_APPIMAGE", QCoreApplication::applicationFilePath());
}

class Window : public QWidget {
    QLocalSocket socket;
    QLabel build{TUXYNC_VERSION};
    QPushButton updateButton{"Update and reconnect…"};
    bool updating = false, offered = false;
    QString installed;
    void about() {
        if (updating || !showAbout(this) || updating)
            return;
        const auto target = state["launcher"].toString();
        if (target.isEmpty() || target != qEnvironmentVariable("TUXYNC_APPIMAGE") ||
            state["serviceVersion"] != TUXYNC_VERSION || Update::busy(state)) {
            QMessageBox::information(this, "Updates",
                                     "Open the installed AppImage with its service running. Finish "
                                     "transfers and pairing first.");
            return;
        }
        updating = true;
        tabs.setEnabled(false);
        menu.setEnabled(false);
        banner.setText("Checking GitHub for updates…");
        auto task = new QFutureWatcher<QString>(this);
        connect(task, &QFutureWatcherBase::finished, this, [this, task, target] {
            auto result = task->result();
            task->deleteLater();
            if (result.isEmpty()) {
                if (!QProcess::startDetached(target, {}))
                    QMessageBox::information(this, "Updated", "Reopen the installed AppImage.");
                qApp->quit();
                return;
            }
            socket.abort();
            updating = false;
            tabs.setEnabled(true);
            menu.setEnabled(true);
            socket.connectToServer(runtime());
            QMessageBox::information(this, "Updates", result);
        });
        task->setFuture(QtConcurrent::run(&Update::check, target, state["id"].toString()));
    }
    void offerUpdate() {
        if (updating || !updateButton.isEnabled() || installed.isEmpty())
            return;
        auto version = state["serviceVersion"].toString();
        auto id = state["id"].toString();
        auto dialog = new QMessageBox(
            QMessageBox::Question, "Update Tuxync",
            QString("Update Tuxync from %1 to %2?\n\nThe service will restart and reconnect "
                    "automatically. Input briefly returns to the main system. Your pairing and "
                    "settings stay in place.\n\nInstalled AppImage\n%3")
                .arg(version, TUXYNC_VERSION, installed),
            QMessageBox::Cancel, this);
        dialog->setTextFormat(Qt::PlainText);
        auto apply = dialog->addButton("Update and reconnect", QMessageBox::AcceptRole);
        dialog->setDefaultButton(apply);
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        connect(dialog, &QMessageBox::buttonClicked, this, [=, this](QAbstractButton *clicked) {
            if (clicked != apply || updating || socket.state() != QLocalSocket::ConnectedState)
                return;
            updating = true;
            tabs.setEnabled(false);
            menu.setEnabled(false);
            updateButton.hide();
            banner.setText("Updating Tuxync and reconnecting…");
            auto watcher = new QFutureWatcher<QString>(this);
            connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher] {
                auto error = watcher->result();
                watcher->deleteLater();
                socket.abort();
                updating = false;
                tabs.setEnabled(true);
                menu.setEnabled(true);
                if (error.isEmpty()) {
                    qputenv("TUXYNC_APPIMAGE", QFile::encodeName(installed));
                    Autostart::migrate(installed);
                    refreshAutostart();
                    banner.setText("Connecting to the updated service…");
                }
                socket.connectToServer(runtime());
                if (!error.isEmpty())
                    QMessageBox::warning(this, "Update Tuxync", error);
            });
            watcher->setFuture(
                QtConcurrent::run(&Update::install, launcher(), installed, id, version));
        });
        dialog->open();
    }
    Json state;
    QString selected;
    QTabWidget tabs, settings;
    HelpDialog *help = nullptr;
    QPushButton *addDevice = nullptr, *pauseDevice = nullptr;
    QWidget *accessPanel = nullptr;
    QLabel *deviceHint = nullptr;
    QDialog *pairing = nullptr;
    void showHelp(const QString &topic = {}) {
        if (!help)
            help = new HelpDialog(this);
        auto &section = tabs.currentWidget() == &settings ? settings : tabs;
        help->showTopic(topic.isEmpty() ? section.tabText(section.currentIndex()) : topic);
    }
    QTreeWidget devices;
    QListWidget available;
    QLabel shortcutHint, role, banner, diagnostic, networkInfo, scanInfo, sharedFormats;
    QPushButton capture;
    QPushButton *firewall = nullptr;
    QSpinBox udp;
    bool portsChanged = false;
    const bool usesUfw = Firewall::enabled();
    QComboBox mode;
    QLineEdit address, name;
    Files files;
    QSpinBox port, remotePort, escape;
    QFormLayout *preferences = nullptr;
    QMap<QString, QCheckBox *> global, personal;
    QMenu menu;
    QSystemTrayIcon tray;
    QAction *connections = nullptr, *pauseAll = nullptr, *sendCopied = nullptr;
    QMap<QString, QAction *> sharingActions;
    Editor editor;
    bool started = false;
    int retries = 0;
    QSet<QString> comparing;
    void send(Json cmd) {
        if (socket.state() == QLocalSocket::ConnectedState) {
            socket.write(encode(cmd));
            socket.flush();
        }
    }
    void prefs(Json j) { send({{"op", "prefs"}, {"values", j}}); }
    void change(Json j) { send({{"op", "device"}, {"id", selected}, {"values", j}}); }
    QVBoxLayout *page(QTabWidget &section, QString title) {
        auto w = new QWidget;
        section.addTab(w, Appearance::icon(title), title);
        auto box = new QVBoxLayout(w);
        box->setContentsMargins(1, 18, 1, 6);
        box->setSpacing(10);
        return box;
    }
    template <class F> QPushButton *button(QBoxLayout *row, QString label, F action) {
        auto b = new QPushButton(label);
        if (label == "Add device" || label == "Pair…" || label == "Apply layout" ||
            label == "Apply ports")
            b->setObjectName("primary");
        if (label == "Revoke" || label == "Stop service")
            b->setObjectName("danger");
        row->addWidget(b);
        connect(b, &QPushButton::clicked, this, action);
        return b;
    }
    void add() {
        if (address.text().trimmed().isEmpty()) {
            address.setFocus();
            return;
        }
        pairing->accept();
        send({{"op", "add"}, {"address", address.text()}, {"port", remotePort.value()}});
    }
    void showFormats(const Json &peer) {
        sharedFormats.setVisible(peer["dataConnected"].toBool() && peer["clipboard"].toBool());
        const auto formats = peer["sharedFormats"].toArray();
        QStringList names;
        if (formats.contains("text/plain"))
            names << "Text";
        if (formats.contains("text/html"))
            names << "Rich text";
        if (formats.contains("image/png"))
            names << "Images and screenshots";
        if (peer["filePaste"].toBool())
            names << "Files and folders";
        sharedFormats.setText(names.isEmpty()
                                  ? "No common clipboard formats. Check Sharing on both computers."
                                  : "Shared clipboard   ·   " + names.join(", "));
    }
    void permissions() {
        auto peer = state.value("peers").toObject()[selected].toObject();
        files.sync(state, selected);
        showFormats(peer);
        accessPanel->setVisible(!peer.isEmpty());
        pauseDevice->setText(peer.value("paused").toBool() ? "Resume" : "Pause");
        name.setText(peer["name"].toString());
        for (auto k : personal.keys()) {
            personal[k]->setEnabled(!peer.empty());
            personal[k]->setChecked(peer[k].toBool());
        }
    }
    void devicePage() {
        auto pageBox = page(tabs, "Devices");
        devices.setHeaderLabels({"Computer", "IP address", "Connection", "Round trip", "Identity"});
        devices.setRootIsDecorated(false);
        devices.setAlternatingRowColors(true);
        devices.setMinimumHeight(86);
        auto header = new QHBoxLayout;
        auto heading = new QLabel("Trusted computers");
        heading->setStyleSheet("font-size:18px;font-weight:600");
        header->addWidget(heading);
        header->addStretch();
        addDevice = button(header, "Add device", [this] {
            address.clear();
            available.setCurrentRow(-1);
            send({{"op", "scan"}});
            pairing->open();
        });
        pageBox->addLayout(header);
        deviceHint = new QLabel;
        deviceHint->setObjectName("muted");
        deviceHint->setWordWrap(true);
        pageBox->addWidget(deviceHint);
        devices.header()->setSectionResizeMode(QHeaderView::Stretch);
        pageBox->addWidget(&devices, 1);
        connect(&devices, &QTreeWidget::currentItemChanged, this, [this](auto current) {
            selected = current ? current->data(0, Qt::UserRole).toString() : QString();
            permissions();
        });
        accessPanel = new QWidget;
        auto panel = new QVBoxLayout(accessPanel);
        panel->setContentsMargins(0, 8, 0, 0);
        panel->setSpacing(10);
        pageBox->addWidget(accessPanel, 2);
        auto actions = new QHBoxLayout;
        panel->addLayout(actions);
        actions->addWidget(new QLabel("Device name"));
        actions->addWidget(&name, 1);
        connect(&name, &QLineEdit::editingFinished, this, [this] {
            if (name.isModified() && !name.text().trimmed().isEmpty()) {
                change({{"name", name.text().trimmed()}});
                name.setModified(false);
            }
        });
        pauseDevice = button(actions, "Pause", [this] {
            change({{"paused", !state.value("peers")
                                    .toObject()
                                    .value(selected)
                                    .toObject()
                                    .value("paused")
                                    .toBool()}});
        });
        pauseDevice->setToolTip(
            "Temporarily disconnect this computer without removing its pairing.");
        button(actions, "Revoke", [this] {
            if (!selected.isEmpty() && QMessageBox::question(this, "Remove authorization",
                                                             "Disconnect and forget this device?",
                                                             QMessageBox::Yes | QMessageBox::No,
                                                             QMessageBox::No) == QMessageBox::Yes)
                send({{"op", "remove"}, {"id", selected}});
        });
        auto permissionsRow = new QHBoxLayout;
        panel->addLayout(permissionsRow);
        permissionsRow->addWidget(new QLabel("Allow for this device"));
        permissionsRow->addSpacing(12);
        for (auto k : {"input", "clipboard", "files"}) {
            auto check = new CheckBox(QString(k) == "input"   ? "Keyboard and mouse"
                                      : QString(k) == "files" ? "Files"
                                                              : "Clipboard");
            check->setToolTip("Enable this feature under Settings → Sharing on both computers.");
            personal[k] = check;
            permissionsRow->addWidget(check);
            permissionsRow->addSpacing(12);
            connect(check, &QCheckBox::clicked, this, [this, k](bool v) { change({{k, v}}); });
        }
        auto autoCopy = new CheckBox("Direct file sharing");
        personal["autoCopy"] = autoCopy;
        permissionsRow->addWidget(autoCopy);
        autoCopy->setToolTip("Drag files across screens. Also send copied files on switch if "
                             "clipboard sync is enabled.");
        connect(autoCopy, &QCheckBox::clicked, this, [this, autoCopy](bool on) {
            const auto id = selected;
            if (on) {
                autoCopy->setChecked(false);
                if (QMessageBox::question(
                        this, "Enable direct file sharing?",
                        "Dragging files across a screen edge sends a copy when you release the "
                        "mouse. The receiving computer keeps that copy even if you cancel "
                        "placement.\n\n"
                        "With clipboard sync enabled, "
                        "when you copy files or folders in your file manager and switch to this "
                        "computer within "
                        "30 seconds, Tuxync will send them without another confirmation. The other "
                        "computer must also opt in. Enable only for a trusted computer.",
                        QMessageBox::Yes | QMessageBox::Cancel,
                        QMessageBox::Cancel) != QMessageBox::Yes)
                    return;
            }
            send({{"op", "device"}, {"id", id}, {"values", Json{{"autoCopy", on}}}});
        });
        permissionsRow->addStretch();
        auto updates = new CheckBox(
            "Automatically install updates from this computer after GitHub verification");
        updates->setToolTip(
            "Requires file sharing and internet access. Tuxync restarts without prompting.");
        personal["autoUpdate"] = updates;
        panel->addWidget(updates);
        connect(updates, &QCheckBox::clicked, this,
                [this](bool on) { change({{"autoUpdate", on}}); });
        sharedFormats.setObjectName("muted");
        panel->addWidget(&sharedFormats);
        panel->addWidget(&files, 1);
        auto paste = new QShortcut(QKeySequence::Paste, this);
        connect(paste, &QShortcut::activated, &files, &Files::pasteFiles);
        permissions();
        pairing = new QDialog(this);
        pairing->setWindowTitle("Add device");
        pairing->resize(580, 360);
        auto layout = new QVBoxLayout(pairing);
        layout->setContentsMargins(18, 18, 18, 18);
        auto instructions =
            new QLabel("Choose a subsystem on this network or enter its address below.");
        instructions->setWordWrap(true);
        layout->addWidget(instructions);
        scanInfo.setTextFormat(Qt::PlainText);
        scanInfo.setWordWrap(true);
        scanInfo.setObjectName("muted");

        layout->addWidget(&scanInfo);
        layout->addWidget(&available);

        connect(&available, &QListWidget::currentItemChanged, this, [this](auto item) {
            if (!item)
                return;
            auto ep = item->data(Qt::UserRole).toString();
            address.setText(ep.section(':', 0, 0));
            remotePort.setValue(ep.section(':', 1, 1).toInt());
        });
        connect(&available, &QListWidget::itemDoubleClicked, this, [this] { add(); });
        auto manual = new QHBoxLayout;
        layout->addLayout(manual);
        address.setPlaceholderText("IP address or hostname");
        remotePort.setRange(1, 65535);
        remotePort.setValue(24830);
        manual->addWidget(&address);
        manual->addWidget(&remotePort);
        button(manual, "Scan", [this] { send({{"op", "scan"}}); });
        button(manual, "Pair…", [this] { add(); });
        connect(&address, &QLineEdit::returnPressed, this, [this] { add(); });
        remotePort.setToolTip("Use the TCP port shown under Settings → Network on the subsystem.");
    }
    void switchingOptions() {
        QDialog dialog(this);
        dialog.setWindowTitle("Advanced switching");
        auto form = new QFormLayout(&dialog);
        form->setContentsMargins(20, 20, 20, 20);
        form->setVerticalSpacing(12);
        QComboBox cycle;
        cycle.addItem("Off", 0);
        for (int key = 1; key <= 12; ++key)
            if (key != state["escape"].toInt(12))
                cycle.addItem(QString("F%1").arg(key), key);
        cycle.setCurrentIndex(qMax(0, cycle.findData(state["switchKey"].toInt())));
        const bool allowCycle =
            !state["client"].toBool() && state["backend"].toString().startsWith("X11");
        if (allowCycle) {
            form->addRow("Next computer", &cycle);
            auto text = new QLabel("Optional. Press this key alone to cycle through connected "
                                   "computers and back to the main system.");
            text->setWordWrap(true);
            text->setObjectName("muted");
            form->addRow(text);
        }
        QSpinBox resistance, margin;
        resistance.setRange(1, 50);
        resistance.setValue(state["resistance"].toInt(2));
        margin.setRange(0, 4096);
        margin.setSuffix(" px");
        margin.setValue(state["margin"].toInt());
        auto option = [&](QString title, QSpinBox &field, QString description) {
            form->addRow(title, &field);
            auto hint = new QLabel(description);
            hint->setObjectName("muted");
            hint->setWordWrap(true);
            hint->setMinimumWidth(360);
            field.setAccessibleDescription(description);
            form->addRow(hint);
        };
        option("Mouse movements to switch", resistance,
               "1 switches immediately. Increase this if you switch screens by accident.");
        option("Blocked area at each end", margin,
               "Prevent switching near both ends of a shared edge. Set to 0 to use the full edge.");
        QDialogButtonBox buttons(QDialogButtonBox::Save | QDialogButtonBox::Cancel |
                                 QDialogButtonBox::RestoreDefaults);
        form->addRow(&buttons);
        connect(&buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        connect(buttons.button(QDialogButtonBox::RestoreDefaults), &QPushButton::clicked, &dialog,
                [&] {
                    cycle.setCurrentIndex(0);
                    resistance.setValue(2);
                    margin.setValue(0);
                });
        if (dialog.exec() == QDialog::Accepted) {
            Json changes{{"resistance", resistance.value()}, {"margin", margin.value()}};
            if (allowCycle)
                changes["switchKey"] = cycle.currentData().toInt();
            prefs(changes);
        }
    }
    bool saveBackup(const QString &path, const QByteArray &data) {
        const QFileInfo target(path);
        if (target.isSymLink() || target.dir().canonicalPath() == QDir(config()).canonicalPath())
            return false;
        return save(path, data);
    }
    void saveLayoutCopy() {
        auto layout = editor.layoutData();
        if (!layout) {
            QMessageBox::warning(this, "Layout backup", "Move overlapping displays apart first.");
            return;
        }
        auto path = QFileDialog::getSaveFileName(this, "Save a layout copy", "layout.json",
                                                 "Tuxync layout (*.json)");
        if (!path.isEmpty() && !saveBackup(path, encode({{"version", 1}, {"layout", *layout}})))
            QMessageBox::warning(
                this, "Layout backup",
                "Choose a writable file outside the Tuxync configuration directory.");
    }
    void restoreLayout() {
        auto path = QFileDialog::getOpenFileName(this, "Restore layout from file", {},
                                                 "Tuxync layout (*.json)");
        if (path.isEmpty())
            return;
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            QMessageBox::warning(this, "Layout backup", file.errorString());
            return;
        }
        auto doc = QJsonDocument::fromJson(file.read(1048577)).object();
        auto invalid = [this] {
            QMessageBox::warning(this, "Layout backup",
                                 "Choose a valid Tuxync layout file up to 1 MiB.");
        };
        if (file.pos() > 1048576 || doc["version"].toInt() != 1 || !doc["layout"].isObject())
            return invalid();
        auto layout = doc["layout"].toObject();
        for (auto value : layout) {
            auto a = value.toArray();
            if (a.size() != 4)
                return invalid();
            for (int i = 0; i < 4; i++)
                if (a[i].toInt(1000001) < (i < 2 ? -1000000 : 1) || a[i].toInt(1000001) > 1000000)
                    return invalid();
        }
        auto preview = state;
        preview["layout"] = layout;
        int matched = 0;
        for (const auto &screen : monitors(preview)) {
            if (screen.owner == "local" || !layout.contains(screen.key))
                continue;
            ++matched;
            if (screen.area.x() != layout[screen.key].toArray().at(0).toInt()) {
                QMessageBox::warning(this, "Layout backup",
                                     "The saved displays overlap. The current layout was kept.");
                return;
            }
        }
        if (!layout.isEmpty() && !matched) {
            QMessageBox::warning(this, "Layout backup",
                                 "No displays in this backup match your paired computers.");
            return;
        }
        editor.load(preview);
    }
    void layoutPage() {
        auto box = page(tabs, "Displays");
        auto tools = new QHBoxLayout;
        tools->addWidget(new QLabel("Drag to snap. Double-click for exact bounds. Scroll to zoom."),
                         1);
        button(tools, "Advanced switching…", [this] { switchingOptions(); });
        box->addLayout(tools);
        box->addWidget(&editor);
        auto row = new QHBoxLayout;
        box->addLayout(row);
        button(row, "Identify local displays", [] {
            for (auto screen : qApp->screens()) {
                auto label = new QLabel(screen->name());
                label->setTextFormat(Qt::PlainText);
                label->setWindowFlags(Qt::ToolTip | Qt::WindowStaysOnTopHint |
                                      Qt::WindowTransparentForInput);
                label->setStyleSheet("background:#18577d;color:white;padding:24px;font-size:24px");
                label->setAlignment(Qt::AlignCenter);
                label->adjustSize();
                label->move(screen->geometry().center() - label->rect().center());
                label->show();
                QTimer::singleShot(3000, label, &QObject::deleteLater);
            }
        });
        button(row, "Reload", [this] { editor.load(state); });
        button(row, "Arrange in a row", [this] { prefs({{"layout", Json()}}); });
        row->addStretch();
        auto backup = new QPushButton("Layout backup");
        auto actions = new QMenu(backup);
        actions->addAction("Save a copy…", this, &Window::saveLayoutCopy);
        actions->addAction("Restore from file…", this, &Window::restoreLayout);
        backup->setMenu(actions);
        backup->setToolTip(
            "Save the displayed arrangement or preview a backup before applying it.");
        row->addWidget(backup);
        button(row, "Apply layout", [this] {
            auto j = editor.layoutData();
            if (j)
                prefs({{"layout", *j}});
            else
                QMessageBox::warning(this, "Layout", "Move overlapping displays apart.");
        });
        connect(&tabs, &QTabWidget::currentChanged, this, [this](int i) {
            if (i == 1)
                editor.load(state);
        });
    }
    void check(QBoxLayout *box, QString key, QString title) {
        auto c = new CheckBox(title);
        box->addWidget(c);
        global[key] = c;
        connect(c, &QCheckBox::clicked, this, [this, key](bool v) { prefs({{key, v}}); });
    }
    void sharingPage() {
        auto box = page(settings, "Sharing");
        auto heading = new QLabel("Sharing permissions");
        heading->setStyleSheet("font-size:18px;font-weight:600");
        box->addWidget(heading);
        auto hint = new QLabel(
            "Choose what this computer can share. In Devices, allow access for each computer.");
        hint->setWordWrap(true);
        hint->setObjectName("muted");
        box->addWidget(hint);
        box->addSpacing(8);
        check(box, "input", "Keyboard and mouse");
        box->addWidget(&capture, 0, Qt::AlignLeft);
        capture.hide();
        connect(&capture, &QPushButton::clicked, this, [this] { send({{"op", "capture"}}); });
        check(box, "files", "File transfers");
        box->addLayout(files.destinationControls());
        box->addSpacing(10);
        check(box, "clipboard", "Clipboard sync");
        auto info = new QLabel(
            "Copy text, formatted text or a screenshot and paste it on another computer. "
            "Clipboard sync works in both directions.\n\n"
            "To copy files and folders across screens, also enable file transfers and "
            "Direct file sharing in Devices on both computers. Crossing an edge within "
            "30 seconds of copying sends the files automatically.");
        info->setWordWrap(true);
        info->setObjectName("muted");
        box->addWidget(info);
        box->addStretch();
        auto actions = new QHBoxLayout;
        box->addLayout(actions);
        button(actions, "Clipboard guide", [this] { showHelp("Clipboard"); });
        button(actions, "File sharing guide", [this] { showHelp("Files"); });
        actions->addStretch();
        button(actions, "Use input only",
               [this] { prefs({{"clipboard", false}, {"files", false}, {"input", true}}); });
    }
    void firewallSetup() {
        Firewall::show(this, state["tcpPort"].toInt(), state["udpPort"].toInt());
    }
    void networkPage() {
        auto box = page(settings, "Network");
        networkInfo.setTextFormat(Qt::PlainText);
        networkInfo.setTextInteractionFlags(Qt::TextSelectableByMouse);
        networkInfo.setWordWrap(true);
        box->addWidget(&networkInfo);
        auto form = new QFormLayout;
        box->addLayout(form);
        for (auto spin : {&port, &udp}) {
            spin->setRange(0, 65535);
            spin->setSpecialValueText("Automatic");
            connect(spin, &QSpinBox::valueChanged, this, [this] { portsChanged = true; });
        }
        form->addRow("Subsystem TCP port", &port);
        form->addRow("Discovery UDP port", &udp);
        auto info = new QLabel(
            "Use the same custom discovery port on every computer. Changing ports restarts "
            "connections. Update firewall rules when the ports or main system address change.");
        info->setWordWrap(true);
        box->addWidget(info);
        auto row = new QHBoxLayout;
        box->addLayout(row);
        button(row, "Use automatic ports", [this] {
            port.setValue(0);
            udp.setValue(0);
        });
        button(row, "Apply ports", [this] {
            for (auto spin : {&port, &udp})
                if (spin->value() > 0 && spin->value() < 1024) {
                    QMessageBox::warning(this, "Port selection",
                                         "Choose Automatic or a port from 1024 to 65535.");
                    return;
                }
            portsChanged = false;
            prefs({{"port", port.value()}, {"discoveryPort", udp.value()}});
        });
        row->addStretch();
        firewall = button(row, "UFW firewall…", [this] { firewallSetup(); });
        box->addStretch();
    }
    void exportPreferences() {
        auto path =
            QFileDialog::getSaveFileName(this, "Export switching and network settings",
                                         "tuxync-preferences.json", "Tuxync preferences (*.json)");
        if (path.isEmpty())
            return;
        if (!path.endsWith(".json", Qt::CaseInsensitive)) {
            QMessageBox::warning(this, "Export preferences", "Choose a file ending in .json.");
            return;
        }
        if (!saveBackup(path, Preferences::encodeBackup(state["prefs"].toObject())))
            QMessageBox::warning(
                this, "Export preferences",
                "Choose a writable file outside the Tuxync configuration directory.");
    }
    void applyPreferences(Json values, const QString &title) {
        const auto current = Preferences::portable(state["prefs"].toObject());
        QString message = Preferences::preview(values) +
                          "\n\nRole, permissions, pairings and layouts stay unchanged.";
        if (values["port"] != current["port"] ||
            values["discoveryPort"] != current["discoveryPort"])
            message += "\nPort changes restart connections and interrupt transfers.";
        if (QMessageBox::question(this, title, message, QMessageBox::Apply | QMessageBox::Cancel,
                                  QMessageBox::Cancel) != QMessageBox::Apply)
            return;
        const auto latest = Preferences::portable(state["prefs"].toObject());
        if (latest != current) {
            QMessageBox::warning(this, title, "Settings changed during review. Please try again.");
            return;
        }
        for (const auto &key : current.keys())
            if (values[key] == current[key])
                values.remove(key);
        if (values.contains("port") || values.contains("discoveryPort"))
            portsChanged = false;
        if (!values.isEmpty())
            prefs(values);
    }
    void importPreferences() {
        const auto path = QFileDialog::getOpenFileName(
            this, "Import switching and network settings", {}, "Tuxync preferences (*.json)");
        if (path.isEmpty())
            return;
        QFile file(path);
        if (!QFileInfo(path).isFile() || !file.open(QIODevice::ReadOnly)) {
            QMessageBox::warning(this, "Import preferences", "Choose a readable preferences file.");
            return;
        }
        auto data = Preferences::decodeBackup(file.read(Preferences::fileLimit + 1));
        if (!data) {
            QMessageBox::warning(this, "Import preferences",
                                 "Invalid Tuxync preferences. Choose a preferences backup up to 4 "
                                 "KiB. Restore display layouts under Displays.");
            return;
        }
        applyPreferences(*data, "Apply imported preferences?");
    }
    CheckBox autoStart{"Start Tuxync at login"};
    QString loginTarget;
    void refreshAutostart() {
        autoStart.setChecked(Autostart::enabled(loginTarget));
        autoStart.setEnabled(!loginTarget.isEmpty());
        autoStart.setToolTip("Open Tuxync and start sharing after desktop login."
                             "\n" +
                             loginTarget);
    }
    void settingsPage() {
        auto box = page(settings, "Preferences");
        preferences = new QFormLayout;
        box->addLayout(preferences);
        mode.addItems({"Main system", "Subsystem"});
        preferences->addRow("Role", &mode);
        connect(&mode, &QComboBox::activated, this, [this](int i) { prefs({{"client", i == 1}}); });
        check(box, "visible", "Advertise subsystem and accept pairing requests");
        escape.setPrefix("F");
        escape.setRange(1, 12);
        escape.setToolTip(
            "Press this key to bring the mouse and keyboard back to the main system.");
        preferences->addRow("Emergency Return", &escape);
        connect(&escape, &QSpinBox::editingFinished, this, [this] {
            if (escape.value() != state["escape"].toInt(12))
                prefs({{"escape", escape.value()}});
        });
        box->addWidget(&autoStart);
        autoStart.setEnabled(false);
        connect(&autoStart, &QCheckBox::clicked, this, [this](bool on) {
            if (!Autostart::setEnabled(loginTarget, on)) {
                QMessageBox::warning(this, "Autostart",
                                     "Could not update the login entry. Check the installed "
                                     "application and your configuration folder permissions.");
            }
            refreshAutostart();
        });
        connect(&settings, &QTabWidget::currentChanged, this, [this] { refreshAutostart(); });
        connect(&tabs, &QTabWidget::currentChanged, this, [this] { refreshAutostart(); });
        diagnostic.setTextFormat(Qt::PlainText);
        diagnostic.setTextInteractionFlags(Qt::TextSelectableByMouse);
        box->addWidget(&diagnostic);
        box->addStretch();
        auto row = new QHBoxLayout;
        box->addLayout(row);
        auto backup = new QPushButton("Switching and network");
        auto actions = new QMenu(backup);
        actions->addAction("Export preferences…", this, &Window::exportPreferences);
        actions->addAction("Import preferences…", this, &Window::importPreferences);
        actions->addSeparator();
        actions->addAction("Restore defaults…", this, [this] {
            applyPreferences(Preferences::portable({}), "Restore switching and network defaults?");
        });
        backup->setMenu(actions);
        row->addWidget(backup);
        row->addStretch();
        button(row, "Stop service", [this] {
            send({{"op", "stop"}});
            qApp->quit();
        });
    }
    void updateState(Json s) {
        bool initial = !state.contains("id"), client = s.value("client").toBool();
        auto topology = [](const Json &snapshot) {
            auto peers = snapshot["peers"].toObject();
            for (auto key : peers.keys()) {
                auto item = peers[key].toObject();
                item.remove("latency");
                peers[key] = item;
            }
            return Json{
                {"screens", snapshot["screens"]}, {"layout", snapshot["layout"]}, {"peers", peers}};
        };
        bool reload = initial || topology(state) != topology(s);
        bool setup = client && (!initial && !state.value("client").toBool());
        const auto previousPaste = state["pasteSerial"].toInteger();
        state = s;
        if (initial) {
            loginTarget = s.value("launcher").toString();
            if (loginTarget.isEmpty())
                loginTarget = launcher();
            if (s["serviceVersion"] == TUXYNC_VERSION)
                Autostart::migrate(loginTarget);
            refreshAutostart();
        }
        const int tcp = s["tcpPort"].toInt(), discovery = s["udpPort"].toInt();
        const bool canAdvertise = tcp && discovery && s["visible"].toBool(true);
        QStringList interfaces;
        for (auto value : s["interfaces"].toArray())
            interfaces << value.toString();
        QString message = QString("Discovery   ·   UDP %1")
                              .arg(discovery ? QString::number(discovery) : "unavailable");
        if (client)
            message += QString("     Connections   ·   TCP %1")
                           .arg(tcp ? QString::number(tcp) : "unavailable");
        networkInfo.setText(message + "\n" + interfaces.join("\n") + "\n" +
                            s["discoveryError"].toString());
        if (!portsChanged) {
            QSignalBlocker first(port), second(udp);
            port.setValue(s["port"].toInt());
            udp.setValue(s["discoveryPort"].toInt());
        }
        port.setEnabled(client);
        firewall->setVisible(client);
        firewall->setEnabled(tcp && discovery);
        if (setup && usesUfw && tcp && discovery)
            firewallSetup();
        scanInfo.setText(
            s["discoveryError"].toString().isEmpty()
                ? QString(
                      "Active interfaces   %1      ·      UDP %2      ·      Devices found   %3")
                      .arg(interfaces.size())
                      .arg(discovery)
                      .arg(s["found"].toObject().size())
                : s["discoveryError"].toString());
        role.setText(client ? (!tcp || !discovery ? "Subsystem   ·   Check Network"
                               : canAdvertise     ? "Subsystem   ·   Discoverable"
                                                  : "Subsystem   ·   Private")
                            : "Main system");
        const auto running = s["serviceVersion"].toString();
        build.setText(running == TUXYNC_VERSION ? QString(TUXYNC_VERSION)
                                                : QString("Window %1").arg(TUXYNC_VERSION));
        bool updateAvailable =
            Update::newer(TUXYNC_VERSION, running) && qEnvironmentVariableIsSet("TUXYNC_APPIMAGE");
        if (updateAvailable && installed.isEmpty()) {
            installed = s.value("launcher").toString();
        }
        updateAvailable = updateAvailable && !installed.isEmpty();
        updateButton.setVisible(updateAvailable);
        updateButton.setEnabled(updateAvailable && !Update::busy(s));
        if (updateAvailable) {
            banner.setText(
                QString("Service %1 is still running. %2")
                    .arg(running, Update::busy(s)
                                      ? "Finish transfers and pairing before updating."
                                      : "Choose Update and reconnect to apply this version."));
            if (!offered && updateButton.isEnabled()) {
                offered = true;
                QTimer::singleShot(0, this, &Window::offerUpdate);
            }
        } else if (running != TUXYNC_VERSION)
            banner.setText(QString("Service %1. Open the latest installed AppImage and check the "
                                   "installation path.")
                               .arg(running.isEmpty() ? "version unknown" : running));
        else if (s["switchConflict"].toBool())
            banner.setText("Next computer key unavailable. Choose a different key in Displays → "
                           "Advanced switching.");
        else if (!s["error"].toString().isEmpty())
            banner.setText(s["error"].toString());
        else if (s["wayland"].toBool() || s["backend"] == "Input unavailable on this display")
            banner.setText(s["backend"].toString().section(" · ", -1));
        else
            banner.setText("Service running");
        capture.setVisible(s["wayland"].toBool());
        capture.setEnabled(s["input"].toBool());
        if (client)
            capture.setText(s["capturing"].toBool() ? "Stop Wayland input"
                                                    : "Allow Wayland input…");
        else
            capture.setText(s["capturing"].toBool() ? "Stop Wayland capture"
                                                    : "Enable Wayland capture…");
        global["visible"]->setVisible(client);
        addDevice->setVisible(!client);
        shortcutHint.setVisible(!client);
        shortcutHint.setText(QString("F%1 = Emergency Return").arg(s["escape"].toInt(12)));
        if (client)
            pairing->hide();
        bool empty = s["peers"].toObject().isEmpty();
        devices.setVisible(!empty);
        deviceHint->setVisible(empty || selected.isEmpty());
        deviceHint->setText(
            !empty   ? "Select a computer to manage its permissions."
            : client ? "No main system paired. On the main computer, choose Add device and select "
                       "this subsystem. Keep this window open to verify the pairing."
                     : "No computers paired. Choose Subsystem on the other computer, then select "
                       "Add device here.");
        tabs.setTabEnabled(1, !client);
        mode.setCurrentIndex(client);
        const auto count = s["screens"].toArray().size();
        diagnostic.setText(QString("Local certificate (SHA-256)\n%1\n\n%2   ·   %3 %4")
                               .arg(s["id"].toString(), QHostInfo::localHostName())
                               .arg(count)
                               .arg(count == 1 ? "screen" : "screens"));
        diagnostic.setText(diagnostic.text() + "\nInput backend   " + s["backend"].toString() +
                           "\nService version   " +
                           (running.isEmpty() ? QString("Unknown") : running));
        diagnostic.setText(diagnostic.text() +
                           QString("\nActive connections   ·   %1 KiB sent   ·   %2 KiB received")
                               .arg(s["tx"].toInteger() / 1024)
                               .arg(s["rx"].toInteger() / 1024));

        preferences->setRowVisible(&escape, !client);
        if (!escape.hasFocus())
            escape.setValue(s["escape"].toInt(12));
        for (auto k : global.keys())
            global[k]->setChecked(s[k].toBool(k == "visible"));
        auto peers = s["peers"].toObject();
        QStringList online;
        if (selected.isEmpty() && peers.size() == 1) {
            selected = peers.keys().first();
            permissions();
        }
        if (!selected.isEmpty()) {
            pauseDevice->setText(
                peers.value(selected).toObject().value("paused").toBool() ? "Resume" : "Pause");
            for (auto k : personal.keys())
                personal[k]->setChecked(peers.value(selected).toObject()[k].toBool());
        }
        {
            QSignalBlocker block(&devices);
            devices.clear();
            for (auto id : peers.keys()) {
                auto p = peers[id].toObject();
                bool up = p["online"].toBool();
                if (up)
                    online << p["name"].toString();
                auto host = p["hostname"].toString();
                auto alias = p["name"].toString();
                auto ip = p["ip"].toString();
                if (ip.isEmpty() && !QHostAddress(p["address"].toString()).isNull())
                    ip = p["address"].toString();
                QString label = host.isEmpty() ? "Unknown host" : host;
                if (!alias.isEmpty() && alias != host && QHostAddress(alias).isNull())
                    label += " · " + alias;
                auto item = new QTreeWidgetItem(&devices,
                                                {label, ip.isEmpty() ? "—" : ip,
                                                 p["paused"].toBool()            ? "Paused"
                                                 : p["versionMismatch"].toBool() ? "Update required"
                                                 : up                            ? "Online"
                                                                                 : "Offline",
                                                 up && p["latency"].toInt() >= 0
                                                     ? QString::number(p["latency"].toInt()) + " ms"
                                                     : "—",
                                                 id.left(14)});
                item->setData(0, Qt::UserRole, id);
                if (up)
                    item->setForeground(2, QColor("#76dfbf"));
                item->setToolTip(0, Qt::convertFromPlainText(label));
                item->setToolTip(1, up ? ip : "Last known IP address");
                if (up) {
                    const auto version = p["serviceVersion"].toString();
                    item->setToolTip(2, version.isEmpty() ? QString("Service version unavailable")
                                                          : "Service version   " + version);
                }
                item->setToolTip(4, id);
                if (selected == id)
                    devices.setCurrentItem(item);
            }
            if (!peers.contains(selected)) {
                selected.clear();
                permissions();
            }
        }
        files.sync(s, selected);
        showFormats(peers.value(selected).toObject());
        personal["autoUpdate"]->setVisible(client && !s["launcher"].toString().isEmpty());
        personal["autoCopy"]->setVisible(s["fileSwitch"].toBool());
        if (!initial && s["pasteSerial"].toInteger() > previousPaste && tray.isVisible())
            tray.showMessage("Files ready to paste", "Press Ctrl+V in the destination folder.",
                             QSystemTrayIcon::Information, 3500);
        sendCopied->setVisible(peers.value(selected).toObject()["filePaste"].toBool() &&
                               peers.value(selected).toObject()["dataConnected"].toBool());
        connections->setText(online.isEmpty()
                                 ? "Devices · None connected"
                                 : QString("Devices · %1 connected").arg(online.size()));
        pauseAll->setEnabled(
            std::any_of(peers.constBegin(), peers.constEnd(),
                        [](const QJsonValue &v) { return !v.toObject()["paused"].toBool(); }));
        for (auto it = sharingActions.cbegin(); it != sharingActions.cend(); ++it) {
            it.value()->setEnabled(true);
            it.value()->setChecked(s[it.key()].toBool());
        }
        tray.setToolTip("Tuxync · " +
                        (online.empty() ? QString("No connections") : online.join(", ")));
        auto found = s["found"].toObject();
        if (available.property("found").toJsonObject() != found) {
            available.setProperty("found", found);
            available.clear();
            for (auto endpoint : found.keys()) {
                auto item =
                    new QListWidgetItem(found[endpoint].toString() + "    " + endpoint, &available);
                item->setSizeHint(QSize(0, qMax(38, available.fontMetrics().height() + 16)));
                item->setData(Qt::UserRole, endpoint);
            }
        }
        if (reload)
            editor.load(s);
        if (initial && !s["prefs"].toObject().contains("client")) {
            auto dialog = new QMessageBox(QMessageBox::Question, "Set up Tuxync",
                                          "Which role should this computer use?",
                                          QMessageBox::NoButton, this);
            auto main = dialog->addButton("Main system", QMessageBox::AcceptRole);
            auto sub = dialog->addButton("Subsystem", QMessageBox::ActionRole);
            dialog->setDefaultButton(main);
            connect(dialog, &QMessageBox::buttonClicked, this, [=, this](auto b) {
                if (b == main || b == sub)
                    prefs({{"client", b == sub}, {"input", true}});
            });
            dialog->setAttribute(Qt::WA_DeleteOnClose);
            dialog->open();
        }
        auto pending = s["pending"].toObject();
        for (auto id : pending.keys()) {
            if (comparing.contains(id) || pending[id].toObject()["approved"].toBool())
                continue;
            comparing.insert(id);
            show();
            raise();
            QString code = (client ? id : s["id"].toString()).left(16) + "   /   " +
                           (client ? s["id"].toString() : id).left(16);
            auto dialog = new QMessageBox(
                QMessageBox::Question, "Pair device",
                "Allow input sharing with " + pending[id].toObject()["address"].toString() +
                    "?\n\n" + code +
                    "\n\nVerify both groups on the other computer before accepting.",
                QMessageBox::Yes | QMessageBox::No, this);
            dialog->setDefaultButton(QMessageBox::No);
            dialog->setAttribute(Qt::WA_DeleteOnClose);
            connect(dialog, &QDialog::finished, this, [this, id](int result) {
                comparing.remove(id);
                send({{"op", result == QMessageBox::Yes ? "approve" : "reject"}, {"id", id}});
            });
            dialog->open();
        }
    }

  public:
    Window() {
        setWindowTitle("Tuxync");
        resize(QSize(930, 650).boundedTo(screen()->availableSize() - QSize(30, 60)));
        auto box = new QVBoxLayout(this);
        box->setContentsMargins(22, 18, 22, 14);
        box->setSpacing(12);
        auto top = new QHBoxLayout;
        box->addLayout(top);
        auto logo = new QLabel;
        logo->setPixmap(qApp->windowIcon().pixmap(34, 34));
        top->addWidget(logo);
        role.setObjectName("role");
        banner.setObjectName("muted");
        auto title = new QLabel("Tuxync");
        auto font = title->font();
        font.setBold(true);
        font.setPointSize(16);
        title->setFont(font);
        top->addWidget(title);
        top->addSpacing(14);
        top->addWidget(&role);
        top->addStretch();
        auto helpButton = button(top, "Help", [this] { showHelp(); });
        helpButton->setToolTip("Open the offline guide for this page (F1)");
        helpButton->setIcon(Appearance::icon("Help"));
        auto about = button(top, "About", [this] { this->about(); });
        about->setIcon(Appearance::icon("About"));
        about->setShortcut(QKeySequence("Alt+A"));
        about->setToolTip("About Tuxync and its license (Alt+A)");
        auto shortcut = new QShortcut(QKeySequence(Qt::Key_F1), this);
        connect(shortcut, &QShortcut::activated, this, [this] { showHelp(); });
        shortcutHint.setObjectName("muted");
        shortcutHint.setToolTip("Press this key while controlling a subsystem to bring the "
                                "keyboard and mouse back here.");
        top->insertWidget(top->indexOf(helpButton), &shortcutHint);
        top->insertSpacing(top->indexOf(helpButton), 12);
        tabs.setIconSize(QSize(18, 18));
        box->addWidget(&tabs);
        devicePage();
        layoutPage();
        tabs.addTab(&settings, Appearance::icon("Settings"), "Settings");
        settingsPage();
        sharingPage();
        files.send = [this](Json cmd) { send(cmd); };
        networkPage();
        banner.setWordWrap(true);
        banner.setTextFormat(Qt::PlainText);
        banner.setText("Connecting to service…");
        auto foot = new QHBoxLayout;
        foot->addWidget(&banner, 1);
        updateButton.hide();
        updateButton.setObjectName("primary");
        foot->addWidget(&updateButton);
        connect(&updateButton, &QPushButton::clicked, this, &Window::offerUpdate);
        build.setObjectName("muted");
        foot->addWidget(&build);
        box->addLayout(foot);
        tray.setIcon(qApp->windowIcon());
        auto openWindow = [this] { present(); };
        menu.addAction("Open Tuxync", this, openWindow);
        connections = menu.addAction("Devices · Connecting…", this, [this, openWindow] {
            tabs.setCurrentIndex(0);
            openWindow();
        });
        sendCopied = menu.addAction("Send copied files…", this, [this, openWindow] {
            tabs.setCurrentIndex(0);
            openWindow();
            files.pasteFiles();
        });
        sendCopied->setVisible(false);
        menu.addSeparator();
        auto toggle = [this](QString key, QString title) {
            auto action = menu.addAction(title);
            action->setCheckable(true);
            action->setEnabled(false);
            sharingActions[key] = action;
            connect(action, &QAction::triggered, this,
                    [this, key](bool on) { prefs({{key, on}}); });
        };
        toggle("input", "Keyboard and mouse");
        toggle("clipboard", "Clipboard");
        toggle("files", "File transfers");
        menu.addSeparator();
        pauseAll =
            menu.addAction("Pause all devices", this, [this] { send({{"op", "pauseAll"}}); });
        pauseAll->setEnabled(false);
        menu.addAction("Help", this, [this] { showHelp(); });
        menu.addAction("About Tuxync", this, [this] { this->about(); });
        menu.addSeparator();
        menu.addAction("Quit Tuxync", this, [this] {
            send({{"op", "stop"}});
            qApp->quit();
        });
        tray.setContextMenu(&menu);
        connect(&tray, &QSystemTrayIcon::activated, this, [openWindow](auto why) {
            if (why == QSystemTrayIcon::Trigger)
                openWindow();
        });
        if (QSystemTrayIcon::isSystemTrayAvailable())
            tray.show();
        connect(&socket, &QLocalSocket::readyRead, this, [this] {
            while (socket.canReadLine()) {
                auto message = QJsonDocument::fromJson(socket.readLine()).object();
                if (updating)
                    continue;
                if (message["replacing"].toBool()) {
                    qApp->quit();
                    return;
                }
                updateState(message);
            }
        });
        connect(&socket, &QLocalSocket::disconnected, this, [this] {
            if (updating)
                return;
            updateButton.hide();
            banner.setText("Service stopped. Reopen Tuxync to reconnect.");
            tabs.setEnabled(false);
            connections->setText("Devices · Service stopped");
            sendCopied->setVisible(false);
            tray.setToolTip("Tuxync · Service stopped");
            pauseAll->setEnabled(false);
            for (auto action : sharingActions) {
                action->setChecked(false);
                action->setEnabled(false);
            }
        });
        connect(&socket, &QLocalSocket::errorOccurred, this, [this](auto) {
            if (state.contains("id"))
                return;
            if (!started) {
                started = true;
                QProcess::startDetached(launcher(), {"--service"});
            }
            if (++retries < 30)
                QTimer::singleShot(150, this, [this] { socket.connectToServer(runtime()); });
            else
                banner.setText("Cannot reach the service. Check the user session and OpenSSL.");
        });
        socket.connectToServer(runtime());
    }
    void present() {
        if (!updating && socket.state() == QLocalSocket::UnconnectedState && state.contains("id")) {
            state = {};
            retries = 0;
            started = false;
            tabs.setEnabled(true);
            banner.setText("Reconnecting to service…");
            socket.connectToServer(runtime());
        }
        if (isMinimized())
            showNormal();
        show();
        raise();
        activateWindow();
        if (auto modal = qApp->activeModalWidget()) {
            modal->raise();
            modal->activateWindow();
        } else if (updateButton.isVisible() && updateButton.isEnabled() && offered) {
            offerUpdate();
        }
    }
    ~Window() override { socket.disconnect(this); }
    void closeEvent(QCloseEvent *event) override {
        if (updating) {
            event->ignore();
            return;
        }
        if (!tray.isVisible())
            qApp->quit();
    }
};
int gui() {
    // A newer frontend must be able to offer an update while the old one is open.
    auto endpoint = runtime() + ".ui-" + TUXYNC_VERSION;
    QLockFile lock(endpoint + ".lock");
    if (!lock.tryLock()) {
        QLocalSocket existing;
        for (int i = 0; i < 15; ++i) {
            existing.connectToServer(endpoint);
            if (existing.waitForConnected(100))
                return 0;
            existing.abort();
            if (lock.tryLock(100))
                break;
        }
        if (!lock.isLocked())
            return 1;
    }
    QLocalServer::removeServer(endpoint);
    QLocalServer activation;
    activation.setSocketOptions(QLocalServer::UserAccessOption);
    if (!activation.listen(endpoint))
        return 1;
    Appearance::apply();
    Window w;
    QObject::connect(&activation, &QLocalServer::newConnection, &w, [&] {
        while (auto client = activation.nextPendingConnection())
            client->deleteLater();
        w.present();
    });
    w.show();
    return qApp->exec();
}
