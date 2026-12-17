// SPDX-FileCopyrightText: 2026 PacmanicS
// SPDX-License-Identifier: GPL-3.0-or-later

#include "capture.h"
#include "injection.h"
#include "share.h"
static QHostAddress listenAddress() {
    return qEnvironmentVariableIsSet("TUXYNC_LOOPBACK") ? QHostAddress::LocalHost
                                                        : QHostAddress::AnyIPv4;
}
static QByteArray readFile(QString path) {
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}
Service::Service() {
    auto dir = config() + "/";
    auto state = QJsonDocument::fromJson(readFile(dir + "state.json")).object();
    const auto version = state["version"].toInt();
    if (QFile::exists(dir + "state.json") && version != 1 && version != 2)
        qFatal("Unsupported settings version");
    peers = state["peers"].toObject();
    prefs = state["prefs"].toObject();
    if (!QFile::exists(dir + "state.json"))
        prefs = Json{{"input", true}, {"files", true}, {"clipboard", true}};
    if (version == 1) {
        // A partial grant must never become consent to share additional formats.
        for (const auto *key : {"text", "html", "images", "fileClipboard"}) {
            if (!prefs.take(key).toBool() && prefs.value("clipboard").toBool())
                prefs["clipboard"] = false;
        }
    }
    auto secret = dir + "key.pem", identity = dir + "cert.pem";
    if (!QFile::exists(secret) && !QFile::exists(identity)) {
        if (QProcess::execute("openssl",
                              {"req", "-x509", "-newkey", "ec", "-pkeyopt",
                               "ec_paramgen_curve:prime256v1", "-nodes", "-days", "3650", "-subj",
                               "/CN=Tuxync", "-keyout", secret, "-out", identity}) != 0)
            qFatal("Cannot generate identity");
    }
    cert = QSslCertificate(readFile(identity));
    key = QSslKey(readFile(secret), QSsl::Ec);
    if (cert.isNull() || key.isNull() || !QSslSocket::supportsSsl())
        qFatal("Invalid identity or TLS backend");
    id = fingerprint(cert);
    sharing = new Sharing(*this);
    input.changed = [this] { QTimer::singleShot(0, this, [this] { refresh(true); }); };
    input.canDrag = [this](QString id) {
        auto l = link(id);
        return l && l->remoteDrop && sharing->directFiles(id);
    };
    input.dropped = [this](QString id, QStringList paths, QPoint point) {
        sharing->forgetSelection();
        sharing->enqueue(id, paths, true, true, point);
    };
    input.entered = [this](QString peer) { sharing->cross(peer); };
    input.send = [this](QString peer, Json j) {
        if (auto l = link(peer)) {
            if (l->expired(Link::now())) {
                l->abort();
                return;
            }
            l->inputActive(j.value("t") != "release");
            l->post(j);
        }
    };
    QLocalServer::removeServer(runtime());
    ipc.setSocketOptions(QLocalServer::UserAccessOption);
    if (!ipc.listen(runtime()))
        qFatal("Cannot open local control socket");
    connect(&ipc, &QLocalServer::newConnection, this, [this] {
        auto s = ipc.nextPendingConnection();
        s->setParent(&ipc);
        s->write(encode(status()));
        connect(s, &QLocalSocket::disconnected, s, &QObject::deleteLater);
        connect(s, &QLocalSocket::readyRead, this, [this, s] {
            while (s->canReadLine())
                command(QJsonDocument::fromJson(s->readLine()).object());
            if (s->bytesAvailable() > 1048576)
                s->abort();
        });
    });
    server.accept = [this](qintptr fd) {
        auto l = new Link;
        if (!l->setSocketDescriptor(fd) || ++attempts > 20) {
            delete l;
            return;
        }
        watch(l);
        l->startServerEncryption();
    };
    connect(&timer, &QTimer::timeout, this, [this] { tick(); });
    configure();
    timer.start(500);
    QTimer::singleShot(0, this, &Service::reconnect);
}
Service::~Service() {
    input.home();
    input.release();
    for (auto l : links)
        l->disconnect(this);
    delete sharing;
}
bool Service::permits(QString peer, QString field) {
    auto p = peers.value(peer).toObject();
    const auto control = link(peer);
    if (!control || !(control->sameVersion || (field == "files" && control->updateOnly)))
        return false;
    return !p["paused"].toBool() && prefs.value(field).toBool() && p[field].toBool();
}
Link *Service::link(QString peer, bool bulk) {
    for (auto l : links)
        if (l->id == peer && l->live && l->bulk == bulk)
            return l;
    return nullptr;
}
Array Service::displays() {
    Array list;
    for (auto s : qGuiApp->screens()) {
        auto g = s->geometry();
        auto size = input.wayland ? g.size() : g.size() * s->devicePixelRatio();
        list.append(Json{{"name", s->name()},
                         {"x", g.x()},
                         {"y", g.y()},
                         {"w", size.width()},
                         {"h", size.height()}});
    }
    return list;
}
void Service::configure() {
    previousDisplays = displays();
    input.home();
    input.release();
    for (auto l : QList(links))
        l->abort();
    server.close();
    error.clear();
    if (client()) {
        const int chosen = port() ? port() : prefs.value("lastTcp").toInt(24830);
        if (!server.listen(listenAddress(), chosen) &&
            (port() || !server.listen(listenAddress(), 0)))
            error = QString("TCP %1 unavailable. %2").arg(chosen).arg(server.errorString());
        if (!port() && server.isListening())
            prefs["lastTcp"] = server.serverPort();
    }
    discovery.configure(client(), server.isListening() ? server.serverPort() : 0,
                        prefs.value("visible").toBool(true), discoveryPort(),
                        prefs.value("lastUdp").toInt());
    if (!discoveryPort() && discovery.boundPort())
        prefs["lastUdp"] = discovery.boundPort();
    refresh(true);
}
bool Service::updateBusy() const {
    return sharing->clipboard.active() || sharing->waiting || sharing->sending() || sharing->dest ||
           !sharing->queue.isEmpty() || !sharing->findChildren<QFutureWatcherBase *>().isEmpty() ||
           sharing->batch.active() || std::any_of(links.cbegin(), links.cend(), [](const Link *l) {
               return l->hello && !l->live && !l->bulk;
           });
}
Json Service::status() {
    Json state = prefs, devices = peers, pending;
    bool available = input.available();
    state["waylandHost"] = input.wayland && !client();
    state["wayland"] = input.wayland;
    state["capturing"] = input.capture || input.injection;
    state["serviceVersion"] = TUXYNC_VERSION;
    state["launcher"] = qEnvironmentVariable("TUXYNC_APPIMAGE");
    state["updateBusy"] = updateBusy();
    state["controlling"] =
        std::any_of(links.cbegin(), links.cend(), [](const Link *l) { return l->controlling(); });
    state["switchConflict"] = input.switchConflict;
    qint64 tx = 0, rx = 0;
    for (auto l : links) {
        tx += l->sent;
        rx += l->received;
        if (!l->hello || l->bulk)
            continue;
        if (!l->live) {
            pending[l->id] =
                Json{{"address", l->peerAddress().toString()}, {"approved", l->approved}};
            continue;
        }
        auto p = devices[l->id].toObject();
        p["online"] = true;
        p["serviceVersion"] = l->version;
        p["versionMismatch"] = l->receivedCapabilities && !l->sameVersion;
        p["canSendUpdate"] = l->updateOnly && !client() && !state["launcher"].toString().isEmpty();
        p["dataConnected"] = link(l->id, true) != nullptr;
        p["remoteUpdates"] = l->remoteUpdates;
        p["remoteFiles"] = l->remoteFiles;
        QJsonArray common;
        for (const auto &format : sharing->clipboard.formats(l->id))
            if (l->clipFormats.toArray().contains(format))
                common.append(format);
        p["sharedFormats"] = common;
        p["remoteFolders"] = l->remoteFolders;
        p["directDrop"] = input.canDrag(l->id);
        p["remoteAutoCopy"] = l->remoteAutoCopy;
        p["filePaste"] = l->remotePaste && sharing->canPaste(l->id);
        p["latency"] = l->latency;
        p["ready"] = l->remoteInput && available && permits(l->id, "input");
        p["eligible"] = l->remoteInput && permits(l->id, "input");
        devices[l->id] = p;
    }
    state["tx"] = tx;
    state["rx"] = rx;
    state["peers"] = devices;
    state["id"] = id;
    state["screens"] = displays();
    state["pending"] = pending;
    state["found"] = discovery.found;
    state["interfaces"] = Array::fromStringList(discovery.interfaces);
    state["discoveryError"] = discovery.error;
    state["listening"] = server.isListening();
    state["tcpPort"] = server.isListening() ? server.serverPort() : 0;
    state["udpPort"] = discovery.boundPort();
    state["error"] = error;
    state["pasteSerial"] = sharing->pasteSerial;
    state["fileSwitch"] = input.supportsFileSwitch();
    state["backend"] = input.b         ? QString("X11 · XI2 / XTest")
                       : input.wayland ? "Wayland · " + input.captureStatus
                                       : QString("Input unavailable on this display");
    state["transfer"] = sharing->status;
    state["job"] = sharing->progress();
    state["prefs"] = prefs;
    return state;
}
void Service::refresh(bool reset) {
    if (input.injection &&
        (!client() || !permits(input.injection->peer, "input") || !link(input.injection->peer)))
        input.injection->stop();
    auto state = status();
    if (reset) {
        sharing->forgetSelection();

        if (client()) {
            for (auto l : links)
                if (l->controlling() &&
                    (!permits(l->id, "input") || !input.available() || !l->remoteInput)) {
                    l->inputActive(false);
                    input.release();
                }
        }
        input.escape = qBound(1, prefs.value("escape").toInt(12), 12);
        input.switchKey = client() ? 0 : prefs.value("switchKey").toInt();
        auto margin = qBound(0, prefs.value("margin").toInt(), 4096);
        if (input.capture && margin != input.margin)
            input.capture->stop();
        input.margin = margin;
        input.updateScreens(client() ? QList<Monitor>{} : monitors(state));
        input.resistance = qBound(1, prefs.value("resistance").toInt(2), 50);
        if (!save(config() + "/state.json",
                  encode({{"prefs", prefs}, {"peers", peers}, {"version", 2}})))
            error = "Cannot save configuration";
        for (auto l : links)
            if (l->live && !l->bulk)
                l->post({{"t", "screens"},
                         {"screens", displays()},
                         {"hostname", QHostInfo::localHostName()},
                         {"serviceVersion", TUXYNC_VERSION},
                         {"clipFormats", sharing->clipboard.formats(l->id)},
                         {"files", permits(l->id, "files")},
                         {"autoUpdate", client() && permits(l->id, "files") &&
                                            peers.value(l->id).toObject()["autoUpdate"].toBool() &&
                                            !qEnvironmentVariableIsEmpty("TUXYNC_APPIMAGE")},
                         {"filePaste", sharing->canPaste(l->id)},
                         {"autoCopy", sharing->automatic(l->id)},
                         {"folders", true},
                         {"directDrop", sharing->directFiles(l->id)},
                         {"input", input.available() && permits(l->id, "input")}});
    }
    for (auto s : ipc.findChildren<QLocalSocket *>())
        if (s->state() == QLocalSocket::ConnectedState && s->bytesToWrite() < 1048576)
            s->write(encode(state));
}
void Service::command(Json cmd) {
    auto op = cmd["op"].toString(), peer = cmd["id"].toString();
    auto p = peers.value(peer).toObject();
    if (op == "updateFailed") {
        sharing->status = "Update not installed · " + cmd["reason"].toString().left(256);
        refresh(false);
        return;
    }
    if (op == "replace") {
        if (!updateBusy()) {
            for (auto s : ipc.findChildren<QLocalSocket *>()) {
                s->write(encode({{"replacing", true}}));
                s->flush();
            }
            qGuiApp->quit();
        }
        return;
    }
    if (op == "stop") {
        qGuiApp->quit();
        return;
    }
    if (op == "capture" && input.wayland) {
        if (input.injection) {
            input.injection->stop();
            return;
        }
        if (client()) {
            input.captureStatus = "Connect an allowed main system first";
            for (auto l : links)
                if (l->live && !l->bulk && permits(l->id, "input")) {
                    input.captureStatus = "Waiting for desktop permission";
                    input.injection = new Injection(input, l->id);
                    input.injection->start();
                    break;
                }
            refresh();
            return;
        }
        if (input.capture)
            input.capture->stop();
        else if (prefs.value("input").toBool()) {
            input.captureStatus = "Waiting for desktop permission";
            input.capture = new Capture(input);
            input.capture->start();
        }
        refresh();
        return;
    }
    if (op == "home") {
        input.home();
        return;
    }
    if (op == "scan") {
        discovery.probe();
        refresh();
        return;
    }

    if (op == "add" && !client()) {
        auto addr = cmd["address"].toString().trimmed();
        if (!addr.isEmpty())
            connectPeer(addr, cmd["port"].toInt(24830));
        return;
    }
    if (op == "approve" || op == "reject") {
        for (auto l : QList(links))
            if (l->hello && l->id == peer && !l->live) {
                if (op == "reject")
                    l->abort();
                else {
                    l->approved = true;
                    l->post({{"t", "accept"}});
                    authorize(l);
                }
            }
        refresh();
        return;
    }
    if (op == "send" && !p.empty()) {
        QStringList paths;
        for (auto v : cmd["paths"].toArray())
            paths << v.toString();
        sharing->forgetSelection();
        sharing->enqueue(peer, paths, cmd["paste"].toBool(), false, {-1, -1},
                         cmd["includeHidden"].toBool());
        return;
    }
    if (op == "cancel") {
        sharing->cancel();
        return;
    }
    if (op == "prefs") {
        bool wasClient = client();
        auto changes = cmd["values"].toObject();
        for (auto key : {"port", "discoveryPort"}) {
            if (!changes.contains(key))
                continue;
            int value = changes.value(key).toInt(-1);
            if (value != 0 && (value < 1024 || value > 65535)) {
                error = "Choose Automatic or a port between 1024 and 65535.";
                refresh();
                return;
            }
        }
        if (changes.contains("switchKey") &&
            (changes.value("switchKey").toInt(-1) < 0 || changes.value("switchKey").toInt() > 12))
            return;
        if (changes.value("escape").toInt(prefs.value("escape").toInt(12)) ==
            changes.value("switchKey").toInt(prefs.value("switchKey").toInt()))
            changes["switchKey"] = 0;
        for (auto k : changes.keys())
            prefs[k] = changes[k];
        if (changes.contains("visible")) {
            discovery.visible = prefs.value("visible").toBool(true);
            discovery.probe();
        }
        if (changes.contains("port") || wasClient != client() ||
            changes.contains("discoveryPort")) {
            configure();
            return;
        }
    } else if (op == "pauseAll") {
        for (auto k : peers.keys()) {
            auto item = peers.value(k).toObject();
            item["paused"] = true;
            peers[k] = item;
        }
    } else if (!p.empty()) {
        if (op == "remove") {
            peers.remove(peer);
            reconnectAttempts.remove(peer);
        } else if (op == "device") {
            auto changes = cmd["values"].toObject();
            for (auto k :
                 {"name", "input", "clipboard", "files", "paused", "autoCopy", "autoUpdate"})
                if (changes.contains(k))
                    p[k] = changes[k];
            peers[peer] = p;
        }
    }
    for (auto l : QList(links)) {
        if (!l->live)
            continue;
        if (op == "prefs" || peer == l->id || op == "pauseAll")
            sharing->clipboard.reset(l->id);
        if (!sharing->automatic(l->id))
            sharing->cancelAutomatic(l->id);
        if (!sharing->canPaste(l->id))
            sharing->cancelPaste(l->id);
        if (!permits(l->id, "files"))
            sharing->cancel(l->id);
        if (!peers.contains(l->id) || peers.value(l->id).toObject()["paused"].toBool())
            l->abort();
    }
    refresh(true);
}
void Service::tick() {
    ++ticks;
    sharing->clipboard.expire();
    if (ticks % 16 == 0)
        discovery.probe();
    if (ticks % 2 == 0)
        attempts = 0;
    if (previousDisplays != displays()) {
        previousDisplays = displays();
        if (input.injection)
            input.injection->stop();
        input.home();
        refresh(true);
    }
    auto now = Link::now();
    for (auto l : QList(links)) {
        if (l->expired(now)) {
            if (!client() && !l->live && l->expected.isEmpty()) {
                error =
                    l->hello
                        ? "Pairing expired"
                        : QString(
                              "No response from %1 on TCP %2. Check the subsystem and firewall.")
                              .arg(l->address)
                              .arg(l->port);
            }
            l->abort();
            continue;
        }
        if (l->live && ticks % 2 == 0 && !l->controlling())
            l->probe();
    }
    if (ticks % 6 == 0)
        reconnect();
    if (ticks % 2 == 0)
        refresh();
}
void Service::reconnect() {
    if (!client()) {
        for (auto k : peers.keys()) {
            auto p = peers.value(k).toObject();
            if (p["paused"].toBool() || !p["outbound"].toBool())
                continue;
            bool bulk = link(k);
            if (bulk && !permits(k, "clipboard") && !permits(k, "files"))
                continue;
            if (std::none_of(links.begin(), links.end(), [&](Link *l) {
                    return (l->expected == k || l->id == k) && l->bulk == bulk;
                })) {
                auto address = p["address"].toString();
                int tcp = p["port"].toInt();
                if (!bulk) {
                    const auto attempt = reconnectAttempts[k]++;
                    if (attempt % 2) {
                        auto choices =
                            discovery.alternatives(p["hostname"].toString().left(80), address, tcp);
                        if (!choices.empty()) {
                            const auto endpoint = choices.at((attempt / 2) % choices.size());
                            address = endpoint.section(':', 0, 0);
                            tcp = endpoint.section(':', 1, 1).toInt();
                        }
                    }
                }
                connectPeer(address, tcp, k, bulk);
            }
        }
    }
}
