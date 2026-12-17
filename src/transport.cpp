// SPDX-FileCopyrightText: 2026 PacmanicS
// SPDX-License-Identifier: GPL-3.0-or-later

#include "share.h"
#include "update.h"
#include <time.h>

Link::Link() {
    pulse.setTimerType(Qt::PreciseTimer);
    pulse.setInterval(200);
    connect(&pulse, &QTimer::timeout, this, &Link::probe);
}
qint64 Link::now() {
    // Include time spent suspended so queued input cannot replay on resume.
    timespec t{};
    clock_gettime(CLOCK_BOOTTIME, &t);
    return qint64(t.tv_sec) * 1000 + t.tv_nsec / 1000000;
}
int Link::timeoutMs() const {
    if (!live)
        return hello ? 90000 : 6000;
    return controlling() ? 800 : 2500;
}
bool Link::expired(qint64 timestamp) const {
    if (timestamp - last >= timeoutMs())
        return true;
    return controlling() && timestamp - confirmedAt >= timeoutMs();
}
void Link::inputActive(bool active) {
    if (active == controlling())
        return;
    if (!active) {
        pulse.stop();
        return;
    }
    confirmedAt = last = now();
    awaiting = false;
    pulse.start();
    probe();
}
void Link::probe() {
    auto timestamp = now();
    if (expired(timestamp)) {
        abort();
        return;
    }
    if (awaiting && controlling())
        return;
    sentAt = timestamp;
    awaiting = true;
    post({{"t", "ping"}, {"time", ++serial}});
}
void Link::acknowledge(qint64 sequence) {
    if (!awaiting || serial != sequence)
        return;
    awaiting = false;
    confirmedAt = now();
    if (!bulk)
        latency = int(confirmedAt - sentAt);
}

