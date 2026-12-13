// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QString>
#include <QStringList>
#include <functional>

struct SetupEnvironment {
    QString osRelease;
    QString desktop;
    QString sessionType;
    bool ibusActive;
};

struct SetupGuidance {
    QString message;
    QString button;
    QString executable;
    QStringList arguments;
    QString guideUrl;
    QString guideLabel;
};

SetupGuidance setupGuidance(const SetupEnvironment &environment,
                            const std::function<QString(const QString &)> &findExecutable);
QString practiceKeys(const QString &method);
