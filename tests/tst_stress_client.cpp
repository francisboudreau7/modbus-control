// Thread stress on the client: polling, writes, reconnects.

#include "TestSupport.h"

#include <QtTest>

class TstStressClient : public QObject
{
    Q_OBJECT
private slots:
    void placeholder() { QSKIP("not written yet"); }
};

QTEST_GUILESS_MAIN(TstStressClient)
#include "tst_stress_client.moc"
