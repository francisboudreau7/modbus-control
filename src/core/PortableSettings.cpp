#include "PortableSettings.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSettings>

namespace mb {

namespace {

/// Absolute settings folder while portable settings are on; empty otherwise.
QString g_portableDir;

} // namespace

bool enablePortableSettings(const QString &exeDir)
{
    if (exeDir.isEmpty() || !QDir(exeDir).exists(QString::fromLatin1(kPortableMarker)))
        return false;

    const QString folder = QDir(exeDir).absoluteFilePath(QString::fromLatin1(kPortableSettingsFolder));
    if (!QDir().mkpath(folder) || !QFileInfo(folder).isDir())
        return false;

    // Probe that the folder is writable (read-only media, a zip opened in a protected location).
    const QString probePath = QDir(folder).absoluteFilePath(QStringLiteral(".write-test"));
    {
        QFile probe(probePath);
        if (!probe.open(QIODevice::WriteOnly))
            return false;
    }
    QFile::remove(probePath);

    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, folder);
    g_portableDir = folder;
    return true;
}

QString portableSettingsDir()
{
    return g_portableDir;
}

} // namespace mb
