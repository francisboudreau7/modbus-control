// TemperatureProcess (placeholder until the implementation).
#include "TemperatureProcess.h"

#include <QtTest>

class TstTemperatureProcess : public QObject
{
    Q_OBJECT

private slots:
    void placeholder()
    {
        mbloop::TemperatureProcess p;
        QVERIFY(p.regulatorTag().size() == 7);
    }
};

QTEST_GUILESS_MAIN(TstTemperatureProcess)
#include "tst_temperatureprocess.moc"
