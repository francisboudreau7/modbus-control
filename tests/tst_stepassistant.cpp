#include "StepAssistant.h"

#include <QtTest>

class TstStepAssistant : public QObject
{
    Q_OBJECT
private slots:
    void compiles() {}
};

QTEST_MAIN(TstStepAssistant)
#include "tst_stepassistant.moc"
