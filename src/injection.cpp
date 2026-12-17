// SPDX-FileCopyrightText: 2026 PacmanicS
// SPDX-License-Identifier: GPL-3.0-or-later

#include "injection.h"
#include "app.h"
#include <linux/input-event-codes.h>

Injection::Injection(Input &owner, QString id) : PortalSession(owner, "RemoteDesktop"), peer(id) {
}
Injection::~Injection() {
    closeSession();
    if (sender)
        ei_unref(sender);
}
void Injection::start() {
    if (!bus.isConnected()) {
        fail("Session bus unavailable");
        return;
    }
    auto id = begin();
    if (closed)
        return;
    request(
        "CreateSession", {QVariantMap{{"session_handle_token", id}}},
        [this](QVariantMap result) {
            auto handle = result["session_handle"];
            if (handle.toString() != session.path() && handle.value<QDBusObjectPath>() != session) {
                fail("Unexpected desktop session");
                return;
            }
            request("SelectDevices", {QVariant::fromValue(session), QVariantMap{{"types", 3u}}},
                    [this](QVariantMap) {
                        request(
                            "Start", {QVariant::fromValue(session), QString(), QVariantMap{}},
                            [this](QVariantMap options) {
                                if ((options["devices"].toUInt() & 3) != 3) {
                                    fail("Keyboard and pointer access required");
                                    return;
                                }
                                call("ConnectToEIS", {QVariant::fromValue(session), QVariantMap{}},
                                     [this](QVariant fd) { openStream(fd); });
                            },
                            2);
                    });
        },
        0);
}
void Injection::openStream(QVariant reply) {
    auto fd = reply.value<QDBusUnixFileDescriptor>();
    sender = ei_new_sender(nullptr);
    if (!sender || !fd.isValid() || ei_setup_backend_fd(sender, fd.takeFileDescriptor())) {
        fail("Input stream unavailable");
        return;
    }
    input.captureStatus = "Waiting for mapped pointer and keyboard";
    timeout.start(5000);
    notifier = new QSocketNotifier(ei_get_fd(sender), QSocketNotifier::Read, this);
    connect(notifier, &QSocketNotifier::activated, this, &Injection::dispatch);
    dispatch();
}
ei_device *Injection::device(ei_device_capability cap) const {
    for (auto d : devices)
        if (ei_device_has_capability(d, cap))
            return d;
    return nullptr;
}
ei_device *Injection::pointer(QPoint p) const {
    for (auto screen : qGuiApp->screens()) {
        auto g = screen->geometry();
        if (!g.contains(p))
            continue;
        for (auto d : devices) {
            if (!ei_device_has_capability(d, EI_DEVICE_CAP_POINTER_ABSOLUTE))
                continue;
            for (size_t i = 0; auto region = ei_device_get_region(d, i); ++i) {
                QRect area(int(ei_region_get_x(region)), int(ei_region_get_y(region)),
                           int(ei_region_get_width(region)), int(ei_region_get_height(region)));
                if (area.contains(g))
                    return d;
            }
        }
    }
    return nullptr;
}
void Injection::updateReady() {
    if (ready || !device(EI_DEVICE_CAP_KEYBOARD) || !device(EI_DEVICE_CAP_BUTTON))
        return;
    for (auto screen : qGuiApp->screens())
        if (!pointer(screen->geometry().center()))
            return;
    timeout.stop();
    ready = true;
    input.captureStatus = "RemoteDesktop enabled";
    input.changed();
}
void Injection::dispatch() {
    if (closed)
        return;
    ei_dispatch(sender);
    while (!closed) {
        auto ev = ei_get_event(sender);
        if (!ev)
            break;
        auto type = ei_event_get_type(ev);
        if (type == EI_EVENT_DISCONNECT || type == EI_EVENT_SEAT_REMOVED) {
            devices.clear();
            pressed.clear();
            running.clear();
            fail("Input stream ended");
        } else if (type == EI_EVENT_SEAT_ADDED) {
            ei_seat_bind_capabilities(ei_event_get_seat(ev), EI_DEVICE_CAP_KEYBOARD,
                                      EI_DEVICE_CAP_POINTER_ABSOLUTE, EI_DEVICE_CAP_BUTTON,
                                      EI_DEVICE_CAP_SCROLL, nullptr);
        } else if (type == EI_EVENT_DEVICE_RESUMED) {
            devices.append(ei_event_get_device(ev));
            updateReady();
        } else if (type == EI_EVENT_DEVICE_PAUSED || type == EI_EVENT_DEVICE_REMOVED) {
            auto d = ei_event_get_device(ev);
            if (devices.removeOne(d) && ready) {
                running.remove(d);
                pressed.removeIf([d](auto it) { return it.value() == d; });
                fail("Input device unavailable");
            }
        }
        ei_event_unref(ev);
    }
}
void Injection::startDevice(ei_device *d) {
    if (!running.contains(d)) {
        ei_device_start_emulating(d, ++sequence);
        running.insert(d);
    }
}
void Injection::up(int code, ei_device *d) {
    if (code >= 256)
        ei_device_button_button(d, code - 256, false);
    else
        ei_device_keyboard_key(d, code, false);
    ei_device_frame(d, ei_now(sender));
}
void Injection::release() {
    for (auto it = pressed.cbegin(); it != pressed.cend(); ++it)
        up(it.key(), it.value());
    pressed.clear();
    for (auto d : std::as_const(running))
        ei_device_stop_emulating(d);
    running.clear();
}
bool Injection::inject(const QJsonObject &m) {
    if (!ready || closed)
        return false;
    auto type = m["t"].toString();
    if (type == "release") {
        release();
        return true;
    }
    if (type == "move") {
        if (!m["x"].isDouble() || !m["y"].isDouble())
            return false;
        QPoint pos(m["x"].toInt(INT_MIN), m["y"].toInt(INT_MIN));
        auto d = pointer(pos);
        if (!d)
            return false;
        startDevice(d);
        ei_device_pointer_motion_absolute(d, pos.x() + 0.5, pos.y() + 0.5);
        ei_device_frame(d, ei_now(sender));
        return true;
    }
    if (!m["down"].isBool())
        return false;
    auto down = m["down"].toBool();
    int k = m["code"].toInt();
    if (type == "button" && k >= 4 && k <= 7) {
        auto d = device(EI_DEVICE_CAP_SCROLL);
        if (!d || !down)
            return true;
        startDevice(d);
        ei_device_scroll_discrete(d,
                                  k == 6   ? -120
                                  : k == 7 ? 120
                                           : 0,
                                  k == 4   ? -120
                                  : k == 5 ? 120
                                           : 0);
        ei_device_frame(d, ei_now(sender));
        return true;
    }
    int code;
    if (type == "key" && k >= 8 && k <= 255)
        code = k - 8;
    else if (type == "button" && k >= 1 && k <= 32) {
        if (k > 12)
            return true;
        code = 256 + (k == 1   ? BTN_LEFT
                      : k == 2 ? BTN_MIDDLE
                      : k == 3 ? BTN_RIGHT
                               : BTN_SIDE + k - 8);
    } else
        return false;
    if (!down) {
        if (auto d = pressed.take(code))
            up(code, d);
        return true;
    }
    if (pressed.contains(code))
        return true;
    auto d = device(code >= 256 ? EI_DEVICE_CAP_BUTTON : EI_DEVICE_CAP_KEYBOARD);
    if (!d)
        return false;
    startDevice(d);
    pressed[code] = d;
    if (code >= 256)
        ei_device_button_button(d, code - 256, true);
    else
        ei_device_keyboard_key(d, code, true);
    ei_device_frame(d, ei_now(sender));
    return true;
}
