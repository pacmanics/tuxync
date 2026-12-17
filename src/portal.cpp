// SPDX-FileCopyrightText: 2026 PacmanicS
// SPDX-License-Identifier: GPL-3.0-or-later

#include "portal.h"
#include "app.h"
namespace {
QString token() {
    return "tx" + QUuid::createUuid().toString(QUuid::Id128);
}
QString handlePath(QDBusConnection bus, QString kind, QString id) {
    return QString("/org/freedesktop/portal/desktop") + "/" + kind + "/" +
           bus.baseService().mid(1).replace('.', '_') + "/" + id;
}

} // namespace
PortalSession::PortalSession(Input &owner, QString name)
    : QObject(&owner), input(owner), iface("org.freedesktop.portal." + name) {
    // Qt 6.4 resolves signal argument types before the first portal response.
    qRegisterMetaType<QDBusObjectPath>();
    qRegisterMetaType<QVariantMap>();
    timeout.setSingleShot(true);
    connect(&timeout, &QTimer::timeout, this, [this] { fail("Portal timed out"); });
}
PortalSession::~PortalSession() {
    closeSession();
}
QString PortalSession::begin() {
    auto id = token();
    session = QDBusObjectPath(handlePath(bus, "session", id));
    timeout.start(90000);
    if (!bus.connect(portal, session.path(), "org.freedesktop.portal.Session", "Closed", this,
                     SLOT(sessionClosed()))) {
        fail("Cannot monitor desktop permission");
        return {};
    }

    return id;
}
void PortalSession::closeSession() {
    if (closed)
        return;
    closed = true;
    timeout.stop();
    if (notifier)
        notifier->setEnabled(false);
    if (!requestPath.isEmpty())
        bus.send(QDBusMessage::createMethodCall(portal, requestPath,
                                                "org.freedesktop.portal.Request", "Close"));
    if (!session.path().isEmpty())
        bus.send(QDBusMessage::createMethodCall(portal, session.path(),
                                                "org.freedesktop.portal.Session", "Close"));
}
void PortalSession::stop() {
    fail("Portal stopped");
}
void PortalSession::fail(QString reason) {
    if (closed)
        return;
    input.release();
    closeSession();
    input.home();
    input.injection = nullptr;
    input.capture = nullptr;
    input.captureStatus = reason;
    deleteLater();
    input.changed();
}
void PortalSession::call(QString method, QVariantList args, std::function<void(QVariant)> done) {
    auto msg = QDBusMessage::createMethodCall(portal, path, iface, method);
    msg.setArguments(args);
    auto w = new QDBusPendingCallWatcher(bus.asyncCall(msg, 5000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w, done, method] {
        w->deleteLater();
        if (closed)
            return;
        if (w->isError()) {
            fail(iface.section('.', -1) + " unavailable · " + method);
            return;
        }
        done(w->reply().arguments().value(0));
    });
}
void PortalSession::request(QString method, QVariantList args, Response done, int optionsIndex) {
    auto id = token();
    requestPath = handlePath(bus, "request", id);
    auto opts = args[optionsIndex].toMap();
    opts["handle_token"] = id;
    args[optionsIndex] = opts;
    pending = done;
    if (!bus.connect(portal, requestPath, "org.freedesktop.portal.Request", "Response", this,
                     SLOT(response(uint, QVariantMap)))) {
        fail("Session bus unavailable");
        return;
    }
    auto expected = requestPath;
    call(method, args, [this, expected](QVariant result) {
        if (result.value<QDBusObjectPath>().path() != expected)
            fail("Unexpected portal reply");
    });
}
void PortalSession::response(uint code, QVariantMap results) {
    if (closed || !pending)
        return;
    bus.disconnect(portal, requestPath, "org.freedesktop.portal.Request", "Response", this,
                   SLOT(response(uint, QVariantMap)));
    requestPath.clear();
    auto done = std::exchange(pending, {});
    if (code) {
        fail("Access declined or unavailable");
        return;
    }
    done(results);
}
void PortalSession::sessionClosed() {
    fail("Desktop permission ended");
}