void Service::connectPeer(QString address, int port, QString expected, bool bulk) {
    if (port < 1 || port > 65535)
        return;
    auto l = new Link;
    l->address = address;
    l->port = port;
    l->expected = expected;
    l->bulk = bulk;
    watch(l);
    l->connectToHostEncrypted(address, port);
}
void Service::watch(Link *l) {
    links << l;
    l->setParent(this);
    l->last = Link::now();
    l->setLocalCertificate(cert);
    l->setPrivateKey(key);
    l->setProtocol(QSsl::TlsV1_3OrLater);
    l->setPeerVerifyMode(QSslSocket::QueryPeer);
    l->setReadBufferSize(131072);
    connect(l, &QSslSocket::encrypted, this, [this, l] {
        auto remote = l->peerCertificate();
        l->id = fingerprint(remote);
        if (remote.isNull() || remote.expiryDate() < QDateTime::currentDateTimeUtc() ||
            l->id == id || (!l->expected.isEmpty() && l->expected != l->id)) {
            error = "Peer identity mismatch";
            l->abort();
            return;
        }
        l->setSocketOption(QAbstractSocket::LowDelayOption, 1);
        l->post({{"t", "hello"}, {"version", 1}, {"client", client()}, {"bulk", l->bulk}});
    });
    connect(l, &QSslSocket::readyRead, this, [this, l] {
        while (l->canReadLine()) {
            auto line = l->readLine(98305);
            l->received += line.size();
            if (!line.endsWith('\n') || !receive(l, QJsonDocument::fromJson(line).object())) {
                l->abort();
                return;
            }
        }
        if (l->bytesAvailable() >= 98304)
            l->abort();
    });
    connect(l, &QSslSocket::errorOccurred, this, [this, l](auto) {
        if (!l->live && !l->address.isEmpty())
            error = l->errorString();
        l->abort();
    });
    connect(l, &QSslSocket::stateChanged, this, [this, l](auto state) {
        if (state != QAbstractSocket::UnconnectedState || !links.removeOne(l))
            return;
        l->inputActive(false);
        l->deleteLater();
        if (l->live) {
            sharing->clipboard.reset(l->id);
            if (l->bulk)
                sharing->cancel(l->id);
            else {
                if (auto data = link(l->id, true))
                    data->abort();
                if (!client() && !l->id.isEmpty())
                    QTimer::singleShot(300, this, &Service::reconnect);
                input.updateScreens(client() ? QList<Monitor>{} : monitors(status()));
                if (client())
                    input.release();
            }
        }
        refresh();
    });
}
void Service::authorize(Link *l) {
    if (!l->approved || !l->confirmed || l->live)
        return;
    if (client() &&
        std::any_of(links.begin(), links.end(), [](Link *p) { return p->live && !p->bulk; })) {
        l->abort();
        return;
    }
    reconnectAttempts.remove(l->id);
    if (peers.contains(l->id) && !client()) {
        auto p = peers.value(l->id).toObject();
        p["address"] = l->address;
        p["port"] = l->port;
        peers[l->id] = p;
    }
    if (!peers.contains(l->id)) {
        peers[l->id] = Json{{"address", l->address},
                            {"port", l->port},
                            {"outbound", !client()},
                            {"name", l->peerAddress().toString()},
                            {"input", true}};
    }
    auto device = peers.value(l->id).toObject();
    device["ip"] = l->peerAddress().toString();
    peers[l->id] = device;
    l->live = true;
    l->last = Link::now();
    error.clear();
    refresh(true);
}
bool Service::receive(Link *l, Json m) {
    auto t = m["t"].toString();
    if (!l->isEncrypted() || l->id.isEmpty() || l->expired(Link::now()))
        return false;
    if (!l->hello) {
        if (t != "hello" || m["version"].toInt() != 1 || !m["client"].isBool() ||
            m["client"].toBool() == client())
            return false;
        if (client())
            l->bulk = m["bulk"].toBool();
        for (auto other : links)
            if (other != l && other->hello && other->id == l->id && other->bulk == l->bulk)
                return false;
        auto p = peers.value(l->id).toObject();
        if (p.value("paused").toBool() || (!p.empty() && p["outbound"].toBool() == client()))
            return false;
        if (l->bulk) {
            if (!link(l->id))
                return false;
            l->hello = l->live = true;
            return true;
        }
        if (p.empty() && client()) {
            if (!prefs.value("visible").toBool(true))
                return false;
            for (auto other : links)
                if (other != l && other->hello && !other->bulk)
                    return false;
        }
        l->hello = true;
        if (!p.empty()) {
            l->approved = true;
            l->post({{"t", "accept"}});
        }
        refresh();
        return true;
    }
    if (!l->live) {
        if (t != "accept" || l->confirmed)
            return false;
        l->confirmed = true;
        authorize(l);
        return true;
    }
    l->last = Link::now();
    if (t == "ping") {
        l->post({{"t", "pong"}, {"time", m["time"].toInteger()}});
        return true;
    }
    if (t == "pong") {
        l->acknowledge(m["time"].toInteger(-1));
        return true;
    }
    if (l->bulk)
        return sharing->receive(l, m);
    if (t == "screens") {
        auto a = m["screens"].toArray();
        if (a.isEmpty() || a.size() > 128)
            return false;
        for (auto v : a) {
            auto s = v.toObject();
            for (auto k : {"w", "h"})
                if (s[k].toInt() < 1 || s[k].toInt() > 65535)
                    return false;
            for (auto k : {"x", "y"})
                if (s[k].toInt(1000001) < -1000000 || s[k].toInt(1000001) > 1000000)
                    return false;
            if (s["name"].toString().size() > 128)
                return false;
        }
        auto p = peers.value(l->id).toObject();
        const auto version = m["serviceVersion"].toString();
        static const QRegularExpression validVersion(R"(\A[0-9][0-9A-Za-z.+-]{0,47}\z)");
        const bool first = !l->receivedCapabilities;
        if (!validVersion.match(version).hasMatch() || (!first && l->version != version))
            return false;
        l->version = version;
        l->sameVersion = version == TUXYNC_VERSION;
        l->updateOnly = !l->sameVersion && (client() ? Update::newer(version, TUXYNC_VERSION)
                                                     : Update::newer(TUXYNC_VERSION, version));
        l->receivedCapabilities = true;
        if (m.contains("clipFormats") &&
            (!m["clipFormats"].isArray() || m["clipFormats"].toArray().size() > 3))
            return false;
        if (l->clipFormats != m["clipFormats"]) {
            l->clipFormats = m["clipFormats"];
            sharing->clipboard.reset(l->id);
        }
        l->remoteFiles = m["files"];
        l->remotePaste = m["filePaste"].toBool();
        l->remoteAutoCopy = m["autoCopy"].toBool();
        l->remoteUpdates = m["autoUpdate"].toBool();
        l->remoteFolders = m["folders"].toBool();
        l->remoteDrop = m["directDrop"].toBool();
        if (!l->remoteAutoCopy || !l->remoteDrop)
            sharing->cancelAutomatic(l->id);
        bool enabled = m["input"].toBool();
        auto host = m["hostname"].toString();
        static const QRegularExpression validHost("\\A[A-Za-z0-9._-]{1,253}\\z");
        if (!validHost.match(host).hasMatch())
            host.clear();
        if (first || p["screens"].toArray() != a || enabled != l->remoteInput ||
            p["hostname"].toString() != host) {
            if (!host.isEmpty() &&
                (p["name"] == p["hostname"] || !QHostAddress(p["name"].toString()).isNull()))
                p["name"] = host;
            p["hostname"] = host;
            p["screens"] = a;
            peers[l->id] = p;
            l->remoteInput = enabled;
            refresh(true);
        }
        return true;
    }
    if (!client())
        return false;
    // The host may still be releasing a grab when permission changes locally.
    // Discard in-flight input without disrupting the independent transfer channel.
    if (!permits(l->id, "input") || !input.available())
        return t == "release" || t == "move" || t == "button" || t == "key";
    if (t == "release") {
        if (m["returnEdge"].toBool())
            sharing->cross(l->id);
        else
            sharing->forgetSelection();
    }
    if (!input.inject(m, l->id))
        return false;
    l->inputActive(t != "release");
    return true;
}
