// SPDX-FileCopyrightText: 2026 PacmanicS
// SPDX-License-Identifier: GPL-3.0-or-later

#include "app.h"
#include "capture.h"
#include "drag.h"
#include "fileclipboard.h"
#include "injection.h"
#include "motion.h"
#include <QDBusConnection>
#include <QDBusMessage>
#include <X11/XKBlib.h>
#include <X11/Xlib-xcb.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/extensions/XInput2.h>
#include <X11/extensions/XRes.h>
#include <X11/extensions/XTest.h>
#include <X11/keysym.h>
#include <sys/socket.h>

struct Input::Backend {
    Display *d;
    Window root;
    Cursor blank;
    QPoint center;
    int opcode;
    KeyCode cycle = 0;
    bool switchPressed = false;
    QSet<int> physical;
    MotionTracker motion;

    QTimer retry, dragWatch;
    DragTarget drag;
    Window dragOwner = None;
    Atom xdnd;
    bool left = false, returning = false;
    QString origin;
    QPoint destination;
    QTimer releaseDrag, expireDrag;
    QElapsedTimer released;
    QPoint blockedAt;
    int attempts = 0;
    QElapsedTimer menuRequest, copyKey;
    Atom clipboard = None;
    Backend(Display *display, Window window, Cursor cursor, int extension)
        : d(display), root(window), blank(cursor), opcode(extension) {}
    void requestMenuClose() {
        static const bool cinnamon =
            qEnvironmentVariable("XDG_CURRENT_DESKTOP").split(':').contains("X-Cinnamon");
        if (!cinnamon || (menuRequest.isValid() && menuRequest.elapsed() < 500))
            return;
        menuRequest.start();
        auto call = QDBusMessage::createMethodCall("org.Cinnamon", "/org/tuxync/Menu",
                                                   "org.tuxync.Menu", "CloseIfOpen");
        call.setAutoStartService(false);
        QDBusConnection::sessionBus().send(call);
    }
    void recenter(bool entering = false) {
        motion.warp(NextRequest(d), center, entering);
        XWarpPointer(d, None, root, 0, 0, 0, 0, center.x(), center.y());
        XFlush(d);
    }
};
Input::Input() {
    wayland = qGuiApp->platformName().startsWith("wayland") ||
              qEnvironmentVariableIsSet("WAYLAND_DISPLAY") ||
              qgetenv("XDG_SESSION_TYPE") == "wayland";
    if (qGuiApp->platformName() != "xcb" || wayland)
        return;
    auto d = XOpenDisplay(nullptr);
    if (!d)
        return;
    int a, c, e, f, op, major = 2, minor = 1;
    if (!XTestQueryExtension(d, &a, &c, &e, &f) ||
        !XQueryExtension(d, "XInputExtension", &op, &a, &c) ||
        XIQueryVersion(d, &major, &minor) != Success) {
        XCloseDisplay(d);
        return;
    }
    auto root = DefaultRootWindow(d);
    char bits = 0;
    auto px = XCreateBitmapFromData(d, root, &bits, 1, 1);
    XColor black{};
    auto blank = XCreatePixmapCursor(d, px, px, &black, &black, 0, 0);
    XFreePixmap(d, px);
    b = new Backend(d, root, blank, op);
    Bool supported = False;
    XkbSetDetectableAutoRepeat(d, True, &supported);
    int resMajor = 0, resMinor = 0;
    sockaddr_storage address{};
    socklen_t addressSize = sizeof(address);
    if (getsockname(ConnectionNumber(d), reinterpret_cast<sockaddr *>(&address), &addressSize) ==
            0 &&
        address.ss_family == AF_UNIX && XResQueryExtension(d, &a, &c) &&
        XResQueryVersion(d, &resMajor, &resMinor) &&
        (resMajor > 1 || (resMajor == 1 && resMinor >= 2)))
        b->clipboard = XInternAtom(d, "CLIPBOARD", False);
    b->xdnd = XInternAtom(d, "XdndSelection", False);
    b->dragWatch.setInterval(40);
    connect(&b->dragWatch, &QTimer::timeout, this, [this] {
        // The source file manager owns the keyboard grab during Xdnd.
        char state[32];
        XQueryKeymap(b->d, state);
        const auto key = XKeysymToKeycode(b->d, XK_F1 + escape - 1);
        if (key && (state[key / 8] & (1u << (key % 8))))
            endDrag(false);
        else
            dragMotion();
    });
    b->releaseDrag.setSingleShot(true);
    b->expireDrag.setSingleShot(true);
    connect(&b->releaseDrag, &QTimer::timeout, this, [this] {
        if (held.remove(257)) {
            XTestFakeButtonEvent(b->d, 1, False, 0);
            XFlush(b->d);
        }
    });
    connect(&b->expireDrag, &QTimer::timeout, this, [this] { release(); });
    b->drag.dropped = [this](QStringList paths) {
        if (!b->dragOwner || XGetSelectionOwner(b->d, b->xdnd) != b->dragOwner)
            return;
        if (!b->origin.isEmpty()) {
            if (canDrag(b->origin))
                dropped(b->origin, paths, b->destination);
            b->expireDrag.start(0);
            return;
        }
        if (active < 0)
            return;
        auto id = screens[active].owner;
        auto point = screens[active].translate(cursor);
        if (!canDrag(id))
            return;
        dropped(id, paths, point);
        QTimer::singleShot(0, this, [this] { endDrag(true); });
    };
    b->retry.setSingleShot(true);
    b->retry.setInterval(60);
    connect(&b->retry, &QTimer::timeout, this, [this] { tryCross(true); });
    unsigned char mask[XIMaskLen(XI_RawMotion)]{};
    XISetMask(mask, XI_RawMotion);
    XIEventMask eventsMask{XIAllMasterDevices, sizeof mask, mask};
    XISelectEvents(d, root, &eventsMask, 1);
    XFlush(d);
    auto notifier = new QSocketNotifier(ConnectionNumber(d), QSocketNotifier::Read, this);
    connect(notifier, &QSocketNotifier::activated, this, [this] { events(); });
}
bool Input::supportsFileSwitch() const {
    return b && b->clipboard != None;
}

