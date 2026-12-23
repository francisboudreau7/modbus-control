#include "RecoveryStore.h"

#include <QtTest>

class TstRecoveryStore : public QObject
{
    Q_OBJECT
private slots:
    void compiles() {}
};

QTEST_GUILESS_MAIN(TstRecoveryStore)
#include "tst_recoverystore.moc"
