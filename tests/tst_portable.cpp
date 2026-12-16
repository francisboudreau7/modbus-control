// Portable settings (settings next to the executable when a marker file exists).
#include "PortableSettings.h"

#include <QtTest>

class TstPortable : public QObject
{
    Q_OBJECT

private slots:
    void placeholder()
    {
        QVERIFY(mb::portableSettingsDir().isEmpty());
    }
};

QTEST_GUILESS_MAIN(TstPortable)
#include "tst_portable.moc"
