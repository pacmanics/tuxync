// SPDX-FileCopyrightText: 2026 PacmanicS
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include <QtCore>

namespace Autostart {
QString path();
void migrate(const QString &executable);
bool enabled(const QString &executable);
bool setEnabled(const QString &executable, bool on);
} // namespace Autostart
