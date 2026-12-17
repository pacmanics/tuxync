// SPDX-FileCopyrightText: 2026 PacmanicS
// SPDX-License-Identifier: GPL-3.0-or-later

#include "capture.h"
#include "app.h"
#include <libei.h>

namespace {
struct Position {
    double x = 0, y = 0;
};
struct Barrier {
    int x1, y1, x2, y2;
};
QDBusArgument &operator<<(QDBusArgument &a, const Position &p) {
    a.beginStructure();
    a << p.x << p.y;
    a.endStructure();
    return a;
}
const QDBusArgument &operator>>(const QDBusArgument &a, Position &p) {
    a.beginStructure();
    a >> p.x >> p.y;
    a.endStructure();
    return a;
}
QDBusArgument &operator<<(QDBusArgument &a, const Barrier &p) {
    a.beginStructure();
    a << p.x1 << p.y1 << p.x2 << p.y2;
    a.endStructure();
    return a;
}
const QDBusArgument &operator>>(const QDBusArgument &a, Barrier &p) {
    a.beginStructure();
    a >> p.x1 >> p.y1 >> p.x2 >> p.y2;
    a.endStructure();
    return a;
}
} // namespace
Capture::Capture(Input &owner) : PortalSession(owner, "InputCapture") {
    qDBusRegisterMetaType<Position>();
    qDBusRegisterMetaType<Barrier>();
    qDBusRegisterMetaType<QList<QVariantMap>>();
}
Capture::~Capture() {
    closeSession();
    if (receiver)
        ei_unref(receiver);
}
void Capture::start() {
    if (!bus.isConnected()) {
        fail("Session bus unavailable");
        return;
    }
    const auto &screens = input.screens;
    for (int i = 0; i < screens.size(); ++i) {
        auto &local = screens[i];
        if (local.owner != "local")
            continue;
        for (int j = 0; j < screens.size(); ++j) {
            auto &remote = screens[j];
            if (!remote.online || remote.owner == "local")
                continue;
            for (bool horizontal : {false, true}) {
                auto orient = [horizontal](QRect r) {
                    return horizontal ? QRect(r.y(), r.x(), r.height(), r.width()) : r;
                };
                auto a = orient(local.area), b = orient(remote.area);
                int low = qMax(a.top(), b.top()) + input.margin,
                    high = qMin(a.bottom(), b.bottom()) - input.margin;
                if (low >= high)
                    continue;
                int x;
                if (a.right() + 1 == b.left())
                    x = b.left();
                else if (a.left() == b.right() + 1)
                    x = a.left();
                else
                    continue;
                edges.append({horizontal ? QLine(low, x, high, x) : QLine(x, low, x, high), i, j});
            }
        }
    }
    if (edges.isEmpty()) {
        fail("Connect an allowed screen at a shared edge");
        return;
    }
    auto id = begin();
    if (closed)
        return;
    if (!bus.connect(portal, path, iface, "Activated", this,
                     SLOT(activated(QDBusObjectPath, QVariantMap))) ||
        !bus.connect(portal, path, iface, "Deactivated", this,
                     SLOT(deactivated(QDBusObjectPath, QVariantMap))) ||
        !bus.connect(portal, path, iface, "ZonesChanged", this,
                     SLOT(invalidated(QDBusObjectPath, QVariantMap))) ||
        !bus.connect(portal, path, iface, "Disabled", this,
                     SLOT(invalidated(QDBusObjectPath, QVariantMap)))) {
        fail("Cannot monitor input capture");
        return;
    }
    request("CreateSession",
            {QString(), QVariantMap{{"session_handle_token", id}, {"capabilities", 3u}}},
            [this](QVariantMap result) {
                if (result["session_handle"].value<QDBusObjectPath>() != session ||
                    (result["capabilities"].toUInt() & 3) != 3) {
                    fail("Keyboard and pointer access required");
                    return;
                }
                request("GetZones", {QVariant::fromValue(session), QVariantMap{}},
                        [this](QVariantMap z) { zones(z); });
            });
}
void Capture::zones(QVariantMap results) {
    auto list = results["zones"].value<QDBusArgument>();
    if (list.currentSignature() != "a(uuii)" || !results.contains("zone_set")) {
        fail("Invalid display zones");
        return;
    }
    QList<QRect> expected;
    for (auto &screen : std::as_const(input.screens))
        if (screen.owner == "local")
            expected.append(screen.native);
    const auto &reader = list;
    reader.beginArray();
    bool valid = true;
    while (!reader.atEnd()) {
        uint w, h;
        int x, y;
        reader.beginStructure();
        reader >> w >> h >> x >> y;
        reader.endStructure();
        valid &= expected.removeOne(QRect(x, y, int(w), int(h)));
    }
    reader.endArray();
    if (!valid || !expected.isEmpty()) {
        fail("Portal and desktop geometry differ");
        return;
    }
    QList<QVariantMap> barriers;
    for (auto &edge : std::as_const(edges)) {
        auto l = edge.line;
        barriers.append(QVariantMap{
            {"barrier_id", uint(barriers.size() + 1)},
            {"position", QVariant::fromValue(Barrier{l.x1(), l.y1(), l.x2(), l.y2()})}});
    }
    request("SetPointerBarriers",
            {QVariant::fromValue(session), QVariantMap{}, QVariant::fromValue(barriers),
             results["zone_set"].toUInt()},
            [this](QVariantMap result) {
                if (!result.contains("failed_barriers") ||
                    !qdbus_cast<QList<uint>>(result["failed_barriers"]).isEmpty()) {
                    fail("Screen edge rejected");
                    return;
                }
                connectEvents();
            });
}
void Capture::connectEvents() {
    call("ConnectToEIS", {QVariant::fromValue(session), QVariantMap{}}, [this](QVariant reply) {
        auto fd = reply.value<QDBusUnixFileDescriptor>();
        receiver = ei_new_receiver(nullptr);
        if (!fd.isValid() || !receiver ||
            ei_setup_backend_fd(receiver, fd.takeFileDescriptor()) != 0) {
            fail("Input stream unavailable");
            return;
        }
        notifier = new QSocketNotifier(ei_get_fd(receiver), QSocketNotifier::Read, this);
        connect(notifier, &QSocketNotifier::activated, this, &Capture::dispatch);
        dispatch();
        if (closed)
            return;
        call("Enable", {QVariant::fromValue(session), QVariantMap{}}, [this](QVariant) {
            if (notifier->isEnabled())
                timeout.stop();
            ready = true;
            input.captureStatus = "InputCapture enabled";
            input.changed();
        });
    });
}
void Capture::invalidated(QDBusObjectPath handle, QVariantMap) {
    if (handle == session)
        fail("Capture disabled · enable again in Sharing");
}
void Capture::activated(QDBusObjectPath handle, QVariantMap options) {
    if (handle != session || closed)
        return;
    uint id = options["barrier_id"].toUInt();
    if (!ready || activation || !id || id > uint(edges.size()) ||
        !options.contains("activation_id") || !options.contains("cursor_position")) {
        fail("Unexpected capture activation");
        return;
    }
    auto edge = edges[id - 1];
    auto p = qdbus_cast<Position>(options["cursor_position"]);
    auto line = edge.line;
    motion = wheel = {};
    activation = options["activation_id"].toUInt();
    input.enterPortal(edge.local, edge.remote,
                      {int(qBound(double(line.x1()), p.x, double(line.x2()))),
                       int(qBound(double(line.y1()), p.y, double(line.y2())))});
    if (!closed && activation) {
        timeout.start(750);
        checkActivation();
        if (!notifier->isEnabled()) {
            notifier->setEnabled(true);
            dispatch();
        }
    }
}
void Capture::deactivated(QDBusObjectPath handle, QVariantMap options) {
    if (handle == session && activation && options["activation_id"].toUInt() == *activation) {
        timeout.stop();
        activation.reset();
        input.home();
    }
}
void Capture::release(QPoint point) {
    if (closed || !activation)
        return;
    QVariantMap opts{
        {"activation_id", *activation},
        {"cursor_position", QVariant::fromValue(Position{point.x() + 0.5, point.y() + 0.5})}};
    timeout.stop();
    activation.reset();
    call("Release", {QVariant::fromValue(session), opts}, [](QVariant) {});
}