// Use the server's client PID. Window names and _NET_WM_PID are supplied by the app.
unsigned long Input::fileManagerOwner(bool drag) const {
    if (!supportsFileSwitch())
        return None;
    const auto owner = XGetSelectionOwner(b->d, drag ? b->xdnd : b->clipboard);
    if (!owner)
        return None;
    Window focus;
    int revert;
    XGetInputFocus(b->d, &focus, &revert);
    if (!drag && (focus == None || focus == PointerRoot))
        return None;
    auto pid = [this](Window w) -> pid_t {
        XResClientIdSpec spec{w, XRES_CLIENT_ID_PID_MASK};
        XResClientIdValue *values = nullptr;
        long count = 0;
        XResQueryClientIds(b->d, 1, &spec, &count, &values);
        if (!values)
            return -1;
        pid_t result = count == 1 ? XResGetClientPid(values) : -1;
        XResClientIdsDestroy(count, values);
        return result;
    };
    auto process = pid(owner);
    if (process <= 0 || (!drag && process != pid(focus)))
        return None;
    auto exe = QString("/proc/%1/exe").arg(process);
    if (!FileClipboard::trustedManager(exe))
        return None;
    return owner;
}

bool Input::recentRemoteCopy() const {
    return b && b->copyKey.isValid() && b->copyKey.elapsed() < 1500;
}

