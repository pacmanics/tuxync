// SPDX-FileCopyrightText: 2026 PacmanicS
// SPDX-License-Identifier: GPL-3.0-or-later

#include "desktopdrop.h"
#include "drag.h"
#include <xcb/xcb.h>

namespace {
template <class T> auto reply(T *value) {
    return std::unique_ptr<T, decltype(&free)>(value, &free);
}
} // namespace

struct DesktopDrop::Session {
    xcb_connection_t *c = nullptr;
    xcb_window_t root = 0, target = 0, source = 0;
    xcb_atom_t selection, uri, copy, enter, position, status, drop, finished, aware, targets, leave;
    QPoint point;
    QByteArray payload;
    std::unique_ptr<QSocketNotifier> notifier;
    bool sent = false;
    int attempts = 0;
    uint32_t timestamp = 0, version = 5;
    void hover() {
        ++attempts;
        message(position, 0, (uint32_t(point.x()) << 16) | uint16_t(point.y()), timestamp, copy);
    }
    xcb_atom_t atom(const char *name) {
        auto result =
            reply(xcb_intern_atom_reply(c, xcb_intern_atom(c, 0, strlen(name), name), nullptr));
        return result ? result->atom : 0;
    }
    xcb_window_t windowAt() {
        xcb_window_t window = root;
        for (int i = 0; i < 32; ++i) {
            auto pos = reply(xcb_translate_coordinates_reply(
                c, xcb_translate_coordinates(c, root, window, point.x(), point.y()), nullptr));
            if (!pos || !pos->child)
                return 0;
            window = pos->child;
            auto prop = reply(xcb_get_property_reply(
                c, xcb_get_property(c, 0, window, aware, XCB_ATOM_ATOM, 0, 1), nullptr));
            if (prop && prop->format == 32 && prop->value_len == 1 &&
                *static_cast<uint32_t *>(xcb_get_property_value(prop.get())) >= 3) {
                version = qMin(5u, *static_cast<uint32_t *>(xcb_get_property_value(prop.get())));
                return window;
            }
        }
        return 0;
    }
    Session(const QList<QUrl> &urls, QPoint p) : point(p) {
        int screen = 0;
        c = xcb_connect(nullptr, &screen);
        if (xcb_connection_has_error(c))
            return;
        auto it = xcb_setup_roots_iterator(xcb_get_setup(c));
        while (screen-- > 0 && it.rem)
            xcb_screen_next(&it);
        if (!it.rem)
            return;
        root = it.data->root;
        for (const auto &url : urls)
            payload += url.toEncoded() + "\r\n";
        if (payload.size() > 200000)
            return;
        aware = atom("XdndAware");
        selection = atom("XdndSelection");
        uri = atom("text/uri-list");
        copy = atom("XdndActionCopy");
        enter = atom("XdndEnter");
        position = atom("XdndPosition");
        status = atom("XdndStatus");
        drop = atom("XdndDrop");
        finished = atom("XdndFinished");
        leave = atom("XdndLeave");
        targets = atom("TARGETS");
        target = windowAt();
    }
    ~Session() {
        if (notifier) {
            notifier->setEnabled(false);
            notifier.release()->deleteLater();
        }
        if (source && !sent)
            message(leave);
        xcb_disconnect(c);
    }
    void message(xcb_atom_t type, uint32_t a = 0, uint32_t b = 0, uint32_t d = 0, uint32_t e = 0) {
        xcb_client_message_event_t msg{};
        msg.response_type = XCB_CLIENT_MESSAGE;
        msg.format = 32;
        msg.window = target;
        msg.type = type;
        msg.data.data32[0] = source;
        msg.data.data32[1] = a;
        msg.data.data32[2] = b;
        msg.data.data32[3] = d;
        msg.data.data32[4] = e;
        xcb_send_event(c, 0, target, 0, reinterpret_cast<const char *>(&msg));
        xcb_flush(c);
    }
    bool start() {
        if (source || windowAt() != target)
            return false;
        auto old =
            reply(xcb_get_selection_owner_reply(c, xcb_get_selection_owner(c, selection), nullptr));
        if (!old || old->owner)
            return false;
        source = xcb_generate_id(c);
        uint32_t mask = XCB_EVENT_MASK_PROPERTY_CHANGE;
        xcb_create_window(c, XCB_COPY_FROM_PARENT, source, root, 0, 0, 1, 1, 0,
                          XCB_WINDOW_CLASS_INPUT_OUTPUT, XCB_COPY_FROM_PARENT, XCB_CW_EVENT_MASK,
                          &mask);

        xcb_change_property(c, XCB_PROP_MODE_REPLACE, source, aware, XCB_ATOM_ATOM, 32, 1,
                            &version);
        xcb_change_property(c, XCB_PROP_MODE_REPLACE, source, atom("XdndActionList"), XCB_ATOM_ATOM,
                            32, 1, &copy);
        xcb_set_selection_owner(c, source, selection, XCB_CURRENT_TIME);
        auto now =
            reply(xcb_get_selection_owner_reply(c, xcb_get_selection_owner(c, selection), nullptr));
        if (!now || now->owner != source)
            return false;
        while (auto event = reply(xcb_poll_for_queued_event(c))) {
            if (event->response_type == XCB_PROPERTY_NOTIFY)
                timestamp = reinterpret_cast<xcb_property_notify_event_t *>(event.get())->time;
        }
        message(enter, version << 24, uri);
        hover();
        return true;
    }
    void provide(const xcb_selection_request_event_t &request) {
        union {
            xcb_selection_notify_event_t event;
            char bytes[32];
        } packet{};
        auto &event = packet.event;
        event.response_type = XCB_SELECTION_NOTIFY;
        event.time = request.time;
        event.requestor = request.requestor;
        event.selection = request.selection;
        event.target = request.target;
        const auto property = request.property ? request.property : request.target;
        if (request.owner == source && request.selection == selection &&
            ((request.requestor ^ target) & ~xcb_get_setup(c)->resource_id_mask) == 0) {
            if (request.target == uri) {
                xcb_change_property(c, XCB_PROP_MODE_REPLACE, request.requestor, property, uri, 8,
                                    payload.size(), payload.data());
                event.property = property;
            } else if (request.target == targets) {
                const xcb_atom_t types[] = {targets, uri};
                xcb_change_property(c, XCB_PROP_MODE_REPLACE, request.requestor, property,
                                    XCB_ATOM_ATOM, 32, 2, types);
                event.property = property;
            }
        }
        xcb_send_event(c, 0, request.requestor, 0, packet.bytes);
        xcb_flush(c);
    }
};
DesktopDrop::DesktopDrop(QObject *parent) : QObject(parent) {
    timeout.setSingleShot(true);
    connect(&timeout, &QTimer::timeout, this,
            [this] { finish("Drop expired. Files kept in the transfer folder."); });
    menu.setStyleSheet(
        "QMenu{background:#191e26;color:#f7fcff;border:1px solid #414f60;padding:5px;} "
        "QMenu::item{padding:9px 22px;} QMenu::item:selected{background:#285159;}");
    menu.addAction("Copy here", this, [this] {
        const auto expected = generation;
        QTimer::singleShot(0, this, [this, expected] {
            if (!session || generation != expected)
                return;
            if (!session->start())
                return finish("Drop target changed. Files kept in the transfer folder.");
            session->notifier = std::make_unique<QSocketNotifier>(
                xcb_get_file_descriptor(session->c), QSocketNotifier::Read);
            connect(session->notifier.get(), &QSocketNotifier::activated, this,
                    &DesktopDrop::dispatch);
            dispatch();
        });
    });
    menu.addAction("Cancel", this, &DesktopDrop::cancel);
}
DesktopDrop::~DesktopDrop() = default;
void DesktopDrop::cancel() {
    ++generation;
    timeout.stop();
    menu.hide();
    session.reset();
}
void DesktopDrop::finish(QString message) {
    cancel();
    report(message);
}
void DesktopDrop::offer(const QList<QUrl> &urls, QPoint position) {
    cancel();
    session = std::make_unique<Session>(urls, position);
    if (!session->target)
        return finish("No drop target. Files kept in the transfer folder.");
    timeout.start(30000);
    menu.popup(desktopPoint(position));
}
void DesktopDrop::dispatch() {
    while (session) {
        auto &s = *session;
        auto event = reply(xcb_poll_for_event(s.c));
        if (!event)
            return;
        auto type = event->response_type & 0x7f;
        if (type == XCB_SELECTION_REQUEST)
            s.provide(*reinterpret_cast<xcb_selection_request_event_t *>(event.get()));
        if (type != XCB_CLIENT_MESSAGE)
            continue;
        auto msg = reinterpret_cast<xcb_client_message_event_t *>(event.get());
        if (msg->window != s.source || msg->format != 32 || msg->data.data32[0] != s.target)
            continue;
        if (msg->type == s.status && !s.sent) {
            if (!(msg->data.data32[1] & 1) || msg->data.data32[4] != s.copy) {
                if (s.attempts >= 10)
                    return finish("Drop declined. Files kept in the transfer folder.");
                // GTK may reject the first position while reading the URI list.
                QTimer::singleShot(80, this, [this, expected = generation] {
                    if (session && generation == expected && !session->sent)
                        session->hover();
                });
                continue;
            }
            s.sent = true;
            s.message(s.drop, 0, s.timestamp);
        } else if (msg->type == s.finished && s.sent) {
            return finish((msg->data.data32[1] & 1)
                              ? "Drop accepted by the destination"
                              : "Drop finished. Check the destination folder.");
        }
    }
}
