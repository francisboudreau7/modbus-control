// Thread stress on the Loop Simulator's Modbus server and controller.

#include "TestSupport.h"

#include <QtTest>

class TstStressLoopserver : public QObject
{
    Q_OBJECT
private slots:
    void placeholder() { QSKIP("not written yet"); }
};

QTEST_GUILESS_MAIN(TstStressLoopserver)
#include "tst_stress_loopserver.moc"
