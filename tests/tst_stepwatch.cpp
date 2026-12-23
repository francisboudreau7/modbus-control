#include "StepWatch.h"

#include <QtTest>

class TstStepWatch : public QObject
{
    Q_OBJECT
private slots:
    void compiles() {}
};

QTEST_GUILESS_MAIN(TstStepWatch)
#include "tst_stepwatch.moc"
