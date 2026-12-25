#include "TracePanel.h"

#include <QtTest>

using namespace mb;

class TstTracePanel : public QObject
{
    Q_OBJECT
private slots:
    void keepsTheLastRecords()
    {
        TracePanel panel;
        QList<FrameRecord> frames(TracePanel::kMaxRecords + 3);
        for (int i = 0; i < frames.size(); ++i)
            frames[i].seq = quint64(i + 1);
        panel.addFrames(frames);
        QCOMPARE(panel.records().size(), TracePanel::kMaxRecords);
        QCOMPARE(panel.records().first().seq, quint64(4));
        panel.clear();
        QVERIFY(panel.records().isEmpty());
    }
};

QTEST_MAIN(TstTracePanel)
#include "tst_tracepanel.moc"
