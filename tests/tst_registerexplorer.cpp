#include "RegisterExplorer.h"

#include <QtTest>

using namespace mb;

class TstRegisterExplorer : public QObject
{
    Q_OBJECT
private slots:
    void opens()
    {
        RegisterExplorer window;
        QVERIFY(!window.isModal());
    }
};

QTEST_MAIN(TstRegisterExplorer)
#include "tst_registerexplorer.moc"
