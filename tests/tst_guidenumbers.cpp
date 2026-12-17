// Numbers quoted in the loop guides, measured.

#include "TestSupport.h"

#include <QtTest>

class TstGuidenumbers : public QObject
{
    Q_OBJECT
private slots:
    void placeholder() { QSKIP("not written yet"); }
};

QTEST_GUILESS_MAIN(TstGuidenumbers)
#include "tst_guidenumbers.moc"
