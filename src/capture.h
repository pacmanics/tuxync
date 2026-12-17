// SPDX-FileCopyrightText: 2026 PacmanicS
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include "layout.h"
#include "portal.h"

struct Input;
struct ei;
struct ei_device;
struct ei_event;

class Capture final : public PortalSession {
    Q_OBJECT
    struct Edge {
        QLine line;
        int local, remote;
    };
    QList<Edge> edges;
    void checkActivation();
    ei *receiver = nullptr;
    QHash<ei_device *, uint> sequences;
    std::optional<uint> activation;
    QPointF motion, wheel;
    void zones(QVariantMap results);
    void connectEvents();
    void dispatch();
    void eventReceived(ei_event *);
    void scroll(double x, double y);
  private slots:
    void activated(QDBusObjectPath handle, QVariantMap options);
    void deactivated(QDBusObjectPath handle, QVariantMap options);
    void invalidated(QDBusObjectPath handle, QVariantMap options);

  public:
    explicit Capture(Input &owner);
    ~Capture() override;
    void start();
    void release(QPoint point);
};
