// FlowProcess (placeholder until the implementation).
#include "FlowProcess.h"

#include <QtTest>

class TstFlowProcess : public QObject
{
    Q_OBJECT

private slots:
    void placeholder()
    {
        mbloop::FlowProcess p;
        QVERIFY(p.regulatorTag().size() == 7);
    }
};

QTEST_GUILESS_MAIN(TstFlowProcess)
#include "tst_flowprocess.moc"
