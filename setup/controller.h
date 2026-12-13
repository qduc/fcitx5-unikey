// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QString>

struct Status {
    QString group;
    QString method;
    QString shortcut;
    bool enabled;
};

// Operations target only the current group on the user's Fcitx session bus.
// Failures throw a Vietnamese diagnostic for the setup window.
bool running();
bool ibusRunning();
Status inspect();
void updateGroup(const QString &expectedGroup, const QString &method, bool enable);
void activateFork();
bool usingFork();
