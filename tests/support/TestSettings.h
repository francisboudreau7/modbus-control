#pragma once

// Private QSettings for a test process (header only).

#include <QCoreApplication>
#include <QSettings>
#include <QString>
#include <QTemporaryDir>

namespace mbtest {

/// Points the default QSettings (as used by the app: QSettings()) at an INI file in a temporary folder
/// of this process, so that tests never touch the user's settings and several test processes can
/// run at the same time. Call it first in initTestCase(). False when the folder can't be made.
inline bool usePrivateSettings(const QString &applicationName)
{
    static QTemporaryDir dir;
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, dir.path());
    QCoreApplication::setOrganizationName(QStringLiteral("ModbusControlTests"));
    QCoreApplication::setApplicationName(applicationName);
    return dir.isValid();
}

} // namespace mbtest
