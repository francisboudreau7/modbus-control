// Mutated project, scenario, server-config, session and CSV files.

#include "TestSupport.h"

#include <QtTest>

class TstFuzzFiles : public QObject
{
    Q_OBJECT
private slots:
    void placeholder() { QSKIP("not written yet"); }
};

QTEST_GUILESS_MAIN(TstFuzzFiles)
#include "tst_fuzz_files.moc"