Input::~Input() {
    if (b) {
        release();
        XCloseDisplay(b->d);
        delete b;
    }
}
bool Input::available() const {
    return b || (capture && capture->ready) || (injection && injection->ready);
}
void Input::release() {
    if (injection)
        injection->release();
    if (!b)
        return;
    if (!b->origin.isEmpty()) {
        b->releaseDrag.stop();
        b->expireDrag.stop();
        b->origin.clear();
        b->dragOwner = None;
        b->drag.hide();
    }
    for (int k : held) {
        if (k > 255)
            XTestFakeButtonEvent(b->d, k - 256, False, 0);
        else
            XTestFakeKeyEvent(b->d, k, False, 0);
    }
    held.clear();
    b->copyKey.invalidate();
    XFlush(b->d);
}
bool Input::inject(Json m, const QString &peer) {
    if (injection)
        return injection->peer == peer && injection->inject(m);
    if (!b)
        return false;
    auto d = b->d;
    auto type = m["t"].toString();
    if (!b->origin.isEmpty())
        release();
    if (type == "release") {
        auto pos = m["dropAt"].toArray();
        if (pos.size() == 2 && pos[0].toInt(-1) >= 0 && pos[1].toInt(-1) >= 0 &&
            pos[0].toInt() <= 32767 && pos[1].toInt() <= 32767 && held.contains(257) &&
            canDrag(peer) && (b->dragOwner = fileManagerOwner(true))) {
            b->origin = peer;
            b->destination = {pos[0].toInt(-1), pos[1].toInt(-1)};
            QPoint center(DisplayWidth(d, DefaultScreen(d)) / 2,
                          DisplayHeight(d, DefaultScreen(d)) / 2);
            b->drag.begin(center);
            if (b->origin.isEmpty())
                return true;
            XTestFakeMotionEvent(d, -1, center.x(), center.y(), 0);
            XFlush(d);
            b->releaseDrag.start(120);
            b->expireDrag.start(1800);
            return true;
        }
        release();
        return true;
    }
    if (type == "move") {
        int x = m["x"].toInt(-1), y = m["y"].toInt(-1);
        if (x < 0 || y < 0 || x >= DisplayWidth(d, DefaultScreen(d)) ||
            y >= DisplayHeight(d, DefaultScreen(d)))
            return false;
        XTestFakeMotionEvent(d, -1, x, y, 0);
    } else {
        int k = m["code"].toInt();
        bool down = m["down"].toBool();
        if (!m["down"].isBool())
            return false;
        if (type == "key" && k >= 8 && k <= 255) {
            if (down && k == XKeysymToKeycode(d, XK_c) &&
                (held.contains(XKeysymToKeycode(d, XK_Control_L)) ||
                 held.contains(XKeysymToKeycode(d, XK_Control_R))))
                b->copyKey.start();
            XTestFakeKeyEvent(d, k, down, 0);
        } else if (type == "button" && k >= 1 && k <= 32) {
            XTestFakeButtonEvent(d, k, down, 0);
            k += 256;
        } else
            return false;
        if (down)
            held.insert(k);
        else
            held.remove(k);
    }
    XFlush(d);
    return true;
}
void Input::updateScreens(QList<Monitor> next) {
    if (capture && screens != next)
        capture->stop();
    // An unrelated peer may disconnect while a key is held on the active desktop.
    if (active >= 0) {
        const auto &current = screens[active];
        auto unchanged = std::find_if(next.cbegin(), next.cend(), [&](const Monitor &monitor) {
            return monitor.online && monitor.key == current.key &&
                   monitor.native == current.native && monitor.area == current.area;
        });
        if (unchanged == next.cend())
            home();
        else
            active = int(unchanged - next.cbegin());
    }
    screens = std::move(next);
    bindSwitch();
}

