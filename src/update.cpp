// SPDX-FileCopyrightText: 2026 PacmanicS
// SPDX-License-Identifier: GPL-3.0-or-later

#include "update.h"
#include "app.h"
#include <fcntl.h>
#include <unistd.h>

namespace {
QByteArray readFile(const QString &path) {
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray{};
}
Json snapshot(QLocalSocket &socket) {
    socket.connectToServer(runtime());
    if (!socket.waitForConnected(500))
        return {};
    QDeadlineTimer limit(1200);
    while (!socket.canReadLine()) {
        if (limit.hasExpired() || socket.bytesAvailable() > 4194304 ||
            !socket.waitForReadyRead(int(limit.remainingTime())))
            return {};
    }
    return QJsonDocument::fromJson(socket.readLine()).object();
}
bool image(QFile &f) {
    QFileInfo info(f);
    return info.isAbsolute() && info.isFile() && !info.isSymLink() && info.ownerId() == getuid() &&
           !(info.permissions() & (QFile::WriteGroup | QFile::WriteOther)) &&
           f.open(QIODevice::ReadOnly) && f.peek(11).mid(8, 3) == QByteArray("AI\002", 3);
}
bool validConfig(const QString &id) {
    const QString dir = config() + "/";
    auto state = QJsonDocument::fromJson(readFile(dir + "state.json")).object();
    QSslCertificate cert(readFile(dir + "cert.pem"));
    QSslKey key(readFile(dir + "key.pem"), QSsl::Ec);
    const int version = state["version"].toInt();
    return (version == 1 || version == 2) && !cert.isNull() && !key.isNull() &&
           QSslSocket::supportsSsl() && fingerprint(cert) == id;
}
} // namespace
bool Update::newer(QString candidate, QString running) {
    static const QRegularExpression format(
        R"(\A(\d{1,8}\.\d{1,8}\.\d{1,8})(?:-[A-Za-z]+\.(\d{1,8}))?\z)");
    auto a = format.match(candidate), b = format.match(running);
    if (!a.hasMatch() || !b.hasMatch())
        return false;
    auto first = QVersionNumber::fromString(a.captured(1)),
         second = QVersionNumber::fromString(b.captured(1));
    if (!a.captured(2).isEmpty())
        return false;
    if (first != second)
        return first > second;
    return !b.captured(2).isEmpty();
}
bool Update::busy(const Json &state) {
    if (state.contains("updateBusy"))
        return state["updateBusy"].toBool(true);
    auto text = state["transfer"].toString();
    return !state["job"].toObject().isEmpty() || !state["pending"].toObject().isEmpty() ||
           text.startsWith("Preparing") || text.startsWith("Sending") ||
           text.startsWith("Receiving");
}
bool Update::takeOver(const QString &id, const QString &version) {
    if (!qEnvironmentVariableIsSet("TUXYNC_APPIMAGE") || !newer(TUXYNC_VERSION, version) ||
        !validConfig(id))
        return false;
    QLocalSocket old;
    auto state = snapshot(old);
    if (state["id"] != id || state["serviceVersion"] != version || busy(state))
        return false;
    const auto path = state["launcher"].toString();
    if (path.isEmpty() || path != qEnvironmentVariable("TUXYNC_APPIMAGE"))
        return false;
    old.write(encode({{"op", "replace"}}));
    if (old.bytesToWrite() && !old.waitForBytesWritten(1000))
        return false;
    return old.state() == QLocalSocket::UnconnectedState || old.waitForDisconnected(2000);
}
namespace Update {
bool authorized(const Json &state, const QString &peer, const QString &version) {
    auto device = state["peers"].toObject()[peer].toObject();
    return state["client"].toBool() && state["files"].toBool() &&
           !state["launcher"].toString().isEmpty() && !state["controlling"].toBool() &&
           device["online"].toBool() && !device["paused"].toBool() && device["files"].toBool() &&
           device["remoteFiles"].toBool() && device["autoUpdate"].toBool() &&
           device["serviceVersion"] == version &&
           newer(version, state["serviceVersion"].toString());
}

static QString replace(QString source, QString target, QString id, QString version,
                       QString expected, Release verified = {}, QString peer = {}) {
    QLockFile guard(runtime() + ".update");
    if (!guard.tryLock())
        return "Another update is already running.";
    QLocalSocket before;
    auto state = snapshot(before);
    if (state["id"] != id || state["serviceVersion"] != version || !newer(expected, version) ||
        !validConfig(id))
        return "The service or its configuration changed. Reopen Tuxync.";
    if (busy(state))
        return "Finish pairing and transfers before updating.";
    auto original = state["launcher"].toString();
    if (original.isEmpty() || original != target)
        return "The installed AppImage path changed.";
    QFile from(source), installed(target);
    if (!image(from) || !image(installed) || !target.endsWith(".AppImage", Qt::CaseInsensitive))
        return "Use a personal, non-shared AppImage file. Check file permissions.";
    const bool copy = source != target;
    if (!verified.digest.isEmpty() && (!copy || from.size() != verified.size))
        return "Unexpected AppImage size.";
    QString temporary;
    auto cleanup = qScopeGuard([&] {
        if (!temporary.isEmpty())
            QFile::remove(temporary);
    });
    auto swapFiles = [&] {
        return renameat2(AT_FDCWD, QFile::encodeName(temporary).constData(), AT_FDCWD,
                         QFile::encodeName(target).constData(), RENAME_EXCHANGE) == 0;
    };
    if (copy) {
        QTemporaryFile staging(QFileInfo(target).absolutePath() + "/.tuxync-update-XXXXXX");
        if (!staging.open())
            return "Cannot write to the installed AppImage folder.";
        QCryptographicHash hash(QCryptographicHash::Sha256);
        QByteArray buffer(256 * 1024, Qt::Uninitialized);
        for (;;) {
            auto n = from.read(buffer.data(), buffer.size());
            if (n < 0 || staging.write(buffer.constData(), n) != n)
                return "Could not copy the AppImage.";
            if (!n)
                break;
            hash.addData(QByteArrayView(buffer.constData(), n));
        }
        QCryptographicHash check(QCryptographicHash::Sha256);
        if (!staging.flush() || !staging.seek(0) || !check.addData(&staging) ||
            hash.result() != check.result() ||
            (!verified.digest.isEmpty() && check.result() != verified.digest) ||
            !staging.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner) ||
            fsync(staging.handle()))
            return "AppImage verification failed.";
        temporary = staging.fileName();
        staging.setAutoRemove(false);
        staging.close();
        if (!peer.isEmpty()) {
            QLocalSocket latest;
            auto current = snapshot(latest);
            if (current["id"] != id || current["launcher"] != target ||
                current["serviceVersion"] != version || busy(current) ||
                !authorized(current, peer, expected))
                return "Connection, activity or permissions changed.";
        }
        if (!swapFiles())
            return "Cannot safely replace the installed AppImage on this filesystem.";
    }
    if (QProcess::startDetached(target, {"--replace-service", id, version})) {
        QDeadlineTimer deadline(8500);
        while (!deadline.hasExpired()) {
            QThread::msleep(60);
            QLocalSocket current;
            auto next = snapshot(current);
            if (next["id"] == id && next["serviceVersion"] == expected) {
                return {};
            }
        }
    }
    if (copy && !swapFiles()) {
        cleanup.dismiss();
        return "Update failed. Previous AppImage saved at " + temporary;
    }
    QLocalSocket check;
    if (snapshot(check).isEmpty())
        QProcess::startDetached(target, {"--service"});
    return "Could not start the new service. Check transfers and retry.";
}

