// SPDX-FileCopyrightText: 2026 PacmanicS
// SPDX-License-Identifier: GPL-3.0-or-later

#include "discovery.h"

namespace {
constexpr quint16 discoveryPort = 24831;
constexpr auto query = "Tuxync/1?";
constexpr auto prefix = "Tuxync/1 ";
constexpr qint64 expiry = 20000;

struct Route {
    uint index;
    QString name;
    QHostAddress local;
    QHostAddress broadcast;
    int prefixLength;
};

QList<Route> routes() {
    if (qEnvironmentVariableIsSet("TUXYNC_LOOPBACK"))
        return {{0, "Loopback", QHostAddress::LocalHost, QHostAddress("127.255.255.255"), 8}};
    QList<Route> result;
    for (const auto &nic : QNetworkInterface::allInterfaces()) {
        const auto flags = nic.flags();
        if (!flags.testFlag(QNetworkInterface::IsUp) ||
            !flags.testFlag(QNetworkInterface::IsRunning) ||
            !flags.testFlag(QNetworkInterface::CanBroadcast) ||
            flags.testFlag(QNetworkInterface::IsLoopBack))
            continue;
        for (const auto &entry : nic.addressEntries()) {
            if (entry.ip().protocol() != QAbstractSocket::IPv4Protocol ||
                entry.broadcast().isNull() || entry.prefixLength() < 1 ||
                entry.prefixLength() > 30 || entry.ip().isLoopback())
                continue;
            result.append({uint(nic.index()), nic.humanReadableName(), entry.ip(),
                           entry.broadcast(), entry.prefixLength()});
        }
    }
    return result;
}
} // namespace

Discovery::Discovery() {
    clock.start();
    connect(&socket, &QUdpSocket::readyRead, this, [this] { receive(socket); });
}
void Discovery::configure(bool client, int port, bool advertise, quint16 requested,
                          quint16 previous) {
    socket.close();
    requestedPort = requested;
    previousPort = previous;
    found = {};
    seen.clear();
    subsystem = client;
    listenPort = port;
    visible = advertise;
    probe();
}
QByteArray Discovery::advertisement() const {
    return QByteArray(prefix) + QByteArray::number(listenPort) + " " +
           QHostInfo::localHostName().toUtf8().left(80);
}
void Discovery::probe() {
    interfaces.clear();
    error.clear();
    const auto now = clock.elapsed();
    for (auto it = seen.begin(); it != seen.end();) {
        if (now - it.value() >= expiry) {
            found.remove(it.key());
            it = seen.erase(it);
        } else
            ++it;
    }
    const auto testPort = qEnvironmentVariable("TUXYNC_LOOPBACK").toUShort();
    const auto destination =
        requestedPort ? requestedPort : (testPort >= 1024 ? testPort : discoveryPort);
    if (socket.state() != QAbstractSocket::BoundState) {
        auto bind = [this](quint16 port) {
            socket.close();
            return socket.bind(QHostAddress::AnyIPv4, port, QUdpSocket::DontShareAddress);
        };
        // A subsystem using a fallback port still announces to the common discovery port.
        bool bound = bind(destination);
        if (!bound && !requestedPort && previousPort >= 1024 && previousPort != destination)
            bound = bind(previousPort);
        if (!bound && !requestedPort)
            bound = bind(0);
        if (!bound) {
            error = QString("UDP %1 unavailable. %2").arg(destination).arg(socket.errorString());
        }
    }
    const auto payload = subsystem ? advertisement() : QByteArray(query);
    for (const auto &route : routes()) {
        interfaces << route.name + "  " + route.local.toString();
        if (!boundPort() || (subsystem && (!visible || !listenPort)))
            continue;
        // Two interfaces can have the same subnet. Pin both source and outgoing link.
        QNetworkDatagram packet(payload, route.broadcast, destination);
        packet.setInterfaceIndex(route.index);
        packet.setSender(route.local);
        if (socket.writeDatagram(packet) < 0)
            error = route.name + " · " + socket.errorString();
    }
    if (interfaces.isEmpty())
        error = "No active IPv4 broadcast interface";
}
void Discovery::receive(QUdpSocket &source) {
    while (source.hasPendingDatagrams()) {
        auto d = source.receiveDatagram(257);
        if (d.data().size() > 256 ||
            d.senderAddress().isLoopback() != qEnvironmentVariableIsSet("TUXYNC_LOOPBACK"))
            continue;
        if (subsystem) {
            if (!visible || !listenPort || d.data() != query)
                continue;
            if (clock.elapsed() - replyWindow >= 1000) {
                replies = 0;
                replyWindow = clock.elapsed();
            }
            if (++replies > 20)
                continue;
            QNetworkDatagram response(advertisement(), d.senderAddress(), d.senderPort());
            response.setInterfaceIndex(d.interfaceIndex());
            source.writeDatagram(response);
            continue;
        }
        if (!d.data().startsWith(prefix))
            continue;
        auto fields = d.data().mid(qstrlen(prefix)).split(' ');
        auto port = fields.first().toUShort();
        if (!port)
            continue;
        auto endpoint = d.senderAddress().toString() + ":" + QString::number(port);
        if (!seen.contains(endpoint) && seen.size() >= 256)
            continue;
        seen.insert(endpoint, clock.elapsed());
        found[endpoint] = QString::fromUtf8(fields.value(1).left(80)).simplified();
    }
}

// Discovery supplies candidates only. The control socket still pins the full certificate.
QStringList Discovery::alternatives(const QString &hostname, const QString &savedAddress,
                                    int savedPort) const {
    QStringList result;
    if (hostname.isEmpty() || found.isEmpty())
        return result;
    const auto local = routes();
    const auto saved = QHostAddress(savedAddress);
    for (auto it = found.begin(); it != found.end(); ++it) {
        if (it.value().toString() != hostname || clock.elapsed() - seen.value(it.key()) >= expiry)
            continue;
        const auto address = QHostAddress(it.key().section(':', 0, 0));
        const auto port = it.key().section(':', 1, 1).toInt();
        if (port < 1024 || (address == saved && port == savedPort) || address.isMulticast() ||
            address.protocol() != QAbstractSocket::IPv4Protocol || address.isNull())
            continue;
        for (const auto &route : local) {
            if (address.isInSubnet(route.local, route.prefixLength) && address != route.broadcast &&
                (address.isLoopback() || address != route.local)) {
                result << it.key();
                break;
            }
        }
    }
    return result;
}