void Input::home(bool center, QPoint drop) {
    if (b) {
        b->physical.clear();
        b->switchPressed = false;
        b->left = b->returning = false;
        b->retry.stop();
        b->dragWatch.stop();
        b->dragOwner = None;
        b->drag.hide();
    }
    if (active < 0)
        return;
    auto id = screens[active].owner;
    active = -1;
    pressure = 0;
    modifiers.clear();
    if (capture)
        capture->release(portalReturn);
    if (b) {
        auto d = b->d;
        XUngrabKeyboard(d, CurrentTime);
        XUngrabPointer(d, CurrentTime);
        if (center)
            XWarpPointer(d, None, b->root, 0, 0, 0, 0, b->center.x(), b->center.y());
        XFlush(d);
    }
    Json message{{"t", "release"}, {"returnEdge", !center && drop.x() < 0}};
    if (drop.x() >= 0)
        message["dropAt"] = QJsonArray{drop.x(), drop.y()};
    send(id, message);
}
static QPoint clampPoint(QRect r, QPoint p) {
    return {qBound(r.left(), p.x(), r.right()), qBound(r.top(), p.y(), r.bottom())};
}
void Input::enterPortal(int local, int remote, QPoint p) {
    portalReturn = screens[local].native.center();
    active = remote;
    pressure = 0;
    cursor = clampPoint(screens[remote].area, p);
    scale.start(screens[local].native.size(), screens[remote].area.size());
    move({});
    if (active >= 0)
        entered(screens[active].owner);
}
void Input::portalButton(int code, bool down) {
    if (active >= 0)
        send(screens[active].owner, {{"t", "button"}, {"code", code}, {"down", down}});
}
void Input::move(QPoint delta) {
    auto &old = screens[active];
    if (!delta.isNull()) {
        delta = scale.apply(delta);
        if (delta.isNull())
            return;
    }
    auto p = clampPoint(old.area, cursor + delta);
    scale.clipped(cursor + delta - p);
    int next = neighbor(screens, active, p, delta, margin);
    if ((b && b->dragOwner) || next < 0 || old.area.contains(cursor + delta) ||
        (b && b->left && screens[next].owner != "local" && screens[next].owner != old.owner))
        pressure = 0;
    else if (++pressure >= resistance) {
        pressure = 0;
        auto &to = screens[next];
        p = clampPoint(to.area, p);
        scale.enter(to.area.size());
        if (to.owner == "local") {
            auto local = to.translate(p);
            if (capture) {
                portalReturn = local;
                home(false);
                return;
            }
            XWarpPointer(b->d, None, b->root, 0, 0, 0, 0, local.x(), local.y());
            if (b->left && canDrag(old.owner)) {
                b->returning = true;
                XChangeActivePointerGrab(b->d,
                                         PointerMotionMask | ButtonPressMask | ButtonReleaseMask,
                                         None, CurrentTime);
                XFlush(b->d);
                return;
            }
            home(false);
            return;
        }
        if (old.owner != to.owner) {
            auto previous = old.owner;
            auto destination = to.owner;
            send(previous, {{"t", "release"}});
            if (active < 0)
                return;
            active = next;
            for (int k : QSet(modifiers)) {
                send(destination, {{"t", "key"}, {"code", k}, {"down", true}});
                if (active < 0)
                    return;
            }
        } else
            active = next;
    }
    cursor = p;
    auto xy = screens[active].translate(p);
    send(screens[active].owner, {{"t", "move"}, {"x", xy.x()}, {"y", xy.y()}});
}
void Input::tryCross(bool retry) {
    auto d = b->d;
    b->retry.stop();
    if (active >= 0)
        return;
    Window root, child;
    int x, y, u, v;
    unsigned mask;
    if (!XQueryPointer(d, b->root, &root, &child, &x, &y, &u, &v, &mask))
        return;
    if (retry && b->blockedAt != QPoint(x, y))
        return;
    int next = -1;
    for (int i = 0; i < screens.size(); ++i) {
        auto &s = screens[i];
        if (s.owner != "local" || !s.native.contains(x, y))
            continue;
        QPoint p = s.area.topLeft() + QPoint(x, y) - s.native.topLeft();
        QPoint dir((x == s.native.right()) - (x == s.native.left()),
                   (y == s.native.bottom()) - (y == s.native.top()));
        next = neighbor(screens, i, p, dir, margin);
        if (next < 0 || screens[next].owner == "local") {
            next = -1;
            break;
        }
        cursor = clampPoint(screens[next].area, p);
        b->center = s.native.center();
        scale.start(s.native.size(), screens[next].area.size());
        break;
    }
    if (next < 0) {
        pressure = 0;
        return;
    }
    if (!retry && ++pressure < resistance)
        return;
    pressure = 0;
    if ((mask & (Button1Mask | Button2Mask | Button3Mask | Button4Mask | Button5Mask)) ==
            Button1Mask &&
        canDrag(screens[next].owner)) {
        auto owner = fileManagerOwner(true);
        if (owner) {
            active = next;
            b->dragOwner = owner;
            b->released.invalidate();
            b->drag.begin(b->center);
            if (active < 0 || !b->dragOwner)
                return;
            b->recenter(true);
            b->dragWatch.start();
            move({});
            return;
        }
    }
    char keys[32];
    XQueryKeymap(d, keys);
    if (mask & (Button1Mask | Button2Mask | Button3Mask | Button4Mask | Button5Mask) ||
        std::any_of(keys, keys + 32, [](char k) { return k != 0; }))
        return;
    if (!retry)
        b->blockedAt = {x, y};
    if (!grab(next, retry))
        return;
    b->recenter(true);
    move({});
    if (active >= 0)
        entered(screens[active].owner);
}
bool Input::grab(int next, bool retry) {
    auto d = b->d;
    // A menu may briefly own one or both devices. Never steal the grab
    // or inject a dismissal key into the focused application.
    auto blocked = [&](int result) {
        if (result != AlreadyGrabbed && result != GrabFrozen)
            return;
        if (!retry) {
            b->requestMenuClose();
            b->attempts = 16;
        }
        if (b->attempts-- > 0)
            b->retry.start();
    };
    auto keyboard = XGrabKeyboard(d, b->root, False, GrabModeAsync, GrabModeAsync, CurrentTime);
    if (keyboard != GrabSuccess) {
        blocked(keyboard);
        return false;
    }
    auto pointer =
        XGrabPointer(d, b->root, False, PointerMotionMask | ButtonPressMask | ButtonReleaseMask,
                     GrabModeAsync, GrabModeAsync, None, b->blank, CurrentTime);
    if (pointer != GrabSuccess) {
        XUngrabKeyboard(d, CurrentTime);
        XFlush(d);
        blocked(pointer);
        return false;
    }
    active = next;
    return true;
}