QString install(QString source, QString target, QString id, QString version) {
    return replace(source, target, id, version, TUXYNC_VERSION);
}

Release release(const Json &metadata) {
    const auto tag = metadata["tag_name"].toString();
    static const QRegularExpression stable(R"(\Av[0-9]{1,8}\.[0-9]{1,8}\.[0-9]{1,8}\z)");
    if (metadata["draft"].toBool(true) || metadata["prerelease"].toBool(true) ||
        !stable.match(tag).hasMatch())
        return {};
    const auto version = tag.mid(1);
    const auto name = "Tuxync-" + version + "-x86_64.AppImage";
    const auto url = "https://github.com/pacmanics/tuxync/releases/download/" + tag + "/" + name;
    for (auto item : metadata["assets"].toArray()) {
        auto asset = item.toObject();
        auto size = asset["size"].toInteger();
        auto digest = asset["digest"].toString();
        static const QRegularExpression sha(R"(\Asha256:[0-9a-f]{64}\z)");
        if (asset["name"] == name && asset["browser_download_url"] == url &&
            asset["state"] == "uploaded" && size > 11 && size <= 256 * 1024 * 1024 &&
            sha.match(digest).hasMatch())
            return {version, QUrl(url), QByteArray::fromHex(digest.mid(7).toLatin1()), size};
    }
    return {};
}

