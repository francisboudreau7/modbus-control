#include "ConnectionBar.h"

#include <QtTest>

class TstConnectionBar : public QObject
{
    Q_OBJECT
private slots:
    void compiles() {}
};

QTEST_MAIN(TstConnectionBar)
#include "tst_connectionbar.moc"
