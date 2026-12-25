#include "RegisterScan.h"

#include <QtTest>

using namespace mb;

class TstRegisterScan : public QObject
{
    Q_OBJECT
private slots:
    void cancelled()
    {
        RegisterScan scan(Area::HoldingRegister, 0, 10, {});
        scan.cancel();
        QVERIFY(!scan.next());
        QVERIFY(scan.result().cancelled);
        QCOMPARE(scan.result().cells.size(), 10);
    }
};

QTEST_APPLESS_MAIN(TstRegisterScan)
#include "tst_registerscan.moc"
