// SPDX-FileCopyrightText: 2026 PacmanicS
// SPDX-License-Identifier: GPL-3.0-or-later

#include "firewall.h"
#include "checkbox.h"
#include <QtWidgets>

bool Firewall::enabled() {
    QFile f("/etc/ufw/ufw.conf");
    if (!f.open(QIODevice::ReadOnly))
        return false;
    while (!f.atEnd())
        if (f.readLine().trimmed() == "ENABLED=yes")
            return true;
    return false;
}

QStringList Firewall::arguments(const QString &interface, const QString &source, int port,
                                const QString &protocol, bool remove) {
    static const QRegularExpression nic("^[a-zA-Z0-9][a-zA-Z0-9_.-]{0,14}$");
    QHostAddress address(source);
    if (!nic.match(interface).hasMatch() || port < 1024 || port > 65535 ||
        (protocol != "udp" && protocol != "tcp") ||
        address.protocol() != QAbstractSocket::IPv4Protocol || address.toString() != source ||
        address.isLoopback() || address.isMulticast() || address == QHostAddress::AnyIPv4 ||
        address == QHostAddress::Broadcast)
        return {};
    QStringList args{"/usr/bin/ufw"};
    if (remove)
        args << "delete";
    args << "allow" << "in" << "on" << interface << "from" << source << "to" << "any" << "port"
         << QString::number(port) << "proto" << protocol;
    return args;
}

namespace {
class RulesDialog final : public QDialog {
    QComboBox network;
    QLineEdit host;
    CheckBox remove;
    QLabel details;
    QPushButton apply;
    QProcess process;
    QList<QStringList> queue;
    int tcp, udp, completed = 0;
    void finish(QString text) {
        queue.clear();
        apply.setEnabled(true);
        host.setEnabled(true);
        network.setEnabled(true);
        remove.setEnabled(true);
        details.setText(text);
    }
    void next() {
        if (queue.isEmpty()) {
            finish("UFW processed both rules. Changes persist until removed.");
            return;
        }
        auto args = queue.takeFirst();
        details.setText(QString("Waiting for authorization for rule %1 of 2…").arg(completed + 1));
        process.start("/usr/bin/pkexec", args);
    }
    void submit() {
        for (auto protocol : {QString("tcp"), QString("udp")}) {
            auto args =
                Firewall::arguments(network.currentData().toString(), host.text().trimmed(),
                                    protocol == "tcp" ? tcp : udp, protocol, remove.isChecked());
            if (args.isEmpty()) {
                finish("Select a network and enter the main system’s IPv4 address.");
                return;
            }
            queue << args;
        }
        QString preview;
        for (auto &args : queue)
            preview += args.join(' ') + "\n";
        if (QMessageBox::question(
                this, "Confirm UFW changes",
                "Run these two commands with administrator authorization?\n\n" + preview +
                    "\nEach rule may require a separate confirmation. Changes also affect existing "
                    "matching rules.",
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) {
            queue.clear();
            return;
        }
        completed = 0;
        apply.setEnabled(false);
        host.setEnabled(false);
        network.setEnabled(false);
        remove.setEnabled(false);
        next();
    }

  public:
    RulesDialog(QWidget *parent, int tcpPort, int udpPort)
        : QDialog(parent), tcp(tcpPort), udp(udpPort) {
        setWindowTitle("Tuxync · UFW firewall");
        auto layout = new QFormLayout(this);
        auto intro = new QLabel(
            QString(
                "Allow one main system on the selected interface.\nTCP %1 carries connections. UDP "
                "%2 handles discovery.\nFind the main system’s IPv4 address in its Network tab.")
                .arg(tcp)
                .arg(udp));
        layout->addRow(intro);
        for (auto nic : QNetworkInterface::allInterfaces()) {
            if (!nic.flags().testFlag(QNetworkInterface::IsRunning) ||
                nic.flags().testFlag(QNetworkInterface::IsLoopBack))
                continue;
            for (auto entry : nic.addressEntries())
                if (entry.ip().protocol() == QAbstractSocket::IPv4Protocol)
                    network.addItem(nic.name() + "   " + entry.ip().toString(), nic.name());
        }
        layout->addRow("Subsystem interface", &network);
        layout->addRow("Main system IPv4", &host);
        remove.setText("Remove matching rules instead");
        layout->addRow(&remove);
        details.setWordWrap(true);
        details.setTextFormat(Qt::PlainText);
        layout->addRow(&details);
        apply.setText("Review rules…");
        auto buttons = new QDialogButtonBox(QDialogButtonBox::Close);
        buttons->addButton(&apply, QDialogButtonBox::ActionRole);
        layout->addRow(buttons);
        connect(&apply, &QPushButton::clicked, this, [this] { submit(); });
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
        connect(&process, &QProcess::errorOccurred, this, [this](auto error) {
            if (error == QProcess::FailedToStart)
                finish("Could not start pkexec. Check the PolicyKit installation.");
        });
        connect(&process, &QProcess::finished, this, [this](int code, QProcess::ExitStatus exit) {
            if (code || exit != QProcess::NormalExit) {
                finish(QString("%1 of 2 rules completed. Authorization cancelled or UFW failed. %2")
                           .arg(completed)
                           .arg(QString::fromLocal8Bit(process.readAllStandardError().left(240))));
                return;
            }
            ++completed;
            next();
        });
        if (!QFileInfo("/usr/bin/ufw").isExecutable() ||
            !QFileInfo("/usr/bin/pkexec").isExecutable()) {
            details.setText("This feature requires UFW and PolicyKit.");
            apply.setEnabled(false);
        }
    }
    void reject() override {
        if (process.state() == QProcess::NotRunning)
            QDialog::reject();
    }
};
} // namespace
void Firewall::show(QWidget *parent, int tcp, int udp) {
    auto dialog = new RulesDialog(parent, tcp, udp);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->open();
}