// Run only in the update worker. Never send credentials or follow arbitrary redirects.
static bool fetch(QNetworkAccessManager &network, QUrl url, QIODevice &output, qint64 limit) {
    QDeadlineTimer deadline(120000);
    for (int i = 0; i < 4 && !deadline.hasExpired(); ++i) {
        QNetworkRequest request(url);
        request.setHeader(QNetworkRequest::UserAgentHeader, "Tuxync");
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                             QNetworkRequest::ManualRedirectPolicy);
        auto reply = network.get(request);
        reply->setReadBufferSize(262144);
        QEventLoop loop;
        QTimer timer;
        timer.setSingleShot(true);
        QObject::connect(&timer, &QTimer::timeout, reply, &QNetworkReply::abort);
        QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
        bool valid = true;
        auto consume = [&] {
            auto bytes = reply->readAll();
            if (reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() != 200)
                return;
            if (bytes.size() > limit || output.write(bytes) != bytes.size()) {
                valid = false;
                if (!reply->isFinished())
                    reply->abort();
            }
            limit -= bytes.size();
        };
        QObject::connect(reply, &QIODevice::readyRead, &loop, consume);
        timer.start(int(deadline.remainingTime()));
        if (!reply->isFinished())
            loop.exec();
        if (!valid || reply->error() != QNetworkReply::NoError)
            return false;
        consume();
        if (reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 200)
            return valid;
        url = reply->attribute(QNetworkRequest::RedirectionTargetAttribute).toUrl();
        if (url.scheme() != "https" || url.host() != "release-assets.githubusercontent.com" ||
            !url.userInfo().isEmpty() || url.port(443) != 443)
            return false;
    }
    return false;
}

static Release latest(QNetworkAccessManager &network) {
    QBuffer metadata;
    metadata.open(QIODevice::WriteOnly);
    if (!fetch(network, QUrl("https://api.github.com/repos/pacmanics/tuxync/releases/latest"),
               metadata, 1048576))
        return {};
    return release(QJsonDocument::fromJson(metadata.data()).object());
}

int apply(QString source, QString peer, QString version) {
    if (QFileInfo(source).absolutePath() != config() ||
        !QRegularExpression(R"(\A[.]incoming-update-[A-Za-z0-9]{6}\z)")
             .match(QFileInfo(source).fileName())
             .hasMatch())
        return 1;
    auto cleanup = qScopeGuard([&] { QFile::remove(source); });
    QLocalSocket connection;
    const auto state = snapshot(connection);
    const auto target = qEnvironmentVariable("TUXYNC_APPIMAGE");
    if (state["launcher"] != target || state["serviceVersion"] != TUXYNC_VERSION ||
        !authorized(state, peer, version))
        return 1;
    const bool reopen = QFileInfo::exists(runtime() + ".ui-" + TUXYNC_VERSION + ".lock");
    QNetworkAccessManager network;
    const auto candidate = latest(network);
    QString error = "Cannot match this version to the latest stable GitHub release.";
    if (candidate.version == version)
        error = replace(source, target, state["id"].toString(), TUXYNC_VERSION, version, candidate,
                        peer);
    if (error.isEmpty()) {
        if (reopen)
            QProcess::startDetached(target, {});
        return 0;
    }
    connection.write(encode({{"op", "updateFailed"}, {"reason", error}}));
    connection.waitForBytesWritten(1000);
    return 1;
}

QString check(QString target, QString id) {
    QNetworkAccessManager network;
    auto candidate = latest(network);
    if (candidate.version.isEmpty())
        return "Cannot verify the latest GitHub release. Check your connection and try again.";
    if (!newer(candidate.version, TUXYNC_VERSION))
        return "Tuxync is up to date.";
    QTemporaryFile file(QFileInfo(target).absolutePath() + "/.tuxync-download-XXXXXX");
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!file.open() || !fetch(network, candidate.url, file, candidate.size) ||
        file.size() != candidate.size || !file.flush() || !file.seek(0) || !hash.addData(&file) ||
        hash.result() != candidate.digest)
        return "Download or verification failed. The installed AppImage has not changed.";
    file.close();
    return replace(file.fileName(), target, id, TUXYNC_VERSION, candidate.version, candidate);
}
} // namespace Update