void Input::bindSwitch() {
    if (!b)
        return;
    const bool online = std::any_of(screens.cbegin(), screens.cend(),
                                    [](const auto &m) { return m.online && m.owner != "local"; });
    const bool enabled = online && switchKey > 0 && switchKey <= 12 && switchKey != escape;
    KeyCode code = enabled ? XKeysymToKeycode(b->d, XK_F1 + switchKey - 1) : 0;
    switchConflict = enabled && !code;
    if (code == b->cycle)
        return;
    auto c = XGetXCBConnection(b->d);
    if (b->cycle)
        xcb_ungrab_key(c, b->cycle, b->root, XCB_MOD_MASK_ANY);
    b->cycle = 0;
    b->switchPressed = false;
    if (!code) {
        xcb_flush(c);
        return;
    }
    // Check grabs individually. A desktop shortcut conflict must not terminate Xlib.
    unsigned numLock = 0;
    if (auto map = XGetModifierMapping(b->d)) {
        auto num = XKeysymToKeycode(b->d, XK_Num_Lock);
        for (int i = 0; num && i < 8 * map->max_keypermod; ++i)
            if (map->modifiermap[i] == num)
                numLock |= 1u << (i / map->max_keypermod);
        XFreeModifiermap(map);
    }
    const QSet<unsigned> masks{0u, LockMask, numLock, numLock | LockMask};
    for (auto mask : masks) {
        auto request = xcb_grab_key_checked(c, 0, b->root, mask, code, XCB_GRAB_MODE_ASYNC,
                                            XCB_GRAB_MODE_ASYNC);
        if (auto error = xcb_request_check(c, request)) {
            free(error);
            xcb_ungrab_key(c, code, b->root, XCB_MOD_MASK_ANY);
            xcb_flush(c);
            switchConflict = true;
            return;
        }
    }
    b->cycle = code;
}

void Input::cycleComputer() {
    if (b->dragOwner || b->returning || b->left || !b->physical.isEmpty())
        return;
    auto d = b->d;
    Window root, child;
    int x, y, u, v;
    unsigned mask;
    if (!XQueryPointer(d, b->root, &root, &child, &x, &y, &u, &v, &mask) ||
        (mask & (Button1Mask | Button2Mask | Button3Mask | Button4Mask | Button5Mask)))
        return;
    char keys[32];
    XQueryKeymap(d, keys);
    if (std::any_of(keys, keys + 32, [](char key) { return key != 0; }))
        return;
    QList<int> candidates;
    int local = -1;
    for (int i = 0; i < screens.size(); ++i) {
        auto &screen = screens[i];
        if (screen.owner == "local") {
            if (screen.native.contains(x, y))
                local = i;
        } else if (screen.online)
            candidates.append(i);
    }
    std::sort(candidates.begin(), candidates.end(), [&](int a, int b) {
        auto left = screens[a].area.topLeft(), right = screens[b].area.topLeft();
        return left.x() != right.x() ? left.x() < right.x() : left.y() < right.y();
    });
    QList<int> order;
    QSet<QString> seen;
    for (int i : std::as_const(candidates)) {
        const auto &id = screens[i].owner;
        if (!seen.contains(id)) {
            seen.insert(id);
            order.append(i);
        }
    }
    auto it = order.cbegin();
    if (active >= 0) {
        while (it != order.cend() && screens[*it].owner != screens[active].owner)
            ++it;
        if (it != order.cend())
            ++it;
    }
    if (it == order.cend()) {
        home();
        return;
    }
    const int next = *it;
    b->retry.stop();
    b->attempts = 0;
    if (active < 0) {
        if (local < 0 || !grab(next, true))
            return;
        b->center = screens[local].native.center();
        scale.start(screens[local].native.size(), screens[next].area.size());
    } else {
        send(screens[active].owner, {{"t", "release"}});
        if (active < 0)
            return;
        active = next;
        scale.enter(screens[next].area.size());
    }
    cursor = screens[next].area.center();
    pressure = 0;
    b->recenter(true);
    move({});
    if (active >= 0)
        entered(screens[active].owner);
}

