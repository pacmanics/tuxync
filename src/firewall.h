// SPDX-FileCopyrightText: 2026 PacmanicS
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include <QtNetwork>

namespace Firewall {
bool enabled();
QStringList arguments(const QString &interface, const QString &source, int port,
                      const QString &protocol, bool remove);
void show(QWidget *parent, int tcp, int udp);
} // namespace Firewall
