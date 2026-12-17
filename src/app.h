// SPDX-FileCopyrightText: 2026 PacmanicS
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include "discovery.h"
#include "layout.h"
#include "motion.h"
class Capture;
class Injection;
#include <QtConcurrent>
#include <QtNetwork>
#include <QtWidgets>
inline QByteArray encode(Json j) {
    return QJsonDocument(j).toJson(QJsonDocument::Compact) + '\n';
}
inline QString runtime() {
    return QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation) + "/tuxync.sock";
}
inline QString config() {
    return QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + "/tuxync";
}
inline QString fingerprint(QSslCertificate cert) {
    return QString::fromLatin1(cert.digest(QCryptographicHash::Sha256).toHex());
}
inline bool save(QString path, QByteArray bytes) {
    QSaveFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size() && f.commit();
}
struct Input : QObject {
    struct Backend;
    Backend *b = nullptr;
    Injection *injection = nullptr;
    bool available() const;
    Capture *capture = nullptr;
    bool wayland = false;
    QString captureStatus = "Enable input in Sharing";
    std::function<void()> changed;
    PointerScale scale;
    QPoint portalReturn;
    void enterPortal(int local, int remote, QPoint p);
    void portalButton(int code, bool down);
    QList<Monitor> screens;
    int active = -1, pressure = 0, resistance = 2, margin = 0, escape = 12;
    QPoint cursor;
    QSet<int> held, modifiers;
    std::function<void(QString, Json)> send;
    std::function<void(QString)> entered;
    std::function<bool(QString)> canDrag;
    std::function<void(QString, QStringList, QPoint)> dropped;
    unsigned long fileManagerOwner(bool drag = false) const;
    void dragMotion();
    void endDrag(bool drop);
    bool supportsFileSwitch() const;
    bool recentRemoteCopy() const;
    Input();
    ~Input();
    void events();
    void tryCross(bool retry);
    bool grab(int next, bool retry);
    void cycleComputer();
    void bindSwitch();
    int switchKey = 0;
    bool switchConflict = false;
    void updateScreens(QList<Monitor> next);
    void move(QPoint delta);
    void home(bool center = true, QPoint drop = {-1, -1});
    void release();
    bool inject(Json msg, const QString &peer);
};
struct Link : QSslSocket {
    QString id, address, expected, version;
    int port = 0;
    bool bulk = false, hello = false, approved = false, confirmed = false, live = false,
         remoteInput = false, remotePaste = false, remoteAutoCopy = false, remoteDrop = false,
         remoteUpdates = false, remoteFolders = false, receivedCapabilities = false,
         sameVersion = false, updateOnly = false;
    QJsonValue remoteFiles, clipFormats;
    quint64 sent = 0, received = 0;
    qint64 last = 0;
    int timeoutMs() const;
    static qint64 now();
    bool expired(qint64 timestamp) const;
    void inputActive(bool active);
    void probe();
    void acknowledge(qint64 sequence);
    bool controlling() const { return pulse.isActive(); }
    Link();

  private:
    QTimer pulse;
    qint64 serial = 0, sentAt = 0, confirmedAt = 0;
    bool awaiting = false;

  public:
    int latency = -1;
    void post(Json j) {
        if (isEncrypted()) {
            if (bytesToWrite() > 512 * 1024)
                abort();
            else {
                auto data = encode(j);
                sent += data.size();
                write(data);
            }
        }
    }
};
struct Listener : QTcpServer {
    std::function<void(qintptr)> accept;
    void incomingConnection(qintptr fd) override { accept(fd); }
};
struct Sharing;
struct Service : QObject {
    Json prefs, peers;
    Array previousDisplays;
    QString id, error;
    QSslCertificate cert;
    QSslKey key;
    QLocalServer ipc;
    Listener server;
    Discovery discovery;
    QList<Link *> links;
    QHash<QString, quint64> reconnectAttempts;
    Input input;
    Sharing *sharing;
    QTimer timer;
    int attempts = 0, ticks = 0;
    bool client() const { return prefs["client"].toBool(); }
    int port() const { return prefs["port"].toInt(); }
    int discoveryPort() const { return prefs["discoveryPort"].toInt(); }
    Service();
    ~Service();
    void configure();
    void connectPeer(QString address, int port, QString expected = {}, bool bulk = false);
    void watch(Link *l);
    bool receive(Link *l, Json m);
    void authorize(Link *l);
    void command(Json cmd);
    void refresh(bool reset = false);
    void tick();
    void reconnect();
    bool updateBusy() const;
    Array displays();
    Json status();
    Link *link(QString peer, bool bulk = false);
    bool permits(QString peer, QString field);
};
int gui();