void Input::dragMotion() {
    if (!b->dragOwner || active < 0)
        return;
    Window root, child;
    int x, y, u, v;
    unsigned mask;
    if (!XQueryPointer(b->d, b->root, &root, &child, &x, &y, &u, &v, &mask) ||
        XGetSelectionOwner(b->d, b->xdnd) != b->dragOwner) {
        endDrag(false);
        return;
    }
    if (!(mask & Button1Mask)) {
        if (!b->released.isValid())
            b->released.start();
        else if (b->released.elapsed() > 1500)
            endDrag(false);
        return;
    }
    auto delta = QPoint(x, y) - b->center;
    if (!delta.isNull()) {
        b->recenter();
        move(delta);
    }
}

void Input::endDrag(bool drop) {
    if (!b->dragOwner)
        return;
    b->dragWatch.stop();
    b->dragOwner = None;
    b->drag.hide();
    if (drop &&
        XGrabKeyboard(b->d, b->root, False, GrabModeAsync, GrabModeAsync, CurrentTime) ==
            GrabSuccess &&
        XGrabPointer(b->d, b->root, False, PointerMotionMask | ButtonPressMask | ButtonReleaseMask,
                     GrabModeAsync, GrabModeAsync, None, b->blank, CurrentTime) == GrabSuccess) {
        b->recenter(true);
        return;
    }
    home();
}

void Input::events() {
    auto d = b->d;
    while (XPending(d)) {
        XEvent ev;
        XNextEvent(d, &ev);
        if ((ev.type == KeyPress || ev.type == KeyRelease) && b->cycle &&
            ev.xkey.keycode == b->cycle) {
            if (ev.type == KeyPress &&
                !(ev.xkey.state & (ShiftMask | ControlMask | Mod1Mask | Mod4Mask)))
                b->switchPressed = true;
            if (b->switchPressed) {
                if (ev.type == KeyRelease) {
                    b->switchPressed = false;
                    cycleComputer();
                }
                continue;
            }
        }
        if (ev.type == GenericEvent && ev.xcookie.extension == b->opcode &&
            XGetEventData(d, &ev.xcookie)) {
            auto raw = ev.xcookie.evtype == XI_RawMotion;
            XFreeEventData(d, &ev.xcookie);
            if (raw && b->dragOwner) {
                dragMotion();
                continue;
            }
            if (!raw || active >= 0 ||
                std::none_of(screens.cbegin(), screens.cend(),
                             [](const Monitor &s) { return s.online && s.owner != "local"; }))
                continue;
            tryCross(false);
        } else if (active >= 0) {
            if (b->returning) {
                if (ev.type == ButtonRelease && ev.xbutton.button == 1)
                    home(false, {ev.xbutton.x_root, ev.xbutton.y_root});
                else if (ev.type == KeyPress &&
                         (XLookupKeysym(&ev.xkey, 0) == XK_Escape ||
                          ev.xkey.keycode == XKeysymToKeycode(d, XK_F1 + escape - 1)))
                    home();
                continue;
            }
            if (ev.type == MotionNotify) {
                auto delta =
                    b->motion.sample(ev.xmotion.serial, {ev.xmotion.x_root, ev.xmotion.y_root});
                if (!delta.isNull()) {
                    if (!b->motion.waiting())
                        b->recenter();
                    move(delta);
                }
            } else if (ev.type == KeyPress || ev.type == KeyRelease || ev.type == ButtonPress ||
                       ev.type == ButtonRelease) {
                bool key = ev.type == KeyPress || ev.type == KeyRelease;
                int k = key ? ev.xkey.keycode : ev.xbutton.button;
                if (ev.type == KeyPress && k == XKeysymToKeycode(d, XK_F1 + escape - 1)) {
                    home();
                    continue;
                }
                // The destination X server generates repeat at its own configured rate.
                int physical = key ? k : 256 + k;
                if (ev.type == KeyPress || ev.type == ButtonPress) {
                    if (b->physical.contains(physical))
                        continue;
                    b->physical.insert(physical);
                } else
                    b->physical.remove(physical);
                if (!key && k == 1)
                    b->left = ev.type == ButtonPress;
                if (key && IsModifierKey(XLookupKeysym(&ev.xkey, 0))) {
                    if (ev.type == KeyPress)
                        modifiers.insert(k);
                    else
                        modifiers.remove(k);
                }
                send(screens[active].owner,
                     {{"t", key ? "key" : "button"},
                      {"code", k},
                      {"down", ev.type == KeyPress || ev.type == ButtonPress}});
            }
        }
    }
}
