// SPDX-FileCopyrightText: 2026 PacmanicS
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include "portal.h"
#include <libei.h>

class Injection final : public PortalSession {
    ei *sender = nullptr;
    QList<ei_device *> devices;
    QHash<int, ei_device *> pressed;
    QSet<ei_device *> running;
    uint sequence = 0;
    ei_device *device(ei_device_capability cap) const;
    ei_device *pointer(QPoint position) const;
    void openStream(QVariant reply);
    void dispatch();
    void updateReady();
    void startDevice(ei_device *device);
    void up(int code, ei_device *device);

  public:
    const QString peer;
    Injection(Input &input, QString id);
    ~Injection() override;
    void start();
    void release();
    bool inject(const QJsonObject &message);
};
