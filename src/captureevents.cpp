// SPDX-FileCopyrightText: 2026 PacmanicS
// SPDX-License-Identifier: GPL-3.0-or-later

#include "app.h"
#include "capture.h"
#include <libei.h>
#include <linux/input-event-codes.h>

void Capture::dispatch() {
    if (closed)
        return;
    ei_dispatch(receiver);
    while (!closed && notifier->isEnabled()) {
        auto ev = ei_get_event(receiver);
        if (!ev)
            break;
        eventReceived(ev);
        ei_event_unref(ev);
    }
}
void Capture::checkActivation() {
    if (!activation)
        return;
    bool pointer = false, keyboard = false;
    for (auto it = sequences.cbegin(); it != sequences.cend(); ++it) {
        if (it.value() != *activation)
            continue;
        pointer |= ei_device_has_capability(it.key(), EI_DEVICE_CAP_POINTER);
        keyboard |= ei_device_has_capability(it.key(), EI_DEVICE_CAP_KEYBOARD);
    }
    if (pointer && keyboard)
        timeout.stop();
}
void Capture::scroll(double x, double y) {
    wheel += QPointF(x, y);
    auto step = [this](double &v, int negative, int positive) {
        v = qBound(-32., v, 32.);
        while (qAbs(v) >= 1 && input.active >= 0) {
            int button = v < 0 ? negative : positive;
            v += v < 0 ? 1 : -1;
            input.portalButton(button, true);
            input.portalButton(button, false);
        }
    };
    step(wheel.rx(), 6, 7);
    step(wheel.ry(), 4, 5);
}
void Capture::eventReceived(ei_event *event) {
    auto type = ei_event_get_type(event);
    if (type == EI_EVENT_DISCONNECT || type == EI_EVENT_SEAT_REMOVED) {
        fail("Input stream ended");
        return;
    }
    if (type == EI_EVENT_SEAT_ADDED) {
        ei_seat_bind_capabilities(ei_event_get_seat(event), EI_DEVICE_CAP_POINTER,
                                  EI_DEVICE_CAP_BUTTON, EI_DEVICE_CAP_SCROLL,
                                  EI_DEVICE_CAP_KEYBOARD, nullptr);
        return;
    }
    if (type == EI_EVENT_CONNECT)
        return;
    auto device = ei_event_get_device(event);
    if (type == EI_EVENT_DEVICE_START_EMULATING) {
        sequences[device] = ei_event_emulating_get_sequence(event);
        // D-Bus and EIS are independent streams. Keep early events queued in libei
        // until the portal identifies the destination barrier.
        if (!activation) {
            notifier->setEnabled(false);
            timeout.start(750);
        } else
            checkActivation();
        return;
    }
    if (type == EI_EVENT_DEVICE_REMOVED || type == EI_EVENT_DEVICE_PAUSED ||
        type == EI_EVENT_DEVICE_STOP_EMULATING) {
        if (sequences.contains(device) && activation && sequences[device] == *activation)
            input.home();
        sequences.remove(device);
        return;
    }
    if (!activation || input.active < 0 || !sequences.contains(device) ||
        sequences[device] != *activation)
        return;
    switch (type) {
    case EI_EVENT_POINTER_MOTION: {
        motion += QPointF(ei_event_pointer_get_dx(event), ei_event_pointer_get_dy(event));
        auto delta = motion.toPoint();
        motion -= delta;
        if (!delta.isNull())
            input.move(delta);
        break;
    }
    case EI_EVENT_KEYBOARD_KEY: {
        int code = int(ei_event_keyboard_get_key(event));
        bool down = ei_event_keyboard_get_key_is_press(event);
        int escape = input.escape <= 10 ? KEY_F1 + input.escape - 1 : KEY_F11 + input.escape - 11;
        if (code == escape) {
            if (down)
                input.home();
            break;
        }
        if (code < 1 || code > 247)
            break;
        switch (code) {
        case KEY_LEFTSHIFT:
        case KEY_RIGHTSHIFT:
        case KEY_LEFTCTRL:
        case KEY_RIGHTCTRL:
        case KEY_LEFTALT:
        case KEY_RIGHTALT:
        case KEY_LEFTMETA:
        case KEY_RIGHTMETA:
            if (down)
                input.modifiers.insert(code + 8);
            else
                input.modifiers.remove(code + 8);
        }
        input.send(input.screens[input.active].owner,
                   {{"t", "key"}, {"code", code + 8}, {"down", down}});
        break;
    }
    case EI_EVENT_BUTTON_BUTTON: {
        auto k = ei_event_button_get_button(event);
        if (k >= BTN_LEFT && k <= BTN_TASK)
            input.portalButton(k == BTN_LEFT     ? 1
                               : k == BTN_MIDDLE ? 2
                               : k == BTN_RIGHT  ? 3
                                                 : 8 + k - BTN_SIDE,
                               ei_event_button_get_is_press(event));
        break;
    }
    case EI_EVENT_SCROLL_DISCRETE:
        scroll(ei_event_scroll_get_discrete_dx(event) / 120.,
               ei_event_scroll_get_discrete_dy(event) / 120.);
        break;
    case EI_EVENT_SCROLL_DELTA:
        scroll(ei_event_scroll_get_dx(event) / 15., ei_event_scroll_get_dy(event) / 15.);
        break;
    default:
        break;
    }
}
