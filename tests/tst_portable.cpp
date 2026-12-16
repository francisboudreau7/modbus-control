// Portable settings (settings next to the executable when a marker file exists).
// Order matters: enablePortableSettings changes global state, so the success case runs last.
#include "PortableSettings.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

namespace {

QString markerName()
{
    return QString::fromLatin1(mb::kPortableMarker);
}

QString folderName()
{
    return QString::fromLatin1(mb::kPortableSettingsFolder);
}

} // namespace

class TstPortable : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QCoreApplication::setOrganizationName(QStringLiteral("ModbusControlTests"));
        QCoreApplication::setApplicationName(QStringLiteral("tst_portable"));
        QVERIFY(mb::portableSettingsDir().isEmpty());
    }

    void noMarker()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        QVERIFY(!mb::enablePortableSettings(tmp.path()));
        QVERIFY(mb::portableSettingsDir().isEmpty());
        QVERIFY(!QFileInfo::exists(QDir(tmp.path()).filePath(folderName())));
    }

    void emptyDir()
    {
        QVERIFY(!mb::enablePortableSettings(QString()));
        QVERIFY(mb::portableSettingsDir().isEmpty());
    }

    void settingsPathIsAFile()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QDir dir(tmp.path());
        {
            QFile marker(dir.filePath(markerName()));
            QVERIFY(marker.open(QIODevice::WriteOnly));
        }
        {
            QFile blocker(dir.filePath(folderName()));
            QVERIFY(blocker.open(QIODevice::WriteOnly));
        }

        QVERIFY(!mb::enablePortableSettings(tmp.path()));
        QVERIFY(mb::portableSettingsDir().isEmpty());
        // Nothing was added: only the marker and the blocking file remain, and the file is still a file.
        const QStringList entries = dir.entryList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot);
        QVERIFY2(entries.size() == 2, qPrintable(entries.join(QLatin1Char(','))));
        QVERIFY(QFileInfo(dir.filePath(folderName())).isFile());
    }

    // Keep last: it leaves portable settings on for the process.
    void markerOn()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QDir dir(tmp.path());
        {
            QFile marker(dir.filePath(markerName()));
            QVERIFY(marker.open(QIODevice::WriteOnly));
        }

        QVERIFY(mb::enablePortableSettings(tmp.path()));
        const QString settingsDir = dir.absoluteFilePath(folderName());
        QCOMPARE(mb::portableSettingsDir(), settingsDir);
        QVERIFY(QFileInfo(settingsDir).isDir());
        QCOMPARE(QSettings::defaultFormat(), QSettings::IniFormat);
        // The write probe is removed again.
        QVERIFY(!QFileInfo::exists(QDir(settingsDir).filePath(QStringLiteral(".write-test"))));

        {
            QSettings s;
            s.setValue(QStringLiteral("k"), 42);
            s.sync();
            QCOMPARE(s.status(), QSettings::NoError);
        }
        QVERIFY(QFileInfo::exists(QDir(settingsDir).filePath(QStringLiteral("ModbusControlTests/tst_portable.ini"))));

        {
            QSettings other(QSettings::defaultFormat(), QSettings::UserScope,
                            QStringLiteral("ModbusControlTests"), QStringLiteral("other"));
            other.setValue(QStringLiteral("k"), 1);
            other.sync();
            QCOMPARE(other.status(), QSettings::NoError);
        }
        QVERIFY(QFileInfo::exists(QDir(settingsDir).filePath(QStringLiteral("ModbusControlTests/other.ini"))));
    }

    void cleanupTestCase()
    {
        QSettings::setDefaultFormat(QSettings::NativeFormat);
    }
};

QTEST_GUILESS_MAIN(TstPortable)
#include "tst_portable.moc"
